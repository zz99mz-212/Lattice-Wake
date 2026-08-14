#include "interop/d6_intents_v1.hpp"

namespace latticewake::interop::d6::intents::v1 {
namespace {

namespace high = sim::progression::high_dimensions;

[[nodiscard]] constexpr bool to_native_kind(
    arena_d6_intent_kind_v1 source,
    high::HighDimensionIntentKind& destination) noexcept {
  switch (source) {
    case ARENA_D6_INTENT_SELECT_ROUTE_V1:
      destination = high::HighDimensionIntentKind::SelectRoute;
      return true;
    case ARENA_D6_INTENT_COMMIT_TRANSITION_V1:
      destination = high::HighDimensionIntentKind::CommitTransition;
      return true;
    case ARENA_D6_INTENT_SETTLE_TRANSITION_V1:
      destination = high::HighDimensionIntentKind::SettleTransition;
      return true;
    case ARENA_D6_INTENT_ADVANCE_TO_COOLDOWN_V1:
      destination = high::HighDimensionIntentKind::AdvanceToCooldown;
      return true;
    default:
      return false;
  }
}

[[nodiscard]] constexpr bool to_public_status(
    high::HighDimensionIntentStatus source,
    arena_d6_intent_status_v1& destination) noexcept {
  switch (source) {
    case high::HighDimensionIntentStatus::Committed:
      destination = ARENA_D6_INTENT_COMMITTED_V1;
      return true;
    case high::HighDimensionIntentStatus::NotActive:
      destination = ARENA_D6_INTENT_NOT_ACTIVE_V1;
      return true;
    case high::HighDimensionIntentStatus::ObjectiveComplete:
      destination = ARENA_D6_INTENT_OBJECTIVE_COMPLETE_V1;
      return true;
    case high::HighDimensionIntentStatus::StaleAuthority:
      destination = ARENA_D6_INTENT_STALE_AUTHORITY_V1;
      return true;
    case high::HighDimensionIntentStatus::IllegalRoute:
      destination = ARENA_D6_INTENT_ILLEGAL_ROUTE_V1;
      return true;
    case high::HighDimensionIntentStatus::IllegalTransition:
      destination = ARENA_D6_INTENT_ILLEGAL_TRANSITION_V1;
      return true;
    case high::HighDimensionIntentStatus::IllegalTransit:
      destination = ARENA_D6_INTENT_ILLEGAL_TRANSIT_V1;
      return true;
    case high::HighDimensionIntentStatus::TransitNotDue:
      destination = ARENA_D6_INTENT_TRANSIT_NOT_DUE_V1;
      return true;
    case high::HighDimensionIntentStatus::ArithmeticOverflow:
      destination = ARENA_D6_INTENT_ARITHMETIC_OVERFLOW_V1;
      return true;
    case high::HighDimensionIntentStatus::InsufficientEnergy:
      destination = ARENA_D6_INTENT_INSUFFICIENT_ENERGY_V1;
      return true;
    case high::HighDimensionIntentStatus::CooldownActive:
      destination = ARENA_D6_INTENT_COOLDOWN_ACTIVE_V1;
      return true;
    case high::HighDimensionIntentStatus::IllegalAdvance:
      destination = ARENA_D6_INTENT_ILLEGAL_ADVANCE_V1;
      return true;
  }
  return false;
}

}  // namespace

arena_result import_intent(const arena_d6_intent_v1& source,
                           high::HighDimensionIntent& destination) noexcept {
  if (source.abi_version != ARENA_D6_INTENT_ABI_VERSION_V1)
    return ARENA_RESULT_UNSUPPORTED_ABI_VERSION;
  if (source.struct_size != sizeof(arena_d6_intent_v1))
    return ARENA_RESULT_INVALID_STRUCT_SIZE;
  if (source.reserved_must_be_zero != 0U) return ARENA_RESULT_INVALID_ARGUMENT;

  high::HighDimensionIntentKind kind{};
  if (!to_native_kind(source.kind, kind)) return ARENA_RESULT_INVALID_ENUM;
  const high::HighDimensionIntent candidate{.kind = kind,
                                             .route_id = source.route_id,
                                             .transition_id = source.transition_id,
                                             .authority_head = source.authority_head,
                                             .target_tick = source.target_tick};
  destination = candidate;
  return ARENA_RESULT_OK;
}

arena_result export_receipt(const high::HighDimensionIntentReceipt& source,
                            arena_d6_intent_receipt_v1& destination) noexcept {
  arena_d6_intent_status_v1 status{};
  if (!to_public_status(source.status, status)) return ARENA_RESULT_INTERNAL_FAILURE;

  const arena_d6_intent_receipt_v1 candidate{
      .struct_size = sizeof(arena_d6_intent_receipt_v1),
      .abi_version = ARENA_D6_INTENT_ABI_VERSION_V1,
      .status = status,
      .committed = status == ARENA_D6_INTENT_COMMITTED_V1 ? UINT32_C(1) : UINT32_C(0),
      .canonical_head = source.canonical_head,
      .committed_tick = source.committed_tick};
  destination = candidate;
  return ARENA_RESULT_OK;
}

}  // namespace latticewake::interop::d6::intents::v1
