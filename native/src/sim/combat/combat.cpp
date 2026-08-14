#include "sim/combat/combat.hpp"

#include <limits>

namespace latticewake::sim::combat {
namespace detail {

bool try_reserve_event_ids(std::uint64_t first, std::size_t count, std::uint64_t& next) noexcept {
  if (count == 0 || first == 0 || count > std::numeric_limits<std::uint64_t>::max() ||
      first > std::numeric_limits<std::uint64_t>::max() - count) {
    return false;
  }
  next = first + count;
  return true;
}

}  // namespace detail
namespace {

[[nodiscard]] bool valid_positive(actors::FixedResource amount) noexcept {
  return amount.milli_units > 0;
}

[[nodiscard]] actors::FixedResource mitigated(actors::FixedResource raw,
                                               std::uint16_t mitigation) noexcept {
  const std::int64_t factor = static_cast<std::int64_t>(kMaximumMitigationPermille - mitigation);
  return actors::FixedResource{.milli_units = static_cast<std::int32_t>(
      (static_cast<std::int64_t>(raw.milli_units) * factor) / kMaximumMitigationPermille)};
}

[[nodiscard]] bool is_defeated(const actors::ActorRoster& roster, actors::ActorId actor) noexcept {
  actors::ActorView view;
  return roster.try_view(actor, view) && view.defeated;
}

}  // namespace

bool CombatResolver::has_event(const CombatLedger& ledger, std::uint64_t event_id) noexcept {
  if (event_id == kNoPredecessorEvent) return true;
  for (std::size_t index = 0; index < ledger.count_; ++index) {
    if (ledger.events_[index].event_id == event_id) return true;
  }
  return false;
}

bool CombatResolver::has_causation(const CombatLedger& ledger, std::uint64_t causation_id) noexcept {
  for (std::size_t index = 0; index < ledger.count_; ++index) {
    if (ledger.events_[index].causation_id == causation_id) return true;
  }
  return false;
}

bool CombatResolver::valid_damage_type(DamageType type) noexcept {
  return type == DamageType::Contact || type == DamageType::Spectral || type == DamageType::SeamStress;
}

bool CombatResolver::valid_time_basis(CombatTimeBasis basis) noexcept {
  return basis == CombatTimeBasis::ProperTime || basis == CombatTimeBasis::UniverseTime;
}

bool CombatResolver::can_append(const CombatLedger& ledger, std::size_t count) noexcept {
  std::uint64_t next = 0;
  return count <= ledger.events_.size() && ledger.count_ <= ledger.events_.size() - count &&
         detail::try_reserve_event_ids(ledger.next_event_id_, count, next);
}

void CombatResolver::append(CombatLedger& ledger, CombatTrailEvent event) noexcept {
  event.event_id = ledger.next_event_id_++;
  ledger.events_[ledger.count_++] = event;
}

bool CombatLedger::try_event(std::size_t index, CombatTrailEvent& event) const noexcept {
  if (index >= count_) return false;
  event = events_[index];
  return true;
}

CombatReceipt CombatResolver::apply_damage(actors::ActorRoster& roster, CombatLedger& ledger,
                                           const DamageRequest& request) noexcept {
  CombatReceipt receipt;
  if (request.causation_id == 0) {
    receipt.rejection = CombatRejection::InvalidCausationId;
  } else if (has_causation(ledger, request.causation_id)) {
    receipt.rejection = CombatRejection::DuplicateCausationId;
  } else if (!has_event(ledger, request.predecessor_event_id)) {
    receipt.rejection = CombatRejection::InvalidPredecessor;
  } else if (!roster.contains(request.source) || !roster.contains(request.target)) {
    receipt.rejection = CombatRejection::InvalidActor;
  } else if (request.source == request.target) {
    receipt.rejection = CombatRejection::SameSourceAndTarget;
  } else if (is_defeated(roster, request.target)) {
    receipt.rejection = CombatRejection::TargetDefeated;
  } else if (!valid_damage_type(request.type)) {
    receipt.rejection = CombatRejection::InvalidDamageType;
  } else if (!valid_time_basis(request.time_basis)) {
    receipt.rejection = CombatRejection::InvalidTimeBasis;
  } else if (!valid_positive(request.vitality_damage) || request.stability_damage.milli_units < 0) {
    receipt.rejection = CombatRejection::InvalidAmount;
  } else if (request.mitigation_permille > kMaximumMitigationPermille) {
    receipt.rejection = CombatRejection::InvalidMitigation;
  } else {
    const bool has_bleeding = request.bleeding.intensity.milli_units != 0 ||
                              request.bleeding.duration_ticks != 0;
    if (has_bleeding && (!valid_positive(request.bleeding.intensity) ||
                         request.bleeding.duration_ticks == 0 ||
                         !valid_time_basis(request.bleeding.time_basis))) {
      receipt.rejection = CombatRejection::InvalidBleeding;
    } else if (has_bleeding && roster.combat_has_status(
                                   request.target, actors::StatusKind::Bleeding,
                                   static_cast<actors::StatusTimeBasis>(request.bleeding.time_basis))) {
      receipt.rejection = CombatRejection::DuplicateStatus;
    } else if (has_bleeding && !roster.combat_can_add_status(request.target)) {
      receipt.rejection = CombatRejection::StatusCapacityExhausted;
    } else if (!can_append(ledger, has_bleeding ? 2U : 1U)) {
      receipt.rejection = CombatRejection::TrailCapacityExhausted;
    } else {
      const actors::FixedResource vitality = mitigated(request.vitality_damage, request.mitigation_permille);
      const actors::FixedResource stability = mitigated(request.stability_damage, request.mitigation_permille);
      // A nonzero raw hit can be fully mitigated.  It remains a canonical
      // event, allowing consumers to explain why a target took no loss.
      if (!roster.combat_apply_damage(request.target, vitality, stability)) {
        receipt.rejection = CombatRejection::TargetDefeated;
      } else {
        actors::ActorView target;
        static_cast<void>(roster.try_view(request.target, target));
        append(ledger, CombatTrailEvent{.causation_id = request.causation_id,
                                        .predecessor_event_id = request.predecessor_event_id,
                                        .kind = TrailEventKind::Damage,
                                        .source = request.source,
                                        .target = request.target,
                                        .damage_type = request.type,
                                        .time_basis = request.time_basis,
                                        .vitality_effect = vitality,
                                        .stability_effect = stability,
                                        .target_defeated = target.defeated});
        receipt.primary_event_id = ledger.events_[ledger.count_ - 1].event_id;
        if (has_bleeding) {
          const actors::StatusEffect bleeding{.kind = actors::StatusKind::Bleeding,
                                              .time_basis = static_cast<actors::StatusTimeBasis>(request.bleeding.time_basis),
                                              .intensity = request.bleeding.intensity,
                                              .remaining_ticks = request.bleeding.duration_ticks};
          // All possible failures were validated before the damage mutation.
          static_cast<void>(roster.combat_add_status(request.target, bleeding));
          append(ledger, CombatTrailEvent{.causation_id = request.causation_id,
                                          .predecessor_event_id = receipt.primary_event_id,
                                          .kind = TrailEventKind::BleedingStarted,
                                          .source = request.source,
                                          .target = request.target,
                                          .damage_type = request.type,
                                          .time_basis = request.bleeding.time_basis,
                                          .bleeding_intensity = request.bleeding.intensity,
                                          .remaining_ticks = request.bleeding.duration_ticks,
                                          .target_defeated = target.defeated});
          receipt.secondary_event_id = ledger.events_[ledger.count_ - 1].event_id;
        }
        receipt.committed = true;
      }
    }
  }
  return receipt;
}

CombatReceipt CombatResolver::apply_healing(actors::ActorRoster& roster, CombatLedger& ledger,
                                            const HealingRequest& request) noexcept {
  CombatReceipt receipt;
  if (request.causation_id == 0) receipt.rejection = CombatRejection::InvalidCausationId;
  else if (has_causation(ledger, request.causation_id)) receipt.rejection = CombatRejection::DuplicateCausationId;
  else if (!has_event(ledger, request.predecessor_event_id)) receipt.rejection = CombatRejection::InvalidPredecessor;
  else if (!roster.contains(request.source) || !roster.contains(request.target)) receipt.rejection = CombatRejection::InvalidActor;
  else if (!valid_time_basis(request.time_basis)) receipt.rejection = CombatRejection::InvalidTimeBasis;
  else if (!valid_positive(request.vitality_healing)) receipt.rejection = CombatRejection::InvalidAmount;
  else if (is_defeated(roster, request.target)) receipt.rejection = CombatRejection::TargetDefeated;
  else if (!can_append(ledger, 1)) receipt.rejection = CombatRejection::TrailCapacityExhausted;
  else if (!roster.combat_apply_healing(request.target, request.vitality_healing)) receipt.rejection = CombatRejection::InvalidAmount;
  else {
    append(ledger, CombatTrailEvent{.causation_id = request.causation_id,
                                    .predecessor_event_id = request.predecessor_event_id,
                                    .kind = TrailEventKind::Healing,
                                    .source = request.source,
                                    .target = request.target,
                                    .time_basis = request.time_basis,
                                    .vitality_effect = request.vitality_healing});
    receipt.committed = true;
    receipt.primary_event_id = ledger.events_[ledger.count_ - 1].event_id;
  }
  return receipt;
}

CombatReceipt CombatResolver::advance_time(actors::ActorRoster& roster, CombatLedger& ledger,
                                           const TimeAdvanceRequest& request) noexcept {
  CombatReceipt receipt;
  if (request.causation_id == 0) receipt.rejection = CombatRejection::InvalidCausationId;
  else if (has_causation(ledger, request.causation_id)) receipt.rejection = CombatRejection::DuplicateCausationId;
  else if (!has_event(ledger, request.predecessor_event_id)) receipt.rejection = CombatRejection::InvalidPredecessor;
  else if (!roster.contains(request.target)) receipt.rejection = CombatRejection::InvalidActor;
  else if (!valid_time_basis(request.time_basis)) receipt.rejection = CombatRejection::InvalidTimeBasis;
  else if (request.elapsed_ticks == 0) receipt.rejection = CombatRejection::InvalidAmount;
  else if (!roster.combat_has_status(request.target, actors::StatusKind::Bleeding,
                                     static_cast<actors::StatusTimeBasis>(request.time_basis))) receipt.rejection = CombatRejection::NoBleedingStatus;
  else if (!can_append(ledger, 1)) receipt.rejection = CombatRejection::TrailCapacityExhausted;
  else {
    actors::StatusEffect advanced;
    if (!roster.combat_advance_time(request.target,
                                    static_cast<actors::StatusTimeBasis>(request.time_basis),
                                    request.elapsed_ticks, advanced)) {
      receipt.rejection = CombatRejection::NoBleedingStatus;
    } else {
      append(ledger, CombatTrailEvent{.causation_id = request.causation_id,
                                      .predecessor_event_id = request.predecessor_event_id,
                                      .kind = TrailEventKind::BleedingAdvanced,
                                      .target = request.target,
                                      .time_basis = request.time_basis,
                                      .bleeding_intensity = advanced.intensity,
                                      .remaining_ticks = advanced.remaining_ticks});
      receipt.committed = true;
      receipt.primary_event_id = ledger.events_[ledger.count_ - 1].event_id;
    }
  }
  return receipt;
}

}  // namespace latticewake::sim::combat
