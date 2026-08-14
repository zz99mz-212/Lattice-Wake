#pragma once

#include "platform/lpal/capability_v1.hpp"
#include "render/core/scene_packet_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace latticewake::render::backends::vulkan::composition::v1 {

inline constexpr std::uint32_t kCompositionContractVersionV1 = 1;
inline constexpr std::size_t kCompositionFramesInFlightV1 = 3;
inline constexpr std::uint32_t kCompositionWorkgroupXV1 = 8;
inline constexpr std::uint32_t kCompositionWorkgroupYV1 = 8;
inline constexpr std::uint32_t kCompositionWorkgroupZV1 = 1;
inline constexpr std::uint32_t kCompositionMaximumImageCountV1 = 16;
inline constexpr std::uint32_t kCompositionColorAttachmentUsageV1 = 0x10U;
inline constexpr std::uint32_t kCompositionPresentLayoutV1 = 1'000'001'002U;

enum class CompositionMemoryBudgetSourceV1 : std::uint8_t {
  HeapCapacityOnly = 1,
  VulkanExtMemoryBudget = 2,
};

// These are placement policies for persistent render resources. They do not
// cap simulation, content, actors, worlds, or dimensions.
struct CompositionBudgetPolicyV1 final {
  std::uint32_t consumer_device_numerator{1};
  std::uint32_t consumer_device_denominator{64};
  std::uint32_t consumer_host_numerator{1};
  std::uint32_t consumer_host_denominator{128};
  std::uint32_t prosumer_device_numerator{1};
  std::uint32_t prosumer_device_denominator{32};
  std::uint32_t prosumer_host_numerator{1};
  std::uint32_t prosumer_host_denominator{64};
  std::size_t scheduler_device_cap_bytes{};
  std::size_t scheduler_host_cap_bytes{};
};

enum class CompositionProfileV1 : std::uint8_t {
  Consumer = 1,
  Prosumer = 2,
};

struct CompositionSurfaceBindingV1 final {
  std::uint64_t device_generation{};
  std::uint64_t surface_generation{};
  std::uint32_t width{};
  std::uint32_t height{};
  std::uint32_t format{};
  std::uint32_t color_space{};
  std::uint32_t image_count{};
  std::uint32_t image_usage{};
  std::uint32_t present_layout{};
};

// This is proposal/evidence data supplied by the future native composition
// owner. It is deliberately not an admission token. Public values and hashes
// cannot prove Vulkan object ownership, GPU execution, or synchronization.
struct CompositionEvidenceV1 final {
  std::uint32_t contract_version{kCompositionContractVersionV1};
  platform::lpal::CapabilityReceiptV1 capability{};
  std::uint64_t capability_receipt_hash{};
  CompositionSurfaceBindingV1 surface{};
  CompositionProfileV1 profile{CompositionProfileV1::Consumer};
  CompositionBudgetPolicyV1 budget{};
  CompositionMemoryBudgetSourceV1 memory_budget_source{
      CompositionMemoryBudgetSourceV1::HeapCapacityOnly};

  std::uint64_t shader_module_hash{};
  std::uint64_t pipeline_identity_hash{};
  std::uint64_t descriptor_layout_identity_hash{};
  std::uint32_t workgroup_x{kCompositionWorkgroupXV1};
  std::uint32_t workgroup_y{kCompositionWorkgroupYV1};
  std::uint32_t workgroup_z{kCompositionWorkgroupZV1};
  std::size_t record_capacity{};
  std::uint32_t upload_slot_count{};
  // Each entry is one complete persistent upload slot. The total below must
  // equal the overflow-checked sum of all three entries.
  std::array<std::size_t, kCompositionFramesInFlightV1>
      upload_slot_capacity_bytes{};
  std::size_t upload_capacity_bytes{};
  std::size_t persistent_device_bytes{};
  std::size_t persistent_host_bytes{};
  std::size_t warmup_object_creations{};
  std::size_t warmup_readback_bytes{};
  std::size_t observed_steady_state_frames{};
  std::size_t steady_state_object_creations{};
  std::size_t steady_state_readback_bytes{};
  std::uint64_t warmup_gpu_hash{};
  std::uint64_t warmup_cpu_hash{};

  bool persistent_resources{};
  bool warmup_sealed{};
  bool exact_warmup_parity{};
  bool steady_state_readback_disabled{};
  bool direct_swapchain_recording{};

  // These two fields describe whether the missing native seams have actually
  // been supplied by an internal owner. They are never enough to mint an
  // admission; the result remains proposal validation only.
  bool presentation_direct_record_seam_available{};
  bool production_direct_admission_issuer_available{};
  bool format_path_admitted{};
};

enum class CompositionGateErrorV1 : std::uint8_t {
  None = 0,
  InvalidConfiguration,
  InvalidCapabilityReceipt,
  InvalidSurface,
  InvalidShaderRecipe,
  InvalidResourceEvidence,
  ResourceBudgetExceeded,
  MemoryBudgetUnavailable,
  FormatPathUnavailable,
  PresentationDirectSeamUnavailable,
  DirectAdmissionIssuerUnavailable,
};

struct CompositionGateResultV1 final {
  CompositionGateErrorV1 error{CompositionGateErrorV1::None};
  std::uint64_t capability_receipt_hash{};
  std::size_t capability_device_budget_bytes{};
  std::size_t governed_device_budget_bytes{};
  std::size_t capability_host_budget_bytes{};
  std::size_t governed_host_budget_bytes{};

  // Always false for this proposal validator. A future private issuer must
  // turn independently observed evidence into a non-forgeable admission.
  bool admission_proved{};

  [[nodiscard]] bool structurally_valid() const noexcept {
    return error == CompositionGateErrorV1::None;
  }
};

// Validates the bounded, immutable evidence shape and derives resource
// placement budgets from the hardware receipt. It never creates Vulkan
// objects, accepts a source ticket, records commands, or admits a renderer.
[[nodiscard]] CompositionGateResultV1 evaluate_composition_evidence_v1(
    const CompositionEvidenceV1 &evidence) noexcept;

// Stable binding for the future private admission issuer. This is a proposal
// identity only; it intentionally does not authenticate caller-supplied
// evidence.
[[nodiscard]] std::uint64_t composition_evidence_binding_v1(
    const CompositionEvidenceV1 &evidence) noexcept;

}  // namespace latticewake::render::backends::vulkan::composition::v1
