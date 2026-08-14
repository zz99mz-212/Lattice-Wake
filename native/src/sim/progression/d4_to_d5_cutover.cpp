#include "sim/progression/d4_to_d5_cutover.hpp"

#include <array>
#include <cstddef>
#include <limits>
#include <memory>
#include <new>
#include <span>
#include <string_view>
#include <vector>

#include "content/catalog/overlay_v2.hpp"
#include "persistence/migrations/d4_to_d5.hpp"

namespace latticewake::sim::progression {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kCampaignDomain = UINT64_C(0x4434544f44354331); // D4TOD5C1
constexpr std::uint64_t kMigrationPolicyId = UINT64_C(0x4434544f44355031);
constexpr std::uint64_t kMigrationDecisionId = UINT64_C(0x4434544f44355032);
constexpr std::uint64_t kConsequenceAdmissionDomain =
    UINT64_C(0x4435434f4e534144); // D5CONSAD

void hash_u64(std::uint64_t &value, std::uint64_t input) noexcept {
  for (unsigned shift = 0; shift < 64U; shift += 8U) {
    value ^= (input >> shift) & UINT64_C(0xff);
    value *= kFnvPrime;
  }
}

void hash_actor(std::uint64_t &value, const actors::ActorView &actor) noexcept {
  hash_u64(value, actor.id.slot);
  hash_u64(value, actor.id.generation);
  hash_u64(value, actor.identity.universe_generation);
  hash_u64(value, actor.identity.spawn_serial);
  hash_u64(value, actor.content_generation);
  hash_u64(value, static_cast<std::uint8_t>(actor.archetype.classification));
  hash_u64(value, actor.archetype.stable_id);
  hash_u64(value, actor.archetype.generation);
  hash_u64(value, static_cast<std::uint8_t>(actor.team));
  const auto hash_pool = [&value](const actors::ResourcePool &pool) noexcept {
    hash_u64(value, static_cast<std::uint32_t>(pool.current.milli_units));
    hash_u64(value, static_cast<std::uint32_t>(pool.maximum.milli_units));
  };
  hash_pool(actor.resources.vitality);
  hash_pool(actor.resources.stability);
  hash_pool(actor.resources.lattice_energy);
  hash_pool(actor.resources.supplies);
  hash_u64(value, actor.inventory_count);
  for (const auto &item : actor.inventory) {
    hash_u64(value, item.item_id);
    hash_u64(value, item.content_generation);
  }
  hash_u64(value, actor.status_count);
  for (const auto &status : actor.statuses) {
    hash_u64(value, static_cast<std::uint8_t>(status.kind));
    hash_u64(value, static_cast<std::uint8_t>(status.time_basis));
    hash_u64(value, static_cast<std::uint32_t>(status.intensity.milli_units));
    hash_u64(value, status.remaining_ticks);
  }
  hash_u64(value, actor.defeated ? 1U : 0U);
}

[[nodiscard]] bool valid_player(const checkpoint::CanonicalBaseState &state,
                                const universe::progression::MandatoryAxisPolicy &policy,
                                actors::ActorView &output) noexcept {
  if (state.d4.player == actors::kInvalidActorId ||
      state.d4.player.slot >= state.d4.roster.slots.size())
    return false;
  const auto &slot = state.d4.roster.slots[state.d4.player.slot];
  if (!slot.occupied || slot.generation != state.d4.player.generation ||
      slot.actor.id != state.d4.player ||
      slot.actor.team != actors::Team::Player || slot.actor.defeated ||
      slot.actor.resources.lattice_energy.current.milli_units < 0 ||
      slot.actor.resources.lattice_energy.maximum.milli_units < 0 ||
      state.d4.transit[0].phase != universe::ActorTransitState::Phase::AtNode ||
      state.d4.transit[0].position.dimension != 4U)
    return false;
  for (std::size_t axis = 0; axis < 4U; ++axis) {
    if (state.d4.transit[0].position.axes[axis] !=
        policy.nodes[0].coordinate.axes[axis])
      return false;
  }
  output = slot.actor;
  return true;
}

[[nodiscard]] persistence::migrations::SaveContract
source_contract(const universe::progression::MandatoryAxisPolicy &policy) noexcept {
  return {.format_version = persistence::migrations::kMigrationSaveFormatVersion,
          .coordinate_schema = policy.predecessor_schema,
          .heads = {.universe_head = policy.heads.universe_head,
                    .topology_head = policy.heads.topology_head,
                    .law_head = policy.heads.law_head,
                    .content_head = policy.heads.content_head}};
}

// The migration records are an injective, bounded transport witness.  The
// full CanonicalBaseState remains the immutable D4 anchor, so fields whose
// native representation is richer than SAV-003 (climate, causal graph and
// combat trails) cannot be silently discarded or re-authored by D5.
[[nodiscard]] bool build_source_document(
    const checkpoint::CanonicalBaseState &state,
    const universe::progression::MandatoryAxisPolicy &policy,
    persistence::migrations::SaveDocument &output) noexcept {
  using persistence::migrations::CanonicalRecord;
  using persistence::migrations::RecordKind;
  persistence::migrations::SaveDocument candidate{};
  candidate.contract = source_contract(policy);
  try {
    candidate.records.reserve(256U);
    std::uint64_t next_identity = 1U;
    auto append = [&](RecordKind kind, std::uint64_t state_identity,
                            std::uint64_t reference_identity,
                            std::uint64_t causal_head,
                            std::uint64_t resource,
                            const std::array<std::int64_t, universe::kAxisCapacity> &axes) {
      if (next_identity == 0U ||
          candidate.records.size() >= persistence::migrations::kMaximumMigrationRecords)
        return false;
      candidate.records.push_back({.kind = kind,
                                   .identity = next_identity++,
                                   .axes = axes,
                                   .state_identity = state_identity,
                                   .reference_identity = reference_identity,
                                   .causal_head = causal_head,
                                   .resource_quantity = resource});
      return true;
    };
    for (const auto &slot : state.d4.roster.slots) {
      if (!slot.occupied) continue;
      const auto &actor = slot.actor;
      std::array<std::int64_t, universe::kAxisCapacity> axes{};
      for (const auto &transit : state.d4.transit) {
        if (transit.actor_id == actor.id.slot) {
          axes = transit.position.axes;
          break;
        }
      }
      if (!append(RecordKind::Entity, actor.identity.spawn_serial,
                  actor.archetype.stable_id, actor.identity.universe_generation,
                  static_cast<std::uint64_t>(actor.resources.lattice_energy.current.milli_units),
                  axes)) return false;
      for (std::size_t index = 0; index < actor.inventory_count; ++index) {
        if (!append(RecordKind::Inventory, actor.inventory[index].item_id,
                    actor.id.slot, actor.inventory[index].content_generation,
                    1U, axes)) return false;
      }
      for (std::size_t index = 0; index < actor.status_count; ++index) {
        const auto &status = actor.statuses[index];
        if (!append(RecordKind::Wound, static_cast<std::uint8_t>(status.kind),
                    static_cast<std::uint8_t>(status.time_basis),
                    status.remaining_ticks,
                    static_cast<std::uint64_t>(status.intensity.milli_units),
                    axes)) return false;
      }
    }
    for (const auto &transit : state.d4.transit) {
      if (!append(RecordKind::TopologyReference, transit.node_id,
                  transit.active_seam_id, transit.state_head, transit.energy,
                  transit.position.axes)) return false;
    }
    for (std::size_t index = 0; index < state.d4.causal.count; ++index) {
      const auto &event = state.d4.causal.events[index];
      if (!append(RecordKind::CausalEvent, event.id, event.node_id,
                  event.predecessor_id, event.observation_tick, {})) return false;
    }
    for (std::size_t index = 0; index < state.d4.combat.event_count; ++index) {
      const auto &event = state.d4.combat.events[index];
      if (!append(RecordKind::Resource, event.event_id, event.causation_id,
                  event.predecessor_event_id,
                  static_cast<std::uint64_t>(event.vitality_effect.milli_units),
                  {})) return false;
    }
  } catch (const std::bad_alloc &) {
    return false;
  } catch (const std::length_error &) {
    return false;
  }
  output = std::move(candidate);
  return true;
}

[[nodiscard]] std::uint64_t compute_campaign_hash(
    const std::uint32_t state_image_version,
    const checkpoint::CanonicalBaseState &anchor,
    const D4CompletionAttestation &completion,
    const universe::progression::MandatoryAxisPolicy &policy,
    const universe::progression::D5ProductWorldgenLink &worldgen_link,
    const persistence::migrations::MigrationResult &migration,
    const actors::ActorView &player, const D5SessionAuthority &session,
    const D5CompletionProvenanceV1 &completion_provenance,
    const D5ConsequenceState &consequence,
    const D5DeceptionState &deception) noexcept {
  std::uint64_t value = kFnvOffset;
  hash_u64(value, kCampaignDomain);
  hash_u64(value, anchor.state_digest);
  hash_u64(value, anchor.canonical_hash);
  hash_u64(value, completion.attestation_digest);
  hash_u64(value, completion.completion_facts_digest);
  hash_u64(value, policy.policy_digest);
  hash_u64(value, worldgen_link.policy_topology_head);
  hash_u64(value, worldgen_link.world_candidate_digest);
  hash_u64(value, worldgen_link.world_admission_evidence_head);
  hash_u64(value, migration.receipt.source_digest);
  hash_u64(value, migration.receipt.destination_digest);
  hash_u64(value, migration.receipt.mandatory_axis_policy_digest);
  hash_u64(value, migration.receipt.mandatory_axis_evidence_head);
  hash_actor(value, player);
  D5SessionStateImage image{};
  if (!session.export_state(image)) return 0U;
  hash_u64(value, image.image_digest);
  // V2+ commit the one-shot completion witness without incorporating its
  // derived post-commit hash.  This creates the non-circular chain
  // predecessor campaign -> witness -> final campaign.
  if (state_image_version >= kCampaignStateImageVersionV2) {
    hash_u64(value, state_image_version);
    hash_u64(value, completion_provenance.issuance_sequence);
    hash_u64(value, completion_provenance.provenance_digest);
  }
  if (state_image_version >= kCampaignStateImageVersionV3) {
    hash_u64(value, consequence.continuity_digest);
    hash_u64(value, consequence.admitted_overlay_digest);
    hash_u64(value, consequence.state_digest);
  }
  if (state_image_version >= kCampaignStateImageVersion) {
    hash_u64(value, deception.evidence_chain_head);
    hash_u64(value, deception.state_digest);
  }
  return value;
}

[[nodiscard]] bool derive_consequence_authority(
    const checkpoint::CanonicalBaseState &anchor,
    const D4CompletionAttestation &completion,
    const universe::progression::MandatoryAxisPolicy &policy,
    const universe::progression::D5ProductWorldgenLink &worldgen,
    D5ContinuityState &continuity, D5ConsequenceAdmission &admission,
    D5ConsequenceState &unresolved) noexcept {
  if (derive_d5_continuity(anchor, completion, continuity) !=
      D5ContinuityStatus::Derived)
    return false;
  // Reconstruct the exact source-authored product overlay and bind its parent
  // pin to the catalog bytes already admitted into the immutable D4 anchor.
  // Earlier revisions used a locally mixed number here; that proved
  // continuity but did not identify authored narrative bytes. The catalog
  // overlay tests independently admit this same graph against those exact D4
  // bytes, while this authority encodes, decodes, re-encodes, and checks the
  // required semantic identities before publishing its durable digest.
  auto cooked = std::unique_ptr<content::overlay_v2::CookedOverlay>(
      new (std::nothrow) content::overlay_v2::CookedOverlay{});
  auto canonical = std::unique_ptr<content::overlay_v2::CanonicalBytes>(
      new (std::nothrow) content::overlay_v2::CanonicalBytes{});
  auto decoded = std::unique_ptr<content::overlay_v2::CookedOverlay>(
      new (std::nothrow) content::overlay_v2::CookedOverlay{});
  auto reencoded = std::unique_ptr<content::overlay_v2::CanonicalBytes>(
      new (std::nothrow) content::overlay_v2::CanonicalBytes{});
  if (!cooked || !canonical || !decoded || !reencoded) return false;
  *cooked = content::overlay_v2::make_d5_product_overlay();
  cooked->header.parent = {
      .content_generation = anchor.configuration.content_setup.content_generation,
      .catalog_digest = anchor.configuration.content_setup.catalog_digest,
      .canonical_size = anchor.configuration.content_setup.canonical_bytes};
  if (content::overlay_v2::encode_canonical(*cooked, *canonical) !=
          content::overlay_v2::AdmissionStatus::Valid ||
      content::overlay_v2::decode_canonical(
          std::span<const std::byte>(canonical->bytes).first(canonical->size),
          *decoded) != content::overlay_v2::AdmissionStatus::Valid ||
      content::overlay_v2::encode_canonical(*decoded, *reencoded) !=
          content::overlay_v2::AdmissionStatus::Valid ||
      !content::overlay_v2::full_byte_equal(*canonical, *reencoded))
    return false;
  const auto required = [&decoded](std::string_view identity,
                                   content::overlay_v2::EntryCategory category,
                                   content::overlay_v2::Semantic semantics) noexcept {
    for (std::size_t index = 0U; index < decoded->entry_count; ++index) {
      const auto &entry = decoded->entries[index];
      if (entry.id.view() == identity)
        return entry.category == category &&
               content::overlay_v2::has_all(entry.semantic, semantics);
    }
    return false;
  };
  if (!required("lore.kindly-null-false-witness",
                content::overlay_v2::EntryCategory::Lore,
                content::overlay_v2::Semantic::Counterplay |
                    content::overlay_v2::Semantic::AccessibilityCue) ||
      !required("faction.gloam-concord",
                content::overlay_v2::EntryCategory::Faction,
                content::overlay_v2::Semantic::Counterplay) ||
      !required("tell.null-witness",
                content::overlay_v2::EntryCategory::Tell,
                content::overlay_v2::Semantic::AccessibilityCue) ||
      !required("echo.kindly-null-whisper",
                content::overlay_v2::EntryCategory::Echo,
                content::overlay_v2::Semantic::BoundedAi |
                    content::overlay_v2::Semantic::Counterplay))
    return false;
  const std::uint64_t overlay =
      content::overlay_v2::canonical_digest(*canonical);
  if (overlay == 0U) return false;
  std::uint64_t head = kFnvOffset;
  hash_u64(head, kConsequenceAdmissionDomain);
  hash_u64(head, anchor.state_digest);
  hash_u64(head, completion.attestation_digest);
  hash_u64(head, policy.policy_digest);
  hash_u64(head, policy.heads.content_head);
  hash_u64(head, worldgen.world_candidate_digest);
  hash_u64(head, worldgen.world_admission_evidence_head);
  hash_u64(head, continuity.continuity_digest);
  hash_u64(head, overlay);
  if (head == 0U) return false;
  admission = {.continuity_digest = continuity.continuity_digest,
               .admitted_overlay_digest = overlay,
               .parent_d4_anchor_digest = anchor.state_digest,
               .canonical_head = head};
  return derive_d5_consequence_state(anchor, completion, continuity, admission,
                                     unresolved) ==
         D5ConsequenceStatus::Derived;
}

[[nodiscard]] bool same_d5_state_image(const D5SessionStateImage &left,
                                       const D5SessionStateImage &right) noexcept {
  return left.version == right.version && left.active == right.active &&
         left.objective_complete == right.objective_complete &&
         left.d4_state_digest == right.d4_state_digest &&
         left.migration_destination_digest == right.migration_destination_digest &&
         left.policy_digest == right.policy_digest &&
         left.canonical_head == right.canonical_head && left.tick == right.tick &&
         left.actor == right.actor && left.selected_route_id == right.selected_route_id &&
         left.next_route_step == right.next_route_step &&
         left.image_digest == right.image_digest;
}

[[nodiscard]] bool empty_completion_provenance(
    const D5CompletionProvenanceV1 &value) noexcept {
  const D5SessionStateImage empty_state{};
  const D5Intent empty_intent{};
  return value.version == kD5CompletionProvenanceVersionV1 &&
         !value.issued && value.issuance_sequence == 0U &&
         value.session_id == 0U && value.predecessor_campaign_version == 0U &&
         value.predecessor_campaign_hash == 0U &&
         value.d4_anchor_state_digest == 0U && value.d4_anchor_canonical_hash == 0U &&
         value.d4_completion_attestation_digest == 0U &&
         value.d4_completion_facts_digest == 0U && value.content_digest == 0U &&
         value.climate_manifest_digest == 0U && value.worldgen_candidate_digest == 0U &&
         value.worldgen_admission_head == 0U &&
         value.d4_to_d5_migration_source_digest == 0U &&
         value.d4_to_d5_migration_destination_digest == 0U &&
         value.d5_policy_digest == 0U && value.d5_image_digest == 0U &&
         value.d5_canonical_head == 0U && value.d5_committed_tick == 0U &&
         value.d5_actor_identity == 0U &&
         same_d5_state_image(value.pre_completion_state, empty_state) &&
         value.completion_intent.kind == empty_intent.kind &&
         value.completion_intent.route_id == 0U &&
         value.completion_intent.transition_id == 0U &&
         value.completion_intent.authority_head == 0U &&
         value.completion_intent.target_tick == 0U &&
         value.completion_event_identity == 0U &&
         value.completion_event_version == 0U && value.provenance_digest == 0U;
}

[[nodiscard]] bool valid_product_content(
    const checkpoint::CanonicalBaseState &state,
    const universe::progression::D5ProductContract &product) noexcept {
  return valid_d4_content_setup(state.configuration.content_setup) &&
         state.configuration.content_setup.catalog_digest == product.content_head &&
         state.configuration.content_setup.content_generation == product.content_generation &&
         state.configuration.content_setup.canonical_bytes == product.content_canonical_bytes &&
         state.environment.content_setup == state.configuration.content_setup;
}

[[nodiscard]] bool valid_worldgen_link(
    const universe::progression::D5ProductWorldgenLink &link,
    const universe::progression::MandatoryAxisPolicy &policy,
    const universe::progression::D5ProductContract &product) noexcept {
  const auto mask = static_cast<std::uint16_t>(
      (UINT16_C(1) << policy.successor_schema.dimension) - 1U);
  return link.version == 1U &&
         link.topology_authority ==
             universe::progression::D5CutoverTopologyAuthority::MandatoryAxisPolicy &&
         link.policy_digest == policy.policy_digest &&
         link.policy_topology_head == policy.heads.topology_head &&
         link.schema_digest == policy.successor_schema.schema_digest &&
         link.content_head == product.content_head && link.world_seed == product.world_seed &&
         link.world_candidate_digest != 0U &&
         link.world_candidate_digest == product.world_candidate_digest &&
         link.world_admission_evidence_head != 0U &&
         link.world_admission_evidence_head == product.world_admission_evidence_head &&
         link.mandatory_axis_mask == mask;
}

[[nodiscard]] bool recreate_migration(
    const checkpoint::CanonicalBaseState &anchor,
    const universe::progression::MandatoryAxisPolicy &policy,
    const universe::progression::MandatoryAxisAdmission &admission,
    persistence::migrations::MigrationResult &migration) noexcept {
  persistence::migrations::SaveDocument source{};
  if (!build_source_document(anchor, policy, source)) return false;
  std::vector<std::byte> source_bytes;
  if (persistence::migrations::encode_document(source, source_bytes) !=
      persistence::migrations::MigrationError::None)
    return false;
  const persistence::migrations::MigrationRequest request{
      .expected_source = source.contract,
      .policy = {.policy_version = 1U,
                 .policy_id = kMigrationPolicyId,
                 .decision_id = kMigrationDecisionId,
                 .destination = {.format_version = persistence::migrations::kMigrationSaveFormatVersion,
                                 .coordinate_schema = policy.successor_schema,
                                 .heads = {.universe_head = policy.heads.universe_head,
                                           .topology_head = policy.heads.topology_head,
                                           .law_head = policy.heads.law_head,
                                           .content_head = policy.heads.content_head}},
                 .x5_spawn_coordinate = policy.added_axis_spawn_coordinate,
                 .mandatory_axis_policy = &policy,
                 .mandatory_axis_admission = &admission}};
  return persistence::migrations::migrate_d4_to_d5(source_bytes, request,
                                                     migration) ==
         persistence::migrations::MigrationError::None;
}

[[nodiscard]] D5ProjectionAcceptance product_projection(
    const universe::progression::MandatoryAxisPolicy &policy) noexcept {
  return {.schema_id = policy.projection.schema_id,
          .hidden_axis_mask = policy.projection.hidden_axis_mask,
          .route_preview_capacity = policy.projection.required_route_previews,
          .disclosure_flags = policy.projection.disclosure_flags};
}

// A completed image is admissible only when the native-owned provenance can
// replay its sole false->true objective edge from an independently imported
// predecessor image.  Re-digesting a forged `objective_complete` flag is not
// evidence of completion.
[[nodiscard]] bool validate_completion_provenance(
    const std::uint32_t state_image_version,
    const checkpoint::CanonicalBaseState &anchor,
    const D4CompletionAttestation &completion,
    const universe::progression::MandatoryAxisPolicy &policy,
    const universe::progression::D5ProductWorldgenLink &worldgen_link,
    const persistence::migrations::MigrationResult &migration,
    const actors::ActorView &player, const D5SessionAuthority &session,
    const D5CompletionProvenanceV1 &provenance,
    const D5ConsequenceState &consequence,
    const D5DeceptionState &deception,
    const std::uint64_t campaign_hash) noexcept {
  D5SessionStateImage final_state{};
  if (!session.export_state(final_state) || campaign_hash == 0U) return false;
  if (!final_state.objective_complete) return empty_completion_provenance(provenance);
  if (state_image_version < kCampaignStateImageVersionV2 || !provenance.issued ||
      provenance.issuance_sequence != 1U ||
      (provenance.predecessor_campaign_version != kCampaignStateImageVersionV1 &&
       provenance.predecessor_campaign_version != kCampaignStateImageVersionV2 &&
       provenance.predecessor_campaign_version != kCampaignStateImageVersionV3 &&
       provenance.predecessor_campaign_version != kCampaignStateImageVersion)) {
    return false;
  }

  universe::progression::MandatoryAxisAdmission admission{};
  if (universe::progression::admit_mandatory_axis_policy(policy, admission) !=
      universe::progression::MandatoryAxisStatus::Valid) return false;
  D5SessionAuthority replay{};
  if (replay.import_state(provenance.pre_completion_state, policy, admission,
                          product_projection(policy)) != D5StateImportStatus::Imported ||
      provenance.pre_completion_state.objective_complete) {
    return false;
  }
  const D5CompletionProvenanceV1 empty{};
  const auto predecessor_hash = compute_campaign_hash(
      provenance.predecessor_campaign_version, anchor, completion, policy,
      worldgen_link, migration, player, replay, empty, consequence, deception);
  if (predecessor_hash == 0U ||
      predecessor_hash != provenance.predecessor_campaign_hash) return false;
  const auto receipt = replay.submit(provenance.completion_intent);
  D5SessionStateImage replayed_final{};
  if (receipt.status != D5IntentStatus::Committed ||
      receipt.committed_tick != final_state.tick || !replay.export_state(replayed_final) ||
      !same_d5_state_image(replayed_final, final_state)) {
    return false;
  }
  return validate_d5_completion_provenance_v1(
      provenance, anchor, completion, policy, worldgen_link, migration.receipt,
      provenance.pre_completion_state, provenance.completion_intent, final_state,
      provenance.predecessor_campaign_version, predecessor_hash);
}

} // namespace

D5CampaignSnapshot D4ToD5CampaignCutover::snapshot() const noexcept {
  return {.phase = phase_,
          .campaign_hash = campaign_hash_,
          .d4_anchor_digest = phase_ == CampaignPhase::D5 ? d4_anchor_.state_digest : 0U,
          .d4_completion_digest = phase_ == CampaignPhase::D5 ? completion_.attestation_digest : 0U,
          .policy_digest = phase_ == CampaignPhase::D5 ? policy_.policy_digest : 0U,
          .d5_completion_provenance_digest =
              phase_ == CampaignPhase::D5 ? completion_provenance_.provenance_digest : 0U,
          .d5_completion_issuance_sequence =
              phase_ == CampaignPhase::D5 ? completion_provenance_.issuance_sequence : 0U,
          .d5_consequence_digest =
              phase_ == CampaignPhase::D5 ? consequence_.state_digest : 0U,
          .d5_consequence_head =
              phase_ == CampaignPhase::D5 ? consequence_.canonical_head : 0U,
          .d5_deception_digest =
              phase_ == CampaignPhase::D5 ? deception_.state_digest : 0U,
          .d5_evidence_chain_head =
              phase_ == CampaignPhase::D5 ? deception_.evidence_chain_head : 0U,
          .d5_revelation_phase = phase_ == CampaignPhase::D5
                                      ? deception_.phase
                                      : D5RevelationPhase::AwaitingConfrontation,
          .d5_aftermath_choice = phase_ == CampaignPhase::D5
                                     ? consequence_.choice
                                     : D5AftermathChoice::Unresolved,
          .d5_route_condition = phase_ == CampaignPhase::D5
                                    ? consequence_.route_condition
                                    : D5RouteCondition::LockedPendingAftermath,
          .d5_recovery_route_available =
              phase_ == CampaignPhase::D5 &&
              consequence_.recovery_route_available,
          .worldgen_link = worldgen_link_,
          .d5 = d5_session_.snapshot()};
}

std::array<D5RoutePreview, kD5RoutePreviewCount>
D4ToD5CampaignCutover::route_previews() const noexcept {
  auto previews = d5_session_.route_previews();
  if (phase_ != CampaignPhase::D5 ||
      consequence_.choice == D5AftermathChoice::Unresolved) {
    return {};
  }
  const std::size_t admitted =
      consequence_.route_condition == D5RouteCondition::ConcordRouteAvailable
          ? 0U
          : 1U;
  for (std::size_t index = 0; index < previews.size(); ++index) {
    if (index != admitted) previews[index] = {};
  }
  return previews;
}

D5SeamPreview D4ToD5CampaignCutover::preview_seam(
    std::uint64_t route_id) const noexcept {
  if (phase_ != CampaignPhase::D5 ||
      consequence_.choice == D5AftermathChoice::Unresolved)
    return {};
  const std::size_t admitted =
      consequence_.route_condition == D5RouteCondition::ConcordRouteAvailable
          ? 0U
          : 1U;
  return admitted < policy_.routes.size() &&
                 route_id == policy_.routes[admitted].route_id
             ? d5_session_.preview_seam(route_id)
             : D5SeamPreview{};
}

bool D4ToD5CampaignCutover::export_state(CampaignStateImage &output) const noexcept {
  if (phase_ != CampaignPhase::D5 || campaign_hash_ == 0U) return false;
  D5SessionStateImage d5{};
  if (!d5_session_.export_state(d5)) return false;
  CampaignStateImage candidate{.version = state_image_version_,
                               .phase = CampaignPhase::D5,
                               .d4_anchor = d4_anchor_,
                               .completion = completion_,
                               .policy = policy_,
                               .worldgen_link = worldgen_link_,
                               // The migration is reproducible from the immutable
                               // anchor; only its complete receipt is durable.
                               .d5 = d5,
                               .completion_provenance = completion_provenance_,
                               .consequence = consequence_,
                               .deception = deception_,
                               .campaign_hash = campaign_hash_};
  const auto product = universe::progression::d5_live_product_contract();
  universe::progression::MandatoryAxisAdmission admission{};
  persistence::migrations::MigrationResult migration{};
  if (universe::progression::admit_mandatory_axis_policy(policy_, admission) !=
          universe::progression::MandatoryAxisStatus::Valid ||
      !recreate_migration(d4_anchor_, policy_, admission, migration))
    return false;
  candidate.migration_receipt = migration.receipt;
  if (!valid_product_content(candidate.d4_anchor, product) ||
      !valid_worldgen_link(candidate.worldgen_link, candidate.policy, product) ||
      candidate.d5.d4_state_digest != candidate.d4_anchor.state_digest ||
      candidate.d5.migration_destination_digest !=
          candidate.migration_receipt.destination_digest)
    return false;
  if (candidate.migration_receipt != migration_receipt_)
    return false;
  actors::ActorView player{};
  auto continuity = std::unique_ptr<D5ContinuityState>(
      new (std::nothrow) D5ContinuityState{});
  D5ConsequenceAdmission consequence_admission{};
  D5ConsequenceState unresolved{};
  if (!continuity ||
      !derive_consequence_authority(candidate.d4_anchor, candidate.completion,
                                    candidate.policy, candidate.worldgen_link,
                                    *continuity, consequence_admission,
                                    unresolved) ||
      validate_d5_consequence_state(
          candidate.d4_anchor, candidate.completion, *continuity,
          consequence_admission, candidate.consequence) !=
          D5ConsequenceStatus::Derived ||
      validate_d5_deception_state(unresolved, candidate.deception) !=
          D5DeceptionStatus::Derived ||
      !valid_player(candidate.d4_anchor, candidate.policy, player) ||
      !validate_completion_provenance(candidate.version, candidate.d4_anchor,
                                      candidate.completion, candidate.policy,
                                      candidate.worldgen_link, migration, player,
                                      d5_session_, candidate.completion_provenance,
                                      candidate.consequence, candidate.deception,
                                      candidate.campaign_hash)) {
    return false;
  }
  output = candidate;
  return true;
}

CampaignStateImportStatus D4ToD5CampaignCutover::import_state(
    const CampaignStateImage &image) noexcept {
  if (phase_ == CampaignPhase::D5) return CampaignStateImportStatus::AlreadyInD5;
  if (image.version != kCampaignStateImageVersionV1 &&
      image.version != kCampaignStateImageVersionV2 &&
      image.version != kCampaignStateImageVersionV3 &&
      image.version != kCampaignStateImageVersion)
    return CampaignStateImportStatus::UnsupportedVersion;
  if (image.phase != CampaignPhase::D5 || image.campaign_hash == 0U)
    return CampaignStateImportStatus::InvalidPhase;
  // A V1 image predates the native completion witness.  It can continue an
  // incomplete D5 journey, but a completed V1 image has no replayable
  // false->true edge and therefore fails closed.
  if (image.version == kCampaignStateImageVersionV1 && image.d5.objective_complete)
    return CampaignStateImportStatus::InvalidCompletionProvenance;
  const auto& anchor = image.d4_anchor;
  const bool legacy_anchor = anchor.version == checkpoint::kCanonicalBaseStateVersion &&
      anchor.configuration.resident_profile == D4ResidentProfile::LegacyPair &&
      !anchor.d4.mixed_resident_admitted;
  const auto mixed_receipt = ::latticewake::sim::state::mixed_resident::validate_mixed_resident_state_v1(
      anchor.d4.mixed_resident,
      {.expected_heads = anchor.d4.mixed_resident.heads,
       .universe_id = anchor.d4.mixed_resident.universe_id,
       .world_id = anchor.d4.mixed_resident.world_id,
       .axis_schema_digest = anchor.d4.mixed_resident.axis_schema_digest},
      ::latticewake::sim::state::mixed_resident::kMixedResidentValidationWorkCeilingV1);
  const bool mixed_anchor = anchor.version == checkpoint::kCanonicalBaseStateMixedSevenVersion &&
      anchor.configuration.resident_profile == D4ResidentProfile::MixedSeven &&
      anchor.d4.mixed_resident_admitted && anchor.d4.mixed_bootstrap_identity != 0U &&
      anchor.d4.mixed_bootstrap_receipt_digest != 0U &&
      mixed_receipt.status == ::latticewake::sim::state::mixed_resident::MixedResidentStateStatusV1::Ready &&
      mixed_receipt.contract_version == anchor.d4.mixed_receipt.contract_version &&
      mixed_receipt.canonical_size == anchor.d4.mixed_receipt.canonical_size &&
      mixed_receipt.canonical_digest == anchor.d4.mixed_receipt.canonical_digest &&
      mixed_receipt.status == anchor.d4.mixed_receipt.status &&
      mixed_receipt.reserved == anchor.d4.mixed_receipt.reserved &&
      mixed_receipt.state_digest == anchor.d4.mixed_receipt.state_digest &&
      mixed_receipt.context_digest == anchor.d4.mixed_receipt.context_digest &&
      mixed_receipt.work_units == anchor.d4.mixed_receipt.work_units &&
      mixed_receipt.reserved1 == anchor.d4.mixed_receipt.reserved1;
  // V10's complete resident-binding/roster authority is revalidated by the
  // completion validator immediately below.  This preliminary discriminator
  // admits only the explicit single-authority layout; it never reinterprets a
  // v8/v9 payload by profile or field shape.
  const bool single_authority_anchor =
      anchor.version == checkpoint::kCanonicalBaseStateSingleAuthorityVersion &&
      anchor.configuration.resident_profile == D4ResidentProfile::MixedSeven &&
      anchor.d4.mixed_single_authority_admitted &&
      !anchor.d4.mixed_resident_admitted &&
      anchor.d4.mixed_bootstrap_identity != 0U &&
      anchor.d4.mixed_bootstrap_receipt_digest != 0U;
  if ((!legacy_anchor && !mixed_anchor && !single_authority_anchor) ||
      image.d4_anchor.state_digest != checkpoint::compute_base_state_digest(image.d4_anchor))
    return CampaignStateImportStatus::InvalidAnchor;
  if (validate_d4_completion_attestation(image.d4_anchor, image.completion) !=
      D4CompletionValidationStatus::Valid)
    return CampaignStateImportStatus::InvalidCompletion;
  const auto policy = universe::progression::make_d5_live_product_fixture();
  const auto product = universe::progression::d5_live_product_contract();
  universe::progression::MandatoryAxisAdmission admission{};
  if (!universe::progression::mandatory_axis_policy_equal(image.policy, policy) ||
      universe::progression::admit_mandatory_axis_policy(policy, admission) !=
          universe::progression::MandatoryAxisStatus::Valid ||
      !valid_product_content(image.d4_anchor, product))
    return CampaignStateImportStatus::InvalidPolicy;
  if (!valid_worldgen_link(image.worldgen_link, policy, product))
    return CampaignStateImportStatus::InvalidWorldgenLink;
  persistence::migrations::MigrationResult migration{};
  if (!recreate_migration(image.d4_anchor, policy, admission, migration) ||
      migration.receipt != image.migration_receipt)
    return CampaignStateImportStatus::InvalidMigration;
  D5SessionAuthority session{};
  if (session.import_state(image.d5, policy, admission, product_projection(policy)) !=
      D5StateImportStatus::Imported)
    return CampaignStateImportStatus::InvalidSession;
  actors::ActorView player{};
  if (!valid_player(image.d4_anchor, policy, player))
    return CampaignStateImportStatus::InvalidAnchor;
  auto continuity = std::unique_ptr<D5ContinuityState>(
      new (std::nothrow) D5ContinuityState{});
  if (!continuity) return CampaignStateImportStatus::AllocationFailure;
  D5ConsequenceAdmission consequence_admission{};
  D5ConsequenceState unresolved{};
  if (!derive_consequence_authority(image.d4_anchor, image.completion, policy,
                                    image.worldgen_link, *continuity,
                                    consequence_admission, unresolved))
    return CampaignStateImportStatus::InvalidConsequence;
  D5ConsequenceState consequence = unresolved;
  if (image.version >= kCampaignStateImageVersionV3) {
    if (validate_d5_consequence_state(
            image.d4_anchor, image.completion, *continuity,
            consequence_admission, image.consequence) !=
        D5ConsequenceStatus::Derived)
      return CampaignStateImportStatus::InvalidConsequence;
    consequence = image.consequence;
  } else if (image.consequence != D5ConsequenceState{}) {
    return CampaignStateImportStatus::InvalidConsequence;
  }
  D5DeceptionState deception{};
  if (image.version >= kCampaignStateImageVersion) {
    if (validate_d5_deception_state(unresolved, image.deception) !=
        D5DeceptionStatus::Derived)
      return CampaignStateImportStatus::InvalidDeception;
    deception = image.deception;
  } else {
    // Legacy campaign images predate explicit revelation evidence. Only an
    // unresolved aftermath can migrate; a selected legacy route cannot prove
    // that the hidden victims were ever disclosed.
    if (consequence.choice != D5AftermathChoice::Unresolved ||
        image.deception != D5DeceptionState{} ||
        derive_d5_deception_state(unresolved, deception) !=
            D5DeceptionStatus::Derived)
      return CampaignStateImportStatus::InvalidDeception;
  }
  const auto hash = compute_campaign_hash(image.version, image.d4_anchor,
                                          image.completion, policy,
                                          image.worldgen_link, migration, player,
                                          session, image.completion_provenance,
                                          consequence, deception);
  if (hash == 0U || hash != image.campaign_hash)
    return CampaignStateImportStatus::HashMismatch;
  if (!validate_completion_provenance(image.version, image.d4_anchor,
                                      image.completion, policy,
                                      image.worldgen_link, migration, player,
                                      session, image.completion_provenance,
                                      consequence, deception,
                                      hash)) {
    return CampaignStateImportStatus::InvalidCompletionProvenance;
  }
  D4ToD5CampaignCutover candidate{};
  candidate.phase_ = CampaignPhase::D5;
  candidate.d4_anchor_ = image.d4_anchor;
  candidate.completion_ = image.completion;
  candidate.policy_ = policy;
  candidate.worldgen_link_ = image.worldgen_link;
  candidate.migration_receipt_ = migration.receipt;
  candidate.d5_session_ = session;
  candidate.state_image_version_ = image.version;
  candidate.completion_provenance_ = image.completion_provenance;
  candidate.consequence_ = consequence;
  candidate.deception_ = deception;
  candidate.campaign_hash_ = hash;
  *this = candidate;
  return CampaignStateImportStatus::Imported;
}

D5IntentReceipt D4ToD5CampaignCutover::submit(const D5Intent &intent) noexcept {
  if (phase_ != CampaignPhase::D5) return d5_session_.submit(intent);
  if (consequence_.choice == D5AftermathChoice::Unresolved)
    return {.status = D5IntentStatus::IllegalStep};
  if (intent.kind == D5IntentKind::SelectRoute) {
    const auto previews = route_previews();
    bool admitted = false;
    for (const auto &preview : previews)
      admitted = admitted || (preview.ready && preview.route_id == intent.route_id);
    if (!admitted) return {.status = D5IntentStatus::IllegalRoute};
  }
  D4ToD5CampaignCutover candidate = *this;
  D5SessionStateImage pre_completion{};
  if (!candidate.d5_session_.export_state(pre_completion))
    return {.status = D5IntentStatus::IllegalStep};
  const auto receipt = candidate.d5_session_.submit(intent);
  if (receipt.status != D5IntentStatus::Committed) return receipt;
  actors::ActorView player{};
  if (!valid_player(candidate.d4_anchor_, candidate.policy_, player))
    return {.status = D5IntentStatus::IllegalStep};
  persistence::migrations::MigrationResult migration{};
  migration.receipt = candidate.migration_receipt_;
  D5SessionStateImage final_state{};
  if (!candidate.d5_session_.export_state(final_state))
    return {.status = D5IntentStatus::IllegalStep};
  if (!pre_completion.objective_complete && final_state.objective_complete) {
    if (!empty_completion_provenance(candidate.completion_provenance_))
      return {.status = D5IntentStatus::IllegalStep};
    // This is the sole issuance point.  The full final intent and the exact
    // predecessor D5 image are copied before publication, so the record is
    // neither caller supplied nor reconstructible from a final flag alone.
    if (issue_d5_completion_provenance_v1(
            candidate.d4_anchor_, candidate.completion_, candidate.policy_,
            candidate.worldgen_link_, candidate.migration_receipt_, pre_completion,
            intent, final_state, candidate.state_image_version_,
            candidate.campaign_hash_, candidate.completion_provenance_) !=
        D5CompletionProvenanceStatusV1::Issued) {
      return {.status = D5IntentStatus::IllegalStep};
    }
    candidate.state_image_version_ = kCampaignStateImageVersion;
  } else if (final_state.objective_complete ||
             !empty_completion_provenance(candidate.completion_provenance_)) {
    return {.status = D5IntentStatus::IllegalStep};
  }
  const auto next_hash = compute_campaign_hash(candidate.state_image_version_,
                                                candidate.d4_anchor_,
                                                candidate.completion_,
                                                candidate.policy_,
                                                candidate.worldgen_link_,
                                                migration, player,
                                                candidate.d5_session_,
                                                candidate.completion_provenance_,
                                                candidate.consequence_,
                                                candidate.deception_);
  if (next_hash == 0U) return {.status = D5IntentStatus::IllegalStep};
  if (final_state.objective_complete) {
    if (!validate_completion_provenance(
            candidate.state_image_version_, candidate.d4_anchor_,
            candidate.completion_, candidate.policy_, candidate.worldgen_link_,
            migration, player, candidate.d5_session_,
            candidate.completion_provenance_, candidate.consequence_,
            candidate.deception_,
            next_hash)) {
      return {.status = D5IntentStatus::IllegalStep};
    }
  }
  candidate.campaign_hash_ = next_hash;
  *this = candidate;
  return receipt;
}

D5ConsequenceStatus D4ToD5CampaignCutover::choose_aftermath(
    D5AftermathChoice choice, std::uint64_t expected_campaign_hash,
    std::uint64_t expected_consequence_head) noexcept {
  if (phase_ != CampaignPhase::D5 || campaign_hash_ == 0U)
    return D5ConsequenceStatus::InvalidState;
  if (expected_campaign_hash != campaign_hash_)
    return D5ConsequenceStatus::StaleHead;
  if (expected_consequence_head != consequence_.canonical_head)
    return D5ConsequenceStatus::StaleHead;
  if (deception_.phase != D5RevelationPhase::Confronted)
    return D5ConsequenceStatus::ConfrontationRequired;
  auto continuity = std::unique_ptr<D5ContinuityState>(
      new (std::nothrow) D5ContinuityState{});
  if (!continuity) return D5ConsequenceStatus::InvalidState;
  D5ConsequenceAdmission admission{};
  D5ConsequenceState unresolved{};
  if (!derive_consequence_authority(d4_anchor_, completion_, policy_,
                                    worldgen_link_, *continuity, admission,
                                    unresolved) ||
      validate_d5_consequence_state(d4_anchor_, completion_, *continuity,
                                    admission, consequence_) !=
          D5ConsequenceStatus::Derived)
    return D5ConsequenceStatus::InvalidState;
  D5AftermathSelection selection{
      .choice = choice,
      .target_dimension = kD5ConsequenceDimension,
      .expected_continuity_digest = consequence_.continuity_digest,
      .expected_admitted_overlay_digest = consequence_.admitted_overlay_digest,
      .expected_parent_d4_anchor_digest = consequence_.parent_d4_anchor_digest,
      .expected_canonical_head = expected_consequence_head};
  D5ConsequenceState selected{};
  const auto status = ::latticewake::sim::progression::choose_d5_aftermath(
      consequence_, selection, selected);
  if (status != D5ConsequenceStatus::Selected) return status;
  D4ToD5CampaignCutover candidate = *this;
  candidate.state_image_version_ = kCampaignStateImageVersion;
  candidate.consequence_ = selected;
  actors::ActorView player{};
  universe::progression::MandatoryAxisAdmission policy_admission{};
  persistence::migrations::MigrationResult migration{};
  if (!valid_player(candidate.d4_anchor_, candidate.policy_, player) ||
      universe::progression::admit_mandatory_axis_policy(
          candidate.policy_, policy_admission) !=
          universe::progression::MandatoryAxisStatus::Valid ||
      !recreate_migration(candidate.d4_anchor_, candidate.policy_,
                          policy_admission, migration))
    return D5ConsequenceStatus::InvalidState;
  const auto hash = compute_campaign_hash(
      candidate.state_image_version_, candidate.d4_anchor_,
      candidate.completion_, candidate.policy_, candidate.worldgen_link_,
      migration, player, candidate.d5_session_,
      candidate.completion_provenance_, candidate.consequence_,
      candidate.deception_);
  if (hash == 0U) return D5ConsequenceStatus::InvalidState;
  candidate.campaign_hash_ = hash;
  *this = candidate;
  return D5ConsequenceStatus::Selected;
}

D5DeceptionStatus D4ToD5CampaignCutover::confront_deception(
    std::uint64_t expected_campaign_hash,
    std::uint64_t expected_evidence_chain_head) noexcept {
  if (phase_ != CampaignPhase::D5 || campaign_hash_ == 0U)
    return D5DeceptionStatus::InvalidState;
  if (expected_campaign_hash != campaign_hash_)
    return D5DeceptionStatus::StaleHead;
  D5ConfrontationRequest request{.expected_campaign_hash = expected_campaign_hash,
                                 .expected_evidence_chain_head =
                                     expected_evidence_chain_head};
  D5DeceptionState confronted{};
  const auto status = confront_d5_deception(consequence_, deception_, request,
                                             confronted);
  if (status != D5DeceptionStatus::Confronted) return status;
  D4ToD5CampaignCutover candidate = *this;
  candidate.state_image_version_ = kCampaignStateImageVersion;
  candidate.deception_ = confronted;
  actors::ActorView player{};
  universe::progression::MandatoryAxisAdmission policy_admission{};
  persistence::migrations::MigrationResult migration{};
  if (!valid_player(candidate.d4_anchor_, candidate.policy_, player) ||
      universe::progression::admit_mandatory_axis_policy(
          candidate.policy_, policy_admission) !=
          universe::progression::MandatoryAxisStatus::Valid ||
      !recreate_migration(candidate.d4_anchor_, candidate.policy_,
                          policy_admission, migration))
    return D5DeceptionStatus::InvalidState;
  const auto hash = compute_campaign_hash(
      candidate.state_image_version_, candidate.d4_anchor_,
      candidate.completion_, candidate.policy_, candidate.worldgen_link_,
      migration, player, candidate.d5_session_,
      candidate.completion_provenance_, candidate.consequence_,
      candidate.deception_);
  if (hash == 0U) return D5DeceptionStatus::InvalidState;
  candidate.campaign_hash_ = hash;
  *this = candidate;
  return D5DeceptionStatus::Confronted;
}

D4ToD5CutoverStatus D4ToD5CampaignCutover::cut_over(
    const checkpoint::CanonicalBaseState &d4_state,
    const D4CompletionAttestation &completion,
    const D5CutoverRequest &request) noexcept {
  if (phase_ == CampaignPhase::D5) return D4ToD5CutoverStatus::AlreadyInD5;
  if (request.cancellation_requested) return D4ToD5CutoverStatus::Cancelled;
  if (request.expected_d4_canonical_hash != 0U &&
      request.expected_d4_canonical_hash != d4_state.canonical_hash)
    return D4ToD5CutoverStatus::StaleCanonicalHash;
  if (validate_d4_completion_attestation(d4_state, completion) !=
      D4CompletionValidationStatus::Valid)
    return D4ToD5CutoverStatus::InvalidCompletion;

  const auto policy = universe::progression::make_d5_live_product_fixture();
  const auto product = universe::progression::d5_live_product_contract();
  universe::progression::MandatoryAxisAdmission admission{};
  if (universe::progression::admit_mandatory_axis_policy(policy, admission) !=
          universe::progression::MandatoryAxisStatus::Valid ||
      policy.policy_digest == 0U)
    return D4ToD5CutoverStatus::InvalidPolicy;
  if (!valid_d4_content_setup(d4_state.configuration.content_setup) ||
      d4_state.configuration.content_setup.catalog_digest != product.content_head ||
      d4_state.configuration.content_setup.content_generation != product.content_generation ||
      d4_state.configuration.content_setup.canonical_bytes != product.content_canonical_bytes ||
      d4_state.environment.content_setup != d4_state.configuration.content_setup)
    return D4ToD5CutoverStatus::InvalidPolicy;
  if (request.world_candidate == nullptr || request.world_admission == nullptr)
    return D4ToD5CutoverStatus::InvalidWorldgenLink;
  universe::progression::D5ProductWorldgenLink worldgen_link{};
  if (universe::progression::bind_d5_product_worldgen_receipt(
          policy, admission, *request.world_candidate, *request.world_admission,
          worldgen_link) != universe::progression::D5ProductWorldgenLinkStatus::Bound)
    return D4ToD5CutoverStatus::InvalidWorldgenLink;

  actors::ActorView player{};
  if (!valid_player(d4_state, policy, player))
    return D4ToD5CutoverStatus::InvalidInheritedPlayer;

  persistence::migrations::SaveDocument source{};
  if (!build_source_document(d4_state, policy, source))
    return D4ToD5CutoverStatus::AllocationFailure;
  std::vector<std::byte> source_bytes;
  auto migration_error = persistence::migrations::encode_document(source, source_bytes);
  if (migration_error == persistence::migrations::MigrationError::AllocationFailure)
    return D4ToD5CutoverStatus::AllocationFailure;
  if (migration_error != persistence::migrations::MigrationError::None)
    return D4ToD5CutoverStatus::MigrationFailed;
  persistence::migrations::MigrationResult migration{};
  const persistence::migrations::MigrationRequest migration_request{
      .expected_source = source.contract,
      .policy = {.policy_version = 1U,
                 .policy_id = kMigrationPolicyId,
                 .decision_id = kMigrationDecisionId,
                 .destination = {.format_version = persistence::migrations::kMigrationSaveFormatVersion,
                                 .coordinate_schema = policy.successor_schema,
                                 .heads = {.universe_head = policy.heads.universe_head,
                                           .topology_head = policy.heads.topology_head,
                                           .law_head = policy.heads.law_head,
                                           .content_head = policy.heads.content_head}},
                 .x5_spawn_coordinate = policy.added_axis_spawn_coordinate,
                 .mandatory_axis_policy = &policy,
                 .mandatory_axis_admission = &admission}};
  migration_error = persistence::migrations::migrate_d4_to_d5(
      source_bytes, migration_request, migration);
  if (migration_error == persistence::migrations::MigrationError::AllocationFailure)
    return D4ToD5CutoverStatus::AllocationFailure;
  if (migration_error != persistence::migrations::MigrationError::None)
    return D4ToD5CutoverStatus::MigrationFailed;

  D5SessionAuthority session{};
  const D5InheritedActor inherited{.d4_actor_id = d4_state.d4.player,
                                   .actor = player,
                                   .d4_position = d4_state.d4.transit[0].position};
  const auto bootstrap = session.bootstrap_inherited(
      d4_state, completion, migration, policy, admission, request.projection, inherited);
  if (bootstrap == D5BootstrapStatus::AllocationFailure)
    return D4ToD5CutoverStatus::AllocationFailure;
  if (bootstrap != D5BootstrapStatus::Bootstrapped)
    return D4ToD5CutoverStatus::SessionRejected;
  const D5CompletionProvenanceV1 empty_provenance{};
  auto continuity = std::unique_ptr<D5ContinuityState>(
      new (std::nothrow) D5ContinuityState{});
  D5ConsequenceAdmission consequence_admission{};
  D5ConsequenceState consequence{};
  D5DeceptionState deception{};
  if (!continuity ||
      !derive_consequence_authority(d4_state, completion, policy,
                                    worldgen_link, *continuity,
                                    consequence_admission, consequence) ||
      derive_d5_deception_state(consequence, deception) !=
          D5DeceptionStatus::Derived)
    return D4ToD5CutoverStatus::SessionRejected;
  const auto campaign_hash = compute_campaign_hash(
      kCampaignStateImageVersion, d4_state, completion, policy, worldgen_link,
      migration, player, session, empty_provenance, consequence, deception);
  if (campaign_hash == 0U) return D4ToD5CutoverStatus::SessionRejected;

  // Publish once, after every mutable construction step has succeeded.
  D4ToD5CampaignCutover candidate;
  candidate.phase_ = CampaignPhase::D5;
  candidate.d4_anchor_ = d4_state;
  candidate.completion_ = completion;
  candidate.policy_ = policy;
  candidate.worldgen_link_ = worldgen_link;
  candidate.migration_receipt_ = migration.receipt;
  candidate.d5_session_ = session;
  candidate.state_image_version_ = kCampaignStateImageVersion;
  candidate.completion_provenance_ = empty_provenance;
  candidate.consequence_ = consequence;
  candidate.deception_ = deception;
  candidate.campaign_hash_ = campaign_hash;
  *this = candidate;
  return D4ToD5CutoverStatus::CutOver;
}

} // namespace latticewake::sim::progression
