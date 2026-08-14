#include "sim/progression/d5_consequence_state.hpp"

namespace latticewake::sim::progression {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kConsequenceDomain = UINT64_C(0x4435434f4e535131); // D5CONSQ1

class Writer final {
public:
  void u8(std::uint8_t value) noexcept { value_ = (value_ ^ value) * kFnvPrime; }
  void u16(std::uint16_t value) noexcept {
    u8(static_cast<std::uint8_t>(value));
    u8(static_cast<std::uint8_t>(value >> 8U));
  }
  void u32(std::uint32_t value) noexcept {
    for (unsigned shift = 0; shift < 32U; shift += 8U)
      u8(static_cast<std::uint8_t>(value >> shift));
  }
  void u64(std::uint64_t value) noexcept {
    for (unsigned shift = 0; shift < 64U; shift += 8U)
      u8(static_cast<std::uint8_t>(value >> shift));
  }
  void boolean(bool value) noexcept { u8(value ? 1U : 0U); }
  [[nodiscard]] std::uint64_t finish() const noexcept { return value_; }
private:
  std::uint64_t value_ = kFnvOffset;
};

[[nodiscard]] bool nonzero(const actors::StableActorIdentity &identity) noexcept {
  return identity.universe_generation != 0U && identity.spawn_serial != 0U;
}

void identity(Writer &writer, const actors::StableActorIdentity &value) noexcept {
  writer.u64(value.universe_generation);
  writer.u64(value.spawn_serial);
}

void event(Writer &writer, const physics::CausalEvent &value) noexcept {
  writer.u64(value.id);
  writer.u64(value.predecessor_id);
  writer.u64(value.node_id);
  writer.u64(value.observation_tick);
}

[[nodiscard]] bool valid_admission(const D5ContinuityState &continuity,
                                   const D5ConsequenceAdmission &admission) noexcept {
  return admission.version == kD5ConsequenceAdmissionVersion &&
         admission.target_dimension == kD5ConsequenceDimension &&
         admission.continuity_digest != 0U &&
         admission.continuity_digest == continuity.continuity_digest &&
         admission.admitted_overlay_digest != 0U &&
         admission.parent_d4_anchor_digest != 0U &&
         admission.parent_d4_anchor_digest == continuity.d4_anchor_digest &&
         admission.canonical_head != 0U;
}

[[nodiscard]] D5ConsequenceStatus source_status(
    const checkpoint::CanonicalBaseState &anchor,
    const D4CompletionAttestation &completion,
    const D5ContinuityState &continuity,
    const D5ConsequenceAdmission &admission) noexcept {
  if (validate_d5_continuity_state(anchor, completion, continuity) !=
      D5ContinuityStatus::Derived)
    return D5ConsequenceStatus::InvalidContinuity;
  if (continuity.d4_anchor_digest != anchor.state_digest ||
      continuity.d4_canonical_hash != anchor.canonical_hash)
    return D5ConsequenceStatus::InvalidAnchor;
  return valid_admission(continuity, admission)
             ? D5ConsequenceStatus::Derived
             : D5ConsequenceStatus::InvalidAdmission;
}

[[nodiscard]] bool populate_unresolved(const D5ContinuityState &continuity,
                                       const D5ConsequenceAdmission &admission,
                                       D5ConsequenceState &output) noexcept {
  D5ConsequenceState candidate{};
  candidate.continuity_digest = continuity.continuity_digest;
  candidate.admitted_overlay_digest = admission.admitted_overlay_digest;
  candidate.parent_d4_anchor_digest = continuity.d4_anchor_digest;
  candidate.canonical_head = admission.canonical_head;
  for (std::size_t slot = 0; slot < continuity.roster.slots.size(); ++slot) {
    const auto &source = continuity.roster.slots[slot];
    if (!source.occupied)
      continue;
    if (candidate.roster_count >= candidate.roster.size())
      return false;
    candidate.roster[candidate.roster_count++] = {
        .identity = source.actor.identity,
        .inherited_condition = continuity.actor_conditions[slot],
    };
  }
  for (std::size_t index = 0; index < continuity.faction_count; ++index) {
    if (candidate.faction_count >= candidate.factions.size())
      return false;
    const auto &source = continuity.factions[index];
    candidate.factions[candidate.faction_count++] = {
        .content_id = source.content_id,
        .source_content_head = source.source_content_head,
    };
  }
  const auto retained = continuity.causal.count < candidate.scars.size()
                            ? continuity.causal.count
                            : candidate.scars.size();
  const auto first = continuity.causal.count - retained;
  for (std::size_t index = first; index < continuity.causal.count; ++index) {
    candidate.scars[candidate.scar_count++].predecessor =
        continuity.causal.events[index];
  }
  // Two different outcomes must remain legal and recoverable.  A malformed
  // predecessor never gains a synthetic one-choice aftermath.
  if (candidate.roster_count < 2U || candidate.faction_count < 2U ||
      candidate.scar_count == 0U)
    return false;
  candidate.state_digest = compute_d5_consequence_state_digest(candidate);
  output = candidate;
  return candidate.state_digest != 0U;
}

[[nodiscard]] bool valid_choice(D5AftermathChoice choice) noexcept {
  return choice == D5AftermathChoice::BindWitness ||
         choice == D5AftermathChoice::SealWake;
}

[[nodiscard]] bool valid_roster_entry(const D5ConsequenceRosterEntry &entry) noexcept {
  return nonzero(entry.identity) &&
         (entry.inherited_condition == D5ContinuityActorCondition::Active ||
          entry.inherited_condition == D5ContinuityActorCondition::Defeated) &&
         (entry.aftermath == D5RosterAftermath::Unresolved ||
          entry.aftermath == D5RosterAftermath::WitnessBound ||
          entry.aftermath == D5RosterAftermath::WakeSealed);
}

[[nodiscard]] bool has_distinct_identities(const D5ConsequenceState &state) noexcept {
  for (std::size_t index = 0; index < state.roster_count; ++index)
    for (std::size_t previous = 0; previous < index; ++previous)
      if (state.roster[index].identity == state.roster[previous].identity)
        return false;
  return true;
}

[[nodiscard]] bool valid_shape(const D5ConsequenceState &state) noexcept {
  if (state.version != kD5ConsequenceStateVersion ||
      state.dimension != kD5ConsequenceDimension ||
      state.continuity_digest == 0U || state.admitted_overlay_digest == 0U ||
      state.parent_d4_anchor_digest == 0U || state.canonical_head == 0U ||
      state.roster_count < 2U || state.roster_count > state.roster.size() ||
      state.faction_count < 2U || state.faction_count > state.factions.size() ||
      state.scar_count == 0U || state.scar_count > state.scars.size() ||
      state.state_digest == 0U ||
      state.state_digest != compute_d5_consequence_state_digest(state))
    return false;
  if (state.choice == D5AftermathChoice::Unresolved) {
    if (state.route_condition != D5RouteCondition::LockedPendingAftermath ||
        state.recovery_route_available)
      return false;
  } else if (!valid_choice(state.choice) || !state.recovery_route_available ||
             (state.choice == D5AftermathChoice::BindWitness &&
              state.route_condition != D5RouteCondition::ConcordRouteAvailable) ||
             (state.choice == D5AftermathChoice::SealWake &&
              state.route_condition != D5RouteCondition::VeilRouteAvailable)) {
    return false;
  }
  for (std::size_t index = 0; index < state.roster.size(); ++index) {
    if (index < state.roster_count) {
      if (!valid_roster_entry(state.roster[index])) return false;
    } else if (state.roster[index] != D5ConsequenceRosterEntry{}) return false;
  }
  if (!has_distinct_identities(state)) return false;
  for (std::size_t index = 0; index < state.factions.size(); ++index) {
    const auto &faction = state.factions[index];
    if (index < state.faction_count) {
      if (faction.content_id == 0U || faction.source_content_head == 0U ||
          (faction.aftermath != D5FactionAftermath::Unresolved &&
           faction.aftermath != D5FactionAftermath::Concord &&
           faction.aftermath != D5FactionAftermath::Censure)) return false;
      for (std::size_t previous = 0; previous < index; ++previous)
        if (state.factions[previous].content_id == faction.content_id) return false;
    } else if (faction != D5ConsequenceFactionDelta{}) return false;
  }
  for (std::size_t index = 0; index < state.scars.size(); ++index) {
    const auto &scar = state.scars[index];
    if (index < state.scar_count) {
      if (scar.predecessor.id == 0U || scar.predecessor.node_id == 0U ||
          scar.predecessor.observation_tick == UINT64_MAX ||
          scar.predecessor.predecessor_id >= scar.predecessor.id ||
          (scar.aftermath != D5WorldScarAftermath::Unresolved &&
           scar.aftermath != D5WorldScarAftermath::ConcordMarker &&
           scar.aftermath != D5WorldScarAftermath::SealMarker)) return false;
    } else if (scar != D5CausalScar{}) return false;
  }
  return true;
}

[[nodiscard]] bool matches_derived(const D5ConsequenceState &state,
                                   const D5ConsequenceState &derived) noexcept {
  if (state.version != derived.version || state.dimension != derived.dimension ||
      state.continuity_digest != derived.continuity_digest ||
      state.admitted_overlay_digest != derived.admitted_overlay_digest ||
      state.parent_d4_anchor_digest != derived.parent_d4_anchor_digest ||
      state.canonical_head != derived.canonical_head ||
      state.roster_count != derived.roster_count ||
      state.faction_count != derived.faction_count || state.scar_count != derived.scar_count)
    return false;
  for (std::size_t index = 0; index < state.roster_count; ++index) {
    if (state.roster[index].identity != derived.roster[index].identity ||
        state.roster[index].inherited_condition != derived.roster[index].inherited_condition)
      return false;
  }
  for (std::size_t index = 0; index < state.faction_count; ++index) {
    if (state.factions[index].content_id != derived.factions[index].content_id ||
        state.factions[index].source_content_head != derived.factions[index].source_content_head)
      return false;
  }
  for (std::size_t index = 0; index < state.scar_count; ++index)
    if (state.scars[index].predecessor != derived.scars[index].predecessor) return false;
  return true;
}

[[nodiscard]] bool matches_choice(const D5ConsequenceState &state,
                                  const D5ConsequenceState &derived) noexcept {
  if (!matches_derived(state, derived)) return false;
  if (state.choice == D5AftermathChoice::Unresolved)
    return state == derived;
  D5AftermathSelection selection{
      .choice = state.choice,
      .target_dimension = state.dimension,
      .expected_continuity_digest = state.continuity_digest,
      .expected_admitted_overlay_digest = state.admitted_overlay_digest,
      .expected_parent_d4_anchor_digest = state.parent_d4_anchor_digest,
      .expected_canonical_head = state.canonical_head,
  };
  D5ConsequenceState expected{};
  return choose_d5_aftermath(derived, selection, expected) ==
             D5ConsequenceStatus::Selected &&
         state == expected;
}

} // namespace

std::uint64_t compute_d5_consequence_state_digest(
    const D5ConsequenceState &state) noexcept {
  Writer writer;
  writer.u64(kConsequenceDomain);
  writer.u32(state.version); writer.u8(state.dimension);
  writer.u64(state.continuity_digest); writer.u64(state.admitted_overlay_digest);
  writer.u64(state.parent_d4_anchor_digest); writer.u64(state.canonical_head);
  writer.u8(static_cast<std::uint8_t>(state.choice));
  writer.u8(static_cast<std::uint8_t>(state.route_condition));
  writer.boolean(state.recovery_route_available);
  writer.u64(state.roster_count);
  for (const auto &entry : state.roster) {
    identity(writer, entry.identity);
    writer.u8(static_cast<std::uint8_t>(entry.inherited_condition));
    writer.u8(static_cast<std::uint8_t>(entry.aftermath));
  }
  writer.u64(state.faction_count);
  for (const auto &faction : state.factions) {
    writer.u64(faction.content_id); writer.u64(faction.source_content_head);
    writer.u8(static_cast<std::uint8_t>(faction.aftermath));
    writer.u16(static_cast<std::uint16_t>(faction.stewardship_delta));
  }
  writer.u64(state.scar_count);
  for (const auto &scar : state.scars) {
    event(writer, scar.predecessor);
    writer.u8(static_cast<std::uint8_t>(scar.aftermath));
  }
  return writer.finish();
}

D5ConsequenceStatus validate_d5_consequence_state(
    const checkpoint::CanonicalBaseState &anchor,
    const D4CompletionAttestation &completion,
    const D5ContinuityState &continuity,
    const D5ConsequenceAdmission &admission,
    const D5ConsequenceState &state) noexcept {
  const auto source = source_status(anchor, completion, continuity, admission);
  if (source != D5ConsequenceStatus::Derived) return source;
  if (!valid_shape(state)) return D5ConsequenceStatus::InvalidState;
  D5ConsequenceState derived{};
  if (!populate_unresolved(continuity, admission, derived))
    return D5ConsequenceStatus::InvalidContinuity;
  return matches_choice(state, derived) ? D5ConsequenceStatus::Derived
                                        : D5ConsequenceStatus::InvalidState;
}

D5ConsequenceStatus derive_d5_consequence_state(
    const checkpoint::CanonicalBaseState &anchor,
    const D4CompletionAttestation &completion,
    const D5ContinuityState &continuity,
    const D5ConsequenceAdmission &admission,
    D5ConsequenceState &output) noexcept {
  const auto source = source_status(anchor, completion, continuity, admission);
  if (source != D5ConsequenceStatus::Derived) return source;
  D5ConsequenceState candidate{};
  if (!populate_unresolved(continuity, admission, candidate) ||
      !valid_shape(candidate)) return D5ConsequenceStatus::InvalidContinuity;
  output = candidate;
  return D5ConsequenceStatus::Derived;
}

D5ConsequenceStatus choose_d5_aftermath(
    const D5ConsequenceState &current,
    const D5AftermathSelection &selection,
    D5ConsequenceState &output) noexcept {
  if (!valid_shape(current)) return D5ConsequenceStatus::InvalidState;
  if (selection.expected_canonical_head != current.canonical_head)
    return D5ConsequenceStatus::StaleHead;
  if (selection.target_dimension != current.dimension ||
      selection.expected_continuity_digest != current.continuity_digest ||
      selection.expected_admitted_overlay_digest != current.admitted_overlay_digest ||
      selection.expected_parent_d4_anchor_digest != current.parent_d4_anchor_digest)
    return D5ConsequenceStatus::InvalidAdmission;
  if (current.choice != D5AftermathChoice::Unresolved)
    return D5ConsequenceStatus::DuplicateChoice;
  if (selection.choice == D5AftermathChoice::Unresolved)
    return D5ConsequenceStatus::MissingChoice;
  if (!valid_choice(selection.choice)) return D5ConsequenceStatus::UnknownChoice;
  D5ConsequenceState candidate = current;
  candidate.choice = selection.choice;
  candidate.recovery_route_available = true;
  if (selection.choice == D5AftermathChoice::BindWitness) {
    candidate.route_condition = D5RouteCondition::ConcordRouteAvailable;
    candidate.roster[0].aftermath = D5RosterAftermath::WitnessBound;
    candidate.factions[0].aftermath = D5FactionAftermath::Concord;
    candidate.factions[0].stewardship_delta = 1;
    candidate.scars[candidate.scar_count - 1U].aftermath =
        D5WorldScarAftermath::ConcordMarker;
  } else {
    candidate.route_condition = D5RouteCondition::VeilRouteAvailable;
    candidate.roster[candidate.roster_count - 1U].aftermath =
        D5RosterAftermath::WakeSealed;
    candidate.factions[candidate.faction_count - 1U].aftermath =
        D5FactionAftermath::Censure;
    candidate.factions[candidate.faction_count - 1U].stewardship_delta = -1;
    candidate.scars[candidate.scar_count - 1U].aftermath =
        D5WorldScarAftermath::SealMarker;
  }
  candidate.state_digest = compute_d5_consequence_state_digest(candidate);
  if (!valid_shape(candidate)) return D5ConsequenceStatus::InvalidState;
  output = candidate;
  return D5ConsequenceStatus::Selected;
}

D5ConsequenceStatus import_d5_consequence_state(
    const checkpoint::CanonicalBaseState &anchor,
    const D4CompletionAttestation &completion,
    const D5ContinuityState &continuity,
    const D5ConsequenceAdmission &admission,
    const D5ConsequenceState &image,
    D5ConsequenceState &output) noexcept {
  const auto status = validate_d5_consequence_state(anchor, completion, continuity,
                                                    admission, image);
  if (status != D5ConsequenceStatus::Derived) return status;
  output = image;
  return D5ConsequenceStatus::Imported;
}

} // namespace latticewake::sim::progression
