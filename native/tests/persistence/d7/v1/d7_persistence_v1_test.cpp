#include <cassert>

#include "persistence/d7/v1/d7_persistence_v1.hpp"
#include "sim/progression/d7/v1/d7_test_fixture.hpp"

int main() {
  namespace fixture = latticewake::tests::d7::v1;
  namespace campaign = latticewake::sim::progression::d7::v1;
  namespace persistence = latticewake::persistence::d7::v1;

  campaign::D7ProgressionBundleV1 bundle{};
  assert(fixture::build_bundle(bundle));
  campaign::D7CampaignStateV1 state{};
  assert(fixture::D7CampaignTestAccessV1::cut_over(state, bundle) ==
         campaign::D7CutoverStatusV1::CutOver);
  const auto initial_routes = state.route_previews();
  assert(fixture::select_route(state, initial_routes[0].route.route_id).status ==
         campaign::D7IntentStatusV1::Committed);
  const auto reroutes = state.route_previews();
  assert(fixture::select_route(state, reroutes[1].route.route_id).status ==
         campaign::D7IntentStatusV1::Committed);
  assert(fixture::commit(state).status == campaign::D7IntentStatusV1::Committed);
  assert(fixture::settle(state).status == campaign::D7IntentStatusV1::Committed);

  persistence::D7PersistencePackageV1 package{};
  assert(persistence::export_d7_persistence_package_v1(state, package) ==
         persistence::D7PersistenceStatusV1::Encoded);
  assert(package.predecessor_d6_wire == bundle.predecessor_d6_wire);
  std::vector<std::byte> wire{};
  assert(persistence::encode_d7_persistence_package_v1(package, wire) ==
         persistence::D7PersistenceStatusV1::Encoded);
  assert(wire.size() <= persistence::kMaximumD7PersistenceWireBytesV1);
  persistence::D7PersistencePackageV1 decoded{};
  assert(persistence::decode_d7_persistence_package_v1(wire, decoded) ==
         persistence::D7PersistenceStatusV1::Decoded);
  assert(decoded.state.proposal_digest == bundle.proposal.proposal_digest);
  assert(decoded.state.predecessor_d6_proposal_digest ==
         bundle.proposal.predecessor_d6_proposal_digest);
  assert(decoded.state.predecessor_d6_migration ==
         bundle.proposal.predecessor_d6_migration);
  std::vector<std::byte> reencoded{};
  assert(persistence::encode_d7_persistence_package_v1(decoded, reencoded) ==
         persistence::D7PersistenceStatusV1::Encoded);
  assert(reencoded == wire);
  assert(decoded.predecessor_d6_wire == bundle.predecessor_d6_wire);

  // Persistence is transport, not an issuer: recovery retains/reconstructs an
  // independently admitted bundle and only replaces its durable byte payloads.
  auto cold_bundle = bundle;
  cold_bundle.predecessor_d6_wire = decoded.predecessor_d6_wire;
  cold_bundle.migration = decoded.migration;
  campaign::D7CampaignStateV1 restored{};
  assert(fixture::D7CampaignTestAccessV1::import_state(
             restored, cold_bundle, decoded.state) ==
         campaign::D7ImportStatusV1::Imported);
  assert(restored.canonical_hash() == state.canonical_hash());

  persistence::D7PersistencePackageV1 sentinel{};
  sentinel.version = 99U;
  auto hostile = wire;
  hostile.back() ^= std::byte{1U};
  assert(persistence::decode_d7_persistence_package_v1(hostile, sentinel) ==
         persistence::D7PersistenceStatusV1::ChecksumMismatch);
  assert(sentinel.version == 99U);
  hostile = wire;
  hostile[28U] ^= std::byte{1U};
  assert(persistence::decode_d7_persistence_package_v1(hostile, sentinel) ==
         persistence::D7PersistenceStatusV1::DigestMismatch);
  assert(sentinel.version == 99U);
  auto semantic_tamper = package;
  semantic_tamper.state.cutsets.reroute_count = 2U;
  std::vector<std::byte> unchanged{std::byte{0x7f}};
  assert(persistence::encode_d7_persistence_package_v1(
             semantic_tamper, unchanged) ==
         persistence::D7PersistenceStatusV1::InvalidPayload);
  assert(unchanged == std::vector<std::byte>{std::byte{0x7f}});
  semantic_tamper = package;
  semantic_tamper.predecessor_d6_wire[0] ^= std::byte{1U};
  assert(persistence::encode_d7_persistence_package_v1(
             semantic_tamper, unchanged) ==
         persistence::D7PersistenceStatusV1::InvalidPayload);
  assert(unchanged == std::vector<std::byte>{std::byte{0x7f}});
  semantic_tamper = package;
  semantic_tamper.predecessor_d6_wire.assign(8U, std::byte{0x44});
  semantic_tamper.state.predecessor_d6_wire_sha256 =
      persistence::d7_sha256_v1(semantic_tamper.predecessor_d6_wire);
  assert(persistence::encode_d7_persistence_package_v1(
             semantic_tamper, unchanged) ==
         persistence::D7PersistenceStatusV1::InvalidPayload);
  assert(unchanged == std::vector<std::byte>{std::byte{0x7f}});
  latticewake::persistence::d6::v1::D6PersistencePackageV1 wrong_d6{};
  assert(latticewake::persistence::d6::v1::decode_d6_persistence_package_v1(
             package.predecessor_d6_wire, wrong_d6) ==
         latticewake::persistence::d6::v1::D6PersistenceStatusV1::Decoded);
  ++wrong_d6.state.proposal_digest;
  semantic_tamper = package;
  assert(latticewake::persistence::d6::v1::encode_d6_persistence_package_v1(
             wrong_d6, semantic_tamper.predecessor_d6_wire) ==
         latticewake::persistence::d6::v1::D6PersistenceStatusV1::Encoded);
  semantic_tamper.state.predecessor_d6_wire_sha256 =
      persistence::d7_sha256_v1(semantic_tamper.predecessor_d6_wire);
  // A coherent transport can carry the changed predecessor summary, but it
  // cannot mint the product sealer's non-serialized admission capability.
  semantic_tamper.state.predecessor_d6_proposal_digest =
      wrong_d6.state.proposal_digest;
  assert(persistence::encode_d7_persistence_package_v1(
             semantic_tamper, unchanged) ==
         persistence::D7PersistenceStatusV1::Encoded);
  persistence::D7PersistencePackageV1 coherent_decoded{};
  assert(persistence::decode_d7_persistence_package_v1(
             unchanged, coherent_decoded) ==
         persistence::D7PersistenceStatusV1::Decoded);
  std::vector<std::byte> coherent_reencoded{};
  assert(persistence::encode_d7_persistence_package_v1(
             coherent_decoded, coherent_reencoded) ==
         persistence::D7PersistenceStatusV1::Encoded);
  assert(coherent_reencoded == unchanged);
  auto forged_bundle = bundle;
  forged_bundle.predecessor_d6_wire = coherent_decoded.predecessor_d6_wire;
  forged_bundle.migration = coherent_decoded.migration;
  forged_bundle.proposal.predecessor_d6_proposal_digest =
      wrong_d6.state.proposal_digest;
  forged_bundle.proposal.predecessor_d6_wire_sha256 =
      semantic_tamper.state.predecessor_d6_wire_sha256;
  forged_bundle.proposal.proposal_digest =
      campaign::compute_d7_progression_proposal_digest_v1(
          forged_bundle.proposal);
  coherent_decoded.state.proposal_digest =
      forged_bundle.proposal.proposal_digest;
  campaign::D7CampaignStateV1 forged_restore{};
  assert(fixture::D7CampaignTestAccessV1::import_state(
             forged_restore, forged_bundle, coherent_decoded.state) ==
         campaign::D7ImportStatusV1::ActivationRejected);
  assert(!forged_restore.active());
  return 0;
}
