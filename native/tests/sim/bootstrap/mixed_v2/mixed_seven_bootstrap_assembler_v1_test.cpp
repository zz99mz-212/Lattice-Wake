#include "content/mixed_v2/binding/mixed_seven_binding_v1.hpp"
#include "sim/bootstrap/mixed_v2/mixed_seven_bootstrap_assembler_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <vector>

namespace {

namespace mixed = latticewake::content::mixed_v2;
namespace binding = latticewake::content::mixed_v2::binding;
namespace bootstrap = latticewake::sim::bootstrap::mixed_v2;
namespace body = latticewake::sim::actors::embodiment;

[[noreturn]] void fail(const char* message) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
void expect(const bool condition, const char* message) { if (!condition) fail(message); }

std::vector<std::byte> read_bytes(const std::filesystem::path& file) {
  std::ifstream input(file, std::ios::binary);
  expect(static_cast<bool>(input), "fixture opens");
  std::vector<char> chars((std::istreambuf_iterator<char>(input)), {});
  std::vector<std::byte> bytes(chars.size());
  for (std::size_t index = 0U; index < chars.size(); ++index) bytes[index] = static_cast<std::byte>(static_cast<unsigned char>(chars[index]));
  return bytes;
}

std::vector<std::byte> cooked_fixture(const std::filesystem::path& file) {
  const std::string command =
      "node --input-type=module -e \"import fs from 'node:fs';import {cookMixedSeven} from './tools/content/mixed-seven-v2-cooker.mjs';const c=fs.readFileSync('data/content/v2/slice_d4_mixed_seven/catalog.json');const l=fs.readFileSync('data/content/v2/slice_d4_mixed_seven/localization/en-US.json');fs.writeFileSync(process.argv[1],cookMixedSeven({catalogBytes:c,localizationBytes:l}).bytes);\" " + file.string();
  expect(std::system(command.c_str()) == 0, "fixture cooker succeeds");
  return read_bytes(file);
}

struct BindingSource final {
  mixed::BindingProposalV1 reader{};
  mixed::ReceiptV1 reader_receipt{};
  std::array<std::byte, mixed::kMaximumStringBytes> scratch{};
  binding::MixedSevenBindingProposalV1 proposal{};
  binding::MixedSevenBindingReceiptV1 receipt{};
};

BindingSource binding_source(const std::vector<std::byte>& fixture) {
  BindingSource value{};
  expect(mixed::read_mixed_seven_v1(fixture, value.scratch, value.reader, value.reader_receipt).status == mixed::ReadStatusV1::Valid,
         "reader validates fixture");
  expect(binding::bind_mixed_seven_v1(value.reader, value.reader_receipt, value.scratch, value.proposal, value.receipt).status ==
             binding::MixedSevenBindingStatusV1::Ready,
         "binding validates fixture");
  return value;
}

body::SupportMediumV1 medium_for(const body::MorphologySuperfamilyV1 morphology) {
  switch (morphology) {
    case body::MorphologySuperfamilyV1::Crustacean:
    case body::MorphologySuperfamilyV1::MolluscanCephalopod:
    case body::MorphologySuperfamilyV1::AquaticAmphibious: return body::SupportMediumV1::SaltWater;
    case body::MorphologySuperfamilyV1::AerialAvian: return body::SupportMediumV1::Atmosphere;
    case body::MorphologySuperfamilyV1::Burrowing: return body::SupportMediumV1::Soil;
    case body::MorphologySuperfamilyV1::FieldFluidHybrid: return body::SupportMediumV1::FieldLattice;
    default: return body::SupportMediumV1::Solid;
  }
}

bootstrap::MixedSevenBootstrapRequestV1 request(const BindingSource& source) {
  bootstrap::MixedSevenBootstrapRequestV1 value{};
  value.binding = &source.proposal;
  value.binding_receipt = &source.receipt;
  value.expected_source_transport_sha256 = source.receipt.source_transport_sha256;
  value.heads.resident = {701U, 401U, 702U, 703U, 704U, 705U};
  value.heads.d4_law_generation_head = 301U;
  value.heads.d4_habitat_head = 302U;
  value.resident_context = {value.heads.resident, 801U, 802U, 803U};
  value.deterministic_generation_seed = 901U;
  value.boss_parent_identity = 951U;
  value.work_ceiling = bootstrap::kMixedSevenBootstrapMaximumWorkUnitsV1;
  for (std::size_t lane = 0U; lane < value.initial_lanes.size(); ++lane) {
    auto& initial = value.initial_lanes[lane];
    initial.issuer_sequence = 1000U + lane;
    initial.issuer_sequence_head = 1100U + lane;
    initial.coordinate.coordinate_head = 1200U + lane;
    initial.coordinate.reference_frame_id = 1300U;
    initial.coordinate.axes = {static_cast<std::int64_t>(lane), 2, 3, 4};
    initial.health_status = {.current_health = lane < 5U ? 100U : 200U,
                             .maximum_health = lane < 5U ? 100U : 200U,
                             .status_head = 705U};
  }
  for (std::size_t lane = 0U; lane < value.actors.size(); ++lane) {
    auto& actor = value.actors[lane];
    const auto& bound = source.proposal.lanes[lane];
    actor.actor_identity = bound.content_identity;
    actor.faction_identity = bound.faction_identity;
    actor.faction_doctrine_identity = bound.faction_doctrine_identity;
    actor.faction_binding_identity = 1400U + lane;
    actor.doctrine_role = static_cast<std::uint8_t>(lane + 1U);
    actor.counter_class = static_cast<std::uint8_t>(lane + 1U);
    const auto morphology = static_cast<body::MorphologySuperfamilyV1>(lane);
    actor.generation.stable_identity = 1500U + lane;
    actor.generation.explicit_seed = value.deterministic_generation_seed + lane;
    actor.generation.d4_habitat_head = value.heads.d4_habitat_head;
    actor.generation.catalog_generation_head = value.heads.resident.content_catalog_head;
    actor.generation.habitat = {value.heads.d4_law_generation_head, value.heads.d4_habitat_head, 1600U + lane, 1700U + lane};
    actor.generation.morphology = morphology;
    actor.generation.support_medium = medium_for(morphology);
    actor.generation.culture_receipt_id = 1800U + lane;
    actor.generation.faction = {value.heads.resident.content_catalog_head, 1900U + lane, 2000U + lane};
    actor.generation.role_receipt_id = 2100U + lane;
    actor.generation.ethical_disposition_receipt_id = 2200U + lane;
  }
  for (std::size_t component = 0U; component < value.boss_components.size(); ++component) {
    auto& boss = value.boss_components[component];
    const auto& bound = source.proposal.lanes[5U + component];
    boss.component_identity = bound.content_identity;
    boss.faction_identity = bound.faction_identity;
    boss.faction_doctrine_identity = bound.faction_doctrine_identity;
    boss.stable_identity = 2300U + component;
    boss.faction_binding_identity = 2400U + component;
    boss.parent_identity = value.boss_parent_identity;
    boss.phase_head = 2500U;
    boss.phase_generation = 1U;
    boss.active = 1U;
  }
  return value;
}

bootstrap::MixedSevenBootstrapStatusV1 assemble(const bootstrap::MixedSevenBootstrapRequestV1& value,
                                                  bootstrap::MixedSevenBootstrapProposalV1& output,
                                                  bootstrap::MixedSevenBootstrapReceiptV1& receipt) {
  return bootstrap::assemble_mixed_seven_bootstrap_v1(value, output, receipt).status;
}

void valid_deterministic(const BindingSource& source) {
  const auto value = request(source);
  bootstrap::MixedSevenBootstrapProposalV1 first{};
  bootstrap::MixedSevenBootstrapReceiptV1 first_receipt{};
  bootstrap::MixedSevenBootstrapProposalV1 second{};
  bootstrap::MixedSevenBootstrapReceiptV1 second_receipt{};
  expect(assemble(value, first, first_receipt) == bootstrap::MixedSevenBootstrapStatusV1::Ready, "valid bootstrap assembles");
  expect(assemble(value, second, second_receipt) == bootstrap::MixedSevenBootstrapStatusV1::Ready, "same bootstrap assembles");
  bool same_semantics = first.contract_version == second.contract_version &&
      first.deterministic_generation_seed == second.deterministic_generation_seed &&
      first.residents.state.canonical_digest == second.residents.state.canonical_digest &&
      first.residents.receipt.canonical_digest == second.residents.receipt.canonical_digest &&
      first_receipt.proposal_digest == second_receipt.proposal_digest &&
      first_receipt.receipt_digest == second_receipt.receipt_digest;
  for (std::size_t lane = 0U; lane < first.roster.size(); ++lane) {
    same_semantics = same_semantics &&
        first.roster[lane].content.content_identity == second.roster[lane].content.content_identity &&
        first.roster[lane].stable_identity == second.roster[lane].stable_identity &&
        first.roster[lane].faction_binding_identity == second.roster[lane].faction_binding_identity;
  }
  for (std::size_t actor = 0U; actor < first.actor_embodiments.size(); ++actor)
    same_semantics = same_semantics && first.actor_embodiments[actor].manifest.canonical_digest ==
        second.actor_embodiments[actor].manifest.canonical_digest;
  expect(same_semantics, "seed and lane order produce deterministic canonical proposal semantics");
  expect(!first_receipt.runtime_authority && first.residents.state.active_lane_count == 7U,
         "proposal retains canonical seven-resident receipt without runtime authority");
  expect(first.roster[0].content.faction_identity != first.roster[3].content.faction_identity &&
             first.roster[0].faction_binding_identity != first.roster[1].faction_binding_identity &&
             first.residents.receipt.status == latticewake::sim::state::mixed_resident::MixedResidentStateStatusV1::Ready,
         "per-entry factions and resident receipt remain explicit");
  // Canonical identity is declaration-order semantic data, never C++ padding.
  // Representative mutations span every nested authority family.
  const auto rejected = [&](const bootstrap::MixedSevenBootstrapProposalV1& tampered) {
    expect(bootstrap::validate_mixed_seven_bootstrap_v1(tampered, first_receipt) !=
               bootstrap::MixedSevenBootstrapStatusV1::Ready,
           "every sealed proposal authority family participates in the bootstrap digest");
  };
  auto tampered = first; tampered.heads.resident.configuration_head ^= 1U; rejected(tampered);
  tampered = first; tampered.deterministic_generation_seed ^= 1U; rejected(tampered);
  tampered = first; tampered.roster[2].content.content_identity.string_index ^= 1U; rejected(tampered);
  tampered = first; tampered.roster[3].content.tell_identities[0].string_index ^= 1U; rejected(tampered);
  tampered = first; tampered.roster[4].stable_identity ^= 1U; rejected(tampered);
  tampered = first; tampered.roster[5].faction_binding_identity ^= 1U; rejected(tampered);
  tampered = first; tampered.actor_embodiments[1].manifest.canonical_digest ^= 1U; rejected(tampered);
  tampered = first; tampered.actor_embodiments[2].admission.manifest_digest ^= 1U; rejected(tampered);
  tampered = first; tampered.actor_embodiments[3].receipt.canonical_digest ^= 1U; rejected(tampered);
  tampered = first; tampered.residents.state.canonical_digest ^= 1U; rejected(tampered);
  tampered = first; tampered.residents.receipt.context_digest ^= 1U; rejected(tampered);
  tampered = first; tampered.reserved[0] = 1U; rejected(tampered);
  for (std::size_t byte = 0U; byte < offsetof(bootstrap::MixedSevenBootstrapReceiptV1, proposal_digest); ++byte) {
    auto tampered = first_receipt;
    std::as_writable_bytes(std::span{&tampered, std::size_t{1}})[byte] ^= std::byte{1};
    expect(bootstrap::validate_mixed_seven_bootstrap_v1(first, tampered) !=
               bootstrap::MixedSevenBootstrapStatusV1::Ready,
           "every receipt authority byte participates in the bootstrap digest");
  }
}

void unchanged_on_failure(const bootstrap::MixedSevenBootstrapRequestV1& value,
                          const bootstrap::MixedSevenBootstrapStatusV1 expected, const char* message) {
  bootstrap::MixedSevenBootstrapProposalV1 output{};
  bootstrap::MixedSevenBootstrapReceiptV1 receipt{};
  output.deterministic_generation_seed = 0xabcU;
  output.roster[2].stable_identity = 0xdefU;
  receipt.work_units = 99U;
  const auto output_before = output;
  const auto receipt_before = receipt;
  expect(assemble(value, output, receipt) == expected, message);
  expect(std::memcmp(&output, &output_before, sizeof(output)) == 0 && std::memcmp(&receipt, &receipt_before, sizeof(receipt)) == 0,
         "failed bootstrap is atomic");
}

void negative_controls(const BindingSource& source) {
  auto value = request(source);
  value.expected_source_transport_sha256.bytes[0] ^= 1U;
  unchanged_on_failure(value, bootstrap::MixedSevenBootstrapStatusV1::StaleOrForgedBinding, "stale receipt rejects");

  value = request(source);
  value.heads.resident.content_catalog_head += 1U;
  unchanged_on_failure(value, bootstrap::MixedSevenBootstrapStatusV1::CatalogConfigurationMismatch, "catalog mismatch rejects");

  value = request(source);
  value.actors[1].faction_binding_identity = value.actors[0].faction_binding_identity;
  unchanged_on_failure(value, bootstrap::MixedSevenBootstrapStatusV1::PerEntryFactionLoss, "per-entry faction loss rejects");

  value = request(source);
  value.actors[0].generation.morphology = static_cast<body::MorphologySuperfamilyV1>(255U);
  unchanged_on_failure(value, bootstrap::MixedSevenBootstrapStatusV1::InvalidEmbodiment, "invalid embodiment rejects");

  value = request(source);
  value.boss_components[1].parent_identity += 1U;
  unchanged_on_failure(value, bootstrap::MixedSevenBootstrapStatusV1::InvalidBossStructure, "boss structure rejects");

  value = request(source);
  value.work_ceiling = 1U;
  unchanged_on_failure(value, bootstrap::MixedSevenBootstrapStatusV1::WorkBudgetExceeded, "deadline rejects");

  value = request(source);
  value.cancellation_requested = 1U;
  unchanged_on_failure(value, bootstrap::MixedSevenBootstrapStatusV1::Cancelled, "cancellation rejects atomically");

  value = request(source);
  value.actors[0].actor_identity = value.actors[1].actor_identity;
  unchanged_on_failure(value, bootstrap::MixedSevenBootstrapStatusV1::CatalogConfigurationMismatch, "actor input order rejects");
}

}  // namespace

int main() {
  const auto fixture_file = std::filesystem::temp_directory_path() / "latticewake-mixed-seven-bootstrap-assembler-v1.msv";
  const auto fixture = cooked_fixture(fixture_file);
  const auto source = binding_source(fixture);
  valid_deterministic(source);
  negative_controls(source);
  std::error_code ignored{};
  std::filesystem::remove(fixture_file, ignored);
  std::cout << "mixed_seven_bootstrap_assembler_v1_test passed\n";
  return 0;
}
