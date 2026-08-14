#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "arena/bootstrap_v6.h"
#include "arena/simulation.h"
#include "content/runtime/receipt_loader.hpp"
#include "sim/bootstrap/d4_bootstrap.hpp"

namespace latticewake::interop::bootstrap_v6 {

constexpr std::uint32_t kContractVersion = 6;
constexpr std::size_t kMaximumProposalEvents =
    sim::bootstrap::kD4MaximumBootstrapWeatherEvents;

/*
 * Owned, pointer-free climate setup at the composition boundary.  A manifest
 * is rebuilt and validated from this fixed-image specification, and event
 * spans are formed only over this object's bounded array during admission.
 * This is not a clock source: universe_tick is supplied as an explicit,
 * pinned proposal head and D4 bootstrap currently admits tick one only.
 */
struct D4BootstrapClimateInputV6 final {
  universe::climate::ClimateManifestSpec manifest{};
  std::uint64_t proposal_input_digest = 0;
  std::uint64_t proposal_output_digest = 0;
  std::uint64_t proposal_universe_tick = 0;
  std::uint64_t deterministic_seed = 0;
  bool scalar_cpu_fallback_complete = false;
  std::uint32_t emitted_event_count = 0;
  std::array<universe::climate::WeatherEvent, kMaximumProposalEvents>
      emitted_events{};
};

/*
 * The installed product's absolute content root is copied into this request.
 * Receipt loading opens it descriptor-by-descriptor and verifies the receipt
 * SHA-256, FNV-1a identity, LTC1 canonical bytes, and catalog before this
 * factory sees it.  Session/seed are simulation identity inputs; callers
 * cannot select content entries, kits, or catalog generations here.
 */
struct D4BootstrapRequestV6 final {
  std::uint32_t contract_version = kContractVersion;
  std::string content_root{};
  sim::SimulationConfig base_config{};
  D4BootstrapClimateInputV6 climate{};
};

enum class Status : std::uint32_t {
  Ready = ARENA_D4_BOOTSTRAP_READY_V6,
  InvalidRequest = ARENA_D4_BOOTSTRAP_INVALID_REQUEST_V6,
  ContentReceiptRejected = ARENA_D4_BOOTSTRAP_CONTENT_RECEIPT_REJECTED_V6,
  ForeignContentHead = ARENA_D4_BOOTSTRAP_FOREIGN_CONTENT_HEAD_V6,
  ClimateRejected = ARENA_D4_BOOTSTRAP_CLIMATE_REJECTED_V6,
  AdmissionRejected = ARENA_D4_BOOTSTRAP_ADMISSION_REJECTED_V6,
  AllocationFailure = ARENA_D4_BOOTSTRAP_ALLOCATION_FAILURE_V6,
  CandidateConsumed = ARENA_D4_BOOTSTRAP_CANDIDATE_CONSUMED_V6,
  HandleCapacity = ARENA_D4_BOOTSTRAP_HANDLE_CAPACITY_V6,
  HandlePublicationRejected = ARENA_D4_BOOTSTRAP_HANDLE_PUBLICATION_REJECTED_V6,
};

struct Result final {
  Status status = Status::InvalidRequest;
  content::runtime::ReceiptLoadStatus content_status =
      content::runtime::ReceiptLoadStatus::InvalidRootPath;
  universe::climate::ManifestStatus climate_status =
      universe::climate::ManifestStatus::MissingIdentity;
  sim::bootstrap::D4BootstrapReceipt bootstrap{};
  arena_d4_bootstrap_handoff_v6 handoff{};
};

class Candidate final {
 public:
  Candidate() noexcept;
  ~Candidate();
  Candidate(Candidate&&) noexcept;
  Candidate& operator=(Candidate&&) noexcept;
  Candidate(const Candidate&) = delete;
  Candidate& operator=(const Candidate&) = delete;

 private:
  struct Storage;
  std::unique_ptr<Storage> storage_{};
  bool consumed_ = false;

  friend Result make_d4_bootstrap_candidate_v6(const D4BootstrapRequestV6&,
                                                Candidate&) noexcept;
  friend Result make_d4_bootstrap_simulation_v6(Candidate&,
                                                 std::optional<sim::Simulation>&)
      noexcept;
  friend Result publish_d4_bootstrap_candidate_v6(
      Candidate&, arena_simulation_handle*) noexcept;
};

/*
 * Validates the package receipt/object and produces setup data only.  A
 * failure preserves `candidate`; Ready atomically replaces it with an owned
 * candidate.  The fixed D4 v6 pin is 66 authored arrays represented by 67
 * catalog identities at generation one, not a caller-selected catalog head.
 */
[[nodiscard]] Result make_d4_bootstrap_candidate_v6(
    const D4BootstrapRequestV6& request, Candidate& candidate) noexcept;

/*
 * The sole live-construction handoff in this lane.  It calls
 * sim::bootstrap::make_d4_bootstrap_simulation, which deep-copies the
 * candidate's climate setup before return.  Ready publishes only `output`;
 * failures leave it unchanged.  A successful candidate is single-use, so it
 * cannot become a second live simulation authority or handle registry.
 */
[[nodiscard]] Result make_d4_bootstrap_simulation_v6(
    Candidate& candidate, std::optional<sim::Simulation>& output) noexcept;

/*
 * Production live-handle handoff.  The existing simulation C-ABI registry
 * owns handle allocation through publish_bootstrapped_simulation_v6; this
 * factory owns only receipt/climate/bootstrap validation. `out_handle` is
 * untouched unless Simulation construction, registry publication, and the
 * exact admitted-catalog resident-ghost AI opt-in all succeed. A failed AI
 * opt-in destroys the staged registry handle. The candidate is consumed only
 * after that complete publication.
 */
[[nodiscard]] Result publish_d4_bootstrap_candidate_v6(
    Candidate& candidate, arena_simulation_handle* out_handle) noexcept;

}  // namespace latticewake::interop::bootstrap_v6
