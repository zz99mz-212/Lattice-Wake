#pragma once

#include "platform/lpal/capability_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace latticewake::render::backends::vulkan::presentation::v1 {

inline constexpr std::uint32_t kPresentationContractVersionV1 = 1;
inline constexpr std::size_t kFramesInFlightV1 = 3;
inline constexpr std::size_t kMaximumSurfaceFormatsV1 = 32;
inline constexpr std::size_t kMaximumPresentModesV1 = 16;
inline constexpr std::size_t kMaximumSwapchainImagesV1 = 16;

using HandleV1 = std::uintptr_t;

// The presentation recorder emits graphics work (draws, copies, and the
// final image transition), so the selected queue family must advertise the
// graphics capability in addition to passing the surface-present query.
inline constexpr std::uint32_t kQueueCapabilityGraphicsV1 = 1U << 0U;

enum class PresentationErrorV1 : std::uint8_t {
  None = 0,
  InvalidConfiguration,
  InvalidCapabilityReceipt,
  LoaderUnavailable,
  MissingEntryPoint,
  SurfaceCreationFailed,
  SurfaceUnsupported,
  SurfaceQueryFailed,
  NoCompatibleFormat,
  NoCompatiblePresentMode,
  ZeroExtent,
  ResourceBudgetExceeded,
  SwapchainCreationFailed,
  SynchronizationCreationFailed,
  CommandCreationFailed,
  InvalidFrame,
  StaleFrame,
  Backpressure,
  DeadlineExceeded,
  Cancelled,
  RecordFailed,
  SubmissionFailed,
  ResizeRequired,
  Suboptimal,
  DeviceLost,
  SurfaceLost,
  InvalidQueueCapability,
  StaleSource,
};

enum class DriverResultV1 : std::uint8_t {
  Success = 0,
  Suboptimal,
  OutOfDate,
  Timeout,
  DeviceLost,
  Unsupported,
  AllocationFailed,
  SurfaceLost,
  Failed,
};

enum class PresentationProfileV1 : std::uint8_t {
  Consumer60Hz = 1,
  ProsumerHighRefresh = 2,
};

enum class LifecycleStateV1 : std::uint8_t {
  Empty = 0,
  Ready,
  Suspended,
  RecreatePending,
  Lost,
};

struct ExtentV1 final {
  std::uint32_t width{};
  std::uint32_t height{};

  friend bool operator==(const ExtentV1 &, const ExtentV1 &) = default;
};

struct SurfaceFormatV1 final {
  std::uint32_t format{};
  std::uint32_t color_space{};

  friend bool operator==(const SurfaceFormatV1 &,
                         const SurfaceFormatV1 &) = default;
};

struct SurfaceCapabilitiesV1 final {
  std::uint32_t min_image_count{};
  std::uint32_t max_image_count{};
  ExtentV1 current_extent{};
  ExtentV1 min_extent{};
  ExtentV1 max_extent{};
  std::uint32_t current_transform{};
  std::uint32_t supported_composite_alpha{};
  std::uint32_t supported_usage{};
};

struct SurfaceSupportV1 final {
  SurfaceCapabilitiesV1 capabilities{};
  std::array<SurfaceFormatV1, kMaximumSurfaceFormatsV1> formats{};
  std::size_t format_count{};
  std::array<std::uint32_t, kMaximumPresentModesV1> present_modes{};
  std::size_t present_mode_count{};
  bool queue_supports_present{};
};

// Scheduler caps may narrow capability-derived memory, but never expand it.
// These are presentation placement budgets, not gameplay or population caps.
struct PresentationBudgetPolicyV1 final {
  std::size_t scheduler_device_cap_bytes{};
  std::uint32_t consumer_fraction_numerator{1};
  std::uint32_t consumer_fraction_denominator{32};
  std::uint32_t prosumer_fraction_numerator{1};
  std::uint32_t prosumer_fraction_denominator{16};
  std::uint32_t estimated_bytes_per_pixel{4};
};

struct PresentationConfigV1 final {
  PresentationProfileV1 profile{PresentationProfileV1::Consumer60Hz};
  ExtentV1 requested_extent{1280, 720};
  PresentationBudgetPolicyV1 budget{};
  std::uint32_t required_image_usage{0x10U}; // color attachment
  std::uint64_t acquire_timeout_ns{UINT64_C(16'000'000)};
  std::uint64_t device_generation{1};
};

struct SwapchainPlanV1 final {
  SurfaceFormatV1 surface_format{};
  ExtentV1 extent{};
  std::uint32_t present_mode{};
  std::uint32_t image_count{};
  std::uint32_t pre_transform{};
  std::uint32_t composite_alpha{};
  std::uint32_t image_usage{};
  std::size_t estimated_device_bytes{};
};

struct PlanResultV1 final {
  PresentationErrorV1 error{PresentationErrorV1::None};
  SwapchainPlanV1 plan{};
  std::size_t capability_budget_bytes{};
  std::size_t governed_budget_bytes{};

  [[nodiscard]] bool ok() const noexcept {
    return error == PresentationErrorV1::None;
  }
};

[[nodiscard]] PlanResultV1 choose_swapchain_plan_v1(
    const platform::lpal::CapabilityReceiptV1 &capability,
    const SurfaceSupportV1 &support,
    const PresentationConfigV1 &config) noexcept;

using CancelQueryV1 = bool (*)(void *) noexcept;

struct CancellationViewV1 final {
  CancelQueryV1 query{};
  void *context{};

  [[nodiscard]] bool cancelled() const noexcept {
    return query != nullptr && query(context);
  }
};

// A source publication is registered once with a presentation session.  The
// returned ticket is an opaque session-owned identity; callers cannot present
// an arbitrary image/semaphore tuple without first passing this boundary.
struct SourceDescriptorV1 final {
  std::uint64_t source_generation{};
  std::uint64_t device_generation{};
  HandleV1 source_image{};
  HandleV1 source_image_view{};
  HandleV1 source_ready_semaphore{};
  std::uint32_t source_layout{};
  std::uint32_t source_format{};
  ExtentV1 source_extent{};

  friend bool operator==(const SourceDescriptorV1 &,
                         const SourceDescriptorV1 &) = default;
};

struct SourceTicketV1 final {
  std::uint64_t opaque{};

  friend bool operator==(const SourceTicketV1 &, const SourceTicketV1 &) =
                         default;
};

struct SourceTicketResultV1 final {
  PresentationErrorV1 error{PresentationErrorV1::None};
  SourceTicketV1 ticket{};

  [[nodiscard]] bool ok() const noexcept {
    return error == PresentationErrorV1::None && ticket.opaque != 0;
  }
};

// This is an immutable presentation input. It identifies derived GPU image
// state only; it carries no simulation pointer and grants no mutation route.
struct ImmutableFrameInputV1 final {
  std::uint64_t frame_id{};
  std::uint64_t source_generation{};
  std::uint64_t device_generation{};
  HandleV1 source_image{};
  HandleV1 source_image_view{};
  HandleV1 source_ready_semaphore{};
  std::uint32_t source_layout{};
  std::uint32_t source_format{};
  ExtentV1 source_extent{};
  SourceTicketV1 source_ticket{};
};

struct RecordContextV1 final {
  HandleV1 command_buffer{};
  HandleV1 destination_image{};
  HandleV1 destination_image_view{};
  std::uint32_t destination_image_index{};
  SurfaceFormatV1 destination_format{};
  ExtentV1 destination_extent{};
};

using RecordCommandsV1 = bool (*)(void *, const ImmutableFrameInputV1 &,
                                  const RecordContextV1 &) noexcept;

struct CommandRecorderV1 final {
  RecordCommandsV1 record{};
  void *context{};
};

struct SwapchainCreateInfoV1 final {
  SwapchainPlanV1 plan{};
  HandleV1 old_swapchain{};
};

struct SubmitInfoV1 final {
  HandleV1 queue{};
  HandleV1 command_buffer{};
  HandleV1 image_available_semaphore{};
  HandleV1 source_ready_semaphore{};
  HandleV1 render_finished_semaphore{};
  HandleV1 fence{};
};

struct PresentInfoV1 final {
  HandleV1 queue{};
  HandleV1 swapchain{};
  std::uint32_t image_index{};
  HandleV1 wait_semaphore{};
};

// A fixed dispatch table makes lifecycle policy fully host-testable. The real
// adapter below fills it only from dynamically resolved Vulkan entry points.
struct PresentationDriverV1 final {
  void *context{};
  DriverResultV1 (*create_surface)(void *, HandleV1 *) noexcept{};
  void (*destroy_surface)(void *, HandleV1) noexcept{};
  DriverResultV1 (*query_surface)(void *, HandleV1,
                                  SurfaceSupportV1 *) noexcept{};
  DriverResultV1 (*create_swapchain)(
      void *, HandleV1, const SwapchainCreateInfoV1 &, HandleV1 *,
      std::span<HandleV1>, std::size_t *) noexcept{};
  void (*destroy_swapchain)(void *, HandleV1) noexcept{};
  DriverResultV1 (*create_image_view)(void *, HandleV1, std::uint32_t,
                                      HandleV1 *) noexcept{};
  void (*destroy_image_view)(void *, HandleV1) noexcept{};
  DriverResultV1 (*create_command_pool)(void *, HandleV1 *) noexcept{};
  void (*destroy_command_pool)(void *, HandleV1) noexcept{};
  DriverResultV1 (*allocate_command_buffers)(void *, HandleV1,
                                             std::span<HandleV1>) noexcept{};
  DriverResultV1 (*create_semaphore)(void *, HandleV1 *) noexcept{};
  void (*destroy_semaphore)(void *, HandleV1) noexcept{};
  DriverResultV1 (*create_fence)(void *, bool, HandleV1 *) noexcept{};
  void (*destroy_fence)(void *, HandleV1) noexcept{};
  DriverResultV1 (*wait_for_fence)(void *, HandleV1,
                                   std::uint64_t) noexcept{};
  DriverResultV1 (*reset_fence)(void *, HandleV1) noexcept{};
  DriverResultV1 (*acquire_next_image)(void *, HandleV1, std::uint64_t,
                                       HandleV1, std::uint32_t *) noexcept{};
  DriverResultV1 (*reset_command_buffer)(void *, HandleV1) noexcept{};
  DriverResultV1 (*begin_command_buffer)(void *, HandleV1) noexcept{};
  DriverResultV1 (*end_command_buffer)(void *, HandleV1) noexcept{};
  DriverResultV1 (*submit)(void *, const SubmitInfoV1 &) noexcept{};
  DriverResultV1 (*present)(void *, const PresentInfoV1 &) noexcept{};
  DriverResultV1 (*device_wait_idle)(void *) noexcept{};

  // Keeps the implementation backing `context` alive for every copied
  // dispatch table. Dynamic drivers populate this with a shared owner; test
  // and platform drivers must do the same for their context.
  std::shared_ptr<const void> lifetime_guard{};
};

struct LoaderReceiptV1 final {
  bool loader_attempted{};
  bool loader_opened{};
  bool all_required_entry_points{};
  std::uint32_t loader_api_version{};
  std::uint64_t device_generation{};
};

// The caller owns the native window and connection. The callback creates the
// platform VkSurfaceKHR for the supplied VkInstance; this adapter then owns
// and destroys that surface through vkDestroySurfaceKHR.
using CreatePlatformSurfaceV1 = std::int32_t (*)(
    void *, HandleV1 instance, HandleV1 get_instance_proc_addr,
    HandleV1 *surface) noexcept;

struct PlatformSurfaceFactoryV1 final {
  CreatePlatformSurfaceV1 create{};
  void *context{};
};

struct VulkanDeviceContextV1 final {
  HandleV1 instance{};
  HandleV1 physical_device{};
  HandleV1 device{};
  HandleV1 queue{};
  std::uint32_t queue_family{};
  // Capability bits are supplied by the device owner, not inferred from a
  // raw queue handle. V1 requires graphics for the recorder's draw/copy path;
  // surface present support is queried against this same family at runtime.
  std::uint32_t queue_capabilities{};
  platform::lpal::CapabilityReceiptV1 capability{};
  PlatformSurfaceFactoryV1 surface_factory{};
};

struct DynamicDriverCreateResultV1;

class DynamicVulkanPresentationDriverV1 final {
 public:
  struct Impl;

  ~DynamicVulkanPresentationDriverV1();
  DynamicVulkanPresentationDriverV1(
      const DynamicVulkanPresentationDriverV1 &) = delete;
  DynamicVulkanPresentationDriverV1 &operator=(
      const DynamicVulkanPresentationDriverV1 &) = delete;

  [[nodiscard]] PresentationDriverV1 dispatch() noexcept;
  [[nodiscard]] const LoaderReceiptV1 &receipt() const noexcept;

 private:
  explicit DynamicVulkanPresentationDriverV1(
      std::shared_ptr<Impl> impl) noexcept;
  std::shared_ptr<Impl> impl_{};

  friend DynamicDriverCreateResultV1
  create_dynamic_vulkan_presentation_driver_v1(
      const VulkanDeviceContextV1 &) noexcept;
};

struct DynamicDriverCreateResultV1 final {
  PresentationErrorV1 error{PresentationErrorV1::None};
  std::unique_ptr<DynamicVulkanPresentationDriverV1> driver{};

  [[nodiscard]] bool ok() const noexcept {
    return error == PresentationErrorV1::None && driver != nullptr;
  }
};

[[nodiscard]] DynamicDriverCreateResultV1
create_dynamic_vulkan_presentation_driver_v1(
    const VulkanDeviceContextV1 &context) noexcept;

struct PresentationReceiptV1 final {
  std::uint32_t contract_version{kPresentationContractVersionV1};
  LifecycleStateV1 state{LifecycleStateV1::Empty};
  SwapchainPlanV1 plan{};
  std::size_t capability_budget_bytes{};
  std::size_t governed_budget_bytes{};
  std::size_t swapchain_image_count{};
  std::size_t frames_in_flight{kFramesInFlightV1};
  // Historical field names are retained for v1 layout compatibility. These
  // counters measure successful driver creation/allocation calls, not the
  // number of Vulkan objects returned by a call such as command-buffer
  // allocation.
  std::size_t warmup_object_creations{};
  std::size_t steady_state_object_creations{};
  std::uint64_t device_generation{};
  std::uint64_t surface_generation{};
  std::uint64_t last_presented_frame{};
  bool canonical_state_unchanged{true};
};

struct PresentResultV1 final {
  PresentationErrorV1 error{PresentationErrorV1::None};
  std::uint64_t frame_id{};
  std::uint32_t image_index{};
  bool submitted{};
  bool presented{};
  bool recreate_required{};

  [[nodiscard]] bool ok() const noexcept {
    return error == PresentationErrorV1::None && presented;
  }
};

struct PresentationCreateResultV1;

class PresentationSessionV1 final {
 public:
  ~PresentationSessionV1();
  PresentationSessionV1(const PresentationSessionV1 &) = delete;
  PresentationSessionV1 &operator=(const PresentationSessionV1 &) = delete;

  [[nodiscard]] bool ready() const noexcept;
  [[nodiscard]] const PresentationReceiptV1 &receipt() const noexcept;
  [[nodiscard]] SourceTicketResultV1 register_source(
      const SourceDescriptorV1 &source) noexcept;
  [[nodiscard]] PresentationErrorV1 request_resize(ExtentV1 extent) noexcept;
  [[nodiscard]] PresentationErrorV1 recreate() noexcept;
  [[nodiscard]] PresentResultV1 present_frame(
      const ImmutableFrameInputV1 &frame, CommandRecorderV1 recorder,
      CancellationViewV1 cancellation = {}) noexcept;

 private:
  struct Impl;
  explicit PresentationSessionV1(std::unique_ptr<Impl> impl) noexcept;
  std::unique_ptr<Impl> impl_{};

  friend struct PresentationCreateResultV1;
  friend PresentationCreateResultV1 create_presentation_session_v1(
      PresentationDriverV1, const platform::lpal::CapabilityReceiptV1 &,
      PresentationConfigV1) noexcept;
};

struct PresentationCreateResultV1 final {
  PresentationErrorV1 error{PresentationErrorV1::None};
  std::unique_ptr<PresentationSessionV1> session{};

  [[nodiscard]] bool ok() const noexcept {
    return error == PresentationErrorV1::None && session != nullptr &&
           session->ready();
  }
};

[[nodiscard]] PresentationCreateResultV1 create_presentation_session_v1(
    PresentationDriverV1 driver,
    const platform::lpal::CapabilityReceiptV1 &capability,
    PresentationConfigV1 config = {}) noexcept;

} // namespace latticewake::render::backends::vulkan::presentation::v1
