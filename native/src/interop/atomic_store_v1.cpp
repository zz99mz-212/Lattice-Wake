#include "arena/atomic_store_v1.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <span>
#include <string_view>
#include <vector>

#include "persistence/atomic_store/atomic_store.hpp"

namespace {
namespace store = latticewake::persistence::atomic_store;

[[nodiscard]] bool overlap(const void* a, std::size_t an, const void* b,
                           std::size_t bn) noexcept {
  if (a == nullptr || b == nullptr || an == 0U || bn == 0U) return false;
  const auto av = reinterpret_cast<std::uintptr_t>(a);
  const auto bv = reinterpret_cast<std::uintptr_t>(b);
  if (av > std::numeric_limits<std::uintptr_t>::max() - an ||
      bv > std::numeric_limits<std::uintptr_t>::max() - bn) return true;
  return av < bv + bn && bv < av + an;
}

[[nodiscard]] arena_atomic_store_result_v1 layout(std::uint32_t version,
                                                   std::uint32_t size,
                                                   std::size_t expected) noexcept {
  if (version != ARENA_ATOMIC_STORE_ABI_VERSION_V1)
    return ARENA_ATOMIC_STORE_RESULT_UNSUPPORTED_ABI_VERSION_V1;
  return size == expected ? ARENA_ATOMIC_STORE_RESULT_OK_V1
                          : ARENA_ATOMIC_STORE_RESULT_INVALID_STRUCT_SIZE_V1;
}

[[nodiscard]] arena_atomic_store_result_v1 output(void* buffer,
                                                   std::uint32_t bytes,
                                                   std::uint32_t* required,
                                                   std::size_t expected) noexcept {
  if (required == nullptr) return ARENA_ATOMIC_STORE_RESULT_INVALID_ARGUMENT_V1;
  if (overlap(buffer, bytes, required, sizeof(*required)))
    return ARENA_ATOMIC_STORE_RESULT_OUTPUT_OVERLAP_V1;
  if (buffer == nullptr || bytes < expected) {
    *required = static_cast<std::uint32_t>(expected);
    return ARENA_ATOMIC_STORE_RESULT_BUFFER_TOO_SMALL_V1;
  }
  return ARENA_ATOMIC_STORE_RESULT_OK_V1;
}

[[nodiscard]] arena_atomic_store_result_v1 map(store::StoreStatus value) noexcept {
  switch (value) {
    case store::StoreStatus::Ok: return ARENA_ATOMIC_STORE_RESULT_OK_V1;
    case store::StoreStatus::Empty: return ARENA_ATOMIC_STORE_RESULT_EMPTY_V1;
    case store::StoreStatus::Cancelled: return ARENA_ATOMIC_STORE_RESULT_CANCELLED_V1;
    case store::StoreStatus::Busy: return ARENA_ATOMIC_STORE_RESULT_BUSY_V1;
    case store::StoreStatus::InvalidArgument: return ARENA_ATOMIC_STORE_RESULT_INVALID_ARGUMENT_V1;
    case store::StoreStatus::AllocationFailure: return ARENA_ATOMIC_STORE_RESULT_ALLOCATION_FAILURE_V1;
    case store::StoreStatus::PermissionDenied: return ARENA_ATOMIC_STORE_RESULT_PERMISSION_DENIED_V1;
    case store::StoreStatus::NoSpace: return ARENA_ATOMIC_STORE_RESULT_NO_SPACE_V1;
    case store::StoreStatus::UnsafeEntry: return ARENA_ATOMIC_STORE_RESULT_UNSAFE_ENTRY_V1;
    case store::StoreStatus::IoFailure: return ARENA_ATOMIC_STORE_RESULT_IO_FAILURE_V1;
    case store::StoreStatus::VerificationFailed: return ARENA_ATOMIC_STORE_RESULT_VERIFICATION_FAILED_V1;
    case store::StoreStatus::RecoveryRequired: return ARENA_ATOMIC_STORE_RESULT_RECOVERY_REQUIRED_V1;
    case store::StoreStatus::Unrecoverable: return ARENA_ATOMIC_STORE_RESULT_UNRECOVERABLE_V1;
  }
  return ARENA_ATOMIC_STORE_RESULT_INTERNAL_FAILURE_V1;
}

class FlagCancellation final : public store::Cancellation {
 public:
  explicit FlagCancellation(bool requested) noexcept : requested_(requested) {}
  [[nodiscard]] bool requested() const noexcept override { return requested_; }
 private:
  bool requested_;
};

struct Session final {
#if defined(__linux__)
  store::LinuxFileOps files{};
  store::ResumableSaveArtifactVerifier verifier{};
  store::PlatformFileOps::Handle root = store::PlatformFileOps::kInvalidHandle;
  ~Session() { store::close_linux_directory(root); }
#endif
};

struct Slot final {
  std::unique_ptr<Session> session{};
  std::uint32_t generation = 1U;
  bool retired = false;
};
struct Registry final {
  std::mutex mutex{};
  std::array<Slot, ARENA_ATOMIC_STORE_MAX_LIVE_SESSIONS_V1> slots{};
};
Registry& registry() noexcept { static Registry value; return value; }

[[nodiscard]] arena_atomic_store_handle_v1 make_handle(std::size_t index,
                                                        std::uint32_t generation) noexcept {
  return (static_cast<std::uint64_t>(generation) << 32U) |
      static_cast<std::uint64_t>(index + 1U);
}
[[nodiscard]] Slot* find(Registry& value, arena_atomic_store_handle_v1 handle) noexcept {
  const auto index = static_cast<std::uint32_t>(handle);
  const auto generation = static_cast<std::uint32_t>(handle >> 32U);
  if (index == 0U || generation == 0U || index > value.slots.size()) return nullptr;
  Slot& slot = value.slots[index - 1U];
  return slot.session != nullptr && slot.generation == generation ? &slot : nullptr;
}

[[nodiscard]] arena_atomic_store_recovery_action_v1 action(
    store::RecoveryAction value) noexcept {
  switch (value) {
    case store::RecoveryAction::None: return ARENA_ATOMIC_STORE_RECOVERY_NONE_V1;
    case store::RecoveryAction::FinalizedNew: return ARENA_ATOMIC_STORE_RECOVERY_FINALIZED_NEW_V1;
    case store::RecoveryAction::PublishedPending: return ARENA_ATOMIC_STORE_RECOVERY_PUBLISHED_PENDING_V1;
    case store::RecoveryAction::RestoredPrevious: return ARENA_ATOMIC_STORE_RECOVERY_RESTORED_PREVIOUS_V1;
    case store::RecoveryAction::RolledBackOldCurrent: return ARENA_ATOMIC_STORE_RECOVERY_ROLLED_BACK_OLD_CURRENT_V1;
    case store::RecoveryAction::RemovedOrphan: return ARENA_ATOMIC_STORE_RECOVERY_REMOVED_ORPHAN_V1;
  }
  return ARENA_ATOMIC_STORE_RECOVERY_NONE_V1;
}
}  // namespace

extern "C" arena_atomic_store_result_v1 arena_atomic_store_get_capabilities_v1(
    arena_atomic_store_capabilities_v1* buffer, std::uint32_t bytes,
    std::uint32_t* required) {
  try {
    const auto valid = output(buffer, bytes, required, sizeof(*buffer));
    if (valid != ARENA_ATOMIC_STORE_RESULT_OK_V1) return valid;
    arena_atomic_store_capabilities_v1 result{
        .struct_size = sizeof(result), .abi_version = ARENA_ATOMIC_STORE_ABI_VERSION_V1,
        .maximum_artifact_bytes = ARENA_ATOMIC_STORE_MAX_ARTIFACT_BYTES_V1,
        .maximum_path_bytes = ARENA_ATOMIC_STORE_MAX_PATH_BYTES_V1,
        .maximum_live_sessions = ARENA_ATOMIC_STORE_MAX_LIVE_SESSIONS_V1,
        .reserved_must_be_zero = 0U,
        .feature_flags = ARENA_ATOMIC_STORE_FEATURE_VERIFIED_LWRS_V1 |
            ARENA_ATOMIC_STORE_FEATURE_CRASH_RECOVERY_V1 |
            ARENA_ATOMIC_STORE_FEATURE_PREVIOUS_RETENTION_V1 |
            ARENA_ATOMIC_STORE_FEATURE_CANCELLATION_V1
#if defined(__linux__)
            | ARENA_ATOMIC_STORE_FEATURE_LINUX_SECURE_DIRECTORY_V1
#endif
    };
    std::memcpy(buffer, &result, sizeof(result));
    *required = sizeof(result);
    return ARENA_ATOMIC_STORE_RESULT_OK_V1;
  } catch (...) { return ARENA_ATOMIC_STORE_RESULT_INTERNAL_FAILURE_V1; }
}

extern "C" arena_atomic_store_result_v1 arena_atomic_store_open_v1(
    const arena_atomic_store_open_request_v1* request,
    arena_atomic_store_handle_v1* out_handle) {
  try {
    if (request == nullptr || out_handle == nullptr ||
        request->absolute_path_utf8 == nullptr || request->absolute_path_byte_count == 0U ||
        request->absolute_path_byte_count > ARENA_ATOMIC_STORE_MAX_PATH_BYTES_V1)
      return ARENA_ATOMIC_STORE_RESULT_INVALID_ARGUMENT_V1;
    const auto valid = layout(request->abi_version, request->struct_size, sizeof(*request));
    if (valid != ARENA_ATOMIC_STORE_RESULT_OK_V1) return valid;
    if (request->cancellation_requested > 1U ||
        (request->flags & ~ARENA_ATOMIC_STORE_OPEN_CREATE_FINAL_DIRECTORY_V1) != 0U ||
        request->reserved_must_be_zero != 0U)
      return ARENA_ATOMIC_STORE_RESULT_INVALID_ARGUMENT_V1;
    if (overlap(request, sizeof(*request), out_handle, sizeof(*out_handle)) ||
        overlap(request->absolute_path_utf8, request->absolute_path_byte_count,
                out_handle, sizeof(*out_handle)))
      return ARENA_ATOMIC_STORE_RESULT_OUTPUT_OVERLAP_V1;
    if (request->cancellation_requested != 0U) return ARENA_ATOMIC_STORE_RESULT_CANCELLED_V1;
#if !defined(__linux__)
    return ARENA_ATOMIC_STORE_RESULT_UNSUPPORTED_PLATFORM_V1;
#else
    auto candidate = std::make_unique<Session>();
    const auto opened = store::open_linux_private_directory(
        std::string_view(reinterpret_cast<const char*>(request->absolute_path_utf8),
                         request->absolute_path_byte_count), candidate->root,
        (request->flags & ARENA_ATOMIC_STORE_OPEN_CREATE_FINAL_DIRECTORY_V1) != 0U);
    if (opened != store::FileStatus::Ok) {
      switch (opened) {
        case store::FileStatus::PermissionDenied: return ARENA_ATOMIC_STORE_RESULT_PERMISSION_DENIED_V1;
        case store::FileStatus::Symlink:
        case store::FileStatus::WrongType:
        case store::FileStatus::Insecure:
        case store::FileStatus::CrossDevice: return ARENA_ATOMIC_STORE_RESULT_UNSAFE_ENTRY_V1;
        case store::FileStatus::Missing:
        case store::FileStatus::IoError:
        case store::FileStatus::Interrupted: return ARENA_ATOMIC_STORE_RESULT_IO_FAILURE_V1;
        default: return ARENA_ATOMIC_STORE_RESULT_INVALID_ARGUMENT_V1;
      }
    }
    Registry& state = registry();
    std::lock_guard<std::mutex> lock(state.mutex);
    for (std::size_t index = 0; index < state.slots.size(); ++index) {
      Slot& slot = state.slots[index];
      if (slot.session != nullptr || slot.retired) continue;
      slot.session = std::move(candidate);
      *out_handle = make_handle(index, slot.generation);
      return ARENA_ATOMIC_STORE_RESULT_OK_V1;
    }
    return ARENA_ATOMIC_STORE_RESULT_HANDLE_CAPACITY_EXHAUSTED_V1;
#endif
  } catch (const std::bad_alloc&) { return ARENA_ATOMIC_STORE_RESULT_ALLOCATION_FAILURE_V1; }
    catch (...) { return ARENA_ATOMIC_STORE_RESULT_INTERNAL_FAILURE_V1; }
}

extern "C" arena_atomic_store_result_v1 arena_atomic_store_destroy_v1(
    arena_atomic_store_handle_v1 handle) {
  try {
    Registry& state = registry(); std::lock_guard<std::mutex> lock(state.mutex);
    Slot* slot = find(state, handle);
    if (slot == nullptr) return ARENA_ATOMIC_STORE_RESULT_INVALID_HANDLE_V1;
    slot->session.reset();
    if (slot->generation == std::numeric_limits<std::uint32_t>::max()) slot->retired = true;
    else ++slot->generation;
    return ARENA_ATOMIC_STORE_RESULT_OK_V1;
  } catch (...) { return ARENA_ATOMIC_STORE_RESULT_INTERNAL_FAILURE_V1; }
}

extern "C" arena_atomic_store_result_v1 arena_atomic_store_persist_v1(
    arena_atomic_store_handle_v1 handle, const arena_atomic_store_persist_request_v1* request,
    arena_atomic_store_commit_receipt_v1* receipt, std::uint32_t receipt_bytes,
    std::uint32_t* required) {
  try {
    if (request == nullptr || request->artifact_bytes == nullptr ||
        request->artifact_byte_count == 0U ||
        request->artifact_byte_count > ARENA_ATOMIC_STORE_MAX_ARTIFACT_BYTES_V1)
      return ARENA_ATOMIC_STORE_RESULT_INVALID_ARGUMENT_V1;
    const auto valid = layout(request->abi_version, request->struct_size, sizeof(*request));
    if (valid != ARENA_ATOMIC_STORE_RESULT_OK_V1) return valid;
    if (request->cancellation_requested > 1U || request->reserved_must_be_zero != 0U)
      return ARENA_ATOMIC_STORE_RESULT_INVALID_ARGUMENT_V1;
    if (overlap(request, sizeof(*request), receipt, receipt_bytes) ||
        overlap(request, sizeof(*request), required, sizeof(*required)) ||
        overlap(request->artifact_bytes, request->artifact_byte_count, receipt, receipt_bytes) ||
        overlap(request->artifact_bytes, request->artifact_byte_count, required, sizeof(*required)))
      return ARENA_ATOMIC_STORE_RESULT_OUTPUT_OVERLAP_V1;
    const auto valid_output = output(receipt, receipt_bytes, required, sizeof(*receipt));
    if (valid_output != ARENA_ATOMIC_STORE_RESULT_OK_V1) return valid_output;
    Registry& state = registry(); std::lock_guard<std::mutex> lock(state.mutex);
    Slot* slot = find(state, handle);
    if (slot == nullptr) return ARENA_ATOMIC_STORE_RESULT_INVALID_HANDLE_V1;
#if !defined(__linux__)
    return ARENA_ATOMIC_STORE_RESULT_UNSUPPORTED_PLATFORM_V1;
#else
    FlagCancellation cancellation(request->cancellation_requested != 0U);
    store::AtomicStore atomic(slot->session->files, slot->session->verifier, &cancellation);
    store::CommitReceipt native{};
    const auto result = map(atomic.persist(slot->session->root,
        std::span(reinterpret_cast<const std::byte*>(request->artifact_bytes),
                  request->artifact_byte_count), native));
    if (result != ARENA_ATOMIC_STORE_RESULT_OK_V1) return result;
    const arena_atomic_store_commit_receipt_v1 copied{
        .struct_size = sizeof(copied), .abi_version = ARENA_ATOMIC_STORE_ABI_VERSION_V1,
        .transaction = native.transaction, .new_digest = native.new_digest,
        .previous_digest = native.previous_digest, .bytes_written = native.bytes_written,
        .cancellation_deferred = native.cancellation_deferred ? 1U : 0U,
        .reserved_must_be_zero = 0U};
    std::memcpy(receipt, &copied, sizeof(copied)); *required = sizeof(copied);
    return ARENA_ATOMIC_STORE_RESULT_OK_V1;
#endif
  } catch (...) { return ARENA_ATOMIC_STORE_RESULT_INTERNAL_FAILURE_V1; }
}

extern "C" arena_atomic_store_result_v1 arena_atomic_store_recover_v1(
    arena_atomic_store_handle_v1 handle, const arena_atomic_store_operation_request_v1* request,
    arena_atomic_store_recovery_receipt_v1* receipt, std::uint32_t receipt_bytes,
    std::uint32_t* required) {
  try {
    if (request == nullptr) return ARENA_ATOMIC_STORE_RESULT_INVALID_ARGUMENT_V1;
    const auto valid = layout(request->abi_version, request->struct_size, sizeof(*request));
    if (valid != ARENA_ATOMIC_STORE_RESULT_OK_V1) return valid;
    if (request->cancellation_requested > 1U || request->reserved_must_be_zero != 0U)
      return ARENA_ATOMIC_STORE_RESULT_INVALID_ARGUMENT_V1;
    if (overlap(request, sizeof(*request), receipt, receipt_bytes) ||
        overlap(request, sizeof(*request), required, sizeof(*required)))
      return ARENA_ATOMIC_STORE_RESULT_OUTPUT_OVERLAP_V1;
    const auto valid_output = output(receipt, receipt_bytes, required, sizeof(*receipt));
    if (valid_output != ARENA_ATOMIC_STORE_RESULT_OK_V1) return valid_output;
    if (request->cancellation_requested != 0U) return ARENA_ATOMIC_STORE_RESULT_CANCELLED_V1;
    Registry& state = registry(); std::lock_guard<std::mutex> lock(state.mutex);
    Slot* slot = find(state, handle);
    if (slot == nullptr) return ARENA_ATOMIC_STORE_RESULT_INVALID_HANDLE_V1;
#if !defined(__linux__)
    return ARENA_ATOMIC_STORE_RESULT_UNSUPPORTED_PLATFORM_V1;
#else
    FlagCancellation cancellation(false);
    store::AtomicStore atomic(slot->session->files, slot->session->verifier, &cancellation);
    store::RecoveryReceipt native{};
    const auto recovered = atomic.recover(slot->session->root, native);
    const auto result = map(recovered);
    if (result != ARENA_ATOMIC_STORE_RESULT_OK_V1 && result != ARENA_ATOMIC_STORE_RESULT_EMPTY_V1)
      return result;
    const arena_atomic_store_recovery_receipt_v1 copied{
        .struct_size = sizeof(copied), .abi_version = ARENA_ATOMIC_STORE_ABI_VERSION_V1,
        .action = action(native.action), .previous_retained = native.previous_retained ? 1U : 0U,
        .selected_digest = native.selected_digest, .reserved_must_be_zero = 0U};
    std::memcpy(receipt, &copied, sizeof(copied)); *required = sizeof(copied);
    return result;
#endif
  } catch (...) { return ARENA_ATOMIC_STORE_RESULT_INTERNAL_FAILURE_V1; }
}

extern "C" arena_atomic_store_result_v1 arena_atomic_store_copy_current_v1(
    arena_atomic_store_handle_v1 handle, const arena_atomic_store_operation_request_v1* request,
    std::uint8_t* artifact, std::uint32_t artifact_bytes,
    arena_atomic_store_load_receipt_v1* receipt, std::uint32_t receipt_bytes,
    std::uint32_t* required_artifact, std::uint32_t* required_receipt) {
  try {
    if (request == nullptr || required_artifact == nullptr || required_receipt == nullptr)
      return ARENA_ATOMIC_STORE_RESULT_INVALID_ARGUMENT_V1;
    const auto valid = layout(request->abi_version, request->struct_size, sizeof(*request));
    if (valid != ARENA_ATOMIC_STORE_RESULT_OK_V1) return valid;
    if (request->cancellation_requested > 1U || request->reserved_must_be_zero != 0U)
      return ARENA_ATOMIC_STORE_RESULT_INVALID_ARGUMENT_V1;
    if (overlap(request, sizeof(*request), artifact, artifact_bytes) ||
        overlap(request, sizeof(*request), receipt, receipt_bytes) ||
        overlap(request, sizeof(*request), required_artifact,
                sizeof(*required_artifact)) ||
        overlap(request, sizeof(*request), required_receipt,
                sizeof(*required_receipt)) ||
        overlap(artifact, artifact_bytes, receipt, receipt_bytes) ||
        overlap(required_artifact, sizeof(*required_artifact), required_receipt, sizeof(*required_receipt)) ||
        overlap(artifact, artifact_bytes, required_artifact, sizeof(*required_artifact)) ||
        overlap(artifact, artifact_bytes, required_receipt, sizeof(*required_receipt)) ||
        overlap(receipt, receipt_bytes, required_artifact, sizeof(*required_artifact)) ||
        overlap(receipt, receipt_bytes, required_receipt, sizeof(*required_receipt)))
      return ARENA_ATOMIC_STORE_RESULT_OUTPUT_OVERLAP_V1;
    if (request->cancellation_requested != 0U) return ARENA_ATOMIC_STORE_RESULT_CANCELLED_V1;
    Registry& state = registry(); std::lock_guard<std::mutex> lock(state.mutex);
    Slot* slot = find(state, handle);
    if (slot == nullptr) return ARENA_ATOMIC_STORE_RESULT_INVALID_HANDLE_V1;
#if !defined(__linux__)
    return ARENA_ATOMIC_STORE_RESULT_UNSUPPORTED_PLATFORM_V1;
#else
    FlagCancellation cancellation(false);
    store::AtomicStore atomic(slot->session->files, slot->session->verifier, &cancellation);
    std::vector<std::byte> bytes; store::VerifiedArtifact verified{};
    const auto result = map(atomic.load_current(slot->session->root, bytes, verified));
    if (result != ARENA_ATOMIC_STORE_RESULT_OK_V1) return result;
    if (artifact == nullptr || artifact_bytes < bytes.size() || receipt == nullptr ||
        receipt_bytes < sizeof(*receipt)) {
      *required_artifact = static_cast<std::uint32_t>(bytes.size());
      *required_receipt = sizeof(*receipt);
      return ARENA_ATOMIC_STORE_RESULT_BUFFER_TOO_SMALL_V1;
    }
    const arena_atomic_store_load_receipt_v1 copied{
        .struct_size = sizeof(copied), .abi_version = ARENA_ATOMIC_STORE_ABI_VERSION_V1,
        .artifact_identity = verified.identity, .artifact_bytes = bytes.size(),
        .reserved_must_be_zero = 0U};
    std::memcpy(artifact, bytes.data(), bytes.size());
    std::memcpy(receipt, &copied, sizeof(copied));
    *required_artifact = static_cast<std::uint32_t>(bytes.size());
    *required_receipt = sizeof(copied);
    return ARENA_ATOMIC_STORE_RESULT_OK_V1;
#endif
  } catch (const std::bad_alloc&) { return ARENA_ATOMIC_STORE_RESULT_ALLOCATION_FAILURE_V1; }
    catch (...) { return ARENA_ATOMIC_STORE_RESULT_INTERNAL_FAILURE_V1; }
}
