#include "persistence/atomic_store/d6_atomic_store_v1.hpp"

#include "persistence/artifact.hpp"
#include "sim/progression/d6/v1/product_trust/d6_product_trust_composition_v1.hpp"
#include "sim/tick/simulation.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <new>
#include <optional>
#include <utility>

namespace latticewake::persistence::atomic_store {
namespace {

using Handle = PlatformFileOps::Handle;
constexpr std::size_t kD6IntentBytesV1 = 64U;

class ScopedHandle final {
public:
  explicit ScopedHandle(PlatformFileOps &files) noexcept : files_(files) {}
  ~ScopedHandle() { files_.close(value); }
  ScopedHandle(const ScopedHandle &) = delete;
  ScopedHandle &operator=(const ScopedHandle &) = delete;
  Handle value = PlatformFileOps::kInvalidHandle;

private:
  PlatformFileOps &files_;
};

[[nodiscard]] StoreStatus map_status(FileStatus status) noexcept {
  switch (status) {
  case FileStatus::Ok:
    return StoreStatus::Ok;
  case FileStatus::Busy:
    return StoreStatus::Busy;
  case FileStatus::PermissionDenied:
    return StoreStatus::PermissionDenied;
  case FileStatus::NoSpace:
    return StoreStatus::NoSpace;
  case FileStatus::Symlink:
  case FileStatus::WrongType:
  case FileStatus::Insecure:
  case FileStatus::CrossDevice:
    return StoreStatus::UnsafeEntry;
  case FileStatus::Missing:
  case FileStatus::AlreadyExists:
  case FileStatus::Interrupted:
  case FileStatus::Unsupported:
  case FileStatus::IoError:
    return StoreStatus::IoFailure;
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

void put_u16(std::byte *target, std::uint16_t value) noexcept {
  target[0] = static_cast<std::byte>(value & 0xffU);
  target[1] = static_cast<std::byte>((value >> 8U) & 0xffU);
}
void put_u32(std::byte *target, std::uint32_t value) noexcept {
  for (std::size_t index = 0U; index < 4U; ++index)
    target[index] = static_cast<std::byte>((value >> (index * 8U)) & 0xffU);
}
void put_u64(std::byte *target, std::uint64_t value) noexcept {
  for (std::size_t index = 0U; index < 8U; ++index)
    target[index] = static_cast<std::byte>((value >> (index * 8U)) & 0xffU);
}
[[nodiscard]] std::uint16_t get_u16(const std::byte *source) noexcept {
  return static_cast<std::uint16_t>(static_cast<std::uint8_t>(source[0])) |
         static_cast<std::uint16_t>(static_cast<std::uint8_t>(source[1]) << 8U);
}
[[nodiscard]] std::uint32_t get_u32(const std::byte *source) noexcept {
  std::uint32_t value = 0U;
  for (std::size_t index = 0U; index < 4U; ++index)
    value |=
        static_cast<std::uint32_t>(static_cast<std::uint8_t>(source[index]))
        << (index * 8U);
  return value;
}
[[nodiscard]] std::uint64_t get_u64(const std::byte *source) noexcept {
  std::uint64_t value = 0U;
  for (std::size_t index = 0U; index < 8U; ++index)
    value |=
        static_cast<std::uint64_t>(static_cast<std::uint8_t>(source[index]))
        << (index * 8U);
  return value;
}

[[nodiscard]] std::array<std::byte, kD6IntentBytesV1>
encode_intent(const IntentRecord &intent) noexcept {
  std::array<std::byte, kD6IntentBytesV1> bytes{};
  bytes[0] = std::byte{'L'};
  bytes[1] = std::byte{'W'};
  bytes[2] = std::byte{'I'};
  bytes[3] = std::byte{'6'};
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
                                 IntentRecord &intent) noexcept {
  if (bytes.size() != kD6IntentBytesV1 || bytes[0] != std::byte{'L'} ||
      bytes[1] != std::byte{'W'} || bytes[2] != std::byte{'I'} ||
      bytes[3] != std::byte{'6'} || get_u16(bytes.data() + 4U) != 1U ||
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
      candidate.new_size > kMaximumD6StoredArtifactBytesV1 ||
      candidate.new_digest == 0U || candidate.new_identity == 0U ||
      ((candidate.old_size == 0U) != (candidate.old_digest == 0U)))
    return false;
  intent = candidate;
  return true;
}

[[nodiscard]] StoreStatus
read_bytes(PlatformFileOps &files, Handle root, StoreEntry entry,
           std::size_t maximum, std::vector<std::byte> &bytes,
           FileStatus &open_status,
           const Cancellation *cancellation = nullptr) noexcept {
  try {
    if (cancellation != nullptr && cancellation->requested())
      return StoreStatus::Cancelled;
    ScopedHandle file(files);
    EntryMetadata metadata{};
    open_status = files.open_read(root, entry, file.value, metadata);
    if (open_status != FileStatus::Ok)
      return map_status(open_status);
    if (metadata.size == 0U || metadata.size > maximum)
      return StoreStatus::VerificationFailed;
    bytes.assign(static_cast<std::size_t>(metadata.size), std::byte{0});
    std::size_t offset = 0U;
    while (offset < bytes.size()) {
      if (cancellation != nullptr && cancellation->requested())
        return StoreStatus::Cancelled;
      const std::size_t request =
          std::min(kIoChunkBytes, bytes.size() - offset);
      std::size_t transferred = 0U;
      const FileStatus status = files.read(
          file.value, std::span(bytes).subspan(offset, request), transferred);
      if (status == FileStatus::Interrupted)
        continue;
      if (status != FileStatus::Ok)
        return map_status(status);
      if (transferred == 0U || transferred > request)
        return StoreStatus::IoFailure;
      offset += transferred;
    }
    std::array<std::byte, 1U> extra{};
    std::size_t transferred = 0U;
    const FileStatus tail = files.read(file.value, extra, transferred);
    if (tail != FileStatus::Ok || transferred != 0U)
      return StoreStatus::VerificationFailed;
    if (cancellation != nullptr && cancellation->requested())
      return StoreStatus::Cancelled;
    return StoreStatus::Ok;
  } catch (const std::bad_alloc &) {
    return StoreStatus::AllocationFailure;
  } catch (...) {
    return StoreStatus::AllocationFailure;
  }
}

[[nodiscard]] StoreStatus inspect_artifact(PlatformFileOps &files,
                                           ArtifactVerifier &verifier,
                                           Handle root, StoreEntry entry,
                                           ArtifactRecord &record) noexcept {
  std::vector<std::byte> bytes;
  FileStatus opened = FileStatus::Ok;
  const StoreStatus read = read_bytes(
      files, root, entry, kMaximumD6StoredArtifactBytesV1, bytes, opened);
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
  if (!verifier.verify(bytes, verified) || verified.identity == 0U) {
    record.state = ArtifactState::Invalid;
    return StoreStatus::VerificationFailed;
  }
  record.state = ArtifactState::Verified;
  record.identity = verified.identity;
  return StoreStatus::Ok;
}

[[nodiscard]] StoreStatus inspect_intent(PlatformFileOps &files, Handle root,
                                         StoreEntry entry,
                                         IntentRecord &record) noexcept {
  std::vector<std::byte> bytes;
  FileStatus opened = FileStatus::Ok;
  const StoreStatus read =
      read_bytes(files, root, entry, kD6IntentBytesV1, bytes, opened);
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
    return read == StoreStatus::IoFailure ? read
                                          : StoreStatus::VerificationFailed;
  }
  return StoreStatus::Ok;
}

[[nodiscard]] bool matches(const ArtifactRecord &artifact, std::uint64_t size,
                           std::uint64_t expected_digest) noexcept {
  return artifact.state == ArtifactState::Verified && artifact.size == size &&
         artifact.storage_digest == expected_digest;
}

[[nodiscard]] bool entry_present(PlatformFileOps &files, Handle root,
                                 StoreEntry entry, bool &unsafe) noexcept {
  ScopedHandle handle(files);
  EntryMetadata metadata{};
  const FileStatus status =
      files.open_read(root, entry, handle.value, metadata);
  unsafe = unsafe_status(status);
  return status != FileStatus::Missing;
}

void classify(StoreInventory &inventory) noexcept {
  const bool pending_missing =
      inventory.pending.state == ArtifactState::Missing;
  if (inventory.intent.state == IntentState::Valid) {
    const bool current_new =
        matches(inventory.current, inventory.intent.new_size,
                inventory.intent.new_digest) &&
        inventory.current.identity == inventory.intent.new_identity;
    const bool prior = inventory.intent.old_size == 0U ||
                       matches(inventory.previous, inventory.intent.old_size,
                               inventory.intent.old_digest);
    inventory.stable = current_new && prior && pending_missing &&
                       !inventory.intent_pending_present;
  } else if (inventory.intent.state == IntentState::Missing) {
    inventory.stable = (inventory.current.state == ArtifactState::Missing ||
                        inventory.current.state == ArtifactState::Verified) &&
                       (inventory.previous.state == ArtifactState::Missing ||
                        inventory.previous.state == ArtifactState::Verified) &&
                       pending_missing && !inventory.intent_pending_present;
  }
  inventory.recovery_required = !inventory.stable;
}

[[nodiscard]] StoreStatus inspect_locked(PlatformFileOps &files,
                                         ArtifactVerifier &verifier,
                                         Handle root,
                                         StoreInventory &inventory) noexcept {
  inventory = StoreInventory{};
  StoreStatus worst = StoreStatus::Ok;
  const auto combine = [&worst](StoreStatus status) noexcept {
    if (status == StoreStatus::UnsafeEntry)
      worst = status;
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
  combine(inspect_intent(files, root, StoreEntry::Intent, inventory.intent));
  bool unsafe = false;
  inventory.intent_pending_present =
      entry_present(files, root, StoreEntry::IntentPending, unsafe);
  if (unsafe)
    worst = StoreStatus::UnsafeEntry;
  classify(inventory);
  return worst;
}

[[nodiscard]] StoreStatus write_all(PlatformFileOps &files, Handle file,
                                    std::span<const std::byte> bytes,
                                    const Cancellation *cancellation,
                                    bool honor_cancellation,
                                    std::uint64_t &written) noexcept {
  std::size_t offset = 0U;
  while (offset < bytes.size()) {
    if (honor_cancellation && cancellation != nullptr &&
        cancellation->requested())
      return StoreStatus::Cancelled;
    const std::size_t request = std::min(kIoChunkBytes, bytes.size() - offset);
    std::size_t transferred = 0U;
    const FileStatus status =
        files.write(file, bytes.subspan(offset, request), transferred);
    if (status == FileStatus::Interrupted)
      continue;
    if (status != FileStatus::Ok)
      return map_status(status);
    if (transferred == 0U || transferred > request)
      return StoreStatus::IoFailure;
    offset += transferred;
    written += transferred;
  }
  return StoreStatus::Ok;
}

[[nodiscard]] StoreStatus
remove_entries(PlatformFileOps &files, Handle root,
               std::span<const StoreEntry> entries) noexcept {
  bool changed = false;
  for (const StoreEntry entry : entries) {
    const FileStatus status = files.remove(root, entry);
    if (status == FileStatus::Missing)
      continue;
    if (status != FileStatus::Ok)
      return map_status(status);
    changed = true;
  }
  return !changed ? StoreStatus::Ok : map_status(files.sync_directory(root));
}

[[nodiscard]] StoreStatus sync_replace(PlatformFileOps &files, Handle root,
                                       StoreEntry source,
                                       StoreEntry destination) noexcept {
  const FileStatus status = files.replace(root, source, destination);
  return status == FileStatus::Ok ? map_status(files.sync_directory(root))
                                  : map_status(status);
}

[[nodiscard]] StoreStatus write_new_file(PlatformFileOps &files, Handle root,
                                         StoreEntry entry,
                                         std::span<const std::byte> bytes,
                                         const Cancellation *cancellation,
                                         bool honor_cancellation,
                                         std::uint64_t &written) noexcept {
  ScopedHandle file(files);
  const FileStatus created = files.create_exclusive(root, entry, file.value);
  if (created != FileStatus::Ok)
    return map_status(created);
  const StoreStatus write = write_all(files, file.value, bytes, cancellation,
                                      honor_cancellation, written);
  if (write != StoreStatus::Ok)
    return write;
  const FileStatus synced = files.sync_file(file.value);
  if (synced != FileStatus::Ok)
    return map_status(synced);
  files.close(file.value);
  return map_status(files.sync_directory(root));
}

[[nodiscard]] StoreStatus
verify_expected(PlatformFileOps &files, ArtifactVerifier &verifier, Handle root,
                StoreEntry entry, const ArtifactRecord &expected) noexcept {
  ArtifactRecord actual{};
  const StoreStatus status =
      inspect_artifact(files, verifier, root, entry, actual);
  return status == StoreStatus::Ok &&
                 matches(actual, expected.size, expected.storage_digest) &&
                 actual.identity == expected.identity
             ? StoreStatus::Ok
             : StoreStatus::VerificationFailed;
}

[[nodiscard]] StoreStatus
copy_verified(PlatformFileOps &files, ArtifactVerifier &verifier, Handle root,
              StoreEntry source, const ArtifactRecord &expected) noexcept {
  std::vector<std::byte> bytes;
  FileStatus opened = FileStatus::Ok;
  StoreStatus status = read_bytes(
      files, root, source, kMaximumD6StoredArtifactBytesV1, bytes, opened);
  if (status != StoreStatus::Ok)
    return status;
  VerifiedArtifact verified{};
  if (!verifier.verify(bytes, verified) ||
      digest(bytes) != expected.storage_digest ||
      bytes.size() != expected.size || verified.identity != expected.identity)
    return StoreStatus::VerificationFailed;
  constexpr std::array cleanup = {StoreEntry::Pending};
  status = remove_entries(files, root, cleanup);
  if (status != StoreStatus::Ok)
    return status;
  std::uint64_t ignored = 0U;
  status = write_new_file(files, root, StoreEntry::Pending, bytes, nullptr,
                          false, ignored);
  if (status != StoreStatus::Ok)
    return status;
  status =
      verify_expected(files, verifier, root, StoreEntry::Pending, expected);
  return status == StoreStatus::Ok
             ? sync_replace(files, root, StoreEntry::Pending,
                            StoreEntry::Current)
             : status;
}

} // namespace

bool D6WireArtifactVerifierV1::verify(std::span<const std::byte> bytes,
                                      VerifiedArtifact &result) noexcept {
  try {
    d6::v1::D6PersistencePackageV1 decoded{};
    if (d6::v1::decode_d6_persistence_package_v1(bytes, decoded) !=
        d6::v1::D6PersistenceStatusV1::Decoded)
      return false;
    ResumableSave predecessor{};
    if (decode_resumable_save(decoded.predecessor_save, predecessor) !=
        ArtifactError::None)
      return false;
    const auto &image = predecessor.base_state.configuration;
    sim::SimulationConfig configuration{
        .session_id = image.session_id,
        .master_seed = image.master_seed,
        .ruleset_generation = image.ruleset_generation,
        .content_compatibility_generation =
            image.content_compatibility_generation,
        .tick_pipeline_version = image.tick_pipeline_version,
        .resident_profile = image.resident_profile,
        .content_setup = image.content_setup,
    };
    std::optional<universe::climate::ClimateManifest> manifest;
    if (predecessor.climate_setup != nullptr) {
      const auto built = universe::climate::make_climate_manifest(
          predecessor.climate_setup->manifest);
      if (built.status != universe::climate::ManifestStatus::Valid ||
          !built.manifest.has_value() ||
          predecessor.climate_setup->emitted_event_count >
              predecessor.climate_setup->emitted_events.size())
        return false;
      manifest.emplace(*built.manifest);
      configuration.climate_setup = {
          .manifest = &*manifest,
          .proposal =
              {
                  .manifest_digest = predecessor.climate_setup->manifest_digest,
                  .input_digest = predecessor.climate_setup->input_digest,
                  .output_digest = predecessor.climate_setup->output_digest,
                  .universe_tick = predecessor.climate_setup->universe_tick,
                  .deterministic_seed =
                      predecessor.climate_setup->deterministic_seed,
                  .scalar_cpu_fallback_complete =
                      predecessor.climate_setup->scalar_cpu_fallback_complete,
                  .emitted_events = std::span(
                      predecessor.climate_setup->emitted_events.data(),
                      predecessor.climate_setup->emitted_event_count),
              },
      };
    }
    sim::Simulation candidate(configuration);
    sim::progression::d6::v1::product_trust::D6ProductTrustCutoverReceiptV1
        admission{};
    if (sim::progression::d6::v1::product_trust::import_d6_product_trust_v1(
            candidate, decoded, {}, admission) !=
        sim::progression::d6::v1::product_trust::D6ProductTrustCutoverStatusV1::
            CutOver)
      return false;
    const auto snapshot = candidate.d6_campaign_snapshot();
    if (snapshot.phase != sim::progression::CampaignPhase::D6 ||
        snapshot.canonical_hash == 0U ||
        snapshot.canonical_hash != decoded.state.canonical_hash ||
        admission.predecessor_campaign_hash !=
            decoded.state.predecessor_campaign_hash)
      return false;
    d6::v1::D6PersistencePackageV1 reexported{};
    std::vector<std::byte> canonical;
    if (d6::v1::export_d6_persistence_package_v1(candidate, reexported) !=
            d6::v1::D6PersistenceStatusV1::Encoded ||
        d6::v1::encode_d6_persistence_package_v1(reexported, canonical) !=
            d6::v1::D6PersistenceStatusV1::Encoded ||
        canonical.size() != bytes.size() ||
        !std::equal(canonical.begin(), canonical.end(), bytes.begin()))
      return false;
    result.identity = snapshot.canonical_hash;
    return true;
  } catch (...) {
    return false;
  }
}

StoreStatus D6AtomicStoreV1::inspect(Handle root,
                                     StoreInventory &result) noexcept {
  if (root == PlatformFileOps::kInvalidHandle)
    return StoreStatus::InvalidArgument;
  ScopedHandle lock(files_);
  const FileStatus locked = files_.acquire_lock(root, lock.value);
  if (locked != FileStatus::Ok)
    return map_status(locked);
  const StoreStatus inspected = inspect_locked(files_, verifier_, root, result);
  if (inspected == StoreStatus::UnsafeEntry ||
      inspected == StoreStatus::IoFailure ||
      inspected == StoreStatus::AllocationFailure)
    return inspected;
  if (result.recovery_required)
    return StoreStatus::RecoveryRequired;
  return result.current.state == ArtifactState::Missing ? StoreStatus::Empty
                                                        : StoreStatus::Ok;
}

StoreStatus D6AtomicStoreV1::persist(Handle root,
                                     std::span<const std::byte> artifact,
                                     CommitReceipt &receipt) noexcept {
  receipt = CommitReceipt{};
  if (root == PlatformFileOps::kInvalidHandle || artifact.empty() ||
      artifact.size() > kMaximumD6StoredArtifactBytesV1)
    return StoreStatus::InvalidArgument;
  if (cancellation_ != nullptr && cancellation_->requested())
    return StoreStatus::Cancelled;
  VerifiedArtifact verified{};
  if (!verifier_.verify(artifact, verified) || verified.identity == 0U)
    return StoreStatus::VerificationFailed;

  ScopedHandle lock(files_);
  const FileStatus locked = files_.acquire_lock(root, lock.value);
  if (locked != FileStatus::Ok)
    return map_status(locked);
  StoreInventory inventory{};
  const StoreStatus inspected =
      inspect_locked(files_, verifier_, root, inventory);
  if (inspected == StoreStatus::UnsafeEntry ||
      inspected == StoreStatus::IoFailure ||
      inspected == StoreStatus::AllocationFailure)
    return inspected;
  if (!inventory.stable)
    return StoreStatus::RecoveryRequired;
  if (cancellation_ != nullptr && cancellation_->requested())
    return StoreStatus::Cancelled;

  const ArtifactRecord next{.state = ArtifactState::Verified,
                            .size = artifact.size(),
                            .storage_digest = digest(artifact),
                            .identity = verified.identity};
  std::uint64_t written = 0U;
  StoreStatus status = write_new_file(files_, root, StoreEntry::Pending,
                                      artifact, cancellation_, true, written);
  if (status != StoreStatus::Ok) {
    constexpr std::array cleanup = {StoreEntry::Pending};
    const StoreStatus cleaned = remove_entries(files_, root, cleanup);
    return cleaned == StoreStatus::Ok ? status : cleaned;
  }
  status = verify_expected(files_, verifier_, root, StoreEntry::Pending, next);
  if (status != StoreStatus::Ok) {
    constexpr std::array cleanup = {StoreEntry::Pending};
    const StoreStatus cleaned = remove_entries(files_, root, cleanup);
    return cleaned == StoreStatus::Ok ? status : cleaned;
  }
  if (cancellation_ != nullptr && cancellation_->requested()) {
    constexpr std::array cleanup = {StoreEntry::Pending};
    const StoreStatus cleaned = remove_entries(files_, root, cleanup);
    return cleaned == StoreStatus::Ok ? StoreStatus::Cancelled : cleaned;
  }

  IntentRecord intent{};
  intent.state = IntentState::Valid;
  intent.transaction = inventory.intent.state == IntentState::Valid
                           ? inventory.intent.transaction + 1U
                           : 1U;
  if (intent.transaction == 0U)
    intent.transaction = 1U;
  intent.new_size = next.size;
  intent.new_digest = next.storage_digest;
  intent.new_identity = next.identity;
  if (inventory.current.state == ArtifactState::Verified) {
    intent.old_size = inventory.current.size;
    intent.old_digest = inventory.current.storage_digest;
  }
  const auto encoded_intent = encode_intent(intent);
  status = write_new_file(files_, root, StoreEntry::IntentPending,
                          encoded_intent, cancellation_, true, written);
  if (status != StoreStatus::Ok) {
    constexpr std::array cleanup = {StoreEntry::Pending,
                                    StoreEntry::IntentPending};
    const StoreStatus cleaned = remove_entries(files_, root, cleanup);
    return cleaned == StoreStatus::Ok ? status : cleaned;
  }
  std::vector<std::byte> journal;
  FileStatus journal_open = FileStatus::Ok;
  status = read_bytes(files_, root, StoreEntry::IntentPending, kD6IntentBytesV1,
                      journal, journal_open);
  IntentRecord checked{};
  if (status != StoreStatus::Ok || !decode_intent(journal, checked) ||
      checked.transaction != intent.transaction ||
      checked.new_digest != intent.new_digest ||
      checked.new_identity != intent.new_identity) {
    constexpr std::array cleanup = {StoreEntry::Pending,
                                    StoreEntry::IntentPending};
    const StoreStatus cleaned = remove_entries(files_, root, cleanup);
    return cleaned == StoreStatus::Ok ? StoreStatus::VerificationFailed
                                      : cleaned;
  }
  status =
      sync_replace(files_, root, StoreEntry::IntentPending, StoreEntry::Intent);
  if (status != StoreStatus::Ok)
    return StoreStatus::RecoveryRequired;

  const bool cancelled_after_intent =
      cancellation_ != nullptr && cancellation_->requested();
  if (inventory.current.state == ArtifactState::Verified) {
    status =
        sync_replace(files_, root, StoreEntry::Current, StoreEntry::Previous);
    if (status != StoreStatus::Ok)
      return StoreStatus::RecoveryRequired;
  }
  status = sync_replace(files_, root, StoreEntry::Pending, StoreEntry::Current);
  if (status != StoreStatus::Ok)
    return StoreStatus::RecoveryRequired;
  status = verify_expected(files_, verifier_, root, StoreEntry::Current, next);
  if (status != StoreStatus::Ok)
    return StoreStatus::RecoveryRequired;

  receipt.transaction = intent.transaction;
  receipt.new_digest = next.storage_digest;
  receipt.previous_digest = intent.old_digest;
  receipt.bytes_written = written;
  receipt.cancellation_deferred = cancelled_after_intent;
  return StoreStatus::Ok;
}

StoreStatus D6AtomicStoreV1::load_current(Handle root,
                                          std::vector<std::byte> &artifact,
                                          VerifiedArtifact &receipt) noexcept {
  if (root == PlatformFileOps::kInvalidHandle)
    return StoreStatus::InvalidArgument;
  if (cancellation_ != nullptr && cancellation_->requested())
    return StoreStatus::Cancelled;
  ScopedHandle lock(files_);
  const FileStatus locked = files_.acquire_lock(root, lock.value);
  if (locked != FileStatus::Ok)
    return map_status(locked);
  if (cancellation_ != nullptr && cancellation_->requested())
    return StoreStatus::Cancelled;
  StoreInventory inventory{};
  const StoreStatus inspected =
      inspect_locked(files_, verifier_, root, inventory);
  if (inspected == StoreStatus::UnsafeEntry ||
      inspected == StoreStatus::IoFailure ||
      inspected == StoreStatus::AllocationFailure)
    return inspected;
  if (inventory.recovery_required) {
    const bool isolated_invalid =
        inventory.current.state == ArtifactState::Invalid &&
        inventory.previous.state == ArtifactState::Missing &&
        inventory.pending.state == ArtifactState::Missing &&
        inventory.intent.state == IntentState::Missing &&
        !inventory.intent_pending_present;
    return isolated_invalid ? StoreStatus::VerificationFailed
                            : StoreStatus::RecoveryRequired;
  }
  if (inventory.current.state == ArtifactState::Missing)
    return StoreStatus::Empty;
  std::vector<std::byte> candidate;
  FileStatus opened = FileStatus::Ok;
  const StoreStatus read = read_bytes(files_, root, StoreEntry::Current,
                                      kMaximumD6StoredArtifactBytesV1,
                                      candidate, opened, cancellation_);
  if (opened == FileStatus::Missing)
    return StoreStatus::Empty;
  if (unsafe_status(opened))
    return StoreStatus::UnsafeEntry;
  if (read != StoreStatus::Ok)
    return read;
  VerifiedArtifact verified{};
  if ((cancellation_ != nullptr && cancellation_->requested()) ||
      !verifier_.verify(candidate, verified) || verified.identity == 0U)
    return cancellation_ != nullptr && cancellation_->requested()
               ? StoreStatus::Cancelled
               : StoreStatus::VerificationFailed;
  artifact = std::move(candidate);
  receipt = verified;
  return StoreStatus::Ok;
}

StoreStatus D6AtomicStoreV1::recover(Handle root,
                                     RecoveryReceipt &receipt) noexcept {
  receipt = RecoveryReceipt{};
  if (root == PlatformFileOps::kInvalidHandle)
    return StoreStatus::InvalidArgument;
  ScopedHandle lock(files_);
  const FileStatus locked = files_.acquire_lock(root, lock.value);
  if (locked != FileStatus::Ok)
    return map_status(locked);
  StoreInventory inventory{};
  const StoreStatus inspected =
      inspect_locked(files_, verifier_, root, inventory);
  if (inspected == StoreStatus::UnsafeEntry ||
      inspected == StoreStatus::IoFailure ||
      inspected == StoreStatus::AllocationFailure)
    return inspected;
  if (inventory.intent.state == IntentState::Unsafe)
    return StoreStatus::UnsafeEntry;

  const auto cleanup_transients = [&]() noexcept {
    constexpr std::array entries = {StoreEntry::Pending,
                                    StoreEntry::IntentPending};
    return remove_entries(files_, root, entries);
  };
  const auto finish = [&](RecoveryAction action, std::uint64_t selected,
                          bool prior) noexcept {
    StoreInventory stable{};
    const StoreStatus checked = inspect_locked(files_, verifier_, root, stable);
    if (checked == StoreStatus::UnsafeEntry ||
        checked == StoreStatus::IoFailure ||
        checked == StoreStatus::AllocationFailure)
      return checked;
    if (!stable.stable ||
        (selected != 0U && (stable.current.state != ArtifactState::Verified ||
                            stable.current.storage_digest != selected)))
      return StoreStatus::RecoveryRequired;
    receipt.action = action;
    receipt.selected_digest = selected;
    receipt.previous_retained = prior;
    return stable.current.state == ArtifactState::Missing ? StoreStatus::Empty
                                                          : StoreStatus::Ok;
  };

  if (inventory.intent.state == IntentState::Valid) {
    const IntentRecord &intent = inventory.intent;
    const bool current_new =
        matches(inventory.current, intent.new_size, intent.new_digest) &&
        inventory.current.identity == intent.new_identity;
    const bool pending_new =
        matches(inventory.pending, intent.new_size, intent.new_digest) &&
        inventory.pending.identity == intent.new_identity;
    const bool current_old =
        matches(inventory.current, intent.old_size, intent.old_digest);
    const bool previous_old =
        matches(inventory.previous, intent.old_size, intent.old_digest);
    if (current_new) {
      StoreStatus status = cleanup_transients();
      if (status != StoreStatus::Ok)
        return status;
      if (intent.old_size != 0U && !previous_old) {
        constexpr std::array entries = {StoreEntry::Intent};
        status = remove_entries(files_, root, entries);
        if (status != StoreStatus::Ok)
          return status;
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
      if (status != StoreStatus::Ok)
        return status;
      const ArtifactRecord expected{.state = ArtifactState::Verified,
                                    .size = intent.new_size,
                                    .storage_digest = intent.new_digest,
                                    .identity = intent.new_identity};
      status = verify_expected(files_, verifier_, root, StoreEntry::Current,
                               expected);
      if (status != StoreStatus::Ok)
        return StoreStatus::RecoveryRequired;
      constexpr std::array cleanup = {StoreEntry::IntentPending};
      status = remove_entries(files_, root, cleanup);
      if (status != StoreStatus::Ok)
        return status;
      return finish(RecoveryAction::PublishedPending, intent.new_digest,
                    intent.old_size == 0U || current_old || previous_old);
    }
    if (intent.old_size == 0U) {
      if (inventory.current.state != ArtifactState::Missing)
        return StoreStatus::Unrecoverable;
      StoreStatus status = cleanup_transients();
      if (status != StoreStatus::Ok)
        return status;
      constexpr std::array entries = {StoreEntry::Intent};
      status = remove_entries(files_, root, entries);
      return status == StoreStatus::Ok
                 ? finish(RecoveryAction::RemovedOrphan, 0U, false)
                 : status;
    }
    if (current_old) {
      StoreStatus status = cleanup_transients();
      if (status != StoreStatus::Ok)
        return status;
      constexpr std::array entries = {StoreEntry::Intent};
      status = remove_entries(files_, root, entries);
      return status == StoreStatus::Ok
                 ? finish(RecoveryAction::RolledBackOldCurrent,
                          intent.old_digest, true)
                 : status;
    }
    if (previous_old) {
      StoreStatus status = copy_verified(
          files_, verifier_, root, StoreEntry::Previous, inventory.previous);
      if (status != StoreStatus::Ok)
        return status;
      constexpr std::array cleanup = {StoreEntry::Intent,
                                      StoreEntry::IntentPending};
      status = remove_entries(files_, root, cleanup);
      return status == StoreStatus::Ok
                 ? finish(RecoveryAction::RestoredPrevious, intent.old_digest,
                          true)
                 : status;
    }
    return StoreStatus::Unrecoverable;
  }

  if (inventory.current.state == ArtifactState::Verified) {
    constexpr std::array cleanup = {
        StoreEntry::Pending, StoreEntry::IntentPending, StoreEntry::Intent};
    const StoreStatus status = remove_entries(files_, root, cleanup);
    return status == StoreStatus::Ok
               ? finish(RecoveryAction::RemovedOrphan,
                        inventory.current.storage_digest,
                        inventory.previous.state == ArtifactState::Verified)
               : status;
  }
  if (inventory.previous.state == ArtifactState::Verified &&
      inventory.current.state != ArtifactState::Unsafe) {
    StoreStatus status = copy_verified(
        files_, verifier_, root, StoreEntry::Previous, inventory.previous);
    if (status != StoreStatus::Ok)
      return status;
    constexpr std::array cleanup = {StoreEntry::Intent,
                                    StoreEntry::IntentPending};
    status = remove_entries(files_, root, cleanup);
    return status == StoreStatus::Ok
               ? finish(RecoveryAction::RestoredPrevious,
                        inventory.previous.storage_digest, true)
               : status;
  }
  if (inventory.current.state == ArtifactState::Missing &&
      inventory.previous.state == ArtifactState::Missing) {
    constexpr std::array cleanup = {
        StoreEntry::Pending, StoreEntry::IntentPending, StoreEntry::Intent};
    const StoreStatus status = remove_entries(files_, root, cleanup);
    return status == StoreStatus::Ok
               ? finish(RecoveryAction::RemovedOrphan, 0U, false)
               : status;
  }
  return StoreStatus::Unrecoverable;
}

} // namespace latticewake::persistence::atomic_store
