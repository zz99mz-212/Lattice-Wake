#include "render/backends/vulkan/presentation/v1/presentation_v1.hpp"

#include <vulkan/vulkan.h>

#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>

using namespace latticewake;
namespace presentation =
    latticewake::render::backends::vulkan::presentation::v1;

namespace {

template <typename T>
presentation::HandleV1 handle(T value) noexcept {
  if constexpr (std::is_pointer_v<T>)
    return reinterpret_cast<presentation::HandleV1>(value);
  else
    return static_cast<presentation::HandleV1>(value);
}

template <typename T>
T from_handle(presentation::HandleV1 value) noexcept {
  if constexpr (std::is_pointer_v<T>)
    return reinterpret_cast<T>(value);
  else
    return static_cast<T>(value);
}

std::int32_t create_headless_surface(
    void *, presentation::HandleV1 instance,
    presentation::HandleV1 get_instance_proc_addr,
    presentation::HandleV1 *surface) noexcept {
  const auto get_instance_proc =
      from_handle<PFN_vkGetInstanceProcAddr>(get_instance_proc_addr);
  const auto create = reinterpret_cast<PFN_vkCreateHeadlessSurfaceEXT>(
      get_instance_proc(from_handle<VkInstance>(instance),
                        "vkCreateHeadlessSurfaceEXT"));
  if (create == nullptr || surface == nullptr)
    return static_cast<std::int32_t>(VK_ERROR_EXTENSION_NOT_PRESENT);
  const VkHeadlessSurfaceCreateInfoEXT info{
      VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT, nullptr, 0};
  VkSurfaceKHR created{};
  const VkResult result =
      create(from_handle<VkInstance>(instance), &info, nullptr, &created);
  if (result == VK_SUCCESS) *surface = handle(created);
  return static_cast<std::int32_t>(result);
}

bool has_device_extension(VkPhysicalDevice physical, const char *name) {
  std::uint32_t count{};
  assert(vkEnumerateDeviceExtensionProperties(physical, nullptr, &count,
                                               nullptr) == VK_SUCCESS);
  if (count > 512) return false;
  std::array<VkExtensionProperties, 512> extensions{};
  assert(vkEnumerateDeviceExtensionProperties(
             physical, nullptr, &count, extensions.data()) == VK_SUCCESS);
  for (std::size_t index = 0; index < count; ++index) {
    if (std::strcmp(extensions[index].extensionName, name) == 0) return true;
  }
  return false;
}

struct DeviceChoice final {
  VkPhysicalDevice physical{};
  std::uint32_t queue_family{UINT32_MAX};
};

DeviceChoice choose_device(VkInstance instance, VkSurfaceKHR surface) {
  std::uint32_t count{};
  assert(vkEnumeratePhysicalDevices(instance, &count, nullptr) == VK_SUCCESS);
  if (count == 0 || count > 32) return {};
  std::array<VkPhysicalDevice, 32> devices{};
  assert(vkEnumeratePhysicalDevices(instance, &count, devices.data()) ==
         VK_SUCCESS);
  for (std::size_t device_index = 0; device_index < count; ++device_index) {
    const VkPhysicalDevice physical = devices[device_index];
    if (!has_device_extension(physical, VK_KHR_SWAPCHAIN_EXTENSION_NAME))
      continue;
    std::uint32_t queue_count{};
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &queue_count, nullptr);
    if (queue_count == 0 || queue_count > 64) continue;
    std::array<VkQueueFamilyProperties, 64> queues{};
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &queue_count,
                                              queues.data());
    for (std::uint32_t queue = 0; queue < queue_count; ++queue) {
      VkBool32 present_support{};
      assert(vkGetPhysicalDeviceSurfaceSupportKHR(
                 physical, queue, surface, &present_support) == VK_SUCCESS);
      if (queues[queue].queueCount != 0 &&
          (queues[queue].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0 &&
          present_support == VK_TRUE)
        return {physical, queue};
    }
  }
  return {};
}

platform::lpal::CapabilityReceiptV1 make_capability(
    VkPhysicalDevice physical, std::uint32_t queue_family) {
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
    if ((memory.memoryHeaps[index].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0)
      device_bytes += memory.memoryHeaps[index].size;
    else
      host_bytes += memory.memoryHeaps[index].size;
  }
  if (host_bytes == 0) host_bytes = device_bytes;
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
  assert(vkEnumerateInstanceVersion(&loader_api) == VK_SUCCESS);

  platform::lpal::CapabilityReceiptV1 result{};
  result.backend = platform::lpal::BackendV1::Vulkan;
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
  result.device_local_budget_bytes = device_bytes;
  result.host_visible_budget_bytes = host_bytes;
  result.shader_module_hash = 1; // bounded device-test fixture identity
  std::memcpy(result.device_uuid.data(), id.deviceUUID,
              result.device_uuid.size());
  result.device_name = properties.properties.deviceName;
  result.driver_name = driver.driverName;
  result.driver_info = driver.driverInfo;
  return result;
}

bool record_present_transition(
    void *, const presentation::ImmutableFrameInputV1 &,
    const presentation::RecordContextV1 &destination) noexcept {
  const VkImageMemoryBarrier barrier{
      VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
      nullptr,
      0,
      0,
      VK_IMAGE_LAYOUT_UNDEFINED,
      VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
      VK_QUEUE_FAMILY_IGNORED,
      VK_QUEUE_FAMILY_IGNORED,
      from_handle<VkImage>(destination.destination_image),
      {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
  vkCmdPipelineBarrier(from_handle<VkCommandBuffer>(destination.command_buffer),
                       VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                       VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0,
                       nullptr, 1, &barrier);
  return true;
}

} // namespace

int main() {
  const std::array extensions{VK_KHR_SURFACE_EXTENSION_NAME,
                              VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME};
  const VkApplicationInfo application{VK_STRUCTURE_TYPE_APPLICATION_INFO,
                                      nullptr,
                                      "Latticewake presentation v1 device test",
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
    std::cout << "SKIP: Vulkan headless-surface instance unavailable\n";
    return 77;
  }
  const auto destroy_instance = [&]() { vkDestroyInstance(instance, nullptr); };
  const auto create_headless = reinterpret_cast<PFN_vkCreateHeadlessSurfaceEXT>(
      vkGetInstanceProcAddr(instance, "vkCreateHeadlessSurfaceEXT"));
  if (create_headless == nullptr) {
    destroy_instance();
    std::cout << "SKIP: VK_EXT_headless_surface entry point unavailable\n";
    return 77;
  }
  const VkHeadlessSurfaceCreateInfoEXT surface_info{
      VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT, nullptr, 0};
  VkSurfaceKHR probe_surface{};
  if (create_headless(instance, &surface_info, nullptr, &probe_surface) !=
      VK_SUCCESS) {
    destroy_instance();
    std::cout << "SKIP: headless VkSurfaceKHR creation unavailable\n";
    return 77;
  }
  const DeviceChoice choice = choose_device(instance, probe_surface);
  vkDestroySurfaceKHR(instance, probe_surface, nullptr);
  if (choice.physical == VK_NULL_HANDLE) {
    destroy_instance();
    std::cout << "SKIP: no graphics/present queue for headless surface\n";
    return 77;
  }

  const float priority = 1.0F;
  const VkDeviceQueueCreateInfo queue_info{
      VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0,
      choice.queue_family, 1, &priority};
  const char *swapchain_extension = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
  const VkDeviceCreateInfo device_info{
      VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, nullptr, 0, 1, &queue_info, 0,
      nullptr, 1, &swapchain_extension, nullptr};
  VkDevice device{};
  if (vkCreateDevice(choice.physical, &device_info, nullptr, &device) !=
      VK_SUCCESS) {
    destroy_instance();
    std::cout << "SKIP: swapchain device creation unavailable\n";
    return 77;
  }
  VkQueue queue{};
  vkGetDeviceQueue(device, choice.queue_family, 0, &queue);

  const auto capability = make_capability(choice.physical, choice.queue_family);
  const auto validation =
      platform::lpal::validate_capability_receipt_v1(capability);
  if (!validation.ok()) {
    vkDestroyDevice(device, nullptr);
    destroy_instance();
    std::cout << "SKIP: selected device does not satisfy LPAL v1 receipt\n";
    return 77;
  }

  presentation::VulkanDeviceContextV1 context{};
  context.instance = handle(instance);
  context.physical_device = handle(choice.physical);
  context.device = handle(device);
  context.queue = handle(queue);
  context.queue_family = choice.queue_family;
  context.queue_capabilities = presentation::kQueueCapabilityGraphicsV1;
  context.capability = capability;
  context.surface_factory.create = create_headless_surface;
  auto dynamic =
      presentation::create_dynamic_vulkan_presentation_driver_v1(context);
  assert(dynamic.ok());
  assert(dynamic.driver->receipt().loader_opened);
  assert(dynamic.driver->receipt().all_required_entry_points);
  assert(dynamic.driver->receipt().loader_api_version >= VK_API_VERSION_1_3);
  const auto driver_dispatch = dynamic.driver->dispatch();
  const auto loader_api_version = dynamic.driver->receipt().loader_api_version;
  // The copied dispatch owns the dynamic implementation through its lifetime
  // guard, so the driver facade may be released before the session.
  dynamic.driver.reset();

  presentation::PresentationConfigV1 config{};
  config.requested_extent = {128, 128};
  config.device_generation = capability.device_generation;
  {
    auto session = presentation::create_presentation_session_v1(
        driver_dispatch, capability, config);
    if (!session.ok()) {
      session.session.reset();
      dynamic.driver.reset();
      vkDestroyDevice(device, nullptr);
      destroy_instance();
      std::cout << "SKIP: headless surface exposes no usable swapchain\n";
      return 77;
    }
    const presentation::SourceDescriptorV1 source{
        1, capability.device_generation, 1, 1, 0,
        VK_IMAGE_LAYOUT_GENERAL, VK_FORMAT_R8G8B8A8_UINT, {128, 128}};
    const auto ticket = session.session->register_source(source);
    assert(ticket.ok());
    const presentation::ImmutableFrameInputV1 input{
        1, 1, capability.device_generation, 1, 1, 0,
        VK_IMAGE_LAYOUT_GENERAL, VK_FORMAT_R8G8B8A8_UINT, {128, 128},
        ticket.ticket};
    const auto presented = session.session->present_frame(
        input, {record_present_transition, nullptr});
    assert(presented.ok() ||
           presented.error == presentation::PresentationErrorV1::Suboptimal);
    assert(presented.submitted && presented.presented);
    std::cout << "Vulkan presentation v1 device: " << capability.device_name
              << ", driver=" << capability.driver_name
              << ", loader_api=" << loader_api_version
              << ", extent=" << session.session->receipt().plan.extent.width
              << 'x' << session.session->receipt().plan.extent.height << '\n';
  }
  vkDestroyDevice(device, nullptr);
  destroy_instance();
  return 0;
}
