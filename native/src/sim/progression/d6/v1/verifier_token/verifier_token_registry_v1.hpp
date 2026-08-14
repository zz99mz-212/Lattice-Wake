#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>

#include "sim/progression/high_dimensions/high_dimension_session_authority.hpp"

namespace latticewake::sim::progression::d6::v1::verifier_token {

// Consumer-facing native contract.  It deliberately exposes only a borrowed,
// opaque token plus verification/release.  Minting is declared exclusively in
// verifier_token_composition_v1.hpp, which is a private native-composition
// seam and is not a C or managed ABI.  This is an authority boundary, not a
// cryptographic authentication scheme and is not a wire format.
constexpr std::uint32_t kVerifierTokenContractVersionV1 = 1U;
constexpr std::size_t kMaximumLiveVerifierTokensV1 = 64U;
constexpr std::uint32_t kMaximumLeaseUsesV1 = 32U;
constexpr unsigned kVerifierTokenGenerationShiftV1 = 32U;

using VerifierTokenHandleV1 = std::uint64_t;

enum class VerifierTokenStatusV1 : std::uint32_t {
  Ok = 0U,
  InvalidArgument,
  InvalidRequest,
  InvalidHandle,
  CapacityExhausted,
  CallbackMissing,
  BindingMismatch,
  Expired,
  Busy,
  ReentrantCall,
  CallbackRejected,
  InvalidVerification,
  InternalFailure,
};

// These are canonical identities/facts, not credentials.  The registry
// compares every field to the immutable native-bound copy before invoking the
// external authority.  The external attestation is stored by value so no
// caller address escapes a registration call.
struct VerifierTokenIdentityV1 final {
  std::uint64_t session_id = 0U;
  std::uint64_t predecessor_campaign_hash = 0U;
  std::uint64_t predecessor_d5_image_digest = 0U;
  std::uint64_t migration_source_digest = 0U;
  std::uint64_t migration_destination_digest = 0U;
  std::uint64_t policy_digest = 0U;
  std::uint64_t policy_evidence_head = 0U;
  std::uint64_t substrate_manifest_digest = 0U;
  std::uint64_t substrate_chunk_digest = 0U;
  std::uint64_t substrate_evidence_head = 0U;
  std::uint64_t external_authority_contract_id = 0U;
  std::uint64_t external_authority_head = 0U;
  high_dimensions::HighDimensionExternalAttestation external_attestation{};
};

// A consumer supplies identity only.  In particular it cannot choose a tick:
// expiry is sampled from the trusted native live-session provider bound at
// minting time.
struct VerifierTokenObservationV1 final {
  std::uint32_t version = kVerifierTokenContractVersionV1;
  VerifierTokenIdentityV1 identity{};
};

struct VerifierTokenVerificationReceiptV1 final {
  std::uint32_t version = kVerifierTokenContractVersionV1;
  VerifierTokenStatusV1 status = VerifierTokenStatusV1::InvalidArgument;
  bool callback_invoked = false;
  bool accepted = false;
  std::uint16_t reserved_must_be_zero = 0U;
  std::uint32_t remaining_uses = 0U;
  // A sample returned by the trusted native live-session provider, never by
  // the verification caller.
  std::uint64_t current_tick = 0U;
  std::uint64_t authority_contract_id = 0U;
  std::uint64_t authority_head = 0U;
  std::uint64_t attestation_digest = 0U;
};

class VerifierTokenCompositionOwnerV1;
struct VerifierTokenRegistrationV1;

class VerifierTokenRegistryV1 final {
 public:
  VerifierTokenRegistryV1() noexcept = default;
  ~VerifierTokenRegistryV1() noexcept;
  VerifierTokenRegistryV1(const VerifierTokenRegistryV1&) = delete;
  VerifierTokenRegistryV1& operator=(const VerifierTokenRegistryV1&) = delete;

  // The verifier and trusted tick provider run after the registry lock is
  // released. Reentrant registry calls from either return ReentrantCall.
  [[nodiscard]] VerifierTokenStatusV1 verify_v1(
      VerifierTokenHandleV1 handle,
      const VerifierTokenObservationV1& observation,
      VerifierTokenVerificationReceiptV1& out_receipt) noexcept;

  // Releases an active token. A provider/verifier callback in flight cannot
  // be released, preventing its borrowed native context from being invalidated
  // concurrently.
  [[nodiscard]] VerifierTokenStatusV1 release_v1(
      VerifierTokenHandleV1 handle) noexcept;

  [[nodiscard]] static VerifierTokenRegistryV1& instance() noexcept;

 private:
  friend class VerifierTokenCompositionOwnerV1;

  [[nodiscard]] VerifierTokenStatusV1 register_from_composition_v1(
      const VerifierTokenRegistrationV1& request,
      VerifierTokenHandleV1& out_handle) noexcept;

  struct Slot final {
    // Storage is defined in the implementation because registration details
    // are deliberately absent from the consumer header.
    alignas(std::max_align_t) std::array<std::byte, 512U> registration_storage{};
    std::uint32_t generation = 1U;
    std::uint32_t remaining_uses = 0U;
    std::uint64_t last_trusted_tick = 0U;
    bool occupied = false;
    bool callback_in_flight = false;
    bool retired = false;
  };

  [[nodiscard]] static VerifierTokenHandleV1 make_handle(
      std::size_t slot_index, std::uint32_t generation) noexcept;
  [[nodiscard]] static void* storage_pointer(Slot& slot) noexcept;
  [[nodiscard]] Slot* lookup_locked(VerifierTokenHandleV1 handle) noexcept;
  void retire_locked(Slot& slot) noexcept;

  mutable std::mutex mutex_{};
  std::array<Slot, kMaximumLiveVerifierTokensV1> slots_{};
};

}  // namespace latticewake::sim::progression::d6::v1::verifier_token
