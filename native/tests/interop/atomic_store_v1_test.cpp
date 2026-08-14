#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "arena/atomic_store_v1.h"
#include "persistence/artifact.hpp"
#include "sim/tick/simulation.hpp"

#if defined(__linux__)
#include <cstdlib>
#endif

namespace {
int failures = 0;
void expect(bool value, std::string_view message) {
  if (!value) { std::cerr << "FAILED: " << message << '\n'; ++failures; }
}

struct TemporaryDirectory final {
  TemporaryDirectory() {
#if defined(__linux__)
    std::array<char, 64> pattern{};
    std::memcpy(pattern.data(), "/tmp/latticewake-atomic-abi-XXXXXX", 35U);
    if (char* made = ::mkdtemp(pattern.data()); made != nullptr) path = made;
#endif
  }
  ~TemporaryDirectory() {
    if (!path.empty()) {
      std::error_code ignored;
      std::filesystem::remove_all(path, ignored);
    }
  }
  std::string path{};
};

[[nodiscard]] std::vector<std::byte> save_bytes(std::uint64_t tick_count) {
  latticewake::sim::Simulation simulation({.session_id = 707U, .master_seed = 99U,
      .ruleset_generation = 1U, .content_compatibility_generation = 1U,
      .tick_pipeline_version = latticewake::sim::kTickPipelineVersion});
  for (std::uint64_t tick = 1U; tick <= tick_count; ++tick) {
    expect(simulation.advance_one_tick({}).committed, "save fixture tick commits");
  }
  latticewake::persistence::ResumableSave save{};
  expect(simulation.export_base_state(save.base_state), "save fixture exports base state");
  std::vector<std::byte> bytes;
  expect(latticewake::persistence::encode_resumable_save(save, bytes) ==
             latticewake::persistence::ArtifactError::None,
         "save fixture encodes canonical LWRS");
  return bytes;
}

arena_atomic_store_open_request_v1 open_request(const std::string& path,
                                                 std::uint32_t cancelled = 0U,
                                                 std::uint32_t flags = 0U) {
  return {.struct_size = sizeof(arena_atomic_store_open_request_v1),
          .abi_version = ARENA_ATOMIC_STORE_ABI_VERSION_V1,
          .absolute_path_utf8 = reinterpret_cast<const std::uint8_t*>(path.data()),
          .absolute_path_byte_count = static_cast<std::uint32_t>(path.size()),
          .cancellation_requested = cancelled, .flags = flags,
          .reserved_must_be_zero = 0U};
}
arena_atomic_store_operation_request_v1 operation(std::uint32_t cancelled = 0U) {
  return {.struct_size = sizeof(arena_atomic_store_operation_request_v1),
          .abi_version = ARENA_ATOMIC_STORE_ABI_VERSION_V1,
          .cancellation_requested = cancelled, .reserved_must_be_zero = 0U};
}
arena_atomic_store_persist_request_v1 persist_request(
    const std::vector<std::byte>& bytes, std::uint32_t cancelled = 0U) {
  return {.struct_size = sizeof(arena_atomic_store_persist_request_v1),
          .abi_version = ARENA_ATOMIC_STORE_ABI_VERSION_V1,
          .artifact_bytes = reinterpret_cast<const std::uint8_t*>(bytes.data()),
          .artifact_byte_count = static_cast<std::uint32_t>(bytes.size()),
          .cancellation_requested = cancelled, .reserved_must_be_zero = 0U};
}

void test_durable_lifecycle() {
  arena_atomic_store_capabilities_v1 caps{}; std::uint32_t required = 0U;
  expect(arena_atomic_store_get_capabilities_v1(&caps, sizeof(caps), &required) ==
             ARENA_ATOMIC_STORE_RESULT_OK_V1 && required == sizeof(caps) &&
             caps.maximum_artifact_bytes == ARENA_ATOMIC_STORE_MAX_ARTIFACT_BYTES_V1,
         "capabilities expose bounded native durability");

#if defined(__linux__)
  TemporaryDirectory directory;
  expect(!directory.path.empty(), "private test directory exists");
  auto open = open_request(directory.path);
  arena_atomic_store_handle_v1 handle = 0U;
  expect(arena_atomic_store_open_v1(&open, &handle) == ARENA_ATOMIC_STORE_RESULT_OK_V1 &&
             handle != 0U, "secure absolute directory opens as opaque session");

  auto op = operation(); arena_atomic_store_recovery_receipt_v1 recovery{};
  expect(arena_atomic_store_recover_v1(handle, &op, &recovery, sizeof(recovery), &required) ==
             ARENA_ATOMIC_STORE_RESULT_EMPTY_V1 &&
             recovery.action == ARENA_ATOMIC_STORE_RECOVERY_REMOVED_ORPHAN_V1,
         "empty store recovery is explicit and noninventing");

  const auto first = save_bytes(0U); auto persist = persist_request(first);
  arena_atomic_store_commit_receipt_v1 committed{};
  expect(arena_atomic_store_persist_v1(handle, &persist, &committed, sizeof(committed), &required) ==
             ARENA_ATOMIC_STORE_RESULT_OK_V1 && committed.transaction == 1U &&
             committed.bytes_written >= first.size(), "first canonical save commits durably");

  std::uint32_t artifact_required = 0U, receipt_required = 0U;
  arena_atomic_store_load_receipt_v1 loaded{};
  expect(arena_atomic_store_copy_current_v1(handle, &op, nullptr, 0U, &loaded,
             sizeof(loaded), &artifact_required, &receipt_required) ==
             ARENA_ATOMIC_STORE_RESULT_BUFFER_TOO_SMALL_V1 &&
             artifact_required == first.size() && receipt_required == sizeof(loaded),
         "current copy negotiates exact bounded bytes");
  std::vector<std::uint8_t> copied(artifact_required);
  expect(arena_atomic_store_copy_current_v1(handle, &op, copied.data(),
             static_cast<std::uint32_t>(copied.size()),
             &loaded, sizeof(loaded), &artifact_required, &receipt_required) ==
             ARENA_ATOMIC_STORE_RESULT_OK_V1 && loaded.artifact_identity != 0U &&
             loaded.artifact_bytes == first.size() &&
             std::memcmp(copied.data(), first.data(), first.size()) == 0,
         "verified current artifact copies byte-exactly");

  auto aliased_operation = operation();
  receipt_required = UINT32_C(0xa5a5a5a5);
  expect(arena_atomic_store_copy_current_v1(
             handle, &aliased_operation, nullptr, 0U, &loaded, sizeof(loaded),
             &aliased_operation.struct_size, &receipt_required) ==
                 ARENA_ATOMIC_STORE_RESULT_OUTPUT_OVERLAP_V1 &&
             aliased_operation.struct_size == sizeof(aliased_operation) &&
             receipt_required == UINT32_C(0xa5a5a5a5),
         "current copy rejects request/required-word aliasing without mutation");

  const auto second = save_bytes(1U); persist = persist_request(second);
  expect(arena_atomic_store_persist_v1(handle, &persist, &committed, sizeof(committed), &required) ==
             ARENA_ATOMIC_STORE_RESULT_OK_V1 && committed.transaction == 2U &&
             committed.previous_digest != 0U,
         "replacement retains a verified prior generation");

  auto cancelled = persist_request(first, 1U);
  std::memset(&committed, 0x5a, sizeof(committed)); required = UINT32_C(0x5a5a5a5a);
  expect(arena_atomic_store_persist_v1(handle, &cancelled, &committed, sizeof(committed), &required) ==
             ARENA_ATOMIC_STORE_RESULT_CANCELLED_V1 &&
             reinterpret_cast<const std::uint8_t*>(&committed)[0] == UINT8_C(0x5a) &&
             required == UINT32_C(0x5a5a5a5a),
         "cancelled persistence preserves every caller output");

  std::vector<std::byte> corrupt{std::byte{0x4c}, std::byte{0x57}};
  auto invalid = persist_request(corrupt);
  expect(arena_atomic_store_persist_v1(handle, &invalid, &committed, sizeof(committed), &required) ==
             ARENA_ATOMIC_STORE_RESULT_VERIFICATION_FAILED_V1,
         "noncanonical bytes never enter durable storage");
  expect(arena_atomic_store_destroy_v1(handle) == ARENA_ATOMIC_STORE_RESULT_OK_V1 &&
             arena_atomic_store_destroy_v1(handle) == ARENA_ATOMIC_STORE_RESULT_INVALID_HANDLE_V1,
         "destroy invalidates the generation-tagged directory handle");

  std::string relative = "relative"; open = open_request(relative); handle = UINT64_C(0xfeed);
  expect(arena_atomic_store_open_v1(&open, &handle) == ARENA_ATOMIC_STORE_RESULT_UNSAFE_ENTRY_V1 &&
             handle == UINT64_C(0xfeed), "relative directory fails closed without handle mutation");

  const std::string created_slot = directory.path + "/native-created-slot";
  open = open_request(created_slot, 0U,
                      ARENA_ATOMIC_STORE_OPEN_CREATE_FINAL_DIRECTORY_V1);
  handle = 0U;
  expect(arena_atomic_store_open_v1(&open, &handle) ==
                 ARENA_ATOMIC_STORE_RESULT_OK_V1 &&
             std::filesystem::is_directory(created_slot) &&
             arena_atomic_store_destroy_v1(handle) ==
                 ARENA_ATOMIC_STORE_RESULT_OK_V1,
         "native dirfd traversal creates only the requested private final directory");
#endif
}
}  // namespace

int main() { test_durable_lifecycle(); return failures == 0 ? 0 : 1; }
