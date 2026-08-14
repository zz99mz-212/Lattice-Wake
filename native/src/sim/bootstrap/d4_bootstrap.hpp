#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "content/binding/binding.hpp"
#include "content/catalog/catalog.hpp"
#include "gameplay/climate/climate_gameplay.hpp"
#include "sim/bootstrap/d4_content_setup.hpp"
#include "sim/tick/simulation.hpp"

// D4 bootstrap is a setup-time admission gate.  It consumes already admitted
// immutable content and climate inputs, copies only their identity heads into
// its result, and produces the transient SimulationConfig setup input.  It is
// not a second simulation, content loader, climate reducer, or save authority.
namespace latticewake::sim::bootstrap {

constexpr std::uint32_t kD4BootstrapContractVersion = 1;
constexpr std::size_t kD4RequiredCatalogEntryCount = 67;
constexpr std::size_t kD4MaximumBootstrapWeatherEvents = 4;
constexpr std::size_t kD4BootstrapReceiptBytes = 104;
constexpr std::uint8_t kNoContentEntry = 0xffU;

struct D4ContentHead final {
  std::uint64_t catalog_digest = 0;
  std::uint32_t content_generation = 0;
  std::uint32_t canonical_bytes = 0;

  friend constexpr bool operator==(const D4ContentHead &,
                                   const D4ContentHead &) = default;
};

struct D4ClimateHead final {
  std::uint64_t manifest_id = 0;
  std::uint64_t manifest_generation = 0;
  std::uint64_t manifest_digest = 0;
  std::uint64_t proposal_input_digest = 0;
  std::uint64_t proposal_output_digest = 0;
  std::uint64_t proposal_universe_tick = 0;

  friend constexpr bool operator==(const D4ClimateHead &,
                                   const D4ClimateHead &) = default;
};

enum class D4Control : std::uint8_t { Q = 0, W, D, Count };
constexpr std::size_t kD4ActiveControlCount =
    static_cast<std::size_t>(D4Control::Count);

enum class D4ActiveKit : std::uint8_t {
  SpectralStrike = 1,
  RoutePulse,
  CausalBandage,
};

struct D4ActiveControlBinding final {
  D4Control control = D4Control::Q;
  D4ActiveKit kit = D4ActiveKit::SpectralStrike;
  ActionKind action = ActionKind::Wait;
  // All currently executable controls are pinned after reconciliation: Q to
  // Spectral Strike, W to Route Pulse, and D to Causal Bandage. `kNoContentEntry`
  // remains available for a future explicitly runtime-only action, never as a
  // way to conceal an authored-kit mismatch.
  std::uint8_t content_entry = kNoContentEntry;
};

enum class BootstrapStatus : std::uint8_t {
  Ready = 0,
  MissingCatalog,
  MissingClimateManifest,
  InvalidConfiguration,
  ForeignContentHead,
  CatalogEncodingRejected,
  CatalogIdentityMismatch,
  CatalogRequirementMissing,
  CatalogRelationshipMissing,
  UnsupportedRequestedKit,
  InvalidClimateManifest,
  ClimateContextMismatch,
  ForeignClimateHead,
  ProposalNotCpuAuthoritative,
  ProposalTooLarge,
  InvalidWeatherProposal,
  BindingImageRejected,
};

// Exactly Q, W, and D are present in the D4 bootstrap's executable kit. Any
// E/R/F request is rejected rather than appearing active because it was merely
// authored or presented elsewhere.
constexpr std::uint8_t kD4ControlMaskQ = 1U << 0U;
constexpr std::uint8_t kD4ControlMaskW = 1U << 1U;
constexpr std::uint8_t kD4ControlMaskD = 1U << 2U;
constexpr std::uint8_t kD4SupportedControlMask =
    kD4ControlMaskQ | kD4ControlMaskW | kD4ControlMaskD;

struct D4BootstrapRequest final {
  const content::catalog::Catalog *catalog = nullptr;
  const gameplay::climate::contract::ClimateManifest *climate_manifest = nullptr;
  gameplay::climate::ClimateGameplayProposal climate_proposal{};
  // Heads are supplied by the content/climate composition owner and checked
  // against the actual admitted inputs. A zero or foreign head never selects
  // a similarly shaped catalog or manifest.
  D4ContentHead expected_content{};
  D4ClimateHead expected_climate{};
  SimulationConfig base_config{};
  std::uint8_t requested_control_mask = kD4SupportedControlMask;
};

struct D4BootstrapReceipt final {
  std::uint32_t contract_version = kD4BootstrapContractVersion;
  BootstrapStatus status = BootstrapStatus::MissingCatalog;
  content::catalog::AdmissionStatus catalog_status =
      content::catalog::AdmissionStatus::InvalidHeader;
  content::binding::BindStatus binding_status =
      content::binding::BindStatus::NullCatalog;
  gameplay::climate::contract::WeatherEventStatus weather_status =
      gameplay::climate::contract::WeatherEventStatus::Valid;
  std::uint32_t examined_catalog_entries = 0;
  std::uint32_t examined_relationships = 0;
  std::uint32_t examined_weather_events = 0;
  D4ContentHead content{};
  D4ClimateHead climate{};
};

struct D4BootstrapResult final {
  D4BootstrapReceipt receipt{};
  // Immutable setup-time catalog interpretation. It remains a content
  // consumer, never simulation authority; AI/presentation may consume this
  // same image without independently resolving catalog identities.
  content::binding::BindingImage binding{};
  // Valid only when receipt.status == Ready. Its pointer/span inputs belong to
  // the request caller and are copied by Simulation during construction.
  SimulationConfig simulation_config{};
  std::array<D4ActiveControlBinding, kD4ActiveControlCount> active_controls{};
};

// Builds a simulation only from a successful bootstrap result. Simulation
// copies/deep-copies all setup authority before returning; it never retains
// the catalog or caller-owned climate proposal span.
[[nodiscard]] std::optional<Simulation>
make_d4_bootstrap_simulation(const D4BootstrapResult &result) noexcept;

enum class ReceiptEncodingStatus : std::uint8_t {
  Ready = 0,
  BufferTooSmall,
  InvalidReceipt,
};

struct ReceiptEncoding final {
  ReceiptEncodingStatus status = ReceiptEncodingStatus::InvalidReceipt;
  std::size_t bytes_written = 0;
  std::uint64_t digest = 0;
};

// O(N log N) at worst (catalog canonical encoding), with N <= 64 and a fixed
// maximum of four weather events. No filesystem, allocator, renderer, device,
// training, or simulation tick work occurs here. Failure returns a zeroed
// configuration and never mutates any caller-owned authority.
[[nodiscard]] D4BootstrapResult
make_d4_bootstrap(const D4BootstrapRequest &request) noexcept;

// Fixed semantic little-endian record for log/replay admission evidence. A
// failed call leaves output unchanged and a digest is never identity proof.
[[nodiscard]] ReceiptEncoding encode_d4_bootstrap_receipt_le(
    const D4BootstrapReceipt &receipt, std::span<std::byte> output) noexcept;

} // namespace latticewake::sim::bootstrap
