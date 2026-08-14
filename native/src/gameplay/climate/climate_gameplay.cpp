#include "gameplay/climate/climate_gameplay.hpp"

#include <limits>
#include <type_traits>

namespace latticewake::gameplay::climate {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(1469598103934665603);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

class LeWriter final {
public:
  explicit LeWriter(std::span<std::byte> bytes = {}) noexcept : bytes_(bytes) {}

  template <typename T> void integer(T value) noexcept {
    using Raw = decltype([] {
      if constexpr (std::is_enum_v<T>)
        return std::underlying_type_t<T>{};
      else
        return T{};
    }());
    const auto raw = static_cast<std::make_unsigned_t<Raw>>(value);
    for (std::size_t byte = 0; byte < sizeof(Raw); ++byte) {
      const auto value_byte = static_cast<std::uint8_t>(raw >> (byte * 8U));
      hash_ ^= value_byte;
      hash_ *= kFnvPrime;
      if (size_ < bytes_.size())
        bytes_[size_] = static_cast<std::byte>(value_byte);
      else if (!bytes_.empty())
        overflow_ = true;
      ++size_;
    }
  }

  void boolean(bool value) noexcept { integer(static_cast<std::uint8_t>(value)); }
  [[nodiscard]] std::size_t size() const noexcept { return size_; }
  [[nodiscard]] std::uint64_t digest() const noexcept { return hash_; }
  [[nodiscard]] bool overflowed() const noexcept { return overflow_; }

private:
  std::span<std::byte> bytes_{};
  std::size_t size_ = 0;
  std::uint64_t hash_ = kFnvOffset;
  bool overflow_ = false;
};

template <typename T, std::size_t N>
bool all_default_after(const std::array<T, N> &values, std::size_t used) noexcept {
  if (used > N)
    return false;
  for (std::size_t index = used; index < N; ++index) {
    if (!(values[index] == T{}))
      return false;
  }
  return true;
}

void write_context(LeWriter &writer,
                   const contract::ClimateApplicationContext &value) noexcept {
  writer.integer(value.universe_id);
  writer.integer(value.world_id);
  writer.integer(value.world_head);
  writer.integer(value.universe_law_head);
  writer.integer(value.celestial_solution_head);
  writer.integer(value.topology_head);
  writer.integer(value.material_head);
  writer.integer(value.field_head);
}

void write_weather_event(LeWriter &writer, const contract::WeatherEvent &value) noexcept {
  writer.integer(value.event_id);
  writer.integer(value.manifest_id);
  writer.integer(value.manifest_generation);
  writer.integer(value.manifest_digest);
  writer.integer(value.universe_id);
  writer.integer(value.world_id);
  writer.integer(value.world_head);
  writer.integer(value.law_head);
  writer.integer(value.topology_head);
  writer.integer(value.event_type_id);
  writer.integer(value.cause_forcing_id);
  writer.integer(value.season_id);
  writer.integer(value.zone_id);
  writer.integer(value.start_universe_tick);
  writer.integer(value.end_universe_tick);
  writer.integer(value.update_cadence_ticks);
  writer.integer(value.forecast.model_id);
  writer.integer(value.forecast.issued_universe_tick);
  writer.integer(value.forecast.earliest_start_tick);
  writer.integer(value.forecast.latest_start_tick);
  writer.integer(value.forecast.confidence_basis_points);
  writer.integer(static_cast<std::uint64_t>(value.effect_count));
  for (const auto &effect : value.effects) {
    writer.integer(effect.kind);
    writer.integer(effect.unit_id);
    writer.integer(effect.value);
  }
  writer.integer(value.manifest_schema_version);
}

void write_binding(LeWriter &writer,
                   const contract::TopologyZoneBinding &value) noexcept {
  writer.integer(value.target_kind);
  writer.integer(value.target_id);
  writer.integer(value.target_head);
  writer.integer(value.zone_id);
  writer.integer(value.safety_rule_id);
  writer.integer(value.safety_roles);
  writer.boolean(value.preserved_during_weather);
}

void write_zone_effect(LeWriter &writer, const ClimateZoneEffect &value) noexcept {
  writer.integer(value.zone_id);
  writer.integer(value.kind);
  writer.integer(value.unit_id);
  writer.integer(value.target_scope);
  writer.integer(value.target_id);
  writer.integer(value.value);
  writer.integer(value.source_event_id);
}

void write_state(LeWriter &writer, const ClimateGameplayState &state,
                 bool include_digest) noexcept {
  writer.integer(state.contract_version);
  writer.integer(state.universe_tick);
  write_context(writer, state.context);
  writer.integer(state.seed.domain);
  writer.integer(state.seed.seed);
  writer.integer(state.seed.proposal_output_digest);
  writer.integer(state.head.state_id);
  writer.integer(state.head.generation);
  writer.integer(state.head.manifest_digest);
  writer.integer(state.head.proposal_output_digest);
  writer.integer(include_digest ? state.head.canonical_digest : UINT64_C(0));
  writer.integer(static_cast<std::uint64_t>(state.event_count));
  for (std::size_t index = 0; index < state.event_count; ++index) {
    const auto &entry = state.events[index];
    write_weather_event(writer, entry.event);
    writer.integer(entry.event_digest);
    writer.integer(entry.phase);
  }
  writer.integer(static_cast<std::uint64_t>(state.safety_count));
  for (std::size_t index = 0; index < state.safety_count; ++index) {
    const auto &entry = state.safety[index];
    writer.integer(entry.event_id);
    writer.integer(entry.zone_id);
    writer.integer(entry.topology_head);
    write_binding(writer, entry.required_route);
    write_binding(writer, entry.shelter);
    write_binding(writer, entry.recovery_route);
  }
  writer.integer(static_cast<std::uint64_t>(state.zone_effect_count));
  for (std::size_t index = 0; index < state.zone_effect_count; ++index)
    write_zone_effect(writer, state.zone_effects[index]);
}

[[nodiscard]] std::uint64_t state_digest(const ClimateGameplayState &state) noexcept {
  LeWriter writer;
  write_state(writer, state, false);
  return writer.digest();
}

[[nodiscard]] bool weather_exact(const contract::WeatherEvent &left,
                                 const contract::WeatherEvent &right) noexcept {
  return left.event_id == right.event_id &&
         left.manifest_id == right.manifest_id &&
         left.manifest_generation == right.manifest_generation &&
         left.manifest_digest == right.manifest_digest &&
         left.universe_id == right.universe_id && left.world_id == right.world_id &&
         left.world_head == right.world_head && left.law_head == right.law_head &&
         left.topology_head == right.topology_head &&
         left.event_type_id == right.event_type_id &&
         left.cause_forcing_id == right.cause_forcing_id &&
         left.season_id == right.season_id && left.zone_id == right.zone_id &&
         left.start_universe_tick == right.start_universe_tick &&
         left.end_universe_tick == right.end_universe_tick &&
         left.update_cadence_ticks == right.update_cadence_ticks &&
         left.forecast == right.forecast && left.effect_count == right.effect_count &&
         left.effects == right.effects &&
         left.manifest_schema_version == right.manifest_schema_version;
}

[[nodiscard]] bool context_exact(const contract::ClimateApplicationContext &left,
                                 const contract::ClimateApplicationContext &right) noexcept {
  return left.universe_id == right.universe_id && left.world_id == right.world_id &&
         left.world_head == right.world_head &&
         left.universe_law_head == right.universe_law_head &&
         left.celestial_solution_head == right.celestial_solution_head &&
         left.topology_head == right.topology_head &&
         left.material_head == right.material_head && left.field_head == right.field_head;
}

[[nodiscard]] bool event_less(const contract::WeatherEvent &left,
                              const contract::WeatherEvent &right) noexcept {
  return left.start_universe_tick < right.start_universe_tick ||
         (left.start_universe_tick == right.start_universe_tick &&
          left.event_id < right.event_id);
}

[[nodiscard]] bool event_id_less(const contract::WeatherEvent &left,
                                 const contract::WeatherEvent &right) noexcept {
  return left.event_id < right.event_id;
}

[[nodiscard]] const contract::WeatherEventTypeDefinition *find_event_type(
    const contract::ClimateManifest &manifest, std::uint64_t type_id) noexcept {
  std::size_t first = 0;
  std::size_t last = manifest.event_type_count;
  while (first < last) {
    const auto middle = first + (last - first) / 2U;
    if (manifest.event_types[middle].event_type_id < type_id)
      first = middle + 1U;
    else
      last = middle;
  }
  return first < manifest.event_type_count &&
                 manifest.event_types[first].event_type_id == type_id
             ? &manifest.event_types[first]
             : nullptr;
}

[[nodiscard]] bool binding_has_role(const contract::TopologyZoneBinding *binding,
                                    std::uint64_t zone,
                                    std::uint64_t head,
                                    contract::TopologySafetyRole role,
                                    std::uint64_t rule_id) noexcept {
  return binding != nullptr && binding->zone_id == zone && binding->target_head == head &&
         binding->safety_rule_id == rule_id && binding->preserved_during_weather &&
         (binding->safety_roles & static_cast<std::uint8_t>(role)) != 0U;
}

[[nodiscard]] bool make_safety(const contract::ClimateManifest &manifest,
                               const contract::WeatherEvent &event,
                               ClimateTopologySafety &out) noexcept {
  const auto *type = find_event_type(manifest, event.event_type_id);
  if (type == nullptr)
    return false;
  const auto *required = contract::find_topology_zone_binding(
      manifest, type->required_route_target_kind, type->required_route_target_id);
  const auto *shelter = contract::find_topology_zone_binding(
      manifest, type->shelter_target_kind, type->shelter_target_id);
  const auto *recovery = contract::find_topology_zone_binding(
      manifest, type->recovery_route_target_kind, type->recovery_route_target_id);
  if (!binding_has_role(required, event.zone_id, event.topology_head,
                        contract::TopologySafetyRole::RequiredRoute,
                        type->required_route_rule_id) ||
      !binding_has_role(shelter, event.zone_id, event.topology_head,
                        contract::TopologySafetyRole::Shelter,
                        type->shelter_rule_id) ||
      !binding_has_role(recovery, event.zone_id, event.topology_head,
                        contract::TopologySafetyRole::RecoveryRoute,
                        type->recovery_route_rule_id)) {
    return false;
  }
  out = {.event_id = event.event_id,
         .zone_id = event.zone_id,
         .topology_head = event.topology_head,
         .required_route = *required,
         .shelter = *shelter,
         .recovery_route = *recovery};
  return true;
}

[[nodiscard]] bool effect_less(const ClimateZoneEffect &left,
                               const ClimateZoneEffect &right) noexcept {
  if (left.zone_id != right.zone_id)
    return left.zone_id < right.zone_id;
  if (left.kind != right.kind)
    return static_cast<std::uint8_t>(left.kind) < static_cast<std::uint8_t>(right.kind);
  if (left.target_scope != right.target_scope)
    return static_cast<std::uint8_t>(left.target_scope) <
           static_cast<std::uint8_t>(right.target_scope);
  if (left.target_id != right.target_id)
    return left.target_id < right.target_id;
  return left.unit_id < right.unit_id;
}

[[nodiscard]] bool effect_key_equal(const ClimateZoneEffect &left,
                                    const ClimateZoneEffect &right) noexcept {
  return left.zone_id == right.zone_id && left.kind == right.kind &&
         left.unit_id == right.unit_id && left.target_scope == right.target_scope &&
         left.target_id == right.target_id;
}

void insert_effect_sorted(std::array<ClimateZoneEffect,
                                    kMaximumClimateGameplayZoneEffects> &effects,
                          std::size_t &count, const ClimateZoneEffect &value) noexcept {
  std::size_t destination = count;
  while (destination > 0 && effect_less(value, effects[destination - 1U])) {
    effects[destination] = effects[destination - 1U];
    --destination;
  }
  effects[destination] = value;
  ++count;
}

// Iterative max-heap sort: no recursive frames, no hidden allocation, and
// O(N log N) comparisons for the sparse reference tables.
template <typename T, std::size_t N, typename Less>
void heap_sort(std::array<T, N> &values, std::size_t count,
               Less less) noexcept {
  const auto sift_down = [&values, &less](std::size_t root,
                                          std::size_t end) noexcept {
    while (root * 2U + 1U < end) {
      std::size_t child = root * 2U + 1U;
      if (child + 1U < end && less(values[child], values[child + 1U]))
        ++child;
      if (!less(values[root], values[child]))
        return;
      const auto held = values[root];
      values[root] = values[child];
      values[child] = held;
      root = child;
    }
  };
  for (std::size_t root = count / 2U; root > 0; --root)
    sift_down(root - 1U, count);
  for (std::size_t end = count; end > 1U; --end) {
    const auto held = values[0];
    values[0] = values[end - 1U];
    values[end - 1U] = held;
    sift_down(0, end - 1U);
  }
}

[[nodiscard]] bool state_shape_valid(const ClimateGameplayState &state) noexcept {
  if (state.contract_version != kClimateGameplayContractVersion ||
      state.event_count > state.events.size() || state.safety_count > state.safety.size() ||
      state.zone_effect_count > state.zone_effects.size() ||
      !all_default_after(state.events, state.event_count) ||
      !all_default_after(state.safety, state.safety_count) ||
      !all_default_after(state.zone_effects, state.zone_effect_count))
    return false;
  for (std::size_t index = 1; index < state.event_count; ++index) {
    if (!event_less(state.events[index - 1U].event, state.events[index].event))
      return false;
  }
  for (std::size_t index = 0; index < state.event_count; ++index) {
    const auto expected = state.events[index].event.start_universe_tick <= state.universe_tick
                              ? ClimateEventPhase::Active
                              : ClimateEventPhase::Scheduled;
    if (state.events[index].phase != expected)
      return false;
  }
  for (std::size_t index = 1; index < state.zone_effect_count; ++index) {
    if (!effect_less(state.zone_effects[index - 1U], state.zone_effects[index]))
      return false;
  }
  return state.head.canonical_digest != 0 &&
         state.head.canonical_digest == state_digest(state);
}

[[nodiscard]] bool same_manifest(const ClimateGameplayState &state,
                                 const contract::ClimateManifest &manifest) noexcept {
  return state.context.universe_id == manifest.universe_id &&
         state.context.world_id == manifest.world_id &&
         state.context.world_head == manifest.world_head &&
         state.context.universe_law_head == manifest.universe_law_head &&
         state.context.celestial_solution_head == manifest.celestial_solution_head &&
         state.context.topology_head == manifest.topology_head &&
         state.context.material_head == manifest.material_head &&
         state.context.field_head == manifest.field_head &&
         state.head.manifest_digest == manifest.canonical_digest;
}

[[nodiscard]] bool validate_prior_event(const contract::ClimateManifest &manifest,
                                        const ClimateGameplayEvent &entry,
                                        const contract::ClimateApplicationContext &context,
                                        contract::WeatherEventStatus &status) noexcept {
  status = contract::validate_weather_event(manifest, context, entry.event);
  return status == contract::WeatherEventStatus::Valid && entry.event_digest != 0 &&
         entry.event_digest == contract::compute_weather_event_digest(entry.event);
}

[[nodiscard]] std::uint64_t request_digest(const ClimateGameplayRequest &request) noexcept {
  LeWriter writer;
  writer.integer(request.state_id);
  writer.integer(request.generation);
  write_context(writer, request.context);
  writer.integer(request.proposal.evolution_contract_version);
  writer.integer(request.proposal.manifest_digest);
  writer.integer(request.proposal.input_digest);
  writer.integer(request.proposal.output_digest);
  writer.integer(request.proposal.universe_tick);
  writer.integer(request.proposal.deterministic_seed);
  writer.boolean(request.proposal.scalar_cpu_fallback_complete);
  writer.integer(request.cancel_after_examined_events);
  writer.integer(static_cast<std::uint64_t>(request.proposal.emitted_events.size()));
  for (const auto &event : request.proposal.emitted_events)
    write_weather_event(writer, event);
  return writer.digest();
}

} // namespace

bool operator==(const ClimateGameplayEvent &left,
                const ClimateGameplayEvent &right) noexcept {
  return weather_exact(left.event, right.event) &&
         left.event_digest == right.event_digest && left.phase == right.phase;
}

ClimateGameplayReceipt reduce_climate_gameplay(
    const contract::ClimateManifest &manifest,
    const ClimateGameplayRequest &request, ClimateGameplayState &state,
    ClimateGameplayWorkspace &workspace) noexcept {
  state = {};
  ClimateGameplayReceipt receipt{};
  receipt.input_digest = request_digest(request);
  const auto fail = [&state, &receipt](ClimateGameplayStatus status) noexcept {
    state = {};
    receipt.status = status;
  };
  if (manifest.schema_version != contract::kClimateManifestSchemaVersionV2) {
    fail(ClimateGameplayStatus::UnsupportedManifest);
    return receipt;
  }
  if (contract::validate_climate_context(manifest, request.context) !=
      contract::ContextStatus::Valid) {
    fail(ClimateGameplayStatus::InvalidContext);
    return receipt;
  }
  if (request.state_id == 0 || request.generation == 0 ||
      request.proposal.output_digest == 0 || request.proposal.deterministic_seed == 0) {
    fail(ClimateGameplayStatus::MissingIdentity);
    return receipt;
  }
  if (request.proposal.evolution_contract_version !=
          evolution::kClimateEvolutionContractVersion ||
      !request.proposal.scalar_cpu_fallback_complete) {
    fail(ClimateGameplayStatus::ProposalNotCpuAuthoritative);
    return receipt;
  }
  if (request.proposal.manifest_digest != manifest.canonical_digest) {
    fail(ClimateGameplayStatus::ProposalHeadMismatch);
    return receipt;
  }
  if (request.proposal.universe_tick == std::numeric_limits<std::uint64_t>::max()) {
    fail(ClimateGameplayStatus::ProposalTickMismatch);
    return receipt;
  }
  if (request.proposal.emitted_events.size() > kMaximumClimateGameplayEvents ||
      request.proposal.emitted_events.size() >
          manifest.resident_budget.maximum_active_events) {
    fail(ClimateGameplayStatus::CapacityExceeded);
    return receipt;
  }

  std::size_t proposal_index = 0;
  for (std::size_t event_index = 0;
       event_index < request.proposal.emitted_events.size(); ++event_index) {
    const auto &event = request.proposal.emitted_events[event_index];
    if (receipt.examined_previous_events + receipt.examined_proposal_events >=
        request.cancel_after_examined_events) {
      fail(ClimateGameplayStatus::Cancelled);
      return receipt;
    }
    ++receipt.examined_proposal_events;
    if (proposal_index != 0 &&
        !event_id_less(request.proposal.emitted_events[proposal_index - 1U], event)) {
      fail(event.event_id == request.proposal.emitted_events[proposal_index - 1U].event_id
               ? ClimateGameplayStatus::DuplicateEvent
               : ClimateGameplayStatus::EventsNotStrictlyOrdered);
      return receipt;
    }
    receipt.weather_status =
        contract::validate_weather_event(manifest, request.context, event);
    if (receipt.weather_status != contract::WeatherEventStatus::Valid) {
      fail(ClimateGameplayStatus::InvalidWeatherEvent);
      return receipt;
    }
    ++proposal_index;
  }

  const ClimateGameplayState *previous = request.previous;
  if (previous != nullptr) {
    if (!state_shape_valid(*previous) || !same_manifest(*previous, manifest) ||
        previous->head.state_id != request.state_id ||
        previous->head.generation >= request.generation) {
      fail(ClimateGameplayStatus::StalePreviousHead);
    return receipt;
    }
  }

  state.contract_version = kClimateGameplayContractVersion;
  state.universe_tick = request.proposal.universe_tick;
  state.context = request.context;
  state.seed = {.domain = kClimateGameplaySeedDomain,
                .seed = request.proposal.deterministic_seed,
                .proposal_output_digest = request.proposal.output_digest};
  state.head = {.state_id = request.state_id,
                .generation = request.generation,
                .manifest_digest = manifest.canonical_digest,
                .proposal_output_digest = request.proposal.output_digest};

  // Build a compact identity index before sorting timeline order. This avoids
  // a cross-set R*E duplicate scan while leaving full events immutable.
  auto &identity = workspace.identity_index;
  std::size_t identity_count = 0;
  const auto event_for_reference =
      [&previous, &request](const ClimateGameplayTimelineReference &reference)
      -> const contract::WeatherEvent & {
    return reference.proposal_event
               ? request.proposal.emitted_events[reference.index]
               : previous->events[reference.index].event;
  };
  if (previous != nullptr) {
    for (std::size_t index = 0; index < previous->event_count; ++index) {
      if (receipt.examined_previous_events + receipt.examined_proposal_events >=
          request.cancel_after_examined_events) {
        fail(ClimateGameplayStatus::Cancelled);
        return receipt;
      }
      ++receipt.examined_previous_events;
      if (!validate_prior_event(manifest, previous->events[index], request.context,
                                receipt.weather_status)) {
        fail(ClimateGameplayStatus::InvalidPreviousState);
        return receipt;
      }
      if (previous->events[index].event.end_universe_tick <= state.universe_tick) {
        ++receipt.expired_events;
        continue;
      }
      if (identity_count == identity.size()) {
        fail(ClimateGameplayStatus::CandidateCapacityExceeded);
        return receipt;
      }
      identity[identity_count++] = {
          .index = static_cast<std::uint16_t>(index), .proposal_event = false};
    }
  }
  for (std::size_t event_index = 0;
       event_index < request.proposal.emitted_events.size(); ++event_index) {
    const auto &event = request.proposal.emitted_events[event_index];
    if (event.end_universe_tick <= state.universe_tick) {
      ++receipt.expired_events;
      continue;
    }
    if (identity_count == identity.size()) {
      fail(ClimateGameplayStatus::CandidateCapacityExceeded);
      return receipt;
    }
    identity[identity_count++] = {
        .index = static_cast<std::uint16_t>(event_index), .proposal_event = true};
  }
  receipt.identity_entries_indexed = identity_count;
  heap_sort(identity, identity_count,
            [&event_for_reference, &receipt](
                const ClimateGameplayTimelineReference &left,
                const ClimateGameplayTimelineReference &right) noexcept {
              ++receipt.identity_sort_comparisons;
              const auto &left_event = event_for_reference(left);
              const auto &right_event = event_for_reference(right);
              if (left_event.event_id != right_event.event_id)
                return left_event.event_id < right_event.event_id;
              if (left.proposal_event != right.proposal_event)
                return !left.proposal_event;
              return left.index < right.index;
            });
  auto &merged = workspace.timeline;
  std::size_t merged_count = 0;
  for (std::size_t first = 0; first < identity_count;) {
    const auto &representative = event_for_reference(identity[first]);
    std::size_t after = first + 1U;
    while (after < identity_count &&
           event_for_reference(identity[after]).event_id == representative.event_id) {
      if (!weather_exact(representative, event_for_reference(identity[after]))) {
        fail(ClimateGameplayStatus::DuplicateEvent);
        return receipt;
      }
      ++after;
    }
    if (merged_count == merged.size()) {
      fail(ClimateGameplayStatus::CandidateCapacityExceeded);
      return receipt;
    }
    merged[merged_count++] = identity[first];
    first = after;
  }

  // Timeline is separately ordered by lifecycle start and ID.
  heap_sort(merged, merged_count,
            [&event_for_reference, &receipt](
                const ClimateGameplayTimelineReference &left,
                const ClimateGameplayTimelineReference &right) noexcept {
              ++receipt.timeline_sort_comparisons;
              return event_less(event_for_reference(left),
                                event_for_reference(right));
            });

  for (std::size_t index = 0; index < merged_count; ++index) {
    const auto &event = event_for_reference(merged[index]);
    const auto phase = event.start_universe_tick <= state.universe_tick
                           ? ClimateEventPhase::Active
                           : ClimateEventPhase::Scheduled;
    state.events[state.event_count++] = {
        .event = event,
        .event_digest = contract::compute_weather_event_digest(event),
        .phase = phase};
    if (phase == ClimateEventPhase::Active) {
      ++receipt.active_events;
      ClimateTopologySafety safety{};
      if (!make_safety(manifest, event, safety)) {
        fail(ClimateGameplayStatus::InvalidTopologySafety);
        return receipt;
      }
      state.safety[state.safety_count++] = safety;
      ++receipt.safety_entries;
      const auto *type = find_event_type(manifest, event.event_type_id);
      if (type == nullptr) {
        fail(ClimateGameplayStatus::InvalidWeatherEvent);
        return receipt;
      }
      for (std::size_t effect_index = 0; effect_index < event.effect_count;
           ++effect_index) {
        const auto &definition = type->effects[effect_index];
        const auto &value = event.effects[effect_index];
        if (value.unit_id != definition.unit_id ||
            value.unit_id == static_cast<std::uint64_t>(contract::EffectUnit{})) {
          fail(ClimateGameplayStatus::UnknownUnit);
          return receipt;
        }
        ClimateZoneEffect effect{.zone_id = event.zone_id,
                                  .kind = value.kind,
                                  .unit_id = value.unit_id,
                                  .target_scope = definition.target_scope,
                                  .target_id = definition.target_id,
                                  .value = 0,
                                  .source_event_id = event.event_id};
        std::int64_t combined = 0;
        const auto combination = contract::combine_effect_value(
            manifest.schema_version, definition, 0, value.value, combined);
        if (combination == contract::EffectCombinationStatus::ArithmeticOverflow) {
          fail(ClimateGameplayStatus::ArithmeticOverflow);
          return receipt;
        }
        if (combination != contract::EffectCombinationStatus::Combined) {
          fail(ClimateGameplayStatus::UnknownUnit);
          return receipt;
        }
        effect.value = combined;
        bool overlap = false;
        for (std::size_t effect_slot = 0; effect_slot < state.zone_effect_count;
             ++effect_slot) {
          if (effect_key_equal(state.zone_effects[effect_slot], effect)) {
            overlap = true;
            break;
          }
        }
        if (overlap) {
          ++receipt.overlap_events_skipped;
          continue;
        }
        if (state.zone_effect_count == state.zone_effects.size()) {
          fail(ClimateGameplayStatus::CandidateCapacityExceeded);
          return receipt;
        }
        insert_effect_sorted(state.zone_effects, state.zone_effect_count, effect);
      }
    } else {
      ++receipt.scheduled_events;
    }
  }
  receipt.retained_events = state.event_count;
  receipt.zone_effects = state.zone_effect_count;
  state.head.canonical_digest = state_digest(state);
  receipt.output_digest = state.head.canonical_digest;
  receipt.status = ClimateGameplayStatus::Ready;
  return receipt;
}

const ClimateZoneEffect *find_zone_effect(
    const ClimateGameplayState &state, std::uint64_t zone_id,
    contract::WeatherEffectKind kind, contract::EffectTargetScope target_scope,
    std::uint64_t target_id, std::uint64_t unit_id) noexcept {
  ClimateZoneEffect key{.zone_id = zone_id,
                        .kind = kind,
                        .unit_id = unit_id,
                        .target_scope = target_scope,
                        .target_id = target_id};
  std::size_t first = 0;
  std::size_t last = state.zone_effect_count;
  while (first < last) {
    const auto middle = first + (last - first) / 2U;
    if (effect_less(state.zone_effects[middle], key))
      first = middle + 1U;
    else
      last = middle;
  }
  return first < state.zone_effect_count &&
                 effect_key_equal(state.zone_effects[first], key)
             ? &state.zone_effects[first]
             : nullptr;
}

ClimateObservation observe_climate_gameplay(
    const ClimateGameplayState &state, const ClimateObserverRequest &request) noexcept {
  ClimateObservation observation{.universe_tick = state.universe_tick,
                                 .zone_id = request.zone_id};
  if (!state_shape_valid(state) || request.observer_id == 0 || request.zone_id == 0)
    return observation;
  for (std::size_t index = 0; index < state.event_count; ++index) {
    const auto &entry = state.events[index];
    if (entry.event.zone_id != request.zone_id)
      continue;
    if (entry.phase == ClimateEventPhase::Active)
      observation.active_event_ids[observation.active_event_count++] = entry.event.event_id;
    else
      observation.scheduled_event_ids[observation.scheduled_event_count++] = entry.event.event_id;
  }
  for (std::size_t index = 0; index < state.zone_effect_count; ++index) {
    if (state.zone_effects[index].zone_id == request.zone_id)
      observation.effects[observation.effect_count++] = state.zone_effects[index];
  }
  return observation;
}

ClimateGameplayEncodingReceipt encode_climate_gameplay_le(
    const ClimateGameplayState &state, std::span<std::byte> destination) noexcept {
  if (!state_shape_valid(state))
    return {.status = ClimateGameplayEncodingStatus::InvalidState};
  LeWriter writer(destination);
  write_state(writer, state, true);
  return {.status = writer.overflowed() ? ClimateGameplayEncodingStatus::InsufficientBuffer
                                        : ClimateGameplayEncodingStatus::Encoded,
          .size = writer.size()};
}

bool climate_gameplay_states_exactly_equal(
    const ClimateGameplayState &left, const ClimateGameplayState &right) noexcept {
  return left.contract_version == right.contract_version &&
         left.universe_tick == right.universe_tick && context_exact(left.context, right.context) &&
         left.seed == right.seed && left.head == right.head &&
         left.event_count == right.event_count && left.events == right.events &&
         left.safety_count == right.safety_count && left.safety == right.safety &&
         left.zone_effect_count == right.zone_effect_count &&
         left.zone_effects == right.zone_effects;
}

} // namespace latticewake::gameplay::climate
