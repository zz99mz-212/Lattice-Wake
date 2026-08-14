#include "vulkan_offscreen_backend.hpp"

#include <vulkan/vulkan.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstring>
#include <limits>
#include <new>
#include <string_view>
#include <utility>
#include <vector>

namespace latticewake::render::vulkan {
namespace {

using Clock = std::chrono::steady_clock;

template <typename T>
[[nodiscard]] bool checked_add(T left, T right, T &result) noexcept {
  static_assert(std::is_unsigned_v<T>);
  if (right > std::numeric_limits<T>::max() - left)
    return false;
  result = static_cast<T>(left + right);
  return true;
}

template <typename T>
[[nodiscard]] bool checked_multiply(T left, T right, T &result) noexcept {
  static_assert(std::is_unsigned_v<T>);
  if (left != 0 && right > std::numeric_limits<T>::max() / left)
    return false;
  result = static_cast<T>(left * right);
  return true;
}

[[nodiscard]] std::uint64_t elapsed_ns(Clock::time_point start) noexcept {
  return static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start)
          .count());
}

[[nodiscard]] std::uint64_t
fnv1a64(std::span<const std::uint8_t> bytes) noexcept {
  std::uint64_t hash = 14695981039346656037ULL;
  for (std::uint8_t byte : bytes) {
    hash ^= byte;
    hash *= 1099511628211ULL;
  }
  return hash;
}

[[nodiscard]] std::uint64_t fnv1a64(std::span<const std::byte> bytes) noexcept {
  std::uint64_t hash = 14695981039346656037ULL;
  for (std::byte byte : bytes) {
    hash ^= std::to_integer<std::uint8_t>(byte);
    hash *= 1099511628211ULL;
  }
  return hash;
}

[[nodiscard]] std::uint32_t pack_rgba(core::Rgba8 color) noexcept {
  return static_cast<std::uint32_t>(color.r) |
         (static_cast<std::uint32_t>(color.g) << 8U) |
         (static_cast<std::uint32_t>(color.b) << 16U) |
         (static_cast<std::uint32_t>(color.a) << 24U);
}

struct alignas(4) ShaderDrawRecord final {
  std::uint32_t stable_id_lo{};
  std::uint32_t stable_id_hi{};
  std::int32_t layer{};
  std::uint32_t kind{};
  std::int32_t x0{};
  std::int32_t y0{};
  std::int32_t x1{};
  std::int32_t y1{};
  std::uint32_t rgba{};
};

static_assert(sizeof(ShaderDrawRecord) == 36);

struct PushConstants final {
  std::uint32_t width{};
  std::uint32_t height{};
  std::uint32_t record_count{};
  std::uint32_t mode{};
  std::uint32_t clear_rgba{};
};

struct ValidatedInput final {
  VulkanError error{VulkanError::None};
  core::RenderStats stats{};
  std::size_t pixel_count{};
  std::size_t row_bytes{};
  std::size_t target_span{};
  std::vector<ShaderDrawRecord> records{};
};

[[nodiscard]] bool ranges_overlap(const void *left, std::size_t left_size,
                                  const void *right,
                                  std::size_t right_size) noexcept {
  if (left_size == 0 || right_size == 0)
    return false;
  const auto left_start = reinterpret_cast<std::uintptr_t>(left);
  const auto right_start = reinterpret_cast<std::uintptr_t>(right);
  std::uintptr_t left_end{};
  std::uintptr_t right_end{};
  if (!checked_add(left_start, left_size, left_end) ||
      !checked_add(right_start, right_size, right_end)) {
    return true;
  }
  return left_start < right_end && right_start < left_end;
}

[[nodiscard]] ValidatedInput validate_input(const core::FrameInput &frame,
                                            const core::ImageTarget &target,
                                            const VulkanLimits &limits) {
  ValidatedInput result{};
  if (frame.header.width != limits.width ||
      frame.header.height != limits.height || target.width != limits.width ||
      target.height != limits.height || target.rgba == nullptr ||
      frame.records.size() > limits.max_records) {
    result.error = frame.records.size() > limits.max_records
                       ? VulkanError::ResourceLimit
                       : VulkanError::InvalidInput;
    return result;
  }
  if (!checked_multiply(static_cast<std::size_t>(limits.width), std::size_t{4},
                        result.row_bytes) ||
      !checked_multiply(static_cast<std::size_t>(limits.width),
                        static_cast<std::size_t>(limits.height),
                        result.pixel_count)) {
    result.error = VulkanError::ResourceLimit;
    return result;
  }
  if (target.row_stride < result.row_bytes) {
    result.error = VulkanError::InvalidInput;
    return result;
  }
  std::size_t preceding_rows{};
  if (!checked_multiply(static_cast<std::size_t>(limits.height - 1),
                        target.row_stride, preceding_rows) ||
      !checked_add(preceding_rows, result.row_bytes, result.target_span) ||
      target.byte_length < result.target_span) {
    result.error = VulkanError::ResourceLimit;
    return result;
  }
  std::size_t source_bytes{};
  if (!checked_multiply(frame.records.size(), sizeof(core::DrawRecord),
                        source_bytes) ||
      ranges_overlap(target.rgba, result.target_span, frame.records.data(),
                     source_bytes)) {
    result.error = VulkanError::InvalidInput;
    return result;
  }

  try {
    result.records.reserve(frame.records.size());
  } catch (const std::bad_alloc &) {
    result.error = VulkanError::AllocationFailed;
    return result;
  } catch (const std::length_error &) {
    result.error = VulkanError::ResourceLimit;
    return result;
  }

  std::int32_t previous_layer{};
  std::uint64_t previous_id{};
  bool have_previous{};
  std::size_t fragments{};
  for (const core::DrawRecord &record : frame.records) {
    if (have_previous &&
        (record.layer < previous_layer ||
         (record.layer == previous_layer && record.stable_id <= previous_id))) {
      result.error = VulkanError::InvalidInput;
      return result;
    }
    if (record.kind != core::PrimitiveKind::SolidRectangle ||
        record.x0 >= record.x1 || record.y0 >= record.y1) {
      result.error = VulkanError::InvalidInput;
      return result;
    }
    previous_layer = record.layer;
    previous_id = record.stable_id;
    have_previous = true;

    const std::int64_t x0 = std::max<std::int64_t>(0, record.x0);
    const std::int64_t y0 = std::max<std::int64_t>(0, record.y0);
    const std::int64_t x1 = std::min<std::int64_t>(limits.width, record.x1);
    const std::int64_t y1 = std::min<std::int64_t>(limits.height, record.y1);
    if (x0 >= x1 || y0 >= y1) {
      ++result.stats.culled_records;
    } else {
      ++result.stats.visible_records;
      std::size_t area{};
      if (!checked_multiply(static_cast<std::size_t>(x1 - x0),
                            static_cast<std::size_t>(y1 - y0), area) ||
          !checked_add(fragments, area, fragments) ||
          fragments > limits.max_fragments) {
        result.error = VulkanError::ResourceLimit;
        return result;
      }
    }
    result.records.push_back(ShaderDrawRecord{
        static_cast<std::uint32_t>(record.stable_id),
        static_cast<std::uint32_t>(record.stable_id >> 32U), record.layer,
        static_cast<std::uint32_t>(record.kind), record.x0, record.y0,
        record.x1, record.y1, pack_rgba(record.color)});
  }
  result.stats.submitted_records = frame.records.size();
  result.stats.shaded_fragments = fragments;
  result.stats.scratch_bytes = result.pixel_count * 4;
  return result;
}

[[nodiscard]] VulkanError map_vk_error(VkResult result) noexcept {
  if (result == VK_ERROR_DEVICE_LOST)
    return VulkanError::DeviceLost;
  if (result == VK_ERROR_OUT_OF_HOST_MEMORY ||
      result == VK_ERROR_OUT_OF_DEVICE_MEMORY) {
    return VulkanError::AllocationFailed;
  }
  return VulkanError::SubmissionFailed;
}

struct Buffer final {
  VkBuffer handle{VK_NULL_HANDLE};
  VkDeviceMemory memory{VK_NULL_HANDLE};
  VkDeviceSize size{};
  VkDeviceSize allocation_size{};
};

} // namespace

struct VulkanOffscreenRenderer::Impl final {
  explicit Impl(std::span<const std::uint32_t> shader_words,
                VulkanConfig requested_config)
      : config(std::move(requested_config)) {
    const auto started = Clock::now();
    initialize(shader_words);
    receipt.available = error == VulkanError::None;
    initialization_ns = elapsed_ns(started);
  }

  ~Impl() { destroy(); }

  void destroy() noexcept {
    if (device != VK_NULL_HANDLE)
      vkDeviceWaitIdle(device);
    if (pipeline != VK_NULL_HANDLE)
      vkDestroyPipeline(device, pipeline, nullptr);
    if (pipeline_layout != VK_NULL_HANDLE) {
      vkDestroyPipelineLayout(device, pipeline_layout, nullptr);
    }
    if (descriptor_layout != VK_NULL_HANDLE) {
      vkDestroyDescriptorSetLayout(device, descriptor_layout, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE) {
      vkDestroyCommandPool(device, command_pool, nullptr);
    }
    if (device != VK_NULL_HANDLE)
      vkDestroyDevice(device, nullptr);
    if (instance != VK_NULL_HANDLE)
      vkDestroyInstance(instance, nullptr);
  }

  void fail(VulkanError failure) noexcept {
    if (error == VulkanError::None)
      error = failure;
  }

  void initialize(std::span<const std::uint32_t> shader_words) {
    if (shader_words.size() < 5 || shader_words.front() != 0x07230203U ||
        config.limits.width == 0 || config.limits.height == 0 ||
        config.limits.max_records == 0 || config.limits.max_device_bytes == 0) {
      fail(VulkanError::InvalidShader);
      return;
    }
    receipt.module_hash = fnv1a64(std::as_bytes(shader_words));

    std::uint32_t loader_version = VK_API_VERSION_1_0;
    if (vkEnumerateInstanceVersion(&loader_version) != VK_SUCCESS) {
      fail(VulkanError::Unavailable);
      return;
    }
    receipt.loader_api_version = loader_version;
    if (loader_version < VK_API_VERSION_1_3) {
      fail(VulkanError::UnsupportedDevice);
      return;
    }

    const VkApplicationInfo application{VK_STRUCTURE_TYPE_APPLICATION_INFO,
                                        nullptr,
                                        "Lattice Vulkan Proof",
                                        1,
                                        "Lattice Render Engine",
                                        1,
                                        VK_API_VERSION_1_3};
    const VkInstanceCreateInfo instance_info{
        VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        nullptr,
        0,
        &application,
        0,
        nullptr,
        0,
        nullptr};
    VkResult status = vkCreateInstance(&instance_info, nullptr, &instance);
    if (status != VK_SUCCESS) {
      fail(map_vk_error(status));
      return;
    }

    std::uint32_t physical_count{};
    status = vkEnumeratePhysicalDevices(instance, &physical_count, nullptr);
    if (status != VK_SUCCESS || physical_count == 0) {
      fail(VulkanError::Unavailable);
      return;
    }
    std::vector<VkPhysicalDevice> physical_devices(physical_count);
    status = vkEnumeratePhysicalDevices(instance, &physical_count,
                                        physical_devices.data());
    if (status != VK_SUCCESS) {
      fail(map_vk_error(status));
      return;
    }

    int best_score = -1;
    VkPhysicalDeviceProperties selected_properties{};
    for (VkPhysicalDevice candidate : physical_devices) {
      VkPhysicalDeviceProperties properties{};
      vkGetPhysicalDeviceProperties(candidate, &properties);
      if (properties.apiVersion < VK_API_VERSION_1_3 ||
          (!config.required_device_name.empty() &&
           std::string_view(properties.deviceName)
                   .find(config.required_device_name) ==
               std::string_view::npos)) {
        continue;
      }
      std::uint32_t family_count{};
      vkGetPhysicalDeviceQueueFamilyProperties(candidate, &family_count,
                                               nullptr);
      std::vector<VkQueueFamilyProperties> families(family_count);
      vkGetPhysicalDeviceQueueFamilyProperties(candidate, &family_count,
                                               families.data());
      for (std::uint32_t family = 0; family < family_count; ++family) {
        if ((families[family].queueFlags & VK_QUEUE_COMPUTE_BIT) == 0)
          continue;
        const int score =
            properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 2
            : properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU
                ? 1
                : 0;
        if (score > best_score) {
          best_score = score;
          physical = candidate;
          queue_family = family;
          selected_properties = properties;
        }
        break;
      }
    }
    if (physical == VK_NULL_HANDLE) {
      fail(VulkanError::UnsupportedDevice);
      return;
    }

    receipt.device_api_version = selected_properties.apiVersion;
    receipt.vendor_id = selected_properties.vendorID;
    receipt.device_id = selected_properties.deviceID;
    receipt.driver_version = selected_properties.driverVersion;
    receipt.queue_family = queue_family;
    receipt.max_storage_buffer_range =
        selected_properties.limits.maxStorageBufferRange;
    receipt.device_name = selected_properties.deviceName;

    VkPhysicalDeviceDriverProperties driver{};
    driver.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES;
    VkPhysicalDeviceProperties2 properties2{};
    properties2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    properties2.pNext = &driver;
    vkGetPhysicalDeviceProperties2(physical, &properties2);
    receipt.driver_name = driver.driverName;
    receipt.driver_info = driver.driverInfo;

    const float priority = 1.0F;
    const VkDeviceQueueCreateInfo queue_info{
        VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        nullptr,
        0,
        queue_family,
        1,
        &priority};
    const VkDeviceCreateInfo device_info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
                                         nullptr,
                                         0,
                                         1,
                                         &queue_info,
                                         0,
                                         nullptr,
                                         0,
                                         nullptr,
                                         nullptr};
    status = vkCreateDevice(physical, &device_info, nullptr, &device);
    if (status != VK_SUCCESS) {
      fail(map_vk_error(status));
      return;
    }
    vkGetDeviceQueue(device, queue_family, 0, &queue);

    const VkCommandPoolCreateInfo pool_info{
        VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr,
        VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, queue_family};
    status = vkCreateCommandPool(device, &pool_info, nullptr, &command_pool);
    if (status != VK_SUCCESS) {
      fail(map_vk_error(status));
      return;
    }

    const std::array bindings{
        VkDescriptorSetLayoutBinding{0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1,
                                     VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        VkDescriptorSetLayoutBinding{1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1,
                                     VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        VkDescriptorSetLayoutBinding{2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1,
                                     VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
    };
    const VkDescriptorSetLayoutCreateInfo descriptor_info{
        VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0,
        static_cast<std::uint32_t>(bindings.size()), bindings.data()};
    status = vkCreateDescriptorSetLayout(device, &descriptor_info, nullptr,
                                         &descriptor_layout);
    if (status != VK_SUCCESS) {
      fail(map_vk_error(status));
      return;
    }
    const VkPushConstantRange push_range{VK_SHADER_STAGE_COMPUTE_BIT, 0,
                                         sizeof(PushConstants)};
    const VkPipelineLayoutCreateInfo layout_info{
        VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        nullptr,
        0,
        1,
        &descriptor_layout,
        1,
        &push_range};
    status =
        vkCreatePipelineLayout(device, &layout_info, nullptr, &pipeline_layout);
    if (status != VK_SUCCESS) {
      fail(map_vk_error(status));
      return;
    }

    const VkShaderModuleCreateInfo module_info{
        VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0,
        shader_words.size_bytes(), shader_words.data()};
    VkShaderModule module{VK_NULL_HANDLE};
    status = vkCreateShaderModule(device, &module_info, nullptr, &module);
    if (status != VK_SUCCESS) {
      fail(VulkanError::InvalidShader);
      return;
    }
    const VkPipelineShaderStageCreateInfo stage{
        VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
        nullptr,
        0,
        VK_SHADER_STAGE_COMPUTE_BIT,
        module,
        "main",
        nullptr};
    const VkComputePipelineCreateInfo pipeline_info{
        VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        nullptr,
        0,
        stage,
        pipeline_layout,
        VK_NULL_HANDLE,
        0};
    status = vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &pipeline_info,
                                      nullptr, &pipeline);
    vkDestroyShaderModule(device, module, nullptr);
    if (status != VK_SUCCESS) {
      fail(VulkanError::InvalidShader);
      return;
    }
  }

  [[nodiscard]] std::uint32_t
  find_memory_type(std::uint32_t bits,
                   VkMemoryPropertyFlags required) const noexcept {
    VkPhysicalDeviceMemoryProperties properties{};
    vkGetPhysicalDeviceMemoryProperties(physical, &properties);
    for (std::uint32_t index = 0; index < properties.memoryTypeCount; ++index) {
      if ((bits & (1U << index)) != 0 &&
          (properties.memoryTypes[index].propertyFlags & required) ==
              required) {
        return index;
      }
    }
    return std::numeric_limits<std::uint32_t>::max();
  }

  [[nodiscard]] VulkanError create_buffer(VkDeviceSize size,
                                          VkBufferUsageFlags usage,
                                          std::size_t allocation_budget,
                                          Buffer &buffer) const noexcept {
    const VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                                  nullptr,
                                  0,
                                  size,
                                  usage,
                                  VK_SHARING_MODE_EXCLUSIVE,
                                  0,
                                  nullptr};
    VkResult status = vkCreateBuffer(device, &info, nullptr, &buffer.handle);
    if (status != VK_SUCCESS)
      return map_vk_error(status);
    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(device, buffer.handle, &requirements);
    if (requirements.size > allocation_budget) {
      vkDestroyBuffer(device, buffer.handle, nullptr);
      buffer.handle = VK_NULL_HANDLE;
      return VulkanError::ResourceLimit;
    }
    const std::uint32_t memory_type = find_memory_type(
        requirements.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                         VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (memory_type == std::numeric_limits<std::uint32_t>::max()) {
      vkDestroyBuffer(device, buffer.handle, nullptr);
      buffer.handle = VK_NULL_HANDLE;
      return VulkanError::UnsupportedDevice;
    }
    const VkMemoryAllocateInfo allocation{
        VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, requirements.size,
        memory_type};
    status = vkAllocateMemory(device, &allocation, nullptr, &buffer.memory);
    if (status != VK_SUCCESS) {
      vkDestroyBuffer(device, buffer.handle, nullptr);
      buffer.handle = VK_NULL_HANDLE;
      return map_vk_error(status);
    }
    status = vkBindBufferMemory(device, buffer.handle, buffer.memory, 0);
    if (status != VK_SUCCESS) {
      vkFreeMemory(device, buffer.memory, nullptr);
      vkDestroyBuffer(device, buffer.handle, nullptr);
      buffer = {};
      return map_vk_error(status);
    }
    buffer.size = size;
    buffer.allocation_size = requirements.size;
    return VulkanError::None;
  }

  void destroy_buffer(Buffer &buffer) const noexcept {
    if (buffer.handle != VK_NULL_HANDLE) {
      vkDestroyBuffer(device, buffer.handle, nullptr);
    }
    if (buffer.memory != VK_NULL_HANDLE) {
      vkFreeMemory(device, buffer.memory, nullptr);
    }
    buffer = {};
  }

  VulkanConfig config{};
  VulkanError error{VulkanError::None};
  CapabilityReceipt receipt{};
  std::uint64_t initialization_ns{};
  VkInstance instance{VK_NULL_HANDLE};
  VkPhysicalDevice physical{VK_NULL_HANDLE};
  VkDevice device{VK_NULL_HANDLE};
  VkQueue queue{VK_NULL_HANDLE};
  std::uint32_t queue_family{};
  VkCommandPool command_pool{VK_NULL_HANDLE};
  VkDescriptorSetLayout descriptor_layout{VK_NULL_HANDLE};
  VkPipelineLayout pipeline_layout{VK_NULL_HANDLE};
  VkPipeline pipeline{VK_NULL_HANDLE};
};

std::uint64_t capability_device_key(const CapabilityReceipt &receipt) noexcept {
  std::uint64_t hash = 14695981039346656037ULL;
  const auto add = [&hash](auto value) {
    const auto bytes = std::as_bytes(std::span{&value, std::size_t{1}});
    for (std::byte byte : bytes) {
      hash ^= std::to_integer<std::uint8_t>(byte);
      hash *= 1099511628211ULL;
    }
  };
  add(receipt.vendor_id);
  add(receipt.device_id);
  add(receipt.driver_version);
  add(receipt.device_api_version);
  return hash;
}

std::uint64_t frame_workload_key(const core::FrameInput &frame) noexcept {
  std::uint64_t hash = 14695981039346656037ULL;
  const auto add = [&hash](auto value) {
    using Value = decltype(value);
    using Unsigned = std::make_unsigned_t<Value>;
    std::uint64_t bits =
        static_cast<std::uint64_t>(static_cast<Unsigned>(value));
    for (std::size_t index = 0; index < sizeof(Value); ++index) {
      hash ^= static_cast<std::uint8_t>(bits & 0xffU);
      hash *= 1099511628211ULL;
      bits >>= 8U;
    }
  };
  add(frame.header.width);
  add(frame.header.height);
  add(frame.header.clear.r);
  add(frame.header.clear.g);
  add(frame.header.clear.b);
  add(frame.header.clear.a);
  add(static_cast<std::uint64_t>(frame.records.size()));
  for (const core::DrawRecord &record : frame.records) {
    add(record.stable_id);
    add(record.layer);
    add(static_cast<std::uint8_t>(record.kind));
    add(record.x0);
    add(record.y0);
    add(record.x1);
    add(record.y1);
    add(record.color.r);
    add(record.color.g);
    add(record.color.b);
    add(record.color.a);
  }
  return hash;
}

bool admits_vulkan(const CapabilityReceipt &capability,
                   const PlacementEvidence &evidence,
                   const core::FrameInput &frame) noexcept {
  return capability.available && evidence.schema_version == 1 &&
         evidence.device_key == capability_device_key(capability) &&
         evidence.module_hash == capability.module_hash &&
         evidence.workload_hash == frame_workload_key(frame) &&
         evidence.width == frame.header.width &&
         evidence.height == frame.header.height && evidence.width == 320 &&
         evidence.height == 180 &&
         evidence.record_count == frame.records.size() &&
         evidence.sample_count >= 100 && evidence.exact_rgba_parity &&
         evidence.includes_compile_warmup_upload_sync_readback &&
         evidence.cpu_total_path_p95_ns > 0 &&
         evidence.gpu_total_path_p95_ns > 0 &&
         evidence.gpu_total_path_p95_ns < evidence.cpu_total_path_p95_ns;
}

VulkanOffscreenRenderer::VulkanOffscreenRenderer(
    std::span<const std::uint32_t> shader_words, VulkanConfig config)
    : impl_(std::make_unique<Impl>(shader_words, std::move(config))) {}

VulkanOffscreenRenderer::~VulkanOffscreenRenderer() = default;

bool VulkanOffscreenRenderer::available() const noexcept {
  return impl_ != nullptr && impl_->error == VulkanError::None;
}

VulkanError VulkanOffscreenRenderer::initialization_error() const noexcept {
  return impl_ == nullptr ? VulkanError::Unavailable : impl_->error;
}

const CapabilityReceipt &VulkanOffscreenRenderer::capability() const noexcept {
  return impl_->receipt;
}

VulkanRenderResult
VulkanOffscreenRenderer::render(const core::FrameInput &frame,
                                const core::ImageTarget &target,
                                core::CancellationView cancellation) {
  VulkanRenderResult result{};
  const auto total_started = Clock::now();
  result.timing.initialization_ns = impl_->initialization_ns;
  if (!available()) {
    result.error = initialization_error();
    return result;
  }
  ValidatedInput input = validate_input(frame, target, impl_->config.limits);
  if (input.error != VulkanError::None) {
    result.error = input.error;
    return result;
  }
  if (cancellation.cancelled()) {
    result.error = VulkanError::Cancelled;
    return result;
  }
  if (impl_->config.failure_injection ==
      FailureInjection::DeviceLostBeforeSubmit) {
    result.error = VulkanError::DeviceLost;
    return result;
  }

  const VkDeviceSize record_bytes =
      std::max<VkDeviceSize>(sizeof(ShaderDrawRecord),
                             input.records.size() * sizeof(ShaderDrawRecord));
  const VkDeviceSize image_bytes = input.pixel_count * sizeof(std::uint32_t);
  std::size_t device_bytes{};
  if (!checked_add(static_cast<std::size_t>(record_bytes),
                   static_cast<std::size_t>(image_bytes), device_bytes) ||
      !checked_add(device_bytes, static_cast<std::size_t>(image_bytes),
                   device_bytes) ||
      device_bytes > impl_->config.limits.max_device_bytes ||
      record_bytes > impl_->receipt.max_storage_buffer_range ||
      image_bytes > impl_->receipt.max_storage_buffer_range) {
    result.error = VulkanError::ResourceLimit;
    return result;
  }
  result.timing.input_bytes = input.records.size() * sizeof(ShaderDrawRecord);
  result.timing.host_bytes_peak = result.timing.input_bytes + image_bytes;
  result.timing.readback_bytes = image_bytes;

  Buffer records{};
  Buffer winners{};
  Buffer pixels{};
  VkDescriptorPool descriptor_pool{VK_NULL_HANDLE};
  VkCommandBuffer command{VK_NULL_HANDLE};
  VkFence fence{VK_NULL_HANDLE};
  const auto cleanup = [&]() {
    if (fence != VK_NULL_HANDLE)
      vkDestroyFence(impl_->device, fence, nullptr);
    if (command != VK_NULL_HANDLE) {
      vkFreeCommandBuffers(impl_->device, impl_->command_pool, 1, &command);
    }
    if (descriptor_pool != VK_NULL_HANDLE) {
      vkDestroyDescriptorPool(impl_->device, descriptor_pool, nullptr);
    }
    impl_->destroy_buffer(pixels);
    impl_->destroy_buffer(winners);
    impl_->destroy_buffer(records);
  };
  const auto fail_cleanup = [&](VulkanError error) {
    result.error = error;
    if (error == VulkanError::DeviceLost) {
      impl_->error = VulkanError::DeviceLost;
      impl_->receipt.available = false;
    }
    cleanup();
    return result;
  };

  std::size_t remaining_device_bytes = impl_->config.limits.max_device_bytes;
  VulkanError buffer_error =
      impl_->create_buffer(record_bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                           remaining_device_bytes, records);
  if (buffer_error != VulkanError::None)
    return fail_cleanup(buffer_error);
  remaining_device_bytes -= static_cast<std::size_t>(records.allocation_size);
  buffer_error = impl_->create_buffer(image_bytes,
                                      VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                          VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                      remaining_device_bytes, winners);
  if (buffer_error != VulkanError::None)
    return fail_cleanup(buffer_error);
  remaining_device_bytes -= static_cast<std::size_t>(winners.allocation_size);
  buffer_error =
      impl_->create_buffer(image_bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                           remaining_device_bytes, pixels);
  if (buffer_error != VulkanError::None)
    return fail_cleanup(buffer_error);
  remaining_device_bytes -= static_cast<std::size_t>(pixels.allocation_size);
  result.timing.device_bytes_peak =
      impl_->config.limits.max_device_bytes - remaining_device_bytes;

  const auto upload_started = Clock::now();
  void *mapped{};
  VkResult status =
      vkMapMemory(impl_->device, records.memory, 0, record_bytes, 0, &mapped);
  if (status != VK_SUCCESS)
    return fail_cleanup(map_vk_error(status));
  if (!input.records.empty()) {
    std::memcpy(mapped, input.records.data(),
                input.records.size() * sizeof(ShaderDrawRecord));
  } else {
    std::memset(mapped, 0, sizeof(ShaderDrawRecord));
  }
  vkUnmapMemory(impl_->device, records.memory);
  result.timing.upload_ns = elapsed_ns(upload_started);

  const VkDescriptorPoolSize pool_size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 3};
  const VkDescriptorPoolCreateInfo pool_info{
      VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
      nullptr,
      0,
      1,
      1,
      &pool_size};
  status = vkCreateDescriptorPool(impl_->device, &pool_info, nullptr,
                                  &descriptor_pool);
  if (status != VK_SUCCESS)
    return fail_cleanup(map_vk_error(status));
  const VkDescriptorSetAllocateInfo set_info{
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, descriptor_pool,
      1, &impl_->descriptor_layout};
  VkDescriptorSet descriptor_set{VK_NULL_HANDLE};
  status = vkAllocateDescriptorSets(impl_->device, &set_info, &descriptor_set);
  if (status != VK_SUCCESS)
    return fail_cleanup(map_vk_error(status));
  const std::array buffer_infos{
      VkDescriptorBufferInfo{records.handle, 0, record_bytes},
      VkDescriptorBufferInfo{winners.handle, 0, image_bytes},
      VkDescriptorBufferInfo{pixels.handle, 0, image_bytes},
  };
  std::array<VkWriteDescriptorSet, 3> writes{};
  for (std::uint32_t index = 0; index < writes.size(); ++index) {
    writes[index] = VkWriteDescriptorSet{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                                         nullptr,
                                         descriptor_set,
                                         index,
                                         0,
                                         1,
                                         VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                                         nullptr,
                                         &buffer_infos[index],
                                         nullptr};
  }
  vkUpdateDescriptorSets(impl_->device, writes.size(), writes.data(), 0,
                         nullptr);

  const VkCommandBufferAllocateInfo command_info{
      VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr,
      impl_->command_pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
  status = vkAllocateCommandBuffers(impl_->device, &command_info, &command);
  if (status != VK_SUCCESS)
    return fail_cleanup(map_vk_error(status));
  const VkCommandBufferBeginInfo begin{
      VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr,
      VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
  status = vkBeginCommandBuffer(command, &begin);
  if (status != VK_SUCCESS)
    return fail_cleanup(map_vk_error(status));
  vkCmdFillBuffer(command, winners.handle, 0, image_bytes, 0);
  const VkBufferMemoryBarrier transfer_barrier{
      VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
      nullptr,
      VK_ACCESS_TRANSFER_WRITE_BIT,
      VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT,
      VK_QUEUE_FAMILY_IGNORED,
      VK_QUEUE_FAMILY_IGNORED,
      winners.handle,
      0,
      image_bytes};
  vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 1,
                       &transfer_barrier, 0, nullptr);
  vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_COMPUTE, impl_->pipeline);
  vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_COMPUTE,
                          impl_->pipeline_layout, 0, 1, &descriptor_set, 0,
                          nullptr);
  PushConstants push{frame.header.width, frame.header.height,
                     static_cast<std::uint32_t>(input.records.size()), 0,
                     pack_rgba(frame.header.clear)};
  if (!input.records.empty()) {
    vkCmdPushConstants(command, impl_->pipeline_layout,
                       VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
    vkCmdDispatch(
        command, (static_cast<std::uint32_t>(input.records.size()) + 63U) / 64U,
        1, 1);
  }
  const VkBufferMemoryBarrier winner_barrier{
      VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
      nullptr,
      VK_ACCESS_SHADER_WRITE_BIT,
      VK_ACCESS_SHADER_READ_BIT,
      VK_QUEUE_FAMILY_IGNORED,
      VK_QUEUE_FAMILY_IGNORED,
      winners.handle,
      0,
      image_bytes};
  vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                       VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 1,
                       &winner_barrier, 0, nullptr);
  push.mode = 1;
  vkCmdPushConstants(command, impl_->pipeline_layout,
                     VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
  vkCmdDispatch(command,
                (static_cast<std::uint32_t>(input.pixel_count) + 63U) / 64U, 1,
                1);
  const VkBufferMemoryBarrier host_barrier{
      VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
      nullptr,
      VK_ACCESS_SHADER_WRITE_BIT,
      VK_ACCESS_HOST_READ_BIT,
      VK_QUEUE_FAMILY_IGNORED,
      VK_QUEUE_FAMILY_IGNORED,
      pixels.handle,
      0,
      image_bytes};
  vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                       VK_PIPELINE_STAGE_HOST_BIT, 0, 0, nullptr, 1,
                       &host_barrier, 0, nullptr);
  status = vkEndCommandBuffer(command);
  if (status != VK_SUCCESS)
    return fail_cleanup(map_vk_error(status));
  VkFenceCreateInfo fence_info{};
  fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
  status = vkCreateFence(impl_->device, &fence_info, nullptr, &fence);
  if (status != VK_SUCCESS)
    return fail_cleanup(map_vk_error(status));
  const VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO,
                            nullptr,
                            0,
                            nullptr,
                            nullptr,
                            1,
                            &command,
                            0,
                            nullptr};
  const auto submit_started = Clock::now();
  status = vkQueueSubmit(impl_->queue, 1, &submit, fence);
  if (status != VK_SUCCESS)
    return fail_cleanup(map_vk_error(status));
  status = vkWaitForFences(impl_->device, 1, &fence, VK_TRUE,
                           impl_->config.limits.wait_timeout_ns);
  result.timing.submit_wait_ns = elapsed_ns(submit_started);
  if (status == VK_TIMEOUT) {
    vkDeviceWaitIdle(impl_->device);
    return fail_cleanup(VulkanError::DeadlineExceeded);
  }
  if (status != VK_SUCCESS)
    return fail_cleanup(map_vk_error(status));
  if (cancellation.cancelled())
    return fail_cleanup(VulkanError::Cancelled);
  if (impl_->config.failure_injection ==
      FailureInjection::DeviceLostBeforeCommit) {
    return fail_cleanup(VulkanError::DeviceLost);
  }

  const auto readback_started = Clock::now();
  status =
      vkMapMemory(impl_->device, pixels.memory, 0, image_bytes, 0, &mapped);
  if (status != VK_SUCCESS)
    return fail_cleanup(map_vk_error(status));
  std::vector<std::uint8_t> rgba{};
  try {
    rgba.resize(image_bytes);
  } catch (const std::bad_alloc &) {
    vkUnmapMemory(impl_->device, pixels.memory);
    return fail_cleanup(VulkanError::AllocationFailed);
  } catch (const std::length_error &) {
    vkUnmapMemory(impl_->device, pixels.memory);
    return fail_cleanup(VulkanError::ResourceLimit);
  }
  const auto *words = static_cast<const std::uint32_t *>(mapped);
  for (std::size_t index = 0; index < input.pixel_count; ++index) {
    const std::uint32_t packed = words[index];
    rgba[index * 4] = static_cast<std::uint8_t>(packed);
    rgba[index * 4 + 1] = static_cast<std::uint8_t>(packed >> 8U);
    rgba[index * 4 + 2] = static_cast<std::uint8_t>(packed >> 16U);
    rgba[index * 4 + 3] = static_cast<std::uint8_t>(packed >> 24U);
  }
  vkUnmapMemory(impl_->device, pixels.memory);
  result.timing.readback_ns = elapsed_ns(readback_started);
  input.stats.rgba_hash = fnv1a64(rgba);
  if (cancellation.cancelled())
    return fail_cleanup(VulkanError::Cancelled);

  for (std::size_t row = 0; row < frame.header.height; ++row) {
    std::memcpy(target.rgba + row * target.row_stride,
                rgba.data() + row * input.row_bytes, input.row_bytes);
  }
  result.stats = input.stats;
  result.committed = true;
  result.timing.total_path_ns = elapsed_ns(total_started);
  cleanup();
  return result;
}

DispatchResult render_with_fallback(VulkanOffscreenRenderer &candidate,
                                    core::CpuReferenceRenderer &cpu,
                                    const PlacementEvidence &evidence,
                                    const core::FrameInput &frame,
                                    const core::ImageTarget &target,
                                    core::CancellationView cancellation) {
  DispatchResult result{};
  if (!admits_vulkan(candidate.capability(), evidence, frame)) {
    result.path = RenderPath::CpuReference;
    result.result = cpu.render(frame, target, cancellation);
    return result;
  }
  const VulkanRenderResult accelerated =
      candidate.render(frame, target, cancellation);
  result.accelerator_error = accelerated.error;
  result.accelerator_timing = accelerated.timing;
  if (accelerated.ok()) {
    result.path = RenderPath::VulkanCandidate;
    result.result =
        core::RenderResult{core::CoreError::None, accelerated.stats};
    return result;
  }
  result.path = RenderPath::CpuFallback;
  result.result = cpu.render(frame, target, cancellation);
  return result;
}

} // namespace latticewake::render::vulkan
