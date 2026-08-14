#include "render/backends/vulkan/presentation/v1/presentation_v1.hpp"

#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>

using namespace latticewake;
namespace presentation =
    latticewake::render::backends::vulkan::presentation::v1;

namespace {

struct FakeDriver final {
  presentation::SurfaceSupportV1 support{};
  presentation::DriverResultV1 query_result{
      presentation::DriverResultV1::Success};
  presentation::DriverResultV1 acquire_result{
      presentation::DriverResultV1::Success};
  presentation::DriverResultV1 wait_result{
      presentation::DriverResultV1::Success};
  presentation::DriverResultV1 submit_result{
      presentation::DriverResultV1::Success};
  presentation::DriverResultV1 present_result{
      presentation::DriverResultV1::Success};
  presentation::HandleV1 next_handle{100};
  std::size_t creations{};
  std::size_t destructions{};
  std::size_t live_objects{};
  std::size_t submits{};
  std::size_t presents{};
  std::size_t waits{};
  std::size_t resets{};
  std::size_t acquires{};
  std::size_t device_waits{};
  std::size_t swapchains_created{};
  std::size_t swapchains_destroyed{};
  std::size_t surfaces_created{};
  std::size_t surfaces_destroyed{};
  std::array<presentation::HandleV1, 16> submitted_fences{};
  presentation::SubmitInfoV1 last_submit{};
  presentation::PresentInfoV1 last_present{};
  std::uint32_t next_image{};
  std::size_t reported_image_count{};
  bool zero_surface{};
  std::shared_ptr<const void> lifetime_guard{};

  FakeDriver() {
    support.queue_supports_present = true;
    support.capabilities.min_image_count = 2;
    support.capabilities.max_image_count = 4;
    support.capabilities.current_extent = {UINT32_MAX, UINT32_MAX};
    support.capabilities.min_extent = {64, 64};
    support.capabilities.max_extent = {3840, 2160};
    support.capabilities.current_transform = 1;
    support.capabilities.supported_composite_alpha = 1;
    support.capabilities.supported_usage = 0x12U;
    support.format_count = 2;
    support.formats[0] = {37, 0}; // R8G8B8A8_UNORM
    support.formats[1] = {50, 0}; // B8G8R8A8_SRGB
    support.present_mode_count = 2;
    support.present_modes[0] = 2; // FIFO
    support.present_modes[1] = 1; // MAILBOX
    lifetime_guard = std::make_shared<int>(0);
  }

  presentation::HandleV1 create_object() noexcept {
    ++creations;
    ++live_objects;
    return next_handle++;
  }

  void destroy_object(presentation::HandleV1 value) noexcept {
    if (value == 0) return;
    assert(live_objects != 0);
    --live_objects;
    ++destructions;
  }
};

FakeDriver &fake(void *context) noexcept {
  assert(context != nullptr);
  return *static_cast<FakeDriver *>(context);
}

presentation::DriverResultV1 create_surface(
    void *context, presentation::HandleV1 *surface) noexcept {
  FakeDriver &driver = fake(context);
  *surface = driver.zero_surface ? 0 : driver.create_object();
  ++fake(context).surfaces_created;
  return presentation::DriverResultV1::Success;
}

void destroy_surface(void *context, presentation::HandleV1 surface) noexcept {
  fake(context).destroy_object(surface);
  ++fake(context).surfaces_destroyed;
}

presentation::DriverResultV1 query_surface(
    void *context, presentation::HandleV1,
    presentation::SurfaceSupportV1 *support) noexcept {
  if (fake(context).query_result == presentation::DriverResultV1::Success)
    *support = fake(context).support;
  return fake(context).query_result;
}

presentation::DriverResultV1 create_swapchain(
    void *context, presentation::HandleV1,
    const presentation::SwapchainCreateInfoV1 &requested,
    presentation::HandleV1 *swapchain,
    std::span<presentation::HandleV1> images,
    std::size_t *image_count) noexcept {
  FakeDriver &driver = fake(context);
  assert(requested.plan.image_count >= presentation::kFramesInFlightV1);
  assert(requested.plan.image_count <= images.size());
  *swapchain = driver.create_object();
  ++driver.swapchains_created;
  *image_count = driver.reported_image_count == 0
                     ? requested.plan.image_count
                     : driver.reported_image_count;
  assert(*image_count <= images.size());
  for (std::size_t index = 0; index < *image_count; ++index)
    images[index] = driver.next_handle++;
  return presentation::DriverResultV1::Success;
}

void destroy_swapchain(void *context,
                       presentation::HandleV1 swapchain) noexcept {
  fake(context).destroy_object(swapchain);
  ++fake(context).swapchains_destroyed;
}

presentation::DriverResultV1 create_image_view(
    void *context, presentation::HandleV1 image, std::uint32_t,
    presentation::HandleV1 *view) noexcept {
  assert(image != 0);
  *view = fake(context).create_object();
  return presentation::DriverResultV1::Success;
}

void destroy_image_view(void *context, presentation::HandleV1 view) noexcept {
  fake(context).destroy_object(view);
}

presentation::DriverResultV1 create_command_pool(
    void *context, presentation::HandleV1 *pool) noexcept {
  *pool = fake(context).create_object();
  return presentation::DriverResultV1::Success;
}

void destroy_command_pool(void *context, presentation::HandleV1 pool) noexcept {
  fake(context).destroy_object(pool);
}

presentation::DriverResultV1 allocate_command_buffers(
    void *context, presentation::HandleV1 pool,
    std::span<presentation::HandleV1> output) noexcept {
  assert(pool != 0);
  for (presentation::HandleV1 &command : output)
    command = fake(context).next_handle++;
  return presentation::DriverResultV1::Success;
}

presentation::DriverResultV1 create_semaphore(
    void *context, presentation::HandleV1 *semaphore) noexcept {
  *semaphore = fake(context).create_object();
  return presentation::DriverResultV1::Success;
}

void destroy_semaphore(void *context,
                       presentation::HandleV1 semaphore) noexcept {
  fake(context).destroy_object(semaphore);
}

presentation::DriverResultV1 create_fence(
    void *context, bool signaled, presentation::HandleV1 *fence) noexcept {
  assert(signaled);
  *fence = fake(context).create_object();
  return presentation::DriverResultV1::Success;
}

void destroy_fence(void *context, presentation::HandleV1 fence) noexcept {
  fake(context).destroy_object(fence);
}

presentation::DriverResultV1 wait_for_fence(
    void *context, presentation::HandleV1 fence, std::uint64_t timeout) noexcept {
  assert(fence != 0 && timeout != 0);
  ++fake(context).waits;
  return fake(context).wait_result;
}

presentation::DriverResultV1 reset_fence(
    void *context, presentation::HandleV1 fence) noexcept {
  assert(fence != 0);
  ++fake(context).resets;
  return presentation::DriverResultV1::Success;
}

presentation::DriverResultV1 acquire_next_image(
    void *context, presentation::HandleV1 swapchain, std::uint64_t timeout,
    presentation::HandleV1 semaphore, std::uint32_t *image_index) noexcept {
  FakeDriver &driver = fake(context);
  assert(swapchain != 0 && timeout != 0 && semaphore != 0);
  ++driver.acquires;
  *image_index = driver.next_image++ % 3U;
  return driver.acquire_result;
}

presentation::DriverResultV1 reset_command_buffer(
    void *, presentation::HandleV1 command) noexcept {
  assert(command != 0);
  return presentation::DriverResultV1::Success;
}

presentation::DriverResultV1 begin_command_buffer(
    void *, presentation::HandleV1 command) noexcept {
  assert(command != 0);
  return presentation::DriverResultV1::Success;
}

presentation::DriverResultV1 end_command_buffer(
    void *, presentation::HandleV1 command) noexcept {
  assert(command != 0);
  return presentation::DriverResultV1::Success;
}

presentation::DriverResultV1 submit(
    void *context, const presentation::SubmitInfoV1 &submitted) noexcept {
  FakeDriver &driver = fake(context);
  assert(submitted.command_buffer != 0 &&
         submitted.image_available_semaphore != 0 &&
         submitted.render_finished_semaphore != 0 && submitted.fence != 0);
  driver.last_submit = submitted;
  driver.submitted_fences[driver.submits] = submitted.fence;
  ++driver.submits;
  return driver.submit_result;
}

presentation::DriverResultV1 present(
    void *context, const presentation::PresentInfoV1 &presented) noexcept {
  FakeDriver &driver = fake(context);
  assert(presented.swapchain != 0 && presented.wait_semaphore != 0);
  driver.last_present = presented;
  ++driver.presents;
  return driver.present_result;
}

presentation::DriverResultV1 device_wait_idle(void *context) noexcept {
  ++fake(context).device_waits;
  return presentation::DriverResultV1::Success;
}

presentation::PresentationDriverV1 dispatch(FakeDriver &driver) noexcept {
  return {&driver,
          create_surface,
          destroy_surface,
          query_surface,
          create_swapchain,
          destroy_swapchain,
          create_image_view,
          destroy_image_view,
          create_command_pool,
          destroy_command_pool,
          allocate_command_buffers,
          create_semaphore,
          destroy_semaphore,
          create_fence,
          destroy_fence,
          wait_for_fence,
          reset_fence,
          acquire_next_image,
          reset_command_buffer,
          begin_command_buffer,
          end_command_buffer,
          submit,
          present,
          device_wait_idle,
          driver.lifetime_guard};
}

platform::lpal::CapabilityReceiptV1 capability(
    std::uint64_t device_bytes = UINT64_C(8) * 1024U * 1024U * 1024U) {
  platform::lpal::CapabilityReceiptV1 value{};
  value.backend = platform::lpal::BackendV1::Vulkan;
  value.loader_attempted = true;
  value.dynamic_rendering = true;
  value.synchronization2 = true;
  value.timeline_semaphore = true;
  value.storage_image_rgba8 = true;
  value.storage_image_r32_uint = true;
  value.robust_buffer_access = true;
  value.loader_api_version = (1U << 22U) | (3U << 12U);
  value.device_api_version = value.loader_api_version;
  value.vendor_id = 0x1234;
  value.device_id = 0x5678;
  value.driver_version = 9;
  value.queue_family = 2;
  value.device_generation = 7;
  value.device_local_budget_bytes = device_bytes;
  value.host_visible_budget_bytes = 512U * 1024U * 1024U;
  value.shader_module_hash = 11;
  value.device_uuid[0] = 1;
  value.device_name = "Fake Vulkan 1.3";
  value.driver_name = "fake-driver";
  value.driver_info = "host lifecycle test";
  assert(platform::lpal::validate_capability_receipt_v1(value).ok());
  return value;
}

presentation::PresentationConfigV1 config() {
  presentation::PresentationConfigV1 value{};
  value.requested_extent = {1280, 720};
  value.device_generation = 7;
  return value;
}

presentation::SourceTicketV1 g_test_source_ticket{};

presentation::ImmutableFrameInputV1 frame(
    std::uint64_t frame_id, presentation::SourceTicketV1 ticket) {
  return {frame_id, 31, 7, 1001, 1002, 1003, 1, 50, {1280, 720}, ticket};
}

presentation::ImmutableFrameInputV1 frame(std::uint64_t frame_id) {
  return frame(frame_id, g_test_source_ticket);
}

presentation::SourceDescriptorV1 source() {
  return {31, 7, 1001, 1002, 1003, 1, 50, {1280, 720}};
}

presentation::SourceTicketResultV1 register_source(
    presentation::PresentationCreateResultV1 &created) {
  assert(created.session != nullptr);
  const auto result = created.session->register_source(source());
  assert(result.ok());
  g_test_source_ticket = result.ticket;
  return result;
}

struct Recorder final {
  std::size_t calls{};
  std::uint64_t last_frame{};
  presentation::HandleV1 last_destination{};
  bool accept{true};
};

bool record(void *context,
            const presentation::ImmutableFrameInputV1 &input,
            const presentation::RecordContextV1 &destination) noexcept {
  Recorder &recorder = *static_cast<Recorder *>(context);
  ++recorder.calls;
  recorder.last_frame = input.frame_id;
  recorder.last_destination = destination.destination_image;
  assert(destination.command_buffer != 0 &&
         destination.destination_image_view != 0);
  assert(destination.destination_extent.width != 0);
  return recorder.accept;
}

bool always_cancel(void *) noexcept { return true; }

std::int32_t dummy_surface_factory(
    void *, presentation::HandleV1, presentation::HandleV1,
    presentation::HandleV1 *) noexcept {
  return -1;
}

void policy_is_profiled_bounded_and_deterministic() {
  FakeDriver driver{};
  const auto cap = capability();
  auto consumer = presentation::choose_swapchain_plan_v1(
      cap, driver.support, config());
  assert(consumer.ok());
  assert(consumer.plan.surface_format ==
         (presentation::SurfaceFormatV1{50, 0}));
  assert(consumer.plan.present_mode == 2);
  assert(consumer.plan.image_count == 3);
  assert(consumer.plan.extent == (presentation::ExtentV1{1280, 720}));
  assert(consumer.plan.estimated_device_bytes == 1280U * 720U * 4U * 3U);
  assert(consumer.governed_budget_bytes ==
         cap.device_local_budget_bytes / 32U);

  auto prosumer_config = config();
  prosumer_config.profile =
      presentation::PresentationProfileV1::ProsumerHighRefresh;
  const auto prosumer = presentation::choose_swapchain_plan_v1(
      cap, driver.support, prosumer_config);
  assert(prosumer.ok());
  assert(prosumer.plan.present_mode == 1);
  assert(prosumer.governed_budget_bytes ==
         cap.device_local_budget_bytes / 16U);

  auto capped = config();
  capped.budget.scheduler_device_cap_bytes =
      consumer.plan.estimated_device_bytes - 1U;
  assert(presentation::choose_swapchain_plan_v1(cap, driver.support, capped)
             .error == presentation::PresentationErrorV1::ResourceBudgetExceeded);

  auto two_images = driver.support;
  two_images.capabilities.max_image_count = 2;
  assert(presentation::choose_swapchain_plan_v1(cap, two_images, config())
             .error == presentation::PresentationErrorV1::SurfaceUnsupported);
  auto no_fifo = driver.support;
  no_fifo.present_mode_count = 1;
  no_fifo.present_modes[0] = 0;
  assert(presentation::choose_swapchain_plan_v1(cap, no_fifo, config())
             .error ==
         presentation::PresentationErrorV1::NoCompatiblePresentMode);
  auto no_present_queue = driver.support;
  no_present_queue.queue_supports_present = false;
  assert(presentation::choose_swapchain_plan_v1(cap, no_present_queue, config())
             .error == presentation::PresentationErrorV1::SurfaceUnsupported);
  auto malformed_extents = driver.support;
  malformed_extents.capabilities.min_extent = {800, 600};
  malformed_extents.capabilities.max_extent = {640, 480};
  assert(presentation::choose_swapchain_plan_v1(
             cap, malformed_extents, config())
             .error == presentation::PresentationErrorV1::SurfaceQueryFailed);

  auto stale = cap;
  ++stale.device_generation;
  assert(presentation::choose_swapchain_plan_v1(stale, driver.support, config())
             .error ==
         presentation::PresentationErrorV1::InvalidCapabilityReceipt);
}

void lifecycle_is_triple_buffered_and_allocation_free_after_warmup() {
  FakeDriver driver{};
  {
    auto created = presentation::create_presentation_session_v1(
        dispatch(driver), capability(), config());
    assert(created.ok());
    register_source(created);
    assert(created.session->receipt().frames_in_flight == 3);
    assert(created.session->receipt().swapchain_image_count == 3);
    assert(created.session->receipt().canonical_state_unchanged);
    const std::size_t creations_after_warmup = driver.creations;
    const std::size_t receipt_warmup =
        created.session->receipt().warmup_object_creations;
    Recorder recorder{};
    for (std::uint64_t frame_id = 1; frame_id <= 6; ++frame_id) {
      const auto immutable = frame(frame_id);
      const auto before = immutable;
      const auto presented = created.session->present_frame(
          immutable, {record, &recorder});
      assert(presented.ok());
      assert(std::memcmp(&immutable, &before, sizeof(immutable)) == 0);
      assert(presented.image_index == (frame_id - 1U) % 3U);
    }
    assert(recorder.calls == 6);
    assert(driver.creations == creations_after_warmup);
    assert(created.session->receipt().warmup_object_creations == receipt_warmup);
    assert(created.session->receipt().steady_state_object_creations == 0);
    assert(driver.submitted_fences[0] != driver.submitted_fences[1]);
    assert(driver.submitted_fences[1] != driver.submitted_fences[2]);
    assert(driver.submitted_fences[0] == driver.submitted_fences[3]);
    assert(created.session->receipt().last_presented_frame == 6);

    const std::size_t submits_before = driver.submits;
    assert(created.session
               ->present_frame(frame(6), {record, &recorder})
               .error == presentation::PresentationErrorV1::StaleFrame);
    assert(created.session
               ->present_frame(frame(7), {record, &recorder},
                               {always_cancel, nullptr})
               .error == presentation::PresentationErrorV1::Cancelled);
    assert(driver.submits == submits_before);
  }
  assert(driver.live_objects == 0);
  assert(driver.creations == driver.destructions);
  assert(driver.surfaces_created == 1 && driver.surfaces_destroyed == 1);
}

void resize_and_minimize_recreate_without_surface_reownership() {
  FakeDriver driver{};
  {
    auto created = presentation::create_presentation_session_v1(
        dispatch(driver), capability(), config());
    assert(created.ok());
    register_source(created);
    const std::uint64_t surface_generation =
        created.session->receipt().surface_generation;
    assert(created.session->request_resize({0, 0}) ==
           presentation::PresentationErrorV1::ZeroExtent);
    assert(!created.session->ready());
    assert(created.session->recreate() ==
           presentation::PresentationErrorV1::ZeroExtent);
    assert(created.session->request_resize({1920, 1080}) ==
           presentation::PresentationErrorV1::None);
    assert(created.session->recreate() ==
           presentation::PresentationErrorV1::None);
    assert(created.session->ready());
    assert(created.session->receipt().plan.extent ==
           (presentation::ExtentV1{1920, 1080}));
    assert(created.session->receipt().surface_generation ==
           surface_generation + 1U);
    assert(driver.surfaces_created == 1);
    assert(driver.swapchains_created == 2);
    assert(driver.swapchains_destroyed == 1);
    assert(created.session->receipt().steady_state_object_creations == 0);
  }
  assert(driver.live_objects == 0);
}

void source_tickets_reject_missing_and_stale_publications() {
  FakeDriver driver{};
  auto created = presentation::create_presentation_session_v1(
      dispatch(driver), capability(), config());
  assert(created.ok());
  register_source(created);
  const auto first_ticket = created.session->register_source(source());
  assert(first_ticket.ok());

  auto missing = frame(1);
  missing.source_ticket = {};
  Recorder recorder{};
  assert(created.session->present_frame(missing, {record, &recorder}).error ==
         presentation::PresentationErrorV1::InvalidFrame);

  auto mismatched = frame(1);
  mismatched.source_generation = 32;
  assert(created.session
             ->present_frame(mismatched, {record, &recorder})
             .error == presentation::PresentationErrorV1::StaleSource);

  auto old_source = source();
  old_source.source_generation = 30;
  assert(created.session->register_source(old_source).error ==
         presentation::PresentationErrorV1::StaleSource);

  auto newer_source = source();
  newer_source.source_generation = 32;
  newer_source.source_image = 2001;
  const auto newer_ticket = created.session->register_source(newer_source);
  assert(newer_ticket.ok() && newer_ticket.ticket != first_ticket.ticket);
  g_test_source_ticket = newer_ticket.ticket;

  auto old_frame = frame(1, first_ticket.ticket);
  assert(created.session->present_frame(old_frame, {record, &recorder}).error ==
         presentation::PresentationErrorV1::StaleSource);

  auto newer_frame = frame(2);
  newer_frame.source_generation = newer_source.source_generation;
  newer_frame.source_image = newer_source.source_image;
  newer_frame.source_ticket = newer_ticket.ticket;
  assert(created.session->present_frame(newer_frame, {record, &recorder}).ok());
}

void actual_swapchain_count_is_rebudgeted_and_excess_is_rejected() {
  FakeDriver driver{};
  driver.reported_image_count = 4;
  {
    auto created = presentation::create_presentation_session_v1(
        dispatch(driver), capability(), config());
    assert(created.ok());
    assert(created.session->receipt().plan.image_count == 4);
    assert(created.session->receipt().plan.estimated_device_bytes ==
           1280U * 720U * 4U * 4U);
  }
  assert(driver.live_objects == 0);

  FakeDriver constrained_driver{};
  constrained_driver.reported_image_count = 4;
  auto constrained = config();
  constrained.budget.scheduler_device_cap_bytes = 1280U * 720U * 4U * 3U;
  {
    auto rejected = presentation::create_presentation_session_v1(
        dispatch(constrained_driver), capability(), constrained);
    assert(!rejected.ok());
    assert(rejected.error ==
           presentation::PresentationErrorV1::ResourceBudgetExceeded);
  }
  assert(constrained_driver.live_objects == 0);
  assert(constrained_driver.swapchains_created ==
         constrained_driver.swapchains_destroyed);
}

void surface_loss_and_generic_present_failures_recreate_fail_closed() {
  FakeDriver driver{};
  auto created = presentation::create_presentation_session_v1(
      dispatch(driver), capability(), config());
  assert(created.ok());
  register_source(created);
  Recorder recorder{};

  driver.present_result = presentation::DriverResultV1::SurfaceLost;
  const auto lost =
      created.session->present_frame(frame(1), {record, &recorder});
  assert(lost.error == presentation::PresentationErrorV1::SurfaceLost);
  assert(lost.recreate_required && lost.submitted && !lost.presented);
  assert(created.session->receipt().state ==
         presentation::LifecycleStateV1::RecreatePending);
  driver.zero_surface = true;
  assert(created.session->recreate() ==
         presentation::PresentationErrorV1::SurfaceCreationFailed);
  assert(!created.session->ready());
  driver.zero_surface = false;
  driver.present_result = presentation::DriverResultV1::Success;
  assert(created.session->recreate() == presentation::PresentationErrorV1::None);
  assert(created.session->ready());
  assert(driver.surfaces_created == 3 && driver.surfaces_destroyed == 1);
  assert(created.session->present_frame(frame(2), {record, &recorder}).ok());

  driver.present_result = presentation::DriverResultV1::Failed;
  const auto failed =
      created.session->present_frame(frame(3), {record, &recorder});
  assert(failed.error == presentation::PresentationErrorV1::SubmissionFailed);
  assert(failed.recreate_required && failed.submitted && !failed.presented);
  assert(!created.session->ready());
}

void out_of_date_suboptimal_deadline_and_device_loss_fail_closed() {
  Recorder recorder{};
  {
    FakeDriver driver{};
    auto created = presentation::create_presentation_session_v1(
        dispatch(driver), capability(), config());
    register_source(created);
    driver.acquire_result = presentation::DriverResultV1::OutOfDate;
    const auto result =
        created.session->present_frame(frame(1), {record, &recorder});
    assert(result.error == presentation::PresentationErrorV1::ResizeRequired);
    assert(result.recreate_required && !result.submitted && !result.presented);
    assert(driver.submits == 0);
  }
  {
    FakeDriver driver{};
    auto created = presentation::create_presentation_session_v1(
        dispatch(driver), capability(), config());
    register_source(created);
    driver.present_result = presentation::DriverResultV1::Suboptimal;
    const auto result =
        created.session->present_frame(frame(1), {record, &recorder});
    assert(result.error == presentation::PresentationErrorV1::Suboptimal);
    assert(result.submitted && result.presented && result.recreate_required);
    assert(!created.session->ready());
  }
  {
    FakeDriver driver{};
    auto created = presentation::create_presentation_session_v1(
        dispatch(driver), capability(), config());
    register_source(created);
    driver.wait_result = presentation::DriverResultV1::Timeout;
    const auto result =
        created.session->present_frame(frame(1), {record, &recorder});
    assert(result.error == presentation::PresentationErrorV1::DeadlineExceeded);
    assert(!result.submitted && !result.presented);
  }
  {
    FakeDriver driver{};
    auto created = presentation::create_presentation_session_v1(
        dispatch(driver), capability(), config());
    register_source(created);
    driver.submit_result = presentation::DriverResultV1::DeviceLost;
    const auto result =
        created.session->present_frame(frame(1), {record, &recorder});
    assert(result.error == presentation::PresentationErrorV1::DeviceLost);
    assert(created.session->receipt().state ==
           presentation::LifecycleStateV1::Lost);
    assert(created.session->receipt().canonical_state_unchanged);
    assert(created.session
               ->present_frame(frame(2), {record, &recorder})
               .error == presentation::PresentationErrorV1::DeviceLost);
  }
}

void recorder_failure_and_invalid_runtime_context_are_negative_controls() {
  FakeDriver driver{};
  auto created = presentation::create_presentation_session_v1(
      dispatch(driver), capability(), config());
  register_source(created);
  Recorder recorder{};
  recorder.accept = false;
  const auto failed =
      created.session->present_frame(frame(1), {record, &recorder});
  assert(failed.error == presentation::PresentationErrorV1::RecordFailed);
  assert(failed.recreate_required && !failed.submitted && !failed.presented);
  assert(created.session->receipt().canonical_state_unchanged);

  presentation::VulkanDeviceContextV1 invalid{};
  invalid.capability = capability();
  const auto dynamic =
      presentation::create_dynamic_vulkan_presentation_driver_v1(invalid);
  assert(!dynamic.ok());
  assert(dynamic.error ==
         presentation::PresentationErrorV1::InvalidCapabilityReceipt);

  presentation::VulkanDeviceContextV1 missing_queue_capability{};
  missing_queue_capability.instance = 1;
  missing_queue_capability.physical_device = 2;
  missing_queue_capability.device = 3;
  missing_queue_capability.queue = 4;
  missing_queue_capability.queue_family = capability().queue_family;
  missing_queue_capability.capability = capability();
  missing_queue_capability.surface_factory.create = dummy_surface_factory;
  const auto queue_failure =
      presentation::create_dynamic_vulkan_presentation_driver_v1(
          missing_queue_capability);
  assert(!queue_failure.ok());
  assert(queue_failure.error ==
         presentation::PresentationErrorV1::InvalidQueueCapability);

  auto unguarded = dispatch(driver);
  unguarded.lifetime_guard.reset();
  const auto lifetime_failure = presentation::create_presentation_session_v1(
      unguarded, capability(), config());
  assert(!lifetime_failure.ok());
  assert(lifetime_failure.error ==
         presentation::PresentationErrorV1::InvalidConfiguration);
}

} // namespace

int main() {
  policy_is_profiled_bounded_and_deterministic();
  lifecycle_is_triple_buffered_and_allocation_free_after_warmup();
  resize_and_minimize_recreate_without_surface_reownership();
  source_tickets_reject_missing_and_stale_publications();
  actual_swapchain_count_is_rebudgeted_and_excess_is_rejected();
  surface_loss_and_generic_present_failures_recreate_fail_closed();
  out_of_date_suboptimal_deadline_and_device_loss_fail_closed();
  recorder_failure_and_invalid_runtime_context_are_negative_controls();
  std::cout << "Vulkan presentation/swapchain v1 host contracts passed\n";
  return 0;
}
