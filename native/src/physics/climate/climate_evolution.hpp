#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "hpc/lattice_scheduler.hpp"
#include "universe/climate/climate_manifest.hpp"

namespace latticewake::physics::climate {

namespace contract = latticewake::universe::climate;

constexpr std::uint32_t kClimateEvolutionContractVersion = 1;
constexpr std::uint32_t kClimateEvolutionMaximumWorkers = 4;
constexpr std::uint32_t kClimateSpirvInterfaceVersion = 1;

// All collections are sparse resident pages. Region IDs are strictly ordered;
// nonzero refinement parent IDs are nondecreasing. A page is a nonoverlapping
// leaf cut: a coarse parent and its detailed child cannot both be active. No
// coordinate extent or dimensional volume is an input to this contract.
struct ActiveRegion final {
  std::uint64_t region_id = 0;
  std::uint64_t zone_id = 0;
  std::uint64_t topology_region_id = 0;
  std::uint64_t refinement_parent_id = 0;
  std::uint8_t refinement_level = 0;
  std::int64_t field_units = 0;
  std::uint64_t uncertainty_units = 0;
  std::uint64_t event_trigger_magnitude = 0;
};

// Entries are strictly ordered by (region_id, front_id). A physical transfer
// supplies signed endpoint entries whose global sum is exactly zero.
struct FrontFlux final {
  std::uint64_t region_id = 0;
  std::uint64_t front_id = 0;
  std::int64_t signed_flux_units = 0;
};

// Entries are strictly ordered by (region_id, boundary_id). The caller pins
// the expected global boundary sum in EvolutionRequest.
struct BoundaryFlux final {
  std::uint64_t region_id = 0;
  std::uint64_t boundary_id = 0;
  std::int64_t signed_flux_units = 0;
};

// Entries are strictly ordered by (region_id, source_id). Failure metadata is
// empty for ordinary sources. A failed engineered source must reproduce the
// controller, energy source, and failure mode pinned by its manifest forcing.
struct WeatherSource final {
  std::uint64_t region_id = 0;
  std::uint64_t source_id = 0;
  std::uint64_t forcing_id = 0;
  std::int64_t source_units = 0;
  bool engineered_failure_active = false;
  std::uint64_t controller_entity_id = 0;
  std::uint64_t energy_source_id = 0;
  std::uint64_t failure_mode_id = 0;
};

struct SparseClimatePage final {
  std::span<const ActiveRegion> regions{};
  std::span<const FrontFlux> fronts{};
  std::span<const BoundaryFlux> boundaries{};
  std::span<const WeatherSource> sources{};
};

struct RegionCandidate final {
  std::uint64_t region_id = 0;
  std::uint64_t zone_id = 0;
  std::uint64_t refinement_parent_id = 0;
  std::uint8_t refinement_level = 0;
  std::int64_t field_units = 0;
  std::uint64_t uncertainty_units = 0;

  friend constexpr bool operator==(const RegionCandidate &,
                                   const RegionCandidate &) = default;
};

struct EvolutionRequest final {
  contract::ClimateApplicationContext context{};
  std::uint64_t universe_tick = 0;
  std::uint64_t canonical_seed = 0;
  std::uint64_t deadline_universe_tick = 0;
  std::int64_t expected_boundary_flux_units = 0;
  std::uint32_t worker_count = 1;
  std::uint32_t cancellation_poll_work_units = 1;
  // Cancellation is latched at deterministic checkpoints. UINT64_MAX means
  // no checkpoint is cancelled; zero cancels before any sparse input is read.
  std::uint64_t cancel_after_work_units = UINT64_MAX;
};

struct EvolutionBuffers final {
  std::span<RegionCandidate> region_scratch{};
  std::span<contract::WeatherEvent> event_scratch{};
  std::span<RegionCandidate> published_regions{};
  std::span<contract::WeatherEvent> published_events{};
};

enum class EvolutionStatus : std::uint8_t {
  Ready = 0,
  Cancelled,
  DeadlineExpired,
  InvalidClimateContext,
  MissingIdentity,
  CapacityExceeded,
  InsufficientBuffers,
  AliasedBuffers,
  RegionsNotStrictlyOrdered,
  FluxesNotStrictlyOrdered,
  SourcesNotStrictlyOrdered,
  UnknownZone,
  StaleTopology,
  UnknownForcing,
  MissingWeatherGrammar,
  InvalidEngineeredFailure,
  InvalidRefinement,
  InvalidMagnitude,
  ArithmeticOverflow,
  FrontConservationFailure,
  BoundaryResidualMismatch,
  HazardBudgetExceeded,
  EventCapacityExceeded,
  EventValidationFailed,
  InvalidWorkerCount,
  InvalidCancellationCadence,
  MissingCpuFallback,
};

struct EvolutionOperationCounts final {
  std::uint64_t regions_examined = 0;
  std::uint64_t fronts_examined = 0;
  std::uint64_t front_identity_entries_examined = 0;
  std::uint64_t boundaries_examined = 0;
  std::uint64_t sources_examined = 0;
  std::uint64_t events_emitted = 0;
  std::uint64_t effects_emitted = 0;
  std::uint64_t cancellation_polls = 0;
  std::array<std::uint64_t, kClimateEvolutionMaximumWorkers>
      partition_region_counts{};
};

struct EvolutionReceipt final {
  EvolutionStatus status = EvolutionStatus::MissingIdentity;
  contract::WeatherEventStatus event_status =
      contract::WeatherEventStatus::Valid;
  std::uint64_t manifest_digest = 0;
  std::uint64_t input_digest = 0;
  std::uint64_t output_digest = 0;
  std::uint64_t checkpoint_digest = 0;
  std::uint64_t universe_tick = 0;
  std::uint64_t season_id = 0;
  std::int64_t initial_total_units = 0;
  std::int64_t final_total_units = 0;
  std::int64_t seasonal_total_units = 0;
  std::int64_t boundary_total_units = 0;
  std::int64_t source_total_units = 0;
  std::size_t published_region_count = 0;
  std::size_t published_event_count = 0;
  std::uint32_t worker_count = 0;
  bool scalar_cpu_fallback_complete = false;
  EvolutionOperationCounts operations{};
};

// Exact integer scalar reference. worker_count selects a stable logical
// partition receipt, not asynchronous publication order. Candidates remain in
// caller-owned scratch until every invariant and CLM-001 event check passes.
[[nodiscard]] EvolutionReceipt evolve_sparse_climate_scalar(
    const contract::ClimateManifest &manifest, const SparseClimatePage &page,
    const EvolutionRequest &request, const EvolutionBuffers &buffers) noexcept;

struct ClimateJobRequest final {
  hpc::JobId job_id = 0;
  std::uint64_t submission_sequence = 0;
  std::uint64_t deadline_universe_tick = 0;
  std::uint64_t input_digest = 0;
  std::uint32_t worker_count = 1;
  std::uint32_t cancellation_poll_work_units = 1;
  std::array<hpc::ExecutorRef, hpc::kMaximumCandidates> candidates{};
  std::uint8_t candidate_count = 0;
  hpc::ExecutorRef scalar_fallback{};
};

enum class ClimateJobStatus : std::uint8_t {
  Ready = 0,
  InvalidRequest,
  CapacityExceeded,
  ArithmeticOverflow,
  MissingCpuFallback,
};

struct ClimateJobPlan final {
  ClimateJobStatus status = ClimateJobStatus::InvalidRequest;
  hpc::JobDescriptor descriptor{};
  std::uint64_t maximum_operation_count = 0;
};

// Produces a common-scheduler workload receipt. Scheduler admission still
// validates executor generations, parity, measurements, leases, and budgets.
[[nodiscard]] ClimateJobPlan
make_climate_job_plan(const contract::ClimateManifest &manifest,
                      const SparseClimatePage &page,
                      const ClimateJobRequest &request) noexcept;

struct SpirvClimateModuleMetadata final {
  std::uint32_t interface_version = kClimateSpirvInterfaceVersion;
  // Must explicitly match the admitted manifest. The default retains the v1
  // metadata behavior; v2 acceleration evidence must opt in to v2.
  std::uint32_t manifest_schema_version =
      contract::kClimateManifestSchemaVersionV1;
  std::uint32_t scheduler_contract_version = hpc::kSchedulerContractVersion;
  std::uint64_t module_digest = 0;
  std::uint64_t interface_digest = 0;
  std::uint64_t scalar_reference_digest = 0;
  std::uint64_t parity_evidence_digest = 0;
  std::uint64_t measurement_digest = 0;
  std::uint64_t compile_warmup_ns = 0;
  std::uint64_t upload_sync_readback_p95_ns = 0;
  std::uint64_t total_path_p95_ns = 0;
  std::uint64_t peak_device_bytes = 0;
  std::uint32_t local_size_x = 0;
  std::uint32_t maximum_regions = 0;
  bool module_present = false;
  bool portable_integer_kernel = false;
  bool bounds_checked = false;
  bool device_loss_fallback_tested = false;
};

enum class SpirvCandidateStatus : std::uint8_t {
  MetadataAdmissible = 0,
  UnsupportedContract,
  MissingModule,
  CapabilityOnly,
  CapacityExceeded,
  MissingParity,
  MissingMeasurement,
  MissingCpuFallback,
};

// Metadata-only gate. It does not load a shader or claim GPU execution.
[[nodiscard]] SpirvCandidateStatus
validate_spirv_climate_candidate(const contract::ClimateManifest &manifest,
                                 const SpirvClimateModuleMetadata &metadata,
                                 std::uint64_t expected_scalar_reference_digest,
                                 std::size_t active_region_count) noexcept;

} // namespace latticewake::physics::climate
