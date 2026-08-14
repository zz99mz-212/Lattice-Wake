#include "render/backends/vulkan/window_direct/v1/window_direct_v1.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <new>
#include <string_view>
#include <type_traits>

using namespace latticewake;
using namespace latticewake::render;
namespace direct =
    latticewake::render::backends::vulkan::window_direct::v1;

namespace {
std::atomic<std::size_t> g_allocations{};
}

void *operator new(std::size_t size) {
  g_allocations.fetch_add(1, std::memory_order_relaxed);
  if (void *value = std::malloc(size))
    return value;
  throw std::bad_alloc{};
}

void operator delete(void *value) noexcept { std::free(value); }
void operator delete(void *value, std::size_t) noexcept { std::free(value); }

namespace {

projection::ProjectedPointV1 point(std::int64_t x, std::int64_t y,
                                   std::int64_t z) {
  projection::ProjectedPointV1 result{};
  result.visible[0].whole = x;
  result.visible[1].whole = y;
  result.visible[2].whole = z;
  return result;
}

scene3d::Scene3dFrameV1 make_frame() {
  scene3d::Scene3dFrameV1 value{};
  value.source_generation = 31;
  value.simulation_tick = 43;
  value.canonical_state_hash = 47;
  value.projection_hash = 53;
  value.selected_frame.camera_id = 59;
  value.selected_frame.camera_revision = 61;
  value.segment_count = 1;
  value.segments[0].segment_id = 101;
  value.segments[0].endpoint_a = point(-8, -4, 0);
  value.segments[0].endpoint_b = point(8, 4, 2);
  value.actor_count = 1;
  value.actors[0].actor_id = 201;
  value.actors[0].actor_type_id = 1;
  value.actors[0].position = point(0, 0, 1);
  return value;
}

scene3d::Scene3dFrameV1 make_capacity_frame() {
  scene3d::Scene3dFrameV1 value = make_frame();
  value.segment_count = value.segments.size();
  for (std::size_t index = 0; index < value.segment_count; ++index) {
    value.segments[index].segment_id = 10'000U + index;
    value.segments[index].endpoint_a =
        point(static_cast<std::int64_t>(index % 16U) - 8,
              static_cast<std::int64_t>((index / 16U) % 16U) - 8, 0);
    value.segments[index].endpoint_b =
        point(static_cast<std::int64_t>(index % 16U) - 7,
              static_cast<std::int64_t>((index / 16U) % 16U) - 7, 1);
  }
  value.actor_count = value.actors.size();
  for (std::size_t index = 0; index < value.actor_count; ++index) {
    value.actors[index].actor_id = 20'000U + index;
    value.actors[index].actor_type_id = (index % 3U) + 1U;
    value.actors[index].position =
        point(static_cast<std::int64_t>(index % 16U) - 8,
              static_cast<std::int64_t>((index / 16U) % 8U) - 4, 1);
  }
  value.cue_count = value.cues.size();
  for (std::size_t index = 0; index < value.cue_count; ++index) {
    value.cues[index].cue_id = 30'000U + index;
    value.cues[index].cue_type_id = (index % 4U) + 1U;
    value.cues[index].position =
        point(static_cast<std::int64_t>(index % 16U) - 8,
              static_cast<std::int64_t>((index / 16U) % 16U) - 8, 2);
  }
  value.portal_preview_count = value.portal_previews.size();
  for (std::size_t index = 0; index < value.portal_preview_count; ++index) {
    value.portal_previews[index].preview_id = 40'000U + index;
    value.portal_previews[index].risk_basis_points =
        static_cast<std::uint32_t>(index * 100U);
    value.portal_previews[index].source =
        point(static_cast<std::int64_t>(index % 8U) - 4,
              static_cast<std::int64_t>((index / 8U) % 8U) - 4, 3);
  }
  return value;
}

core::ExecutableGraphV2 make_graph() {
  const std::array resources{
      core::GraphResourceV2{0, 4096, 256, true, false, false},
      core::GraphResourceV2{1, 8192, 256, false, false, true},
      core::GraphResourceV2{2, 8192, 256, false, true, false},
  };
  const std::array<core::GraphPassIdV2, 0> none{};
  const std::array first_uses{
      core::GraphUseV2{0, core::StageComputeV2, core::AccessShaderReadV2,
                       core::ResourceLayoutV2::ShaderRead},
      core::GraphUseV2{1, core::StageComputeV2, core::AccessShaderWriteV2,
                       core::ResourceLayoutV2::General},
  };
  const std::array dependencies{core::GraphPassIdV2{0}};
  const std::array second_uses{
      core::GraphUseV2{1, core::StageComputeV2, core::AccessShaderReadV2,
                       core::ResourceLayoutV2::ShaderRead},
      core::GraphUseV2{2, core::StageComputeV2, core::AccessShaderWriteV2,
                       core::ResourceLayoutV2::General},
  };
  const std::array passes{
      core::GraphPassV2{0, core::QueueClassV2::Compute, none, first_uses},
      core::GraphPassV2{1, core::QueueClassV2::Compute, dependencies,
                        second_uses},
  };
  const auto compiled = core::compile_render_graph_v2(resources, passes);
  assert(compiled.ok());
  return compiled.graph;
}

platform::lpal::CapabilityReceiptV1 capability() {
  platform::lpal::CapabilityReceiptV1 value{};
  value.backend = platform::lpal::BackendV1::Vulkan;
  value.available = true;
  value.loader_attempted = true;
  value.dynamic_rendering = true;
  value.synchronization2 = true;
  value.timeline_semaphore = true;
  value.storage_image_rgba8 = true;
  value.storage_image_r32_uint = true;
  value.robust_buffer_access = true;
  value.loader_api_version = (1U << 22U) | (3U << 12U);
  value.device_api_version = value.loader_api_version;
  value.vendor_id = 0x1002;
  value.device_id = 0x73ff;
  value.driver_version = 1;
  value.queue_family = 2;
  value.device_generation = 7;
  value.device_local_budget_bytes = UINT64_C(8) * 1024U * 1024U * 1024U;
  value.host_visible_budget_bytes = UINT64_C(512) * 1024U * 1024U;
  value.shader_module_hash = UINT64_C(0xa11ce55e);
  value.device_uuid[0] = 1;
  value.device_name = "Host proposal fixture";
  value.driver_name = "not-a-vulkan-device-claim";
  value.driver_info = "test-only admission";
  assert(platform::lpal::validate_capability_receipt_v1(value).ok());
  return value;
}

direct::DirectConfigV1 config() {
  direct::DirectConfigV1 value{};
  value.surface.device_generation = 7;
  value.surface.surface_generation = 11;
  value.surface.extent = {640, 360};
  value.surface.format = 50;
  value.surface.color_space = 0;
  value.surface.image_count = 3;
  value.surface.image_usage = 0x18U;
  value.surface.present_layout = 1'000'001'002U;
  return value;
}

direct::UnverifiedDirectDriverProposalV1 proposal(
    const platform::lpal::CapabilityReceiptV1 &capability_value,
    std::uint64_t parity_hash) {
  direct::UnverifiedDirectDriverProposalV1 value{};
  value.capability_receipt_hash =
      platform::lpal::validate_capability_receipt_v1(capability_value)
          .receipt_hash;
  value.device_generation = capability_value.device_generation;
  value.shader_module_hash = capability_value.shader_module_hash;
  value.pipeline_identity_hash = 0x1234;
  value.descriptor_layout_identity_hash = 0x5678;
  value.destination_format = 50;
  value.record_capacity = core::kMaximumScenePacketRecordsV1;
  value.upload_capacity_bytes = core::kMaximumScenePacketRecordsV1 *
                                sizeof(core::ScenePacketRecordV1);
  value.persistent_device_bytes = 8U * 1024U * 1024U;
  value.persistent_host_bytes = 1U * 1024U * 1024U;
  value.api_object_creations_after_warmup = 19;
  value.warmup_gpu_hash = parity_hash;
  value.warmup_cpu_hash = parity_hash;
  value.persistent_resources = true;
  value.warmup_sealed = true;
  value.exact_warmup_parity = true;
  value.steady_state_readback_disabled = true;
  value.direct_swapchain_recording = true;
  return value;
}

enum class FakeMode {
  Exact,
  ObjectCounterForgery,
  PersistentMemoryForgery,
  Readback,
  WrongHash,
  ReentrantDeviceLost,
  DeviceLost,
  OutOfDate,
};

struct FakeDriver final {
  std::uint64_t now{1'000};
  std::uint64_t step{100};
  std::size_t calls{};
  std::size_t expected_object_count{19};
  std::size_t persistent_device_bytes{8U * 1024U * 1024U};
  std::size_t persistent_host_bytes{1U * 1024U * 1024U};
  FakeMode mode{FakeMode::Exact};
  direct::DirectRecordRequestV1 last{};
  direct::DirectWindowRecorderV1 *recorder{};
  direct::DirectErrorV1 reentrant_error{direct::DirectErrorV1::None};
  std::shared_ptr<const void> lifetime{std::make_shared<int>(1)};
};

std::uint64_t now_ns(void *context) noexcept {
  auto &driver = *static_cast<FakeDriver *>(context);
  const std::uint64_t result = driver.now;
  driver.now += driver.step;
  return result;
}

direct::DriverRecordResultV1 record(
    void *context, const direct::DirectRecordRequestV1 &request) noexcept {
  auto &driver = *static_cast<FakeDriver *>(context);
  ++driver.calls;
  driver.last = request;
  direct::DriverRecordResultV1 result{};
  result.status = direct::DriverRecordStatusV1::Success;
  result.frame_id = request.identity.frame_id;
  result.source_generation = request.identity.source_generation;
  result.simulation_tick = request.identity.simulation_tick;
  result.canonical_state_hash = request.identity.canonical_state_hash;
  result.projection_hash = request.identity.projection_hash;
  result.packet_hash = request.identity.packet_hash;
  result.graph_hash = request.identity.graph_hash;
  result.camera_id = request.identity.camera_id;
  result.camera_revision = request.identity.camera_revision;
  result.device_generation = request.identity.device_generation;
  result.surface_generation = request.identity.surface_generation;
  result.acquire_serial = request.destination.acquire_serial;
  result.command_buffer = request.destination.command_buffer;
  result.destination_image = request.destination.image;
  result.destination_image_view = request.destination.image_view;
  result.destination_image_index = request.destination.image_index;
  result.destination_format = request.destination.format;
  result.destination_initial_layout = request.destination.initial_layout;
  result.destination_extent = request.destination.extent;
  result.accessibility_mode = request.accessibility_mode;
  result.record_count = static_cast<std::uint32_t>(request.records.size());
  result.dispatch_x = request.dispatch_x;
  result.dispatch_y = request.dispatch_y;
  result.dispatch_z = request.dispatch_z;
  result.final_layout = request.final_layout;
  result.uploaded_record_bytes = request.records.size_bytes();
  result.api_object_creations_before = driver.expected_object_count;
  result.api_object_creations_after = driver.expected_object_count;
  result.persistent_device_bytes_after = driver.persistent_device_bytes;
  result.persistent_host_bytes_after = driver.persistent_host_bytes;
  result.records_bound = true;
  result.destination_transition_recorded = true;
  result.admitted_pipeline_bound = true;
  result.identity_constants_recorded = true;
  result.dispatch_recorded = true;
  result.present_transition_recorded = true;
  switch (driver.mode) {
  case FakeMode::Exact:
    break;
  case FakeMode::ObjectCounterForgery:
    ++result.api_object_creations_before;
    ++result.api_object_creations_after;
    break;
  case FakeMode::PersistentMemoryForgery:
    ++result.persistent_device_bytes_after;
    break;
  case FakeMode::Readback:
    result.host_readback_bytes = 4;
    break;
  case FakeMode::WrongHash:
    ++result.graph_hash;
    break;
  case FakeMode::ReentrantDeviceLost:
    assert(driver.recorder != nullptr);
    driver.reentrant_error = driver.recorder->notify_device_lost();
    break;
  case FakeMode::DeviceLost:
    result.status = direct::DriverRecordStatusV1::DeviceLost;
    break;
  case FakeMode::OutOfDate:
    result.status = direct::DriverRecordStatusV1::OutOfDate;
    break;
  }
  return result;
}

direct::DirectRecordDriverV1 dispatch(FakeDriver &driver) {
  return {&driver, record, now_ns, driver.lifetime};
}

direct::DerivedFrameIdentityV1 identity(
    const core::ScenePacketV1 &packet,
    const core::ExecutableGraphV2 &graph, std::uint64_t frame_id) {
  const auto &header = packet.header();
  return {frame_id,
          header.source_generation,
          header.simulation_tick,
          header.canonical_state_hash,
          header.projection_hash,
          header.packet_hash,
          graph.plan_hash,
          header.camera_id,
          header.camera_revision,
          7,
          11};
}

direct::AcquiredSwapchainImageV1 destination(std::uint64_t serial,
                                              std::uint32_t index = 0) {
  return {1001 + serial,
          2001 + serial,
          3001 + serial,
          index,
          50,
          0,
          {640, 360},
          serial,
          7,
          11};
}

struct Inputs final {
  platform::lpal::CapabilityReceiptV1 capability_value{};
  direct::DirectConfigV1 config_value{};
  direct::UnverifiedDirectDriverProposalV1 proposal_value{};
};

Inputs inputs(std::uint64_t parity_hash) {
  Inputs result{};
  result.capability_value = capability();
  result.config_value = config();
  result.proposal_value = proposal(result.capability_value, parity_hash);
  return result;
}

direct::DirectCreateResultV1 create_admitted(FakeDriver &driver,
                                              const Inputs &values) {
  const auto admission = direct::issue_test_only_direct_driver_admission_v1(
      values.capability_value, values.proposal_value, values.config_value);
  return direct::create_direct_window_recorder_v1(
      dispatch(driver), values.capability_value, values.proposal_value,
      &admission, values.config_value);
}

void production_admission_is_fail_closed(std::uint64_t parity_hash) {
  static_assert(!std::is_default_constructible_v<direct::DirectDriverAdmissionV1>);
  FakeDriver driver{};
  const Inputs values = inputs(parity_hash);
  auto missing = direct::create_direct_window_recorder_v1(
      dispatch(driver), values.capability_value, values.proposal_value, nullptr,
      values.config_value);
  assert(!missing.ok());
  assert(missing.error == direct::DirectErrorV1::AdmissionUnavailable);
  assert(driver.calls == 0);

  const auto admission = direct::issue_test_only_direct_driver_admission_v1(
      values.capability_value, values.proposal_value, values.config_value);
  auto changed = values.proposal_value;
  ++changed.pipeline_identity_hash;
  auto forged = direct::create_direct_window_recorder_v1(
      dispatch(driver), values.capability_value, changed, &admission,
      values.config_value);
  assert(!forged.ok());
  assert(forged.error == direct::DirectErrorV1::InvalidAdmission);
}

void proposal_and_budgets_fail_closed(std::uint64_t parity_hash) {
  FakeDriver driver{};
  Inputs values = inputs(parity_hash);
  values.proposal_value.exact_warmup_parity = false;
  const auto invalid_admission =
      direct::issue_test_only_direct_driver_admission_v1(
          values.capability_value, values.proposal_value, values.config_value);
  auto invalid = direct::create_direct_window_recorder_v1(
      dispatch(driver), values.capability_value, values.proposal_value,
      &invalid_admission, values.config_value);
  assert(invalid.error == direct::DirectErrorV1::InvalidDriverProposal);

  values = inputs(parity_hash);
  values.config_value.budget.scheduler_device_cap_bytes =
      values.proposal_value.persistent_device_bytes - 1U;
  const auto budget_admission = direct::issue_test_only_direct_driver_admission_v1(
      values.capability_value, values.proposal_value, values.config_value);
  auto over_budget = direct::create_direct_window_recorder_v1(
      dispatch(driver), values.capability_value, values.proposal_value,
      &budget_admission, values.config_value);
  assert(over_budget.error == direct::DirectErrorV1::ResourceBudgetExceeded);

  values = inputs(parity_hash);
  values.capability_value.device_generation = 8;
  const auto bad_cap_admission =
      direct::issue_test_only_direct_driver_admission_v1(
          values.capability_value, values.proposal_value, values.config_value);
  auto bad_capability = direct::create_direct_window_recorder_v1(
      dispatch(driver), values.capability_value, values.proposal_value,
      &bad_cap_admission, values.config_value);
  assert(bad_capability.error ==
         direct::DirectErrorV1::InvalidCapabilityReceipt);
}

void exact_identity_records_without_allocation(
    const core::ScenePacketV1 &packet, const core::ExecutableGraphV2 &graph,
    std::uint64_t parity_hash) {
  FakeDriver driver{};
  const Inputs values = inputs(parity_hash);
  auto created = create_admitted(driver, values);
  assert(created.ok());
  assert(created.recorder->receipt().governed_device_budget_bytes ==
         values.capability_value.device_local_budget_bytes / 64U);
  assert(created.recorder->receipt().governed_host_budget_bytes ==
         values.capability_value.host_visible_budget_bytes / 128U);
  const std::size_t allocations_before =
      g_allocations.load(std::memory_order_relaxed);
  auto frame = created.recorder->record(packet, graph, identity(packet, graph, 1),
                                        destination(1), {10'000});
  const std::size_t allocations_after =
      g_allocations.load(std::memory_order_relaxed);
  assert(frame.ok());
  assert(allocations_before == allocations_after);
  assert(frame.host_readback_bytes == 0);
  assert(frame.explicit_allocations_before == frame.explicit_allocations_after);
  assert(driver.calls == 1);
  assert(driver.last.frame_slot == 0);
  assert(driver.last.dispatch_x == 80 && driver.last.dispatch_y == 45 &&
         driver.last.dispatch_z == 1);
  assert(driver.last.records.data() == packet.records().data());
  assert(driver.last.destination.image == destination(1).image);
  assert(created.recorder->receipt().canonical_state_unchanged);
  assert(created.recorder->retire(frame.lease,
                                  direct::RetirementStatusV1::Complete) ==
         direct::DirectErrorV1::None);
  assert(created.recorder->receipt().frames_in_flight == 0);
}

void prepared_workload_is_session_and_packet_bound(
    const core::ScenePacketV1 &packet, const core::ExecutableGraphV2 &graph,
    std::uint64_t parity_hash) {
  FakeDriver first_driver{};
  FakeDriver second_driver{};
  auto first = create_admitted(first_driver, inputs(parity_hash));
  auto second = create_admitted(second_driver, inputs(parity_hash));
  assert(first.ok() && second.ok());
  const auto prepared = first.recorder->prepare_workload(packet, graph);
  assert(prepared.ok());
  assert(first.recorder->receipt().preflight_validation_calls == 1);

  const std::size_t allocations_before =
      g_allocations.load(std::memory_order_relaxed);
  const auto frame = first.recorder->record_prepared(
      packet, prepared.workload, identity(packet, graph, 1), destination(1),
      {10'000});
  const std::size_t allocations_after =
      g_allocations.load(std::memory_order_relaxed);
  assert(frame.ok());
  assert(allocations_before == allocations_after);

  const auto cross_session = second.recorder->record_prepared(
      packet, prepared.workload, identity(packet, graph, 1), destination(1),
      {10'000});
  assert(cross_session.error == direct::DirectErrorV1::InvalidWorkload);
  assert(second_driver.calls == 0);

  const direct::PreparedWorkloadV1 default_constructed{};
  const auto default_token = first.recorder->record_prepared(
      packet, default_constructed, identity(packet, graph, 1), destination(1),
      {10'000});
  assert(default_token.error == direct::DirectErrorV1::InvalidWorkload);
  assert(first_driver.calls == 1);

  const auto rebuilt = core::build_scene_packet_v1(
      make_frame(), scene3d::ResolutionTier::Performance, scene3d::Camera3d{});
  assert(rebuilt.ok() && rebuilt.packet.get() != &packet);
  const auto different_packet = first.recorder->record_prepared(
      *rebuilt.packet, prepared.workload,
      identity(*rebuilt.packet, graph, 1), destination(1), {10'000});
  assert(different_packet.error == direct::DirectErrorV1::InvalidWorkload);
  assert(first_driver.calls == 1);

  auto invalid_graph = graph;
  ++invalid_graph.plan_hash;
  const auto rejected_preflight =
      second.recorder->prepare_workload(packet, invalid_graph);
  assert(rejected_preflight.error == direct::DirectErrorV1::InvalidWorkload);
  assert(second_driver.calls == 0);
  assert(first.recorder->retire(frame.lease,
                                direct::RetirementStatusV1::Complete) ==
         direct::DirectErrorV1::None);
}

void bad_identity_destination_cancel_and_deadline_do_not_call_driver(
    const core::ScenePacketV1 &packet, const core::ExecutableGraphV2 &graph,
    std::uint64_t parity_hash) {
  FakeDriver driver{};
  const Inputs values = inputs(parity_hash);
  auto created = create_admitted(driver, values);
  assert(created.ok());
  auto bad_identity = identity(packet, graph, 1);
  ++bad_identity.canonical_state_hash;
  assert(created.recorder
             ->record(packet, graph, bad_identity, destination(1), {10'000})
             .error == direct::DirectErrorV1::InvalidFrameIdentity);
  auto bad_destination = destination(1);
  ++bad_destination.surface_generation;
  assert(created.recorder
             ->record(packet, graph, identity(packet, graph, 1),
                      bad_destination, {10'000})
             .error == direct::DirectErrorV1::InvalidDestination);
  const auto cancel = [](void *) noexcept { return true; };
  assert(created.recorder
             ->record(packet, graph, identity(packet, graph, 1), destination(1),
                      {10'000}, {cancel, nullptr})
             .error == direct::DirectErrorV1::Cancelled);
  driver.now = 20'000;
  assert(created.recorder
             ->record(packet, graph, identity(packet, graph, 1), destination(1),
                      {10'000})
             .error == direct::DirectErrorV1::DeadlineExceeded);
  assert(driver.calls == 0);
}

struct ReentrantCancellation final {
  direct::DirectWindowRecorderV1 *recorder{};
  const core::ScenePacketV1 *packet{};
  const core::ExecutableGraphV2 *graph{};
  direct::DerivedFrameIdentityV1 frame_identity{};
  direct::AcquiredSwapchainImageV1 acquired{};
  std::size_t calls{};
  direct::DirectErrorV1 nested_error{direct::DirectErrorV1::None};
};

bool attempt_reentry(void *context) noexcept {
  auto &value = *static_cast<ReentrantCancellation *>(context);
  ++value.calls;
  if (value.calls == 1) {
    value.nested_error =
        value.recorder
            ->record(*value.packet, *value.graph, value.frame_identity,
                     value.acquired, {10'000})
            .error;
  }
  return false;
}

void callback_reentry_is_deterministic_backpressure(
    const core::ScenePacketV1 &packet, const core::ExecutableGraphV2 &graph,
    std::uint64_t parity_hash) {
  FakeDriver driver{};
  auto created = create_admitted(driver, inputs(parity_hash));
  assert(created.ok());
  ReentrantCancellation cancellation{created.recorder.get(),
                                     &packet,
                                     &graph,
                                     identity(packet, graph, 1),
                                     destination(1)};
  const auto result = created.recorder->record(
      packet, graph, cancellation.frame_identity, cancellation.acquired,
      {10'000}, {attempt_reentry, &cancellation});
  assert(result.ok());
  assert(cancellation.calls == 2);
  assert(cancellation.nested_error == direct::DirectErrorV1::Backpressure);
  assert(driver.calls == 1);

  FakeDriver lifecycle_driver{};
  lifecycle_driver.mode = FakeMode::ReentrantDeviceLost;
  auto lifecycle_created =
      create_admitted(lifecycle_driver, inputs(parity_hash));
  assert(lifecycle_created.ok());
  lifecycle_driver.recorder = lifecycle_created.recorder.get();
  const auto lifecycle_result = lifecycle_created.recorder->record(
      packet, graph, identity(packet, graph, 1), destination(1), {10'000});
  assert(lifecycle_result.ok());
  assert(lifecycle_driver.reentrant_error == direct::DirectErrorV1::Backpressure);
  assert(lifecycle_created.recorder->receipt().state ==
         direct::DirectLifecycleV1::Ready);
}

void ring_order_is_deterministic_and_completion_is_not_authority(
    const core::ScenePacketV1 &packet, const core::ExecutableGraphV2 &graph,
    std::uint64_t parity_hash) {
  FakeDriver driver{};
  auto created = create_admitted(driver, inputs(parity_hash));
  assert(created.ok());
  std::array<direct::DirectFrameReceiptV1, 3> frames{};
  for (std::size_t index = 0; index < frames.size(); ++index) {
    if (index == 1) {
      auto duplicate = destination(99, 0);
      duplicate.image = destination(1, 0).image;
      const auto rejected = created.recorder->record(
          packet, graph, identity(packet, graph, 2), duplicate, {100'000});
      assert(rejected.error == direct::DirectErrorV1::Backpressure);
    }
    frames[index] = created.recorder->record(
        packet, graph, identity(packet, graph, index + 1),
        destination(index + 1, static_cast<std::uint32_t>(index)), {100'000});
    assert(frames[index].ok());
    assert(frames[index].lease.slot == index);
  }
  assert(created.recorder->receipt().frames_in_flight == 3);
  assert(created.recorder->retire(frames[1].lease,
                                  direct::RetirementStatusV1::Complete) ==
         direct::DirectErrorV1::None);
  auto deterministic_pressure = created.recorder->record(
      packet, graph, identity(packet, graph, 4), destination(4), {100'000});
  assert(deterministic_pressure.error == direct::DirectErrorV1::Backpressure);
  assert(created.recorder->retire(frames[0].lease,
                                  direct::RetirementStatusV1::Complete) ==
         direct::DirectErrorV1::None);
  auto fourth = created.recorder->record(packet, graph,
                                         identity(packet, graph, 4),
                                         destination(4), {100'000});
  assert(fourth.ok() && fourth.lease.slot == 0);
  auto stale = fourth.lease;
  ++stale.opaque;
  assert(created.recorder->retire(stale,
                                  direct::RetirementStatusV1::Complete) ==
         direct::DirectErrorV1::StaleLease);
}

void coherent_forged_telemetry_is_rejected(
    const core::ScenePacketV1 &packet, const core::ExecutableGraphV2 &graph,
    std::uint64_t parity_hash) {
  for (const FakeMode mode : {FakeMode::ObjectCounterForgery,
                              FakeMode::PersistentMemoryForgery,
                              FakeMode::Readback, FakeMode::WrongHash}) {
    FakeDriver driver{};
    driver.mode = mode;
    auto created = create_admitted(driver, inputs(parity_hash));
    assert(created.ok());
    const auto rejected = created.recorder->record(
        packet, graph, identity(packet, graph, 1), destination(1), {10'000});
    assert(rejected.error == direct::DirectErrorV1::DriverContractViolation);
    assert(created.recorder->receipt().state ==
           direct::DirectLifecycleV1::RecreatePending);
    assert(!created.recorder->ready());
  }
}

void resize_surface_and_device_loss_are_generation_terminal(
    const core::ScenePacketV1 &packet, const core::ExecutableGraphV2 &graph,
    std::uint64_t parity_hash) {
  {
    FakeDriver driver{};
    driver.mode = FakeMode::OutOfDate;
    auto created = create_admitted(driver, inputs(parity_hash));
    const auto result = created.recorder->record(
        packet, graph, identity(packet, graph, 1), destination(1), {10'000});
    assert(result.error == direct::DirectErrorV1::ResizeRequired);
    assert(created.recorder->receipt().state ==
           direct::DirectLifecycleV1::RecreatePending);
  }
  {
    FakeDriver driver{};
    driver.mode = FakeMode::DeviceLost;
    auto created = create_admitted(driver, inputs(parity_hash));
    const auto result = created.recorder->record(
        packet, graph, identity(packet, graph, 1), destination(1), {10'000});
    assert(result.error == direct::DirectErrorV1::DeviceLost);
    assert(created.recorder->receipt().state ==
           direct::DirectLifecycleV1::DeviceLost);
  }
  {
    FakeDriver driver{};
    auto created = create_admitted(driver, inputs(parity_hash));
    const auto prepared = created.recorder->prepare_workload(packet, graph);
    assert(prepared.ok());
    const auto active = created.recorder->record(
        packet, graph, identity(packet, graph, 1), destination(1), {10'000});
    assert(active.ok());
    assert(created.recorder->request_resize({800, 600}) ==
           direct::DirectErrorV1::ResizeRequired);
    assert(!created.recorder->ready());
    assert(created.recorder
               ->record_prepared(packet, prepared.workload,
                                 identity(packet, graph, 2), destination(2),
                                 {10'000})
               .error == direct::DirectErrorV1::ResizeRequired);
    assert(created.recorder->receipt().frames_in_flight == 1);
    assert(created.recorder->retire(active.lease,
                                    direct::RetirementStatusV1::Complete) ==
           direct::DirectErrorV1::None);
    assert(created.recorder->receipt().frames_in_flight == 0);
  }
  {
    FakeDriver driver{};
    auto created = create_admitted(driver, inputs(parity_hash));
    assert(created.recorder->notify_surface_lost() ==
           direct::DirectErrorV1::SurfaceLost);
    assert(created.recorder->notify_device_lost() ==
           direct::DirectErrorV1::DeviceLost);
  }
}

template <std::size_t SampleCount>
void host_contract_benchmark(const core::ScenePacketV1 &packet,
                             const core::ExecutableGraphV2 &graph,
                             std::uint64_t parity_hash,
                             std::string_view label) {
  FakeDriver driver{};
  driver.step = 1;
  auto created = create_admitted(driver, inputs(parity_hash));
  assert(created.ok());
  std::array<std::uint64_t, SampleCount> samples{};
  for (std::size_t index = 0; index < samples.size(); ++index) {
    const auto started = std::chrono::steady_clock::now();
    const auto frame = created.recorder->record(
        packet, graph, identity(packet, graph, index + 1),
        destination(index + 1, static_cast<std::uint32_t>(index % 3U)),
        {UINT64_MAX});
    samples[index] = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - started)
            .count());
    assert(frame.ok());
    assert(created.recorder->retire(frame.lease,
                                    direct::RetirementStatusV1::Complete) ==
           direct::DirectErrorV1::None);
  }
  std::sort(samples.begin(), samples.end());
  std::cout << "window_direct_host_contract_only mode=prepare-plus-record profile="
            << label
            << " records=" << packet.records().size()
            << " samples=" << SampleCount
            << " p50_ns=" << samples[SampleCount / 2]
            << " p95_ns=" << samples[(SampleCount * 95U) / 100U]
            << " p99_ns=" << samples[(SampleCount * 99U) / 100U]
            << " allocations="
            << created.recorder->receipt().steady_state_allocation_attempts
            << " readback_bytes="
            << created.recorder->receipt().steady_state_readback_bytes << '\n';
}

template <std::size_t SampleCount>
void prepared_host_contract_benchmark(const core::ScenePacketV1 &packet,
                                      const core::ExecutableGraphV2 &graph,
                                      std::uint64_t parity_hash,
                                      std::string_view label) {
  FakeDriver driver{};
  driver.step = 1;
  auto created = create_admitted(driver, inputs(parity_hash));
  assert(created.ok());
  const auto prepared = created.recorder->prepare_workload(packet, graph);
  assert(prepared.ok());
  std::array<std::uint64_t, SampleCount> samples{};
  for (std::size_t index = 0; index < samples.size(); ++index) {
    const auto started = std::chrono::steady_clock::now();
    const auto frame = created.recorder->record_prepared(
        packet, prepared.workload, identity(packet, graph, index + 1),
        destination(index + 1, static_cast<std::uint32_t>(index % 3U)),
        {UINT64_MAX});
    samples[index] = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - started)
            .count());
    assert(frame.ok());
    assert(created.recorder->retire(frame.lease,
                                    direct::RetirementStatusV1::Complete) ==
           direct::DirectErrorV1::None);
  }
  std::sort(samples.begin(), samples.end());
  std::cout << "window_direct_host_contract_only mode=prepared-record profile="
            << label << " records=" << packet.records().size()
            << " samples=" << SampleCount
            << " p50_ns=" << samples[SampleCount / 2]
            << " p95_ns=" << samples[(SampleCount * 95U) / 100U]
            << " p99_ns=" << samples[(SampleCount * 99U) / 100U]
            << " allocations="
            << created.recorder->receipt().steady_state_allocation_attempts
            << " readback_bytes="
            << created.recorder->receipt().steady_state_readback_bytes << '\n';
}

}  // namespace

int main() {
  const auto built = core::build_scene_packet_v1(
      make_frame(), scene3d::ResolutionTier::Performance, scene3d::Camera3d{});
  assert(built.ok());
  const core::ExecutableGraphV2 graph = make_graph();
  const std::uint64_t parity_hash =
      direct::procedural_cpu_reference_hash_v1(*built.packet, graph);
  assert(parity_hash != 0);
  const auto actor = built.packet->records()[1];
  const auto sample = direct::procedural_cpu_reference_pixel_v1(
      *built.packet, graph, static_cast<std::uint32_t>(actor.x0),
      static_cast<std::uint32_t>(actor.y0));
  assert(sample.ok() && sample.rgba == actor.rgba);
  const auto capacity_built = core::build_scene_packet_v1(
      make_capacity_frame(), scene3d::ResolutionTier::Performance,
      scene3d::Camera3d{});
  assert(capacity_built.ok());
  assert(capacity_built.packet->records().size() ==
         scene3d::kMaximumSceneRecords);

  production_admission_is_fail_closed(parity_hash);
  proposal_and_budgets_fail_closed(parity_hash);
  exact_identity_records_without_allocation(*built.packet, graph, parity_hash);
  prepared_workload_is_session_and_packet_bound(*built.packet, graph,
                                                 parity_hash);
  bad_identity_destination_cancel_and_deadline_do_not_call_driver(
      *built.packet, graph, parity_hash);
  callback_reentry_is_deterministic_backpressure(*built.packet, graph,
                                                  parity_hash);
  ring_order_is_deterministic_and_completion_is_not_authority(
      *built.packet, graph, parity_hash);
  coherent_forged_telemetry_is_rejected(*built.packet, graph, parity_hash);
  resize_surface_and_device_loss_are_generation_terminal(*built.packet, graph,
                                                         parity_hash);
  host_contract_benchmark<1000>(*built.packet, graph, parity_hash,
                                "small-host-fixture");
  host_contract_benchmark<128>(*capacity_built.packet, graph, parity_hash,
                               "max-current-scene-envelope");
  prepared_host_contract_benchmark<1000>(
      *capacity_built.packet, graph, parity_hash,
      "max-current-scene-envelope");
  std::cout << "window_direct_v1_test: PASS (test-only admission; no live Vulkan "
               "or SDL claim)\n";
  return 0;
}
