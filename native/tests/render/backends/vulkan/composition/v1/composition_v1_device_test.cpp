#include "render/backends/vulkan/composition/v1/composition_v1.hpp"

#include <vulkan/vulkan.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <string_view>
#include <type_traits>
#include <vector>

using namespace latticewake;
namespace composition =
    latticewake::render::backends::vulkan::composition::v1;

namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

template <typename T>
std::uintptr_t handle(T value) noexcept {
  if constexpr (std::is_pointer_v<T>)
    return reinterpret_cast<std::uintptr_t>(value);
  else
    return static_cast<std::uintptr_t>(value);
}

bool has_instance_extension(const char *name) {
  std::uint32_t count{};
  if (vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr) !=
          VK_SUCCESS ||
      count > 256) {
    return false;
  }
  std::array<VkExtensionProperties, 256> extensions{};
  if (vkEnumerateInstanceExtensionProperties(nullptr, &count,
                                             extensions.data()) != VK_SUCCESS)
    return false;
  for (std::uint32_t index = 0; index < count; ++index) {
    if (std::strcmp(extensions[index].extensionName, name) == 0) return true;
  }
  return false;
}

bool has_device_extension(VkPhysicalDevice physical, const char *name) {
  std::uint32_t count{};
  if (vkEnumerateDeviceExtensionProperties(physical, nullptr, &count,
                                           nullptr) != VK_SUCCESS ||
      count > 512) {
    return false;
  }
  std::array<VkExtensionProperties, 512> extensions{};
  if (vkEnumerateDeviceExtensionProperties(physical, nullptr, &count,
                                           extensions.data()) != VK_SUCCESS)
    return false;
  for (std::uint32_t index = 0; index < count; ++index) {
    if (std::strcmp(extensions[index].extensionName, name) == 0) return true;
  }
  return false;
}

struct DeviceChoice final {
  VkPhysicalDevice physical{};
  std::uint32_t queue_family{UINT32_MAX};
  VkSurfaceCapabilitiesKHR surface_capabilities{};
  VkSurfaceFormatKHR surface_format{};
};

struct MemoryObservationV1 final {
  std::uint64_t device_heap_capacity_bytes{};
  std::uint64_t host_heap_capacity_bytes{};
  std::uint64_t device_driver_budget_bytes{};
  std::uint64_t host_driver_budget_bytes{};
  bool memory_budget_extension_advertised{};
  bool driver_budget_available{};
};

DeviceChoice choose_rx6600(VkInstance instance, VkSurfaceKHR surface) {
  std::uint32_t count{};
  if (vkEnumeratePhysicalDevices(instance, &count, nullptr) != VK_SUCCESS ||
      count == 0 || count > 32)
    return {};
  std::array<VkPhysicalDevice, 32> devices{};
  if (vkEnumeratePhysicalDevices(instance, &count, devices.data()) !=
      VK_SUCCESS)
    return {};
  for (std::uint32_t device_index = 0; device_index < count; ++device_index) {
    const VkPhysicalDevice physical = devices[device_index];
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(physical, &properties);
    if (std::string_view(properties.deviceName).find("RX 6600") ==
        std::string_view::npos)
      continue;
    if (!has_device_extension(physical, VK_KHR_SWAPCHAIN_EXTENSION_NAME))
      continue;
    std::uint32_t queue_count{};
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &queue_count, nullptr);
    if (queue_count == 0 || queue_count > 64) continue;
    std::array<VkQueueFamilyProperties, 64> queues{};
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &queue_count,
                                             queues.data());
    for (std::uint32_t queue = 0; queue < queue_count; ++queue) {
      VkBool32 present_support = VK_FALSE;
      if (vkGetPhysicalDeviceSurfaceSupportKHR(physical, queue, surface,
                                               &present_support) != VK_SUCCESS)
        continue;
      if (queues[queue].queueCount == 0 ||
          (queues[queue].queueFlags & VK_QUEUE_GRAPHICS_BIT) == 0 ||
          present_support != VK_TRUE)
        continue;
      VkSurfaceCapabilitiesKHR capabilities{};
      if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical, surface,
                                                    &capabilities) !=
          VK_SUCCESS)
        continue;
      std::uint32_t format_count{};
      if (vkGetPhysicalDeviceSurfaceFormatsKHR(physical, surface, &format_count,
                                               nullptr) != VK_SUCCESS ||
          format_count == 0 || format_count > 64)
        continue;
      std::array<VkSurfaceFormatKHR, 64> formats{};
      if (vkGetPhysicalDeviceSurfaceFormatsKHR(physical, surface, &format_count,
                                               formats.data()) != VK_SUCCESS)
        continue;
      return {physical, queue, capabilities, formats[0]};
    }
  }
  return {};
}

std::uint64_t hash_shader_file(const char *path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) return 0;
  const std::vector<char> bytes((std::istreambuf_iterator<char>(input)), {});
  std::uint64_t hash = kFnvOffset;
  for (const char byte : bytes) {
    hash ^= static_cast<std::uint64_t>(
        static_cast<std::uint8_t>(static_cast<unsigned char>(byte)));
    hash *= kFnvPrime;
  }
  return hash;
}

platform::lpal::CapabilityReceiptV1 make_capability(
    VkPhysicalDevice physical, std::uint32_t queue_family,
    std::uint64_t shader_hash, MemoryObservationV1 &memory_observation) {
  VkPhysicalDeviceIDProperties id{};
  id.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES;
  VkPhysicalDeviceDriverProperties driver{};
  driver.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES;
  driver.pNext = &id;
  VkPhysicalDeviceProperties2 properties{};
  properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
  properties.pNext = &driver;
  vkGetPhysicalDeviceProperties2(physical, &properties);

  VkPhysicalDeviceMemoryProperties memory{};
  vkGetPhysicalDeviceMemoryProperties(physical, &memory);
  std::uint64_t device_bytes{};
  std::uint64_t host_bytes{};
  for (std::uint32_t index = 0; index < memory.memoryHeapCount; ++index) {
    if ((memory.memoryHeaps[index].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) !=
        0)
      device_bytes += memory.memoryHeaps[index].size;
    else
      host_bytes += memory.memoryHeaps[index].size;
  }
  if (host_bytes == 0) host_bytes = device_bytes;
  memory_observation.device_heap_capacity_bytes = device_bytes;
  memory_observation.host_heap_capacity_bytes = host_bytes;
  memory_observation.memory_budget_extension_advertised =
      has_device_extension(physical, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
  if (memory_observation.memory_budget_extension_advertised) {
    VkPhysicalDeviceMemoryBudgetPropertiesEXT budget{};
    budget.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT;
    VkPhysicalDeviceMemoryProperties2 properties2{};
    properties2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2;
    properties2.pNext = &budget;
    vkGetPhysicalDeviceMemoryProperties2(physical, &properties2);
    for (std::uint32_t index = 0;
         index < properties2.memoryProperties.memoryHeapCount; ++index) {
      if ((properties2.memoryProperties.memoryHeaps[index].flags &
           VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0)
        memory_observation.device_driver_budget_bytes += budget.heapBudget[index];
      else
        memory_observation.host_driver_budget_bytes += budget.heapBudget[index];
    }
    memory_observation.driver_budget_available =
        memory_observation.device_driver_budget_bytes != 0 &&
        memory_observation.host_driver_budget_bytes != 0;
  }
  const std::uint64_t device_budget =
      memory_observation.driver_budget_available
          ? memory_observation.device_driver_budget_bytes
          : device_bytes;
  const std::uint64_t host_budget =
      memory_observation.driver_budget_available
          ? memory_observation.host_driver_budget_bytes
          : host_bytes;

  VkFormatProperties rgba{};
  VkFormatProperties r32{};
  vkGetPhysicalDeviceFormatProperties(physical, VK_FORMAT_R8G8B8A8_UINT,
                                      &rgba);
  vkGetPhysicalDeviceFormatProperties(physical, VK_FORMAT_R32_UINT, &r32);

  VkPhysicalDeviceVulkan13Features features13{};
  features13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
  VkPhysicalDeviceVulkan12Features features12{};
  features12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
  features12.pNext = &features13;
  VkPhysicalDeviceFeatures2 features{};
  features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
  features.pNext = &features12;
  vkGetPhysicalDeviceFeatures2(physical, &features);

  std::uint32_t loader_api{};
  if (vkEnumerateInstanceVersion(&loader_api) != VK_SUCCESS) loader_api = 0;
  platform::lpal::CapabilityReceiptV1 result{};
  result.backend = platform::lpal::BackendV1::Vulkan;
  result.available = true;
  result.loader_attempted = true;
  result.dynamic_rendering = features13.dynamicRendering == VK_TRUE;
  result.synchronization2 = features13.synchronization2 == VK_TRUE;
  result.timeline_semaphore = features12.timelineSemaphore == VK_TRUE;
  result.storage_image_rgba8 =
      (rgba.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT) != 0;
  result.storage_image_r32_uint =
      (r32.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT) != 0;
  result.robust_buffer_access = features.features.robustBufferAccess == VK_TRUE;
  result.loader_api_version = loader_api;
  result.device_api_version = properties.properties.apiVersion;
  result.vendor_id = properties.properties.vendorID;
  result.device_id = properties.properties.deviceID;
  result.driver_version = properties.properties.driverVersion;
  result.queue_family = queue_family;
  result.device_generation = 41;
  result.device_local_budget_bytes = device_budget;
  result.host_visible_budget_bytes = host_budget;
  result.shader_module_hash = shader_hash;
  std::memcpy(result.device_uuid.data(), id.deviceUUID, result.device_uuid.size());
  result.device_name = properties.properties.deviceName;
  result.driver_name = driver.driverName;
  result.driver_info = driver.driverInfo;
  return result;
}

}  // namespace

int main(int argc, char **argv) {
  if (argc < 2) {
    std::cout << "SKIP: composition device probe requires generated SPIR-V\n";
    return 77;
  }
  if (!has_instance_extension(VK_KHR_SURFACE_EXTENSION_NAME) ||
      !has_instance_extension(VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME)) {
    std::cout << "SKIP: Vulkan headless surface extensions unavailable\n";
    return 77;
  }

  const std::array extensions{VK_KHR_SURFACE_EXTENSION_NAME,
                              VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME};
  const VkApplicationInfo application{VK_STRUCTURE_TYPE_APPLICATION_INFO,
                                      nullptr,
                                      "Latticewake composition v1 probe",
                                      1,
                                      "Latticewake",
                                      1,
                                      VK_API_VERSION_1_3};
  const VkInstanceCreateInfo instance_info{
      VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
      nullptr,
      0,
      &application,
      0,
      nullptr,
      static_cast<std::uint32_t>(extensions.size()),
      extensions.data()};
  VkInstance instance{};
  if (vkCreateInstance(&instance_info, nullptr, &instance) != VK_SUCCESS) {
    std::cout << "SKIP: Vulkan 1.3 instance unavailable\n";
    return 77;
  }
  const auto destroy_instance = [&]() {
    vkDestroyInstance(instance, nullptr);
  };
  const auto create_headless =
      reinterpret_cast<PFN_vkCreateHeadlessSurfaceEXT>(
          vkGetInstanceProcAddr(instance, "vkCreateHeadlessSurfaceEXT"));
  if (create_headless == nullptr) {
    destroy_instance();
    std::cout << "SKIP: headless surface entry point unavailable\n";
    return 77;
  }
  const VkHeadlessSurfaceCreateInfoEXT surface_info{
      VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT, nullptr, 0};
  VkSurfaceKHR surface{};
  if (create_headless(instance, &surface_info, nullptr, &surface) !=
      VK_SUCCESS) {
    destroy_instance();
    std::cout << "SKIP: headless surface creation unavailable\n";
    return 77;
  }
  const DeviceChoice choice = choose_rx6600(instance, surface);
  if (choice.physical == VK_NULL_HANDLE) {
    vkDestroySurfaceKHR(instance, surface, nullptr);
    destroy_instance();
    std::cout << "SKIP: AMD Radeon RX 6600 graphics/present queue unavailable\n";
    return 77;
  }

  const std::uint64_t shader_hash = hash_shader_file(argv[1]);
  if (shader_hash == 0) {
    vkDestroySurfaceKHR(instance, surface, nullptr);
    destroy_instance();
    std::cout << "SKIP: generated SPIR-V could not be hashed\n";
    return 77;
  }
  MemoryObservationV1 memory_observation{};
  const auto capability = make_capability(
      choice.physical, choice.queue_family, shader_hash, memory_observation);
  const auto capability_validation =
      platform::lpal::validate_capability_receipt_v1(capability);
  if (!capability_validation.ok()) {
    std::cout << "SKIP: RX6600 does not satisfy LPAL Vulkan receipt, error="
              << static_cast<unsigned>(capability_validation.error) << '\n';
    vkDestroySurfaceKHR(instance, surface, nullptr);
    destroy_instance();
    return 77;
  }

  VkPhysicalDeviceVulkan13Features supported13{};
  supported13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
  VkPhysicalDeviceVulkan12Features supported12{};
  supported12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
  supported12.pNext = &supported13;
  VkPhysicalDeviceFeatures2 supported_features{};
  supported_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
  supported_features.pNext = &supported12;
  vkGetPhysicalDeviceFeatures2(choice.physical, &supported_features);
  if (!supported_features.features.robustBufferAccess ||
      !supported13.dynamicRendering || !supported13.synchronization2) {
    std::cout << "SKIP: RX6600 lacks required enabled Vulkan 1.3 features\n";
    vkDestroySurfaceKHR(instance, surface, nullptr);
    destroy_instance();
    return 77;
  }

  const float priority = 1.0F;
  const VkDeviceQueueCreateInfo queue_info{
      VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0,
      choice.queue_family, 1, &priority};
  VkPhysicalDeviceVulkan13Features enabled13{};
  enabled13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
  enabled13.dynamicRendering = VK_TRUE;
  enabled13.synchronization2 = VK_TRUE;
  VkPhysicalDeviceVulkan12Features enabled12{};
  enabled12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
  enabled12.pNext = &enabled13;
  enabled12.timelineSemaphore = supported12.timelineSemaphore;
  VkPhysicalDeviceFeatures2 enabled_features{};
  enabled_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
  enabled_features.features.robustBufferAccess = VK_TRUE;
  enabled_features.pNext = &enabled12;
  const bool memory_budget_extension =
      memory_observation.memory_budget_extension_advertised;
  const std::array device_extensions{
      VK_KHR_SWAPCHAIN_EXTENSION_NAME, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME};
  const VkDeviceCreateInfo device_info{
      VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &enabled_features, 0, 1,
      &queue_info, 0, nullptr, memory_budget_extension ? 2U : 1U,
      device_extensions.data(), nullptr};
  VkDevice device{};
  if (vkCreateDevice(choice.physical, &device_info, nullptr, &device) !=
      VK_SUCCESS) {
    vkDestroySurfaceKHR(instance, surface, nullptr);
    destroy_instance();
    std::cout << "SKIP: RX6600 logical device creation unavailable\n";
    return 77;
  }
  VkQueue queue{};
  vkGetDeviceQueue(device, choice.queue_family, 0, &queue);
  if (queue == VK_NULL_HANDLE) {
    std::cout << "FAIL: RX6600 queue retrieval returned VK_NULL_HANDLE\n";
    vkDestroyDevice(device, nullptr);
    vkDestroySurfaceKHR(instance, surface, nullptr);
    destroy_instance();
    return 1;
  }

  composition::CompositionEvidenceV1 evidence{};
  evidence.capability = capability;
  evidence.capability_receipt_hash = capability_validation.receipt_hash;
  evidence.memory_budget_source =
      memory_observation.driver_budget_available
          ? composition::CompositionMemoryBudgetSourceV1::VulkanExtMemoryBudget
          : composition::CompositionMemoryBudgetSourceV1::HeapCapacityOnly;
  evidence.surface.device_generation = capability.device_generation;
  evidence.surface.surface_generation = 1;
  evidence.surface.width = choice.surface_capabilities.currentExtent.width ==
                                   std::numeric_limits<std::uint32_t>::max()
                               ? 128
                               : choice.surface_capabilities.currentExtent.width;
  evidence.surface.height =
      choice.surface_capabilities.currentExtent.height ==
              std::numeric_limits<std::uint32_t>::max()
          ? 128
          : choice.surface_capabilities.currentExtent.height;
  evidence.surface.format = choice.surface_format.format;
  evidence.surface.color_space = choice.surface_format.colorSpace;
  evidence.surface.image_count = std::max<std::uint32_t>(
      choice.surface_capabilities.minImageCount,
      static_cast<std::uint32_t>(composition::kCompositionFramesInFlightV1));
  evidence.surface.image_usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  evidence.surface.present_layout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
  evidence.shader_module_hash = shader_hash;

  if (evidence.surface.width == 0 || evidence.surface.height == 0 ||
      (choice.surface_capabilities.maxImageCount != 0 &&
       evidence.surface.image_count >
           choice.surface_capabilities.maxImageCount) ||
      evidence.surface.color_space != 0) {
    std::cout << "SKIP: RX6600 headless surface cannot satisfy the v1 "
                 "SRGB/triple-image contract\n";
    vkDestroyDevice(device, nullptr);
    vkDestroySurfaceKHR(instance, surface, nullptr);
    destroy_instance();
    return 77;
  }

  const auto gate = composition::evaluate_composition_evidence_v1(evidence);
  const auto expected_blocker =
      memory_observation.driver_budget_available
          ? composition::CompositionGateErrorV1::InvalidResourceEvidence
          : composition::CompositionGateErrorV1::MemoryBudgetUnavailable;
  if (gate.error != expected_blocker || gate.admission_proved) {
    std::cout << "FAIL: composition probe returned unexpected gate error="
              << static_cast<unsigned>(gate.error)
              << ", expected=" << static_cast<unsigned>(expected_blocker)
              << ", admission_proved=" << gate.admission_proved << '\n';
    vkDestroyDevice(device, nullptr);
    vkDestroySurfaceKHR(instance, surface, nullptr);
    destroy_instance();
    return 1;
  }
  std::cout << "Vulkan composition v1 hardware probe: "
            << capability.device_name << ", driver=" << capability.driver_name
            << ", queue_family=" << capability.queue_family
            << ", headless=true, sdl=false, direct_recording=false"
            << ", blocker="
            << (memory_observation.driver_budget_available
                    ? "resource_warmup_and_private_seams"
                    : "memory_budget_extension_unavailable")
            << '\n';
  std::cout << "  device=" << handle(choice.physical)
            << ", logical_device=" << handle(device)
            << ", queue=" << handle(queue)
            << ", shader_hash=" << shader_hash
            << ", memory_budget_extension_advertised="
            << memory_observation.memory_budget_extension_advertised
            << ", driver_budget_available="
            << memory_observation.driver_budget_available
            << ", heap_capacity_device_bytes="
            << memory_observation.device_heap_capacity_bytes
            << ", heap_capacity_host_bytes="
            << memory_observation.host_heap_capacity_bytes
            << ", driver_budget_device_bytes="
            << memory_observation.device_driver_budget_bytes
            << ", driver_budget_host_bytes="
            << memory_observation.host_driver_budget_bytes << '\n';
  vkDestroyDevice(device, nullptr);
  vkDestroySurfaceKHR(instance, surface, nullptr);
  destroy_instance();
  return 0;
}
