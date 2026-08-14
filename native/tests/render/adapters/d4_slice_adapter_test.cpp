#include <algorithm>
#include <array>
#include <cstdint>
#include <iostream>
#include <limits>
#include <span>
#include <string_view>
#include <vector>

#include "render/adapters/d4_slice_adapter.hpp"
#include "universe/climate/climate_manifest.hpp"

namespace {

using latticewake::projection::CollisionBasisV1;
using latticewake::projection::ProjectionFrameV1;
using latticewake::projection::ProjectionPayloadV1;
using latticewake::projection::ProjectionStatusV1;
using latticewake::render::adapters::D4ProjectionPublicationStatus;
using latticewake::render::adapters::D4SliceAdapterStatus;
using latticewake::render::adapters::D4SliceRenderAdapter;
using latticewake::render::adapters::build_d4_projection_frame_v1;
using latticewake::render::adapters::default_d4_slice_frame;
using latticewake::render::adapters::kD4ProjectionPublicationCandidateBytes;
using latticewake::render::adapters::kD4SliceHeight;
using latticewake::render::adapters::kD4SliceRgbaBytes;
using latticewake::render::adapters::kD4SliceWidth;
using latticewake::render::core::CoreError;
using latticewake::render::core::DrawRecord;
using latticewake::render::core::FrameHeader;
using latticewake::render::core::FrameInput;
using latticewake::render::core::FrameQueueConfig;
using latticewake::render::core::ImageTarget;
using latticewake::render::core::PrimitiveKind;
using latticewake::render::core::RenderLimits;
using latticewake::render::core::Rgba8;
using latticewake::render::core::TripleFrameQueue;
using latticewake::sim::ActionKind;
using latticewake::sim::Command;
using latticewake::sim::Simulation;
using latticewake::sim::SimulationConfig;
namespace climate = latticewake::universe::climate;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

SimulationConfig config() {
  return {.session_id = 77,
          .master_seed = UINT64_C(0x123456789abcdef0),
          .ruleset_generation = 1,
          .content_compatibility_generation = 1};
}

constexpr std::uint64_t climate_unit(climate::EffectUnit value) {
  return static_cast<std::uint64_t>(value);
}

climate::ClimateManifest climate_manifest() {
  climate::ClimateManifestSpec spec{
      .schema_version = climate::kClimateManifestSchemaVersionV2,
      .manifest_id = 1,
      .generation = 1,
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
                          .maximum_active_events = 1,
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
                     .unit_id = climate_unit(climate::EffectUnit::RouteCostUnits),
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
  spec.topology_bindings[0] = {
      .target_kind = climate::TopologyTargetKind::Node,
      .target_id = 1,
      .target_head = 1,
      .zone_id = 20,
      .safety_rule_id = 4,
      .safety_roles = static_cast<std::uint8_t>(climate::TopologySafetyRole::Shelter),
      .preserved_during_weather = true};
  spec.topology_bindings[1] = {
      .target_kind = climate::TopologyTargetKind::Edge,
      .target_id = 10,
      .target_head = 1,
      .zone_id = 20,
      .safety_rule_id = 7,
      .safety_roles = static_cast<std::uint8_t>(climate::TopologySafetyRole::RequiredRoute),
      .preserved_during_weather = true};
  spec.topology_bindings[2] = {
      .target_kind = climate::TopologyTargetKind::Edge,
      .target_id = 11,
      .target_head = 1,
      .zone_id = 20,
      .safety_rule_id = 6,
      .safety_roles = static_cast<std::uint8_t>(climate::TopologySafetyRole::RecoveryRoute),
      .preserved_during_weather = true};
  const auto build = climate::make_climate_manifest(spec);
  expect(build.status == climate::ManifestStatus::Valid &&
             build.manifest.has_value(),
         "climate fixture manifest is valid");
  return *build.manifest;
}

climate::WeatherEvent route_cost_event(const climate::ClimateManifest& manifest) {
  return {.event_id = 1,
          .manifest_id = manifest.manifest_id,
          .manifest_generation = manifest.generation,
          .manifest_digest = manifest.canonical_digest,
          .universe_id = manifest.universe_id,
          .world_id = manifest.world_id,
          .world_head = manifest.world_head,
          .law_head = manifest.universe_law_head,
          .topology_head = manifest.topology_head,
          .event_type_id = 3,
          .cause_forcing_id = 2,
          .season_id = 1,
          .zone_id = 20,
          .start_universe_tick = 3,
          .end_universe_tick = 5,
          .update_cadence_ticks = 1,
          .forecast = {.model_id = manifest.forecast_model_id,
                       .issued_universe_tick = 1,
                       .earliest_start_tick = 3,
                       .latest_start_tick = 3,
                       .confidence_basis_points = 9000},
          .effect_count = 1,
          .effects = {{{.kind = climate::WeatherEffectKind::TopologyRouteCost,
                        .unit_id = climate_unit(climate::EffectUnit::RouteCostUnits),
                        .value = 1}}},
          .manifest_schema_version = manifest.schema_version};
}

SimulationConfig climate_config(const climate::ClimateManifest& manifest,
                                std::span<const climate::WeatherEvent> events) {
  auto value = config();
  value.climate_setup = {
      .manifest = &manifest,
      .proposal = {.manifest_digest = manifest.canonical_digest,
                   .input_digest = 6,
                   .output_digest = 7,
                   .universe_tick = 1,
                   .deterministic_seed = 8,
                   .scalar_cpu_fallback_complete = true,
                   .emitted_events = events}};
  return value;
}

Command move_command(std::uint64_t tick, std::uint64_t sequence) {
  Command command{};
  command.session_id = 77;
  command.target_tick = tick;
  command.issuer_id = 0;
  command.actor_id = 0;
  command.issuer_sequence = sequence;
  command.kind = ActionKind::MovePositiveAxis0;
  command.tick_pipeline_version = latticewake::sim::kTickPipelineVersion;
  return command;
}

struct ImageBuffer final {
  explicit ImageBuffer(std::uint8_t fill = 0xA5)
      : pixels(kD4SliceRgbaBytes, fill) {}

  [[nodiscard]] ImageTarget target() noexcept {
    return {.rgba = pixels.data(),
            .byte_length = pixels.size(),
            .row_stride = static_cast<std::size_t>(kD4SliceWidth) * 4U,
            .width = kD4SliceWidth,
            .height = kD4SliceHeight};
  }

  std::vector<std::uint8_t> pixels;
};

const DrawRecord* find_draw(
    const latticewake::render::adapters::D4SliceRenderReceipt& receipt,
    std::int32_t layer, std::uint64_t stable_id) {
  for (std::size_t index = 0; index < receipt.draw_record_count; ++index) {
    const auto& record = receipt.draw_records[index];
    if (record.layer == layer && record.stable_id == stable_id) return &record;
  }
  return nullptr;
}

const ProjectionPayloadV1* acquire(
    const ProjectionFrameV1& frame, std::uint64_t generation) {
  const ProjectionPayloadV1* payload = nullptr;
  expect(latticewake::projection::acquire_projection_frame_v1(
             frame, generation, payload) == ProjectionStatusV1::Valid &&
             payload != nullptr,
         "published D4 projection is acquirable at its exact generation");
  return payload;
}

void live_projection_publication_is_sparse_and_camera_only() {
  Simulation simulation(config());
  const auto canonical_before = simulation.snapshot();
  ProjectionFrameV1 comfort{};
  const auto first = build_d4_projection_frame_v1(
      simulation, default_d4_slice_frame(), comfort);
  const auto* first_payload = acquire(comfort, first.source_generation);
  expect(first.ok() && first.projection_status == ProjectionStatusV1::Valid &&
             first.source_generation == canonical_before.tick + 1U &&
             first.simulation_tick == canonical_before.tick &&
             first.canonical_hash == canonical_before.canonical_hash &&
             first.segment_count == 2 && first.actor_count == 2 &&
             first.climate_event_count == 0 &&
             first.climate_mechanical_effect_count == 0 &&
             first.climate_cue_count == 0 && first.portal_preview_count == 0 &&
             first.candidate_storage_bytes ==
                 kD4ProjectionPublicationCandidateBytes &&
             first_payload != nullptr && first_payload->segment_count == 2 &&
             first_payload->actor_count == 2,
         "live publication copies the bounded ordinary D4 snapshot");

  auto alternate_frame = default_d4_slice_frame(2, 1);
  alternate_frame.axes[0].schema_axis = 3;
  alternate_frame.axes[0].axis_id = 1004;
  ProjectionFrameV1 alternate{};
  const auto second =
      build_d4_projection_frame_v1(simulation, alternate_frame, alternate);
  const auto* second_payload = acquire(alternate, second.source_generation);
  const auto canonical_after = simulation.snapshot();
  expect(second.ok() && first_payload != nullptr && second_payload != nullptr &&
             first.projection_hash != second.projection_hash &&
             first_payload->actors[0].position.known_hidden_axis_mask ==
                 UINT16_C(0x8) &&
             second_payload->actors[0].position.known_hidden_axis_mask ==
                 UINT16_C(0x1) &&
             first.canonical_hash == second.canonical_hash &&
             canonical_before.tick == canonical_after.tick &&
             canonical_before.canonical_hash == canonical_after.canonical_hash,
         "camera selection changes projection disclosure, never simulation authority");
}

void deterministic_integrated_frame_and_overlap() {
  Simulation simulation(config());
  D4SliceRenderAdapter adapter{};
  ImageBuffer first{};
  const auto before = simulation.snapshot();
  const auto receipt =
      adapter.render(simulation, default_d4_slice_frame(), first.target());
  const auto after = simulation.snapshot();

  expect(receipt.ok() && receipt.segment_count == 2 &&
             receipt.actor_count == 2 && receipt.portal_preview_count == 0 &&
             receipt.draw_record_count == 4,
         "initial D4 snapshot reaches a bounded CPU offscreen frame");
  expect(before.tick == after.tick &&
             before.canonical_hash == after.canonical_hash &&
             receipt.canonical_hash == before.canonical_hash,
         "rendering cannot mutate the simulation tick or canonical hash");
  expect(receipt.source_generation == before.tick + 1U &&
             receipt.projection_hash != 0 && receipt.rgba_hash != 0,
         "render receipt carries deterministic non-authoritative witnesses");
  expect(receipt.actor_known_hidden_axis_masks[0] == UINT16_C(0x8) &&
             receipt.actor_known_hidden_axis_masks[1] == UINT16_C(0x8) &&
             receipt.actor_hidden_signatures[0] != 0 &&
             receipt.actor_hidden_signatures[1] != 0,
         "the hidden x4 coordinate remains an explicit disclosed cue");
  expect(receipt.actor_collision_bases[0] == CollisionBasisV1::None &&
             receipt.actor_collision_bases[1] == CollisionBasisV1::None,
         "the adapter publishes no projected-overlap collision authority");

  const DrawRecord* player = find_draw(receipt, 30, 1);
  const DrawRecord* ghost = find_draw(receipt, 30, 2);
  expect(player != nullptr && ghost != nullptr && player->x0 == ghost->x0 &&
             player->y0 == ghost->y0 && before.player_axes[3] != before.ghost_axes[3],
         "distinct x4 actors may truthfully overlap in the 3D comfort frame");

  ImageBuffer repeated{};
  const auto repeated_receipt =
      adapter.render(simulation, default_d4_slice_frame(), repeated.target());
  expect(repeated_receipt.ok() &&
             repeated_receipt.projection_hash == receipt.projection_hash &&
             repeated_receipt.rgba_hash == receipt.rgba_hash &&
             repeated.pixels == first.pixels,
         "the same snapshot and camera produce identical projection and pixels");
}

void camera_changes_only_presentation() {
  Simulation simulation(config());
  D4SliceRenderAdapter adapter{};
  ImageBuffer comfort{};
  ImageBuffer x4_view{};
  const auto canonical_before = simulation.snapshot();
  const auto first =
      adapter.render(simulation, default_d4_slice_frame(), comfort.target());

  auto alternate = default_d4_slice_frame(2, 1);
  alternate.axes[0].schema_axis = 3;
  alternate.axes[0].axis_id = 1004;
  const auto second = adapter.render(simulation, alternate, x4_view.target());
  const auto canonical_after = simulation.snapshot();
  expect(first.ok() && second.ok() &&
             first.canonical_hash == second.canonical_hash &&
             first.projection_hash != second.projection_hash &&
             first.rgba_hash != second.rgba_hash,
         "selecting x4 changes the view and pixels, not canonical authority");
  expect(canonical_before.tick == canonical_after.tick &&
             canonical_before.canonical_hash == canonical_after.canonical_hash,
         "camera selection is hash-independent from simulation state");
}

void portal_preview_is_fresh_or_absent() {
  Simulation simulation(config());
  D4SliceRenderAdapter adapter{};
  ImageBuffer initial{};
  const auto absent =
      adapter.render(simulation, default_d4_slice_frame(), initial.target());
  expect(absent.ok() && absent.portal_preview_count == 0 &&
             absent.portal_preview_id == 0,
         "an unavailable portal preview is absent rather than invented");

  const std::array commands{move_command(1, 1)};
  const auto moved = simulation.advance_one_tick(commands);
  expect(moved.committed, "fixture reaches the lawful seam source");
  ImageBuffer ready{};
  const auto preview =
      adapter.render(simulation, default_d4_slice_frame(), ready.target());
  expect(preview.ok() && preview.portal_preview_count == 1 &&
             preview.portal_preview_id ==
                 latticewake::sim::integration::kD4SeamId &&
             preview.portal_destination_head != 0 &&
             preview.portal_law_head != 0 &&
             preview.portal_expires_at_tick >= preview.simulation_tick,
         "ready portal pixels preserve stable ID, heads, and expiry");
  expect(find_draw(preview, 20,
                   latticewake::sim::integration::kD4SeamId) != nullptr,
         "the render record uses the native seam identity");

  ProjectionFrameV1 published{};
  const auto publication = build_d4_projection_frame_v1(
      simulation, default_d4_slice_frame(), published);
  const auto* payload = acquire(published, publication.source_generation);
  expect(publication.ok() && publication.portal_preview_count == 1 &&
             payload != nullptr && payload->portal_preview_count == 1 &&
             payload->portal_previews[0].seam_id ==
                 latticewake::sim::integration::kD4SeamId &&
             payload->portal_previews[0].destination_head != 0 &&
             payload->portal_previews[0].law_head != 0,
         "live publication preserves the previewable portal destination heads");
}

void climate_projection_uses_the_versioned_snapshot_contract() {
  const auto manifest = climate_manifest();
  const std::array events{route_cost_event(manifest)};
  Simulation simulation(climate_config(manifest, events));
  D4SliceRenderAdapter adapter{};

  latticewake::sim::D4ProjectionSnapshotV1 withheld{};
  withheld.version = 77;
  withheld.source_generation = 99;
  expect(!simulation.export_d4_projection_snapshot_v1(withheld) &&
             withheld.version == 77 && withheld.source_generation == 99,
         "a pending climate admission leaves caller-owned projection output untouched");

  expect(simulation.advance_one_tick({}).committed,
         "climate fixture admits its bounded scheduled event");
  latticewake::sim::D4ProjectionSnapshotV1 scheduled{};
  expect(simulation.export_d4_projection_snapshot_v1(scheduled) &&
             scheduled.version == latticewake::sim::kD4ProjectionSnapshotVersionV1 &&
             scheduled.structure_size == sizeof(scheduled) &&
             scheduled.source_generation == scheduled.tick + 1U &&
             scheduled.schema.dimension == 4 && scheduled.topology_edge_count == 2 &&
             scheduled.actor_count == 2 && scheduled.climate_event_count == 1 &&
             scheduled.climate_events[0].phase == 1 &&
             scheduled.climate_events[0].mechanical_effect_count == 1 &&
             scheduled.climate_events[0].mechanical_effects[0].target_id == 10 &&
             scheduled.climate_events[0].accessible_cue_count == 3 &&
             scheduled.climate_events[0].accessible_cues[0].cue_id == 1 &&
             scheduled.climate_events[0].accessible_cues[1].cue_id == 2 &&
             scheduled.climate_events[0].accessible_cues[2].cue_id == 3,
         "scheduled climate exports copied mechanics and Pattern/Text/Audio IDs");

  ImageBuffer scheduled_image{};
  const auto scheduled_receipt = adapter.render(
      simulation, default_d4_slice_frame(), scheduled_image.target());
  expect(scheduled_receipt.ok() && scheduled_receipt.climate_cue_count == 3 &&
             scheduled_receipt.draw_record_count == 7,
         "scheduled disclosed cues render without rebuilding an environment");
  ProjectionFrameV1 scheduled_projection{};
  const auto scheduled_publication = build_d4_projection_frame_v1(
      simulation, default_d4_slice_frame(), scheduled_projection);
  const auto* scheduled_payload = acquire(
      scheduled_projection, scheduled_publication.source_generation);
  expect(scheduled_publication.ok() &&
             scheduled_publication.climate_event_count == 1 &&
             scheduled_publication.climate_mechanical_effect_count == 1 &&
             scheduled_publication.climate_cue_count == 3 &&
             scheduled_payload != nullptr && scheduled_payload->cue_count == 3,
         "live publication validates disclosed climate mechanics and copies its cues");

  for (std::uint64_t tick = 2; tick <= 3; ++tick) {
    expect(simulation.advance_one_tick({}).committed,
           "climate fixture advances to its active weather window");
  }
  latticewake::sim::checkpoint::CanonicalBaseState active_state{};
  expect(simulation.export_base_state(active_state) &&
             active_state.d4.climate.enabled &&
             active_state.d4.climate.event_count == 1,
         "active weather remains canonical and exportable");
  latticewake::sim::D4ProjectionSnapshotV1 active_snapshot{};
  expect(simulation.export_d4_projection_snapshot_v1(active_snapshot) &&
             active_snapshot.climate_event_count == 1 &&
             active_snapshot.climate_events[0].phase == 2,
         "the active climate phase is copied from canonical state");
  const auto active_before = simulation.snapshot();
  ImageBuffer active_default{};
  ImageBuffer active_alternate{};
  const auto active = adapter.render(
      simulation, default_d4_slice_frame(), active_default.target());
  auto alternate = default_d4_slice_frame(2, 1);
  alternate.axes[0].schema_axis = 3;
  alternate.axes[0].axis_id = 1004;
  const auto active_camera =
      adapter.render(simulation, alternate, active_alternate.target());
  expect(active.ok() && active_camera.ok() && active.climate_cue_count == 3 &&
             active_camera.climate_cue_count == 3 &&
             active.projection_hash != active_camera.projection_hash &&
             active_default.pixels != active_alternate.pixels &&
             simulation.snapshot().canonical_hash == active_before.canonical_hash,
         "active climate is rendered from the immutable snapshot and cameras stay consumer-only");

  for (std::uint64_t tick = 4; tick <= 6; ++tick) {
    expect(simulation.advance_one_tick({}).committed,
           "climate fixture advances beyond the weather expiry");
  }
  latticewake::sim::checkpoint::CanonicalBaseState expired_state{};
  expect(simulation.export_base_state(expired_state) &&
             expired_state.d4.climate.enabled &&
             expired_state.d4.climate.event_count == 0,
         "expired weather is absent from canonical climate timeline");
  latticewake::sim::D4ProjectionSnapshotV1 expired_snapshot{};
  expect(simulation.export_d4_projection_snapshot_v1(expired_snapshot) &&
             expired_snapshot.climate_event_count == 0,
         "expired climate has no stale mechanics or cues in the snapshot");
  ImageBuffer expired{};
  const auto expired_receipt =
      adapter.render(simulation, default_d4_slice_frame(), expired.target());
  Simulation nonclimate(config());
  D4SliceRenderAdapter nonclimate_adapter{};
  ImageBuffer nonclimate_image{};
  const auto nonclimate_receipt = nonclimate_adapter.render(
      nonclimate, default_d4_slice_frame(), nonclimate_image.target());
  expect(expired_receipt.ok() && expired_receipt.climate_cue_count == 0 &&
             expired_receipt.draw_record_count == 4 && nonclimate_receipt.ok() &&
             expired.pixels == nonclimate_image.pixels,
         "expired climate preserves the nonclimate projection and pixel baseline");
}

struct MutationContext final {
  Simulation* simulation{};
  bool mutated{};
};

bool mutate_once_without_cancelling(void* opaque) noexcept {
  auto& context = *static_cast<MutationContext*>(opaque);
  if (!context.mutated) {
    const auto receipt = context.simulation->advance_one_tick({});
    context.mutated = receipt.committed;
  }
  return false;
}

bool cancel_immediately(void*) noexcept { return true; }

void stale_cancel_bounds_and_budget_are_atomic() {
  Simulation simulation(config());
  const std::array commands{move_command(1, 1)};
  expect(simulation.advance_one_tick(commands).committed,
         "stale-preview negative reaches seam source");

  D4SliceRenderAdapter adapter{};
  ImageBuffer stale{};
  const auto stale_original = stale.pixels;
  MutationContext mutation{&simulation, false};
  const auto changed = adapter.render(
      simulation, default_d4_slice_frame(), stale.target(),
      latticewake::render::core::CancellationView{
          mutate_once_without_cancelling, &mutation});
  expect(mutation.mutated && changed.status == D4SliceAdapterStatus::SourceChanged &&
             changed.render_error == CoreError::StaleFrame &&
             stale.pixels == stale_original,
         "a source/preview generation changed during render publishes no pixels");

  Simulation publication_simulation(config());
  ProjectionFrameV1 stale_projection{};
  MutationContext publication_mutation{&publication_simulation, false};
  const auto stale_publication = build_d4_projection_frame_v1(
      publication_simulation, default_d4_slice_frame(), stale_projection,
      latticewake::render::core::CancellationView{
          mutate_once_without_cancelling, &publication_mutation});
  const ProjectionPayloadV1* unavailable = nullptr;
  expect(publication_mutation.mutated &&
             stale_publication.status ==
                 D4ProjectionPublicationStatus::SourceChanged &&
             latticewake::projection::acquire_projection_frame_v1(
                 stale_projection, stale_publication.source_generation,
                 unavailable) == ProjectionStatusV1::Unpublished &&
             unavailable == nullptr,
         "a changed initial/final stamp leaves the public frame unpublished");

  ProjectionFrameV1 cancelled_projection{};
  const auto cancelled_publication = build_d4_projection_frame_v1(
      publication_simulation, default_d4_slice_frame(), cancelled_projection,
      latticewake::render::core::CancellationView{cancel_immediately, nullptr});
  unavailable = nullptr;
  expect(cancelled_publication.status ==
             D4ProjectionPublicationStatus::Cancelled &&
             latticewake::projection::acquire_projection_frame_v1(
                 cancelled_projection, cancelled_publication.source_generation,
                 unavailable) == ProjectionStatusV1::Unpublished &&
             unavailable == nullptr,
         "publication cancellation leaves caller output unpublished");

  ImageBuffer cancelled{};
  const auto cancelled_original = cancelled.pixels;
  const auto canonical_before_cancel = simulation.snapshot();
  const auto cancel = adapter.render(
      simulation, default_d4_slice_frame(), cancelled.target(),
      latticewake::render::core::CancellationView{cancel_immediately, nullptr});
  expect(cancel.status == D4SliceAdapterStatus::RenderRejected &&
             cancel.render_error == CoreError::Cancelled &&
             cancelled.pixels == cancelled_original &&
             simulation.snapshot().canonical_hash ==
                 canonical_before_cancel.canonical_hash,
         "render cancellation is pixel-atomic and simulation-independent");

  ImageBuffer short_image{};
  const auto short_original = short_image.pixels;
  auto short_target = short_image.target();
  --short_target.byte_length;
  const auto short_result =
      adapter.render(simulation, default_d4_slice_frame(), short_target);
  expect(short_result.status == D4SliceAdapterStatus::InvalidTarget &&
             short_image.pixels == short_original,
         "an undersized output rejects before any caller byte changes");

  auto invalid_frame = default_d4_slice_frame();
  invalid_frame.axes[1] = invalid_frame.axes[0];
  ImageBuffer invalid_camera{};
  const auto invalid_original = invalid_camera.pixels;
  const auto invalid =
      adapter.render(simulation, invalid_frame, invalid_camera.target());
  expect(invalid.status == D4SliceAdapterStatus::ProjectionRejected &&
             invalid.projection_status ==
                 latticewake::projection::ProjectionStatusV1::RepeatedAxis &&
             invalid_camera.pixels == invalid_original,
         "an invalid projection frame fails closed without pixels");

  ProjectionFrameV1 invalid_projection{};
  const auto invalid_publication = build_d4_projection_frame_v1(
      publication_simulation, invalid_frame, invalid_projection);
  unavailable = nullptr;
  expect(invalid_publication.status ==
             D4ProjectionPublicationStatus::ProjectionRejected &&
             invalid_publication.projection_status ==
                 ProjectionStatusV1::RepeatedAxis &&
             latticewake::projection::acquire_projection_frame_v1(
                 invalid_projection, invalid_publication.source_generation,
                 unavailable) == ProjectionStatusV1::Unpublished &&
             unavailable == nullptr,
         "invalid camera publication is atomic and reports the projection cause");

  ProjectionFrameV1 occupied{};
  const auto occupied_first = build_d4_projection_frame_v1(
      publication_simulation, default_d4_slice_frame(), occupied);
  const auto* occupied_payload = acquire(occupied, occupied_first.source_generation);
  const auto occupied_hash =
      occupied_payload == nullptr ? 0 : occupied_payload->projection_hash;
  auto occupied_alternate = default_d4_slice_frame(9, 1);
  occupied_alternate.axes[0].schema_axis = 3;
  occupied_alternate.axes[0].axis_id = 1004;
  const auto occupied_second = build_d4_projection_frame_v1(
      publication_simulation, occupied_alternate, occupied);
  const auto* preserved_payload = acquire(occupied, occupied_first.source_generation);
  expect(occupied_first.ok() &&
             occupied_second.status ==
                 D4ProjectionPublicationStatus::ProjectionRejected &&
             occupied_second.projection_status ==
                 ProjectionStatusV1::OutputAlreadyPublished &&
             preserved_payload != nullptr &&
             preserved_payload->projection_hash == occupied_hash &&
             preserved_payload->selected_frame.camera_id == 1,
         "one-shot output rejection preserves the previously published frame");

  RenderLimits limits{};
  limits.max_fragments = 1;
  D4SliceRenderAdapter fragment_limited(limits);
  ImageBuffer exhausted{};
  const auto exhausted_original = exhausted.pixels;
  const auto exhaustion = fragment_limited.render(
      simulation, default_d4_slice_frame(), exhausted.target());
  expect(exhaustion.status == D4SliceAdapterStatus::RenderRejected &&
             exhaustion.render_error == CoreError::LimitExceeded &&
             exhausted.pixels == exhausted_original,
         "fragment budget exhaustion leaves output untouched");
}

void render_cadence_does_not_change_simulation() {
  Simulation frequent(config());
  Simulation sparse(config());
  D4SliceRenderAdapter frequent_adapter{};
  D4SliceRenderAdapter sparse_adapter{};
  ImageBuffer image{};

  for (int frame = 0; frame < 5; ++frame) {
    expect(frequent_adapter
               .render(frequent, default_d4_slice_frame(), image.target())
               .ok(),
           "frequent presentation frame renders");
  }
  expect(frequent.advance_one_tick({}).committed &&
             sparse.advance_one_tick({}).committed,
         "both simulations advance the same one fixed tick");
  for (int frame = 0; frame < 3; ++frame) {
    expect(frequent_adapter
               .render(frequent, default_d4_slice_frame(), image.target())
               .ok(),
           "post-tick frequent frame renders");
  }
  const auto sparse_frame =
      sparse_adapter.render(sparse, default_d4_slice_frame(), image.target());
  expect(sparse_frame.ok() && frequent.snapshot().tick == sparse.snapshot().tick &&
             frequent.snapshot().canonical_hash ==
                 sparse.snapshot().canonical_hash,
         "zero, one, or many render frames cannot alter fixed-tick results");
}

void queue_backpressure_preserves_owned_frames() {
  TripleFrameQueue queue{FrameQueueConfig{9, 1, 4, 3, 2, 4096}};
  const std::array records{DrawRecord{1, 0, PrimitiveKind::SolidRectangle,
                                      0, 0, 1, 1,
                                      Rgba8{1, 2, 3, 255}}};
  const auto frame = [&](std::uint64_t id) {
    return FrameInput{FrameHeader{9, 1, id, 4, 3, Rgba8{}}, records};
  };
  expect(queue.submit(frame(1)) == CoreError::None &&
             queue.submit(frame(2)) == CoreError::None &&
             queue.submit(frame(3)) == CoreError::None,
         "three copied frame slots admit exactly three frames");
  expect(queue.submit(frame(4)) == CoreError::Backpressure &&
             queue.occupied() == 3,
         "backpressure rejects rather than overwriting a published frame");
  const auto lease = queue.acquire_oldest();
  const auto view = queue.view(lease.lease);
  expect(lease.ok() && view.ok() && view.frame.header.frame_id == 1 &&
             view.frame.records[0].color == Rgba8{1, 2, 3, 255},
         "the oldest copied frame remains byte-stable after backpressure");
}

}  // namespace

int main() {
  live_projection_publication_is_sparse_and_camera_only();
  deterministic_integrated_frame_and_overlap();
  camera_changes_only_presentation();
  portal_preview_is_fresh_or_absent();
  climate_projection_uses_the_versioned_snapshot_contract();
  stale_cancel_bounds_and_budget_are_atomic();
  render_cadence_does_not_change_simulation();
  queue_backpressure_preserves_owned_frames();
  if (failures != 0) return 1;
  std::cout << "D4 projection/render adapter tests passed; candidate_bytes="
            << kD4ProjectionPublicationCandidateBytes
            << "; snapshot_bytes="
            << sizeof(latticewake::sim::D4ProjectionSnapshotV1)
            << "; frame_bytes=" << sizeof(ProjectionFrameV1) << '\n';
  return 0;
}
