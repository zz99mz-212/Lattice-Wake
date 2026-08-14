#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "universe/progression/d5_fixture.hpp"
#include "universe/progression/high_dimensions/high_dimension_policy.hpp"
#include "universe/worldgen/high_dimensions/v1/high_dimension_world_substrate_v1.hpp"

namespace latticewake::universe::progression::production::v1 {

// This is an integration-only successor contract.  It deliberately lives
// outside the source-local high-dimension fixtures: those fixtures remain
// useful negative controls and are not renamed or silently promoted.
constexpr std::uint32_t kD5ToD6SchemaBridgeVersionV1 = 1U;
constexpr std::uint32_t kD6ProductionPolicyVersionV1 = 1U;
constexpr std::uint32_t kD6ProductionAdmissionVersionV1 = 1U;
constexpr std::uint8_t kD5ProductionDimensionV1 = 5U;
constexpr std::uint8_t kD6ProductionDimensionV1 = 6U;
constexpr std::size_t kD6ProductionCanonicalBytesV1 = 64U * 1024U;

// Stable product identities.  The first five axes are copied from the live
// D5 successor schema; only axis 6 is introduced by this lane.
struct D6ProductionIdentityV1 final {
  static constexpr std::uint64_t kUniverseId =
      UINT64_C(0x443650524f445631); // D6PRODV1
  static constexpr std::uint64_t kWorldId =
      UINT64_C(0x443650574f524c44); // D6WORLD
  static constexpr std::uint64_t kTopologyEpoch = 5U;
  static constexpr std::uint64_t kAddedAxisId = 1006U;
  static constexpr std::uint64_t kUniverseHead =
      UINT64_C(0x4436504845414401);
  static constexpr std::uint64_t kTopologyHead =
      UINT64_C(0x4436504845414402);
  static constexpr std::uint64_t kLawHead =
      UINT64_C(0x4436504845414403);
  static constexpr std::uint64_t kContentHead =
      UINT64_C(0x4436504845414404);
  static constexpr std::uint64_t kProjectionSchemaId =
      UINT64_C(0x44365050524f4a01);
  static constexpr std::uint64_t kCompletionEventIdentity =
      UINT64_C(0x4436000000000100);
  static constexpr std::uint32_t kCompletionEventVersion = 1U;
  static constexpr std::uint64_t kNodeBase =
      UINT64_C(0x4436000000000000);
  static constexpr std::uint64_t kTransitionBase =
      UINT64_C(0x4436100000000000);
};

// The bridge is pointer-free and contains both sides of the schema boundary.
// predecessor_schema is required to be byte-for-byte field compatible with
// make_d5_live_product_fixture().successor_schema.  Its cached digest is
// included as data, while canonical encoders still write each field explicitly.
struct D5ToD6SchemaBridgeV1 final {
  std::uint32_t version = kD5ToD6SchemaBridgeVersionV1;
  std::uint8_t predecessor_dimension = kD5ProductionDimensionV1;
  std::uint8_t successor_dimension = kD6ProductionDimensionV1;
  AxisSchema predecessor_schema{};
  AxisSchema successor_schema{};
  std::uint64_t predecessor_policy_digest = 0;
  AuthorityHeads predecessor_heads{};
  high_dimensions::HighDimensionAuthorityHeads successor_heads{};
  std::uint64_t successor_policy_digest = 0;
  std::uint64_t successor_policy_evidence_head = 0;
  std::uint8_t added_axis_index = 0;
  std::uint64_t added_axis_id = 0;
  AxisBounds added_axis_bounds{};
  std::int64_t added_axis_spawn_coordinate = 0;
  std::int64_t added_axis_objective_coordinate = 0;
  std::uint64_t start_node_id = 0;
  std::uint64_t objective_node_id = 0;
  std::uint64_t completion_event_identity = 0;
  std::uint32_t completion_event_version = 0;
  high_dimensions::EscalationMechanic mechanic =
      high_dimensions::EscalationMechanic::OrderedSeamComposition;
  high_dimensions::ProjectionCounterplay counterplay =
      high_dimensions::ProjectionCounterplay::InspectThenCommit;
  std::uint64_t projection_schema_id = 0;
  std::uint16_t hidden_axis_mask = 0;
  std::uint64_t world_manifest_digest = 0;
  std::uint64_t world_generator_identity = 0;
  std::uint32_t world_generator_version = 0;
  // Cached identity aid.  The canonical bridge encoding masks this field to
  // zero, so computing it never becomes self-referential.
  std::uint64_t bridge_digest = 0;

  friend constexpr bool operator==(const D5ToD6SchemaBridgeV1 &,
                                   const D5ToD6SchemaBridgeV1 &) = default;
};

// These are the world-substrate values a future generator/session consumer
// must pin before requesting chunks.  The complete generated manifest is also
// retained in D6ProductionPolicyV1 for the first integration handoff.
struct D6WorldSubstratePinsV1 final {
  std::uint32_t version = 1U;
  std::uint32_t manifest_version = 0;
  std::uint8_t dimension = 0;
  std::uint8_t axis_count = 0;
  std::uint8_t plane_count = 0;
  std::uint16_t required_objective_axis_mask = 0;
  std::uint64_t manifest_digest = 0;
  std::uint64_t generator_identity = 0;
  std::uint32_t generator_version = 0;
  std::uint64_t session_entry_schema_digest = 0;
  std::uint64_t policy_digest = 0;
  std::uint64_t policy_evidence_head = 0;
  std::uint64_t universe_head = 0;
  std::uint64_t topology_head = 0;
  std::uint64_t law_head = 0;
  std::uint64_t content_head = 0;
  std::uint64_t habitat_catalog_head = 0;
  std::uint64_t resource_catalog_head = 0;
  std::uint64_t event_catalog_head = 0;
  std::uint16_t maximum_nodes_per_transaction = 0;
  std::uint16_t maximum_edges_per_transaction = 0;
  std::uint16_t maximum_seams_per_transaction = 0;
  std::uint32_t maximum_logical_resident_bytes = 0;
  bool publish_only_after_admission = false;
  bool cancellation_before_publish_is_atomic = false;
  bool cpu_reference_is_authoritative = false;
  bool lower_fidelity_projection_supported = false;
  bool addresses_without_global_enumeration = false;

  friend constexpr bool operator==(const D6WorldSubstratePinsV1 &,
                                   const D6WorldSubstratePinsV1 &) = default;
};

struct D6ProductionPolicyV1 final {
  std::uint32_t version = kD6ProductionPolicyVersionV1;
  D5ToD6SchemaBridgeV1 bridge{};
  high_dimensions::HighDimensionPolicy policy{};
  high_dimensions::HighDimensionAdmission admission{};
  D6WorldSubstratePinsV1 substrate_pins{};
  worldgen::high_dimensions::v1::HighDimensionWorldManifestV1 substrate{};
  // Cached identity aid; canonical encoding masks this field to zero.
  std::uint64_t policy_digest = 0;

  friend bool operator==(const D6ProductionPolicyV1 &,
                         const D6ProductionPolicyV1 &) noexcept;
};

struct D6ProductionCanonicalBytesV1 final {
  std::size_t size = 0;
  std::array<std::byte, kD6ProductionCanonicalBytesV1> bytes{};

  friend constexpr bool operator==(const D6ProductionCanonicalBytesV1 &,
                                   const D6ProductionCanonicalBytesV1 &) =
      default;
};

struct D6ProductionBuildRequestV1 final {
  const std::atomic_bool *cancel_requested = nullptr;
  // A nonzero value is a deterministic work boundary used by tests and
  // schedulers. It is never copied into canonical policy state.
  std::uint64_t cancel_after_work_units = 0;
};

enum class D6ProductionStatusV1 : std::uint8_t {
  Valid = 0,
  Cancelled,
  WorkBudgetExceeded,
  InvalidLiveD5Policy,
  InvalidLiveD5Admission,
  InvalidSuccessorSchema,
  InvalidSuccessorPolicy,
  InvalidSuccessorAdmission,
  InvalidWorldSubstrate,
  CanonicalEncodingOverflow,
  DigestMismatch,
};

[[nodiscard]] D5ToD6SchemaBridgeV1
make_d5_to_d6_schema_bridge_v1() noexcept;

[[nodiscard]] D6ProductionPolicyV1 make_d6_production_policy_v1() noexcept;

[[nodiscard]] D6ProductionStatusV1 build_d6_production_policy_v1(
    const D6ProductionBuildRequestV1 &request,
    D6ProductionPolicyV1 &output) noexcept;

[[nodiscard]] bool encode_d5_to_d6_schema_bridge_v1(
    const D5ToD6SchemaBridgeV1 &bridge,
    D6ProductionCanonicalBytesV1 &output) noexcept;
[[nodiscard]] std::uint64_t compute_d5_to_d6_schema_bridge_v1_digest(
    const D5ToD6SchemaBridgeV1 &bridge) noexcept;

[[nodiscard]] bool encode_d6_production_policy_v1(
    const D6ProductionPolicyV1 &policy,
    D6ProductionCanonicalBytesV1 &output) noexcept;
[[nodiscard]] std::uint64_t compute_d6_production_policy_v1_digest(
    const D6ProductionPolicyV1 &policy) noexcept;

[[nodiscard]] D6ProductionStatusV1 admit_d6_production_policy_v1(
    const D6ProductionPolicyV1 &policy) noexcept;

} // namespace latticewake::universe::progression::production::v1
