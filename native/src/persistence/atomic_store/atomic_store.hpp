#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "persistence/atomic_store/platform_file_ops.hpp"

namespace latticewake::persistence::atomic_store {

constexpr std::size_t kIoChunkBytes = 64U * 1024U;
constexpr std::size_t kMaximumStoredArtifactBytes =
    8U * 1024U * 1024U + 256U;
constexpr std::size_t kIntentBytes = 64U;

struct VerifiedArtifact {
  // Stable identity supplied by the canonical artifact decoder.  It is used
  // only to reject a different artifact after storage I/O; the store's FNV
  // digest is accidental-corruption evidence, not authentication.
  std::uint64_t identity = 0;
};

class ArtifactVerifier {
 public:
  virtual ~ArtifactVerifier() = default;
  [[nodiscard]] virtual bool verify(std::span<const std::byte> bytes,
                                    VerifiedArtifact& result) noexcept = 0;
};

// Production adapter: delegates all LWRS structure, checksum, allocation-cap,
// and canonical-state semantics to the existing persistence decoder.
class ResumableSaveArtifactVerifier final : public ArtifactVerifier {
 public:
  [[nodiscard]] bool verify(std::span<const std::byte> bytes,
                            VerifiedArtifact& result) noexcept override;
};

class Cancellation {
 public:
  virtual ~Cancellation() = default;
  [[nodiscard]] virtual bool requested() const noexcept = 0;
};

enum class StoreStatus : std::uint8_t {
  Ok,
  Empty,
  Cancelled,
  Busy,
  InvalidArgument,
  AllocationFailure,
  PermissionDenied,
  NoSpace,
  UnsafeEntry,
  IoFailure,
  VerificationFailed,
  RecoveryRequired,
  Unrecoverable,
};

enum class ArtifactState : std::uint8_t {
  Missing,
  Verified,
  Invalid,
  Unsafe,
  IoFailure,
};

struct ArtifactRecord {
  ArtifactState state = ArtifactState::Missing;
  std::uint64_t size = 0;
  std::uint64_t storage_digest = 0;
  std::uint64_t identity = 0;
};

enum class IntentState : std::uint8_t { Missing, Valid, Invalid, Unsafe, IoFailure };

struct IntentRecord {
  IntentState state = IntentState::Missing;
  std::uint64_t transaction = 0;
  std::uint64_t new_size = 0;
  std::uint64_t new_digest = 0;
  std::uint64_t old_size = 0;
  std::uint64_t old_digest = 0;
  std::uint64_t new_identity = 0;
};

struct StoreInventory {
  ArtifactRecord current{};
  ArtifactRecord previous{};
  ArtifactRecord pending{};
  IntentRecord intent{};
  bool intent_pending_present = false;
  bool stable = false;
  bool recovery_required = false;
};

struct CommitReceipt {
  std::uint64_t transaction = 0;
  std::uint64_t new_digest = 0;
  std::uint64_t previous_digest = 0;
  std::uint64_t bytes_written = 0;
  bool cancellation_deferred = false;
};

enum class RecoveryAction : std::uint8_t {
  None,
  FinalizedNew,
  PublishedPending,
  RestoredPrevious,
  RolledBackOldCurrent,
  RemovedOrphan,
};

struct RecoveryReceipt {
  RecoveryAction action = RecoveryAction::None;
  std::uint64_t selected_digest = 0;
  bool previous_retained = false;
};

class AtomicStore final {
 public:
  AtomicStore(PlatformFileOps& files, ArtifactVerifier& verifier,
              const Cancellation* cancellation = nullptr) noexcept
      : files_(files), verifier_(verifier), cancellation_(cancellation) {}

  [[nodiscard]] StoreStatus inspect(PlatformFileOps::Handle root,
                                    StoreInventory& result) noexcept;
  [[nodiscard]] StoreStatus persist(PlatformFileOps::Handle root,
                                    std::span<const std::byte> artifact,
                                    CommitReceipt& receipt) noexcept;
  // Reads only the fixed durable `current.lwrs` leaf while holding the same
  // store lock used by persist/recover. The exact-length bounded read and
  // configured canonical verifier complete before either caller output is
  // replaced. Missing, unsafe, malformed, I/O, cancellation, and allocation
  // outcomes leave both outputs unchanged; callers cannot select another leaf.
  [[nodiscard]] StoreStatus load_current(PlatformFileOps::Handle root,
                                         std::vector<std::byte>& artifact,
                                         VerifiedArtifact& receipt) noexcept;
  [[nodiscard]] StoreStatus recover(PlatformFileOps::Handle root,
                                    RecoveryReceipt& receipt) noexcept;

 private:
  PlatformFileOps& files_;
  ArtifactVerifier& verifier_;
  const Cancellation* cancellation_;
};

}  // namespace latticewake::persistence::atomic_store
