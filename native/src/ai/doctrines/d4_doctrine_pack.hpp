#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "ai/policy/policy.hpp"
#include "content/binding/binding.hpp"

namespace latticewake::ai::doctrines {

constexpr std::uint32_t kD4DoctrinePackContractVersion = 1U;
constexpr std::size_t kDoctrineCount = 7U;
constexpr std::size_t kMaximumDoctrineIntents = policy::kMaximumLegalIntents;
constexpr std::size_t kMaximumDoctrineObservationBytes =
    policy::kMaximumCanonicalObservationBytes;
constexpr std::uint64_t kMaximumDoctrineWorkUnits = 56U;

enum class DoctrineIdentity : std::uint8_t {
  PathfinderRouteSinger = 1U,
  OraCounterfoldAdversary,
  VesperAnchorAdversary,
  TrailseekerDebtEcho,
  MirrorwakeFoldEcho,
  QuietBellThresholdEcho,
  AnchorColossusSentinel,
};

enum class DoctrineRole : std::uint8_t {
  AlliedChampion = 1U,
  EnemyChampion,
  Echo,
  Boss,
};

enum class AnchorPhase : std::uint8_t {
  Investigation = 0U,
  AnchorTelegraph,
  GuardWindow,
  CommittedStrike,
  RecoveryOpening,
  Aftermath,
  Complete,
};

enum class DoctrineStatus : std::uint8_t {
  Ready = 0U,
  InvalidRequest,
  BindingRejected,
  RoleMismatch,
  CapacityExceeded,
  MissingTell,
  MissingCounter,
  MissingFallback,
  StaleHead,
  HiddenObservation,
  FutureObservation,
  InvalidObservation,
  InvalidLegalIntent,
  IllegalTarget,
  DeadlineExpired,
  Cancelled,
  InvalidBudget,
  BudgetExceeded,
  PhaseExpired,
};

struct AccessibleTell final {
  std::string_view shape{};
  std::string_view text{};
  std::string_view tone{};
  std::string_view haptic{};
};

struct DoctrineDescriptor final {
  DoctrineIdentity identity = DoctrineIdentity::PathfinderRouteSinger;
  DoctrineRole role = DoctrineRole::AlliedChampion;
  std::string_view content_id{};
  std::string_view tactic_id{};
  std::string_view counter_id{};
  std::string_view recovery_id{};
  policy::IntentKind primary_intent = policy::IntentKind::Wait;
  policy::IntentKind fallback_intent = policy::IntentKind::Wait;
  AccessibleTell tell{};
  std::uint32_t maximum_commit_ticks = 0U;
};

struct AnchorPhaseRule final {
  AnchorPhase phase = AnchorPhase::Investigation;
  AnchorPhase next = AnchorPhase::Complete;
  policy::IntentKind proposed_intent = policy::IntentKind::Wait;
  std::uint32_t maximum_phase_ticks = 0U;
  bool requires_disclosed_tell = false;
  bool opens_counter_window = false;
};

struct DoctrineRequest final {
  const content::binding::BindingImage *binding = nullptr;
  DoctrineIdentity doctrine = DoctrineIdentity::PathfinderRouteSinger;
  DoctrineRole declared_role = DoctrineRole::AlliedChampion;
  policy::ObservationPage observation{};
  policy::ObservationHeads expected_heads{};
  std::span<const policy::LegalIntent> legal_intents{};
  std::uint64_t deadline_universe_tick = 0U;
  std::uint64_t work_budget_units = 0U;
  std::uint64_t cancel_after_work_units = UINT64_MAX;
  std::uint32_t cancellation_poll_work_units = 1U;
  AnchorPhase anchor_phase = AnchorPhase::Investigation;
  std::uint32_t anchor_phase_elapsed_ticks = 0U;
};

struct DoctrineOperationCounts final {
  std::uint64_t observations_examined = 0U;
  std::uint64_t legal_intents_examined = 0U;
  std::uint64_t cancellation_polls = 0U;

  [[nodiscard]] constexpr std::uint64_t records_examined() const noexcept {
    return observations_examined + legal_intents_examined;
  }
};

struct DoctrineReceipt final {
  DoctrineStatus status = DoctrineStatus::InvalidRequest;
  DoctrineIdentity doctrine = DoctrineIdentity::PathfinderRouteSinger;
  DoctrineRole role = DoctrineRole::AlliedChampion;
  policy::ObservationHeads heads{};
  policy::LegalIntent intent{};
  AnchorPhase anchor_phase = AnchorPhase::Investigation;
  AnchorPhase proposed_next_phase = AnchorPhase::Investigation;
  std::uint64_t decision_digest = 0U;
  std::uint64_t maximum_operation_count = 0U;
  std::uint32_t observation_bytes = 0U;
  bool scalar_cpu_reference = false;
  bool legal_catalog_member = false;
  bool deterministic_fallback_used = false;
  DoctrineOperationCounts operations{};
};

[[nodiscard]] const DoctrineDescriptor *
describe_doctrine(DoctrineIdentity identity) noexcept;

[[nodiscard]] DoctrineStatus
validate_doctrine_descriptor(const DoctrineDescriptor &descriptor) noexcept;

[[nodiscard]] std::span<const AnchorPhaseRule>
anchor_colossus_phase_graph() noexcept;

[[nodiscard]] DoctrineStatus
validate_anchor_phase_graph(std::span<const AnchorPhaseRule> graph) noexcept;

// Exact scalar CPU proposal. The immutable BindingImage and ObservationPage
// are read-only setup/measurement inputs. The return value is only one member
// of the caller-owned legal catalog; a simulation command boundary must still
// revalidate and apply it. This function owns no canonical state or callbacks.
[[nodiscard]] DoctrineReceipt
propose_d4_doctrine_intent(const DoctrineRequest &request) noexcept;

static_assert(kMaximumDoctrineIntents <= 16U);
static_assert(kMaximumDoctrineObservationBytes <= 4096U);
static_assert(kMaximumDoctrineWorkUnits <= 64U);

} // namespace latticewake::ai::doctrines
