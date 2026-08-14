#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string_view>
#include <thread>
#include <type_traits>

#include "sim/progression/d6/v1/verifier_token/verifier_token_registry_v1.hpp"

template <typename T>
concept HasPublicMintV1 = requires { &T::register_from_composition_v1; };

template <typename T>
concept HasCallerControlledTickV1 = requires(T value) { value.current_tick; };

static_assert(!HasPublicMintV1<
                  latticewake::sim::progression::d6::v1::verifier_token::
                      VerifierTokenRegistryV1>,
              "consumer header must not expose a token mint API");
static_assert(!HasCallerControlledTickV1<
                  latticewake::sim::progression::d6::v1::verifier_token::
                      VerifierTokenObservationV1>,
              "consumer observations must not choose expiry time");

#include "sim/progression/d6/v1/verifier_token/verifier_token_composition_v1.hpp"

namespace latticewake::sim::progression::d6::v1::verifier_token {

// This type is the explicit test-only friend of the private composition seam.
// No production consumer header exposes either it or a mint entry point.
class VerifierTokenCompositionTestAccessV1 final {
 public:
  [[nodiscard]] static VerifierTokenStatusV1 register_v1(
      const VerifierTokenRegistrationV1& request,
      VerifierTokenHandleV1& out_handle) noexcept {
    return VerifierTokenCompositionOwnerV1::register_native_composition_v1(
        request, out_handle);
  }
};

}  // namespace latticewake::sim::progression::d6::v1::verifier_token

namespace {

namespace token =
    latticewake::sim::progression::d6::v1::verifier_token;
namespace high = latticewake::sim::progression::high_dimensions;

using TestComposition = token::VerifierTokenCompositionTestAccessV1;

int failures = 0;

void expect(const bool condition, const std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

token::VerifierTokenVerificationReceiptV1 nondefault_receipt() {
  token::VerifierTokenVerificationReceiptV1 receipt{};
  receipt.status = token::VerifierTokenStatusV1::Expired;
  receipt.callback_invoked = true;
  receipt.accepted = true;
  receipt.reserved_must_be_zero = 0U;
  receipt.remaining_uses = 0x1234U;
  receipt.current_tick = UINT64_C(0x1122334455667788);
  receipt.authority_contract_id = UINT64_C(0x8877665544332211);
  receipt.authority_head = UINT64_C(0xa5a5a5a5a5a5a5a5);
  receipt.attestation_digest = UINT64_C(0x5a5a5a5a5a5a5a5a);
  return receipt;
}

high::HighDimensionExternalAttestation make_attestation(
    const std::uint64_t salt = 0U) {
  high::HighDimensionExternalAttestation attestation{};
  attestation.predecessor_dimension = 5U;
  attestation.predecessor_schema_digest = UINT64_C(0x5000000000000001) + salt;
  attestation.predecessor_heads = {
      .universe_head = UINT64_C(0x5000000000000011) + salt,
      .topology_head = UINT64_C(0x5000000000000012) + salt,
      .law_head = UINT64_C(0x5000000000000013) + salt,
      .content_head = UINT64_C(0x5000000000000014) + salt};
  attestation.source_document_digest = UINT64_C(0x5000000000000021) + salt;
  attestation.completion_event_identity = UINT64_C(0x5000000000000031) + salt;
  attestation.completion_event_version = 1U;
  attestation.committed_tick = 19U + salt;
  attestation.prior_session_head = UINT64_C(0x5000000000000041) + salt;
  attestation.actor_identity = UINT64_C(0x5000000000000051) + salt;
  attestation.actor_class = UINT64_C(0x5000000000000052) + salt;
  attestation.actor_node_id = UINT64_C(0x5000000000000053) + salt;
  attestation.actor_state_head = UINT64_C(0x5000000000000054) + salt;
  attestation.actor_energy = 700U;
  attestation.actor_cooldown_until_tick = 27U + salt;
  attestation.attestation_digest =
      high::compute_high_dimension_external_attestation_digest(attestation);
  return attestation;
}

token::VerifierTokenIdentityV1 make_identity(
    const std::uint64_t salt = 0U) {
  token::VerifierTokenIdentityV1 identity{};
  identity.session_id = UINT64_C(0x6100000000000001) + salt;
  identity.predecessor_campaign_hash = UINT64_C(0x6100000000000011) + salt;
  identity.predecessor_d5_image_digest = UINT64_C(0x6100000000000012) + salt;
  identity.migration_source_digest = UINT64_C(0x6100000000000021) + salt;
  identity.migration_destination_digest = UINT64_C(0x6100000000000022) + salt;
  identity.policy_digest = UINT64_C(0x6100000000000031) + salt;
  identity.policy_evidence_head = UINT64_C(0x6100000000000032) + salt;
  identity.substrate_manifest_digest = UINT64_C(0x6100000000000041) + salt;
  identity.substrate_chunk_digest = UINT64_C(0x6100000000000042) + salt;
  identity.substrate_evidence_head = UINT64_C(0x6100000000000043) + salt;
  identity.external_authority_contract_id =
      UINT64_C(0x6100000000000051) + salt;
  identity.external_authority_head = UINT64_C(0x6100000000000052) + salt;
  identity.external_attestation = make_attestation(salt);
  // The V3 completion-ledger facts are attestation facts, while the campaign
  // hash/image digest are also independently bound in the opaque token
  // identity.  Keep the fixture internally coherent so each mutation test
  // changes exactly one observed field.
  identity.external_attestation.predecessor_completion_provenance_digest =
      UINT64_C(0x6100000000000061) + salt;
  identity.external_attestation.predecessor_completion_issuance_sequence = 1U;
  identity.external_attestation.predecessor_campaign_version = 2U;
  identity.external_attestation.predecessor_campaign_hash =
      identity.predecessor_campaign_hash;
  identity.external_attestation.predecessor_d5_image_digest =
      identity.predecessor_d5_image_digest;
  identity.external_attestation.attestation_digest =
      high::compute_high_dimension_external_attestation_digest(
          identity.external_attestation);
  return identity;
}

struct CallbackContext final {
  token::VerifierTokenRegistryV1* registry = nullptr;
  token::VerifierTokenHandleV1 handle = 0U;
  std::uint64_t authority_contract_id = 0U;
  std::uint64_t authority_head = 0U;
  bool return_value = true;
  bool accept = true;
  bool return_wrong_authority = false;
  bool return_wrong_authority_head = false;
  bool return_wrong_attestation_digest = false;
  bool return_wrong_verification_version = false;
  bool tick_return_value = true;
  bool tick_attempt_reentry = false;
  std::uint64_t trusted_live_tick = 1U;
  std::uint32_t tick_calls = 0U;
  std::uint32_t calls = 0U;
  token::VerifierTokenStatusV1 reentry_status =
      token::VerifierTokenStatusV1::InvalidArgument;
  token::VerifierTokenStatusV1 tick_reentry_status =
      token::VerifierTokenStatusV1::InvalidArgument;
};

bool trusted_live_tick_provider(std::uint64_t& out_current_tick,
                                void* raw_context) noexcept {
  auto* context = static_cast<CallbackContext*>(raw_context);
  if (context == nullptr) return false;
  ++context->tick_calls;
  if (context->tick_attempt_reentry && context->registry != nullptr) {
    context->tick_reentry_status = context->registry->release_v1(context->handle);
  }
  if (!context->tick_return_value) return false;
  out_current_tick = context->trusted_live_tick;
  return true;
}

bool callback(const high::HighDimensionExternalAttestation& attestation,
              high::HighDimensionAttestationVerification& verification,
              void* raw_context) noexcept {
  auto* context = static_cast<CallbackContext*>(raw_context);
  if (context == nullptr) return false;
  ++context->calls;
  if (context->registry != nullptr) {
    // This must return immediately. If the registry mutex were held across
    // user code, this call would deadlock instead of tripping the fence.
    context->reentry_status = context->registry->release_v1(context->handle);
  }
  verification.accepted = context->accept;
  verification.authority_contract_id =
      context->return_wrong_authority ? context->authority_contract_id + 1U
                                      : context->authority_contract_id;
  verification.authority_head = context->return_wrong_authority_head
                                    ? context->authority_head + 1U
                                    : context->authority_head;
  verification.attestation_digest = context->return_wrong_attestation_digest
                                        ? attestation.attestation_digest + 1U
                                        : attestation.attestation_digest;
  if (context->return_wrong_verification_version) ++verification.version;
  return context->return_value;
}

token::VerifierTokenRegistrationV1 registration_for(
    CallbackContext& context,
    const token::VerifierTokenUseModeV1 mode =
        token::VerifierTokenUseModeV1::OneShot,
    const std::uint32_t lease_uses = 1U,
    const std::uint64_t salt = 0U,
    const std::uint64_t expiry = 100U) {
  token::VerifierTokenRegistrationV1 registration{};
  registration.identity = make_identity(salt);
  registration.expires_at_tick = expiry;
  registration.use_mode = mode;
  registration.lease_uses = lease_uses;
  registration.verifier = callback;
  registration.verifier_context = &context;
  registration.trusted_live_tick_provider = trusted_live_tick_provider;
  registration.trusted_live_tick_context = &context;
  context.registry = &token::VerifierTokenRegistryV1::instance();
  context.authority_contract_id =
      registration.identity.external_authority_contract_id;
  context.authority_head = registration.identity.external_authority_head;
  return registration;
}

token::VerifierTokenObservationV1 observation_for(
    const token::VerifierTokenRegistrationV1& registration) {
  token::VerifierTokenObservationV1 observation{};
  observation.identity = registration.identity;
  return observation;
}

void reseal_attestation(
    high::HighDimensionExternalAttestation& attestation) noexcept {
  attestation.attestation_digest =
      high::compute_high_dimension_external_attestation_digest(attestation);
}

void test_v3_completion_binding_registration() {
  struct RequiredFieldV3 final {
    std::string_view name;
    void (*clear)(high::HighDimensionExternalAttestation&) noexcept;
  };
  const std::array<RequiredFieldV3, 5U> required = {{
      {"predecessor completion provenance digest", [](auto& value) noexcept {
         value.predecessor_completion_provenance_digest = 0U;
       }},
      {"predecessor completion issuance sequence", [](auto& value) noexcept {
         value.predecessor_completion_issuance_sequence = 0U;
       }},
      {"predecessor campaign version", [](auto& value) noexcept {
         value.predecessor_campaign_version = 0U;
       }},
      {"predecessor campaign hash", [](auto& value) noexcept {
         value.predecessor_campaign_hash = 0U;
       }},
      {"predecessor D5 image digest", [](auto& value) noexcept {
         value.predecessor_d5_image_digest = 0U;
       }},
  }};
  for (std::size_t index = 0U; index < required.size(); ++index) {
    CallbackContext context{};
    auto registration = registration_for(context, token::VerifierTokenUseModeV1::Lease,
                                         2U, 0x80U + index);
    required[index].clear(registration.identity.external_attestation);
    reseal_attestation(registration.identity.external_attestation);
    token::VerifierTokenHandleV1 untouched = UINT64_C(0xfeedface);
    expect(TestComposition::register_v1(registration, untouched) ==
               token::VerifierTokenStatusV1::InvalidRequest &&
               untouched == UINT64_C(0xfeedface) && context.tick_calls == 0U &&
               context.calls == 0U,
           required[index].name);
  }

  for (const auto kind : {0U, 1U}) {
    CallbackContext context{};
    auto registration = registration_for(context, token::VerifierTokenUseModeV1::Lease,
                                         2U, 0x90U + kind);
    if (kind == 0U) {
      ++registration.identity.external_attestation.predecessor_campaign_hash;
    } else {
      ++registration.identity.external_attestation.predecessor_d5_image_digest;
    }
    reseal_attestation(registration.identity.external_attestation);
    token::VerifierTokenHandleV1 untouched = UINT64_C(0xabad1dea);
    expect(TestComposition::register_v1(registration, untouched) ==
               token::VerifierTokenStatusV1::InvalidRequest &&
               untouched == UINT64_C(0xabad1dea) && context.tick_calls == 0U &&
               context.calls == 0U,
           kind == 0U ? "attestation campaign hash cannot differ from token identity"
                      : "attestation D5 image digest cannot differ from token identity");
  }
}

void test_invalid_registration_and_handles() {
  auto& registry = token::VerifierTokenRegistryV1::instance();
  CallbackContext context{};
  auto invalid = registration_for(context);
  invalid.verifier = nullptr;
  token::VerifierTokenHandleV1 untouched = UINT64_C(0xfeedface);
  expect(TestComposition::register_v1(invalid, untouched) ==
             token::VerifierTokenStatusV1::CallbackMissing &&
             untouched == UINT64_C(0xfeedface),
         "missing trusted callback does not mint or overwrite a token");

  auto no_tick_source = registration_for(context);
  no_tick_source.trusted_live_tick_provider = nullptr;
  expect(TestComposition::register_v1(
             no_tick_source, untouched) == token::VerifierTokenStatusV1::CallbackMissing &&
             untouched == UINT64_C(0xfeedface),
         "missing trusted tick source does not mint or overwrite a token");

  auto malformed = registration_for(context);
  malformed.identity.external_attestation.attestation_digest++;
  expect(TestComposition::register_v1(malformed, untouched) ==
             token::VerifierTokenStatusV1::InvalidRequest &&
             untouched == UINT64_C(0xfeedface),
         "tampered attestation digest fails registration atomically");

  auto reserved = registration_for(context);
  reserved.reserved_must_be_zero[1] = 1U;
  expect(TestComposition::register_v1(reserved, untouched) ==
             token::VerifierTokenStatusV1::InvalidRequest &&
             untouched == UINT64_C(0xfeedface),
         "nonzero reserved registration bytes are rejected");

  token::VerifierTokenVerificationReceiptV1 receipt{};
  const auto observation = observation_for(registration_for(context));
  expect(registry.verify_v1(0U, observation, receipt) ==
             token::VerifierTokenStatusV1::InvalidHandle &&
             registry.release_v1(0U) == token::VerifierTokenStatusV1::InvalidHandle,
         "zero token is never a valid registry handle");
  expect(registry.verify_v1(UINT64_C(0x0000000100000000), observation, receipt) ==
             token::VerifierTokenStatusV1::InvalidHandle &&
             registry.verify_v1(UINT64_C(0x0000000000000001), observation, receipt) ==
                 token::VerifierTokenStatusV1::InvalidHandle,
         "zero-generation and zero-slot encodings fail closed");
}

void test_exact_binding_and_one_shot() {
  auto& registry = token::VerifierTokenRegistryV1::instance();
  CallbackContext context{};
  const auto registration = registration_for(context);
  token::VerifierTokenHandleV1 handle = 0U;
  expect(TestComposition::register_v1(registration, handle) ==
             token::VerifierTokenStatusV1::Ok && handle != 0U,
         "trusted native registration returns an opaque generation handle");
  context.handle = handle;

  context.trusted_live_tick = 100U;
  auto observation = observation_for(registration);
  observation.identity.session_id++;
  token::VerifierTokenVerificationReceiptV1 untouched{};
  untouched.status = token::VerifierTokenStatusV1::Expired;
  expect(registry.verify_v1(handle, observation, untouched) ==
             token::VerifierTokenStatusV1::BindingMismatch &&
             untouched.status == token::VerifierTokenStatusV1::Expired &&
             context.calls == 0U && context.tick_calls == 0U,
         "every bound session fact is checked before callback invocation");

  observation = observation_for(registration);
  context.tick_attempt_reentry = true;
  const auto status = registry.verify_v1(handle, observation, untouched);
  expect(status == token::VerifierTokenStatusV1::Ok && untouched.accepted &&
             untouched.callback_invoked && untouched.remaining_uses == 0U &&
             context.calls == 1U &&
             context.reentry_status == token::VerifierTokenStatusV1::ReentrantCall &&
             context.tick_reentry_status == token::VerifierTokenStatusV1::ReentrantCall,
         "one-shot verification accepts exact facts and fences provider/verifier reentry");
  expect(registry.verify_v1(handle, observation, untouched) ==
             token::VerifierTokenStatusV1::InvalidHandle &&
             registry.release_v1(handle) == token::VerifierTokenStatusV1::InvalidHandle,
         "consumed one-shot handle is retired immediately");
}

enum class IdentityFieldV1 : std::uint8_t {
  SessionId,
  PredecessorCampaignHash,
  PredecessorD5ImageDigest,
  MigrationSourceDigest,
  MigrationDestinationDigest,
  PolicyDigest,
  PolicyEvidenceHead,
  SubstrateManifestDigest,
  SubstrateChunkDigest,
  SubstrateEvidenceHead,
  AuthorityContractId,
  AuthorityHead,
  AttestationVersion,
  AttestationPredecessorDimension,
  AttestationPredecessorSchemaDigest,
  AttestationUniverseHead,
  AttestationTopologyHead,
  AttestationLawHead,
  AttestationContentHead,
  AttestationPredecessorCompletionProvenanceDigest,
  AttestationPredecessorCompletionIssuanceSequence,
  AttestationPredecessorCampaignVersion,
  AttestationPredecessorCampaignHash,
  AttestationPredecessorD5ImageDigest,
  AttestationSourceDocumentDigest,
  AttestationPriorPolicyDigest,
  AttestationPriorPolicyEvidenceHead,
  AttestationCompletionEventIdentity,
  AttestationCompletionEventVersion,
  AttestationCommittedTick,
  AttestationPriorSessionHead,
  AttestationActorIdentity,
  AttestationActorClass,
  AttestationActorNodeId,
  AttestationActorStateHead,
  AttestationActorEnergy,
  AttestationActorCooldownUntilTick,
  AttestationDigest,
};

struct IdentityMutationV1 final {
  std::string_view name;
  IdentityFieldV1 field;
};

constexpr std::array<IdentityMutationV1, 38U> kIdentityMutationsV1 = {{
    {"session_id", IdentityFieldV1::SessionId},
    {"predecessor_campaign_hash", IdentityFieldV1::PredecessorCampaignHash},
    {"predecessor_d5_image_digest", IdentityFieldV1::PredecessorD5ImageDigest},
    {"migration_source_digest", IdentityFieldV1::MigrationSourceDigest},
    {"migration_destination_digest", IdentityFieldV1::MigrationDestinationDigest},
    {"policy_digest", IdentityFieldV1::PolicyDigest},
    {"policy_evidence_head", IdentityFieldV1::PolicyEvidenceHead},
    {"substrate_manifest_digest", IdentityFieldV1::SubstrateManifestDigest},
    {"substrate_chunk_digest", IdentityFieldV1::SubstrateChunkDigest},
    {"substrate_evidence_head", IdentityFieldV1::SubstrateEvidenceHead},
    {"external_authority_contract_id", IdentityFieldV1::AuthorityContractId},
    {"external_authority_head", IdentityFieldV1::AuthorityHead},
    {"attestation.version", IdentityFieldV1::AttestationVersion},
    {"attestation.predecessor_dimension", IdentityFieldV1::AttestationPredecessorDimension},
    {"attestation.predecessor_schema_digest", IdentityFieldV1::AttestationPredecessorSchemaDigest},
    {"attestation.predecessor_heads.universe_head", IdentityFieldV1::AttestationUniverseHead},
    {"attestation.predecessor_heads.topology_head", IdentityFieldV1::AttestationTopologyHead},
    {"attestation.predecessor_heads.law_head", IdentityFieldV1::AttestationLawHead},
    {"attestation.predecessor_heads.content_head", IdentityFieldV1::AttestationContentHead},
    {"attestation.predecessor_completion_provenance_digest", IdentityFieldV1::AttestationPredecessorCompletionProvenanceDigest},
    {"attestation.predecessor_completion_issuance_sequence", IdentityFieldV1::AttestationPredecessorCompletionIssuanceSequence},
    {"attestation.predecessor_campaign_version", IdentityFieldV1::AttestationPredecessorCampaignVersion},
    {"attestation.predecessor_campaign_hash", IdentityFieldV1::AttestationPredecessorCampaignHash},
    {"attestation.predecessor_d5_image_digest", IdentityFieldV1::AttestationPredecessorD5ImageDigest},
    {"attestation.source_document_digest", IdentityFieldV1::AttestationSourceDocumentDigest},
    {"attestation.prior_policy_digest", IdentityFieldV1::AttestationPriorPolicyDigest},
    {"attestation.prior_policy_evidence_head", IdentityFieldV1::AttestationPriorPolicyEvidenceHead},
    {"attestation.completion_event_identity", IdentityFieldV1::AttestationCompletionEventIdentity},
    {"attestation.completion_event_version", IdentityFieldV1::AttestationCompletionEventVersion},
    {"attestation.committed_tick", IdentityFieldV1::AttestationCommittedTick},
    {"attestation.prior_session_head", IdentityFieldV1::AttestationPriorSessionHead},
    {"attestation.actor_identity", IdentityFieldV1::AttestationActorIdentity},
    {"attestation.actor_class", IdentityFieldV1::AttestationActorClass},
    {"attestation.actor_node_id", IdentityFieldV1::AttestationActorNodeId},
    {"attestation.actor_state_head", IdentityFieldV1::AttestationActorStateHead},
    {"attestation.actor_energy", IdentityFieldV1::AttestationActorEnergy},
    {"attestation.actor_cooldown_until_tick", IdentityFieldV1::AttestationActorCooldownUntilTick},
    {"attestation.attestation_digest", IdentityFieldV1::AttestationDigest},
}};

void mutate_identity_field(token::VerifierTokenIdentityV1& identity,
                           const IdentityFieldV1 field) {
  auto& attestation = identity.external_attestation;
  switch (field) {
    case IdentityFieldV1::SessionId: ++identity.session_id; break;
    case IdentityFieldV1::PredecessorCampaignHash: ++identity.predecessor_campaign_hash; break;
    case IdentityFieldV1::PredecessorD5ImageDigest: ++identity.predecessor_d5_image_digest; break;
    case IdentityFieldV1::MigrationSourceDigest: ++identity.migration_source_digest; break;
    case IdentityFieldV1::MigrationDestinationDigest: ++identity.migration_destination_digest; break;
    case IdentityFieldV1::PolicyDigest: ++identity.policy_digest; break;
    case IdentityFieldV1::PolicyEvidenceHead: ++identity.policy_evidence_head; break;
    case IdentityFieldV1::SubstrateManifestDigest: ++identity.substrate_manifest_digest; break;
    case IdentityFieldV1::SubstrateChunkDigest: ++identity.substrate_chunk_digest; break;
    case IdentityFieldV1::SubstrateEvidenceHead: ++identity.substrate_evidence_head; break;
    case IdentityFieldV1::AuthorityContractId: ++identity.external_authority_contract_id; break;
    case IdentityFieldV1::AuthorityHead: ++identity.external_authority_head; break;
    case IdentityFieldV1::AttestationVersion: ++attestation.version; break;
    case IdentityFieldV1::AttestationPredecessorDimension: ++attestation.predecessor_dimension; break;
    case IdentityFieldV1::AttestationPredecessorSchemaDigest: ++attestation.predecessor_schema_digest; break;
    case IdentityFieldV1::AttestationUniverseHead: ++attestation.predecessor_heads.universe_head; break;
    case IdentityFieldV1::AttestationTopologyHead: ++attestation.predecessor_heads.topology_head; break;
    case IdentityFieldV1::AttestationLawHead: ++attestation.predecessor_heads.law_head; break;
    case IdentityFieldV1::AttestationContentHead: ++attestation.predecessor_heads.content_head; break;
    case IdentityFieldV1::AttestationPredecessorCompletionProvenanceDigest:
      ++attestation.predecessor_completion_provenance_digest;
      break;
    case IdentityFieldV1::AttestationPredecessorCompletionIssuanceSequence:
      ++attestation.predecessor_completion_issuance_sequence;
      break;
    case IdentityFieldV1::AttestationPredecessorCampaignVersion:
      ++attestation.predecessor_campaign_version;
      break;
    case IdentityFieldV1::AttestationPredecessorCampaignHash:
      ++attestation.predecessor_campaign_hash;
      break;
    case IdentityFieldV1::AttestationPredecessorD5ImageDigest:
      ++attestation.predecessor_d5_image_digest;
      break;
    case IdentityFieldV1::AttestationSourceDocumentDigest: ++attestation.source_document_digest; break;
    case IdentityFieldV1::AttestationPriorPolicyDigest: ++attestation.prior_policy_digest; break;
    case IdentityFieldV1::AttestationPriorPolicyEvidenceHead: ++attestation.prior_policy_evidence_head; break;
    case IdentityFieldV1::AttestationCompletionEventIdentity: ++attestation.completion_event_identity; break;
    case IdentityFieldV1::AttestationCompletionEventVersion: ++attestation.completion_event_version; break;
    case IdentityFieldV1::AttestationCommittedTick: ++attestation.committed_tick; break;
    case IdentityFieldV1::AttestationPriorSessionHead: ++attestation.prior_session_head; break;
    case IdentityFieldV1::AttestationActorIdentity: ++attestation.actor_identity; break;
    case IdentityFieldV1::AttestationActorClass: ++attestation.actor_class; break;
    case IdentityFieldV1::AttestationActorNodeId: ++attestation.actor_node_id; break;
    case IdentityFieldV1::AttestationActorStateHead: ++attestation.actor_state_head; break;
    case IdentityFieldV1::AttestationActorEnergy: ++attestation.actor_energy; break;
    case IdentityFieldV1::AttestationActorCooldownUntilTick: ++attestation.actor_cooldown_until_tick; break;
    case IdentityFieldV1::AttestationDigest: ++attestation.attestation_digest; break;
  }
}

void test_each_identity_field_rejects_atomically() {
  auto& registry = token::VerifierTokenRegistryV1::instance();
  for (std::size_t index = 0U; index < kIdentityMutationsV1.size(); ++index) {
    CallbackContext context{};
    const auto registration = registration_for(
        context, token::VerifierTokenUseModeV1::Lease, 2U, 100U + index);
    token::VerifierTokenHandleV1 handle = 0U;
    expect(TestComposition::register_v1(registration, handle) ==
               token::VerifierTokenStatusV1::Ok,
           "table-driven identity mutation registration succeeds");
    context.handle = handle;
    auto observation = observation_for(registration);
    mutate_identity_field(observation.identity, kIdentityMutationsV1[index].field);
    auto receipt = nondefault_receipt();
    const auto before = receipt;
    expect(registry.verify_v1(handle, observation, receipt) ==
               token::VerifierTokenStatusV1::BindingMismatch &&
               std::memcmp(&receipt, &before, sizeof(receipt)) == 0 &&
               context.tick_calls == 0U && context.calls == 0U,
           kIdentityMutationsV1[index].name);
    expect(registry.release_v1(handle) == token::VerifierTokenStatusV1::Ok,
           "binding-mismatch lease remains explicitly releasable");
  }
}

void test_expiry_and_lease() {
  auto& registry = token::VerifierTokenRegistryV1::instance();
  CallbackContext expired_context{};
  const auto expired_registration =
      registration_for(expired_context, token::VerifierTokenUseModeV1::Lease, 2U,
                       2U, 10U);
  token::VerifierTokenHandleV1 expired_handle = 0U;
  expect(TestComposition::register_v1(expired_registration,
                                             expired_handle) ==
             token::VerifierTokenStatusV1::Ok,
         "lease registration accepts a finite expiry");
  expired_context.trusted_live_tick = 11U;
  auto expired_observation = observation_for(expired_registration);
  token::VerifierTokenVerificationReceiptV1 receipt{};
  expect(registry.verify_v1(expired_handle, expired_observation, receipt) ==
             token::VerifierTokenStatusV1::Expired &&
             expired_context.calls == 0U && receipt.current_tick == 11U,
         "trusted live tick expires token before invoking external authority");
  expired_context.trusted_live_tick = 1U;
  expect(registry.release_v1(expired_handle) ==
             token::VerifierTokenStatusV1::InvalidHandle &&
             registry.verify_v1(expired_handle, expired_observation, receipt) ==
                 token::VerifierTokenStatusV1::InvalidHandle,
         "expired generation cannot be resurrected by a later tick rollback");

  CallbackContext lease_context{};
  const auto lease_registration =
      registration_for(lease_context, token::VerifierTokenUseModeV1::Lease, 3U,
                       3U, 20U);
  token::VerifierTokenHandleV1 lease_handle = 0U;
  expect(TestComposition::register_v1(lease_registration, lease_handle) ==
             token::VerifierTokenStatusV1::Ok,
         "bounded lease registration succeeds");
  lease_context.handle = lease_handle;
  lease_context.trusted_live_tick = 20U;
  auto lease_observation = observation_for(lease_registration);
  expect(registry.verify_v1(lease_handle, lease_observation, receipt) ==
             token::VerifierTokenStatusV1::Ok && receipt.remaining_uses == 2U &&
             registry.verify_v1(lease_handle, lease_observation, receipt) ==
                 token::VerifierTokenStatusV1::Ok && receipt.remaining_uses == 1U &&
             registry.verify_v1(lease_handle, lease_observation, receipt) ==
                 token::VerifierTokenStatusV1::Ok && receipt.remaining_uses == 0U &&
             lease_context.calls == 3U,
         "lease consumes exactly one use per callback invocation");
  expect(registry.verify_v1(lease_handle, lease_observation, receipt) ==
             token::VerifierTokenStatusV1::InvalidHandle,
         "final lease use retires the generation");
}

void test_trusted_tick_source_failure_and_monotonicity() {
  auto& registry = token::VerifierTokenRegistryV1::instance();
  CallbackContext context{};
  const auto registration = registration_for(
      context, token::VerifierTokenUseModeV1::Lease, 2U, 22U, 50U);
  token::VerifierTokenHandleV1 handle = 0U;
  expect(TestComposition::register_v1(registration, handle) ==
             token::VerifierTokenStatusV1::Ok,
         "trusted-tick lease registers");
  context.handle = handle;
  const auto observation = observation_for(registration);
  token::VerifierTokenVerificationReceiptV1 receipt{};

  context.tick_return_value = false;
  expect(registry.verify_v1(handle, observation, receipt) ==
             token::VerifierTokenStatusV1::InternalFailure &&
             context.calls == 0U,
         "unavailable trusted tick fails closed before verifier invocation");

  context.tick_return_value = true;
  context.trusted_live_tick = 20U;
  expect(registry.verify_v1(handle, observation, receipt) ==
             token::VerifierTokenStatusV1::Ok && receipt.current_tick == 20U &&
             receipt.remaining_uses == 1U,
         "trusted live tick is copied to the receipt only after a valid sample");

  context.trusted_live_tick = 19U;
  expect(registry.verify_v1(handle, observation, receipt) ==
             token::VerifierTokenStatusV1::InternalFailure &&
             context.calls == 1U,
         "a backwards trusted tick sample fails closed without consuming a lease");
  expect(registry.release_v1(handle) == token::VerifierTokenStatusV1::Ok,
         "failed trusted-tick sample leaves an unexpired lease releasable");
}

void test_callback_receipt_failures_consume_use() {
  auto& registry = token::VerifierTokenRegistryV1::instance();
  CallbackContext rejected_context{};
  rejected_context.accept = false;
  const auto rejected_registration = registration_for(rejected_context);
  token::VerifierTokenHandleV1 rejected_handle = 0U;
  expect(TestComposition::register_v1(rejected_registration,
                                             rejected_handle) ==
             token::VerifierTokenStatusV1::Ok,
         "rejection callback token registers");
  rejected_context.handle = rejected_handle;
  auto observation = observation_for(rejected_registration);
  token::VerifierTokenVerificationReceiptV1 receipt{};
  expect(registry.verify_v1(rejected_handle, observation, receipt) ==
             token::VerifierTokenStatusV1::InvalidVerification &&
             receipt.callback_invoked && !receipt.accepted &&
             registry.verify_v1(rejected_handle, observation, receipt) ==
                 token::VerifierTokenStatusV1::InvalidHandle,
         "malformed accepted=false callback receipt consumes one-shot use");

  CallbackContext callback_failure_context{};
  callback_failure_context.return_value = false;
  const auto callback_failure_registration =
      registration_for(callback_failure_context, token::VerifierTokenUseModeV1::Lease,
                       2U, 4U);
  token::VerifierTokenHandleV1 callback_failure_handle = 0U;
  expect(TestComposition::register_v1(callback_failure_registration,
                                             callback_failure_handle) ==
             token::VerifierTokenStatusV1::Ok,
         "callback-failure lease token registers");
  callback_failure_context.handle = callback_failure_handle;
  observation = observation_for(callback_failure_registration);
  expect(registry.verify_v1(callback_failure_handle, observation, receipt) ==
             token::VerifierTokenStatusV1::CallbackRejected &&
             receipt.remaining_uses == 1U &&
             registry.release_v1(callback_failure_handle) ==
                 token::VerifierTokenStatusV1::Ok,
         "callback rejection consumes one lease but leaves remaining lease releasable");

  CallbackContext wrong_authority_context{};
  wrong_authority_context.return_wrong_authority = true;
  const auto wrong_authority_registration = registration_for(
      wrong_authority_context, token::VerifierTokenUseModeV1::Lease, 2U, 5U);
  token::VerifierTokenHandleV1 wrong_authority_handle = 0U;
  expect(TestComposition::register_v1(wrong_authority_registration,
                                             wrong_authority_handle) ==
             token::VerifierTokenStatusV1::Ok,
         "wrong-authority token registers");
  wrong_authority_context.handle = wrong_authority_handle;
  observation = observation_for(wrong_authority_registration);
  expect(registry.verify_v1(wrong_authority_handle, observation, receipt) ==
             token::VerifierTokenStatusV1::InvalidVerification &&
             receipt.remaining_uses == 1U &&
             registry.release_v1(wrong_authority_handle) ==
                 token::VerifierTokenStatusV1::Ok,
         "callback authority identity must match the native binding");
}

void test_invalid_observation_and_callback_receipts() {
  auto& registry = token::VerifierTokenRegistryV1::instance();
  CallbackContext invalid_context{};
  const auto invalid_registration = registration_for(
      invalid_context, token::VerifierTokenUseModeV1::Lease, 2U, 31U);
  token::VerifierTokenHandleV1 invalid_handle = 0U;
  expect(TestComposition::register_v1(invalid_registration, invalid_handle) ==
             token::VerifierTokenStatusV1::Ok,
         "invalid-observation lease registers");
  auto invalid_observation = observation_for(invalid_registration);
  ++invalid_observation.version;
  auto untouched = nondefault_receipt();
  const auto before = untouched;
  expect(registry.verify_v1(invalid_handle, invalid_observation, untouched) ==
             token::VerifierTokenStatusV1::InvalidRequest &&
             std::memcmp(&untouched, &before, sizeof(untouched)) == 0 &&
             invalid_context.tick_calls == 0U && invalid_context.calls == 0U &&
             registry.release_v1(invalid_handle) == token::VerifierTokenStatusV1::Ok,
         "invalid observation is bytewise output-atomic before provider dispatch");

  struct CallbackFaultV1 final {
    std::string_view name;
    void (*set)(CallbackContext&) noexcept;
  };
  const std::array<CallbackFaultV1, 4U> faults = {{
      {"rejected", [](CallbackContext& c) noexcept { c.accept = false; }},
      {"wrong authority head", [](CallbackContext& c) noexcept {
         c.return_wrong_authority_head = true;
       }},
      {"wrong attestation digest", [](CallbackContext& c) noexcept {
         c.return_wrong_attestation_digest = true;
       }},
      {"wrong verification version", [](CallbackContext& c) noexcept {
         c.return_wrong_verification_version = true;
       }},
  }};
  for (std::size_t index = 0U; index < faults.size(); ++index) {
    CallbackContext context{};
    faults[index].set(context);
    const auto registration = registration_for(
        context, token::VerifierTokenUseModeV1::Lease, 2U, 40U + index);
    token::VerifierTokenHandleV1 handle = 0U;
    expect(TestComposition::register_v1(registration, handle) ==
               token::VerifierTokenStatusV1::Ok,
           "callback-fault lease registers");
    context.handle = handle;
    token::VerifierTokenVerificationReceiptV1 receipt{};
    expect(registry.verify_v1(handle, observation_for(registration), receipt) ==
               token::VerifierTokenStatusV1::InvalidVerification &&
               receipt.callback_invoked && !receipt.accepted &&
               receipt.remaining_uses == 1U && context.calls == 1U &&
               registry.release_v1(handle) == token::VerifierTokenStatusV1::Ok,
           faults[index].name);
  }
}

struct BlockingContext final {
  std::atomic<bool> entered{false};
  std::atomic<bool> proceed{false};
  std::atomic<bool> provider_entered{false};
  std::atomic<bool> provider_proceed{false};
  bool block_provider = false;
  std::uint64_t authority_contract_id = 0U;
  std::uint64_t authority_head = 0U;
  std::uint64_t trusted_live_tick = 1U;
};

bool blocking_tick_provider(std::uint64_t& out_current_tick,
                            void* raw_context) noexcept {
  auto* context = static_cast<BlockingContext*>(raw_context);
  if (context == nullptr) return false;
  context->provider_entered.store(true, std::memory_order_release);
  while (context->block_provider &&
         !context->provider_proceed.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  out_current_tick = context->trusted_live_tick;
  return true;
}

bool blocking_callback(const high::HighDimensionExternalAttestation& attestation,
                       high::HighDimensionAttestationVerification& verification,
                       void* raw_context) noexcept {
  auto* context = static_cast<BlockingContext*>(raw_context);
  if (context == nullptr) return false;
  context->entered.store(true, std::memory_order_release);
  while (!context->proceed.load(std::memory_order_acquire)) std::this_thread::yield();
  verification.accepted = true;
  verification.authority_contract_id = context->authority_contract_id;
  verification.authority_head = context->authority_head;
  verification.attestation_digest = attestation.attestation_digest;
  return true;
}

void test_callback_is_outside_lock_and_release_is_busy() {
  auto& registry = token::VerifierTokenRegistryV1::instance();
  BlockingContext context{};
  token::VerifierTokenRegistrationV1 blocking_registration{};
  blocking_registration.identity = make_identity(6U);
  blocking_registration.expires_at_tick = 100U;
  blocking_registration.use_mode = token::VerifierTokenUseModeV1::Lease;
  blocking_registration.lease_uses = 2U;
  blocking_registration.verifier = blocking_callback;
  blocking_registration.verifier_context = &context;
  blocking_registration.trusted_live_tick_provider = blocking_tick_provider;
  blocking_registration.trusted_live_tick_context = &context;
  context.authority_contract_id =
      blocking_registration.identity.external_authority_contract_id;
  context.authority_head = blocking_registration.identity.external_authority_head;
  token::VerifierTokenHandleV1 handle = 0U;
  expect(TestComposition::register_v1(
             blocking_registration, handle) ==
             token::VerifierTokenStatusV1::Ok,
         "blocking callback lease registers");

  context.trusted_live_tick = 10U;
  context.block_provider = true;
  const auto observation = observation_for(blocking_registration);
  token::VerifierTokenVerificationReceiptV1 first_receipt{};
  token::VerifierTokenStatusV1 first_status =
      token::VerifierTokenStatusV1::InternalFailure;
  std::thread worker([&] {
    first_status = registry.verify_v1(handle, observation, first_receipt);
  });
  for (std::uint32_t spin = 0U;
       spin < 100000U && !context.entered.load(std::memory_order_acquire);
       ++spin) {
    std::this_thread::yield();
  }
  for (std::uint32_t spin = 0U;
       spin < 100000U && !context.provider_entered.load(std::memory_order_acquire);
       ++spin) {
    std::this_thread::yield();
  }
  expect(context.provider_entered.load(std::memory_order_acquire),
         "trusted tick provider was entered outside the registry lock");
  token::VerifierTokenVerificationReceiptV1 second_receipt{};
  expect(registry.verify_v1(handle, observation, second_receipt) ==
             token::VerifierTokenStatusV1::Busy &&
             registry.release_v1(handle) == token::VerifierTokenStatusV1::Busy,
         "other callers can acquire registry lock while provider is in flight");
  context.provider_proceed.store(true, std::memory_order_release);
  for (std::uint32_t spin = 0U;
       spin < 100000U && !context.entered.load(std::memory_order_acquire);
       ++spin) {
    std::this_thread::yield();
  }
  expect(context.entered.load(std::memory_order_acquire),
         "external verifier callback was entered after provider admission");
  expect(registry.verify_v1(handle, observation, second_receipt) ==
             token::VerifierTokenStatusV1::Busy &&
             registry.release_v1(handle) == token::VerifierTokenStatusV1::Busy,
         "other callers remain safe while verifier callback is in flight");
  context.proceed.store(true, std::memory_order_release);
  worker.join();
  expect(first_status == token::VerifierTokenStatusV1::Ok &&
             first_receipt.remaining_uses == 1U &&
             registry.release_v1(handle) == token::VerifierTokenStatusV1::Ok,
         "in-flight callback publishes one receipt and then releases cleanly");
}

void test_private_composition_root_lifecycle() {
  auto& registry = token::VerifierTokenRegistryV1::instance();
  CallbackContext context{};
  const auto registration = registration_for(context, token::VerifierTokenUseModeV1::Lease,
                                             2U, 90U);
  token::D6SessionCompositionRootV1 root{};
  token::VerifierTokenHandleV1 handle = 0U;
  expect(root.activate_v1(registration, handle) == token::VerifierTokenStatusV1::Ok &&
             handle != 0U && root.active_handle_v1() == handle,
         "private composition root owns a single minted token");
  context.handle = handle;
  token::VerifierTokenHandleV1 untouched = UINT64_C(0x12345678);
  expect(root.activate_v1(registration, untouched) == token::VerifierTokenStatusV1::Busy &&
             untouched == UINT64_C(0x12345678),
         "composition root prevents a second active borrowed-context registration");
  token::VerifierTokenVerificationReceiptV1 receipt{};
  expect(root.close_v1() == token::VerifierTokenStatusV1::Ok &&
             root.active_handle_v1() == 0U &&
             registry.verify_v1(handle, observation_for(registration), receipt) ==
                 token::VerifierTokenStatusV1::InvalidHandle &&
             root.close_v1() == token::VerifierTokenStatusV1::InvalidHandle,
         "explicit composition close retires its generation exactly once");
}

void test_generation_reuse_and_fixed_capacity() {
  auto& registry = token::VerifierTokenRegistryV1::instance();
  CallbackContext context{};
  const auto registration = registration_for(context, token::VerifierTokenUseModeV1::Lease,
                                             2U, 7U);
  token::VerifierTokenHandleV1 first = 0U;
  expect(TestComposition::register_v1(registration, first) ==
             token::VerifierTokenStatusV1::Ok &&
             registry.release_v1(first) == token::VerifierTokenStatusV1::Ok,
         "released token frees its fixed slot");
  token::VerifierTokenHandleV1 second = 0U;
  expect(TestComposition::register_v1(registration, second) ==
             token::VerifierTokenStatusV1::Ok && second != first &&
             registry.release_v1(second) == token::VerifierTokenStatusV1::Ok &&
             registry.release_v1(first) == token::VerifierTokenStatusV1::InvalidHandle,
         "slot reuse increments generation and rejects stale handles");

  std::array<token::VerifierTokenHandleV1,
             token::kMaximumLiveVerifierTokensV1>
      handles{};
  std::array<CallbackContext, token::kMaximumLiveVerifierTokensV1> contexts{};
  std::size_t registered = 0U;
  for (; registered < handles.size(); ++registered) {
    const auto request = registration_for(
        contexts[registered], token::VerifierTokenUseModeV1::Lease, 2U,
        100U + registered);
    if (TestComposition::register_v1(request, handles[registered]) !=
        token::VerifierTokenStatusV1::Ok)
      break;
  }
  expect(registered == handles.size(),
         "registry admits exactly its fixed live-token capacity");
  CallbackContext overflow_context{};
  auto overflow = registration_for(overflow_context,
                                   token::VerifierTokenUseModeV1::Lease, 2U,
                                   1000U);
  token::VerifierTokenHandleV1 untouched = UINT64_C(0xabcdef);
  expect(TestComposition::register_v1(overflow, untouched) ==
             token::VerifierTokenStatusV1::CapacityExhausted &&
             untouched == UINT64_C(0xabcdef),
         "capacity exhaustion does not overwrite caller handle");
  for (std::size_t index = 0U; index < registered; ++index)
    expect(registry.release_v1(handles[index]) ==
               token::VerifierTokenStatusV1::Ok,
           "fixed-capacity token is releasable");
}

}  // namespace

int main() {
  test_v3_completion_binding_registration();
  test_invalid_registration_and_handles();
  test_exact_binding_and_one_shot();
  test_each_identity_field_rejects_atomically();
  test_expiry_and_lease();
  test_trusted_tick_source_failure_and_monotonicity();
  test_callback_receipt_failures_consume_use();
  test_invalid_observation_and_callback_receipts();
  test_callback_is_outside_lock_and_release_is_busy();
  test_private_composition_root_lifecycle();
  test_generation_reuse_and_fixed_capacity();
  if (failures == 0) {
    std::cout << "D6 verifier-token registry tests passed\n";
  }
  return failures == 0 ? 0 : 1;
}
