#include <cassert>

#include "persistence/d6/v1/d6_persistence_v1.hpp"
#include "sim/progression/d7/v1/d7_test_fixture.hpp"

int main() {
  namespace fixture = latticewake::tests::d7::v1;
  namespace campaign = latticewake::sim::progression::d7::v1;
  namespace high = latticewake::sim::progression::high_dimensions;

  campaign::D7ProgressionBundleV1 bundle{};
  assert(fixture::build_bundle(bundle));
  latticewake::persistence::d6::v1::D6PersistencePackageV1 decoded_d6{};
  assert(latticewake::persistence::d6::v1::decode_d6_persistence_package_v1(
             bundle.predecessor_d6_wire, decoded_d6) ==
         latticewake::persistence::d6::v1::D6PersistenceStatusV1::Decoded);
  auto short_predecessor = bundle;
  short_predecessor.predecessor_d6_wire.assign(8U, std::byte{0x44});
  short_predecessor.proposal.predecessor_d6_wire_sha256 =
      latticewake::persistence::d6::v1::compute_d6_persistence_payload_sha256_v1(
          short_predecessor.predecessor_d6_wire);
  short_predecessor.proposal.proposal_digest =
      campaign::compute_d7_progression_proposal_digest_v1(
          short_predecessor.proposal);
  campaign::D7CampaignStateV1 short_target{};
  assert(fixture::D7CampaignTestAccessV1::cut_over(
             short_target, short_predecessor) ==
         campaign::D7CutoverStatusV1::InvalidProposal);
  assert(!short_target.active());
  auto wrong_d6 = decoded_d6;
  ++wrong_d6.state.proposal_digest;
  auto wrong_predecessor = bundle;
  assert(latticewake::persistence::d6::v1::encode_d6_persistence_package_v1(
             wrong_d6, wrong_predecessor.predecessor_d6_wire) ==
         latticewake::persistence::d6::v1::D6PersistenceStatusV1::Encoded);
  wrong_predecessor.proposal.predecessor_d6_wire_sha256 =
      latticewake::persistence::d6::v1::compute_d6_persistence_payload_sha256_v1(
          wrong_predecessor.predecessor_d6_wire);
  wrong_predecessor.proposal.predecessor_d6_proposal_digest =
      wrong_d6.state.proposal_digest;
  wrong_predecessor.proposal.proposal_digest =
      campaign::compute_d7_progression_proposal_digest_v1(
          wrong_predecessor.proposal);
  assert(fixture::D7CampaignTestAccessV1::cut_over(
             short_target, wrong_predecessor) ==
         campaign::D7CutoverStatusV1::InvalidProposal);
  assert(!short_target.active());
  auto unissued = bundle;
  unissued.admission = {};
  assert(fixture::D7CampaignTestAccessV1::cut_over(short_target, unissued) ==
         campaign::D7CutoverStatusV1::InvalidProposal);
  assert(!short_target.active());
  campaign::D7CampaignStateV1 state{};
  assert(fixture::D7CampaignTestAccessV1::cut_over(state, bundle, true) ==
         campaign::D7CutoverStatusV1::Cancelled);
  assert(!state.active());
  assert(fixture::D7CampaignTestAccessV1::cut_over(state, bundle) ==
         campaign::D7CutoverStatusV1::CutOver);
  const auto initial = state.snapshot();
  assert(initial.topology.dimension == 7U);
  assert(initial.topology.runtime_scope == high::HighDimensionRuntimeScope::TopologyOnly);
  assert(!initial.topology.threat_resolution_operational);
  const auto inherited_energy = initial.topology.inherited_energy;
  const auto inherited_cooldown = initial.topology.inherited_cooldown_until_tick;
  const auto routes = state.route_previews();
  assert(routes[0].route.ready && routes[1].route.ready);
  assert(routes[0].cutset_id == 1U && routes[1].cutset_id == 2U);

  assert(fixture::select_route(state, routes[0].route.route_id).status ==
         campaign::D7IntentStatusV1::Committed);
  const auto challenged = state.snapshot();
  assert(challenged.cutsets.reroute_required);
  assert(challenged.cutsets.closed_cutset_id == 1U);
  const auto atomic_head = challenged.canonical_hash;
  const auto closed_preview = state.transition_preview();
  const auto rejected = state.submit({
      .kind = high::HighDimensionIntentKind::CommitTransition,
      .route_id = closed_preview.transition.route_id,
      .transition_id = closed_preview.transition.transition_id,
      .authority_head = atomic_head,
      .target_tick = challenged.topology.tick});
  assert(rejected.status == campaign::D7IntentStatusV1::RerouteRequired);
  assert(state.canonical_hash() == atomic_head);
  assert(fixture::select_route(state, routes[0].route.route_id).status ==
         campaign::D7IntentStatusV1::RerouteRequired);
  assert(state.canonical_hash() == atomic_head);
  const auto reroutes = state.route_previews();
  assert(!reroutes[0].route.ready && reroutes[1].route.ready);
  assert(fixture::select_route(state, reroutes[1].route.route_id).status ==
         campaign::D7IntentStatusV1::Committed);
  assert(state.snapshot().cutsets.reroute_count == 1U);

  assert(fixture::commit(state).status == campaign::D7IntentStatusV1::Committed);
  assert(fixture::settle(state).status == campaign::D7IntentStatusV1::Committed);
  const auto midpoint = state.snapshot();
  assert(midpoint.cutsets.closed_cutset_id == 2U);
  assert(midpoint.topology.inherited_energy == inherited_energy);
  assert(midpoint.topology.inherited_cooldown_until_tick == inherited_cooldown);
  assert(!midpoint.topology.threat_resolution_operational);
  assert(fixture::commit(state).status == campaign::D7IntentStatusV1::Committed);
  assert(fixture::settle(state).status == campaign::D7IntentStatusV1::Committed);
  const auto completed = state.snapshot();
  assert(completed.topology.objective_complete);
  assert((completed.topology.used_axis_mask & (UINT16_C(1) << 6U)) != 0U);
  assert(completed.transcript_entry_count == 6U);

  campaign::D7CampaignPersistenceImageV1 image{};
  assert(state.export_persistence_image(image));
  campaign::D7CampaignStateV1 restored{};
  assert(fixture::D7CampaignTestAccessV1::import_state(restored, bundle, image) ==
         campaign::D7ImportStatusV1::Imported);
  assert(restored.canonical_hash() == state.canonical_hash());
  const auto empty_hash = campaign::D7CampaignStateV1{}.canonical_hash();
  auto hostile = image;
  hostile.cutsets.closed_cutset_id ^= 1U;
  campaign::D7CampaignStateV1 rejected_restore{};
  assert(fixture::D7CampaignTestAccessV1::import_state(
             rejected_restore, bundle, hostile) ==
         campaign::D7ImportStatusV1::HashMismatch);
  assert(rejected_restore.canonical_hash() == empty_hash);
  hostile = image;
  hostile.transcript.entries[1].intent.route_id =
      hostile.transcript.entries[0].intent.route_id;
  assert(fixture::D7CampaignTestAccessV1::import_state(
             rejected_restore, bundle, hostile) ==
         campaign::D7ImportStatusV1::TranscriptRejected);
  assert(!rejected_restore.active());
  return 0;
}
