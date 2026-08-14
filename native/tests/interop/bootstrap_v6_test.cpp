#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>

#include "ai/runtime/live_d4_tick_v6.hpp"
#include "content/catalog/catalog.hpp"
#include "content/catalog/d4_fixture.hpp"
#include "interop/bootstrap_v6.hpp"

namespace {

namespace catalog = latticewake::content::catalog;
namespace climate = latticewake::universe::climate;
namespace bootstrap = latticewake::interop::bootstrap_v6;
namespace ai_runtime = latticewake::ai::runtime;

constexpr char kSha256[] =
    "481e622897c5a862a1a097f3b9f3666d2cdce5a238ec5f8f6233e3174dc40fa5";
int failures = 0;

void expect(bool value, const char* message) {
  if (!value) {
    std::cerr << "FAIL: " << message << '\n';
    ++failures;
  }
}

constexpr std::uint64_t unit(climate::EffectUnit value) {
  return static_cast<std::uint64_t>(value);
}

bootstrap::D4BootstrapClimateInputV6 climate_input() {
  bootstrap::D4BootstrapClimateInputV6 input{};
  auto& spec = input.manifest;
  spec = {.schema_version = climate::kClimateManifestSchemaVersionV2,
          .manifest_id = 701,
          .generation = 3,
          .universe_id = 101,
          .world_id = 202,
          .world_head = 1,
          .universe_law_head = 1,
          .celestial_solution_head = 1,
          .topology_head = 1,
          .material_head = 1,
          .field_head = 1,
          .weather_grammar_id = 1,
          .forecast_model_id = 1,
          .cpu_fallback_id = 1,
          .calendar = {.calendar_id = 1,
                       .mode = climate::SeasonalMode::Cyclic,
                       .epoch_universe_tick = 0,
                       .cycle_duration = {100, 1},
                       .season_count = 1},
          .forcing_count = 1,
          .zone_count = 1,
          .event_type_count = 1,
          .topology_binding_count = 3,
          .resident_budget = {.maximum_active_regions = 1,
                              .maximum_active_fronts = 1,
                              .maximum_active_boundaries = 1,
                              .maximum_active_sources = 1,
                              .maximum_observers = 1,
                              .maximum_active_events = 4,
                              .maximum_event_duration_ticks = 10,
                              .maximum_topology_zone_bindings = 3}};
  spec.calendar.seasons[0] = {.season_id = 1, .start_phase_numerator = 0};
  spec.forcings[0] = {.forcing_id = 2,
                      .kind = climate::ForcingKind::LocalWeatherSource,
                      .source_entity_id = 3,
                      .driver_head = 1,
                      .law_head = 1,
                      .response_field_id = 4,
                      .unit_id = 5,
                      .minimum_value = -10,
                      .maximum_value = 10,
                      .seasonal_driver = true};
  spec.zones[0] = {.zone_id = 20,
                   .topology_region_id = 30,
                   .topology_head = 1,
                   .active_axis_mask = UINT16_C(0x000f),
                   .environmental_media_mask = static_cast<std::uint32_t>(
                       climate::EnvironmentalMedium::Atmosphere),
                   .hazard_budget_units = 10};
  auto& type = spec.event_types[0];
  type = {.event_type_id = 3,
          .family = climate::WeatherFamily::Precipitation,
          .severity = climate::HazardSeverity::Harmful,
          .cause_forcing_id = 2,
          .minimum_warning_lead_ticks = 2,
          .shelter_rule_id = 4,
          .counterplay_rule_id = 5,
          .recovery_route_rule_id = 6,
          .effect_count = 1,
          .cue_count = 3,
          .zone_id = 20,
          .required_route_rule_id = 7,
          .required_route_target_kind = climate::TopologyTargetKind::Edge,
          .required_route_target_id = 10,
          .shelter_target_kind = climate::TopologyTargetKind::Node,
          .shelter_target_id = 1,
          .recovery_route_target_kind = climate::TopologyTargetKind::Edge,
          .recovery_route_target_id = 11};
  type.effects[0] = {.kind = climate::WeatherEffectKind::TopologyRouteCost,
                     .unit_id = unit(climate::EffectUnit::RouteCostUnits),
                     .minimum_value = 1,
                     .maximum_value = 1,
                     .disclosed_to_player = true,
                     .target_scope = climate::EffectTargetScope::TopologyEdge,
                     .combination_law = climate::EffectCombinationLaw::AddChecked,
                     .target_id = 10,
                     .aggregate_minimum_value = 0,
                     .aggregate_maximum_value = 10};
  type.cues[0] = {.kind = climate::AccessibilityCueKind::Pattern, .cue_id = 1};
  type.cues[1] = {.kind = climate::AccessibilityCueKind::Text, .cue_id = 2};
  type.cues[2] = {.kind = climate::AccessibilityCueKind::Audio, .cue_id = 3};
  spec.topology_bindings[0] = {.target_kind = climate::TopologyTargetKind::Node,
                               .target_id = 1,
                               .target_head = 1,
                               .zone_id = 20,
                               .safety_rule_id = 4,
                               .safety_roles = static_cast<std::uint8_t>(
                                   climate::TopologySafetyRole::Shelter),
                               .preserved_during_weather = true};
  spec.topology_bindings[1] = {.target_kind = climate::TopologyTargetKind::Edge,
                               .target_id = 10,
                               .target_head = 1,
                               .zone_id = 20,
                               .safety_rule_id = 7,
                               .safety_roles = static_cast<std::uint8_t>(
                                   climate::TopologySafetyRole::RequiredRoute),
                               .preserved_during_weather = true};
  spec.topology_bindings[2] = {.target_kind = climate::TopologyTargetKind::Edge,
                               .target_id = 11,
                               .target_head = 1,
                               .zone_id = 20,
                               .safety_rule_id = 6,
                               .safety_roles = static_cast<std::uint8_t>(
                                   climate::TopologySafetyRole::RecoveryRoute),
                               .preserved_during_weather = true};
  input.proposal_input_digest = 11;
  input.proposal_output_digest = 12;
  input.proposal_universe_tick = 1;
  input.deterministic_seed = 13;
  input.scalar_cpu_fallback_complete = true;
  return input;
}

std::vector<std::byte> fixture_bytes() {
  catalog::Catalog admitted{};
  expect(catalog::admit(catalog::make_d4_fixture(), admitted) ==
             catalog::AdmissionStatus::Valid,
         "fixture admits");
  catalog::CanonicalBytes canonical{};
  expect(catalog::encode_canonical(admitted, canonical) ==
             catalog::AdmissionStatus::Valid,
         "fixture canonicalizes");
  return {canonical.bytes.begin(), canonical.bytes.begin() + canonical.size};
}

void write_bytes(const std::filesystem::path& path,
                 std::span<const std::byte> bytes) {
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  output.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
}

void write_receipt(const std::filesystem::path& path,
                   std::uint32_t generation = 1) {
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  output << "{\"schema\":\"latticewake/content-cooker-receipt/v1\","
         << "\"content_generation\":" << generation
         << ",\"cooked\":{\"format\":\"LTC1\",\"bytes\":10109,"
         << "\"sha256\":\"" << kSha256
         << "\",\"fnv1a64\":\"68db9e8b8671df5b\"},\"object\":\"objects/"
         << kSha256 << ".ltc\"}";
}

struct Sandbox final {
  std::filesystem::path root;

  Sandbox() {
    std::array<char, 64> name{};
    std::strcpy(name.data(), "/tmp/latticewake-bootstrap-v6-XXXXXX");
    root = ::mkdtemp(name.data());
    std::filesystem::create_directory(root / "objects");
    const auto bytes = fixture_bytes();
    write_bytes(root / "objects" / (std::string(kSha256) + ".ltc"), bytes);
    write_receipt(root / "catalog.receipt.json");
    ::chmod(root.c_str(), 0700);
    ::chmod((root / "objects").c_str(), 0700);
    ::chmod((root / "catalog.receipt.json").c_str(), 0600);
    ::chmod((root / "objects" / (std::string(kSha256) + ".ltc")).c_str(),
            0600);
  }

  ~Sandbox() {
    std::error_code ignored{};
    std::filesystem::remove_all(root, ignored);
  }
};

bootstrap::D4BootstrapRequestV6 request_for(const Sandbox& sandbox) {
  return {.content_root = sandbox.root.string(),
          .base_config = {.session_id = 99,
                          .master_seed = 98,
                          .ruleset_generation = 1,
                          .content_compatibility_generation = 1,
                          .tick_pipeline_version = latticewake::sim::kTickPipelineVersion},
          .climate = climate_input()};
}

void test_live_factory_and_single_consumption() {
  Sandbox sandbox{};
  bootstrap::Candidate candidate{};
  const auto admitted =
      bootstrap::make_d4_bootstrap_candidate_v6(request_for(sandbox), candidate);
  expect(admitted.status == bootstrap::Status::Ready &&
             admitted.bootstrap.status ==
                 latticewake::sim::bootstrap::BootstrapStatus::Ready &&
             admitted.handoff.struct_size == sizeof(arena_d4_bootstrap_handoff_v6) &&
             admitted.handoff.abi_version == ARENA_D4_BOOTSTRAP_ABI_VERSION_V6 &&
             admitted.handoff.catalog_digest == UINT64_C(7555807121937391451) &&
             admitted.handoff.bootstrap_receipt_le[0] == std::uint8_t{1},
         "receipt-loaded 67-identity D4 candidate publishes only a copied handoff");
  std::optional<latticewake::sim::Simulation> live{};
  const auto constructed = bootstrap::make_d4_bootstrap_simulation_v6(candidate, live);
  latticewake::sim::checkpoint::CanonicalBaseState legacy_base{};
  expect(constructed.status == bootstrap::Status::Ready && live.has_value() &&
             live->advance_one_tick({}).committed &&
             live->export_base_state(legacy_base) &&
             legacy_base.configuration.resident_profile ==
                 latticewake::sim::D4ResidentProfile::LegacyPair,
         "single-consumption factory constructs the sole live Simulation");
  const auto before = live->canonical_hash();
  const auto consumed = bootstrap::make_d4_bootstrap_simulation_v6(candidate, live);
  expect(consumed.status == bootstrap::Status::CandidateConsumed && live.has_value() &&
             live->canonical_hash() == before,
         "consumed candidate cannot publish or replace a second live simulation");

  bootstrap::Candidate handle_candidate{};
  expect(bootstrap::make_d4_bootstrap_candidate_v6(request_for(sandbox),
                                                    handle_candidate)
                 .status == bootstrap::Status::Ready,
         "independent receipt-loaded candidate is ready for the existing registry");
  expect(bootstrap::publish_d4_bootstrap_candidate_v6(handle_candidate, nullptr)
                 .status == bootstrap::Status::InvalidRequest,
         "null handle output rejects before registry admission without consuming candidate");
  arena_simulation_handle handle = 0;
  const auto handle_publication =
      bootstrap::publish_d4_bootstrap_candidate_v6(handle_candidate, &handle);
  expect(handle_publication.status == bootstrap::Status::Ready && handle != 0,
         "validated D4 Simulation enters only the existing generation-tagged registry");
  const auto live_ai = ai_runtime::advance_live_d4_ghost_ai_tick_v6(handle);
  expect(live_ai.status ==
                 ai_runtime::LiveD4GhostAiTickStatusV6::PolicyCommandCommitted &&
             live_ai.tick.committed && live_ai.source_tick == 1U &&
             live_ai.policy_identity ==
                 ai_runtime::kLiveD4GhostAiPolicyIdentityV6 &&
             live_ai.catalog_digest == UINT64_C(7555807121937391451),
         "production bootstrap automatically runs the pinned ghost policy through the live fixed tick");

  const arena_command_v1 rejected_player{
      .struct_size = sizeof(arena_command_v1),
      .abi_version = ARENA_SIMULATION_ABI_VERSION_V1,
      .session_id = 99,
      .target_tick = 3,
      .issuer_id = 0,
      .actor_id = 0,
      .issuer_sequence = 0,
      .action_kind = ARENA_ACTION_MOVE_POSITIVE_AXIS0_V1,
      .payload_size = 0,
      .tick_pipeline_version = 1,
      .ruleset_generation = 1,
      .content_compatibility_generation = 1,
      .payload = {}};
  arena_snapshot_v1 before_rejection{};
  arena_snapshot_v1 after_rejection{};
  std::uint32_t required = 0;
  expect(arena_simulation_copy_snapshot(handle, &before_rejection,
                                        sizeof(before_rejection), &required) ==
                 ARENA_RESULT_OK &&
             arena_simulation_submit_commands(handle, &rejected_player, 1) ==
                 ARENA_RESULT_OK,
         "rejected composed-tick control queues a stale player sequence");
  const auto rejected_tick = ai_runtime::advance_live_d4_ghost_ai_tick_v6(handle);
  expect(rejected_tick.status ==
                 ai_runtime::LiveD4GhostAiTickStatusV6::TickRejected &&
             !rejected_tick.tick.committed &&
             arena_simulation_copy_snapshot(handle, &after_rejection,
                                            sizeof(after_rejection), &required) ==
                 ARENA_RESULT_OK &&
             before_rejection.tick == after_rejection.tick &&
             before_rejection.canonical_hash == after_rejection.canonical_hash,
         "rejected player-plus-ghost batch leaves canonical authority atomic");
  const auto continued = ai_runtime::advance_live_d4_ghost_ai_tick_v6(handle);
  expect(continued.status ==
                 ai_runtime::LiveD4GhostAiTickStatusV6::PolicyCommandCommitted &&
             continued.tick.committed && continued.source_tick == 2U,
         "next AI tick continues deterministically after rejected batch consumption");

  catalog::Catalog admitted_catalog{};
  const auto cooked = catalog::make_d4_fixture();
  expect(catalog::admit(cooked, admitted_catalog) ==
             catalog::AdmissionStatus::Valid,
         "fallback control reconstructs the same admitted fixture catalog");
  ai_runtime::LiveD4GhostAiConfigV6 cancelled_config{};
  cancelled_config.expected_catalog_digest = UINT64_C(7555807121937391451);
  cancelled_config.cancel_after_work_units = 0U;
  cancelled_config.candidates[0] = cancelled_config.scalar_fallback;
  expect(ai_runtime::enable_live_d4_ghost_ai_v6(
             handle, admitted_catalog, cancelled_config) == ARENA_RESULT_OK,
         "live handle accepts the same pinned policy with deterministic cancellation control");
  const auto fallback = ai_runtime::advance_live_d4_ghost_ai_tick_v6(handle);
  expect(fallback.status ==
                 ai_runtime::LiveD4GhostAiTickStatusV6::FallbackCommandCommitted &&
             fallback.used_wait_fallback && fallback.tick.committed &&
             fallback.source_tick == 3U,
         "bootstrap live path commits canonical ghost Wait when policy cancellation fires");
  expect(arena_simulation_destroy(handle) == ARENA_RESULT_OK &&
             arena_simulation_destroy(handle) == ARENA_RESULT_INVALID_HANDLE,
         "AI-enabled bootstrap handle retains generation-tagged destruction");

  const auto legacy_config = arena_simulation_config_v1{
      .struct_size = sizeof(arena_simulation_config_v1),
      .abi_version = ARENA_SIMULATION_ABI_VERSION_V1,
      .session_id = 123,
      .master_seed = 456,
      .ruleset_generation = 1,
      .content_compatibility_generation = 1,
      .tick_pipeline_version = 1,
      .reserved_must_be_zero = 0};
  arena_simulation_handle legacy = 0;
  expect(arena_simulation_create(&legacy_config, &legacy) == ARENA_RESULT_OK &&
             ai_runtime::advance_live_d4_ghost_ai_tick_v6(legacy).status ==
                 ai_runtime::LiveD4GhostAiTickStatusV6::NotEnabled &&
             arena_simulation_destroy(legacy) == ARENA_RESULT_OK,
         "legacy v1 creation remains AI-free until explicit v6 opt-in");
}

void test_rejections_preserve_existing_candidate() {
  Sandbox sandbox{};
  bootstrap::Candidate candidate{};
  expect(bootstrap::make_d4_bootstrap_candidate_v6(request_for(sandbox), candidate).status ==
             bootstrap::Status::Ready,
         "candidate exists before negative controls");
  auto invalid = request_for(sandbox);
  invalid.climate.emitted_event_count = 5;
  expect(bootstrap::make_d4_bootstrap_candidate_v6(invalid, candidate).status ==
             bootstrap::Status::InvalidRequest,
         "more than four climate proposal events reject before publication");
  for (const auto profile : {static_cast<latticewake::sim::D4ResidentProfile>(0U),
                             latticewake::sim::D4ResidentProfile::MixedSeven,
                             static_cast<latticewake::sim::D4ResidentProfile>(3U),
                             static_cast<latticewake::sim::D4ResidentProfile>(255U)}) {
    auto invalid_profile = request_for(sandbox);
    invalid_profile.base_config.resident_profile = profile;
    expect(bootstrap::make_d4_bootstrap_candidate_v6(invalid_profile, candidate).status ==
               bootstrap::Status::InvalidRequest,
           "v6 rejects non-legacy and invalid resident profiles before replacing a candidate");
  }
  std::optional<latticewake::sim::Simulation> live{};
  expect(bootstrap::make_d4_bootstrap_simulation_v6(candidate, live).status ==
                 bootstrap::Status::Ready &&
             live.has_value(),
         "failed candidate replacement leaves previous admitted candidate intact");
  write_receipt(sandbox.root / "catalog.receipt.json", 2);
  bootstrap::Candidate foreign{};
  expect(bootstrap::make_d4_bootstrap_candidate_v6(request_for(sandbox), foreign).status ==
             bootstrap::Status::ForeignContentHead,
         "receipt generation outside the pinned D4 contract rejects without a candidate");
}

void test_loader_security_is_not_bypassed() {
  Sandbox sandbox{};
  const auto receipt = sandbox.root / "catalog.receipt.json";
  const auto target = sandbox.root / "receipt-target";
  std::filesystem::rename(receipt, target);
  std::filesystem::create_symlink(target.filename(), receipt);
  bootstrap::Candidate candidate{};
  expect(bootstrap::make_d4_bootstrap_candidate_v6(request_for(sandbox), candidate).status ==
             bootstrap::Status::ContentReceiptRejected,
         "receipt symlink rejects before bootstrap candidate publication");
}

void test_c_abi_rejects_untrusted_images_without_output_writes() {
  arena_d4_bootstrap_request_v6 request{};
  request.struct_size = sizeof(request);
  request.abi_version = ARENA_D4_BOOTSTRAP_ABI_VERSION_V6;
  request.content_root_byte_count = 1;
  request.content_root_bytes[0] = '/';
  arena_simulation_handle handle = UINT64_C(0x1122334455667788);
  arena_d4_bootstrap_handoff_v6 handoff{};
  handoff.status = UINT32_C(0xdecafbad);
  const auto unchanged = [&] {
    return handle == UINT64_C(0x1122334455667788) &&
           handoff.status == UINT32_C(0xdecafbad);
  };
  expect(arena_simulation_create_d4_bootstrap_v6(
             &request, sizeof(request) - 1U, &handle, &handoff,
             sizeof(handoff)) == ARENA_D4_BOOTSTRAP_INVALID_REQUEST_V6 &&
             unchanged(),
         "malformed C request length cannot alter live-handle or handoff outputs");
  expect(arena_simulation_create_d4_bootstrap_v6(
             &request, sizeof(request), &handle, &handoff,
             sizeof(handoff) - 1U) == ARENA_D4_BOOTSTRAP_INVALID_REQUEST_V6 &&
             unchanged(),
         "malformed C handoff length cannot alter outputs");
  request.reserved0_must_be_zero = 1;
  expect(arena_simulation_create_d4_bootstrap_v6(
             &request, sizeof(request), &handle, &handoff, sizeof(handoff)) ==
             ARENA_D4_BOOTSTRAP_INVALID_REQUEST_V6 && unchanged(),
         "dirty request padding rejects before C ABI publication");
  request.reserved0_must_be_zero = 0;
  request.manifest.calendar.mode = UINT8_C(99);
  expect(arena_simulation_create_d4_bootstrap_v6(
             &request, sizeof(request), &handle, &handoff, sizeof(handoff)) ==
             ARENA_D4_BOOTSTRAP_INVALID_REQUEST_V6 && unchanged(),
         "unknown closed C enum rejects before C ABI publication");
  request.manifest.calendar.mode = ARENA_D4_SEASONAL_CYCLIC_V6;
  request.emitted_event_count = ARENA_D4_BOOTSTRAP_MAX_PROPOSAL_EVENTS_V6 + 1U;
  expect(arena_simulation_create_d4_bootstrap_v6(
             &request, sizeof(request), &handle, &handoff, sizeof(handoff)) ==
             ARENA_D4_BOOTSTRAP_INVALID_REQUEST_V6 && unchanged(),
         "proposal count above fixed C ABI cap rejects before publication");
  expect(arena_simulation_create_d4_bootstrap_v6(
             &request, sizeof(request), &handle,
             reinterpret_cast<arena_d4_bootstrap_handoff_v6*>(&handle),
             sizeof(handoff)) == ARENA_D4_BOOTSTRAP_INVALID_REQUEST_V6 &&
             handle == UINT64_C(0x1122334455667788),
         "overlapping C ABI outputs reject without modifying the handle");
}

}  // namespace

int main() {
  test_live_factory_and_single_consumption();
  test_rejections_preserve_existing_candidate();
  test_loader_security_is_not_bypassed();
  test_c_abi_rejects_untrusted_images_without_output_writes();
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
