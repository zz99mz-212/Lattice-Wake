#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "ai/policy/policy.hpp"
#include "sim/commands/command.hpp"

namespace latticewake::ai::command_admission {

// AI-ADM-001 is a source-local, fixed-capacity contract.  It deliberately
// does not expose Simulation, a C ABI pointer, or mutable world state.  The
// composition owner copies an exact current canonical admission view into this
// request immediately before it asks Simulation to admit the returned Command.
constexpr std::uint32_t kCommandAdmissionContractVersion = 2;
constexpr std::size_t kMaximumCanonicalActorBindings = 4;
constexpr std::size_t kMaximumCanonicalIntentBindings =
    policy::kMaximumLegalIntents;
constexpr std::size_t kMaximumCanonicalAdmissionReceiptBytes = 256;

enum class CommandMapping : std::uint8_t {
  // v1 mappings are retained for existing command producers.
  TraversePositiveAxis0 = 1,
  TraverseNegativeAxis0 = 2,
  StrikeCurrentCombatProbeTarget = 3,
  // v2 mappings are exact translations of one closed policy intent. They do
  // not grant the adapter any authority to invent a target or action.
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

// A composition-produced semantic seam receipt. It is plain data and names
// its exact source/destination, topology revision, issuance, and expiry; the
// v2 command carries its stable receipt id and topology head, never hidden
// bytes or a callback. The eventual executor must resolve this receipt from
// canonical seam state at the command target tick.
struct CanonicalSeamTransitionReceipt final {
  std::uint64_t receipt_id = 0;
  std::uint64_t seam_id = 0;
  std::uint64_t source_node_id = 0;
  std::uint64_t destination_node_id = 0;
  std::uint64_t topology_head = 0;
  std::uint64_t issued_tick = 0;
  std::uint64_t expires_tick = 0;
};

// This binds an admitted policy identity to the one issuer/actor pair that
// the current canonical simulation permits.  The adapter does not infer this
// mapping from a presentation observation or from StableActorId bit patterns.
struct CanonicalActorBinding final {
  policy::StableActorId policy_actor{};
  std::uint32_t issuer_id = 0;
  std::uint32_t actor_id = 0;
  bool active = false;
};

// A binding is produced by the current canonical environment/action table.
// It contains the entire LegalIntent so an intent id cannot be rebound to a
// different target, generation, or semantic parameter. A seam mapping must
// additionally carry a fully named semantic receipt; other mappings must
// leave seam_receipt all-zero.
struct CanonicalIntentBinding final {
  policy::LegalIntent intent{};
  CommandMapping mapping = CommandMapping::TraversePositiveAxis0;
  CanonicalSeamTransitionReceipt seam_receipt{};
};

// All fields are copied values or caller-owned read-only spans and are never
// retained. heads and canonical_hash must originate from the same immutable
// Simulation publication; bindings must originate from the same environment
// revision.  This is an input proof, not another simulation authority.
struct CanonicalAdmissionFacts final {
  std::uint32_t contract_version = kCommandAdmissionContractVersion;
  std::uint64_t current_tick = 0;
  std::uint64_t canonical_hash = 0;
  policy::ObservationHeads heads{};
  std::uint64_t session_id = 0;
  std::uint64_t ruleset_generation = sim::kRulesetGeneration;
  std::uint64_t content_compatibility_generation =
      sim::kContentCompatibilityGeneration;
  std::uint32_t tick_pipeline_version = sim::kInitialTickPipelineVersion;
  std::span<const CanonicalActorBinding> actors{};
  std::span<const CanonicalIntentBinding> intent_bindings{};
};

struct CommandAdmissionRequest final {
  policy::ObservationPage observation{};
  std::span<const policy::LegalIntent> legal_intents{};
  policy::DecisionReceipt decision{};
  CanonicalAdmissionFacts canonical{};
  // Issuer sequencing remains a Simulation concern.  The composition owner
  // obtains this next sequence from canonical admission state, rather than
  // allowing the policy to choose it.
  std::uint64_t issuer_sequence = 0;
  // Cancellation is evaluated only while replaying the bounded policy proof.
  // A cancellation result publishes no Command.
  std::uint64_t cancel_after_work_units = UINT64_MAX;
  std::uint32_t cancellation_poll_work_units = 1;
};

enum class CommandAdmissionStatus : std::uint8_t {
  Ready = 0,
  Cancelled,
  UnsupportedContract,
  InvalidCanonicalFacts,
  StaleCanonicalFacts,
  ReceiptNotReady,
  ReceiptMismatch,
  HiddenObservation,
  FutureObservation,
  InvalidObservation,
  UnknownIntent,
  IllegalIntent,
  UnknownActor,
  CrossActor,
  UnrepresentableIntent,
  IllegalCanonicalBinding,
  TickOverflow,
  InvalidCancellation,
};

struct CommandAdmissionReceipt final {
  CommandAdmissionStatus status = CommandAdmissionStatus::InvalidCanonicalFacts;
  policy::DecisionStatus policy_status = policy::DecisionStatus::InvalidRequest;
  std::uint64_t canonical_hash = 0;
  std::uint64_t target_tick = 0;
  std::uint64_t policy_receipt_digest = 0;
  std::uint64_t maximum_operation_count = 0;
  policy::OperationCounts operations{};
  sim::Command command{};
  bool command_ready = false;
};

enum class EncodingStatus : std::uint8_t {
  Ready = 0,
  InvalidValue,
  BufferTooSmall,
};

struct EncodingReceipt final {
  EncodingStatus status = EncodingStatus::InvalidValue;
  std::size_t bytes_written = 0;
  std::uint64_t digest = 0;
};

// Pure revalidation and translation.  It neither advances nor references a
// Simulation instance. Any failure, including cancellation, returns a zeroed
// Command and command_ready == false.
[[nodiscard]] CommandAdmissionReceipt
admit_command(const CommandAdmissionRequest &request) noexcept;

// Packed semantic little-endian fields, never object bytes. A failed encode
// leaves output untouched and therefore remains safe for C/C++/Fortran/C#
// boundary staging buffers.
[[nodiscard]] EncodingReceipt encode_receipt_le(
    const CommandAdmissionReceipt &receipt,
    std::span<std::byte> output) noexcept;

} // namespace latticewake::ai::command_admission
