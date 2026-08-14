#pragma once

#include <cstddef>
#include <span>
#include <vector>

#include "persistence/atomic_store/atomic_store.hpp"
#include "persistence/d6/v1/d6_persistence_v1.hpp"

namespace latticewake::persistence::atomic_store {

#if defined(__GNUC__) || defined(__clang__)
#define LATTICEWAKE_D6_ATOMIC_STORE_INTERNAL_VISIBILITY \
  __attribute__((visibility("hidden")))
#else
#define LATTICEWAKE_D6_ATOMIC_STORE_INTERNAL_VISIBILITY
#endif

// Complete LWD6 envelope bound. D6 slots are format-scoped directories and
// must never be opened through the older LWRS-only public ABI.
constexpr std::size_t kMaximumD6StoredArtifactBytesV1 =
    d6::v1::kMaximumD6PersistenceWireBytes;
static_assert(kMaximumD6StoredArtifactBytesV1 == 14'745'856U);

// Transport verifier only. Product admission remains owned by the D6
// Simulation import path; the durable store neither reconstructs nor mutates
// canonical state.
class LATTICEWAKE_D6_ATOMIC_STORE_INTERNAL_VISIBILITY
    D6WireArtifactVerifierV1 final : public ArtifactVerifier {
public:
  [[nodiscard]] bool verify(std::span<const std::byte> bytes,
                            VerifiedArtifact &result) noexcept override;
};

class LATTICEWAKE_D6_ATOMIC_STORE_INTERNAL_VISIBILITY D6AtomicStoreV1 final {
public:
  D6AtomicStoreV1(PlatformFileOps &files, ArtifactVerifier &verifier,
                  const Cancellation *cancellation = nullptr) noexcept
      : files_(files), verifier_(verifier), cancellation_(cancellation) {}

  [[nodiscard]] StoreStatus inspect(PlatformFileOps::Handle root,
                                    StoreInventory &result) noexcept;
  [[nodiscard]] StoreStatus persist(PlatformFileOps::Handle root,
                                    std::span<const std::byte> artifact,
                                    CommitReceipt &receipt) noexcept;
  [[nodiscard]] StoreStatus load_current(PlatformFileOps::Handle root,
                                         std::vector<std::byte> &artifact,
                                         VerifiedArtifact &receipt) noexcept;
  [[nodiscard]] StoreStatus recover(PlatformFileOps::Handle root,
                                    RecoveryReceipt &receipt) noexcept;

private:
  PlatformFileOps &files_;
  ArtifactVerifier &verifier_;
  const Cancellation *cancellation_;
};

#undef LATTICEWAKE_D6_ATOMIC_STORE_INTERNAL_VISIBILITY

} // namespace latticewake::persistence::atomic_store
