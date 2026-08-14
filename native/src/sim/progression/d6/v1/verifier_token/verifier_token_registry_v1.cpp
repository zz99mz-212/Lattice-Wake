#include "sim/progression/d6/v1/verifier_token/verifier_token_composition_v1.hpp"

#include <limits>
#include <memory>
#include <new>

namespace latticewake::sim::progression::d6::v1::verifier_token {
namespace {

thread_local std::uint32_t g_callback_depth = 0U;

class CallbackFence final {
 public:
  CallbackFence() noexcept { ++g_callback_depth; }
  CallbackFence(const CallbackFence&) = delete;
  CallbackFence& operator=(const CallbackFence&) = delete;
  ~CallbackFence() { --g_callback_depth; }
};

[[nodiscard]] bool callback_reentry_blocked() noexcept {
  return g_callback_depth != 0U;
}

[[nodiscard]] bool nonzero_identity(const VerifierTokenIdentityV1& identity) noexcept {
  return identity.session_id != 0U &&
         identity.predecessor_campaign_hash != 0U &&
         identity.predecessor_d5_image_digest != 0U &&
         identity.migration_source_digest != 0U &&
         identity.migration_destination_digest != 0U &&
         identity.policy_digest != 0U && identity.policy_evidence_head != 0U &&
         identity.substrate_manifest_digest != 0U &&
         identity.substrate_chunk_digest != 0U &&
         identity.substrate_evidence_head != 0U &&
         identity.external_authority_contract_id != 0U &&
         identity.external_authority_head != 0U;
}

[[nodiscard]] bool valid_attestation(
    const high_dimensions::HighDimensionExternalAttestation& attestation,
    const VerifierTokenIdentityV1& identity) noexcept {
  return attestation.version ==
             high_dimensions::kHighDimensionExternalAttestationVersion &&
         attestation.predecessor_dimension == 5U &&
         attestation.predecessor_schema_digest != 0U &&
         attestation.predecessor_heads.universe_head != 0U &&
         attestation.predecessor_heads.topology_head != 0U &&
         attestation.predecessor_heads.law_head != 0U &&
         attestation.predecessor_heads.content_head != 0U &&
         // V3 must identify the one native-issued D5 completion edge.  These
         // are deterministic binding facts, not a cryptographic claim; the
         // external verifier remains the trust authority.
         attestation.predecessor_completion_provenance_digest != 0U &&
         attestation.predecessor_completion_issuance_sequence != 0U &&
         attestation.predecessor_campaign_version != 0U &&
         attestation.predecessor_campaign_hash != 0U &&
         attestation.predecessor_d5_image_digest != 0U &&
         // These two facts are duplicated by the opaque D6 verifier identity
         // so a completed campaign cannot be spliced onto another session.
         attestation.predecessor_campaign_hash ==
             identity.predecessor_campaign_hash &&
         attestation.predecessor_d5_image_digest ==
             identity.predecessor_d5_image_digest &&
         attestation.source_document_digest != 0U &&
         attestation.completion_event_identity != 0U &&
         attestation.completion_event_version != 0U &&
         attestation.prior_session_head != 0U &&
         attestation.actor_identity != 0U && attestation.actor_node_id != 0U &&
         attestation.actor_state_head != 0U && attestation.attestation_digest != 0U &&
         attestation.attestation_digest ==
             high_dimensions::compute_high_dimension_external_attestation_digest(
                 attestation);
}

[[nodiscard]] bool valid_registration(
    const VerifierTokenRegistrationV1& request) noexcept {
  if (request.version != kVerifierTokenContractVersionV1 ||
      request.verifier == nullptr || request.trusted_live_tick_provider == nullptr ||
      !nonzero_identity(request.identity) ||
      !valid_attestation(request.identity.external_attestation, request.identity) ||
      request.expires_at_tick == 0U || request.lease_uses == 0U ||
      request.lease_uses > kMaximumLeaseUsesV1) {
    return false;
  }
  for (const auto value : request.reserved_must_be_zero) {
    if (value != 0U) return false;
  }
  if (request.use_mode == VerifierTokenUseModeV1::OneShot)
    return request.lease_uses == 1U;
  if (request.use_mode == VerifierTokenUseModeV1::Lease)
    return request.lease_uses >= 2U;
  return false;
}

[[nodiscard]] bool same_attestation(
    const high_dimensions::HighDimensionExternalAttestation& left,
    const high_dimensions::HighDimensionExternalAttestation& right) noexcept {
  return left.version == right.version &&
         left.predecessor_dimension == right.predecessor_dimension &&
         left.predecessor_schema_digest == right.predecessor_schema_digest &&
         left.predecessor_heads == right.predecessor_heads &&
         left.predecessor_completion_provenance_digest ==
             right.predecessor_completion_provenance_digest &&
         left.predecessor_completion_issuance_sequence ==
             right.predecessor_completion_issuance_sequence &&
         left.predecessor_campaign_version ==
             right.predecessor_campaign_version &&
         left.predecessor_campaign_hash == right.predecessor_campaign_hash &&
         left.predecessor_d5_image_digest ==
             right.predecessor_d5_image_digest &&
         left.source_document_digest == right.source_document_digest &&
         left.prior_policy_digest == right.prior_policy_digest &&
         left.prior_policy_evidence_head == right.prior_policy_evidence_head &&
         left.completion_event_identity == right.completion_event_identity &&
         left.completion_event_version == right.completion_event_version &&
         left.committed_tick == right.committed_tick &&
         left.prior_session_head == right.prior_session_head &&
         left.actor_identity == right.actor_identity &&
         left.actor_class == right.actor_class &&
         left.actor_node_id == right.actor_node_id &&
         left.actor_state_head == right.actor_state_head &&
         left.actor_energy == right.actor_energy &&
         left.actor_cooldown_until_tick == right.actor_cooldown_until_tick &&
         left.attestation_digest == right.attestation_digest;
}

[[nodiscard]] bool same_identity(const VerifierTokenIdentityV1& left,
                                 const VerifierTokenIdentityV1& right) noexcept {
  return left.session_id == right.session_id &&
         left.predecessor_campaign_hash == right.predecessor_campaign_hash &&
         left.predecessor_d5_image_digest == right.predecessor_d5_image_digest &&
         left.migration_source_digest == right.migration_source_digest &&
         left.migration_destination_digest == right.migration_destination_digest &&
         left.policy_digest == right.policy_digest &&
         left.policy_evidence_head == right.policy_evidence_head &&
         left.substrate_manifest_digest == right.substrate_manifest_digest &&
         left.substrate_chunk_digest == right.substrate_chunk_digest &&
         left.substrate_evidence_head == right.substrate_evidence_head &&
         left.external_authority_contract_id == right.external_authority_contract_id &&
         left.external_authority_head == right.external_authority_head &&
         same_attestation(left.external_attestation, right.external_attestation);
}

struct StoredRegistration final {
  VerifierTokenRegistrationV1 value{};
};

}  // namespace

VerifierTokenStatusV1
VerifierTokenCompositionOwnerV1::register_native_composition_v1(
    const VerifierTokenRegistrationV1& request,
    VerifierTokenHandleV1& out_handle) noexcept {
  return VerifierTokenRegistryV1::instance().register_from_composition_v1(
      request, out_handle);
}

D6SessionCompositionRootV1::~D6SessionCompositionRootV1() noexcept {
  // A Busy result means a caller violated the documented quiesce-before-
  // destruction rule. Do not spin or free borrowed context from a destructor.
  if (active_handle_ != 0U) {
    (void)VerifierTokenRegistryV1::instance().release_v1(active_handle_);
  }
}

VerifierTokenStatusV1 D6SessionCompositionRootV1::activate_v1(
    const VerifierTokenRegistrationV1& request,
    VerifierTokenHandleV1& out_handle) noexcept {
  if (active_handle_ != 0U) return VerifierTokenStatusV1::Busy;
  VerifierTokenHandleV1 minted = 0U;
  const auto status =
      VerifierTokenCompositionOwnerV1::register_native_composition_v1(
          request, minted);
  if (status != VerifierTokenStatusV1::Ok) return status;
  active_handle_ = minted;
  out_handle = minted;
  return VerifierTokenStatusV1::Ok;
}

VerifierTokenStatusV1 D6SessionCompositionRootV1::close_v1() noexcept {
  if (active_handle_ == 0U) return VerifierTokenStatusV1::InvalidHandle;
  const auto status = VerifierTokenRegistryV1::instance().release_v1(active_handle_);
  if (status == VerifierTokenStatusV1::Ok ||
      status == VerifierTokenStatusV1::InvalidHandle) {
    active_handle_ = 0U;
  }
  return status;
}

VerifierTokenRegistryV1& VerifierTokenRegistryV1::instance() noexcept {
  static VerifierTokenRegistryV1 registry;
  return registry;
}

VerifierTokenRegistryV1::~VerifierTokenRegistryV1() noexcept {
  for (Slot& slot : slots_) {
    if (slot.occupied) {
      std::destroy_at(static_cast<StoredRegistration*>(storage_pointer(slot)));
      slot.occupied = false;
    }
  }
}

VerifierTokenHandleV1 VerifierTokenRegistryV1::make_handle(
    const std::size_t slot_index, const std::uint32_t generation) noexcept {
  return (static_cast<VerifierTokenHandleV1>(generation)
          << kVerifierTokenGenerationShiftV1) |
         static_cast<VerifierTokenHandleV1>(slot_index + 1U);
}

void* VerifierTokenRegistryV1::storage_pointer(Slot& slot) noexcept {
  return static_cast<void*>(slot.registration_storage.data());
}

VerifierTokenRegistryV1::Slot* VerifierTokenRegistryV1::lookup_locked(
    const VerifierTokenHandleV1 handle) noexcept {
  if (handle == 0U) return nullptr;
  const auto slot_value = static_cast<std::uint32_t>(handle & UINT32_C(0xffffffff));
  const auto generation = static_cast<std::uint32_t>(
      handle >> kVerifierTokenGenerationShiftV1);
  if (slot_value == 0U || slot_value > slots_.size() || generation == 0U)
    return nullptr;
  Slot& slot = slots_[slot_value - 1U];
  if (!slot.occupied || slot.retired || slot.generation != generation)
    return nullptr;
  return &slot;
}

void VerifierTokenRegistryV1::retire_locked(Slot& slot) noexcept {
  static_assert(sizeof(StoredRegistration) <= 512U,
                "increase Slot::registration_storage for the private composition image");
  static_assert(alignof(StoredRegistration) <= alignof(std::max_align_t),
                "Slot::registration_storage alignment is insufficient");
  if (slot.occupied) {
    std::destroy_at(static_cast<StoredRegistration*>(storage_pointer(slot)));
  }
  slot.remaining_uses = 0U;
  slot.last_trusted_tick = 0U;
  slot.occupied = false;
  slot.callback_in_flight = false;
  if (slot.generation == std::numeric_limits<std::uint32_t>::max()) {
    slot.retired = true;
  } else {
    ++slot.generation;
  }
}

VerifierTokenStatusV1 VerifierTokenRegistryV1::register_from_composition_v1(
    const VerifierTokenRegistrationV1& request,
    VerifierTokenHandleV1& out_handle) noexcept {
  if (callback_reentry_blocked()) return VerifierTokenStatusV1::ReentrantCall;
  if (!valid_registration(request)) {
    return request.verifier == nullptr || request.trusted_live_tick_provider == nullptr
               ? VerifierTokenStatusV1::CallbackMissing
               : VerifierTokenStatusV1::InvalidRequest;
  }

  std::lock_guard<std::mutex> lock(mutex_);
  for (std::size_t index = 0U; index < slots_.size(); ++index) {
    Slot& slot = slots_[index];
    if (slot.occupied || slot.retired) continue;
    static_assert(sizeof(StoredRegistration) <= 512U,
                  "increase Slot::registration_storage for the private composition image");
    static_assert(alignof(StoredRegistration) <= alignof(std::max_align_t),
                  "Slot::registration_storage alignment is insufficient");
    auto* image = ::new (storage_pointer(slot)) StoredRegistration{};
    image->value = request;
    slot.remaining_uses = request.lease_uses;
    slot.last_trusted_tick = 0U;
    slot.callback_in_flight = false;
    slot.occupied = true;
    out_handle = make_handle(index, slot.generation);
    return VerifierTokenStatusV1::Ok;
  }
  return VerifierTokenStatusV1::CapacityExhausted;
}

VerifierTokenStatusV1 VerifierTokenRegistryV1::verify_v1(
    const VerifierTokenHandleV1 handle,
    const VerifierTokenObservationV1& observation,
    VerifierTokenVerificationReceiptV1& out_receipt) noexcept {
  if (callback_reentry_blocked()) return VerifierTokenStatusV1::ReentrantCall;
  if (observation.version != kVerifierTokenContractVersionV1)
    return VerifierTokenStatusV1::InvalidRequest;

  TrustedLiveTickProviderV1 tick_provider = nullptr;
  void* tick_context = nullptr;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    Slot* slot = lookup_locked(handle);
    if (slot == nullptr) return VerifierTokenStatusV1::InvalidHandle;
    if (slot->callback_in_flight) return VerifierTokenStatusV1::Busy;
    const auto* image = static_cast<const StoredRegistration*>(
        static_cast<const void*>(storage_pointer(*slot)));
    const auto* registration = image->value.verifier == nullptr
                                   ? nullptr
                                   : &image->value;
    if (registration == nullptr) return VerifierTokenStatusV1::InternalFailure;
    if (!same_identity(registration->identity, observation.identity))
      return VerifierTokenStatusV1::BindingMismatch;
    slot->callback_in_flight = true;
    tick_provider = registration->trusted_live_tick_provider;
    tick_context = registration->trusted_live_tick_context;
  }

  std::uint64_t current_tick = 0U;
  bool tick_sampled = false;
  {
    CallbackFence fence;
    tick_sampled = tick_provider(current_tick, tick_context);
  }

  VerifierV1 verifier = nullptr;
  void* verifier_context = nullptr;
  high_dimensions::HighDimensionExternalAttestation attestation{};
  std::uint64_t expected_contract_id = 0U;
  std::uint64_t expected_authority_head = 0U;
  std::uint32_t uses_before = 0U;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    Slot* slot = lookup_locked(handle);
    if (slot == nullptr || !slot->callback_in_flight)
      return VerifierTokenStatusV1::InternalFailure;
    const auto& registration = static_cast<const StoredRegistration*>(
        static_cast<const void*>(storage_pointer(*slot)))->value;
    if (!tick_sampled || current_tick < slot->last_trusted_tick) {
      slot->callback_in_flight = false;
      return VerifierTokenStatusV1::InternalFailure;
    }
    slot->last_trusted_tick = current_tick;
    if (current_tick > registration.expires_at_tick) {
      VerifierTokenVerificationReceiptV1 receipt{};
      receipt.status = VerifierTokenStatusV1::Expired;
      receipt.current_tick = current_tick;
      out_receipt = receipt;
      // Expiry is terminal: even a future rollback from a faulty provider
      // cannot re-enable this generation.
      retire_locked(*slot);
      return VerifierTokenStatusV1::Expired;
    }

    verifier = registration.verifier;
    verifier_context = registration.verifier_context;
    attestation = registration.identity.external_attestation;
    expected_contract_id = registration.identity.external_authority_contract_id;
    expected_authority_head = registration.identity.external_authority_head;
    uses_before = slot->remaining_uses;
  }

  high_dimensions::HighDimensionAttestationVerification verification{};
  bool callback_returned = false;
  {
    CallbackFence fence;
    callback_returned = verifier(attestation, verification, verifier_context);
  }

  const bool valid_verification =
      callback_returned && verification.version ==
                              high_dimensions::kHighDimensionExternalAttestationVersion &&
      verification.accepted &&
      verification.authority_contract_id == expected_contract_id &&
      verification.authority_head == expected_authority_head &&
      verification.attestation_digest == attestation.attestation_digest;

  std::lock_guard<std::mutex> lock(mutex_);
  Slot* slot = lookup_locked(handle);
  if (slot == nullptr || !slot->callback_in_flight)
    return VerifierTokenStatusV1::InternalFailure;
  slot->callback_in_flight = false;
  if (slot->remaining_uses == 0U || slot->remaining_uses != uses_before)
    return VerifierTokenStatusV1::InternalFailure;
  --slot->remaining_uses;

  VerifierTokenVerificationReceiptV1 receipt{};
  receipt.status = !callback_returned
                       ? VerifierTokenStatusV1::CallbackRejected
                   : !valid_verification
                       ? VerifierTokenStatusV1::InvalidVerification
                       : VerifierTokenStatusV1::Ok;
  receipt.callback_invoked = true;
  receipt.accepted = valid_verification;
  receipt.remaining_uses = slot->remaining_uses;
  receipt.current_tick = current_tick;
  receipt.authority_contract_id = verification.authority_contract_id;
  receipt.authority_head = verification.authority_head;
  receipt.attestation_digest = verification.attestation_digest;
  out_receipt = receipt;

  if (slot->remaining_uses == 0U) retire_locked(*slot);
  return receipt.status;
}

VerifierTokenStatusV1 VerifierTokenRegistryV1::release_v1(
    const VerifierTokenHandleV1 handle) noexcept {
  if (callback_reentry_blocked()) return VerifierTokenStatusV1::ReentrantCall;
  std::lock_guard<std::mutex> lock(mutex_);
  Slot* slot = lookup_locked(handle);
  if (slot == nullptr) return VerifierTokenStatusV1::InvalidHandle;
  if (slot->callback_in_flight) return VerifierTokenStatusV1::Busy;
  retire_locked(*slot);
  return VerifierTokenStatusV1::Ok;
}

}  // namespace latticewake::sim::progression::d6::v1::verifier_token
