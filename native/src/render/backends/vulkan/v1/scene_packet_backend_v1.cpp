#include "render/backends/vulkan/v1/scene_packet_backend_v1.hpp"

#include <vulkan/vulkan.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <dlfcn.h>
#include <limits>
#include <new>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace latticewake::render::backends::vulkan::v1 {
namespace {

using Clock = std::chrono::steady_clock;
constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr VkFormat kOutputFormat = VK_FORMAT_R8G8B8A8_UINT;
constexpr std::uint32_t kKnownRecordFlags = core::SceneRecordVisibleV1 |
                                            core::SceneRecordHighContrastV1 |
                                            core::SceneRecordOutlinedV1;

[[nodiscard]] std::uint64_t elapsed_ns(Clock::time_point start) noexcept {
  return static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start)
          .count());
}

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

void hash_byte(std::uint64_t &hash, std::uint8_t value) noexcept {
  hash ^= value;
  hash *= kFnvPrime;
}

template <typename T> void hash_integer(std::uint64_t &hash, T value) noexcept {
  using Raw = std::remove_cv_t<T>;
  using Unsigned = std::make_unsigned_t<Raw>;
  std::uint64_t bits = static_cast<std::uint64_t>(static_cast<Unsigned>(value));
  for (std::size_t byte = 0; byte < sizeof(Raw); ++byte) {
    hash_byte(hash, static_cast<std::uint8_t>(bits & UINT64_C(0xff)));
    bits >>= 8U;
  }
}

[[nodiscard]] std::uint64_t
hash_bytes(std::span<const std::byte> bytes) noexcept {
  std::uint64_t hash = kFnvOffset;
  for (std::byte byte : bytes) {
    hash_byte(hash, std::to_integer<std::uint8_t>(byte));
  }
  return hash;
}

constexpr std::array<std::uint32_t, 64> kSha256RoundConstants{
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU,
    0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U, 0xd807aa98U, 0x12835b01U,
    0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U,
    0xc19bf174U, 0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
    0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU, 0x983e5152U,
    0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U,
    0x06ca6351U, 0x14292967U, 0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU,
    0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
    0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U,
    0xd6990624U, 0xf40e3585U, 0x106aa070U, 0x19a4c116U, 0x1e376c08U,
    0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU,
    0x682e6ff3U, 0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
    0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U};

[[nodiscard]] constexpr std::uint32_t rotate_right(std::uint32_t value,
                                                   unsigned count) noexcept {
  return (value >> count) | (value << (32U - count));
}

[[nodiscard]] std::array<std::uint8_t, 32>
sha256(std::span<const std::byte> bytes) noexcept {
  std::array<std::uint32_t, 8> state{0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U,
                                     0xa54ff53aU, 0x510e527fU, 0x9b05688cU,
                                     0x1f83d9abU, 0x5be0cd19U};
  const auto process = [&state](const std::byte *block) {
    std::array<std::uint32_t, 64> words{};
    for (std::size_t index = 0; index < 16; ++index) {
      const std::size_t offset = index * 4U;
      words[index] = (static_cast<std::uint32_t>(
                          std::to_integer<std::uint8_t>(block[offset]))
                      << 24U) |
                     (static_cast<std::uint32_t>(
                          std::to_integer<std::uint8_t>(block[offset + 1U]))
                      << 16U) |
                     (static_cast<std::uint32_t>(
                          std::to_integer<std::uint8_t>(block[offset + 2U]))
                      << 8U) |
                     static_cast<std::uint32_t>(
                         std::to_integer<std::uint8_t>(block[offset + 3U]));
    }
    for (std::size_t index = 16; index < words.size(); ++index) {
      const std::uint32_t s0 = rotate_right(words[index - 15U], 7) ^
                               rotate_right(words[index - 15U], 18) ^
                               (words[index - 15U] >> 3U);
      const std::uint32_t s1 = rotate_right(words[index - 2U], 17) ^
                               rotate_right(words[index - 2U], 19) ^
                               (words[index - 2U] >> 10U);
      words[index] = words[index - 16U] + s0 + words[index - 7U] + s1;
    }
    std::uint32_t a = state[0];
    std::uint32_t b = state[1];
    std::uint32_t c = state[2];
    std::uint32_t d = state[3];
    std::uint32_t e = state[4];
    std::uint32_t f = state[5];
    std::uint32_t g = state[6];
    std::uint32_t h = state[7];
    for (std::size_t index = 0; index < words.size(); ++index) {
      const std::uint32_t sum1 =
          rotate_right(e, 6) ^ rotate_right(e, 11) ^ rotate_right(e, 25);
      const std::uint32_t choose = (e & f) ^ (~e & g);
      const std::uint32_t temporary1 =
          h + sum1 + choose + kSha256RoundConstants[index] + words[index];
      const std::uint32_t sum0 =
          rotate_right(a, 2) ^ rotate_right(a, 13) ^ rotate_right(a, 22);
      const std::uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
      const std::uint32_t temporary2 = sum0 + majority;
      h = g;
      g = f;
      f = e;
      e = d + temporary1;
      d = c;
      c = b;
      b = a;
      a = temporary1 + temporary2;
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
  };

  std::size_t offset{};
  while (bytes.size() - offset >= 64U) {
    process(bytes.data() + offset);
    offset += 64U;
  }
  std::array<std::byte, 128> final{};
  const std::size_t remainder = bytes.size() - offset;
  if (remainder != 0)
    std::memcpy(final.data(), bytes.data() + offset, remainder);
  final[remainder] = std::byte{0x80};
  const std::size_t final_bytes = remainder < 56U ? 64U : 128U;
  const std::uint64_t bit_count = static_cast<std::uint64_t>(bytes.size()) * 8U;
  for (std::size_t index = 0; index < 8; ++index) {
    final[final_bytes - 1U - index] =
        static_cast<std::byte>((bit_count >> (index * 8U)) & 0xffU);
  }
  process(final.data());
  if (final_bytes == 128U)
    process(final.data() + 64U);

  std::array<std::uint8_t, 32> digest{};
  for (std::size_t index = 0; index < state.size(); ++index) {
    digest[index * 4U] = static_cast<std::uint8_t>(state[index] >> 24U);
    digest[index * 4U + 1U] = static_cast<std::uint8_t>(state[index] >> 16U);
    digest[index * 4U + 2U] = static_cast<std::uint8_t>(state[index] >> 8U);
    digest[index * 4U + 3U] = static_cast<std::uint8_t>(state[index]);
  }
  return digest;
}

[[nodiscard]] bool parse_sha256(std::string_view text,
                                std::array<std::uint8_t, 32> &digest) noexcept {
  if (text.size() != digest.size() * 2U)
    return false;
  const auto nibble = [](char value) -> int {
    if (value >= '0' && value <= '9')
      return value - '0';
    if (value >= 'a' && value <= 'f')
      return value - 'a' + 10;
    return -1;
  };
  for (std::size_t index = 0; index < digest.size(); ++index) {
    const int high = nibble(text[index * 2U]);
    const int low = nibble(text[index * 2U + 1U]);
    if (high < 0 || low < 0)
      return false;
    digest[index] = static_cast<std::uint8_t>((high << 4U) | low);
  }
  return true;
}

[[nodiscard]] bool valid_semantic(core::SceneSemanticV1 value) noexcept {
  return value >= core::SceneSemanticV1::SurveyedSegment &&
         value <= core::SceneSemanticV1::PortalThreshold;
}

[[nodiscard]] bool valid_primitive(core::ScenePrimitiveV1 value) noexcept {
  return value >= core::ScenePrimitiveV1::Line &&
         value <= core::ScenePrimitiveV1::PortalBorder;
}

[[nodiscard]] bool valid_packet_extent(std::uint32_t width,
                                       std::uint32_t height) noexcept {
  // ScenePacketV1 is produced only from the four shared ResolutionTier values;
  // Performance and Accessibility intentionally share 640x360. Pinning those
  // existing extents also proves uvec2->ivec2 conversion, pixel-coordinate
  // subtraction, diamond addition, and dispatch +7 cannot overflow int32.
  return (width == 1280U && height == 720U) ||
         (width == 960U && height == 540U) || (width == 640U && height == 360U);
}

[[nodiscard]] std::uint64_t
recompute_packet_hash(const core::ScenePacketV1 &packet) noexcept {
  const auto &header = packet.header();
  std::uint64_t hash = kFnvOffset;
  hash_integer(hash, header.schema_version);
  hash_integer(hash, header.source_generation);
  hash_integer(hash, header.simulation_tick);
  hash_integer(hash, header.canonical_state_hash);
  hash_integer(hash, header.projection_hash);
  hash_integer(hash, header.camera_id);
  hash_integer(hash, header.camera_revision);
  hash_integer(hash, header.width);
  hash_integer(hash, header.height);
  hash_integer(hash, header.record_count);
  hash_integer(hash, header.accessibility_mode);
  for (const core::ScenePacketRecordV1 &record : packet.records()) {
    hash_integer(hash, record.stable_id);
    hash_integer(hash, record.descriptor_digest);
    hash_integer(hash, static_cast<std::uint32_t>(record.semantic));
    hash_integer(hash, record.accessibility_pattern_id);
    hash_integer(hash, static_cast<std::uint32_t>(record.primitive));
    hash_integer(hash, record.rgba);
    hash_integer(hash, record.x0);
    hash_integer(hash, record.y0);
    hash_integer(hash, record.x1);
    hash_integer(hash, record.y1);
    hash_integer(hash, record.depth0);
    hash_integer(hash, record.depth1);
    hash_integer(hash, record.radius);
    hash_integer(hash, record.flags);
  }
  return hash;
}

[[nodiscard]] std::uint64_t
recompute_graph_hash(const core::ExecutableGraphV2 &graph) noexcept {
  std::uint64_t hash = kFnvOffset;
  for (core::GraphPassIdV2 pass : graph.schedule)
    hash_integer(hash, pass);
  for (const core::ResourceLifetimeV2 &lifetime : graph.lifetimes) {
    hash_integer(hash, lifetime.resource);
    hash_integer(hash, lifetime.first_schedule_index);
    hash_integer(hash, lifetime.last_schedule_index);
    hash_integer(hash, lifetime.alias_slot);
  }
  for (const core::BarrierPlanV2 &barrier : graph.barriers) {
    hash_integer(hash, barrier.resource);
    hash_integer(hash, barrier.before_pass);
    hash_integer(hash, barrier.after_pass);
    hash_integer(hash, static_cast<std::uint8_t>(barrier.source_queue));
    hash_integer(hash, static_cast<std::uint8_t>(barrier.destination_queue));
    hash_integer(hash, barrier.source_stages);
    hash_integer(hash, barrier.destination_stages);
    hash_integer(hash, barrier.source_access);
    hash_integer(hash, barrier.destination_access);
    hash_integer(hash, static_cast<std::uint8_t>(barrier.old_layout));
    hash_integer(hash, static_cast<std::uint8_t>(barrier.new_layout));
    hash_integer(hash,
                 static_cast<std::uint8_t>(barrier.queue_ownership_transfer));
  }
  return hash;
}

[[nodiscard]] bool
packet_structure_valid(const core::ScenePacketV1 &packet) noexcept {
  const auto &header = packet.header();
  if (header.schema_version != core::kScenePacketSchemaV1 ||
      header.structure_size != sizeof(core::ScenePacketHeaderV1) ||
      header.source_generation == 0 || header.canonical_state_hash == 0 ||
      header.projection_hash == 0 || header.packet_hash == 0 ||
      !valid_packet_extent(header.width, header.height) ||
      header.record_count != packet.records().size() ||
      header.record_count > core::kMaximumScenePacketRecordsV1 ||
      header.accessibility_mode > 1) {
    return false;
  }
  for (std::size_t index = 0; index < packet.records().size(); ++index) {
    const auto &record = packet.records()[index];
    if (record.stable_id == 0 || record.descriptor_digest == 0 ||
        !valid_semantic(record.semantic) ||
        !valid_primitive(record.primitive) ||
        (record.flags & ~kKnownRecordFlags) != 0 || record.radius > 4096U ||
        record.x0 < -1'048'576 || record.x0 > 1'048'576 ||
        record.y0 < -1'048'576 || record.y0 > 1'048'576 ||
        record.x1 < -1'048'576 || record.x1 > 1'048'576 ||
        record.y1 < -1'048'576 || record.y1 > 1'048'576) {
      return false;
    }
    for (std::size_t earlier = 0; earlier < index; ++earlier) {
      if (packet.records()[earlier].stable_id == record.stable_id &&
          packet.records()[earlier].semantic == record.semantic) {
        return false;
      }
    }
  }
  return recompute_packet_hash(packet) == header.packet_hash;
}

[[nodiscard]] bool queue_valid(core::QueueClassV2 value) noexcept {
  return value == core::QueueClassV2::Graphics ||
         value == core::QueueClassV2::Compute ||
         value == core::QueueClassV2::Transfer;
}

[[nodiscard]] bool layout_valid(core::ResourceLayoutV2 value) noexcept {
  return value >= core::ResourceLayoutV2::Undefined &&
         value <= core::ResourceLayoutV2::Present;
}

[[nodiscard]] bool
graph_structure_valid(const core::ExecutableGraphV2 &graph) noexcept {
  if (graph.schedule.empty() || graph.plan_hash == 0 ||
      graph.declared_bytes == 0 ||
      graph.transient_peak_bytes > graph.declared_bytes) {
    return false;
  }
  for (std::size_t index = 0; index < graph.schedule.size(); ++index) {
    for (std::size_t earlier = 0; earlier < index; ++earlier) {
      if (graph.schedule[index] == graph.schedule[earlier])
        return false;
    }
  }
  for (std::size_t index = 0; index < graph.lifetimes.size(); ++index) {
    const auto &lifetime = graph.lifetimes[index];
    if (lifetime.first_schedule_index > lifetime.last_schedule_index ||
        lifetime.last_schedule_index >= graph.schedule.size()) {
      return false;
    }
    for (std::size_t earlier = 0; earlier < index; ++earlier) {
      if (graph.lifetimes[earlier].resource == lifetime.resource)
        return false;
    }
  }
  const auto schedule_index = [&graph](core::GraphPassIdV2 id) {
    for (std::size_t index = 0; index < graph.schedule.size(); ++index) {
      if (graph.schedule[index] == id)
        return index;
    }
    return graph.schedule.size();
  };
  for (const auto &barrier : graph.barriers) {
    const std::size_t before = schedule_index(barrier.before_pass);
    const std::size_t after = schedule_index(barrier.after_pass);
    if (before >= after || after >= graph.schedule.size() ||
        !queue_valid(barrier.source_queue) ||
        !queue_valid(barrier.destination_queue) ||
        !layout_valid(barrier.old_layout) ||
        !layout_valid(barrier.new_layout)) {
      return false;
    }
  }
  return recompute_graph_hash(graph) == graph.plan_hash;
}

[[nodiscard]] std::size_t derive_budget(std::uint64_t heap_bytes,
                                        std::size_t cap,
                                        std::uint32_t numerator,
                                        std::uint32_t denominator) noexcept {
  if (heap_bytes == 0 || numerator == 0 || denominator == 0 ||
      numerator > denominator) {
    return 0;
  }
  const std::uint64_t quotient = heap_bytes / denominator;
  const std::uint64_t remainder = heap_bytes % denominator;
  std::uint64_t derived{};
  if (!checked_multiply(quotient, static_cast<std::uint64_t>(numerator),
                        derived)) {
    derived = std::numeric_limits<std::uint64_t>::max();
  }
  const std::uint64_t remainder_part =
      (remainder * static_cast<std::uint64_t>(numerator)) / denominator;
  if (derived <= std::numeric_limits<std::uint64_t>::max() - remainder_part) {
    derived += remainder_part;
  }
  derived =
      std::min<std::uint64_t>(derived, std::numeric_limits<std::size_t>::max());
  std::size_t result = static_cast<std::size_t>(derived);
  if (cap != 0)
    result = std::min(result, cap);
  return result;
}

[[nodiscard]] BackendErrorV1 map_vk_error(VkResult value) noexcept {
  switch (value) {
  case VK_SUCCESS:
    return BackendErrorV1::None;
  case VK_TIMEOUT:
    return BackendErrorV1::DeadlineExceeded;
  case VK_ERROR_DEVICE_LOST:
    return BackendErrorV1::DeviceLost;
  case VK_ERROR_OUT_OF_HOST_MEMORY:
    return BackendErrorV1::HostAllocationFailed;
  case VK_ERROR_OUT_OF_DEVICE_MEMORY:
    return BackendErrorV1::VulkanAllocationFailed;
  default:
    return BackendErrorV1::SubmissionFailed;
  }
}

template <typename Handle>
[[nodiscard]] std::uintptr_t opaque_handle(Handle handle) noexcept {
  if constexpr (std::is_pointer_v<Handle>) {
    return reinterpret_cast<std::uintptr_t>(handle);
  } else {
    return static_cast<std::uintptr_t>(handle);
  }
}

struct PushConstantsV1 final {
  std::uint32_t width{};
  std::uint32_t height{};
  std::uint32_t record_count{};
  std::uint32_t reserved{};
  std::uint32_t packet_hash_low{};
  std::uint32_t packet_hash_high{};
  std::uint32_t graph_hash_low{};
  std::uint32_t graph_hash_high{};
};
static_assert(sizeof(PushConstantsV1) == 32);

[[nodiscard]] PushConstantsV1
push_constants(const core::ScenePacketV1 &packet,
               const core::ExecutableGraphV2 &graph) noexcept {
  return {packet.header().width,
          packet.header().height,
          packet.header().record_count,
          0,
          static_cast<std::uint32_t>(packet.header().packet_hash),
          static_cast<std::uint32_t>(packet.header().packet_hash >> 32U),
          static_cast<std::uint32_t>(graph.plan_hash),
          static_cast<std::uint32_t>(graph.plan_hash >> 32U)};
}

[[nodiscard]] bool record_covers_pixel(const core::ScenePacketRecordV1 &record,
                                       std::int32_t x,
                                       std::int32_t y) noexcept {
  if ((record.flags & core::SceneRecordVisibleV1) == 0)
    return false;
  const std::int64_t dx = static_cast<std::int64_t>(x) - record.x0;
  const std::int64_t dy = static_cast<std::int64_t>(y) - record.y0;
  const std::int64_t radius = std::max<std::uint32_t>(1, record.radius);
  switch (record.primitive) {
  case core::ScenePrimitiveV1::Line:
    return x >= std::min(record.x0, record.x1) &&
           x <= std::max(record.x0, record.x1) &&
           y >= std::min(record.y0, record.y1) &&
           y <= std::max(record.y0, record.y1);
  case core::ScenePrimitiveV1::Disc:
    // Mirror the shader's exact precondition. Widening only the CPU multiply
    // would hide a shader-domain parity defect.
    if (std::abs(dx) > radius || std::abs(dy) > radius)
      return false;
    return dx * dx + dy * dy <= radius * radius;
  case core::ScenePrimitiveV1::Diamond:
    return std::abs(dx) + std::abs(dy) <= radius;
  case core::ScenePrimitiveV1::PortalBorder: {
    const std::int64_t edge = std::max(std::abs(dx), std::abs(dy));
    return edge <= radius && edge >= std::max<std::int64_t>(0, radius - 2);
  }
  }
  return false;
}

[[nodiscard]] std::uint32_t
background_color(const PushConstantsV1 &push) noexcept {
  const std::uint32_t mixed = push.packet_hash_low ^ push.packet_hash_high ^
                              push.graph_hash_low ^ push.graph_hash_high;
  return UINT32_C(0xff000000) | (mixed & UINT32_C(0x000f0f0f));
}

[[nodiscard]] std::uint64_t cpu_image_hash(const core::ScenePacketV1 &packet,
                                           const core::ExecutableGraphV2 &graph,
                                           std::vector<std::uint32_t> &pixels) {
  const PushConstantsV1 push = push_constants(packet, graph);
  const std::size_t count = static_cast<std::size_t>(push.width) * push.height;
  pixels.assign(count, background_color(push));
  for (std::uint32_t y = 0; y < push.height; ++y) {
    for (std::uint32_t x = 0; x < push.width; ++x) {
      std::uint32_t color = background_color(push);
      for (const auto &record : packet.records()) {
        if (record_covers_pixel(record, static_cast<std::int32_t>(x),
                                static_cast<std::int32_t>(y))) {
          color = record.rgba;
        }
      }
      pixels[static_cast<std::size_t>(y) * push.width + x] = color;
    }
  }
  return hash_bytes(std::as_bytes(std::span(pixels)));
}

struct VulkanDispatchV1 final {
  void *library{};
  PFN_vkGetInstanceProcAddr get_instance_proc{};
  PFN_vkEnumerateInstanceVersion enumerate_instance_version{};
  PFN_vkCreateInstance create_instance{};
  PFN_vkDestroyInstance destroy_instance{};
  PFN_vkEnumeratePhysicalDevices enumerate_physical_devices{};
  PFN_vkGetPhysicalDeviceProperties2 get_physical_device_properties2{};
  PFN_vkGetPhysicalDeviceFeatures2 get_physical_device_features2{};
  PFN_vkGetPhysicalDeviceQueueFamilyProperties get_queue_family_properties{};
  PFN_vkGetPhysicalDeviceFormatProperties get_format_properties{};
  PFN_vkGetPhysicalDeviceMemoryProperties get_memory_properties{};
  PFN_vkCreateDevice create_device{};
  PFN_vkGetDeviceProcAddr get_device_proc{};
  PFN_vkDestroyDevice destroy_device{};
  PFN_vkGetDeviceQueue get_device_queue{};
  PFN_vkDeviceWaitIdle device_wait_idle{};
  PFN_vkCreateCommandPool create_command_pool{};
  PFN_vkDestroyCommandPool destroy_command_pool{};
  PFN_vkAllocateCommandBuffers allocate_command_buffers{};
  PFN_vkResetCommandBuffer reset_command_buffer{};
  PFN_vkBeginCommandBuffer begin_command_buffer{};
  PFN_vkEndCommandBuffer end_command_buffer{};
  PFN_vkCreateBuffer create_buffer{};
  PFN_vkDestroyBuffer destroy_buffer{};
  PFN_vkGetBufferMemoryRequirements get_buffer_requirements{};
  PFN_vkCreateImage create_image{};
  PFN_vkDestroyImage destroy_image{};
  PFN_vkGetImageMemoryRequirements get_image_requirements{};
  PFN_vkAllocateMemory allocate_memory{};
  PFN_vkFreeMemory free_memory{};
  PFN_vkBindBufferMemory bind_buffer_memory{};
  PFN_vkBindImageMemory bind_image_memory{};
  PFN_vkMapMemory map_memory{};
  PFN_vkUnmapMemory unmap_memory{};
  PFN_vkCreateImageView create_image_view{};
  PFN_vkDestroyImageView destroy_image_view{};
  PFN_vkCreateDescriptorSetLayout create_descriptor_set_layout{};
  PFN_vkDestroyDescriptorSetLayout destroy_descriptor_set_layout{};
  PFN_vkCreatePipelineLayout create_pipeline_layout{};
  PFN_vkDestroyPipelineLayout destroy_pipeline_layout{};
  PFN_vkCreateShaderModule create_shader_module{};
  PFN_vkDestroyShaderModule destroy_shader_module{};
  PFN_vkCreateComputePipelines create_compute_pipelines{};
  PFN_vkDestroyPipeline destroy_pipeline{};
  PFN_vkCreateDescriptorPool create_descriptor_pool{};
  PFN_vkDestroyDescriptorPool destroy_descriptor_pool{};
  PFN_vkAllocateDescriptorSets allocate_descriptor_sets{};
  PFN_vkUpdateDescriptorSets update_descriptor_sets{};
  PFN_vkCreateFence create_fence{};
  PFN_vkDestroyFence destroy_fence{};
  PFN_vkResetFences reset_fences{};
  PFN_vkWaitForFences wait_for_fences{};
  PFN_vkQueueSubmit queue_submit{};
  PFN_vkCmdPipelineBarrier cmd_pipeline_barrier{};
  PFN_vkCmdBindPipeline cmd_bind_pipeline{};
  PFN_vkCmdBindDescriptorSets cmd_bind_descriptor_sets{};
  PFN_vkCmdPushConstants cmd_push_constants{};
  PFN_vkCmdDispatch cmd_dispatch{};
  PFN_vkCmdCopyImageToBuffer cmd_copy_image_to_buffer{};

  template <typename Function>
  [[nodiscard]] bool load_global(Function &target, const char *name) noexcept {
    target =
        reinterpret_cast<Function>(get_instance_proc(VK_NULL_HANDLE, name));
    return target != nullptr;
  }

  template <typename Function>
  [[nodiscard]] bool load_instance(Function &target, VkInstance instance,
                                   const char *name) noexcept {
    target = reinterpret_cast<Function>(get_instance_proc(instance, name));
    return target != nullptr;
  }

  template <typename Function>
  [[nodiscard]] bool load_device(Function &target, VkDevice device,
                                 const char *name) noexcept {
    target = reinterpret_cast<Function>(get_device_proc(device, name));
    return target != nullptr;
  }

  [[nodiscard]] bool open() noexcept {
    library = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    if (library == nullptr)
      return false;
    get_instance_proc = reinterpret_cast<PFN_vkGetInstanceProcAddr>(
        dlsym(library, "vkGetInstanceProcAddr"));
    return get_instance_proc != nullptr &&
           load_global(enumerate_instance_version,
                       "vkEnumerateInstanceVersion") &&
           load_global(create_instance, "vkCreateInstance");
  }

  [[nodiscard]] bool load_instance_functions(VkInstance instance) noexcept {
    return load_instance(destroy_instance, instance, "vkDestroyInstance") &&
           load_instance(enumerate_physical_devices, instance,
                         "vkEnumeratePhysicalDevices") &&
           load_instance(get_physical_device_properties2, instance,
                         "vkGetPhysicalDeviceProperties2") &&
           load_instance(get_physical_device_features2, instance,
                         "vkGetPhysicalDeviceFeatures2") &&
           load_instance(get_queue_family_properties, instance,
                         "vkGetPhysicalDeviceQueueFamilyProperties") &&
           load_instance(get_format_properties, instance,
                         "vkGetPhysicalDeviceFormatProperties") &&
           load_instance(get_memory_properties, instance,
                         "vkGetPhysicalDeviceMemoryProperties") &&
           load_instance(create_device, instance, "vkCreateDevice") &&
           load_instance(get_device_proc, instance, "vkGetDeviceProcAddr");
  }

  [[nodiscard]] bool load_device_functions(VkDevice device) noexcept {
#define LW_LOAD_DEVICE(member, name) load_device(member, device, name)
    return LW_LOAD_DEVICE(destroy_device, "vkDestroyDevice") &&
           LW_LOAD_DEVICE(get_device_queue, "vkGetDeviceQueue") &&
           LW_LOAD_DEVICE(device_wait_idle, "vkDeviceWaitIdle") &&
           LW_LOAD_DEVICE(create_command_pool, "vkCreateCommandPool") &&
           LW_LOAD_DEVICE(destroy_command_pool, "vkDestroyCommandPool") &&
           LW_LOAD_DEVICE(allocate_command_buffers,
                          "vkAllocateCommandBuffers") &&
           LW_LOAD_DEVICE(reset_command_buffer, "vkResetCommandBuffer") &&
           LW_LOAD_DEVICE(begin_command_buffer, "vkBeginCommandBuffer") &&
           LW_LOAD_DEVICE(end_command_buffer, "vkEndCommandBuffer") &&
           LW_LOAD_DEVICE(create_buffer, "vkCreateBuffer") &&
           LW_LOAD_DEVICE(destroy_buffer, "vkDestroyBuffer") &&
           LW_LOAD_DEVICE(get_buffer_requirements,
                          "vkGetBufferMemoryRequirements") &&
           LW_LOAD_DEVICE(create_image, "vkCreateImage") &&
           LW_LOAD_DEVICE(destroy_image, "vkDestroyImage") &&
           LW_LOAD_DEVICE(get_image_requirements,
                          "vkGetImageMemoryRequirements") &&
           LW_LOAD_DEVICE(allocate_memory, "vkAllocateMemory") &&
           LW_LOAD_DEVICE(free_memory, "vkFreeMemory") &&
           LW_LOAD_DEVICE(bind_buffer_memory, "vkBindBufferMemory") &&
           LW_LOAD_DEVICE(bind_image_memory, "vkBindImageMemory") &&
           LW_LOAD_DEVICE(map_memory, "vkMapMemory") &&
           LW_LOAD_DEVICE(unmap_memory, "vkUnmapMemory") &&
           LW_LOAD_DEVICE(create_image_view, "vkCreateImageView") &&
           LW_LOAD_DEVICE(destroy_image_view, "vkDestroyImageView") &&
           LW_LOAD_DEVICE(create_descriptor_set_layout,
                          "vkCreateDescriptorSetLayout") &&
           LW_LOAD_DEVICE(destroy_descriptor_set_layout,
                          "vkDestroyDescriptorSetLayout") &&
           LW_LOAD_DEVICE(create_pipeline_layout, "vkCreatePipelineLayout") &&
           LW_LOAD_DEVICE(destroy_pipeline_layout, "vkDestroyPipelineLayout") &&
           LW_LOAD_DEVICE(create_shader_module, "vkCreateShaderModule") &&
           LW_LOAD_DEVICE(destroy_shader_module, "vkDestroyShaderModule") &&
           LW_LOAD_DEVICE(create_compute_pipelines,
                          "vkCreateComputePipelines") &&
           LW_LOAD_DEVICE(destroy_pipeline, "vkDestroyPipeline") &&
           LW_LOAD_DEVICE(create_descriptor_pool, "vkCreateDescriptorPool") &&
           LW_LOAD_DEVICE(destroy_descriptor_pool, "vkDestroyDescriptorPool") &&
           LW_LOAD_DEVICE(allocate_descriptor_sets,
                          "vkAllocateDescriptorSets") &&
           LW_LOAD_DEVICE(update_descriptor_sets, "vkUpdateDescriptorSets") &&
           LW_LOAD_DEVICE(create_fence, "vkCreateFence") &&
           LW_LOAD_DEVICE(destroy_fence, "vkDestroyFence") &&
           LW_LOAD_DEVICE(reset_fences, "vkResetFences") &&
           LW_LOAD_DEVICE(wait_for_fences, "vkWaitForFences") &&
           LW_LOAD_DEVICE(queue_submit, "vkQueueSubmit") &&
           LW_LOAD_DEVICE(cmd_pipeline_barrier, "vkCmdPipelineBarrier") &&
           LW_LOAD_DEVICE(cmd_bind_pipeline, "vkCmdBindPipeline") &&
           LW_LOAD_DEVICE(cmd_bind_descriptor_sets,
                          "vkCmdBindDescriptorSets") &&
           LW_LOAD_DEVICE(cmd_push_constants, "vkCmdPushConstants") &&
           LW_LOAD_DEVICE(cmd_dispatch, "vkCmdDispatch") &&
           LW_LOAD_DEVICE(cmd_copy_image_to_buffer, "vkCmdCopyImageToBuffer");
#undef LW_LOAD_DEVICE
  }

  void close() noexcept {
    if (library != nullptr)
      dlclose(library);
    *this = {};
  }
};

struct BufferV1 final {
  VkBuffer handle{VK_NULL_HANDLE};
  VkDeviceMemory memory{VK_NULL_HANDLE};
  VkDeviceSize logical_size{};
  VkDeviceSize allocation_size{};
  void *mapped{};
  platform::lpal::MemoryDomainV1 domain{platform::lpal::MemoryDomainV1::Host};
};

struct ImageV1 final {
  VkImage handle{VK_NULL_HANDLE};
  VkImageView view{VK_NULL_HANDLE};
  VkDeviceMemory memory{VK_NULL_HANDLE};
  VkDeviceSize allocation_size{};
  bool initialized{};
};

struct FrameContextV1 final {
  BufferV1 input{};
  ImageV1 output{};
  VkDescriptorSet descriptor{VK_NULL_HANDLE};
  VkCommandBuffer command{VK_NULL_HANDLE};
  VkFence fence{VK_NULL_HANDLE};
};

} // namespace

ShaderIdentityContractV1 expected_shader_identity_contract_v1() {
  return {
      .schema_version = 1,
      .source_sha256 =
          "1d957d071fffb8482e2f6050674dc2c0cc78c2d6997af4ca2a708d63af5d92e0",
      .spirv_sha256 =
          "460ff58c12080d2dc33527a8b02cd2c1c22983e6d3c87ef0497972ff5e906e23",
      .compiler_id = "shaderc v2023.8 unknown hash, 2025-04-29",
      .validator_id =
          "SPIRV-Tools v2026.2 unknown hash, 2026-04-29T17:02:58+00:00",
      .target_env = "vulkan1.3",
      .entry_point = "main",
      .workgroup_x = 8,
      .workgroup_y = 8,
      .workgroup_z = 1};
}

BackendErrorV1
validate_shader_identity_v1(std::span<const std::uint32_t> shader_words,
                            const ShaderIdentityContractV1 &identity) noexcept {
  if (shader_words.size() < 5 || shader_words.front() != 0x07230203U ||
      shader_words.size_bytes() % sizeof(std::uint32_t) != 0) {
    return BackendErrorV1::InvalidShader;
  }
  if (identity.schema_version != 1 ||
      identity.source_sha256 !=
          "1d957d071fffb8482e2f6050674dc2c0cc78c2d6997af4ca2a708d63af5d92e0" ||
      identity.spirv_sha256 !=
          "460ff58c12080d2dc33527a8b02cd2c1c22983e6d3c87ef0497972ff5e906e23" ||
      identity.compiler_id != "shaderc v2023.8 unknown hash, 2025-04-29" ||
      identity.validator_id !=
          "SPIRV-Tools v2026.2 unknown hash, 2026-04-29T17:02:58+00:00" ||
      identity.target_env != "vulkan1.3" || identity.entry_point != "main" ||
      identity.workgroup_x != 8 || identity.workgroup_y != 8 ||
      identity.workgroup_z != 1) {
    return BackendErrorV1::ShaderProvenanceMismatch;
  }
  std::array<std::uint8_t, 32> expected{};
  if (!parse_sha256(identity.spirv_sha256, expected))
    return BackendErrorV1::ShaderProvenanceMismatch;
  if (sha256(std::as_bytes(shader_words)) != expected)
    return BackendErrorV1::ShaderIdentityMismatch;
  return BackendErrorV1::None;
}

WorkloadValidationV1
validate_workload_v1(const core::ScenePacketV1 &packet,
                     const core::ExecutableGraphV2 &graph) noexcept {
  WorkloadValidationV1 result{};
  result.recomputed_packet_hash = recompute_packet_hash(packet);
  result.recomputed_graph_hash = recompute_graph_hash(graph);
  if (!packet_structure_valid(packet)) {
    result.error = BackendErrorV1::InvalidPacket;
  } else if (!graph_structure_valid(graph)) {
    result.error = BackendErrorV1::InvalidGraph;
  }
  return result;
}

bool procedural_record_covers_pixel_v1(const core::ScenePacketRecordV1 &record,
                                       std::int32_t x,
                                       std::int32_t y) noexcept {
  return record_covers_pixel(record, x, y);
}

struct ScenePacketBackendV1::Impl final {
  explicit Impl(BackendConfigV1 requested) noexcept
      : config(std::move(requested)),
        device(config.device_generation,
               platform::lpal::DeviceStateV1::CpuSafe) {}

  ~Impl() { destroy(); }

  void set_error(BackendErrorV1 value) noexcept {
    if (error == BackendErrorV1::None)
      error = value;
  }

  [[nodiscard]] bool configuration_valid() const noexcept {
    const auto &budget = config.budget;
    return config.wait_timeout_ns != 0 && config.device_generation != 0 &&
           budget.device_fraction_numerator != 0 &&
           budget.device_fraction_denominator != 0 &&
           budget.device_fraction_numerator <=
               budget.device_fraction_denominator &&
           budget.host_fraction_numerator != 0 &&
           budget.host_fraction_denominator != 0 &&
           budget.host_fraction_numerator <= budget.host_fraction_denominator;
  }

  void initialize(std::span<const std::uint32_t> shader_words,
                  const ShaderIdentityContractV1 &shader_identity,
                  const core::ScenePacketV1 &packet,
                  const core::ExecutableGraphV2 &graph) noexcept {
    const auto total_started = Clock::now();
    try {
      if (!configuration_valid()) {
        set_error(BackendErrorV1::InvalidConfiguration);
        return;
      }
      const WorkloadValidationV1 validation =
          validate_workload_v1(packet, graph);
      if (!validation.ok()) {
        set_error(validation.error);
        return;
      }
      const BackendErrorV1 identity_error =
          validate_shader_identity_v1(shader_words, shader_identity);
      if (identity_error != BackendErrorV1::None) {
        set_error(identity_error);
        return;
      }
      receipt.shader_identity = shader_identity;
      receipt.shader_identity_verified = true;
      receipt.capability = {};
      receipt.capability.backend = platform::lpal::BackendV1::Vulkan;
      receipt.capability.available = false;
      receipt.capability.loader_attempted = true;
      receipt.capability.device_generation = config.device_generation;
      receipt.capability.shader_module_hash =
          hash_bytes(std::as_bytes(shader_words));
      receipt.width = packet.header().width;
      receipt.height = packet.header().height;
      receipt.record_capacity = core::kMaximumScenePacketRecordsV1;

      const auto loader_started = Clock::now();
      ++receipt.runtime.loader_attempts;
      if (!vk.open()) {
        set_error(BackendErrorV1::LoaderUnavailable);
        return;
      }
      receipt.timings.loader_ns = elapsed_ns(loader_started);

      std::uint32_t loader_version{};
      if (vk.enumerate_instance_version(&loader_version) != VK_SUCCESS) {
        set_error(BackendErrorV1::LoaderUnavailable);
        return;
      }
      receipt.capability.loader_api_version = loader_version;
      if (loader_version < VK_API_VERSION_1_3) {
        set_error(BackendErrorV1::UnsupportedLoader);
        return;
      }

      const auto device_started = Clock::now();
      const VkApplicationInfo application{VK_STRUCTURE_TYPE_APPLICATION_INFO,
                                          nullptr,
                                          "Latticewake Vulkan LPAL v1",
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
          0,
          nullptr};
      VkResult status = vk.create_instance(&instance_info, nullptr, &instance);
      if (status != VK_SUCCESS) {
        set_error(map_vk_error(status));
        return;
      }
      ++receipt.runtime.instances_created;
      ++receipt.api_allocation_calls;
      if (!vk.load_instance_functions(instance)) {
        set_error(BackendErrorV1::LoaderUnavailable);
        return;
      }
      if (!select_physical_device())
        return;
      if (!create_logical_device())
        return;
      receipt.timings.instance_device_ns = elapsed_ns(device_started);

      const auto pipeline_started = Clock::now();
      if (!create_pipeline(shader_words))
        return;
      receipt.timings.pipeline_ns = elapsed_ns(pipeline_started);

      const auto resources_started = Clock::now();
      if (!create_persistent_resources(packet))
        return;
      receipt.timings.resource_warmup_ns = elapsed_ns(resources_started);

      if (device.mark_ready(config.device_generation) !=
          platform::lpal::DeviceTransitionErrorV1::None) {
        set_error(BackendErrorV1::DeviceUnavailable);
        return;
      }
      if (!verify_warmup(packet, graph))
        return;
      memory.seal_warmup();
      receipt.memory = memory.receipt();
      receipt.capability.available = true;
      receipt.persistent_resources = true;
      receipt.warmup_sealed = true;
      receipt.exact_warmup_parity = true;
      receipt.steady_state_readback_disabled = true;
      if (!platform::lpal::validate_capability_receipt_v1(receipt.capability)
               .ok()) {
        receipt.capability.available = false;
        set_error(BackendErrorV1::UnsupportedDevice);
        return;
      }
    } catch (const std::bad_alloc &) {
      set_error(BackendErrorV1::HostAllocationFailed);
    } catch (...) {
      set_error(BackendErrorV1::SubmissionFailed);
    }
    receipt.timings.total_initialization_ns = elapsed_ns(total_started);
  }

  [[nodiscard]] bool select_physical_device() {
    std::uint32_t count{};
    VkResult status = vk.enumerate_physical_devices(instance, &count, nullptr);
    if (status != VK_SUCCESS || count == 0) {
      set_error(BackendErrorV1::DeviceUnavailable);
      return false;
    }
    std::vector<VkPhysicalDevice> devices(count);
    status = vk.enumerate_physical_devices(instance, &count, devices.data());
    if (status != VK_SUCCESS) {
      set_error(map_vk_error(status));
      return false;
    }
    int best_score = -1;
    VkPhysicalDeviceProperties2 best_properties{};
    VkPhysicalDeviceIDProperties best_id{};
    VkPhysicalDeviceDriverProperties best_driver{};
    VkPhysicalDeviceFeatures2 best_features{};
    VkPhysicalDeviceVulkan12Features best_12{};
    VkPhysicalDeviceVulkan13Features best_13{};
    for (VkPhysicalDevice candidate : devices) {
      VkPhysicalDeviceIDProperties id{};
      id.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES;
      VkPhysicalDeviceDriverProperties driver{};
      driver.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES;
      id.pNext = &driver;
      VkPhysicalDeviceProperties2 properties{};
      properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
      properties.pNext = &id;
      vk.get_physical_device_properties2(candidate, &properties);
      if (properties.properties.apiVersion < VK_API_VERSION_1_3 ||
          (!config.required_device_name.empty() &&
           std::string_view(properties.properties.deviceName)
                   .find(config.required_device_name) ==
               std::string_view::npos)) {
        continue;
      }

      VkFormatProperties rgba{};
      VkFormatProperties r32{};
      vk.get_format_properties(candidate, kOutputFormat, &rgba);
      vk.get_format_properties(candidate, VK_FORMAT_R32_UINT, &r32);
      if ((rgba.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT) ==
              0 ||
          (r32.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT) ==
              0) {
        continue;
      }
      std::uint32_t family_count{};
      vk.get_queue_family_properties(candidate, &family_count, nullptr);
      std::vector<VkQueueFamilyProperties> families(family_count);
      vk.get_queue_family_properties(candidate, &family_count, families.data());
      std::uint32_t family = UINT32_MAX;
      for (std::uint32_t index = 0; index < family_count; ++index) {
        if ((families[index].queueFlags & VK_QUEUE_COMPUTE_BIT) != 0 &&
            families[index].queueCount != 0) {
          family = index;
          break;
        }
      }
      if (family == UINT32_MAX)
        continue;

      VkPhysicalDeviceVulkan13Features features13{};
      features13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
      VkPhysicalDeviceVulkan12Features features12{};
      features12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
      features12.pNext = &features13;
      VkPhysicalDeviceFeatures2 features{};
      features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
      features.pNext = &features12;
      vk.get_physical_device_features2(candidate, &features);

      const int score =
          properties.properties.deviceType ==
                  VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU
              ? 3
          : properties.properties.deviceType ==
                  VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU
              ? 2
          : properties.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU ? 0
                                                                            : 1;
      if (score <= best_score)
        continue;
      best_score = score;
      physical = candidate;
      queue_family = family;
      best_properties = properties;
      best_id = id;
      best_driver = driver;
      best_features = features;
      best_12 = features12;
      best_13 = features13;
    }
    if (physical == VK_NULL_HANDLE) {
      set_error(config.required_device_name.empty()
                    ? BackendErrorV1::UnsupportedDevice
                    : BackendErrorV1::DeviceUnavailable);
      return false;
    }

    // pNext fields in the copied query structures point at loop locals and are
    // deliberately ignored below; all scalar/array payloads were copied.
    const auto &properties = best_properties.properties;
    if (receipt.width > properties.limits.maxImageDimension2D ||
        receipt.height > properties.limits.maxImageDimension2D ||
        core::kMaximumScenePacketRecordsV1 * sizeof(core::ScenePacketRecordV1) >
            properties.limits.maxStorageBufferRange) {
      set_error(BackendErrorV1::UnsupportedDevice);
      return false;
    }
    receipt.capability.device_api_version = properties.apiVersion;
    receipt.capability.vendor_id = properties.vendorID;
    receipt.capability.device_id = properties.deviceID;
    receipt.capability.driver_version = properties.driverVersion;
    receipt.capability.queue_family = queue_family;
    receipt.capability.dynamic_rendering = best_13.dynamicRendering == VK_TRUE;
    receipt.capability.synchronization2 = best_13.synchronization2 == VK_TRUE;
    receipt.capability.timeline_semaphore =
        best_12.timelineSemaphore == VK_TRUE;
    receipt.capability.storage_image_rgba8 = true;
    receipt.capability.storage_image_r32_uint = true;
    receipt.capability.robust_buffer_access =
        best_features.features.robustBufferAccess == VK_TRUE;
    enable_robust_buffer_access = receipt.capability.robust_buffer_access;
    std::copy_n(best_id.deviceUUID, VK_UUID_SIZE,
                receipt.capability.device_uuid.begin());
    receipt.capability.device_name = properties.deviceName;
    receipt.capability.driver_name = best_driver.driverName;
    receipt.capability.driver_info = best_driver.driverInfo;

    vk.get_memory_properties(physical, &memory_properties);
    std::array<bool, VK_MAX_MEMORY_HEAPS> host_heap{};
    for (std::uint32_t type = 0; type < memory_properties.memoryTypeCount;
         ++type) {
      if ((memory_properties.memoryTypes[type].propertyFlags &
           VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) != 0) {
        host_heap[memory_properties.memoryTypes[type].heapIndex] = true;
      }
    }
    std::uint64_t device_heap_bytes{};
    std::uint64_t host_heap_bytes{};
    for (std::uint32_t heap = 0; heap < memory_properties.memoryHeapCount;
         ++heap) {
      const std::uint64_t size = memory_properties.memoryHeaps[heap].size;
      if ((memory_properties.memoryHeaps[heap].flags &
           VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0) {
        device_heap_bytes =
            std::min<std::uint64_t>(std::numeric_limits<std::uint64_t>::max() -
                                        device_heap_bytes,
                                    size) +
            device_heap_bytes;
      }
      if (host_heap[heap]) {
        host_heap_bytes =
            std::min<std::uint64_t>(std::numeric_limits<std::uint64_t>::max() -
                                        host_heap_bytes,
                                    size) +
            host_heap_bytes;
      }
    }
    const std::size_t device_budget =
        derive_budget(device_heap_bytes, config.budget.device_cap_bytes,
                      config.budget.device_fraction_numerator,
                      config.budget.device_fraction_denominator);
    const std::size_t host_budget =
        derive_budget(host_heap_bytes, config.budget.host_cap_bytes,
                      config.budget.host_fraction_numerator,
                      config.budget.host_fraction_denominator);
    if (device_budget == 0 || host_budget == 0) {
      set_error(BackendErrorV1::ResourceBudgetExceeded);
      return false;
    }
    memory = platform::lpal::MemoryLedgerV1({device_budget, host_budget});
    receipt.capability.device_local_budget_bytes = device_budget;
    receipt.capability.host_visible_budget_bytes = host_budget;
    return true;
  }

  [[nodiscard]] bool create_logical_device() noexcept {
    const float priority = 1.0F;
    const VkDeviceQueueCreateInfo queue_info{
        VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        nullptr,
        0,
        queue_family,
        1,
        &priority};
    VkPhysicalDeviceFeatures enabled{};
    enabled.robustBufferAccess =
        enable_robust_buffer_access ? VK_TRUE : VK_FALSE;
    const VkDeviceCreateInfo info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
                                  nullptr,
                                  0,
                                  1,
                                  &queue_info,
                                  0,
                                  nullptr,
                                  0,
                                  nullptr,
                                  &enabled};
    const VkResult status =
        vk.create_device(physical, &info, nullptr, &logical);
    if (status != VK_SUCCESS) {
      set_error(map_vk_error(status));
      return false;
    }
    ++receipt.runtime.devices_created;
    ++receipt.api_allocation_calls;
    if (!vk.load_device_functions(logical)) {
      set_error(BackendErrorV1::LoaderUnavailable);
      return false;
    }
    vk.get_device_queue(logical, queue_family, 0, &queue);
    if (queue == VK_NULL_HANDLE) {
      set_error(BackendErrorV1::DeviceUnavailable);
      return false;
    }
    return true;
  }

  [[nodiscard]] bool
  create_pipeline(std::span<const std::uint32_t> shader_words) noexcept {
    const std::array bindings{
        VkDescriptorSetLayoutBinding{0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1,
                                     VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        VkDescriptorSetLayoutBinding{1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1,
                                     VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
    };
    const VkDescriptorSetLayoutCreateInfo descriptor_info{
        VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0,
        static_cast<std::uint32_t>(bindings.size()), bindings.data()};
    VkResult status = vk.create_descriptor_set_layout(
        logical, &descriptor_info, nullptr, &descriptor_layout);
    if (status != VK_SUCCESS) {
      set_error(map_vk_error(status));
      return false;
    }
    ++receipt.api_allocation_calls;
    const VkPushConstantRange push_range{VK_SHADER_STAGE_COMPUTE_BIT, 0,
                                         sizeof(PushConstantsV1)};
    const VkPipelineLayoutCreateInfo layout_info{
        VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        nullptr,
        0,
        1,
        &descriptor_layout,
        1,
        &push_range};
    status = vk.create_pipeline_layout(logical, &layout_info, nullptr,
                                       &pipeline_layout);
    if (status != VK_SUCCESS) {
      set_error(map_vk_error(status));
      return false;
    }
    ++receipt.api_allocation_calls;
    const VkShaderModuleCreateInfo module_info{
        VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0,
        shader_words.size_bytes(), shader_words.data()};
    VkShaderModule module{VK_NULL_HANDLE};
    status = vk.create_shader_module(logical, &module_info, nullptr, &module);
    if (status != VK_SUCCESS) {
      set_error(BackendErrorV1::InvalidShader);
      return false;
    }
    ++receipt.api_allocation_calls;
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
    status = vk.create_compute_pipelines(logical, VK_NULL_HANDLE, 1,
                                         &pipeline_info, nullptr, &pipeline);
    vk.destroy_shader_module(logical, module, nullptr);
    if (status != VK_SUCCESS) {
      set_error(BackendErrorV1::InvalidShader);
      return false;
    }
    ++receipt.api_allocation_calls;
    return true;
  }

  [[nodiscard]] std::uint32_t
  find_memory_type(std::uint32_t bits,
                   VkMemoryPropertyFlags required) const noexcept {
    for (std::uint32_t index = 0; index < memory_properties.memoryTypeCount;
         ++index) {
      if ((bits & (1U << index)) != 0 &&
          (memory_properties.memoryTypes[index].propertyFlags & required) ==
              required) {
        return index;
      }
    }
    return UINT32_MAX;
  }

  [[nodiscard]] bool reserve_allocation(platform::lpal::MemoryDomainV1 domain,
                                        VkDeviceSize bytes) noexcept {
    if (bytes > std::numeric_limits<std::size_t>::max() ||
        memory.reserve(domain, static_cast<std::size_t>(bytes)) !=
            platform::lpal::MemoryErrorV1::None) {
      set_error(BackendErrorV1::ResourceBudgetExceeded);
      return false;
    }
    return true;
  }

  [[nodiscard]] bool
  create_buffer_resource(VkDeviceSize size, VkBufferUsageFlags usage,
                         VkMemoryPropertyFlags properties,
                         platform::lpal::MemoryDomainV1 domain, bool map,
                         BufferV1 &output) noexcept {
    const VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                                  nullptr,
                                  0,
                                  size,
                                  usage,
                                  VK_SHARING_MODE_EXCLUSIVE,
                                  0,
                                  nullptr};
    VkResult status = vk.create_buffer(logical, &info, nullptr, &output.handle);
    if (status != VK_SUCCESS) {
      set_error(map_vk_error(status));
      return false;
    }
    ++receipt.api_allocation_calls;
    VkMemoryRequirements requirements{};
    vk.get_buffer_requirements(logical, output.handle, &requirements);
    const std::uint32_t type =
        find_memory_type(requirements.memoryTypeBits, properties);
    if (type == UINT32_MAX) {
      set_error(BackendErrorV1::UnsupportedDevice);
      return false;
    }
    if (!reserve_allocation(domain, requirements.size))
      return false;
    const VkMemoryAllocateInfo allocation{
        VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, requirements.size,
        type};
    status = vk.allocate_memory(logical, &allocation, nullptr, &output.memory);
    if (status != VK_SUCCESS) {
      (void)memory.release(domain, static_cast<std::size_t>(requirements.size));
      set_error(map_vk_error(status));
      return false;
    }
    ++receipt.runtime.live_allocations;
    ++receipt.api_allocation_calls;
    output.logical_size = size;
    output.allocation_size = requirements.size;
    output.domain = domain;
    status = vk.bind_buffer_memory(logical, output.handle, output.memory, 0);
    if (status != VK_SUCCESS) {
      set_error(map_vk_error(status));
      return false;
    }
    if (map) {
      status =
          vk.map_memory(logical, output.memory, 0, size, 0, &output.mapped);
      if (status != VK_SUCCESS) {
        set_error(map_vk_error(status));
        return false;
      }
    }
    return true;
  }

  [[nodiscard]] bool create_image_resource(ImageV1 &output) noexcept {
    const VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                                 nullptr,
                                 0,
                                 VK_IMAGE_TYPE_2D,
                                 kOutputFormat,
                                 VkExtent3D{receipt.width, receipt.height, 1},
                                 1,
                                 1,
                                 VK_SAMPLE_COUNT_1_BIT,
                                 VK_IMAGE_TILING_OPTIMAL,
                                 VK_IMAGE_USAGE_STORAGE_BIT |
                                     VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                                 VK_SHARING_MODE_EXCLUSIVE,
                                 0,
                                 nullptr,
                                 VK_IMAGE_LAYOUT_UNDEFINED};
    VkResult status = vk.create_image(logical, &info, nullptr, &output.handle);
    if (status != VK_SUCCESS) {
      set_error(map_vk_error(status));
      return false;
    }
    ++receipt.api_allocation_calls;
    VkMemoryRequirements requirements{};
    vk.get_image_requirements(logical, output.handle, &requirements);
    const std::uint32_t type = find_memory_type(
        requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (type == UINT32_MAX) {
      set_error(BackendErrorV1::UnsupportedDevice);
      return false;
    }
    if (!reserve_allocation(platform::lpal::MemoryDomainV1::Device,
                            requirements.size)) {
      return false;
    }
    const VkMemoryAllocateInfo allocation{
        VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, requirements.size,
        type};
    status = vk.allocate_memory(logical, &allocation, nullptr, &output.memory);
    if (status != VK_SUCCESS) {
      (void)memory.release(platform::lpal::MemoryDomainV1::Device,
                           static_cast<std::size_t>(requirements.size));
      set_error(map_vk_error(status));
      return false;
    }
    ++receipt.runtime.live_allocations;
    ++receipt.api_allocation_calls;
    output.allocation_size = requirements.size;
    status = vk.bind_image_memory(logical, output.handle, output.memory, 0);
    if (status != VK_SUCCESS) {
      set_error(map_vk_error(status));
      return false;
    }
    const VkImageViewCreateInfo view_info{
        VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        nullptr,
        0,
        output.handle,
        VK_IMAGE_VIEW_TYPE_2D,
        kOutputFormat,
        {},
        {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    status = vk.create_image_view(logical, &view_info, nullptr, &output.view);
    if (status != VK_SUCCESS) {
      set_error(map_vk_error(status));
      return false;
    }
    ++receipt.api_allocation_calls;
    return true;
  }

  [[nodiscard]] bool
  create_persistent_resources(const core::ScenePacketV1 &) noexcept {
    std::size_t image_bytes{};
    if (!checked_multiply(static_cast<std::size_t>(receipt.width),
                          static_cast<std::size_t>(receipt.height),
                          image_bytes) ||
        !checked_multiply(image_bytes, sizeof(std::uint32_t), image_bytes)) {
      set_error(BackendErrorV1::ResourceBudgetExceeded);
      return false;
    }
    readback_bytes = image_bytes;
    input_bytes =
        core::kMaximumScenePacketRecordsV1 * sizeof(core::ScenePacketRecordV1);
    const VkMemoryPropertyFlags host_memory =
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    for (FrameContextV1 &frame : frames) {
      if (!create_buffer_resource(
              input_bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, host_memory,
              platform::lpal::MemoryDomainV1::Host, true, frame.input) ||
          !create_image_resource(frame.output)) {
        return false;
      }
    }
    if (!create_buffer_resource(
            readback_bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, host_memory,
            platform::lpal::MemoryDomainV1::Host, true, readback)) {
      return false;
    }

    const VkCommandPoolCreateInfo pool_info{
        VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr,
        VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, queue_family};
    VkResult status =
        vk.create_command_pool(logical, &pool_info, nullptr, &command_pool);
    if (status != VK_SUCCESS) {
      set_error(map_vk_error(status));
      return false;
    }
    ++receipt.api_allocation_calls;
    std::array<VkCommandBuffer, kFrameRingSizeV1> commands{};
    const VkCommandBufferAllocateInfo command_info{
        VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, command_pool,
        VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        static_cast<std::uint32_t>(commands.size())};
    status =
        vk.allocate_command_buffers(logical, &command_info, commands.data());
    if (status != VK_SUCCESS) {
      set_error(map_vk_error(status));
      return false;
    }
    ++receipt.api_allocation_calls;

    const std::array pool_sizes{
        VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                             static_cast<std::uint32_t>(kFrameRingSizeV1)},
        VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
                             static_cast<std::uint32_t>(kFrameRingSizeV1)},
    };
    const VkDescriptorPoolCreateInfo descriptor_pool_info{
        VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        nullptr,
        0,
        static_cast<std::uint32_t>(kFrameRingSizeV1),
        static_cast<std::uint32_t>(pool_sizes.size()),
        pool_sizes.data()};
    status = vk.create_descriptor_pool(logical, &descriptor_pool_info, nullptr,
                                       &descriptor_pool);
    if (status != VK_SUCCESS) {
      set_error(map_vk_error(status));
      return false;
    }
    ++receipt.api_allocation_calls;
    std::array<VkDescriptorSetLayout, kFrameRingSizeV1> layouts{};
    layouts.fill(descriptor_layout);
    std::array<VkDescriptorSet, kFrameRingSizeV1> sets{};
    const VkDescriptorSetAllocateInfo set_info{
        VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr,
        descriptor_pool, static_cast<std::uint32_t>(sets.size()),
        layouts.data()};
    status = vk.allocate_descriptor_sets(logical, &set_info, sets.data());
    if (status != VK_SUCCESS) {
      set_error(map_vk_error(status));
      return false;
    }
    ++receipt.api_allocation_calls;
    for (std::size_t index = 0; index < frames.size(); ++index) {
      frames[index].command = commands[index];
      frames[index].descriptor = sets[index];
      const VkDescriptorBufferInfo buffer_info{frames[index].input.handle, 0,
                                               input_bytes};
      const VkDescriptorImageInfo image_info{
          VK_NULL_HANDLE, frames[index].output.view, VK_IMAGE_LAYOUT_GENERAL};
      const std::array writes{
          VkWriteDescriptorSet{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr,
                               frames[index].descriptor, 0, 0, 1,
                               VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr,
                               &buffer_info, nullptr},
          VkWriteDescriptorSet{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr,
                               frames[index].descriptor, 1, 0, 1,
                               VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &image_info,
                               nullptr, nullptr},
      };
      vk.update_descriptor_sets(logical,
                                static_cast<std::uint32_t>(writes.size()),
                                writes.data(), 0, nullptr);
      const VkFenceCreateInfo fence_info{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
                                         nullptr, VK_FENCE_CREATE_SIGNALED_BIT};
      status =
          vk.create_fence(logical, &fence_info, nullptr, &frames[index].fence);
      if (status != VK_SUCCESS) {
        set_error(map_vk_error(status));
        return false;
      }
      ++receipt.api_allocation_calls;
    }
    receipt.memory = memory.receipt();
    return true;
  }

  [[nodiscard]] BackendErrorV1
  record_commands(FrameContextV1 &frame, const core::ScenePacketV1 &packet,
                  const core::ExecutableGraphV2 &graph,
                  bool verification_copy) noexcept {
    VkResult status = vk.reset_command_buffer(frame.command, 0);
    if (status != VK_SUCCESS)
      return map_vk_error(status);
    const VkCommandBufferBeginInfo begin{
        VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr,
        VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
    status = vk.begin_command_buffer(frame.command, &begin);
    if (status != VK_SUCCESS)
      return map_vk_error(status);
    const VkImageMemoryBarrier to_general{
        VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        nullptr,
        frame.output.initialized
            ? VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT
            : 0U,
        VK_ACCESS_SHADER_WRITE_BIT,
        frame.output.initialized ? VK_IMAGE_LAYOUT_GENERAL
                                 : VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_GENERAL,
        VK_QUEUE_FAMILY_IGNORED,
        VK_QUEUE_FAMILY_IGNORED,
        frame.output.handle,
        {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    vk.cmd_pipeline_barrier(frame.command,
                            frame.output.initialized
                                ? VK_PIPELINE_STAGE_ALL_COMMANDS_BIT
                                : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr,
                            0, nullptr, 1, &to_general);
    vk.cmd_bind_pipeline(frame.command, VK_PIPELINE_BIND_POINT_COMPUTE,
                         pipeline);
    vk.cmd_bind_descriptor_sets(frame.command, VK_PIPELINE_BIND_POINT_COMPUTE,
                                pipeline_layout, 0, 1, &frame.descriptor, 0,
                                nullptr);
    const PushConstantsV1 push = push_constants(packet, graph);
    vk.cmd_push_constants(frame.command, pipeline_layout,
                          VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
    vk.cmd_dispatch(frame.command, (receipt.width + 7U) / 8U,
                    (receipt.height + 7U) / 8U, 1);
    if (verification_copy) {
      const VkImageMemoryBarrier to_copy{
          VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
          nullptr,
          VK_ACCESS_SHADER_WRITE_BIT,
          VK_ACCESS_TRANSFER_READ_BIT,
          VK_IMAGE_LAYOUT_GENERAL,
          VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
          VK_QUEUE_FAMILY_IGNORED,
          VK_QUEUE_FAMILY_IGNORED,
          frame.output.handle,
          {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
      vk.cmd_pipeline_barrier(frame.command,
                              VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                              VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0,
                              nullptr, 1, &to_copy);
      const VkBufferImageCopy copy{
          0,         0,
          0,         {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
          {0, 0, 0}, {receipt.width, receipt.height, 1}};
      vk.cmd_copy_image_to_buffer(frame.command, frame.output.handle,
                                  VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                  readback.handle, 1, &copy);
      const VkImageMemoryBarrier back_to_general{
          VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
          nullptr,
          VK_ACCESS_TRANSFER_READ_BIT,
          VK_ACCESS_MEMORY_READ_BIT,
          VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
          VK_IMAGE_LAYOUT_GENERAL,
          VK_QUEUE_FAMILY_IGNORED,
          VK_QUEUE_FAMILY_IGNORED,
          frame.output.handle,
          {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
      vk.cmd_pipeline_barrier(frame.command, VK_PIPELINE_STAGE_TRANSFER_BIT,
                              VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr,
                              0, nullptr, 1, &back_to_general);
    } else {
      const VkImageMemoryBarrier publish_barrier{
          VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
          nullptr,
          VK_ACCESS_SHADER_WRITE_BIT,
          VK_ACCESS_MEMORY_READ_BIT,
          VK_IMAGE_LAYOUT_GENERAL,
          VK_IMAGE_LAYOUT_GENERAL,
          VK_QUEUE_FAMILY_IGNORED,
          VK_QUEUE_FAMILY_IGNORED,
          frame.output.handle,
          {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
      vk.cmd_pipeline_barrier(frame.command,
                              VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                              VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr,
                              0, nullptr, 1, &publish_barrier);
    }
    status = vk.end_command_buffer(frame.command);
    if (status != VK_SUCCESS)
      return map_vk_error(status);
    frame.output.initialized = true;
    return BackendErrorV1::None;
  }

  [[nodiscard]] BackendErrorV1 wait_and_reset(FrameContextV1 &frame) noexcept {
    VkResult status = vk.wait_for_fences(logical, 1, &frame.fence, VK_TRUE,
                                         config.wait_timeout_ns);
    if (status != VK_SUCCESS)
      return map_vk_error(status);
    status = vk.reset_fences(logical, 1, &frame.fence);
    return map_vk_error(status);
  }

  [[nodiscard]] BackendErrorV1 submit_and_wait(FrameContextV1 &frame) noexcept {
    const VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO,
                              nullptr,
                              0,
                              nullptr,
                              nullptr,
                              1,
                              &frame.command,
                              0,
                              nullptr};
    VkResult status = vk.queue_submit(queue, 1, &submit, frame.fence);
    if (status != VK_SUCCESS)
      return map_vk_error(status);
    status = vk.wait_for_fences(logical, 1, &frame.fence, VK_TRUE,
                                config.wait_timeout_ns);
    return map_vk_error(status);
  }

  [[nodiscard]] bool verify_warmup(const core::ScenePacketV1 &packet,
                                   const core::ExecutableGraphV2 &graph) {
    FrameContextV1 &frame = frames[0];
    const auto upload_started = Clock::now();
    std::memcpy(frame.input.mapped, packet.records().data(),
                packet.records().size_bytes());
    if (packet.records().size_bytes() < input_bytes) {
      std::memset(static_cast<std::byte *>(frame.input.mapped) +
                      packet.records().size_bytes(),
                  0, input_bytes - packet.records().size_bytes());
    }
    receipt.timings.verification_upload_ns = elapsed_ns(upload_started);
    BackendErrorV1 warmup_error = wait_and_reset(frame);
    if (warmup_error == BackendErrorV1::None) {
      warmup_error = record_commands(frame, packet, graph, true);
    }
    const auto submit_started = Clock::now();
    if (warmup_error == BackendErrorV1::None) {
      warmup_error = submit_and_wait(frame);
    }
    receipt.timings.verification_submit_wait_ns = elapsed_ns(submit_started);
    if (warmup_error != BackendErrorV1::None) {
      // A failed persistent fence/command/image transition is not safe to
      // reuse. Retire the whole generation even for a generic driver error.
      lose_device(warmup_error);
      set_error(warmup_error);
      return false;
    }
    const auto readback_started = Clock::now();
    receipt.verification_gpu_hash = hash_bytes(
        {static_cast<const std::byte *>(readback.mapped), readback_bytes});
    receipt.timings.verification_readback_ns = elapsed_ns(readback_started);
    const auto cpu_started = Clock::now();
    std::vector<std::uint32_t> expected{};
    receipt.verification_cpu_hash = cpu_image_hash(packet, graph, expected);
    receipt.timings.verification_cpu_ns = elapsed_ns(cpu_started);
    if (receipt.verification_gpu_hash != receipt.verification_cpu_hash ||
        std::memcmp(readback.mapped, expected.data(), readback_bytes) != 0) {
      set_error(BackendErrorV1::VerificationFailed);
      return false;
    }
    return true;
  }

  [[nodiscard]] BackendErrorV1
  validate_frame(const core::ScenePacketV1 &packet,
                 const core::ExecutableGraphV2 &graph) const noexcept {
    const WorkloadValidationV1 validation = validate_workload_v1(packet, graph);
    if (!validation.ok())
      return validation.error;
    if (packet.header().width != receipt.width ||
        packet.header().height != receipt.height) {
      return BackendErrorV1::ResizeRequired;
    }
    if (graph.declared_bytes > memory.budget().device_bytes ||
        packet.records().size_bytes() > input_bytes) {
      return BackendErrorV1::ResourceBudgetExceeded;
    }
    return BackendErrorV1::None;
  }

  void lose_device(BackendErrorV1 cause) noexcept {
    if (device.state() == platform::lpal::DeviceStateV1::Ready) {
      (void)ring.invalidate_device(device.generation());
      fallback = device.mark_lost(device.generation());
    }
    receipt.capability.available = false;
    if (cause == BackendErrorV1::DeadlineExceeded)
      timed_out = true;
  }

  [[nodiscard]] FrameReceiptV1
  render(const core::ScenePacketV1 &packet,
         const core::ExecutableGraphV2 &graph, std::uint64_t frame_id,
         CancellationViewV1 cancellation) noexcept {
    FrameReceiptV1 result{};
    const auto total_started = Clock::now();
    result.packet_hash = packet.header().packet_hash;
    result.graph_hash = graph.plan_hash;
    result.explicit_allocations_before = receipt.api_allocation_calls;
    if (error != BackendErrorV1::None ||
        !device.may_submit(config.device_generation)) {
      result.error =
          error == BackendErrorV1::None ? BackendErrorV1::DeviceLost : error;
      return result;
    }
    result.error = validate_frame(packet, graph);
    if (result.error != BackendErrorV1::None || cancellation.cancelled()) {
      if (cancellation.cancelled())
        result.error = BackendErrorV1::Cancelled;
      return result;
    }
    const auto acquired = ring.acquire(config.device_generation, frame_id);
    if (!acquired.ok()) {
      result.error = acquired.error == platform::lpal::SyncErrorV1::Backpressure
                         ? BackendErrorV1::Backpressure
                         : BackendErrorV1::StaleFrame;
      return result;
    }
    result.token = acquired.token;
    FrameContextV1 &frame = frames[result.token.slot];
    const auto abandon = [&](BackendErrorV1 failure) {
      (void)ring.cancel(result.token);
      (void)ring.release(result.token);
      result.error = failure;
      result.published = false;
      result.timing.total_ns = elapsed_ns(total_started);
      result.explicit_allocations_after = receipt.api_allocation_calls;
      return result;
    };
    if (config.failure_injection ==
        FailureInjectionV1::DeviceLostBeforeSubmit) {
      lose_device(BackendErrorV1::DeviceLost);
      return abandon(BackendErrorV1::DeviceLost);
    }
    const auto upload_started = Clock::now();
    if (!packet.records().empty()) {
      std::memcpy(frame.input.mapped, packet.records().data(),
                  packet.records().size_bytes());
    }
    result.timing.upload_ns = elapsed_ns(upload_started);
    if (cancellation.cancelled())
      return abandon(BackendErrorV1::Cancelled);

    BackendErrorV1 frame_error = wait_and_reset(frame);
    const auto record_started = Clock::now();
    if (frame_error == BackendErrorV1::None) {
      frame_error = record_commands(frame, packet, graph, false);
    }
    result.timing.record_ns = elapsed_ns(record_started);
    if (frame_error != BackendErrorV1::None) {
      lose_device(frame_error);
      return abandon(frame_error);
    }

    const auto submit_started = Clock::now();
    frame_error = submit_and_wait(frame);
    result.timing.submit_wait_ns = elapsed_ns(submit_started);
    if (frame_error != BackendErrorV1::None) {
      lose_device(frame_error);
      return abandon(frame_error);
    }
    if (ring.complete(result.token) != platform::lpal::SyncErrorV1::None) {
      lose_device(BackendErrorV1::SubmissionFailed);
      return abandon(BackendErrorV1::SubmissionFailed);
    }
    if (cancellation.cancelled())
      return abandon(BackendErrorV1::Cancelled);
    if (config.failure_injection ==
        FailureInjectionV1::DeviceLostBeforePublish) {
      lose_device(BackendErrorV1::DeviceLost);
      return abandon(BackendErrorV1::DeviceLost);
    }
    if (ring.publish(result.token, config.device_generation) !=
        platform::lpal::SyncErrorV1::None) {
      lose_device(BackendErrorV1::SubmissionFailed);
      return abandon(BackendErrorV1::SubmissionFailed);
    }
    result.error = BackendErrorV1::None;
    result.published = true;
    result.steady_state_readback_bytes = 0;
    result.explicit_allocations_after = receipt.api_allocation_calls;
    result.timing.total_ns = elapsed_ns(total_started);
    receipt.memory = memory.receipt();
    return result;
  }

  [[nodiscard]] PublishedImageV1
  published_image(const FrameReceiptV1 &frame) const noexcept {
    if (!frame.ok() ||
        !ring.may_publish(frame.token, config.device_generation) ||
        frame.token.slot >= frames.size()) {
      return {};
    }
    const auto &output = frames[frame.token.slot].output;
    return {opaque_handle(output.handle),
            opaque_handle(output.view),
            static_cast<std::uint32_t>(kOutputFormat),
            static_cast<std::uint32_t>(VK_IMAGE_LAYOUT_GENERAL),
            receipt.width,
            receipt.height,
            frame.token.slot,
            frame.token.device_generation,
            frame.token.frame_id};
  }

  [[nodiscard]] BackendErrorV1
  release_frame(const FrameReceiptV1 &frame) noexcept {
    if (!frame.ok())
      return BackendErrorV1::StaleFrame;
    const auto released = ring.release(frame.token);
    return released == platform::lpal::SyncErrorV1::None
               ? BackendErrorV1::None
               : BackendErrorV1::StaleFrame;
  }

  void destroy_buffer(BufferV1 &buffer) noexcept {
    if (logical == VK_NULL_HANDLE)
      return;
    if (buffer.mapped != nullptr && buffer.memory != VK_NULL_HANDLE) {
      vk.unmap_memory(logical, buffer.memory);
    }
    if (buffer.handle != VK_NULL_HANDLE)
      vk.destroy_buffer(logical, buffer.handle, nullptr);
    if (buffer.memory != VK_NULL_HANDLE) {
      vk.free_memory(logical, buffer.memory, nullptr);
      if (receipt.runtime.live_allocations != 0)
        --receipt.runtime.live_allocations;
      if (buffer.allocation_size <= std::numeric_limits<std::size_t>::max()) {
        (void)memory.release(buffer.domain,
                             static_cast<std::size_t>(buffer.allocation_size));
      }
    }
    buffer = {};
  }

  void destroy_image(ImageV1 &image) noexcept {
    if (logical == VK_NULL_HANDLE)
      return;
    if (image.view != VK_NULL_HANDLE)
      vk.destroy_image_view(logical, image.view, nullptr);
    if (image.handle != VK_NULL_HANDLE)
      vk.destroy_image(logical, image.handle, nullptr);
    if (image.memory != VK_NULL_HANDLE) {
      vk.free_memory(logical, image.memory, nullptr);
      if (receipt.runtime.live_allocations != 0)
        --receipt.runtime.live_allocations;
      if (image.allocation_size <= std::numeric_limits<std::size_t>::max()) {
        (void)memory.release(platform::lpal::MemoryDomainV1::Device,
                             static_cast<std::size_t>(image.allocation_size));
      }
    }
    image = {};
  }

  void destroy() noexcept {
    if (logical != VK_NULL_HANDLE && vk.device_wait_idle != nullptr) {
      (void)vk.device_wait_idle(logical);
    }
    if (logical != VK_NULL_HANDLE) {
      for (FrameContextV1 &frame : frames) {
        if (frame.fence != VK_NULL_HANDLE)
          vk.destroy_fence(logical, frame.fence, nullptr);
      }
      if (descriptor_pool != VK_NULL_HANDLE)
        vk.destroy_descriptor_pool(logical, descriptor_pool, nullptr);
      if (command_pool != VK_NULL_HANDLE)
        vk.destroy_command_pool(logical, command_pool, nullptr);
      for (FrameContextV1 &frame : frames) {
        destroy_image(frame.output);
        destroy_buffer(frame.input);
      }
      destroy_buffer(readback);
      if (pipeline != VK_NULL_HANDLE)
        vk.destroy_pipeline(logical, pipeline, nullptr);
      if (pipeline_layout != VK_NULL_HANDLE)
        vk.destroy_pipeline_layout(logical, pipeline_layout, nullptr);
      if (descriptor_layout != VK_NULL_HANDLE)
        vk.destroy_descriptor_set_layout(logical, descriptor_layout, nullptr);
      vk.destroy_device(logical, nullptr);
    }
    if (instance != VK_NULL_HANDLE && vk.destroy_instance != nullptr)
      vk.destroy_instance(instance, nullptr);
    vk.close();
    logical = VK_NULL_HANDLE;
    instance = VK_NULL_HANDLE;
  }

  BackendConfigV1 config{};
  BackendErrorV1 error{BackendErrorV1::None};
  BackendReceiptV1 receipt{};
  VulkanDispatchV1 vk{};
  VkInstance instance{VK_NULL_HANDLE};
  VkPhysicalDevice physical{VK_NULL_HANDLE};
  VkPhysicalDeviceMemoryProperties memory_properties{};
  VkDevice logical{VK_NULL_HANDLE};
  VkQueue queue{VK_NULL_HANDLE};
  std::uint32_t queue_family{UINT32_MAX};
  bool enable_robust_buffer_access{};
  VkDescriptorSetLayout descriptor_layout{VK_NULL_HANDLE};
  VkPipelineLayout pipeline_layout{VK_NULL_HANDLE};
  VkPipeline pipeline{VK_NULL_HANDLE};
  VkDescriptorPool descriptor_pool{VK_NULL_HANDLE};
  VkCommandPool command_pool{VK_NULL_HANDLE};
  std::array<FrameContextV1, kFrameRingSizeV1> frames{};
  BufferV1 readback{};
  std::size_t input_bytes{};
  std::size_t readback_bytes{};
  platform::lpal::MemoryLedgerV1 memory{};
  platform::lpal::DeviceGenerationV1 device;
  platform::lpal::FrameContextRingV1 ring{};
  platform::lpal::FallbackReceiptV1 fallback{};
  bool timed_out{};
};

ScenePacketBackendV1::ScenePacketBackendV1(std::unique_ptr<Impl> impl) noexcept
    : impl_(std::move(impl)) {}

ScenePacketBackendV1::~ScenePacketBackendV1() = default;

bool ScenePacketBackendV1::ready() const noexcept {
  return impl_ != nullptr && impl_->error == BackendErrorV1::None &&
         impl_->device.may_submit(impl_->config.device_generation);
}

BackendErrorV1 ScenePacketBackendV1::initialization_error() const noexcept {
  return impl_ == nullptr ? BackendErrorV1::HostAllocationFailed : impl_->error;
}

const BackendReceiptV1 &ScenePacketBackendV1::receipt() const noexcept {
  static const BackendReceiptV1 unavailable{};
  return impl_ == nullptr ? unavailable : impl_->receipt;
}

FrameReceiptV1 ScenePacketBackendV1::render(
    const core::ScenePacketV1 &packet, const core::ExecutableGraphV2 &graph,
    std::uint64_t frame_id, CancellationViewV1 cancellation) noexcept {
  if (impl_ == nullptr) {
    FrameReceiptV1 result{};
    result.error = BackendErrorV1::HostAllocationFailed;
    return result;
  }
  return impl_->render(packet, graph, frame_id, cancellation);
}

PublishedImageV1 ScenePacketBackendV1::published_image(
    const FrameReceiptV1 &frame) const noexcept {
  return impl_ == nullptr ? PublishedImageV1{} : impl_->published_image(frame);
}

BackendErrorV1
ScenePacketBackendV1::release_frame(const FrameReceiptV1 &frame) noexcept {
  return impl_ == nullptr ? BackendErrorV1::StaleFrame
                          : impl_->release_frame(frame);
}

BackendCreateResultV1
create_scene_packet_backend_v1(std::span<const std::uint32_t> shader_words,
                               const ShaderIdentityContractV1 &shader_identity,
                               const core::ScenePacketV1 &warmup_packet,
                               const core::ExecutableGraphV2 &warmup_graph,
                               BackendConfigV1 config) noexcept {
  BackendCreateResultV1 result{};
  std::unique_ptr<ScenePacketBackendV1::Impl> impl{
      new (std::nothrow) ScenePacketBackendV1::Impl(std::move(config))};
  if (impl == nullptr) {
    result.error = BackendErrorV1::HostAllocationFailed;
    return result;
  }
  impl->initialize(shader_words, shader_identity, warmup_packet, warmup_graph);
  result.error = impl->error;
  std::unique_ptr<ScenePacketBackendV1> backend{
      new (std::nothrow) ScenePacketBackendV1(std::move(impl))};
  if (backend == nullptr) {
    result.error = BackendErrorV1::HostAllocationFailed;
    return result;
  }
  result.backend = std::move(backend);
  return result;
}

} // namespace latticewake::render::backends::vulkan::v1
