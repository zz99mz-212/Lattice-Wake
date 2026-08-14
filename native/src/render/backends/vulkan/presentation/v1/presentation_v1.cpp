#include "render/backends/vulkan/presentation/v1/presentation_v1.hpp"

#include <vulkan/vulkan.h>

#include <algorithm>
#include <atomic>
#include <dlfcn.h>
#include <limits>
#include <new>
#include <type_traits>
#include <utility>

namespace latticewake::render::backends::vulkan::presentation::v1 {
namespace {

constexpr std::uint32_t kUndefinedExtent = UINT32_MAX;
constexpr std::uint32_t kSrgbNonlinear = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
constexpr std::array<std::uint32_t, 4> kPreferredFormats{
    VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_R8G8B8A8_SRGB,
    VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM};

std::atomic<std::uint64_t> g_next_source_ticket{1};

template <typename T>
[[nodiscard]] bool checked_multiply(T left, T right, T &result) noexcept {
  static_assert(std::is_unsigned_v<T>);
  if (left != 0 && right > std::numeric_limits<T>::max() / left)
    return false;
  result = static_cast<T>(left * right);
  return true;
}

[[nodiscard]] bool valid_fraction(std::uint32_t numerator,
                                  std::uint32_t denominator) noexcept {
  return numerator != 0 && denominator != 0 && numerator <= denominator;
}

[[nodiscard]] std::size_t fraction_of(std::uint64_t bytes,
                                      std::uint32_t numerator,
                                      std::uint32_t denominator) noexcept {
  const std::uint64_t whole = bytes / denominator;
  const std::uint64_t remainder = bytes % denominator;
  const std::uint64_t value =
      whole * numerator + (remainder * numerator) / denominator;
  return value > std::numeric_limits<std::size_t>::max()
             ? std::numeric_limits<std::size_t>::max()
             : static_cast<std::size_t>(value);
}

[[nodiscard]] PresentationErrorV1 map_driver_error(
    DriverResultV1 result, PresentationErrorV1 fallback) noexcept {
  switch (result) {
  case DriverResultV1::Success:
    return PresentationErrorV1::None;
  case DriverResultV1::Suboptimal:
    return PresentationErrorV1::Suboptimal;
  case DriverResultV1::OutOfDate:
    return PresentationErrorV1::ResizeRequired;
  case DriverResultV1::Timeout:
    return PresentationErrorV1::DeadlineExceeded;
  case DriverResultV1::DeviceLost:
    return PresentationErrorV1::DeviceLost;
  case DriverResultV1::Unsupported:
    return PresentationErrorV1::SurfaceUnsupported;
  case DriverResultV1::AllocationFailed:
    return PresentationErrorV1::ResourceBudgetExceeded;
  case DriverResultV1::SurfaceLost:
    return PresentationErrorV1::SurfaceLost;
  case DriverResultV1::Failed:
    return fallback;
  }
  return fallback;
}

[[nodiscard]] bool valid_driver(const PresentationDriverV1 &driver) noexcept {
  return driver.context != nullptr && driver.lifetime_guard != nullptr &&
         driver.create_surface != nullptr &&
         driver.destroy_surface != nullptr && driver.query_surface != nullptr &&
         driver.create_swapchain != nullptr &&
         driver.destroy_swapchain != nullptr &&
         driver.create_image_view != nullptr &&
         driver.destroy_image_view != nullptr &&
         driver.create_command_pool != nullptr &&
         driver.destroy_command_pool != nullptr &&
         driver.allocate_command_buffers != nullptr &&
         driver.create_semaphore != nullptr &&
         driver.destroy_semaphore != nullptr &&
         driver.create_fence != nullptr && driver.destroy_fence != nullptr &&
         driver.wait_for_fence != nullptr && driver.reset_fence != nullptr &&
         driver.acquire_next_image != nullptr &&
         driver.reset_command_buffer != nullptr &&
         driver.begin_command_buffer != nullptr &&
         driver.end_command_buffer != nullptr && driver.submit != nullptr &&
         driver.present != nullptr && driver.device_wait_idle != nullptr;
}

template <typename T> [[nodiscard]] HandleV1 to_handle(T value) noexcept {
  if constexpr (std::is_pointer_v<T>) {
    return reinterpret_cast<HandleV1>(value);
  } else {
    return static_cast<HandleV1>(value);
  }
}

template <typename T> [[nodiscard]] T from_handle(HandleV1 value) noexcept {
  if constexpr (std::is_pointer_v<T>) {
    return reinterpret_cast<T>(value);
  } else {
    return static_cast<T>(value);
  }
}

[[nodiscard]] DriverResultV1 map_vk_result(VkResult result) noexcept {
  switch (result) {
  case VK_SUCCESS:
    return DriverResultV1::Success;
  case VK_SUBOPTIMAL_KHR:
    return DriverResultV1::Suboptimal;
  case VK_ERROR_OUT_OF_DATE_KHR:
    return DriverResultV1::OutOfDate;
  case VK_TIMEOUT:
  case VK_NOT_READY:
    return DriverResultV1::Timeout;
  case VK_ERROR_DEVICE_LOST:
    return DriverResultV1::DeviceLost;
  case VK_ERROR_SURFACE_LOST_KHR:
    return DriverResultV1::SurfaceLost;
  case VK_ERROR_OUT_OF_HOST_MEMORY:
  case VK_ERROR_OUT_OF_DEVICE_MEMORY:
    return DriverResultV1::AllocationFailed;
  case VK_ERROR_EXTENSION_NOT_PRESENT:
  case VK_ERROR_FEATURE_NOT_PRESENT:
  case VK_ERROR_FORMAT_NOT_SUPPORTED:
    return DriverResultV1::Unsupported;
  default:
    return DriverResultV1::Failed;
  }
}

[[nodiscard]] bool valid_source_descriptor(
    const SourceDescriptorV1 &source,
    std::uint64_t device_generation) noexcept {
  return source.source_generation != 0 &&
         source.device_generation == device_generation &&
         source.source_image != 0 && source.source_image_view != 0 &&
         source.source_layout != 0 && source.source_format != 0 &&
         source.source_extent.width != 0 && source.source_extent.height != 0;
}

} // namespace

PlanResultV1 choose_swapchain_plan_v1(
    const platform::lpal::CapabilityReceiptV1 &capability,
    const SurfaceSupportV1 &support,
    const PresentationConfigV1 &config) noexcept {
  PlanResultV1 result{};
  const auto validation =
      platform::lpal::validate_capability_receipt_v1(capability);
  if (!validation.ok() || capability.backend != platform::lpal::BackendV1::Vulkan ||
      !capability.available || config.device_generation == 0 ||
      config.device_generation != capability.device_generation) {
    result.error = PresentationErrorV1::InvalidCapabilityReceipt;
    return result;
  }
  if ((config.profile != PresentationProfileV1::Consumer60Hz &&
       config.profile != PresentationProfileV1::ProsumerHighRefresh) ||
      config.required_image_usage == 0 || config.acquire_timeout_ns == 0 ||
      config.budget.estimated_bytes_per_pixel == 0 ||
      !valid_fraction(config.budget.consumer_fraction_numerator,
                      config.budget.consumer_fraction_denominator) ||
      !valid_fraction(config.budget.prosumer_fraction_numerator,
                      config.budget.prosumer_fraction_denominator)) {
    result.error = PresentationErrorV1::InvalidConfiguration;
    return result;
  }
  if (!support.queue_supports_present) {
    result.error = PresentationErrorV1::SurfaceUnsupported;
    return result;
  }
  if (support.format_count == 0 ||
      support.format_count > support.formats.size()) {
    result.error = PresentationErrorV1::NoCompatibleFormat;
    return result;
  }
  if (support.present_mode_count == 0 ||
      support.present_mode_count > support.present_modes.size()) {
    result.error = PresentationErrorV1::NoCompatiblePresentMode;
    return result;
  }
  if ((support.capabilities.supported_usage & config.required_image_usage) !=
      config.required_image_usage) {
    result.error = PresentationErrorV1::SurfaceUnsupported;
    return result;
  }
  if (support.capabilities.min_image_count == 0 ||
      (support.capabilities.max_image_count != 0 &&
       support.capabilities.max_image_count <
           support.capabilities.min_image_count) ||
      support.capabilities.min_extent.width == 0 ||
      support.capabilities.min_extent.height == 0 ||
      support.capabilities.min_extent.width >
          support.capabilities.max_extent.width ||
      support.capabilities.min_extent.height >
          support.capabilities.max_extent.height ||
      support.capabilities.current_transform == 0) {
    result.error = PresentationErrorV1::SurfaceQueryFailed;
    return result;
  }

  bool found_format{};
  for (const std::uint32_t preferred : kPreferredFormats) {
    for (std::size_t index = 0; index < support.format_count; ++index) {
      const SurfaceFormatV1 candidate = support.formats[index];
      if (candidate.format == preferred &&
          candidate.color_space == kSrgbNonlinear) {
        result.plan.surface_format = candidate;
        found_format = true;
        break;
      }
    }
    if (found_format) break;
  }
  if (!found_format) {
    result.error = PresentationErrorV1::NoCompatibleFormat;
    return result;
  }

  const auto has_mode = [&support](std::uint32_t mode) noexcept {
    for (std::size_t index = 0; index < support.present_mode_count; ++index) {
      if (support.present_modes[index] == mode) return true;
    }
    return false;
  };
  if (config.profile == PresentationProfileV1::ProsumerHighRefresh &&
      has_mode(VK_PRESENT_MODE_MAILBOX_KHR)) {
    result.plan.present_mode = VK_PRESENT_MODE_MAILBOX_KHR;
  } else if (has_mode(VK_PRESENT_MODE_FIFO_KHR)) {
    result.plan.present_mode = VK_PRESENT_MODE_FIFO_KHR;
  } else {
    result.error = PresentationErrorV1::NoCompatiblePresentMode;
    return result;
  }

  if (support.capabilities.current_extent.width != kUndefinedExtent) {
    result.plan.extent = support.capabilities.current_extent;
  } else {
    result.plan.extent.width =
        std::clamp(config.requested_extent.width,
                   support.capabilities.min_extent.width,
                   support.capabilities.max_extent.width);
    result.plan.extent.height =
        std::clamp(config.requested_extent.height,
                   support.capabilities.min_extent.height,
                   support.capabilities.max_extent.height);
  }
  if (config.requested_extent.width == 0 || config.requested_extent.height == 0 ||
      result.plan.extent.width == 0 || result.plan.extent.height == 0) {
    result.error = PresentationErrorV1::ZeroExtent;
    return result;
  }

  result.plan.image_count = std::max<std::uint32_t>(
      static_cast<std::uint32_t>(kFramesInFlightV1),
      support.capabilities.min_image_count);
  if (support.capabilities.max_image_count != 0 &&
      result.plan.image_count > support.capabilities.max_image_count) {
    result.error = PresentationErrorV1::SurfaceUnsupported;
    return result;
  }
  if (result.plan.image_count > kMaximumSwapchainImagesV1) {
    result.error = PresentationErrorV1::ResourceBudgetExceeded;
    return result;
  }
  result.plan.pre_transform = support.capabilities.current_transform;
  if ((support.capabilities.supported_composite_alpha &
       VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) != 0) {
    result.plan.composite_alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
  } else {
    const std::uint32_t supported =
        support.capabilities.supported_composite_alpha;
    if (supported == 0) {
      result.error = PresentationErrorV1::SurfaceUnsupported;
      return result;
    }
    result.plan.composite_alpha = supported & (~supported + 1U);
  }
  result.plan.image_usage = config.required_image_usage;

  std::size_t pixels{};
  std::size_t bytes{};
  if (!checked_multiply(static_cast<std::size_t>(result.plan.extent.width),
                        static_cast<std::size_t>(result.plan.extent.height),
                        pixels) ||
      !checked_multiply(pixels,
                        static_cast<std::size_t>(
                            config.budget.estimated_bytes_per_pixel),
                        bytes) ||
      !checked_multiply(bytes,
                        static_cast<std::size_t>(result.plan.image_count),
                        result.plan.estimated_device_bytes)) {
    result.error = PresentationErrorV1::ResourceBudgetExceeded;
    return result;
  }

  const bool consumer =
      config.profile == PresentationProfileV1::Consumer60Hz;
  result.capability_budget_bytes = fraction_of(
      capability.device_local_budget_bytes,
      consumer ? config.budget.consumer_fraction_numerator
               : config.budget.prosumer_fraction_numerator,
      consumer ? config.budget.consumer_fraction_denominator
               : config.budget.prosumer_fraction_denominator);
  result.governed_budget_bytes = result.capability_budget_bytes;
  if (config.budget.scheduler_device_cap_bytes != 0) {
    result.governed_budget_bytes =
        std::min(result.governed_budget_bytes,
                 config.budget.scheduler_device_cap_bytes);
  }
  if (result.plan.estimated_device_bytes > result.governed_budget_bytes) {
    result.error = PresentationErrorV1::ResourceBudgetExceeded;
  }
  return result;
}

struct DynamicVulkanPresentationDriverV1::Impl final {
  explicit Impl(VulkanDeviceContextV1 requested) noexcept
      : context(std::move(requested)) {}

  ~Impl() {
    if (library != nullptr) dlclose(library);
  }

  template <typename T>
  [[nodiscard]] T load_instance(const char *name) const noexcept {
    return reinterpret_cast<T>(get_instance_proc(
        from_handle<VkInstance>(context.instance), name));
  }

  template <typename T>
  [[nodiscard]] T load_device(const char *name) const noexcept {
    return reinterpret_cast<T>(get_device_proc(
        from_handle<VkDevice>(context.device), name));
  }

  VulkanDeviceContextV1 context{};
  LoaderReceiptV1 receipt{};
  void *library{};
  PFN_vkGetInstanceProcAddr get_instance_proc{};
  PFN_vkEnumerateInstanceVersion enumerate_instance_version{};
  PFN_vkGetDeviceProcAddr get_device_proc{};
  PFN_vkDestroySurfaceKHR destroy_surface{};
  PFN_vkGetPhysicalDeviceSurfaceSupportKHR get_surface_support{};
  PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR get_surface_capabilities{};
  PFN_vkGetPhysicalDeviceSurfaceFormatsKHR get_surface_formats{};
  PFN_vkGetPhysicalDeviceSurfacePresentModesKHR get_present_modes{};
  PFN_vkCreateSwapchainKHR create_swapchain{};
  PFN_vkDestroySwapchainKHR destroy_swapchain{};
  PFN_vkGetSwapchainImagesKHR get_swapchain_images{};
  PFN_vkCreateImageView create_image_view{};
  PFN_vkDestroyImageView destroy_image_view{};
  PFN_vkCreateCommandPool create_command_pool{};
  PFN_vkDestroyCommandPool destroy_command_pool{};
  PFN_vkAllocateCommandBuffers allocate_command_buffers{};
  PFN_vkCreateSemaphore create_semaphore{};
  PFN_vkDestroySemaphore destroy_semaphore{};
  PFN_vkCreateFence create_fence{};
  PFN_vkDestroyFence destroy_fence{};
  PFN_vkWaitForFences wait_for_fences{};
  PFN_vkResetFences reset_fences{};
  PFN_vkAcquireNextImageKHR acquire_next_image{};
  PFN_vkResetCommandBuffer reset_command_buffer{};
  PFN_vkBeginCommandBuffer begin_command_buffer{};
  PFN_vkEndCommandBuffer end_command_buffer{};
  PFN_vkQueueSubmit queue_submit{};
  PFN_vkQueuePresentKHR queue_present{};
  PFN_vkDeviceWaitIdle device_wait_idle{};
};

namespace {

using DynamicImpl = DynamicVulkanPresentationDriverV1::Impl;

DriverResultV1 dynamic_create_surface(void *opaque,
                                      HandleV1 *surface) noexcept {
  auto &impl = *static_cast<DynamicImpl *>(opaque);
  if (surface == nullptr || impl.context.surface_factory.create == nullptr)
    return DriverResultV1::Failed;
  const std::int32_t result = impl.context.surface_factory.create(
      impl.context.surface_factory.context, impl.context.instance,
      to_handle(impl.get_instance_proc), surface);
  return map_vk_result(static_cast<VkResult>(result));
}

void dynamic_destroy_surface(void *opaque, HandleV1 surface) noexcept {
  auto &impl = *static_cast<DynamicImpl *>(opaque);
  if (surface != 0)
    impl.destroy_surface(from_handle<VkInstance>(impl.context.instance),
                         from_handle<VkSurfaceKHR>(surface), nullptr);
}

DriverResultV1 dynamic_query_surface(void *opaque, HandleV1 surface,
                                     SurfaceSupportV1 *output) noexcept {
  auto &impl = *static_cast<DynamicImpl *>(opaque);
  if (surface == 0 || output == nullptr) return DriverResultV1::Failed;
  *output = {};
  const VkPhysicalDevice physical =
      from_handle<VkPhysicalDevice>(impl.context.physical_device);
  const VkSurfaceKHR vk_surface = from_handle<VkSurfaceKHR>(surface);
  VkBool32 supported{};
  VkResult status = impl.get_surface_support(
      physical, impl.context.queue_family, vk_surface, &supported);
  if (status != VK_SUCCESS) return map_vk_result(status);
  output->queue_supports_present = supported == VK_TRUE;

  VkSurfaceCapabilitiesKHR capabilities{};
  status = impl.get_surface_capabilities(physical, vk_surface, &capabilities);
  if (status != VK_SUCCESS) return map_vk_result(status);
  output->capabilities.min_image_count = capabilities.minImageCount;
  output->capabilities.max_image_count = capabilities.maxImageCount;
  output->capabilities.current_extent = {capabilities.currentExtent.width,
                                         capabilities.currentExtent.height};
  output->capabilities.min_extent = {capabilities.minImageExtent.width,
                                     capabilities.minImageExtent.height};
  output->capabilities.max_extent = {capabilities.maxImageExtent.width,
                                     capabilities.maxImageExtent.height};
  output->capabilities.current_transform = capabilities.currentTransform;
  output->capabilities.supported_composite_alpha =
      capabilities.supportedCompositeAlpha;
  output->capabilities.supported_usage = capabilities.supportedUsageFlags;

  std::uint32_t format_count{};
  status = impl.get_surface_formats(physical, vk_surface, &format_count, nullptr);
  if (status != VK_SUCCESS || format_count == 0 ||
      format_count > output->formats.size())
    return status == VK_SUCCESS ? DriverResultV1::Unsupported
                                : map_vk_result(status);
  std::array<VkSurfaceFormatKHR, kMaximumSurfaceFormatsV1> formats{};
  status =
      impl.get_surface_formats(physical, vk_surface, &format_count, formats.data());
  if (status != VK_SUCCESS && status != VK_INCOMPLETE)
    return map_vk_result(status);
  if (status == VK_INCOMPLETE || format_count > output->formats.size())
    return DriverResultV1::Unsupported;
  output->format_count = format_count;
  for (std::size_t index = 0; index < format_count; ++index) {
    output->formats[index] = {formats[index].format, formats[index].colorSpace};
  }

  std::uint32_t mode_count{};
  status = impl.get_present_modes(physical, vk_surface, &mode_count, nullptr);
  if (status != VK_SUCCESS || mode_count == 0 ||
      mode_count > output->present_modes.size())
    return status == VK_SUCCESS ? DriverResultV1::Unsupported
                                : map_vk_result(status);
  std::array<VkPresentModeKHR, kMaximumPresentModesV1> modes{};
  status =
      impl.get_present_modes(physical, vk_surface, &mode_count, modes.data());
  if (status != VK_SUCCESS && status != VK_INCOMPLETE)
    return map_vk_result(status);
  if (status == VK_INCOMPLETE || mode_count > output->present_modes.size())
    return DriverResultV1::Unsupported;
  output->present_mode_count = mode_count;
  for (std::size_t index = 0; index < mode_count; ++index)
    output->present_modes[index] = modes[index];
  return DriverResultV1::Success;
}

DriverResultV1 dynamic_create_swapchain(
    void *opaque, HandleV1 surface, const SwapchainCreateInfoV1 &requested,
    HandleV1 *swapchain, std::span<HandleV1> images,
    std::size_t *image_count) noexcept {
  auto &impl = *static_cast<DynamicImpl *>(opaque);
  if (surface == 0 || swapchain == nullptr || image_count == nullptr)
    return DriverResultV1::Failed;
  const SwapchainPlanV1 &plan = requested.plan;
  const VkSwapchainCreateInfoKHR info{
      VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
      nullptr,
      0,
      from_handle<VkSurfaceKHR>(surface),
      plan.image_count,
      static_cast<VkFormat>(plan.surface_format.format),
      static_cast<VkColorSpaceKHR>(plan.surface_format.color_space),
      {plan.extent.width, plan.extent.height},
      1,
      static_cast<VkImageUsageFlags>(plan.image_usage),
      VK_SHARING_MODE_EXCLUSIVE,
      0,
      nullptr,
      static_cast<VkSurfaceTransformFlagBitsKHR>(plan.pre_transform),
      static_cast<VkCompositeAlphaFlagBitsKHR>(plan.composite_alpha),
      static_cast<VkPresentModeKHR>(plan.present_mode),
      VK_TRUE,
      from_handle<VkSwapchainKHR>(requested.old_swapchain)};
  VkSwapchainKHR created{};
  VkResult status = impl.create_swapchain(
      from_handle<VkDevice>(impl.context.device), &info, nullptr, &created);
  if (status != VK_SUCCESS) return map_vk_result(status);
  std::uint32_t count{};
  status = impl.get_swapchain_images(
      from_handle<VkDevice>(impl.context.device), created, &count, nullptr);
  if (status != VK_SUCCESS || count == 0 || count > images.size()) {
    impl.destroy_swapchain(from_handle<VkDevice>(impl.context.device), created,
                           nullptr);
    return status == VK_SUCCESS ? DriverResultV1::Unsupported
                                : map_vk_result(status);
  }
  std::array<VkImage, kMaximumSwapchainImagesV1> vk_images{};
  status = impl.get_swapchain_images(
      from_handle<VkDevice>(impl.context.device), created, &count,
      vk_images.data());
  if ((status != VK_SUCCESS && status != VK_INCOMPLETE) ||
      status == VK_INCOMPLETE || count > images.size()) {
    impl.destroy_swapchain(from_handle<VkDevice>(impl.context.device), created,
                           nullptr);
    return status == VK_INCOMPLETE ? DriverResultV1::Unsupported
                                   : map_vk_result(status);
  }
  *swapchain = to_handle(created);
  *image_count = count;
  for (std::size_t index = 0; index < count; ++index)
    images[index] = to_handle(vk_images[index]);
  return DriverResultV1::Success;
}

void dynamic_destroy_swapchain(void *opaque, HandleV1 swapchain) noexcept {
  auto &impl = *static_cast<DynamicImpl *>(opaque);
  if (swapchain != 0)
    impl.destroy_swapchain(from_handle<VkDevice>(impl.context.device),
                           from_handle<VkSwapchainKHR>(swapchain), nullptr);
}

DriverResultV1 dynamic_create_image_view(void *opaque, HandleV1 image,
                                         std::uint32_t format,
                                         HandleV1 *view) noexcept {
  auto &impl = *static_cast<DynamicImpl *>(opaque);
  if (image == 0 || view == nullptr) return DriverResultV1::Failed;
  const VkImageViewCreateInfo info{
      VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
      nullptr,
      0,
      from_handle<VkImage>(image),
      VK_IMAGE_VIEW_TYPE_2D,
      static_cast<VkFormat>(format),
      {VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY,
       VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY},
      {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
  VkImageView created{};
  const VkResult status = impl.create_image_view(
      from_handle<VkDevice>(impl.context.device), &info, nullptr, &created);
  if (status == VK_SUCCESS) *view = to_handle(created);
  return map_vk_result(status);
}

void dynamic_destroy_image_view(void *opaque, HandleV1 view) noexcept {
  auto &impl = *static_cast<DynamicImpl *>(opaque);
  if (view != 0)
    impl.destroy_image_view(from_handle<VkDevice>(impl.context.device),
                            from_handle<VkImageView>(view), nullptr);
}

DriverResultV1 dynamic_create_command_pool(void *opaque,
                                           HandleV1 *pool) noexcept {
  auto &impl = *static_cast<DynamicImpl *>(opaque);
  if (pool == nullptr) return DriverResultV1::Failed;
  const VkCommandPoolCreateInfo info{
      VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr,
      VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
      impl.context.queue_family};
  VkCommandPool created{};
  const VkResult status = impl.create_command_pool(
      from_handle<VkDevice>(impl.context.device), &info, nullptr, &created);
  if (status == VK_SUCCESS) *pool = to_handle(created);
  return map_vk_result(status);
}

void dynamic_destroy_command_pool(void *opaque, HandleV1 pool) noexcept {
  auto &impl = *static_cast<DynamicImpl *>(opaque);
  if (pool != 0)
    impl.destroy_command_pool(from_handle<VkDevice>(impl.context.device),
                              from_handle<VkCommandPool>(pool), nullptr);
}

DriverResultV1 dynamic_allocate_command_buffers(
    void *opaque, HandleV1 pool, std::span<HandleV1> output) noexcept {
  auto &impl = *static_cast<DynamicImpl *>(opaque);
  if (pool == 0 || output.empty() || output.size() > kFramesInFlightV1)
    return DriverResultV1::Failed;
  const VkCommandBufferAllocateInfo info{
      VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr,
      from_handle<VkCommandPool>(pool), VK_COMMAND_BUFFER_LEVEL_PRIMARY,
      static_cast<std::uint32_t>(output.size())};
  std::array<VkCommandBuffer, kFramesInFlightV1> buffers{};
  const VkResult status = impl.allocate_command_buffers(
      from_handle<VkDevice>(impl.context.device), &info, buffers.data());
  if (status == VK_SUCCESS) {
    for (std::size_t index = 0; index < output.size(); ++index)
      output[index] = to_handle(buffers[index]);
  }
  return map_vk_result(status);
}

DriverResultV1 dynamic_create_semaphore(void *opaque,
                                        HandleV1 *semaphore) noexcept {
  auto &impl = *static_cast<DynamicImpl *>(opaque);
  if (semaphore == nullptr) return DriverResultV1::Failed;
  const VkSemaphoreCreateInfo info{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
                                   nullptr, 0};
  VkSemaphore created{};
  const VkResult status = impl.create_semaphore(
      from_handle<VkDevice>(impl.context.device), &info, nullptr, &created);
  if (status == VK_SUCCESS) *semaphore = to_handle(created);
  return map_vk_result(status);
}

void dynamic_destroy_semaphore(void *opaque, HandleV1 semaphore) noexcept {
  auto &impl = *static_cast<DynamicImpl *>(opaque);
  if (semaphore != 0)
    impl.destroy_semaphore(from_handle<VkDevice>(impl.context.device),
                           from_handle<VkSemaphore>(semaphore), nullptr);
}

DriverResultV1 dynamic_create_fence(void *opaque, bool signaled,
                                    HandleV1 *fence) noexcept {
  auto &impl = *static_cast<DynamicImpl *>(opaque);
  if (fence == nullptr) return DriverResultV1::Failed;
  const VkFenceCreateInfo info{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr,
                               signaled
                                   ? static_cast<VkFenceCreateFlags>(
                                         VK_FENCE_CREATE_SIGNALED_BIT)
                                   : VkFenceCreateFlags{}};
  VkFence created{};
  const VkResult status = impl.create_fence(
      from_handle<VkDevice>(impl.context.device), &info, nullptr, &created);
  if (status == VK_SUCCESS) *fence = to_handle(created);
  return map_vk_result(status);
}

void dynamic_destroy_fence(void *opaque, HandleV1 fence) noexcept {
  auto &impl = *static_cast<DynamicImpl *>(opaque);
  if (fence != 0)
    impl.destroy_fence(from_handle<VkDevice>(impl.context.device),
                       from_handle<VkFence>(fence), nullptr);
}

DriverResultV1 dynamic_wait_for_fence(void *opaque, HandleV1 fence,
                                      std::uint64_t timeout) noexcept {
  auto &impl = *static_cast<DynamicImpl *>(opaque);
  const VkFence value = from_handle<VkFence>(fence);
  return map_vk_result(impl.wait_for_fences(
      from_handle<VkDevice>(impl.context.device), 1, &value, VK_TRUE, timeout));
}

DriverResultV1 dynamic_reset_fence(void *opaque, HandleV1 fence) noexcept {
  auto &impl = *static_cast<DynamicImpl *>(opaque);
  const VkFence value = from_handle<VkFence>(fence);
  return map_vk_result(impl.reset_fences(
      from_handle<VkDevice>(impl.context.device), 1, &value));
}

DriverResultV1 dynamic_acquire_next_image(
    void *opaque, HandleV1 swapchain, std::uint64_t timeout,
    HandleV1 semaphore, std::uint32_t *image_index) noexcept {
  auto &impl = *static_cast<DynamicImpl *>(opaque);
  return map_vk_result(impl.acquire_next_image(
      from_handle<VkDevice>(impl.context.device),
      from_handle<VkSwapchainKHR>(swapchain), timeout,
      from_handle<VkSemaphore>(semaphore), VK_NULL_HANDLE, image_index));
}

DriverResultV1 dynamic_reset_command_buffer(void *opaque,
                                             HandleV1 command) noexcept {
  auto &impl = *static_cast<DynamicImpl *>(opaque);
  return map_vk_result(impl.reset_command_buffer(
      from_handle<VkCommandBuffer>(command), 0));
}

DriverResultV1 dynamic_begin_command_buffer(void *opaque,
                                             HandleV1 command) noexcept {
  auto &impl = *static_cast<DynamicImpl *>(opaque);
  const VkCommandBufferBeginInfo info{
      VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr,
      VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
  return map_vk_result(impl.begin_command_buffer(
      from_handle<VkCommandBuffer>(command), &info));
}

DriverResultV1 dynamic_end_command_buffer(void *opaque,
                                           HandleV1 command) noexcept {
  auto &impl = *static_cast<DynamicImpl *>(opaque);
  return map_vk_result(
      impl.end_command_buffer(from_handle<VkCommandBuffer>(command)));
}

DriverResultV1 dynamic_submit(void *opaque,
                              const SubmitInfoV1 &requested) noexcept {
  auto &impl = *static_cast<DynamicImpl *>(opaque);
  std::array<VkSemaphore, 2> waits{
      from_handle<VkSemaphore>(requested.image_available_semaphore),
      from_handle<VkSemaphore>(requested.source_ready_semaphore)};
  std::array<VkPipelineStageFlags, 2> stages{VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                             VK_PIPELINE_STAGE_ALL_COMMANDS_BIT};
  const std::uint32_t wait_count =
      requested.source_ready_semaphore == 0 ? 1U : 2U;
  const VkCommandBuffer command =
      from_handle<VkCommandBuffer>(requested.command_buffer);
  const VkSemaphore signal =
      from_handle<VkSemaphore>(requested.render_finished_semaphore);
  const VkSubmitInfo info{VK_STRUCTURE_TYPE_SUBMIT_INFO,
                          nullptr,
                          wait_count,
                          waits.data(),
                          stages.data(),
                          1,
                          &command,
                          1,
                          &signal};
  return map_vk_result(impl.queue_submit(
      from_handle<VkQueue>(requested.queue != 0 ? requested.queue
                                                : impl.context.queue),
      1, &info,
      from_handle<VkFence>(requested.fence)));
}

DriverResultV1 dynamic_present(void *opaque,
                               const PresentInfoV1 &requested) noexcept {
  auto &impl = *static_cast<DynamicImpl *>(opaque);
  const VkSemaphore wait = from_handle<VkSemaphore>(requested.wait_semaphore);
  const VkSwapchainKHR swapchain =
      from_handle<VkSwapchainKHR>(requested.swapchain);
  const VkPresentInfoKHR info{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
                              nullptr,
                              1,
                              &wait,
                              1,
                              &swapchain,
                              &requested.image_index,
                              nullptr};
  return map_vk_result(
      impl.queue_present(
          from_handle<VkQueue>(requested.queue != 0 ? requested.queue
                                                    : impl.context.queue),
          &info));
}

DriverResultV1 dynamic_device_wait_idle(void *opaque) noexcept {
  auto &impl = *static_cast<DynamicImpl *>(opaque);
  return map_vk_result(
      impl.device_wait_idle(from_handle<VkDevice>(impl.context.device)));
}

} // namespace

DynamicVulkanPresentationDriverV1::DynamicVulkanPresentationDriverV1(
    std::shared_ptr<Impl> impl) noexcept
    : impl_(std::move(impl)) {}

DynamicVulkanPresentationDriverV1::~DynamicVulkanPresentationDriverV1() =
    default;

PresentationDriverV1 DynamicVulkanPresentationDriverV1::dispatch() noexcept {
  return {impl_.get(),
          dynamic_create_surface,
          dynamic_destroy_surface,
          dynamic_query_surface,
          dynamic_create_swapchain,
          dynamic_destroy_swapchain,
          dynamic_create_image_view,
          dynamic_destroy_image_view,
          dynamic_create_command_pool,
          dynamic_destroy_command_pool,
          dynamic_allocate_command_buffers,
          dynamic_create_semaphore,
          dynamic_destroy_semaphore,
          dynamic_create_fence,
          dynamic_destroy_fence,
          dynamic_wait_for_fence,
          dynamic_reset_fence,
          dynamic_acquire_next_image,
          dynamic_reset_command_buffer,
          dynamic_begin_command_buffer,
          dynamic_end_command_buffer,
          dynamic_submit,
          dynamic_present,
          dynamic_device_wait_idle,
          impl_};
}

const LoaderReceiptV1 &
DynamicVulkanPresentationDriverV1::receipt() const noexcept {
  return impl_->receipt;
}

DynamicDriverCreateResultV1 create_dynamic_vulkan_presentation_driver_v1(
    const VulkanDeviceContextV1 &context) noexcept {
  DynamicDriverCreateResultV1 result{};
  const auto validation =
      platform::lpal::validate_capability_receipt_v1(context.capability);
  if (!validation.ok() ||
      context.capability.backend != platform::lpal::BackendV1::Vulkan ||
      !context.capability.available || context.instance == 0 ||
      context.physical_device == 0 || context.device == 0 ||
      context.queue == 0 || context.queue_family == UINT32_MAX ||
      context.queue_family != context.capability.queue_family ||
      context.surface_factory.create == nullptr) {
    result.error = PresentationErrorV1::InvalidCapabilityReceipt;
    return result;
  }
  if ((context.queue_capabilities & kQueueCapabilityGraphicsV1) == 0) {
    result.error = PresentationErrorV1::InvalidQueueCapability;
    return result;
  }
  auto *raw_impl = new (std::nothrow)
      DynamicVulkanPresentationDriverV1::Impl(context);
  if (raw_impl == nullptr) {
    result.error = PresentationErrorV1::ResourceBudgetExceeded;
    return result;
  }
  std::unique_ptr<DynamicVulkanPresentationDriverV1::Impl> owned_impl(
      raw_impl);
  std::shared_ptr<DynamicVulkanPresentationDriverV1::Impl> impl{};
  try {
    impl = std::shared_ptr<DynamicVulkanPresentationDriverV1::Impl>(
        std::move(owned_impl));
  } catch (...) {
    result.error = PresentationErrorV1::ResourceBudgetExceeded;
    return result;
  }
  impl->receipt.loader_attempted = true;
  impl->receipt.device_generation = context.capability.device_generation;
  impl->library = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
  if (impl->library == nullptr) {
    result.error = PresentationErrorV1::LoaderUnavailable;
    return result;
  }
  impl->receipt.loader_opened = true;
  impl->get_instance_proc = reinterpret_cast<PFN_vkGetInstanceProcAddr>(
      dlsym(impl->library, "vkGetInstanceProcAddr"));
  if (impl->get_instance_proc == nullptr) {
    result.error = PresentationErrorV1::MissingEntryPoint;
    return result;
  }
  impl->enumerate_instance_version =
      reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
          impl->get_instance_proc(VK_NULL_HANDLE, "vkEnumerateInstanceVersion"));
  if (impl->enumerate_instance_version == nullptr ||
      impl->enumerate_instance_version(&impl->receipt.loader_api_version) !=
          VK_SUCCESS ||
      impl->receipt.loader_api_version < VK_API_VERSION_1_3 ||
      impl->receipt.loader_api_version !=
          context.capability.loader_api_version) {
    result.error = PresentationErrorV1::MissingEntryPoint;
    return result;
  }

#define LW_LOAD_INSTANCE(member, name)                                         \
  impl->member = impl->load_instance<decltype(impl->member)>(name)
#define LW_LOAD_DEVICE(member, name)                                           \
  impl->member = impl->load_device<decltype(impl->member)>(name)
  LW_LOAD_INSTANCE(get_device_proc, "vkGetDeviceProcAddr");
  LW_LOAD_INSTANCE(destroy_surface, "vkDestroySurfaceKHR");
  LW_LOAD_INSTANCE(get_surface_support, "vkGetPhysicalDeviceSurfaceSupportKHR");
  LW_LOAD_INSTANCE(get_surface_capabilities,
                   "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
  LW_LOAD_INSTANCE(get_surface_formats, "vkGetPhysicalDeviceSurfaceFormatsKHR");
  LW_LOAD_INSTANCE(get_present_modes,
                   "vkGetPhysicalDeviceSurfacePresentModesKHR");
  if (impl->get_device_proc == nullptr) {
    result.error = PresentationErrorV1::MissingEntryPoint;
    return result;
  }
  LW_LOAD_DEVICE(create_swapchain, "vkCreateSwapchainKHR");
  LW_LOAD_DEVICE(destroy_swapchain, "vkDestroySwapchainKHR");
  LW_LOAD_DEVICE(get_swapchain_images, "vkGetSwapchainImagesKHR");
  LW_LOAD_DEVICE(create_image_view, "vkCreateImageView");
  LW_LOAD_DEVICE(destroy_image_view, "vkDestroyImageView");
  LW_LOAD_DEVICE(create_command_pool, "vkCreateCommandPool");
  LW_LOAD_DEVICE(destroy_command_pool, "vkDestroyCommandPool");
  LW_LOAD_DEVICE(allocate_command_buffers, "vkAllocateCommandBuffers");
  LW_LOAD_DEVICE(create_semaphore, "vkCreateSemaphore");
  LW_LOAD_DEVICE(destroy_semaphore, "vkDestroySemaphore");
  LW_LOAD_DEVICE(create_fence, "vkCreateFence");
  LW_LOAD_DEVICE(destroy_fence, "vkDestroyFence");
  LW_LOAD_DEVICE(wait_for_fences, "vkWaitForFences");
  LW_LOAD_DEVICE(reset_fences, "vkResetFences");
  LW_LOAD_DEVICE(acquire_next_image, "vkAcquireNextImageKHR");
  LW_LOAD_DEVICE(reset_command_buffer, "vkResetCommandBuffer");
  LW_LOAD_DEVICE(begin_command_buffer, "vkBeginCommandBuffer");
  LW_LOAD_DEVICE(end_command_buffer, "vkEndCommandBuffer");
  LW_LOAD_DEVICE(queue_submit, "vkQueueSubmit");
  LW_LOAD_DEVICE(queue_present, "vkQueuePresentKHR");
  LW_LOAD_DEVICE(device_wait_idle, "vkDeviceWaitIdle");
#undef LW_LOAD_DEVICE
#undef LW_LOAD_INSTANCE

  if (impl->destroy_surface == nullptr || impl->get_surface_support == nullptr ||
      impl->get_surface_capabilities == nullptr ||
      impl->get_surface_formats == nullptr || impl->get_present_modes == nullptr ||
      impl->create_swapchain == nullptr || impl->destroy_swapchain == nullptr ||
      impl->get_swapchain_images == nullptr || impl->create_image_view == nullptr ||
      impl->destroy_image_view == nullptr || impl->create_command_pool == nullptr ||
      impl->destroy_command_pool == nullptr ||
      impl->allocate_command_buffers == nullptr ||
      impl->create_semaphore == nullptr || impl->destroy_semaphore == nullptr ||
      impl->create_fence == nullptr || impl->destroy_fence == nullptr ||
      impl->wait_for_fences == nullptr || impl->reset_fences == nullptr ||
      impl->acquire_next_image == nullptr ||
      impl->reset_command_buffer == nullptr ||
      impl->begin_command_buffer == nullptr ||
      impl->end_command_buffer == nullptr || impl->queue_submit == nullptr ||
      impl->queue_present == nullptr || impl->device_wait_idle == nullptr) {
    result.error = PresentationErrorV1::MissingEntryPoint;
    return result;
  }
  impl->receipt.all_required_entry_points = true;
  result.driver = std::unique_ptr<DynamicVulkanPresentationDriverV1>(
      new (std::nothrow)
          DynamicVulkanPresentationDriverV1(std::move(impl)));
  if (result.driver == nullptr)
    result.error = PresentationErrorV1::ResourceBudgetExceeded;
  return result;
}

struct PresentationSessionV1::Impl final {
  struct FrameSync final {
    HandleV1 image_available{};
    HandleV1 render_finished{};
    HandleV1 fence{};
    HandleV1 command{};
  };

  Impl(PresentationDriverV1 selected,
       platform::lpal::CapabilityReceiptV1 capability_receipt,
       PresentationConfigV1 requested) noexcept
      : driver(selected), capability(std::move(capability_receipt)),
        config(std::move(requested)) {
    receipt.device_generation = config.device_generation;
  }

  ~Impl() { destroy_all(); }

  void note_create() noexcept { ++receipt.warmup_object_creations; }

  void mark_lost() noexcept { receipt.state = LifecycleStateV1::Lost; }

  void mark_surface_lost() noexcept {
    surface_lost = true;
    receipt.state = LifecycleStateV1::RecreatePending;
  }

  void destroy_views(std::array<HandleV1, kMaximumSwapchainImagesV1> &views,
                     std::size_t count) noexcept {
    for (std::size_t index = 0; index < count; ++index) {
      if (views[index] != 0) driver.destroy_image_view(driver.context, views[index]);
      views[index] = 0;
    }
  }

  void destroy_sync() noexcept {
    for (FrameSync &frame : frames) {
      if (frame.fence != 0) driver.destroy_fence(driver.context, frame.fence);
      if (frame.render_finished != 0)
        driver.destroy_semaphore(driver.context, frame.render_finished);
      if (frame.image_available != 0)
        driver.destroy_semaphore(driver.context, frame.image_available);
      frame = {};
    }
    if (command_pool != 0) {
      driver.destroy_command_pool(driver.context, command_pool);
      command_pool = 0;
    }
  }

  void destroy_swapchain() noexcept {
    destroy_views(image_views, image_count);
    image_count = 0;
    if (swapchain != 0) {
      driver.destroy_swapchain(driver.context, swapchain);
      swapchain = 0;
    }
  }

  void destroy_all() noexcept {
    if (!valid_driver(driver)) return;
    if (receipt.state != LifecycleStateV1::Lost &&
        (swapchain != 0 || command_pool != 0))
      (void)driver.device_wait_idle(driver.context);
    destroy_sync();
    destroy_swapchain();
    if (surface != 0) {
      driver.destroy_surface(driver.context, surface);
      surface = 0;
    }
    receipt.state = LifecycleStateV1::Empty;
  }

  [[nodiscard]] PresentationErrorV1 create_sync() noexcept {
    if (driver.create_command_pool(driver.context, &command_pool) !=
        DriverResultV1::Success)
      return PresentationErrorV1::CommandCreationFailed;
    note_create();
    std::array<HandleV1, kFramesInFlightV1> commands{};
    if (driver.allocate_command_buffers(driver.context, command_pool, commands) !=
        DriverResultV1::Success)
      return PresentationErrorV1::CommandCreationFailed;
    for (std::size_t index = 0; index < frames.size(); ++index)
      frames[index].command = commands[index];
    note_create();
    for (FrameSync &frame : frames) {
      if (driver.create_semaphore(driver.context, &frame.image_available) !=
          DriverResultV1::Success)
        return PresentationErrorV1::SynchronizationCreationFailed;
      note_create();
      if (driver.create_semaphore(driver.context, &frame.render_finished) !=
          DriverResultV1::Success)
        return PresentationErrorV1::SynchronizationCreationFailed;
      note_create();
      if (driver.create_fence(driver.context, true, &frame.fence) !=
          DriverResultV1::Success)
        return PresentationErrorV1::SynchronizationCreationFailed;
      note_create();
    }
    return PresentationErrorV1::None;
  }

  [[nodiscard]] PresentationErrorV1 make_swapchain(HandleV1 old) noexcept {
    SurfaceSupportV1 support{};
    const DriverResultV1 query =
        driver.query_surface(driver.context, surface, &support);
    if (query != DriverResultV1::Success) {
      const PresentationErrorV1 error =
          map_driver_error(query, PresentationErrorV1::SurfaceQueryFailed);
      if (error == PresentationErrorV1::SurfaceLost) mark_surface_lost();
      return error;
    }
    const PlanResultV1 selected =
        choose_swapchain_plan_v1(capability, support, config);
    if (!selected.ok()) return selected.error;

    HandleV1 replacement{};
    std::array<HandleV1, kMaximumSwapchainImagesV1> replacement_images{};
    std::size_t replacement_count{};
    const DriverResultV1 created = driver.create_swapchain(
        driver.context, surface, {selected.plan, old}, &replacement,
        replacement_images, &replacement_count);
    if (created != DriverResultV1::Success) {
      const PresentationErrorV1 error = map_driver_error(
          created, PresentationErrorV1::SwapchainCreationFailed);
      if (error == PresentationErrorV1::SurfaceLost) mark_surface_lost();
      return error;
    }
    note_create();
    if (replacement_count < kFramesInFlightV1 ||
        replacement_count > replacement_images.size()) {
      driver.destroy_swapchain(driver.context, replacement);
      return PresentationErrorV1::SwapchainCreationFailed;
    }
    std::size_t pixels{};
    std::size_t actual_device_bytes{};
    if (!checked_multiply(static_cast<std::size_t>(selected.plan.extent.width),
                          static_cast<std::size_t>(selected.plan.extent.height),
                          pixels) ||
        !checked_multiply(
            pixels,
            static_cast<std::size_t>(config.budget.estimated_bytes_per_pixel),
            actual_device_bytes) ||
        !checked_multiply(actual_device_bytes, replacement_count,
                          actual_device_bytes) ||
        actual_device_bytes > selected.governed_budget_bytes) {
      driver.destroy_swapchain(driver.context, replacement);
      return PresentationErrorV1::ResourceBudgetExceeded;
    }
    SwapchainPlanV1 committed_plan = selected.plan;
    committed_plan.image_count = static_cast<std::uint32_t>(replacement_count);
    committed_plan.estimated_device_bytes = actual_device_bytes;
    std::array<HandleV1, kMaximumSwapchainImagesV1> replacement_views{};
    for (std::size_t index = 0; index < replacement_count; ++index) {
      const DriverResultV1 view = driver.create_image_view(
          driver.context, replacement_images[index],
          committed_plan.surface_format.format, &replacement_views[index]);
      if (view != DriverResultV1::Success) {
        destroy_views(replacement_views, index);
        driver.destroy_swapchain(driver.context, replacement);
        const PresentationErrorV1 error = map_driver_error(
            view, PresentationErrorV1::SwapchainCreationFailed);
        if (error == PresentationErrorV1::SurfaceLost) mark_surface_lost();
        return error;
      }
      note_create();
    }

    destroy_views(image_views, image_count);
    if (swapchain != 0) driver.destroy_swapchain(driver.context, swapchain);
    swapchain = replacement;
    images = replacement_images;
    image_views = replacement_views;
    image_count = replacement_count;
    receipt.plan = committed_plan;
    receipt.capability_budget_bytes = selected.capability_budget_bytes;
    receipt.governed_budget_bytes = selected.governed_budget_bytes;
    receipt.swapchain_image_count = replacement_count;
    ++receipt.surface_generation;
    surface_lost = false;
    return PresentationErrorV1::None;
  }

  PresentationDriverV1 driver{};
  platform::lpal::CapabilityReceiptV1 capability{};
  PresentationConfigV1 config{};
  PresentationReceiptV1 receipt{};
  HandleV1 surface{};
  HandleV1 swapchain{};
  HandleV1 command_pool{};
  std::array<HandleV1, kMaximumSwapchainImagesV1> images{};
  std::array<HandleV1, kMaximumSwapchainImagesV1> image_views{};
  std::size_t image_count{};
  std::array<FrameSync, kFramesInFlightV1> frames{};
  std::size_t frame_cursor{};
  std::uint64_t last_accepted_frame{};
  SourceDescriptorV1 source_descriptor{};
  SourceTicketV1 source_ticket{};
  std::uint64_t last_source_generation{};
  bool surface_lost{};
};

PresentationSessionV1::PresentationSessionV1(std::unique_ptr<Impl> impl) noexcept
    : impl_(std::move(impl)) {}

PresentationSessionV1::~PresentationSessionV1() = default;

bool PresentationSessionV1::ready() const noexcept {
  return impl_ != nullptr && impl_->receipt.state == LifecycleStateV1::Ready;
}

const PresentationReceiptV1 &PresentationSessionV1::receipt() const noexcept {
  return impl_->receipt;
}

SourceTicketResultV1 PresentationSessionV1::register_source(
    const SourceDescriptorV1 &source) noexcept {
  SourceTicketResultV1 result{};
  if (impl_ == nullptr || impl_->receipt.state == LifecycleStateV1::Lost) {
    result.error = PresentationErrorV1::DeviceLost;
    return result;
  }
  if (impl_->receipt.state != LifecycleStateV1::Ready) {
    result.error = PresentationErrorV1::ResizeRequired;
    return result;
  }
  if (!valid_source_descriptor(source, impl_->receipt.device_generation)) {
    result.error = PresentationErrorV1::InvalidFrame;
    return result;
  }
  if (source == impl_->source_descriptor && impl_->source_ticket.opaque != 0) {
    result.ticket = impl_->source_ticket;
    return result;
  }
  if (source.source_generation <= impl_->last_source_generation) {
    result.error = PresentationErrorV1::StaleSource;
    return result;
  }
  const std::uint64_t ticket =
      g_next_source_ticket.fetch_add(1, std::memory_order_relaxed);
  if (ticket == 0) {
    result.error = PresentationErrorV1::ResourceBudgetExceeded;
    return result;
  }
  impl_->source_descriptor = source;
  impl_->last_source_generation = source.source_generation;
  impl_->source_ticket = {ticket};
  result.ticket = impl_->source_ticket;
  return result;
}

PresentationErrorV1 PresentationSessionV1::request_resize(
    ExtentV1 extent) noexcept {
  if (impl_ == nullptr || impl_->receipt.state == LifecycleStateV1::Lost)
    return PresentationErrorV1::DeviceLost;
  impl_->config.requested_extent = extent;
  if (extent.width == 0 || extent.height == 0) {
    impl_->receipt.state = LifecycleStateV1::Suspended;
    return PresentationErrorV1::ZeroExtent;
  }
  impl_->receipt.state = LifecycleStateV1::RecreatePending;
  return PresentationErrorV1::None;
}

PresentationErrorV1 PresentationSessionV1::recreate() noexcept {
  if (impl_ == nullptr || impl_->receipt.state == LifecycleStateV1::Lost)
    return PresentationErrorV1::DeviceLost;
  if (impl_->config.requested_extent.width == 0 ||
      impl_->config.requested_extent.height == 0) {
    impl_->receipt.state = LifecycleStateV1::Suspended;
    return PresentationErrorV1::ZeroExtent;
  }
  const DriverResultV1 idle = impl_->driver.device_wait_idle(impl_->driver.context);
  if (idle != DriverResultV1::Success) {
    const PresentationErrorV1 error =
        map_driver_error(idle, PresentationErrorV1::SubmissionFailed);
    if (error == PresentationErrorV1::DeviceLost) impl_->mark_lost();
    else impl_->receipt.state = LifecycleStateV1::RecreatePending;
    return error;
  }
  PresentationErrorV1 error{};
  if (impl_->surface_lost) {
    // A lost surface cannot be repaired by passing its old swapchain back to
    // vkCreateSwapchainKHR. Tear down the old surface and create a fresh one
    // after the idle point, then build a replacement swapchain on it.
    impl_->destroy_sync();
    impl_->destroy_swapchain();
    if (impl_->surface != 0) {
      impl_->driver.destroy_surface(impl_->driver.context, impl_->surface);
      impl_->surface = 0;
    }
    const DriverResultV1 created_surface =
        impl_->driver.create_surface(impl_->driver.context, &impl_->surface);
    if (created_surface != DriverResultV1::Success || impl_->surface == 0) {
      error = created_surface == DriverResultV1::Success
                  ? PresentationErrorV1::SurfaceCreationFailed
                  : map_driver_error(created_surface,
                                     PresentationErrorV1::SurfaceCreationFailed);
      if (error == PresentationErrorV1::SurfaceLost)
        impl_->mark_surface_lost();
    } else {
      impl_->note_create();
      error = impl_->make_swapchain(0);
    }
  } else {
    error = impl_->make_swapchain(impl_->swapchain);
  }
  if (error != PresentationErrorV1::None) {
    if (error == PresentationErrorV1::DeviceLost) impl_->mark_lost();
    else impl_->receipt.state = LifecycleStateV1::RecreatePending;
    return error;
  }
  impl_->destroy_sync();
  const PresentationErrorV1 sync = impl_->create_sync();
  if (sync != PresentationErrorV1::None) {
    impl_->receipt.state = LifecycleStateV1::RecreatePending;
    return sync;
  }
  impl_->frame_cursor = 0;
  impl_->receipt.state = LifecycleStateV1::Ready;
  return PresentationErrorV1::None;
}

PresentResultV1 PresentationSessionV1::present_frame(
    const ImmutableFrameInputV1 &frame, CommandRecorderV1 recorder,
    CancellationViewV1 cancellation) noexcept {
  PresentResultV1 result{};
  result.frame_id = frame.frame_id;
  if (impl_ == nullptr || impl_->receipt.state == LifecycleStateV1::Lost) {
    result.error = PresentationErrorV1::DeviceLost;
    return result;
  }
  if (impl_->receipt.state != LifecycleStateV1::Ready) {
    result.error = PresentationErrorV1::ResizeRequired;
    result.recreate_required = true;
    return result;
  }
  if (frame.frame_id == 0 || frame.source_generation == 0 ||
      frame.device_generation != impl_->receipt.device_generation ||
      frame.source_image == 0 || frame.source_image_view == 0 ||
      frame.source_layout == 0 || frame.source_format == 0 ||
      frame.source_extent.width == 0 || frame.source_extent.height == 0 ||
      frame.source_ticket.opaque == 0 ||
      recorder.record == nullptr) {
    result.error = PresentationErrorV1::InvalidFrame;
    return result;
  }
  const SourceDescriptorV1 source{
      frame.source_generation,
      frame.device_generation,
      frame.source_image,
      frame.source_image_view,
      frame.source_ready_semaphore,
      frame.source_layout,
      frame.source_format,
      frame.source_extent};
  if (frame.source_ticket != impl_->source_ticket ||
      source != impl_->source_descriptor) {
    result.error = PresentationErrorV1::StaleSource;
    return result;
  }
  if (frame.frame_id <= impl_->last_accepted_frame) {
    result.error = PresentationErrorV1::StaleFrame;
    return result;
  }
  if (cancellation.cancelled()) {
    result.error = PresentationErrorV1::Cancelled;
    return result;
  }

  Impl::FrameSync &sync = impl_->frames[impl_->frame_cursor];
  DriverResultV1 status = impl_->driver.wait_for_fence(
      impl_->driver.context, sync.fence, impl_->config.acquire_timeout_ns);
  if (status != DriverResultV1::Success) {
    result.error = map_driver_error(status, PresentationErrorV1::Backpressure);
    if (result.error == PresentationErrorV1::SurfaceLost) {
      impl_->mark_surface_lost();
      result.recreate_required = true;
    } else if (result.error == PresentationErrorV1::DeviceLost) {
      impl_->mark_lost();
    }
    return result;
  }
  if (cancellation.cancelled()) {
    result.error = PresentationErrorV1::Cancelled;
    return result;
  }

  bool suboptimal{};
  status = impl_->driver.acquire_next_image(
      impl_->driver.context, impl_->swapchain,
      impl_->config.acquire_timeout_ns, sync.image_available,
      &result.image_index);
  if (status == DriverResultV1::Suboptimal) {
    suboptimal = true;
  } else if (status != DriverResultV1::Success) {
    result.error =
        map_driver_error(status, PresentationErrorV1::SubmissionFailed);
    if (result.error == PresentationErrorV1::ResizeRequired) {
      impl_->receipt.state = LifecycleStateV1::RecreatePending;
      result.recreate_required = true;
    } else if (result.error == PresentationErrorV1::SurfaceLost) {
      impl_->mark_surface_lost();
      result.recreate_required = true;
    } else if (result.error == PresentationErrorV1::DeviceLost) {
      impl_->mark_lost();
    } else if (result.error != PresentationErrorV1::DeadlineExceeded) {
      impl_->receipt.state = LifecycleStateV1::RecreatePending;
      result.recreate_required = true;
    }
    return result;
  }
  if (result.image_index >= impl_->image_count) {
    impl_->receipt.state = LifecycleStateV1::RecreatePending;
    result.error = PresentationErrorV1::SubmissionFailed;
    result.recreate_required = true;
    return result;
  }

  status = impl_->driver.reset_command_buffer(impl_->driver.context,
                                               sync.command);
  if (status == DriverResultV1::Success)
    status = impl_->driver.begin_command_buffer(impl_->driver.context,
                                                 sync.command);
  if (status != DriverResultV1::Success) {
    result.error = map_driver_error(status, PresentationErrorV1::RecordFailed);
    if (result.error == PresentationErrorV1::DeviceLost) impl_->mark_lost();
    else {
      impl_->receipt.state = LifecycleStateV1::RecreatePending;
      result.recreate_required = true;
    }
    return result;
  }
  const RecordContextV1 record_context{
      sync.command, impl_->images[result.image_index],
      impl_->image_views[result.image_index], result.image_index,
      impl_->receipt.plan.surface_format, impl_->receipt.plan.extent};
  if (!recorder.record(recorder.context, frame, record_context)) {
    impl_->receipt.state = LifecycleStateV1::RecreatePending;
    result.error = PresentationErrorV1::RecordFailed;
    result.recreate_required = true;
    return result;
  }
  status = impl_->driver.end_command_buffer(impl_->driver.context, sync.command);
  if (status != DriverResultV1::Success) {
    result.error = map_driver_error(status, PresentationErrorV1::RecordFailed);
    if (result.error == PresentationErrorV1::DeviceLost) impl_->mark_lost();
    else {
      impl_->receipt.state = LifecycleStateV1::RecreatePending;
      result.recreate_required = true;
    }
    return result;
  }
  status = impl_->driver.reset_fence(impl_->driver.context, sync.fence);
  if (status == DriverResultV1::Success) {
    status = impl_->driver.submit(
        impl_->driver.context,
        {0, sync.command, sync.image_available, frame.source_ready_semaphore,
         sync.render_finished, sync.fence});
  }
  if (status != DriverResultV1::Success) {
    result.error =
        map_driver_error(status, PresentationErrorV1::SubmissionFailed);
    if (result.error == PresentationErrorV1::DeviceLost) impl_->mark_lost();
    else {
      impl_->receipt.state = LifecycleStateV1::RecreatePending;
      result.recreate_required = true;
    }
    return result;
  }
  result.submitted = true;
  impl_->last_accepted_frame = frame.frame_id;
  status = impl_->driver.present(
      impl_->driver.context,
      {0, impl_->swapchain, result.image_index, sync.render_finished});
  if (status == DriverResultV1::Success ||
      status == DriverResultV1::Suboptimal) {
    result.presented = true;
    impl_->receipt.last_presented_frame = frame.frame_id;
    impl_->frame_cursor = (impl_->frame_cursor + 1U) % impl_->frames.size();
    if (suboptimal || status == DriverResultV1::Suboptimal) {
      result.error = PresentationErrorV1::Suboptimal;
      result.recreate_required = true;
      impl_->receipt.state = LifecycleStateV1::RecreatePending;
    }
    return result;
  }
  result.error = map_driver_error(status, PresentationErrorV1::SubmissionFailed);
  if (result.error == PresentationErrorV1::ResizeRequired) {
    result.recreate_required = true;
    impl_->receipt.state = LifecycleStateV1::RecreatePending;
  } else if (result.error == PresentationErrorV1::SurfaceLost) {
    result.recreate_required = true;
    impl_->mark_surface_lost();
  } else if (result.error == PresentationErrorV1::DeviceLost) {
    impl_->mark_lost();
  } else {
    result.recreate_required = true;
    impl_->receipt.state = LifecycleStateV1::RecreatePending;
  }
  return result;
}

PresentationCreateResultV1 create_presentation_session_v1(
    PresentationDriverV1 driver,
    const platform::lpal::CapabilityReceiptV1 &capability,
    PresentationConfigV1 config) noexcept {
  PresentationCreateResultV1 result{};
  if (!valid_driver(driver)) {
    result.error = PresentationErrorV1::InvalidConfiguration;
    return result;
  }
  auto impl = std::unique_ptr<PresentationSessionV1::Impl>(
      new (std::nothrow)
          PresentationSessionV1::Impl(driver, capability, config));
  if (impl == nullptr) {
    result.error = PresentationErrorV1::ResourceBudgetExceeded;
    return result;
  }
  const DriverResultV1 surface =
      impl->driver.create_surface(impl->driver.context, &impl->surface);
  if (surface != DriverResultV1::Success || impl->surface == 0) {
    result.error = surface == DriverResultV1::Success
                       ? PresentationErrorV1::SurfaceCreationFailed
                       : map_driver_error(surface,
                                          PresentationErrorV1::SurfaceCreationFailed);
    if (result.error == PresentationErrorV1::SurfaceLost)
      impl->mark_surface_lost();
  } else {
    impl->note_create();
    result.error = impl->make_swapchain(0);
    if (result.error == PresentationErrorV1::None)
      result.error = impl->create_sync();
    if (result.error == PresentationErrorV1::None)
      impl->receipt.state = LifecycleStateV1::Ready;
  }
  result.session = std::unique_ptr<PresentationSessionV1>(
      new (std::nothrow) PresentationSessionV1(std::move(impl)));
  if (result.session == nullptr)
    result.error = PresentationErrorV1::ResourceBudgetExceeded;
  return result;
}

} // namespace latticewake::render::backends::vulkan::presentation::v1
