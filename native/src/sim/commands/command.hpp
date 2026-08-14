#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace latticewake::sim {

// This is a source-local contract for the first native proof.  A versioned C
// ABI and a durable save/replay wire format will be derived by their owners;
// neither is implied by this C++ layout.
constexpr std::uint32_t kCommandEnvelopeVersion = 1;
constexpr std::uint32_t kInitialTickPipelineVersion = 1;
constexpr std::uint64_t kRulesetGeneration = 1;
constexpr std::uint64_t kContentCompatibilityGeneration = 1;
constexpr std::size_t kMaximumCommandsPerTick = 8;
constexpr std::size_t kMaximumCommandPayloadBytes = 16;
// Action ids are an append-only semantic vocabulary.  The envelope remains
// v1 so the existing C ABI and persisted v1 command records retain their
// exact byte and gameplay meanings; v2 only adds values after that range.
constexpr std::uint32_t kActionVocabularyVersion = 2;

enum class ActionKind : std::uint16_t {
  // v1: never renumber or reinterpret.
  MovePositiveAxis0 = 1,
  MoveNegativeAxis0 = 2,
  CombatProbe = 3,

  // v2: declared here, but not yet executable by Simulation.  Each action's
  // payload is the canonical little-endian layout described by
  // encode_action_payload below; no native object representation crosses this
  // contract boundary.
  Wait = 4,
  TraverseObservedEdge = 5,
  TransitionObservedSeam = 6,
  TargetedQStrike = 7,
  RoutePulse = 8,
  CausalBandage = 9,
  TrackTrail = 10,
  DenySeam = 11,
  GuardObjective = 12,
  TelegraphBossStrike = 13,
  CommitBossStrike = 14,
};

// Command fields are semantic values, not a native ABI.  Payload capacity is
// fixed so command admission has a deterministic per-tick resource bound.
struct Command {
  std::uint32_t envelope_version = kCommandEnvelopeVersion;
  std::uint64_t session_id = 0;
  std::uint64_t target_tick = 0;
  std::uint32_t issuer_id = 0;
  std::uint64_t issuer_sequence = 0;
  ActionKind kind = ActionKind::MovePositiveAxis0;
  std::uint32_t actor_id = 0;
  std::uint64_t ruleset_generation = kRulesetGeneration;
  std::uint64_t content_compatibility_generation = kContentCompatibilityGeneration;
  // This is a semantic identity value.  It prevents a command recorded for a
  // different canonical phase pipeline from being admitted under this one.
  std::uint32_t tick_pipeline_version = kInitialTickPipelineVersion;
  std::uint8_t payload_size = 0;
  std::array<std::byte, kMaximumCommandPayloadBytes> payload{};
};

// The named values below are semantic inputs to the fixed 16-byte payload
// buffer, not wire-layout structs.  The command target_tick carries the exact
// admission tick.  Target/reference heads are copied explicitly so a command
// cannot silently bind to a later topology or objective revision.
struct ObservedEdgePayload final {
  std::uint64_t edge_id = 0;
  std::uint64_t topology_head = 0;
};

struct SeamTransitionPayload final {
  // The receipt id is an exact stable id issued by canonical seam admission;
  // it is not an opaque byte blob and does not give a consumer authority to
  // infer a transition. The executor must resolve and verify it at target_tick.
  std::uint64_t seam_transition_receipt_id = 0;
  std::uint64_t topology_head = 0;
};

struct TargetActorPayload final {
  std::uint64_t target_universe_generation = 0;
  std::uint64_t target_spawn_serial = 0;
};

struct ObjectivePayload final {
  std::uint64_t objective_id = 0;
  std::uint64_t objective_head = 0;
};

enum class ActionPayloadStatus : std::uint8_t {
  Ready = 0,
  UnknownAction,
  WrongSize,
  NonCanonicalPadding,
  InvalidValue,
};

[[nodiscard]] constexpr bool is_v1_action(ActionKind kind) noexcept {
  return kind == ActionKind::MovePositiveAxis0 ||
         kind == ActionKind::MoveNegativeAxis0 || kind == ActionKind::CombatProbe;
}

[[nodiscard]] constexpr bool is_known_action(ActionKind kind) noexcept {
  return is_v1_action(kind) || kind == ActionKind::Wait ||
         kind == ActionKind::TraverseObservedEdge ||
         kind == ActionKind::TransitionObservedSeam ||
         kind == ActionKind::TargetedQStrike || kind == ActionKind::RoutePulse ||
         kind == ActionKind::CausalBandage || kind == ActionKind::TrackTrail ||
         kind == ActionKind::DenySeam || kind == ActionKind::GuardObjective ||
         kind == ActionKind::TelegraphBossStrike ||
         kind == ActionKind::CommitBossStrike;
}

[[nodiscard]] constexpr std::uint8_t action_payload_size(ActionKind kind) noexcept {
  switch (kind) {
  case ActionKind::MovePositiveAxis0:
  case ActionKind::MoveNegativeAxis0:
  case ActionKind::CombatProbe:
  case ActionKind::Wait:
  case ActionKind::RoutePulse:
    return 0;
  case ActionKind::TraverseObservedEdge:
  case ActionKind::TransitionObservedSeam:
  case ActionKind::TargetedQStrike:
  case ActionKind::CausalBandage:
  case ActionKind::TrackTrail:
  case ActionKind::DenySeam:
  case ActionKind::GuardObjective:
  case ActionKind::TelegraphBossStrike:
  case ActionKind::CommitBossStrike:
    return static_cast<std::uint8_t>(kMaximumCommandPayloadBytes);
  }
  return 0;
}

namespace detail {

[[nodiscard]] constexpr std::uint64_t
read_u64_le(const std::array<std::byte, kMaximumCommandPayloadBytes> &bytes,
            std::size_t offset) noexcept {
  std::uint64_t value = 0;
  for (unsigned index = 0; index < 8U; ++index) {
    value |= static_cast<std::uint64_t>(
                 static_cast<std::uint8_t>(bytes[offset + index]))
             << (index * 8U);
  }
  return value;
}

constexpr void write_u64_le(
    std::array<std::byte, kMaximumCommandPayloadBytes> &bytes,
    std::size_t offset, std::uint64_t value) noexcept {
  for (unsigned index = 0; index < 8U; ++index) {
    bytes[offset + index] =
        static_cast<std::byte>(static_cast<std::uint8_t>(value >> (index * 8U)));
  }
}

} // namespace detail

constexpr void clear_action_payload(Command &command) noexcept {
  command.payload_size = 0;
  command.payload = {};
}

constexpr void encode_action_payload(Command &command,
                                     ObservedEdgePayload payload) noexcept {
  command.payload_size = action_payload_size(command.kind);
  command.payload = {};
  detail::write_u64_le(command.payload, 0, payload.edge_id);
  detail::write_u64_le(command.payload, 8, payload.topology_head);
}

constexpr void encode_action_payload(Command &command,
                                     SeamTransitionPayload payload) noexcept {
  command.payload_size = action_payload_size(command.kind);
  command.payload = {};
  detail::write_u64_le(command.payload, 0, payload.seam_transition_receipt_id);
  detail::write_u64_le(command.payload, 8, payload.topology_head);
}

constexpr void encode_action_payload(Command &command,
                                     TargetActorPayload payload) noexcept {
  command.payload_size = action_payload_size(command.kind);
  command.payload = {};
  detail::write_u64_le(command.payload, 0, payload.target_universe_generation);
  detail::write_u64_le(command.payload, 8, payload.target_spawn_serial);
}

constexpr void encode_action_payload(Command &command,
                                     ObjectivePayload payload) noexcept {
  command.payload_size = action_payload_size(command.kind);
  command.payload = {};
  detail::write_u64_le(command.payload, 0, payload.objective_id);
  detail::write_u64_le(command.payload, 8, payload.objective_head);
}

[[nodiscard]] constexpr ActionPayloadStatus
validate_action_payload(const Command &command) noexcept {
  if (!is_known_action(command.kind)) return ActionPayloadStatus::UnknownAction;
  if (command.payload_size != action_payload_size(command.kind))
    return ActionPayloadStatus::WrongSize;
  for (std::size_t index = command.payload_size; index < command.payload.size();
       ++index) {
    if (command.payload[index] != std::byte{0})
      return ActionPayloadStatus::NonCanonicalPadding;
  }

  const std::uint64_t first = detail::read_u64_le(command.payload, 0);
  const std::uint64_t second = detail::read_u64_le(command.payload, 8);
  switch (command.kind) {
  case ActionKind::MovePositiveAxis0:
  case ActionKind::MoveNegativeAxis0:
  case ActionKind::CombatProbe:
  case ActionKind::Wait:
  case ActionKind::RoutePulse:
    return ActionPayloadStatus::Ready;
  case ActionKind::TraverseObservedEdge:
  case ActionKind::TrackTrail:
  case ActionKind::DenySeam:
  case ActionKind::TransitionObservedSeam:
  case ActionKind::GuardObjective:
  case ActionKind::TargetedQStrike:
  case ActionKind::CausalBandage:
  case ActionKind::TelegraphBossStrike:
  case ActionKind::CommitBossStrike:
    return first != 0 && second != 0 ? ActionPayloadStatus::Ready
                                     : ActionPayloadStatus::InvalidValue;
  }
  return ActionPayloadStatus::UnknownAction;
}

enum class CommandRejection : std::uint8_t {
  None = 0,
  TooManyCommands = 1,
  UnsupportedEnvelopeVersion = 2,
  WrongSession = 3,
  StaleTick = 4,
  FutureTick = 5,
  UnauthorizedIssuer = 6,
  DuplicateIssuerSequence = 7,
  UnsupportedRuleset = 8,
  IncompatibleContent = 9,
  UnsupportedTickPipeline = 10,
  UnknownActor = 11,
  UnknownAction = 12,
  MalformedPayload = 13,
  TickOverflow = 14,
  MovementOverflow = 15,
};

}  // namespace latticewake::sim
