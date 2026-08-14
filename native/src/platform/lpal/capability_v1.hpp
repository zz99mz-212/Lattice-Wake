#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace latticewake::platform::lpal {

inline constexpr std::uint32_t kCapabilityReceiptSchemaV1 = 1;
inline constexpr std::size_t kDeviceUuidBytesV1 = 16;

enum class BackendV1 : std::uint8_t {
  CpuSafe = 1,
  Vulkan = 2,
};

enum class CapabilityErrorV1 : std::uint8_t {
  None = 0,
  InvalidSchema,
  MissingIdentity,
  MissingGeneration,
  InvalidApiVersion,
  MissingQueue,
  MissingMemoryBudget,
  InvalidFeatureCombination,
};

// Immutable-by-convention value receipt.  It describes one exact backend
// generation and is presentation evidence only; it never admits gameplay or
// mutates canonical state.
struct CapabilityReceiptV1 final {
  std::uint32_t schema_version{kCapabilityReceiptSchemaV1};
  BackendV1 backend{BackendV1::CpuSafe};
  bool available{true};
  bool loader_attempted{};
  bool dynamic_rendering{};
  bool synchronization2{};
  bool timeline_semaphore{};
  bool storage_image_rgba8{};
  bool storage_image_r32_uint{};
  bool robust_buffer_access{};
  std::uint32_t loader_api_version{};
  std::uint32_t device_api_version{};
  std::uint32_t vendor_id{};
  std::uint32_t device_id{};
  std::uint32_t driver_version{};
  std::uint32_t queue_family{};
  std::uint64_t device_generation{1};
  std::uint64_t device_local_budget_bytes{};
  std::uint64_t host_visible_budget_bytes{};
  std::uint64_t shader_module_hash{};
  std::array<std::uint8_t, kDeviceUuidBytesV1> device_uuid{};
  std::string device_name{"CPU Safe"};
  std::string driver_name{"owned-reference"};
  std::string driver_info{"no-gpu-loader"};
};

struct CapabilityValidationV1 final {
  CapabilityErrorV1 error{CapabilityErrorV1::None};
  std::uint64_t receipt_hash{};

  [[nodiscard]] bool ok() const noexcept {
    return error == CapabilityErrorV1::None;
  }
};

[[nodiscard]] CapabilityValidationV1 validate_capability_receipt_v1(
    const CapabilityReceiptV1& receipt) noexcept;

[[nodiscard]] CapabilityReceiptV1 cpu_safe_capability_receipt_v1(
    std::uint64_t generation = 1) noexcept;

}  // namespace latticewake::platform::lpal
