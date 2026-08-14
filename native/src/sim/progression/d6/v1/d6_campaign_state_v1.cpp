#include "sim/progression/d6/v1/d6_campaign_state_v1.hpp"

#include <array>

#include "universe/progression/d5_fixture.hpp"
#include "universe/progression/production/v1/d5_to_d6_production_v1.hpp"

namespace latticewake::sim::progression::d6::v1 {
namespace {

namespace high_migration = persistence::migrations::high_dimensions;
namespace production = universe::progression::production::v1;
namespace substrate = universe::worldgen::high_dimensions::v1;

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kD6CampaignDomain = UINT64_C(0x443643414d503031);  // D6CAMP01

void hash_u8(std::uint64_t& hash, std::uint8_t value) noexcept {
  hash ^= value;
  hash *= kFnvPrime;
}
void hash_u32(std::uint64_t& hash, std::uint32_t value) noexcept {
  for (unsigned shift = 0U; shift < 32U; shift += 8U)
    hash_u8(hash, static_cast<std::uint8_t>(value >> shift));
}
void hash_u64(std::uint64_t& hash, std::uint64_t value) noexcept {
  for (unsigned shift = 0U; shift < 64U; shift += 8U)
    hash_u8(hash, static_cast<std::uint8_t>(value >> shift));
}

[[nodiscard]] substrate::ChunkRequestV1 make_chunk_request(
    const substrate::HighDimensionWorldManifestV1& manifest) noexcept {
  substrate::ChunkRequestV1 request{};
  request.key = {
      .universe_seed = UINT64_C(0x443643414d505231),  // D6CAMPR1
      .universe_identity = manifest.session_entry_schema.universe_id,
      .world_identity = manifest.session_entry_schema.world_id,
      .world_ordinal = 1U,
      .dimension = manifest.dimension,
      .axis_schema_digest = manifest.session_entry_schema.schema_digest,
      .topology_epoch = manifest.session_entry_schema.topology_epoch,
      .law_head = manifest.laws.law_head,
      .content_head = manifest.laws.content_head,
      .habitat_catalog_head = manifest.catalogs.habitat_catalog_head,
      .resource_catalog_head = manifest.catalogs.resource_catalog_head,
      .event_catalog_head = manifest.catalogs.event_catalog_head};
  for (std::uint8_t axis = 0U; axis < manifest.dimension; ++axis)
    request.key.chunk.minimum_cell[axis] =
        manifest.axes[axis].session_bounds.minimum;
  return request;
}

[[nodiscard]] D5ToD6CutoverStatus map_proposal_status(
    D6ProgressionStatus status) noexcept {
  switch (status) {
    case D6ProgressionStatus::Sealed:
      return D5ToD6CutoverStatus::HashUnavailable;
    case D6ProgressionStatus::Cancelled:
      return D5ToD6CutoverStatus::Cancelled;
    case D6ProgressionStatus::D5NotActive:
      return D5ToD6CutoverStatus::D5NotActive;
    case D6ProgressionStatus::D5ObjectiveIncomplete:
      return D5ToD6CutoverStatus::D5ObjectiveIncomplete;
    default:
      return D5ToD6CutoverStatus::ProposalRejected;
  }
}

[[nodiscard]] D5ToD6CutoverStatus map_activation_status(
    high_dimensions::HighDimensionActivationStatus status) noexcept {
  return status == high_dimensions::HighDimensionActivationStatus::Cancelled
             ? D5ToD6CutoverStatus::Cancelled
             : D5ToD6CutoverStatus::ActivationRejected;
}

[[nodiscard]] bool same_session_image(
    const high_dimensions::HighDimensionSessionImage& left,
    const high_dimensions::HighDimensionSessionImage& right) noexcept {
  return left.version == right.version && left.active == right.active &&
         left.objective_complete == right.objective_complete &&
         left.dimension == right.dimension &&
         left.policy_digest == right.policy_digest &&
         left.migration_destination_digest == right.migration_destination_digest &&
         left.external_authority_contract_id ==
             right.external_authority_contract_id &&
         left.external_authority_head == right.external_authority_head &&
         left.external_attestation_digest == right.external_attestation_digest &&
         left.substrate_manifest_digest == right.substrate_manifest_digest &&
         left.substrate_chunk_digest == right.substrate_chunk_digest &&
         left.substrate_evidence_head == right.substrate_evidence_head &&
         left.tick == right.tick && left.canonical_head == right.canonical_head &&
         left.actor_identity == right.actor_identity &&
         left.predecessor_campaign_hash == right.predecessor_campaign_hash &&
         left.runtime_scope == right.runtime_scope &&
         left.inherited_energy == right.inherited_energy &&
         left.inherited_cooldown_until_tick ==
             right.inherited_cooldown_until_tick &&
         left.threat_resolution_operational ==
             right.threat_resolution_operational &&
         left.node_id == right.node_id && left.axes == right.axes &&
         left.used_axis_mask == right.used_axis_mask &&
         left.selected_route_id == right.selected_route_id &&
         left.next_route_step == right.next_route_step &&
         left.transit_pending == right.transit_pending &&
         left.pending_transition_id == right.pending_transition_id &&
         left.arrival_tick == right.arrival_tick &&
         left.image_digest == right.image_digest;
}

[[nodiscard]] bool valid_transcript_shape(const D6Transcript& transcript) noexcept {
  if (transcript.version != kD6CampaignStateVersion ||
      transcript.entry_count > transcript.entries.size() ||
      transcript.final_canonical_hash == 0U)
    return false;
  for (std::size_t index = 0U; index < transcript.entry_count; ++index) {
    const auto& entry = transcript.entries[index];
    if (entry.canonical_hash == 0U ||
        (entry.intent.kind != high_dimensions::HighDimensionIntentKind::SelectRoute &&
         entry.intent.kind != high_dimensions::HighDimensionIntentKind::CommitTransition &&
         entry.intent.kind != high_dimensions::HighDimensionIntentKind::SettleTransition &&
         entry.intent.kind != high_dimensions::HighDimensionIntentKind::AdvanceToCooldown))
      return false;
  }
  for (std::size_t index = transcript.entry_count; index < transcript.entries.size();
       ++index) {
    if (transcript.entries[index].canonical_hash != 0U ||
        transcript.entries[index].intent.kind !=
            high_dimensions::HighDimensionIntentKind::SelectRoute ||
        transcript.entries[index].intent.route_id != 0U ||
        transcript.entries[index].intent.transition_id != 0U ||
        transcript.entries[index].intent.authority_head != 0U ||
        transcript.entries[index].intent.target_tick != 0U)
      return false;
  }
  return true;
}

[[nodiscard]] bool same_transcript_entry(const D6TranscriptEntry& left,
                                          const D6TranscriptEntry& right) noexcept {
  return left.intent.kind == right.intent.kind &&
         left.intent.route_id == right.intent.route_id &&
         left.intent.transition_id == right.intent.transition_id &&
         left.intent.authority_head == right.intent.authority_head &&
         left.intent.target_tick == right.intent.target_tick &&
         left.canonical_hash == right.canonical_hash;
}

[[nodiscard]] bool same_transcript(
    const D6Transcript& left, const D6Transcript& right) noexcept {
  if (left.version != right.version || left.entry_count != right.entry_count ||
      left.final_canonical_hash != right.final_canonical_hash)
    return false;
  for (std::size_t index = 0U; index < left.entries.size(); ++index) {
    if (!same_transcript_entry(left.entries[index], right.entries[index])) return false;
  }
  return true;
}

}  // namespace

D6CampaignSnapshot D6CampaignState::snapshot() const noexcept {
  D6CampaignSnapshot result{};
  if (!active_ || !persistence_material_) return result;
  result.phase = CampaignPhase::D6;
  result.canonical_hash = canonical_hash_;
  result.predecessor_campaign_hash = predecessor_campaign_hash_;
  result.predecessor_d5_image_digest =
      persistence_material_->predecessor_campaign.d5.image_digest;
  result.proposal_digest = proposal_.proposal_digest;
  result.topology = authority_.snapshot();
  return result;
}

bool D6CampaignState::export_transcript(D6Transcript& output) const noexcept {
  if (!active_ || canonical_hash_ == 0U ||
      transcript_count_ > kMaximumD6TranscriptEntries)
    return false;
  D6Transcript candidate{};
  candidate.entry_count = transcript_count_;
  candidate.entries = transcript_;
  candidate.final_canonical_hash = canonical_hash_;
  output = candidate;
  return true;
}

bool D6CampaignState::export_persistence_image(
    D6CampaignPersistenceImage& output) const noexcept {
  if (!active_ || canonical_hash_ == 0U ||
      transcript_count_ > kMaximumD6TranscriptEntries ||
      proposal_.proposal_digest == 0U ||
      predecessor_campaign_hash_ == 0U ||
      !persistence_material_ ||
      persistence_material_->predecessor_campaign.d5.image_digest == 0U) {
    return false;
  }
  high_dimensions::HighDimensionSessionImage session{};
  D6Transcript transcript{};
  if (!authority_.export_image(session) || session.image_digest == 0U ||
      !export_transcript(transcript) ||
      transcript.final_canonical_hash != canonical_hash_) {
    return false;
  }
  D6CampaignPersistenceImage candidate{};
  candidate.predecessor_campaign_hash = predecessor_campaign_hash_;
  candidate.predecessor_d5_image_digest =
      persistence_material_->predecessor_campaign.d5.image_digest;
  candidate.proposal_digest = proposal_.proposal_digest;
  candidate.migration = proposal_.migration;
  candidate.session = session;
  candidate.transcript = transcript;
  candidate.canonical_hash = canonical_hash_;
  output = candidate;
  return true;
}

bool D6CampaignState::export_persistence_material(
    std::shared_ptr<const D6CampaignPersistenceMaterialV1>& output) const
    noexcept {
  if (!active_ || canonical_hash_ == 0U || !persistence_material_ ||
      persistence_material_->predecessor_campaign.phase != CampaignPhase::D5 ||
      persistence_material_->predecessor_campaign.campaign_hash !=
          predecessor_campaign_hash_ ||
      persistence_material_->predecessor_campaign.d5.image_digest == 0U ||
      persistence_material_->predecessor_campaign.d4_anchor.d4.climate.enabled !=
          static_cast<bool>(persistence_material_->predecessor_climate_setup) ||
      persistence_material_->migration.receipt != proposal_.migration ||
      persistence_material_->migration.original_bytes.empty() ||
      persistence_material_->migration.successor_bytes.empty() ||
      persistence_material_->migration.original_bytes.size() >
          high_migration::kMaximumHighDimensionMigrationBytes ||
      persistence_material_->migration.successor_bytes.size() >
          high_migration::kMaximumHighDimensionMigrationBytes) {
    return false;
  }
  output = persistence_material_;
  return true;
}

D6CampaignImportStatus D6CampaignState::import_persistence_image(
    const D4ToD5CampaignCutover& predecessor,
    const D6CampaignPersistenceImage& image,
    const D6CampaignColdImportRequest& request) noexcept {
  if (request.cancellation_requested) return D6CampaignImportStatus::Cancelled;
  if (active_) return D6CampaignImportStatus::InvalidImage;
  if (image.version != kD6CampaignPersistenceImageVersion)
    return D6CampaignImportStatus::UnsupportedVersion;
  if (image.predecessor_campaign_hash == 0U ||
      image.predecessor_d5_image_digest == 0U || image.proposal_digest == 0U ||
      image.canonical_hash == 0U || !valid_transcript_shape(image.transcript) ||
      image.transcript.final_canonical_hash != image.canonical_hash ||
      image.session.version != high_dimensions::kHighDimensionSessionVersion ||
      !image.session.active || image.session.dimension != kD6Dimension ||
      image.session.image_digest == 0U ||
      image.session.image_digest !=
          high_dimensions::compute_high_dimension_session_image_digest(image.session))
    return D6CampaignImportStatus::InvalidImage;
  if (request.migration == nullptr || request.verifier == nullptr ||
      request.migration->receipt != image.migration ||
      request.migration->original_bytes.empty() ||
      request.migration->successor_bytes.empty())
    return D6CampaignImportStatus::InvalidMigration;
  D5SessionStateImage predecessor_state{};
  if (predecessor.phase() != CampaignPhase::D5 ||
      predecessor.campaign_hash() != image.predecessor_campaign_hash ||
      !predecessor.d5_session().export_state(predecessor_state) ||
      predecessor_state.image_digest != image.predecessor_d5_image_digest)
    return D6CampaignImportStatus::InvalidImage;
  CampaignStateImage predecessor_campaign{};
  if (!predecessor.export_state(predecessor_campaign) ||
      predecessor_campaign.d4_anchor.d4.climate.enabled !=
          static_cast<bool>(request.predecessor_climate_setup)) {
    return D6CampaignImportStatus::InvalidImage;
  }

  D6CampaignState candidate{};
  const D5ToD6CutoverRequest activation{
      .migration = request.migration,
      .verifier = request.verifier,
      .verifier_context = request.verifier_context,
      .predecessor_climate_setup = request.predecessor_climate_setup,
      .cancellation_requested = false,
      .cancel_after_work_units = request.cancel_after_work_units,
      .worker_count_hint = request.worker_count_hint};
  const auto cutover = candidate.cut_over(predecessor, activation);
  if (cutover == D5ToD6CutoverStatus::Cancelled)
    return D6CampaignImportStatus::Cancelled;
  if (cutover != D5ToD6CutoverStatus::CutOver)
    return D6CampaignImportStatus::ActivationRejected;
  if (candidate.proposal_.proposal_digest != image.proposal_digest ||
      candidate.proposal_.migration != image.migration)
    return D6CampaignImportStatus::InvalidMigration;
  for (std::size_t index = 0U; index < image.transcript.entry_count; ++index) {
    const auto receipt = candidate.submit(image.transcript.entries[index].intent);
    if (receipt.status != high_dimensions::HighDimensionIntentStatus::Committed)
      return D6CampaignImportStatus::TranscriptRejected;
    if (candidate.canonical_hash_ != image.transcript.entries[index].canonical_hash)
      return D6CampaignImportStatus::HashMismatch;
  }
  D6CampaignPersistenceImage rebuilt{};
  if (!candidate.export_persistence_image(rebuilt) ||
      rebuilt.canonical_hash != image.canonical_hash ||
      !same_session_image(rebuilt.session, image.session) ||
      !same_transcript(rebuilt.transcript, image.transcript))
    return D6CampaignImportStatus::HashMismatch;
  *this = candidate;
  return D6CampaignImportStatus::Imported;
}

std::uint64_t D6CampaignState::compute_hash(
    const std::uint64_t predecessor_campaign_hash,
    const D5SessionStateImage& predecessor_state,
    const D6ProgressionProposalV1& proposal,
    const high_dimensions::HighDimensionSessionAuthority& authority,
    const std::array<D6TranscriptEntry, kMaximumD6TranscriptEntries>& transcript,
    const std::size_t transcript_count) noexcept {
  if (predecessor_campaign_hash == 0U || predecessor_state.image_digest == 0U ||
      proposal.proposal_digest == 0U || transcript_count > transcript.size())
    return 0U;
  high_dimensions::HighDimensionSessionImage image{};
  if (!authority.export_image(image) || image.image_digest == 0U)
    return 0U;
  std::uint64_t hash = kFnvOffset;
  hash_u64(hash, kD6CampaignDomain);
  hash_u32(hash, kD6CampaignStateVersion);
  hash_u64(hash, predecessor_campaign_hash);
  hash_u64(hash, predecessor_state.image_digest);
  hash_u64(hash, predecessor_state.canonical_head);
  hash_u64(hash, proposal.proposal_digest);
  hash_u64(hash, proposal.substrate.manifest_digest);
  hash_u64(hash, proposal.substrate.chunk_digest);
  hash_u64(hash, image.image_digest);
  hash_u64(hash, image.canonical_head);
  hash_u64(hash, static_cast<std::uint64_t>(transcript_count));
  for (std::size_t index = 0U; index < transcript_count; ++index) {
    const auto& entry = transcript[index];
    hash_u8(hash, static_cast<std::uint8_t>(entry.intent.kind));
    hash_u64(hash, entry.intent.route_id);
    hash_u64(hash, entry.intent.transition_id);
    hash_u64(hash, entry.intent.authority_head);
    hash_u64(hash, entry.intent.target_tick);
    hash_u64(hash, entry.canonical_hash);
  }
  return hash;
}

D5ToD6CutoverStatus D6CampaignState::cut_over(
    const D4ToD5CampaignCutover& predecessor,
    const D5ToD6CutoverRequest& request) noexcept {
  if (active_) return D5ToD6CutoverStatus::AlreadyInD6;
  if (request.cancellation_requested) return D5ToD6CutoverStatus::Cancelled;
  if (predecessor.phase() != CampaignPhase::D5)
    return D5ToD6CutoverStatus::D5NotActive;
  if (request.migration == nullptr || request.verifier == nullptr)
    return D5ToD6CutoverStatus::ProposalRejected;

  const auto predecessor_campaign_hash = predecessor.campaign_hash();
  D5SessionStateImage predecessor_state{};
  if (predecessor_campaign_hash == 0U ||
      !predecessor.d5_session().export_state(predecessor_state) ||
      !predecessor_state.active)
    return D5ToD6CutoverStatus::D5NotActive;
  if (!predecessor_state.objective_complete)
    return D5ToD6CutoverStatus::D5ObjectiveIncomplete;

  std::shared_ptr<D6CampaignPersistenceMaterialV1> persistence_material{};
  try {
    persistence_material = std::make_shared<D6CampaignPersistenceMaterialV1>();
    if (!predecessor.export_state(persistence_material->predecessor_campaign) ||
        persistence_material->predecessor_campaign.phase != CampaignPhase::D5 ||
        persistence_material->predecessor_campaign.campaign_hash !=
            predecessor_campaign_hash ||
        persistence_material->predecessor_campaign.d5.image_digest == 0U ||
        persistence_material->predecessor_campaign.d5.image_digest !=
            predecessor_state.image_digest ||
        persistence_material->predecessor_campaign.d4_anchor.d4.climate.enabled !=
            static_cast<bool>(request.predecessor_climate_setup) ||
        request.migration->original_bytes.empty() ||
        request.migration->successor_bytes.empty() ||
        request.migration->original_bytes.size() >
            high_migration::kMaximumHighDimensionMigrationBytes ||
        request.migration->successor_bytes.size() >
            high_migration::kMaximumHighDimensionMigrationBytes) {
      return D5ToD6CutoverStatus::ProposalRejected;
    }
    persistence_material->predecessor_climate_setup =
        request.predecessor_climate_setup;
    persistence_material->migration = *request.migration;
  } catch (const std::bad_alloc&) {
    return D5ToD6CutoverStatus::AllocationFailure;
  } catch (const std::length_error&) {
    return D5ToD6CutoverStatus::AllocationFailure;
  }

  const auto d5_policy = universe::progression::make_d5_live_product_fixture();
  universe::progression::MandatoryAxisAdmission d5_admission{};
  if (universe::progression::admit_mandatory_axis_policy(d5_policy,
                                                           d5_admission) !=
      universe::progression::MandatoryAxisStatus::Valid)
    return D5ToD6CutoverStatus::InvalidProductionPolicy;
  production::D6ProductionPolicyV1 production_policy{};
  if (production::build_d6_production_policy_v1({}, production_policy) !=
          production::D6ProductionStatusV1::Valid ||
      production::admit_d6_production_policy_v1(production_policy) !=
          production::D6ProductionStatusV1::Valid)
    return D5ToD6CutoverStatus::InvalidProductionPolicy;

  D6ProgressionProposalV1 proposal{};
  const D6ProgressionRequestV1 seal_request{
      .d5_authority = &predecessor.d5_session(),
      .completed_campaign = &persistence_material->predecessor_campaign,
      .d5_policy = &d5_policy,
      .d5_admission = &d5_admission,
      .migration = request.migration,
      .d6_policy = &production_policy.policy,
      .d6_admission = &production_policy.admission,
      .substrate_manifest = &production_policy.substrate,
      .chunk_request = make_chunk_request(production_policy.substrate),
      .actor_identity = predecessor_state.actor.actor_id,
      .cancel_after_work_units = request.cancel_after_work_units,
      .worker_count_hint = request.worker_count_hint};
  const auto sealed = seal_d5_to_d6(seal_request, proposal);
  if (sealed != D6ProgressionStatus::Sealed)
    return map_proposal_status(sealed);

  high_dimensions::HighDimensionSessionAuthority authority{};
  const high_dimensions::HighDimensionActivationRequest activation{
      .migration = request.migration,
      .current_policy = &production_policy.policy,
      .current_admission = &production_policy.admission,
      .prior_completion = proposal.predecessor_external_attestation,
      .verify_prior_completion = request.verifier,
      .verifier_context = request.verifier_context,
      .actor_identity = proposal.actor_identity,
      .projection = {.schema_id = production_policy.policy.projection.schema_id,
                     .hidden_axis_mask = production_policy.policy.projection.hidden_axis_mask,
                     .route_preview_capacity = production_policy.policy.projection.required_route_previews,
                     .disclosure_flags = production_policy.policy.projection.disclosure_flags},
      .d6_substrate_evidence = &proposal.substrate};
  const auto activated = authority.activate(activation);
  if (activated != high_dimensions::HighDimensionActivationStatus::Activated)
    return map_activation_status(activated);

  const std::array<D6TranscriptEntry, kMaximumD6TranscriptEntries> transcript{};
  const auto hash = compute_hash(predecessor_campaign_hash, predecessor_state,
                                 proposal, authority, transcript, 0U);
  if (hash == 0U) return D5ToD6CutoverStatus::HashUnavailable;

  // The first visible D6 byte is assigned only after every borrowed input was
  // consumed and every candidate succeeded.
  active_ = true;
  predecessor_campaign_hash_ = predecessor_campaign_hash;
  persistence_material_ = std::move(persistence_material);
  proposal_ = proposal;
  authority_ = authority;
  transcript_ = transcript;
  transcript_count_ = 0U;
  canonical_hash_ = hash;
  return D5ToD6CutoverStatus::CutOver;
}

high_dimensions::HighDimensionIntentReceipt D6CampaignState::submit(
    const high_dimensions::HighDimensionIntent& intent) noexcept {
  if (!active_) return authority_.submit(intent);
  if (transcript_count_ == kMaximumD6TranscriptEntries) {
    const auto snapshot = authority_.snapshot();
    return {.status = high_dimensions::HighDimensionIntentStatus::IllegalTransition,
            .canonical_head = snapshot.canonical_head,
            .committed_tick = snapshot.tick};
  }
  auto candidate_authority = authority_;
  const auto receipt = candidate_authority.submit(intent);
  if (receipt.status != high_dimensions::HighDimensionIntentStatus::Committed)
    return receipt;
  auto candidate_transcript = transcript_;
  candidate_transcript[transcript_count_] = {.intent = intent, .canonical_hash = 0U};
  if (!persistence_material_) {
    const auto snapshot = authority_.snapshot();
    return {.status = high_dimensions::HighDimensionIntentStatus::ArithmeticOverflow,
            .canonical_head = snapshot.canonical_head,
            .committed_tick = snapshot.tick};
  }
  const auto hash = compute_hash(predecessor_campaign_hash_,
                                 persistence_material_->predecessor_campaign.d5,
                                 proposal_, candidate_authority,
                                 candidate_transcript,
                                 transcript_count_ + 1U);
  if (hash == 0U) {
    const auto snapshot = authority_.snapshot();
    return {.status = high_dimensions::HighDimensionIntentStatus::ArithmeticOverflow,
            .canonical_head = snapshot.canonical_head,
            .committed_tick = snapshot.tick};
  }
  candidate_transcript[transcript_count_].canonical_hash = hash;
  authority_ = candidate_authority;
  transcript_ = candidate_transcript;
  ++transcript_count_;
  canonical_hash_ = hash;
  return receipt;
}

}  // namespace latticewake::sim::progression::d6::v1
