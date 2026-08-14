#include "persistence/atomic_store/atomic_store.hpp"

#include "persistence/artifact.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <new>
#include <utility>
#include <vector>

namespace latticewake::persistence::atomic_store {
namespace {

using Handle = PlatformFileOps::Handle;

class ScopedHandle final {
 public:
  explicit ScopedHandle(PlatformFileOps& files) noexcept : files_(files) {}
  ~ScopedHandle() { files_.close(value); }
  ScopedHandle(const ScopedHandle&) = delete;
  ScopedHandle& operator=(const ScopedHandle&) = delete;
  Handle value = PlatformFileOps::kInvalidHandle;

 private:
  PlatformFileOps& files_;
};

[[nodiscard]] StoreStatus map_status(FileStatus status) noexcept {
  switch (status) {
    case FileStatus::Ok: return StoreStatus::Ok;
    case FileStatus::Busy: return StoreStatus::Busy;
    case FileStatus::PermissionDenied: return StoreStatus::PermissionDenied;
    case FileStatus::NoSpace: return StoreStatus::NoSpace;
    case FileStatus::Symlink:
    case FileStatus::WrongType:
    case FileStatus::Insecure:
    case FileStatus::CrossDevice: return StoreStatus::UnsafeEntry;
    case FileStatus::Missing:
    case FileStatus::AlreadyExists:
    case FileStatus::Interrupted:
    case FileStatus::Unsupported:
    case FileStatus::IoError: return StoreStatus::IoFailure;
  }
  return StoreStatus::IoFailure;
}

[[nodiscard]] bool unsafe_status(FileStatus status) noexcept {
  return status == FileStatus::Symlink || status == FileStatus::WrongType ||
         status == FileStatus::Insecure || status == FileStatus::CrossDevice;
}

[[nodiscard]] std::uint64_t digest(std::span<const std::byte> bytes) noexcept {
  std::uint64_t value = UINT64_C(14695981039346656037);
  for (const std::byte byte : bytes) {
    value ^= static_cast<std::uint8_t>(byte);
    value *= UINT64_C(1099511628211);
  }
  return value;
}

void put_u16(std::byte* target, std::uint16_t value) noexcept {
  target[0] = static_cast<std::byte>(value & 0xffU);
  target[1] = static_cast<std::byte>((value >> 8U) & 0xffU);
}

void put_u32(std::byte* target, std::uint32_t value) noexcept {
  for (std::size_t index = 0; index < 4U; ++index)
    target[index] = static_cast<std::byte>((value >> (index * 8U)) & 0xffU);
}

void put_u64(std::byte* target, std::uint64_t value) noexcept {
  for (std::size_t index = 0; index < 8U; ++index)
    target[index] = static_cast<std::byte>((value >> (index * 8U)) & 0xffU);
}

[[nodiscard]] std::uint16_t get_u16(const std::byte* source) noexcept {
  return static_cast<std::uint16_t>(static_cast<std::uint8_t>(source[0])) |
         static_cast<std::uint16_t>(static_cast<std::uint8_t>(source[1]) << 8U);
}

[[nodiscard]] std::uint32_t get_u32(const std::byte* source) noexcept {
  std::uint32_t value = 0;
  for (std::size_t index = 0; index < 4U; ++index)
    value |= static_cast<std::uint32_t>(static_cast<std::uint8_t>(source[index]))
             << (index * 8U);
  return value;
}

[[nodiscard]] std::uint64_t get_u64(const std::byte* source) noexcept {
  std::uint64_t value = 0;
  for (std::size_t index = 0; index < 8U; ++index)
    value |= static_cast<std::uint64_t>(static_cast<std::uint8_t>(source[index]))
             << (index * 8U);
  return value;
}

[[nodiscard]] std::array<std::byte, kIntentBytes> encode_intent(
    const IntentRecord& intent) noexcept {
  std::array<std::byte, kIntentBytes> bytes{};
  bytes[0] = std::byte{'L'};
  bytes[1] = std::byte{'W'};
  bytes[2] = std::byte{'I'};
  bytes[3] = std::byte{'1'};
  put_u16(bytes.data() + 4U, 1U);
  put_u16(bytes.data() + 6U, 0U);
  put_u64(bytes.data() + 8U, intent.transaction);
  put_u32(bytes.data() + 16U, static_cast<std::uint32_t>(intent.new_size));
  put_u32(bytes.data() + 20U, static_cast<std::uint32_t>(intent.old_size));
  put_u64(bytes.data() + 24U, intent.new_digest);
  put_u64(bytes.data() + 32U, intent.old_digest);
  put_u64(bytes.data() + 40U, intent.new_identity);
  put_u64(bytes.data() + 48U, 0U);
  put_u64(bytes.data() + 56U, digest(std::span(bytes).first(56U)));
  return bytes;
}

[[nodiscard]] bool decode_intent(std::span<const std::byte> bytes,
                                 IntentRecord& intent) noexcept {
  if (bytes.size() != kIntentBytes || bytes[0] != std::byte{'L'} ||
      bytes[1] != std::byte{'W'} || bytes[2] != std::byte{'I'} ||
      bytes[3] != std::byte{'1'} || get_u16(bytes.data() + 4U) != 1U ||
      get_u16(bytes.data() + 6U) != 0U || get_u64(bytes.data() + 48U) != 0U ||
      get_u64(bytes.data() + 56U) != digest(bytes.first(56U)))
    return false;
  IntentRecord candidate{};
  candidate.state = IntentState::Valid;
  candidate.transaction = get_u64(bytes.data() + 8U);
  candidate.new_size = get_u32(bytes.data() + 16U);
  candidate.old_size = get_u32(bytes.data() + 20U);
  candidate.new_digest = get_u64(bytes.data() + 24U);
  candidate.old_digest = get_u64(bytes.data() + 32U);
  candidate.new_identity = get_u64(bytes.data() + 40U);
  if (candidate.transaction == 0U || candidate.new_size == 0U ||
      candidate.new_size > kMaximumStoredArtifactBytes ||
      candidate.new_digest == 0U ||
      (candidate.old_size == 0U) != (candidate.old_digest == 0U))
    return false;
  intent = candidate;
  return true;
}

[[nodiscard]] StoreStatus read_bytes(PlatformFileOps& files, Handle root,
                                     StoreEntry entry, std::size_t maximum,
                                     std::vector<std::byte>& bytes,
                                     FileStatus& open_status,
                                     const Cancellation* cancellation = nullptr) noexcept {
  try {
    if (cancellation != nullptr && cancellation->requested())
      return StoreStatus::Cancelled;
    ScopedHandle file(files);
    EntryMetadata metadata{};
    open_status = files.open_read(root, entry, file.value, metadata);
    if (open_status != FileStatus::Ok) return map_status(open_status);
    if (metadata.size > maximum) return StoreStatus::VerificationFailed;
    bytes.assign(static_cast<std::size_t>(metadata.size), std::byte{0});
    std::size_t offset = 0;
    while (offset < bytes.size()) {
      if (cancellation != nullptr && cancellation->requested())
        return StoreStatus::Cancelled;
      const std::size_t request =
          std::min(kIoChunkBytes, bytes.size() - offset);
      std::size_t transferred = 0;
      FileStatus status = files.read(file.value,
                                     std::span(bytes).subspan(offset, request),
                                     transferred);
      if (status == FileStatus::Interrupted) continue;
      if (status != FileStatus::Ok) return map_status(status);
      if (transferred == 0U || transferred > request)
        return StoreStatus::IoFailure;
      offset += transferred;
    }
    std::array<std::byte, 1> extra{};
    std::size_t transferred = 0;
    const FileStatus tail = files.read(file.value, extra, transferred);
    if (tail != FileStatus::Ok || transferred != 0U)
      return StoreStatus::VerificationFailed;
    if (cancellation != nullptr && cancellation->requested())
      return StoreStatus::Cancelled;
    return StoreStatus::Ok;
  } catch (const std::bad_alloc&) {
    return StoreStatus::AllocationFailure;
  } catch (...) {
    return StoreStatus::AllocationFailure;
  }
}

[[nodiscard]] StoreStatus inspect_artifact(PlatformFileOps& files,
                                           ArtifactVerifier& verifier,
                                           Handle root, StoreEntry entry,
                                           ArtifactRecord& record) noexcept {
  std::vector<std::byte> bytes;
  FileStatus opened = FileStatus::Ok;
  const StoreStatus read = read_bytes(files, root, entry,
                                      kMaximumStoredArtifactBytes, bytes, opened);
  if (opened == FileStatus::Missing) {
    record = ArtifactRecord{};
    return StoreStatus::Ok;
  }
  if (unsafe_status(opened)) {
    record.state = ArtifactState::Unsafe;
    return StoreStatus::UnsafeEntry;
  }
  if (read != StoreStatus::Ok) {
    record.state = read == StoreStatus::VerificationFailed
                       ? ArtifactState::Invalid
                       : ArtifactState::IoFailure;
    return read;
  }
  VerifiedArtifact verified{};
  record.size = bytes.size();
  record.storage_digest = digest(bytes);
  if (!verifier.verify(bytes, verified)) {
    record.state = ArtifactState::Invalid;
    return StoreStatus::VerificationFailed;
  }
  record.state = ArtifactState::Verified;
  record.identity = verified.identity;
  return StoreStatus::Ok;
}

[[nodiscard]] StoreStatus inspect_intent(PlatformFileOps& files, Handle root,
                                         IntentRecord& record) noexcept {
  std::vector<std::byte> bytes;
  FileStatus opened = FileStatus::Ok;
  const StoreStatus read = read_bytes(files, root, StoreEntry::Intent,
                                      kIntentBytes, bytes, opened);
  if (opened == FileStatus::Missing) {
    record = IntentRecord{};
    return StoreStatus::Ok;
  }
  if (unsafe_status(opened)) {
    record.state = IntentState::Unsafe;
    return StoreStatus::UnsafeEntry;
  }
  if (read != StoreStatus::Ok || !decode_intent(bytes, record)) {
    record.state = read == StoreStatus::IoFailure ? IntentState::IoFailure
                                                   : IntentState::Invalid;
    return read == StoreStatus::IoFailure ? read : StoreStatus::VerificationFailed;
  }
  return StoreStatus::Ok;
}

[[nodiscard]] bool artifact_matches(const ArtifactRecord& artifact,
                                    std::uint64_t size,
                                    std::uint64_t expected_digest) noexcept {
  return artifact.state == ArtifactState::Verified && artifact.size == size &&
         artifact.storage_digest == expected_digest;
}

[[nodiscard]] bool entry_present(PlatformFileOps& files, Handle root,
                                 StoreEntry entry, bool& unsafe) noexcept {
  ScopedHandle handle(files);
  EntryMetadata metadata{};
  const FileStatus status = files.open_read(root, entry, handle.value, metadata);
  unsafe = unsafe_status(status);
  return status != FileStatus::Missing;
}

void classify_stability(StoreInventory& inventory) noexcept {
  const bool pending_missing = inventory.pending.state == ArtifactState::Missing;
  if (inventory.intent.state == IntentState::Valid) {
    const bool current_is_new =
        artifact_matches(inventory.current, inventory.intent.new_size,
                         inventory.intent.new_digest) &&
        inventory.current.identity == inventory.intent.new_identity;
    const bool prior_retained =
        inventory.intent.old_size == 0U ||
        artifact_matches(inventory.previous, inventory.intent.old_size,
                         inventory.intent.old_digest);
    inventory.stable = current_is_new && prior_retained && pending_missing &&
                       !inventory.intent_pending_present;
  } else if (inventory.intent.state == IntentState::Missing) {
    const bool current_ok = inventory.current.state == ArtifactState::Missing ||
                            inventory.current.state == ArtifactState::Verified;
    const bool previous_ok = inventory.previous.state == ArtifactState::Missing ||
                             inventory.previous.state == ArtifactState::Verified;
    inventory.stable = current_ok && previous_ok && pending_missing &&
                       !inventory.intent_pending_present;
  }
  inventory.recovery_required = !inventory.stable;
}

[[nodiscard]] StoreStatus inspect_locked(PlatformFileOps& files,
                                         ArtifactVerifier& verifier, Handle root,
                                         StoreInventory& inventory) noexcept {
  inventory = StoreInventory{};
  StoreStatus worst = StoreStatus::Ok;
  const auto combine = [&worst](StoreStatus status) noexcept {
    if (status == StoreStatus::UnsafeEntry) worst = status;
    else if (worst != StoreStatus::UnsafeEntry && status != StoreStatus::Ok &&
             status != StoreStatus::VerificationFailed)
      worst = status;
  };
  combine(inspect_artifact(files, verifier, root, StoreEntry::Current,
                           inventory.current));
  combine(inspect_artifact(files, verifier, root, StoreEntry::Previous,
                           inventory.previous));
  combine(inspect_artifact(files, verifier, root, StoreEntry::Pending,
                           inventory.pending));
  combine(inspect_intent(files, root, inventory.intent));
  bool unsafe = false;
  inventory.intent_pending_present =
      entry_present(files, root, StoreEntry::IntentPending, unsafe);
  if (unsafe) worst = StoreStatus::UnsafeEntry;
  classify_stability(inventory);
  return worst;
}

[[nodiscard]] StoreStatus write_all(PlatformFileOps& files, Handle file,
                                    std::span<const std::byte> bytes,
                                    const Cancellation* cancellation,
                                    bool honor_cancellation,
                                    std::uint64_t& written) noexcept {
  std::size_t offset = 0;
  while (offset < bytes.size()) {
    if (honor_cancellation && cancellation != nullptr &&
        cancellation->requested())
      return StoreStatus::Cancelled;
    const std::size_t request = std::min(kIoChunkBytes, bytes.size() - offset);
    std::size_t transferred = 0;
    const FileStatus status = files.write(
        file, bytes.subspan(offset, request), transferred);
    if (status == FileStatus::Interrupted) continue;
    if (status != FileStatus::Ok) return map_status(status);
    if (transferred == 0U || transferred > request) return StoreStatus::IoFailure;
    offset += transferred;
    written += transferred;
  }
  return StoreStatus::Ok;
}

[[nodiscard]] StoreStatus remove_entries(
    PlatformFileOps& files, Handle root,
    std::span<const StoreEntry> entries) noexcept {
  bool changed = false;
  for (const StoreEntry entry : entries) {
    const FileStatus status = files.remove(root, entry);
    if (status == FileStatus::Missing) continue;
    if (status != FileStatus::Ok) return map_status(status);
    changed = true;
  }
  if (!changed) return StoreStatus::Ok;
  return map_status(files.sync_directory(root));
}

[[nodiscard]] StoreStatus sync_replace(PlatformFileOps& files, Handle root,
                                       StoreEntry source,
                                       StoreEntry destination) noexcept {
  const FileStatus renamed = files.replace(root, source, destination);
  if (renamed != FileStatus::Ok) return map_status(renamed);
  return map_status(files.sync_directory(root));
}

[[nodiscard]] StoreStatus write_new_file(PlatformFileOps& files, Handle root,
                                         StoreEntry entry,
                                         std::span<const std::byte> bytes,
                                         const Cancellation* cancellation,
                                         bool honor_cancellation,
                                         std::uint64_t& written) noexcept {
  ScopedHandle file(files);
  const FileStatus created = files.create_exclusive(root, entry, file.value);
  if (created != FileStatus::Ok) return map_status(created);
  const StoreStatus write = write_all(files, file.value, bytes, cancellation,
                                      honor_cancellation, written);
  if (write != StoreStatus::Ok) return write;
  const FileStatus synced = files.sync_file(file.value);
  if (synced != FileStatus::Ok) return map_status(synced);
  files.close(file.value);
  return map_status(files.sync_directory(root));
}

[[nodiscard]] StoreStatus verify_expected(PlatformFileOps& files,
                                          ArtifactVerifier& verifier,
                                          Handle root, StoreEntry entry,
                                          const ArtifactRecord& expected) noexcept {
  ArtifactRecord actual{};
  const StoreStatus status = inspect_artifact(files, verifier, root, entry, actual);
  return status == StoreStatus::Ok &&
                 artifact_matches(actual, expected.size, expected.storage_digest) &&
                 actual.identity == expected.identity
             ? StoreStatus::Ok
             : StoreStatus::VerificationFailed;
}

[[nodiscard]] StoreStatus copy_verified(PlatformFileOps& files,
                                        ArtifactVerifier& verifier, Handle root,
                                        StoreEntry source,
                                        const ArtifactRecord& expected) noexcept {
  std::vector<std::byte> bytes;
  FileStatus opened = FileStatus::Ok;
  StoreStatus status = read_bytes(files, root, source,
                                  kMaximumStoredArtifactBytes, bytes, opened);
  if (status != StoreStatus::Ok) return status;
  VerifiedArtifact verified{};
  if (!verifier.verify(bytes, verified) || digest(bytes) != expected.storage_digest ||
      bytes.size() != expected.size || verified.identity != expected.identity)
    return StoreStatus::VerificationFailed;
  constexpr std::array cleanup = {StoreEntry::Pending};
  status = remove_entries(files, root, cleanup);
  if (status != StoreStatus::Ok) return status;
  std::uint64_t ignored = 0;
  status = write_new_file(files, root, StoreEntry::Pending, bytes, nullptr,
                          false, ignored);
  if (status != StoreStatus::Ok) return status;
  status = verify_expected(files, verifier, root, StoreEntry::Pending, expected);
  if (status != StoreStatus::Ok) return status;
  return sync_replace(files, root, StoreEntry::Pending, StoreEntry::Current);
}

}  // namespace

bool ResumableSaveArtifactVerifier::verify(
    std::span<const std::byte> bytes, VerifiedArtifact& result) noexcept {
  ResumableSave decoded{};
  if (decode_resumable_save(bytes, decoded) != ArtifactError::None) return false;
  result.identity = decoded.base_state.state_digest;
  return result.identity != 0U;
}

StoreStatus AtomicStore::inspect(Handle root, StoreInventory& result) noexcept {
  if (root == PlatformFileOps::kInvalidHandle) return StoreStatus::InvalidArgument;
  ScopedHandle lock(files_);
  const FileStatus locked = files_.acquire_lock(root, lock.value);
  if (locked != FileStatus::Ok) return map_status(locked);
  const StoreStatus inspected = inspect_locked(files_, verifier_, root, result);
  if (inspected == StoreStatus::UnsafeEntry || inspected == StoreStatus::IoFailure ||
      inspected == StoreStatus::AllocationFailure)
    return inspected;
  if (result.recovery_required) return StoreStatus::RecoveryRequired;
  return result.current.state == ArtifactState::Missing ? StoreStatus::Empty
                                                        : StoreStatus::Ok;
}

StoreStatus AtomicStore::persist(Handle root, std::span<const std::byte> artifact,
                                 CommitReceipt& receipt) noexcept {
  receipt = CommitReceipt{};
  if (root == PlatformFileOps::kInvalidHandle || artifact.empty() ||
      artifact.size() > kMaximumStoredArtifactBytes)
    return StoreStatus::InvalidArgument;
  VerifiedArtifact verified{};
  if (!verifier_.verify(artifact, verified)) return StoreStatus::VerificationFailed;

  ScopedHandle lock(files_);
  const FileStatus locked = files_.acquire_lock(root, lock.value);
  if (locked != FileStatus::Ok) return map_status(locked);
  StoreInventory inventory{};
  const StoreStatus inspected = inspect_locked(files_, verifier_, root, inventory);
  if (inspected == StoreStatus::UnsafeEntry || inspected == StoreStatus::IoFailure ||
      inspected == StoreStatus::AllocationFailure)
    return inspected;
  if (!inventory.stable) return StoreStatus::RecoveryRequired;
  if (cancellation_ != nullptr && cancellation_->requested())
    return StoreStatus::Cancelled;

  ArtifactRecord next{};
  next.state = ArtifactState::Verified;
  next.size = artifact.size();
  next.storage_digest = digest(artifact);
  next.identity = verified.identity;
  std::uint64_t written = 0;
  StoreStatus status = write_new_file(files_, root, StoreEntry::Pending, artifact,
                                      cancellation_, true, written);
  if (status != StoreStatus::Ok) {
    constexpr std::array cleanup = {StoreEntry::Pending};
    const StoreStatus cleaned = remove_entries(files_, root, cleanup);
    if (cleaned != StoreStatus::Ok) return cleaned;
    return status;
  }
  status = verify_expected(files_, verifier_, root, StoreEntry::Pending, next);
  if (status != StoreStatus::Ok) {
    constexpr std::array cleanup = {StoreEntry::Pending};
    const StoreStatus cleaned = remove_entries(files_, root, cleanup);
    if (cleaned != StoreStatus::Ok) return cleaned;
    return status;
  }
  if (cancellation_ != nullptr && cancellation_->requested()) {
    constexpr std::array cleanup = {StoreEntry::Pending};
    const StoreStatus cleaned = remove_entries(files_, root, cleanup);
    if (cleaned != StoreStatus::Ok) return cleaned;
    return StoreStatus::Cancelled;
  }

  IntentRecord intent{};
  intent.state = IntentState::Valid;
  intent.transaction = inventory.intent.state == IntentState::Valid
                           ? inventory.intent.transaction + 1U
                           : 1U;
  if (intent.transaction == 0U) intent.transaction = 1U;
  intent.new_size = next.size;
  intent.new_digest = next.storage_digest;
  intent.new_identity = next.identity;
  if (inventory.current.state == ArtifactState::Verified) {
    intent.old_size = inventory.current.size;
    intent.old_digest = inventory.current.storage_digest;
  }
  const auto encoded_intent = encode_intent(intent);
  status = write_new_file(files_, root, StoreEntry::IntentPending, encoded_intent,
                          cancellation_, true, written);
  if (status != StoreStatus::Ok) {
    constexpr std::array cleanup = {StoreEntry::Pending,
                                    StoreEntry::IntentPending};
    const StoreStatus cleaned = remove_entries(files_, root, cleanup);
    if (cleaned != StoreStatus::Ok) return cleaned;
    return status;
  }
  IntentRecord checked_intent{};
  const StoreStatus checked = inspect_intent(files_, root, checked_intent);
  (void)checked;
  // Verify the temporary journal directly because inspect_intent addresses the
  // committed journal name.
  std::vector<std::byte> journal_bytes;
  FileStatus journal_open = FileStatus::Ok;
  status = read_bytes(files_, root, StoreEntry::IntentPending, kIntentBytes,
                      journal_bytes, journal_open);
  IntentRecord journal_candidate{};
  if (status != StoreStatus::Ok || !decode_intent(journal_bytes, journal_candidate) ||
      journal_candidate.transaction != intent.transaction ||
      journal_candidate.new_digest != intent.new_digest) {
    constexpr std::array cleanup = {StoreEntry::Pending,
                                    StoreEntry::IntentPending};
    const StoreStatus cleaned = remove_entries(files_, root, cleanup);
    if (cleaned != StoreStatus::Ok) return cleaned;
    return StoreStatus::VerificationFailed;
  }
  status = sync_replace(files_, root, StoreEntry::IntentPending, StoreEntry::Intent);
  if (status != StoreStatus::Ok) return StoreStatus::RecoveryRequired;

  const bool cancelled_after_intent =
      cancellation_ != nullptr && cancellation_->requested();
  if (inventory.current.state == ArtifactState::Verified) {
    status = sync_replace(files_, root, StoreEntry::Current, StoreEntry::Previous);
    if (status != StoreStatus::Ok) return StoreStatus::RecoveryRequired;
  }
  status = sync_replace(files_, root, StoreEntry::Pending, StoreEntry::Current);
  if (status != StoreStatus::Ok) return StoreStatus::RecoveryRequired;
  status = verify_expected(files_, verifier_, root, StoreEntry::Current, next);
  if (status != StoreStatus::Ok) return StoreStatus::RecoveryRequired;

  receipt.transaction = intent.transaction;
  receipt.new_digest = next.storage_digest;
  receipt.previous_digest = intent.old_digest;
  receipt.bytes_written = written;
  receipt.cancellation_deferred = cancelled_after_intent;
  return StoreStatus::Ok;
}

StoreStatus AtomicStore::load_current(Handle root, std::vector<std::byte>& artifact,
                                      VerifiedArtifact& receipt) noexcept {
  if (root == PlatformFileOps::kInvalidHandle) return StoreStatus::InvalidArgument;
  if (cancellation_ != nullptr && cancellation_->requested())
    return StoreStatus::Cancelled;
  ScopedHandle lock(files_);
  const FileStatus locked = files_.acquire_lock(root, lock.value);
  if (locked != FileStatus::Ok) return map_status(locked);
  if (cancellation_ != nullptr && cancellation_->requested())
    return StoreStatus::Cancelled;

  StoreInventory inventory{};
  const StoreStatus inspected = inspect_locked(files_, verifier_, root, inventory);
  if (inspected == StoreStatus::UnsafeEntry || inspected == StoreStatus::IoFailure ||
      inspected == StoreStatus::AllocationFailure)
    return inspected;
  if (inventory.recovery_required) {
    const bool isolated_invalid_current =
        inventory.current.state == ArtifactState::Invalid &&
        inventory.previous.state == ArtifactState::Missing &&
        inventory.pending.state == ArtifactState::Missing &&
        inventory.intent.state == IntentState::Missing &&
        !inventory.intent_pending_present;
    return isolated_invalid_current ? StoreStatus::VerificationFailed
                                    : StoreStatus::RecoveryRequired;
  }
  if (inventory.current.state == ArtifactState::Missing) return StoreStatus::Empty;

  std::vector<std::byte> candidate;
  FileStatus opened = FileStatus::Ok;
  const StoreStatus read = read_bytes(files_, root, StoreEntry::Current,
                                      kMaximumStoredArtifactBytes, candidate, opened,
                                      cancellation_);
  if (opened == FileStatus::Missing) return StoreStatus::Empty;
  if (unsafe_status(opened)) return StoreStatus::UnsafeEntry;
  if (read != StoreStatus::Ok) return read;
  if (cancellation_ != nullptr && cancellation_->requested())
    return StoreStatus::Cancelled;
  VerifiedArtifact verified{};
  if (!verifier_.verify(candidate, verified)) return StoreStatus::VerificationFailed;
  if (verified.identity == 0U) return StoreStatus::VerificationFailed;
  if (cancellation_ != nullptr && cancellation_->requested())
    return StoreStatus::Cancelled;
  artifact = std::move(candidate);
  receipt = verified;
  return StoreStatus::Ok;
}

StoreStatus AtomicStore::recover(Handle root, RecoveryReceipt& receipt) noexcept {
  receipt = RecoveryReceipt{};
  if (root == PlatformFileOps::kInvalidHandle) return StoreStatus::InvalidArgument;
  ScopedHandle lock(files_);
  const FileStatus locked = files_.acquire_lock(root, lock.value);
  if (locked != FileStatus::Ok) return map_status(locked);
  StoreInventory inventory{};
  const StoreStatus inspected = inspect_locked(files_, verifier_, root, inventory);
  if (inspected == StoreStatus::UnsafeEntry || inspected == StoreStatus::IoFailure ||
      inspected == StoreStatus::AllocationFailure)
    return inspected;
  if (inventory.intent.state == IntentState::Unsafe)
    return StoreStatus::UnsafeEntry;

  const auto cleanup_transients = [&]() noexcept {
    constexpr std::array entries = {StoreEntry::Pending,
                                    StoreEntry::IntentPending};
    return remove_entries(files_, root, entries);
  };
  const auto finish = [&](RecoveryAction action, std::uint64_t selected_digest,
                          bool previous_retained) noexcept {
    StoreInventory stable{};
    const StoreStatus checked = inspect_locked(files_, verifier_, root, stable);
    if (checked == StoreStatus::UnsafeEntry || checked == StoreStatus::IoFailure ||
        checked == StoreStatus::AllocationFailure)
      return checked;
    if (!stable.stable ||
        (selected_digest != 0U &&
         (stable.current.state != ArtifactState::Verified ||
          stable.current.storage_digest != selected_digest)))
      return StoreStatus::RecoveryRequired;
    receipt.action = action;
    receipt.selected_digest = selected_digest;
    receipt.previous_retained = previous_retained;
    return stable.current.state == ArtifactState::Missing ? StoreStatus::Empty
                                                           : StoreStatus::Ok;
  };

  if (inventory.intent.state == IntentState::Valid) {
    const IntentRecord& intent = inventory.intent;
    const bool current_new =
        artifact_matches(inventory.current, intent.new_size, intent.new_digest) &&
        inventory.current.identity == intent.new_identity;
    const bool pending_new =
        artifact_matches(inventory.pending, intent.new_size, intent.new_digest) &&
        inventory.pending.identity == intent.new_identity;
    const bool current_old =
        artifact_matches(inventory.current, intent.old_size, intent.old_digest);
    const bool previous_old =
        artifact_matches(inventory.previous, intent.old_size, intent.old_digest);

    if (current_new) {
      StoreStatus status = cleanup_transients();
      if (status != StoreStatus::Ok) return status;
      if (intent.old_size != 0U && !previous_old) {
        constexpr std::array remove_intent = {StoreEntry::Intent};
        status = remove_entries(files_, root, remove_intent);
        if (status != StoreStatus::Ok) return status;
      }
      return finish(RecoveryAction::FinalizedNew, intent.new_digest,
                    intent.old_size == 0U || previous_old);
    }
    if (pending_new) {
      StoreStatus status = StoreStatus::Unrecoverable;
      if (intent.old_size == 0U &&
          inventory.current.state == ArtifactState::Missing) {
        status = sync_replace(files_, root, StoreEntry::Pending,
                              StoreEntry::Current);
      } else if (current_old) {
        status = sync_replace(files_, root, StoreEntry::Current,
                              StoreEntry::Previous);
        if (status == StoreStatus::Ok)
          status = sync_replace(files_, root, StoreEntry::Pending,
                                StoreEntry::Current);
      } else if (previous_old &&
                 inventory.current.state != ArtifactState::Unsafe) {
        status = sync_replace(files_, root, StoreEntry::Pending,
                              StoreEntry::Current);
      }
      if (status != StoreStatus::Ok) return status;
      ArtifactRecord expected{.state = ArtifactState::Verified,
                              .size = intent.new_size,
                              .storage_digest = intent.new_digest,
                              .identity = intent.new_identity};
      status = verify_expected(files_, verifier_, root, StoreEntry::Current,
                               expected);
      if (status != StoreStatus::Ok) return StoreStatus::RecoveryRequired;
      constexpr std::array cleanup = {StoreEntry::IntentPending};
      status = remove_entries(files_, root, cleanup);
      if (status != StoreStatus::Ok) return status;
      return finish(RecoveryAction::PublishedPending, intent.new_digest,
                    intent.old_size == 0U || current_old || previous_old);
    }
    if (intent.old_size == 0U) {
      if (inventory.current.state != ArtifactState::Missing)
        return StoreStatus::Unrecoverable;
      StoreStatus status = cleanup_transients();
      if (status != StoreStatus::Ok) return status;
      constexpr std::array remove_intent = {StoreEntry::Intent};
      status = remove_entries(files_, root, remove_intent);
      if (status != StoreStatus::Ok) return status;
      return finish(RecoveryAction::RemovedOrphan, 0U, false);
    }
    if (current_old) {
      StoreStatus status = cleanup_transients();
      if (status != StoreStatus::Ok) return status;
      constexpr std::array remove_intent = {StoreEntry::Intent};
      status = remove_entries(files_, root, remove_intent);
      if (status != StoreStatus::Ok) return status;
      return finish(RecoveryAction::RolledBackOldCurrent, intent.old_digest,
                    true);
    }
    if (previous_old) {
      StoreStatus status = copy_verified(files_, verifier_, root,
                                         StoreEntry::Previous,
                                         inventory.previous);
      if (status != StoreStatus::Ok) return status;
      constexpr std::array cleanup = {StoreEntry::Intent,
                                      StoreEntry::IntentPending};
      status = remove_entries(files_, root, cleanup);
      if (status != StoreStatus::Ok) return status;
      return finish(RecoveryAction::RestoredPrevious, intent.old_digest, true);
    }
    return StoreStatus::Unrecoverable;
  }

  if (inventory.current.state == ArtifactState::Verified) {
    constexpr std::array cleanup = {StoreEntry::Pending,
                                    StoreEntry::IntentPending,
                                    StoreEntry::Intent};
    const StoreStatus status = remove_entries(files_, root, cleanup);
    if (status != StoreStatus::Ok) return status;
    return finish(RecoveryAction::RemovedOrphan,
                  inventory.current.storage_digest,
                  inventory.previous.state == ArtifactState::Verified);
  }
  if (inventory.previous.state == ArtifactState::Verified &&
      inventory.current.state != ArtifactState::Unsafe) {
    StoreStatus status = copy_verified(files_, verifier_, root,
                                       StoreEntry::Previous,
                                       inventory.previous);
    if (status != StoreStatus::Ok) return status;
    constexpr std::array cleanup = {StoreEntry::Intent,
                                    StoreEntry::IntentPending};
    status = remove_entries(files_, root, cleanup);
    if (status != StoreStatus::Ok) return status;
    return finish(RecoveryAction::RestoredPrevious,
                  inventory.previous.storage_digest, true);
  }
  if (inventory.current.state == ArtifactState::Missing &&
      inventory.previous.state == ArtifactState::Missing) {
    constexpr std::array cleanup = {StoreEntry::Pending,
                                    StoreEntry::IntentPending,
                                    StoreEntry::Intent};
    const StoreStatus status = remove_entries(files_, root, cleanup);
    if (status != StoreStatus::Ok) return status;
    return finish(RecoveryAction::RemovedOrphan, 0U, false);
  }
  return StoreStatus::Unrecoverable;
}

}  // namespace latticewake::persistence::atomic_store
