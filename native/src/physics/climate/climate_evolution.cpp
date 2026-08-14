#include "physics/climate/climate_evolution.hpp"

#include <algorithm>
#include <limits>
#include <numeric>
#include <type_traits>

namespace latticewake::physics::climate {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

class Digest final {
public:
  template <typename T> void add(T value) noexcept {
    using Value = std::remove_cv_t<T>;
    using Unsigned = std::make_unsigned_t<Value>;
    const auto bits = static_cast<Unsigned>(value);
    for (std::size_t index = 0; index < sizeof(Value); ++index) {
      value_ ^= static_cast<std::uint8_t>(bits >> (index * 8U));
      value_ *= kFnvPrime;
    }
  }

  [[nodiscard]] std::uint64_t value() const noexcept {
    return value_ == 0 ? 1 : value_;
  }

private:
  std::uint64_t value_ = kFnvOffset;
};

[[nodiscard]] bool checked_add(std::int64_t left, std::int64_t right,
                               std::int64_t &output) noexcept {
  if ((right > 0 && left > std::numeric_limits<std::int64_t>::max() - right) ||
      (right < 0 && left < std::numeric_limits<std::int64_t>::min() - right)) {
    return false;
  }
  output = left + right;
  return true;
}

[[nodiscard]] bool checked_add_u64(std::uint64_t left, std::uint64_t right,
                                   std::uint64_t &output) noexcept {
  if (right > std::numeric_limits<std::uint64_t>::max() - left)
    return false;
  output = left + right;
  return true;
}

[[nodiscard]] std::uint64_t magnitude(std::int64_t value) noexcept {
  if (value >= 0)
    return static_cast<std::uint64_t>(value);
  return UINT64_C(0) - static_cast<std::uint64_t>(value);
}

[[nodiscard]] const contract::ClimateZone *
find_zone(const contract::ClimateManifest &manifest,
          std::uint64_t id) noexcept {
  std::size_t first = 0;
  std::size_t last = manifest.zone_count;
  while (first < last) {
    const auto middle = first + (last - first) / 2U;
    if (manifest.zones[middle].zone_id < id) {
      first = middle + 1U;
    } else {
      last = middle;
    }
  }
  return first < manifest.zone_count && manifest.zones[first].zone_id == id
             ? &manifest.zones[first]
             : nullptr;
}

[[nodiscard]] const contract::ForcingDefinition *
find_forcing(const contract::ClimateManifest &manifest,
             std::uint64_t id) noexcept {
  std::size_t first = 0;
  std::size_t last = manifest.forcing_count;
  while (first < last) {
    const auto middle = first + (last - first) / 2U;
    if (manifest.forcings[middle].forcing_id < id) {
      first = middle + 1U;
    } else {
      last = middle;
    }
  }
  return first < manifest.forcing_count &&
                 manifest.forcings[first].forcing_id == id
             ? &manifest.forcings[first]
             : nullptr;
}

[[nodiscard]] bool pair_less(std::uint64_t left_first,
                             std::uint64_t left_second,
                             std::uint64_t right_first,
                             std::uint64_t right_second) noexcept {
  return left_first < right_first ||
         (left_first == right_first && left_second < right_second);
}

[[nodiscard]] bool
valid_region_order(std::span<const ActiveRegion> regions) noexcept {
  std::uint64_t prior = 0;
  std::uint64_t prior_parent = 0;
  for (const auto &region : regions) {
    if (region.region_id == 0 || region.region_id <= prior ||
        (region.refinement_parent_id != 0 &&
         region.refinement_parent_id < prior_parent))
      return false;
    prior = region.region_id;
    if (region.refinement_parent_id != 0)
      prior_parent = region.refinement_parent_id;
  }
  return true;
}

template <typename Flux>
[[nodiscard]] bool valid_flux_order(std::span<const Flux> fluxes) noexcept {
  std::uint64_t prior_region = 0;
  std::uint64_t prior_id = 0;
  bool first = true;
  for (const auto &flux : fluxes) {
    if (flux.region_id == 0 || flux.front_id == 0)
      return false;
    if (!first &&
        !pair_less(prior_region, prior_id, flux.region_id, flux.front_id)) {
      return false;
    }
    prior_region = flux.region_id;
    prior_id = flux.front_id;
    first = false;
  }
  return true;
}

template <>
[[nodiscard]] bool
valid_flux_order(std::span<const BoundaryFlux> fluxes) noexcept {
  std::uint64_t prior_region = 0;
  std::uint64_t prior_id = 0;
  bool first = true;
  for (const auto &flux : fluxes) {
    if (flux.region_id == 0 || flux.boundary_id == 0)
      return false;
    if (!first &&
        !pair_less(prior_region, prior_id, flux.region_id, flux.boundary_id)) {
      return false;
    }
    prior_region = flux.region_id;
    prior_id = flux.boundary_id;
    first = false;
  }
  return true;
}

[[nodiscard]] bool
valid_source_order(std::span<const WeatherSource> sources) noexcept {
  std::uint64_t prior_region = 0;
  std::uint64_t prior_id = 0;
  bool first = true;
  for (const auto &source : sources) {
    if (source.region_id == 0 || source.source_id == 0 ||
        source.forcing_id == 0) {
      return false;
    }
    if (!first && !pair_less(prior_region, prior_id, source.region_id,
                             source.source_id)) {
      return false;
    }
    prior_region = source.region_id;
    prior_id = source.source_id;
    first = false;
  }
  return true;
}

void digest_page(Digest &digest, const contract::ClimateManifest &manifest,
                 const SparseClimatePage &page,
                 const EvolutionRequest &request) noexcept {
  digest.add(kClimateEvolutionContractVersion);
  digest.add(manifest.canonical_digest);
  digest.add(request.universe_tick);
  digest.add(request.canonical_seed);
  digest.add(request.context.world_head);
  digest.add(request.context.universe_law_head);
  digest.add(request.context.topology_head);
  digest.add(static_cast<std::uint64_t>(page.regions.size()));
  for (const auto &item : page.regions) {
    digest.add(item.region_id);
    digest.add(item.zone_id);
    digest.add(item.topology_region_id);
    digest.add(item.refinement_parent_id);
    digest.add(item.refinement_level);
    digest.add(item.field_units);
    digest.add(item.uncertainty_units);
    digest.add(item.event_trigger_magnitude);
  }
  digest.add(static_cast<std::uint64_t>(page.fronts.size()));
  for (const auto &item : page.fronts) {
    digest.add(item.region_id);
    digest.add(item.front_id);
    digest.add(item.signed_flux_units);
  }
  digest.add(static_cast<std::uint64_t>(page.boundaries.size()));
  for (const auto &item : page.boundaries) {
    digest.add(item.region_id);
    digest.add(item.boundary_id);
    digest.add(item.signed_flux_units);
  }
  digest.add(static_cast<std::uint64_t>(page.sources.size()));
  for (const auto &item : page.sources) {
    digest.add(item.region_id);
    digest.add(item.source_id);
    digest.add(item.forcing_id);
    digest.add(item.source_units);
    digest.add(static_cast<std::uint8_t>(item.engineered_failure_active));
    digest.add(item.controller_entity_id);
    digest.add(item.energy_source_id);
    digest.add(item.failure_mode_id);
  }
}

[[nodiscard]] bool cancellation_checkpoint(EvolutionReceipt &receipt,
                                           const EvolutionRequest &request,
                                           std::uint64_t work_units) noexcept {
  if (work_units == 0 ||
      work_units % request.cancellation_poll_work_units != 0) {
    return false;
  }
  ++receipt.operations.cancellation_polls;
  return request.cancel_after_work_units != UINT64_MAX &&
         work_units >= request.cancel_after_work_units;
}

[[nodiscard]] bool add_work(EvolutionReceipt &receipt,
                            const EvolutionRequest &request,
                            std::uint64_t &work_units,
                            std::uint64_t amount = 1) noexcept {
  if (!checked_add_u64(work_units, amount, work_units))
    return true;
  return cancellation_checkpoint(receipt, request, work_units);
}

[[nodiscard]] bool seasonal_forcing(const contract::ClimateManifest &manifest,
                                    const contract::SeasonPhase &phase,
                                    std::int64_t &forcing_units) noexcept {
  forcing_units = 0;
  if (phase.status == contract::SeasonPhaseStatus::Aseasonal)
    return true;
  for (std::size_t index = 0; index < manifest.forcing_count; ++index) {
    const auto &forcing = manifest.forcings[index];
    if (!forcing.seasonal_driver)
      continue;
    Digest choice;
    choice.add(manifest.weather_grammar_id);
    choice.add(manifest.canonical_digest);
    choice.add(phase.season_id);
    choice.add(forcing.forcing_id);
    const auto contribution = (choice.value() & UINT64_C(1)) != 0
                                  ? forcing.maximum_value
                                  : forcing.minimum_value;
    if (!checked_add(forcing_units, contribution, forcing_units))
      return false;
  }
  return true;
}

[[nodiscard]] const contract::WeatherEventTypeDefinition *
select_event_type(const contract::ClimateManifest &manifest,
                  std::uint64_t region_id, std::uint64_t seed,
                  std::uint64_t universe_tick, std::uint64_t preferred_forcing,
                  std::uint64_t zone_id) noexcept {
  std::array<std::size_t, contract::kMaximumWeatherEventTypes> candidates{};
  std::size_t count = 0;
  for (std::size_t index = 0; index < manifest.event_type_count; ++index) {
    const auto &type = manifest.event_types[index];
    const bool forcing_matches =
        preferred_forcing == 0 || type.cause_forcing_id == preferred_forcing;
    const bool zone_matches =
        manifest.schema_version == contract::kClimateManifestSchemaVersionV1 ||
        type.zone_id == zone_id;
    if (forcing_matches && zone_matches) {
      candidates[count++] = index;
    }
  }
  if (count == 0)
    return nullptr;
  Digest digest;
  digest.add(manifest.weather_grammar_id);
  digest.add(manifest.canonical_digest);
  digest.add(seed);
  digest.add(universe_tick);
  digest.add(region_id);
  return &manifest.event_types[candidates[digest.value() % count]];
}

[[nodiscard]] bool make_event(const contract::ClimateManifest &manifest,
                              const contract::WeatherEventTypeDefinition &type,
                              const EvolutionRequest &request,
                              const RegionCandidate &candidate,
                              std::uint64_t event_id,
                              contract::WeatherEvent &event) noexcept {
  const auto uncertainty_ticks = candidate.uncertainty_units % UINT64_C(4);
  std::uint64_t start = request.universe_tick;
  if (!checked_add_u64(start, type.minimum_warning_lead_ticks, start) ||
      !checked_add_u64(start, uncertainty_ticks, start)) {
    return false;
  }
  std::uint64_t latest = 0;
  if (!checked_add_u64(start, uncertainty_ticks, latest))
    return false;
  const auto maximum_duration =
      manifest.resident_budget.maximum_event_duration_ticks;
  const auto desired_duration = std::max<std::uint64_t>(
      UINT64_C(1), std::min<std::uint64_t>(maximum_duration,
                                           type.minimum_warning_lead_ticks));
  std::uint64_t end = 0;
  if (!checked_add_u64(start, desired_duration, end) || end == UINT64_MAX) {
    return false;
  }

  event = {
      .event_id = event_id,
      .manifest_id = manifest.manifest_id,
      .manifest_generation = manifest.generation,
      .manifest_digest = manifest.canonical_digest,
      .universe_id = manifest.universe_id,
      .world_id = manifest.world_id,
      .world_head = manifest.world_head,
      .law_head = manifest.universe_law_head,
      .topology_head = manifest.topology_head,
      .event_type_id = type.event_type_id,
      .cause_forcing_id = type.cause_forcing_id,
      .season_id = contract::season_phase_at(manifest, start).season_id,
      .zone_id = candidate.zone_id,
      .start_universe_tick = start,
      .end_universe_tick = end,
      .update_cadence_ticks = 1,
      .forecast =
          {
              .model_id = manifest.forecast_model_id,
              .issued_universe_tick = request.universe_tick,
              .earliest_start_tick = start - uncertainty_ticks,
              .latest_start_tick = latest,
              .confidence_basis_points = static_cast<std::uint32_t>(
                  UINT64_C(10000) -
                  std::min<std::uint64_t>(UINT64_C(9000),
                                          candidate.uncertainty_units)),
          },
      .effect_count = type.effect_count,
      .manifest_schema_version = manifest.schema_version,
  };
  for (std::size_t index = 0; index < type.effect_count; ++index) {
    const auto &definition = type.effects[index];
    event.effects[index] = {
        .kind = definition.kind,
        .unit_id = definition.unit_id,
        .value =
            std::midpoint(definition.minimum_value, definition.maximum_value),
    };
  }
  return true;
}

[[nodiscard]] std::uint64_t
digest_output(std::span<const RegionCandidate> regions,
              std::span<const contract::WeatherEvent> events) noexcept {
  Digest digest;
  digest.add(kClimateEvolutionContractVersion);
  digest.add(static_cast<std::uint64_t>(regions.size()));
  for (const auto &region : regions) {
    digest.add(region.region_id);
    digest.add(region.zone_id);
    digest.add(region.refinement_parent_id);
    digest.add(region.refinement_level);
    digest.add(region.field_units);
    digest.add(region.uncertainty_units);
  }
  digest.add(static_cast<std::uint64_t>(events.size()));
  for (const auto &event : events) {
    digest.add(contract::compute_weather_event_digest(event));
  }
  return digest.value();
}

void finalize_checkpoint(EvolutionReceipt &receipt) noexcept {
  Digest digest;
  digest.add(receipt.manifest_digest);
  digest.add(receipt.input_digest);
  digest.add(receipt.universe_tick);
  digest.add(receipt.operations.regions_examined);
  digest.add(receipt.operations.fronts_examined);
  digest.add(receipt.operations.front_identity_entries_examined);
  digest.add(receipt.operations.boundaries_examined);
  digest.add(receipt.operations.sources_examined);
  digest.add(receipt.operations.events_emitted);
  digest.add(static_cast<std::uint8_t>(receipt.status));
  receipt.checkpoint_digest = digest.value();
}

template <typename T>
[[nodiscard]] bool bytes_for(std::size_t count,
                             std::uint64_t &output) noexcept {
  if (count > std::numeric_limits<std::uint64_t>::max() / sizeof(T))
    return false;
  output = static_cast<std::uint64_t>(count) * sizeof(T);
  return true;
}

template <typename Left, typename Right>
[[nodiscard]] bool spans_overlap(std::span<Left> left,
                                 std::span<Right> right) noexcept {
  if (left.empty() || right.empty())
    return false;
  const auto left_begin = reinterpret_cast<std::uintptr_t>(left.data());
  const auto right_begin = reinterpret_cast<std::uintptr_t>(right.data());
  const auto left_bytes = left.size_bytes();
  const auto right_bytes = right.size_bytes();
  if (left_bytes > std::numeric_limits<std::uintptr_t>::max() - left_begin ||
      right_bytes > std::numeric_limits<std::uintptr_t>::max() - right_begin) {
    return true;
  }
  return left_begin < right_begin + right_bytes &&
         right_begin < left_begin + left_bytes;
}

[[nodiscard]] bool
buffers_alias_inputs(const SparseClimatePage &page,
                     const EvolutionBuffers &buffers) noexcept {
  return spans_overlap(buffers.region_scratch, buffers.published_regions) ||
         spans_overlap(buffers.event_scratch, buffers.published_events) ||
         spans_overlap(buffers.region_scratch, buffers.event_scratch) ||
         spans_overlap(buffers.region_scratch, buffers.published_events) ||
         spans_overlap(buffers.published_regions, buffers.event_scratch) ||
         spans_overlap(buffers.published_regions, buffers.published_events) ||
         spans_overlap(buffers.region_scratch, page.regions) ||
         spans_overlap(buffers.region_scratch, page.fronts) ||
         spans_overlap(buffers.region_scratch, page.boundaries) ||
         spans_overlap(buffers.region_scratch, page.sources) ||
         spans_overlap(buffers.event_scratch, page.regions) ||
         spans_overlap(buffers.event_scratch, page.fronts) ||
         spans_overlap(buffers.event_scratch, page.boundaries) ||
         spans_overlap(buffers.event_scratch, page.sources) ||
         spans_overlap(buffers.published_regions, page.regions) ||
         spans_overlap(buffers.published_regions, page.fronts) ||
         spans_overlap(buffers.published_regions, page.boundaries) ||
         spans_overlap(buffers.published_regions, page.sources) ||
         spans_overlap(buffers.published_events, page.regions) ||
         spans_overlap(buffers.published_events, page.fronts) ||
         spans_overlap(buffers.published_events, page.boundaries) ||
         spans_overlap(buffers.published_events, page.sources);
}

} // namespace

EvolutionReceipt evolve_sparse_climate_scalar(
    const contract::ClimateManifest &manifest, const SparseClimatePage &page,
    const EvolutionRequest &request, const EvolutionBuffers &buffers) noexcept {
  EvolutionReceipt receipt{
      .manifest_digest = manifest.canonical_digest,
      .universe_tick = request.universe_tick,
      .worker_count = request.worker_count,
      .scalar_cpu_fallback_complete = manifest.cpu_fallback_id != 0,
  };
  Digest input_digest;
  digest_page(input_digest, manifest, page, request);
  receipt.input_digest = input_digest.value();

  auto fail = [&](EvolutionStatus status) noexcept {
    receipt.status = status;
    receipt.published_region_count = 0;
    receipt.published_event_count = 0;
    receipt.output_digest = 0;
    finalize_checkpoint(receipt);
    return receipt;
  };

  if (manifest.cpu_fallback_id == 0)
    return fail(EvolutionStatus::MissingCpuFallback);
  if (request.worker_count == 0 ||
      request.worker_count > kClimateEvolutionMaximumWorkers) {
    return fail(EvolutionStatus::InvalidWorkerCount);
  }
  if (request.cancellation_poll_work_units == 0) {
    return fail(EvolutionStatus::InvalidCancellationCadence);
  }
  if (request.deadline_universe_tick != 0 &&
      request.universe_tick > request.deadline_universe_tick) {
    return fail(EvolutionStatus::DeadlineExpired);
  }
  if (contract::validate_climate_context(manifest, request.context) !=
      contract::ContextStatus::Valid) {
    return fail(EvolutionStatus::InvalidClimateContext);
  }
  if (request.canonical_seed == 0 || page.regions.empty()) {
    return fail(EvolutionStatus::MissingIdentity);
  }
  const auto &budget = manifest.resident_budget;
  if (page.regions.size() > budget.maximum_active_regions ||
      page.fronts.size() > budget.maximum_active_fronts ||
      page.boundaries.size() > budget.maximum_active_boundaries ||
      page.sources.size() > budget.maximum_active_sources ||
      page.regions.size() > contract::kResidentRegionHardLimit ||
      page.fronts.size() > contract::kResidentFrontHardLimit ||
      page.boundaries.size() > contract::kResidentBoundaryHardLimit ||
      page.sources.size() > contract::kResidentSourceHardLimit) {
    return fail(EvolutionStatus::CapacityExceeded);
  }
  const auto maximum_events =
      std::min<std::size_t>(page.regions.size(), budget.maximum_active_events);
  if (buffers.region_scratch.size() < page.regions.size() ||
      buffers.published_regions.size() < page.regions.size() ||
      buffers.event_scratch.size() < maximum_events ||
      buffers.published_events.size() < maximum_events) {
    return fail(EvolutionStatus::InsufficientBuffers);
  }
  if (buffers_alias_inputs(page, buffers)) {
    return fail(EvolutionStatus::AliasedBuffers);
  }
  if (!valid_region_order(page.regions)) {
    return fail(EvolutionStatus::RegionsNotStrictlyOrdered);
  }
  if (!valid_flux_order(page.fronts) || !valid_flux_order(page.boundaries)) {
    return fail(EvolutionStatus::FluxesNotStrictlyOrdered);
  }
  if (!valid_source_order(page.sources)) {
    return fail(EvolutionStatus::SourcesNotStrictlyOrdered);
  }
  if (request.cancel_after_work_units == 0) {
    return fail(EvolutionStatus::Cancelled);
  }

  const auto phase = contract::season_phase_at(manifest, request.universe_tick);
  receipt.season_id = phase.season_id;
  std::int64_t seasonal_units = 0;
  if (!seasonal_forcing(manifest, phase, seasonal_units)) {
    return fail(EvolutionStatus::ArithmeticOverflow);
  }

  std::size_t front_index = 0;
  std::size_t boundary_index = 0;
  std::size_t source_index = 0;
  std::size_t refinement_parent_index = 0;
  std::size_t event_count = 0;
  std::uint64_t work_units = 0;
  std::int64_t front_total = 0;
  std::int64_t boundary_total = 0;
  std::int64_t source_total = 0;
  Digest event_base_digest;
  event_base_digest.add(manifest.canonical_digest);
  event_base_digest.add(manifest.weather_grammar_id);
  event_base_digest.add(request.canonical_seed);
  event_base_digest.add(request.universe_tick);
  const auto event_base =
      event_base_digest.value() & UINT64_C(0x7fffffffffff0000);

  for (std::size_t region_index = 0; region_index < page.regions.size();
       ++region_index) {
    const auto &region = page.regions[region_index];
    ++receipt.operations.regions_examined;
    const auto partition = static_cast<std::size_t>(
        (static_cast<std::uint64_t>(region_index) * request.worker_count) /
        page.regions.size());
    ++receipt.operations.partition_region_counts[partition];
    if (add_work(receipt, request, work_units)) {
      return fail(EvolutionStatus::Cancelled);
    }
    const auto *zone = find_zone(manifest, region.zone_id);
    if (zone == nullptr)
      return fail(EvolutionStatus::UnknownZone);
    if (zone->topology_head != request.context.topology_head ||
        region.topology_region_id != zone->topology_region_id) {
      return fail(EvolutionStatus::StaleTopology);
    }
    if ((region.refinement_level == 0 && region.refinement_parent_id != 0) ||
        (region.refinement_level != 0 && region.refinement_parent_id == 0) ||
        region.refinement_parent_id >= region.region_id) {
      return fail(EvolutionStatus::InvalidRefinement);
    }
    if (region.refinement_parent_id != 0) {
      while (refinement_parent_index < region_index &&
             page.regions[refinement_parent_index].region_id <
                 region.refinement_parent_id) {
        ++refinement_parent_index;
      }
      if (refinement_parent_index < region_index &&
          page.regions[refinement_parent_index].region_id ==
              region.refinement_parent_id) {
        return fail(EvolutionStatus::InvalidRefinement);
      }
    }
    if (zone->hazard_budget_units >
            static_cast<std::uint64_t>(
                std::numeric_limits<std::int64_t>::max()) ||
        region.event_trigger_magnitude == 0 ||
        region.event_trigger_magnitude > zone->hazard_budget_units ||
        magnitude(region.field_units) > zone->hazard_budget_units) {
      return fail(EvolutionStatus::InvalidMagnitude);
    }
    if (!checked_add(receipt.initial_total_units, region.field_units,
                     receipt.initial_total_units)) {
      return fail(EvolutionStatus::ArithmeticOverflow);
    }

    std::int64_t candidate_units = region.field_units;
    if (!checked_add(candidate_units, seasonal_units, candidate_units) ||
        !checked_add(receipt.seasonal_total_units, seasonal_units,
                     receipt.seasonal_total_units)) {
      return fail(EvolutionStatus::ArithmeticOverflow);
    }
    while (front_index < page.fronts.size() &&
           page.fronts[front_index].region_id < region.region_id) {
      return fail(EvolutionStatus::FluxesNotStrictlyOrdered);
    }
    while (front_index < page.fronts.size() &&
           page.fronts[front_index].region_id == region.region_id) {
      const auto flux = page.fronts[front_index++].signed_flux_units;
      ++receipt.operations.fronts_examined;
      if (!checked_add(candidate_units, flux, candidate_units) ||
          !checked_add(front_total, flux, front_total)) {
        return fail(EvolutionStatus::ArithmeticOverflow);
      }
      if (add_work(receipt, request, work_units)) {
        return fail(EvolutionStatus::Cancelled);
      }
    }
    while (boundary_index < page.boundaries.size() &&
           page.boundaries[boundary_index].region_id < region.region_id) {
      return fail(EvolutionStatus::FluxesNotStrictlyOrdered);
    }
    while (boundary_index < page.boundaries.size() &&
           page.boundaries[boundary_index].region_id == region.region_id) {
      const auto flux = page.boundaries[boundary_index++].signed_flux_units;
      ++receipt.operations.boundaries_examined;
      if (!checked_add(candidate_units, flux, candidate_units) ||
          !checked_add(boundary_total, flux, boundary_total)) {
        return fail(EvolutionStatus::ArithmeticOverflow);
      }
      if (add_work(receipt, request, work_units)) {
        return fail(EvolutionStatus::Cancelled);
      }
    }

    std::uint64_t preferred_forcing = 0;
    std::uint64_t preferred_magnitude = 0;
    while (source_index < page.sources.size() &&
           page.sources[source_index].region_id < region.region_id) {
      return fail(EvolutionStatus::SourcesNotStrictlyOrdered);
    }
    while (source_index < page.sources.size() &&
           page.sources[source_index].region_id == region.region_id) {
      const auto &source = page.sources[source_index++];
      const auto *forcing = find_forcing(manifest, source.forcing_id);
      if (forcing == nullptr)
        return fail(EvolutionStatus::UnknownForcing);
      const bool empty_failure = source.controller_entity_id == 0 &&
                                 source.energy_source_id == 0 &&
                                 source.failure_mode_id == 0;
      if (source.engineered_failure_active) {
        if (forcing->kind != contract::ForcingKind::EngineeredHabitat ||
            source.controller_entity_id != forcing->controller_entity_id ||
            source.energy_source_id != forcing->energy_source_id ||
            source.failure_mode_id != forcing->failure_mode_id) {
          return fail(EvolutionStatus::InvalidEngineeredFailure);
        }
      } else if (!empty_failure) {
        return fail(EvolutionStatus::InvalidEngineeredFailure);
      }
      if (source.source_units < forcing->minimum_value ||
          source.source_units > forcing->maximum_value) {
        return fail(EvolutionStatus::InvalidMagnitude);
      }
      if (!checked_add(candidate_units, source.source_units, candidate_units) ||
          !checked_add(source_total, source.source_units, source_total)) {
        return fail(EvolutionStatus::ArithmeticOverflow);
      }
      const auto source_magnitude = magnitude(source.source_units);
      if ((source.engineered_failure_active || preferred_forcing == 0) &&
          source_magnitude >= preferred_magnitude) {
        preferred_forcing = source.forcing_id;
        preferred_magnitude = source_magnitude;
      }
      ++receipt.operations.sources_examined;
      if (add_work(receipt, request, work_units)) {
        return fail(EvolutionStatus::Cancelled);
      }
    }
    if (magnitude(candidate_units) > zone->hazard_budget_units) {
      return fail(EvolutionStatus::HazardBudgetExceeded);
    }
    const auto uncertainty_base = std::min<std::uint64_t>(
        region.uncertainty_units, zone->hazard_budget_units - UINT64_C(1));
    const auto uncertainty = uncertainty_base + UINT64_C(1);
    auto &candidate = buffers.region_scratch[region_index];
    candidate = {
        .region_id = region.region_id,
        .zone_id = region.zone_id,
        .refinement_parent_id = region.refinement_parent_id,
        .refinement_level = region.refinement_level,
        .field_units = candidate_units,
        .uncertainty_units = uncertainty,
    };
    if (!checked_add(receipt.final_total_units, candidate_units,
                     receipt.final_total_units)) {
      return fail(EvolutionStatus::ArithmeticOverflow);
    }

    if (magnitude(candidate_units) >= region.event_trigger_magnitude) {
      if (event_count >= maximum_events) {
        return fail(EvolutionStatus::EventCapacityExceeded);
      }
      const auto *type = select_event_type(
          manifest, region.region_id, request.canonical_seed,
          request.universe_tick, preferred_forcing, candidate.zone_id);
      if (type == nullptr) {
        return fail(EvolutionStatus::MissingWeatherGrammar);
      }
      if (!make_event(manifest, *type, request, candidate,
                      event_base + event_count + UINT64_C(1),
                      buffers.event_scratch[event_count])) {
        return fail(EvolutionStatus::ArithmeticOverflow);
      }
      ++event_count;
      ++receipt.operations.events_emitted;
      receipt.operations.effects_emitted += type->effect_count;
      if (add_work(receipt, request, work_units,
                   static_cast<std::uint64_t>(1U + type->effect_count))) {
        return fail(EvolutionStatus::Cancelled);
      }
    }
  }
  if (front_index != page.fronts.size() ||
      boundary_index != page.boundaries.size()) {
    return fail(EvolutionStatus::FluxesNotStrictlyOrdered);
  }
  if (source_index != page.sources.size()) {
    return fail(EvolutionStatus::SourcesNotStrictlyOrdered);
  }
  if (front_total != 0)
    return fail(EvolutionStatus::FrontConservationFailure);

  // Input order is region-major for the linear region scan, so validate the
  // independent front identities through a bounded index permutation. A
  // global zero sum is insufficient: each stable front must be exactly one
  // signed endpoint pair with an exact zero sum.
  std::array<std::size_t, contract::kResidentFrontHardLimit> front_order{};
  std::iota(front_order.begin(), front_order.begin() + page.fronts.size(),
            std::size_t{0});
  std::sort(front_order.begin(), front_order.begin() + page.fronts.size(),
            [&](std::size_t left, std::size_t right) noexcept {
              const auto &left_front = page.fronts[left];
              const auto &right_front = page.fronts[right];
              return left_front.front_id < right_front.front_id ||
                     (left_front.front_id == right_front.front_id &&
                      left_front.region_id < right_front.region_id);
            });
  std::size_t ordered_index = 0;
  while (ordered_index < page.fronts.size()) {
    const auto front_id = page.fronts[front_order[ordered_index]].front_id;
    std::int64_t identity_total = 0;
    std::size_t endpoint_count = 0;
    std::uint64_t first_region_id = 0;
    while (ordered_index < page.fronts.size() &&
           page.fronts[front_order[ordered_index]].front_id == front_id) {
      const auto &endpoint = page.fronts[front_order[ordered_index++]];
      if (endpoint_count == 0)
        first_region_id = endpoint.region_id;
      if ((endpoint_count != 0 && endpoint.region_id == first_region_id) ||
          !checked_add(identity_total, endpoint.signed_flux_units,
                       identity_total)) {
        return fail(EvolutionStatus::FrontConservationFailure);
      }
      ++endpoint_count;
      ++receipt.operations.front_identity_entries_examined;
      if (add_work(receipt, request, work_units))
        return fail(EvolutionStatus::Cancelled);
    }
    if (endpoint_count != 2 || identity_total != 0)
      return fail(EvolutionStatus::FrontConservationFailure);
  }
  receipt.boundary_total_units = boundary_total;
  receipt.source_total_units = source_total;
  if (boundary_total != request.expected_boundary_flux_units) {
    return fail(EvolutionStatus::BoundaryResidualMismatch);
  }
  std::int64_t expected_final = receipt.initial_total_units;
  if (!checked_add(expected_final, receipt.seasonal_total_units,
                   expected_final) ||
      !checked_add(expected_final, boundary_total, expected_final) ||
      !checked_add(expected_final, source_total, expected_final)) {
    return fail(EvolutionStatus::ArithmeticOverflow);
  }
  if (expected_final != receipt.final_total_units) {
    return fail(EvolutionStatus::FrontConservationFailure);
  }

  const auto validation = contract::validate_weather_event_batch(
      manifest, request.context,
      std::span<const contract::WeatherEvent>(buffers.event_scratch.data(),
                                              event_count));
  receipt.event_status = validation.status;
  if (validation.status != contract::WeatherEventStatus::Valid) {
    return fail(EvolutionStatus::EventValidationFailed);
  }

  std::copy_n(buffers.region_scratch.begin(), page.regions.size(),
              buffers.published_regions.begin());
  std::copy_n(buffers.event_scratch.begin(), event_count,
              buffers.published_events.begin());
  receipt.status = EvolutionStatus::Ready;
  receipt.published_region_count = page.regions.size();
  receipt.published_event_count = event_count;
  receipt.output_digest = digest_output(
      buffers.published_regions.first(receipt.published_region_count),
      buffers.published_events.first(receipt.published_event_count));
  finalize_checkpoint(receipt);
  return receipt;
}

ClimateJobPlan
make_climate_job_plan(const contract::ClimateManifest &manifest,
                      const SparseClimatePage &page,
                      const ClimateJobRequest &request) noexcept {
  ClimateJobPlan plan{};
  if (request.job_id == 0 || request.submission_sequence == 0 ||
      request.input_digest == 0 || request.worker_count == 0 ||
      request.worker_count > kClimateEvolutionMaximumWorkers ||
      request.cancellation_poll_work_units == 0 ||
      request.candidate_count == 0 ||
      request.candidate_count > hpc::kMaximumCandidates) {
    return plan;
  }
  if (manifest.cpu_fallback_id == 0 ||
      request.scalar_fallback.id != hpc::ExecutorId::ScalarCpu ||
      request.scalar_fallback.generation == 0) {
    plan.status = ClimateJobStatus::MissingCpuFallback;
    return plan;
  }
  if (page.regions.empty() ||
      page.regions.size() > manifest.resident_budget.maximum_active_regions ||
      page.fronts.size() > manifest.resident_budget.maximum_active_fronts ||
      page.boundaries.size() >
          manifest.resident_budget.maximum_active_boundaries ||
      page.sources.size() > manifest.resident_budget.maximum_active_sources) {
    plan.status = ClimateJobStatus::CapacityExceeded;
    return plan;
  }
  std::uint64_t operations = static_cast<std::uint64_t>(page.regions.size());
  if (!checked_add_u64(operations, page.fronts.size(), operations) ||
      !checked_add_u64(operations, page.boundaries.size(), operations) ||
      !checked_add_u64(operations, page.sources.size(), operations) ||
      !checked_add_u64(operations,
                       static_cast<std::uint64_t>(
                           manifest.resident_budget.maximum_active_events) *
                           (UINT64_C(1) + contract::kMaximumEffectsPerEvent),
                       operations) ||
      operations > std::numeric_limits<std::uint32_t>::max()) {
    plan.status = ClimateJobStatus::ArithmeticOverflow;
    return plan;
  }
  std::uint64_t region_bytes = 0;
  std::uint64_t front_bytes = 0;
  std::uint64_t boundary_bytes = 0;
  std::uint64_t source_bytes = 0;
  std::uint64_t candidate_bytes = 0;
  std::uint64_t event_bytes = 0;
  if (!bytes_for<ActiveRegion>(page.regions.size(), region_bytes) ||
      !bytes_for<FrontFlux>(page.fronts.size(), front_bytes) ||
      !bytes_for<BoundaryFlux>(page.boundaries.size(), boundary_bytes) ||
      !bytes_for<WeatherSource>(page.sources.size(), source_bytes) ||
      !bytes_for<RegionCandidate>(page.regions.size(), candidate_bytes) ||
      !bytes_for<contract::WeatherEvent>(
          std::min<std::size_t>(page.regions.size(),
                                manifest.resident_budget.maximum_active_events),
          event_bytes)) {
    plan.status = ClimateJobStatus::ArithmeticOverflow;
    return plan;
  }
  std::uint64_t input_bytes = region_bytes;
  std::uint64_t output_bytes = candidate_bytes;
  if (!checked_add_u64(input_bytes, front_bytes, input_bytes) ||
      !checked_add_u64(input_bytes, boundary_bytes, input_bytes) ||
      !checked_add_u64(input_bytes, source_bytes, input_bytes) ||
      !checked_add_u64(output_bytes, event_bytes, output_bytes)) {
    plan.status = ClimateJobStatus::ArithmeticOverflow;
    return plan;
  }

  hpc::ResourceVector resources{};
  resources.set(hpc::ResourceKind::CpuSlots, request.worker_count);
  resources.set(hpc::ResourceKind::NativeThreads, request.worker_count);
  resources.set(hpc::ResourceKind::InputBytes, input_bytes);
  resources.set(hpc::ResourceKind::OutputBytes, output_bytes);
  resources.set(hpc::ResourceKind::ScratchBytes, output_bytes);
  resources.set(hpc::ResourceKind::ControlBytes, sizeof(EvolutionReceipt));
  Digest output_contract;
  output_contract.add(kClimateEvolutionContractVersion);
  output_contract.add(manifest.canonical_digest);
  output_contract.add(manifest.cpu_fallback_id);

  const auto work_units = static_cast<std::uint32_t>(operations);
  const auto maximum_batch = std::max<std::uint32_t>(
      UINT32_C(1),
      (work_units + request.worker_count - 1U) / request.worker_count);
  plan.descriptor = {
      .id = request.job_id,
      .workload = hpc::WorkloadKind::PhysicsCandidate,
      .service_class = hpc::ServiceClass::Simulation,
      .fair_lane = 0,
      .fair_weight = 1,
      .submission_sequence = request.submission_sequence,
      .deadline_tick = request.deadline_universe_tick,
      .expected_duration_ns = std::max<std::uint64_t>(UINT64_C(1), operations),
      .reproducibility_key = manifest.canonical_digest,
      .input_digest = request.input_digest,
      .output_contract_digest = output_contract.value(),
      .work_units = work_units,
      .maximum_batch_units = maximum_batch,
      .cancellation_poll_units =
          std::min(request.cancellation_poll_work_units, maximum_batch),
      .output_admission = hpc::OutputAdmission::ValidatedCanonicalCandidate,
      .resources = resources,
      .candidates = request.candidates,
      .candidate_count = request.candidate_count,
      .scalar_fallback = request.scalar_fallback,
  };
  plan.maximum_operation_count = operations;
  plan.status = ClimateJobStatus::Ready;
  return plan;
}

SpirvCandidateStatus
validate_spirv_climate_candidate(const contract::ClimateManifest &manifest,
                                 const SpirvClimateModuleMetadata &metadata,
                                 std::uint64_t expected_scalar_reference_digest,
                                 std::size_t active_region_count) noexcept {
  if (manifest.cpu_fallback_id == 0 || expected_scalar_reference_digest == 0) {
    return SpirvCandidateStatus::MissingCpuFallback;
  }
  if (metadata.interface_version != kClimateSpirvInterfaceVersion ||
      metadata.manifest_schema_version != manifest.schema_version ||
      metadata.scheduler_contract_version != hpc::kSchedulerContractVersion) {
    return SpirvCandidateStatus::UnsupportedContract;
  }
  if (!metadata.module_present || metadata.module_digest == 0 ||
      metadata.interface_digest == 0) {
    return SpirvCandidateStatus::MissingModule;
  }
  if (!metadata.portable_integer_kernel || !metadata.bounds_checked ||
      metadata.local_size_x == 0 || metadata.local_size_x > 256) {
    return SpirvCandidateStatus::CapabilityOnly;
  }
  if (active_region_count > manifest.resident_budget.maximum_active_regions ||
      active_region_count > metadata.maximum_regions) {
    return SpirvCandidateStatus::CapacityExceeded;
  }
  if (metadata.scalar_reference_digest != expected_scalar_reference_digest ||
      metadata.parity_evidence_digest == 0) {
    return SpirvCandidateStatus::MissingParity;
  }
  if (metadata.measurement_digest == 0 || metadata.compile_warmup_ns == 0 ||
      metadata.upload_sync_readback_p95_ns == 0 ||
      metadata.total_path_p95_ns == 0 || metadata.peak_device_bytes == 0 ||
      !metadata.device_loss_fallback_tested) {
    return SpirvCandidateStatus::MissingMeasurement;
  }
  return SpirvCandidateStatus::MetadataAdmissible;
}

} // namespace latticewake::physics::climate
