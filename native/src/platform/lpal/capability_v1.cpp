#include "platform/lpal/capability_v1.hpp"

#include <span>
#include <string_view>
#include <type_traits>

namespace latticewake::platform::lpal {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint32_t kVulkan13 = (1U << 22U) | (3U << 12U);

void hash_byte(std::uint64_t& hash, std::uint8_t value) noexcept {
  hash ^= value;
  hash *= kFnvPrime;
}

template <typename T>
void hash_integer(std::uint64_t& hash, T value) noexcept {
  using Raw = std::remove_cv_t<T>;
  using Unsigned = std::make_unsigned_t<Raw>;
  std::uint64_t bits =
      static_cast<std::uint64_t>(static_cast<Unsigned>(value));
  for (std::size_t byte = 0; byte < sizeof(Raw); ++byte) {
    hash_byte(hash, static_cast<std::uint8_t>(bits & UINT64_C(0xff)));
    bits >>= 8U;
  }
}

void hash_text(std::uint64_t& hash, std::string_view value) noexcept {
  hash_integer(hash, value.size());
  for (char character : value) {
    hash_byte(hash, static_cast<std::uint8_t>(character));
  }
}

[[nodiscard]] bool uuid_nonzero(
    const std::array<std::uint8_t, kDeviceUuidBytesV1>& uuid) noexcept {
  for (std::uint8_t byte : uuid) {
    if (byte != 0) return true;
  }
  return false;
}

[[nodiscard]] std::uint64_t hash_receipt(
    const CapabilityReceiptV1& receipt) noexcept {
  std::uint64_t hash = kFnvOffset;
  hash_integer(hash, receipt.schema_version);
  hash_integer(hash, static_cast<std::uint8_t>(receipt.backend));
  hash_integer(hash, static_cast<std::uint8_t>(receipt.available));
  hash_integer(hash, static_cast<std::uint8_t>(receipt.loader_attempted));
  hash_integer(hash, static_cast<std::uint8_t>(receipt.dynamic_rendering));
  hash_integer(hash, static_cast<std::uint8_t>(receipt.synchronization2));
  hash_integer(hash, static_cast<std::uint8_t>(receipt.timeline_semaphore));
  hash_integer(hash, static_cast<std::uint8_t>(receipt.storage_image_rgba8));
  hash_integer(hash, static_cast<std::uint8_t>(receipt.storage_image_r32_uint));
  hash_integer(hash, static_cast<std::uint8_t>(receipt.robust_buffer_access));
  hash_integer(hash, receipt.loader_api_version);
  hash_integer(hash, receipt.device_api_version);
  hash_integer(hash, receipt.vendor_id);
  hash_integer(hash, receipt.device_id);
  hash_integer(hash, receipt.driver_version);
  hash_integer(hash, receipt.queue_family);
  hash_integer(hash, receipt.device_generation);
  hash_integer(hash, receipt.device_local_budget_bytes);
  hash_integer(hash, receipt.host_visible_budget_bytes);
  hash_integer(hash, receipt.shader_module_hash);
  for (std::uint8_t byte : receipt.device_uuid) hash_byte(hash, byte);
  hash_text(hash, receipt.device_name);
  hash_text(hash, receipt.driver_name);
  hash_text(hash, receipt.driver_info);
  return hash;
}

}  // namespace

CapabilityValidationV1 validate_capability_receipt_v1(
    const CapabilityReceiptV1& receipt) noexcept {
  CapabilityValidationV1 result{};
  if (receipt.schema_version != kCapabilityReceiptSchemaV1) {
    result.error = CapabilityErrorV1::InvalidSchema;
    return result;
  }
  if (receipt.device_generation == 0) {
    result.error = CapabilityErrorV1::MissingGeneration;
    return result;
  }
  if (receipt.device_name.empty() || receipt.driver_name.empty() ||
      receipt.driver_info.empty()) {
    result.error = CapabilityErrorV1::MissingIdentity;
    return result;
  }

  if (receipt.backend == BackendV1::CpuSafe) {
    if (!receipt.available || receipt.loader_attempted ||
        receipt.loader_api_version != 0 || receipt.device_api_version != 0 ||
        receipt.vendor_id != 0 || receipt.device_id != 0 ||
        receipt.shader_module_hash != 0 || uuid_nonzero(receipt.device_uuid) ||
        receipt.dynamic_rendering || receipt.synchronization2 ||
        receipt.timeline_semaphore || receipt.storage_image_rgba8 ||
        receipt.storage_image_r32_uint) {
      result.error = CapabilityErrorV1::InvalidFeatureCombination;
      return result;
    }
  } else if (receipt.backend == BackendV1::Vulkan) {
    if (!receipt.loader_attempted || receipt.device_name.empty() ||
        receipt.vendor_id == 0 || receipt.device_id == 0 ||
        receipt.driver_version == 0 || !uuid_nonzero(receipt.device_uuid)) {
      result.error = CapabilityErrorV1::MissingIdentity;
      return result;
    }
    if (receipt.loader_api_version < kVulkan13 ||
        receipt.device_api_version < kVulkan13) {
      result.error = CapabilityErrorV1::InvalidApiVersion;
      return result;
    }
    if (!receipt.available || !receipt.storage_image_rgba8 ||
        !receipt.storage_image_r32_uint || receipt.shader_module_hash == 0) {
      result.error = CapabilityErrorV1::InvalidFeatureCombination;
      return result;
    }
    if (receipt.queue_family == UINT32_MAX) {
      result.error = CapabilityErrorV1::MissingQueue;
      return result;
    }
    if (receipt.device_local_budget_bytes == 0 ||
        receipt.host_visible_budget_bytes == 0) {
      result.error = CapabilityErrorV1::MissingMemoryBudget;
      return result;
    }
  } else {
    result.error = CapabilityErrorV1::InvalidFeatureCombination;
    return result;
  }

  result.receipt_hash = hash_receipt(receipt);
  return result;
}

CapabilityReceiptV1 cpu_safe_capability_receipt_v1(
    std::uint64_t generation) noexcept {
  CapabilityReceiptV1 result{};
  result.device_generation = generation;
  return result;
}

}  // namespace latticewake::platform::lpal
