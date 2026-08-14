#include "arena/d6_atomic_store_v1.h"

#if !defined(__linux__)
#error "D6 AtomicStore ABI currently has Linux-only host evidence"
#endif

#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>

namespace {
int failures = 0;
void expect(bool value, const char *message) {
  if (!value) {
    std::cerr << "FAIL: " << message << '\n';
    ++failures;
  }
}
class TemporaryDirectory final {
public:
  TemporaryDirectory() {
    std::array<char, 64U> pattern{};
    constexpr char source[] = "/tmp/latticewake-d6-abi-XXXXXX";
    std::memcpy(pattern.data(), source, sizeof(source));
    if (char *made = ::mkdtemp(pattern.data()); made != nullptr)
      path = made;
  }
  ~TemporaryDirectory() {
    if (!path.empty())
      std::filesystem::remove_all(path);
  }
  std::string path{};
};
arena_d6_atomic_store_open_request_v1
open_request(const std::string &path, std::uint32_t cancelled = 0U) {
  return {.struct_size = sizeof(arena_d6_atomic_store_open_request_v1),
          .abi_version = ARENA_D6_ATOMIC_STORE_ABI_VERSION_V1,
          .absolute_path_utf8 =
              reinterpret_cast<const std::uint8_t *>(path.data()),
          .absolute_path_byte_count = static_cast<std::uint32_t>(path.size()),
          .cancellation_requested = cancelled,
          .flags = 0U,
          .reserved_must_be_zero = 0U};
}
arena_d6_atomic_store_operation_request_v1
operation(std::uint32_t cancelled = 0U) {
  return {.struct_size = sizeof(arena_d6_atomic_store_operation_request_v1),
          .abi_version = ARENA_D6_ATOMIC_STORE_ABI_VERSION_V1,
          .cancellation_requested = cancelled,
          .reserved_must_be_zero = 0U};
}
} // namespace

int main() {
  arena_d6_atomic_store_capabilities_v1 caps{};
  std::uint32_t required = 0U;
  expect(arena_d6_atomic_store_get_capabilities_v1(&caps, sizeof(caps),
                                                   &required) ==
                 ARENA_D6_ATOMIC_STORE_RESULT_OK_V1 &&
             required == sizeof(caps) &&
             caps.maximum_artifact_bytes == UINT32_C(14745856) &&
             (caps.feature_flags &
              ARENA_D6_ATOMIC_STORE_FEATURE_PRODUCT_VALIDATED_LWD6_V1) != 0U,
         "capabilities pin product validation and exact LWD6 cap");

  TemporaryDirectory directory;
  auto cancelled = open_request(directory.path, 1U);
  arena_d6_atomic_store_handle_v1 handle = UINT64_C(0xa5a5);
  expect(arena_d6_atomic_store_open_v1(&cancelled, &handle) ==
                 ARENA_D6_ATOMIC_STORE_RESULT_CANCELLED_V1 &&
             handle == UINT64_C(0xa5a5),
         "cancelled open preserves output handle");
  auto open = open_request(directory.path);
  expect(arena_d6_atomic_store_open_v1(&open, &handle) ==
                 ARENA_D6_ATOMIC_STORE_RESULT_OK_V1 &&
             handle != 0U,
         "secure directory opens behind generation handle");

  auto op = operation();
  arena_d6_atomic_store_recovery_receipt_v1 recovery{};
  expect(arena_d6_atomic_store_recover_v1(handle, &op, &recovery,
                                          sizeof(recovery), &required) ==
                 ARENA_D6_ATOMIC_STORE_RESULT_EMPTY_V1 &&
             recovery.struct_size == sizeof(recovery),
         "empty D6 slot recovers deterministically");
  const std::array malformed = {std::uint8_t{1U}, std::uint8_t{2U}};
  arena_d6_atomic_store_persist_request_v1 persist{
      .struct_size = sizeof(persist),
      .abi_version = ARENA_D6_ATOMIC_STORE_ABI_VERSION_V1,
      .artifact_bytes = malformed.data(),
      .artifact_byte_count = static_cast<std::uint32_t>(malformed.size()),
      .cancellation_requested = 0U,
      .reserved_must_be_zero = 0U};
  arena_d6_atomic_store_commit_receipt_v1 commit{};
  expect(arena_d6_atomic_store_persist_v1(handle, &persist, &commit,
                                          sizeof(commit), &required) ==
             ARENA_D6_ATOMIC_STORE_RESULT_VERIFICATION_FAILED_V1,
         "transport-only malformed bytes fail product verification");
  persist.artifact_byte_count =
      ARENA_D6_ATOMIC_STORE_MAX_ARTIFACT_BYTES_V1 + 1U;
  expect(arena_d6_atomic_store_persist_v1(handle, &persist, &commit,
                                          sizeof(commit), &required) ==
             ARENA_D6_ATOMIC_STORE_RESULT_INVALID_ARGUMENT_V1,
         "oversized byte count rejects before reading caller memory");
  expect(arena_d6_atomic_store_destroy_v1(handle) ==
                 ARENA_D6_ATOMIC_STORE_RESULT_OK_V1 &&
             arena_d6_atomic_store_destroy_v1(handle) ==
                 ARENA_D6_ATOMIC_STORE_RESULT_INVALID_HANDLE_V1,
         "stale generation handle rejects after one destroy");
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
