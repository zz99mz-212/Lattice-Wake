#include "arena/window_present_v1.h"

#include <cassert>
#include <cstdint>
#include <cstring>
#include <iostream>

namespace {

struct FakePlatform final {
  uint32_t creates = 0U;
  uint32_t destroys = 0U;
  bool fail_create = false;
  bool throw_create = false;
  bool throw_destroy = false;
  bool reenter = false;
  arena_window_present_owner_handle_v1 owner = 0U;
  arena_result reentrant_result = ARENA_RESULT_OK;
  uint64_t next_ticket = 100U;
};

uint32_t ARENA_WINDOW_PRESENT_CALLBACK_V1 create_surface(
    void* raw, uint64_t token, uint64_t generation, uint32_t width,
    uint32_t height, uint64_t* out_ticket) {
  auto& fake = *static_cast<FakePlatform*>(raw);
  assert(token != 0U && generation != 0U && width != 0U && height != 0U);
  ++fake.creates;
  if (fake.reenter) {
    fake.reentrant_result =
        arena_window_present_owner_notify_device_lost_v1(fake.owner);
  }
  if (fake.throw_create) throw 7;
  if (fake.fail_create) return 0U;
  *out_ticket = ++fake.next_ticket;
  return 1U;
}

void ARENA_WINDOW_PRESENT_CALLBACK_V1 destroy_surface(void* raw,
                                                      uint64_t ticket) {
  auto& fake = *static_cast<FakePlatform*>(raw);
  assert(ticket != 0U);
  ++fake.destroys;
  if (fake.reenter) {
    fake.reentrant_result =
        arena_window_present_owner_notify_device_lost_v1(fake.owner);
  }
  if (fake.throw_destroy) throw 9;
}

arena_window_present_owner_config_v1 config(FakePlatform& fake) {
  return {.struct_size = sizeof(arena_window_present_owner_config_v1),
          .abi_version = ARENA_WINDOW_PRESENT_ABI_VERSION_V1,
          .platform = {.struct_size = sizeof(arena_window_present_platform_v1),
                       .abi_version = ARENA_WINDOW_PRESENT_ABI_VERSION_V1,
                       .context = &fake,
                       .create_surface = create_surface,
                       .destroy_surface = destroy_surface},
          .maximum_width = 3840U,
          .maximum_height = 2160U,
          .maximum_frames_in_flight = 2U,
          .reserved_must_be_zero = 0U};
}

arena_window_present_window_v1 window(uint64_t generation = 1U,
                                      uint32_t minimized = 0U) {
  return {.struct_size = sizeof(arena_window_present_window_v1),
          .abi_version = ARENA_WINDOW_PRESENT_ABI_VERSION_V1,
          .native_window_token = 44U,
          .native_window_generation = generation,
          .width = 1920U,
          .height = 1080U,
          .minimized = minimized,
          .reserved_must_be_zero = 0U};
}

arena_window_present_frame_v1 frame(uint64_t window_generation = 1U,
                                    uint64_t source_generation = 7U,
                                    uint64_t sequence = 1U) {
  return {.struct_size = sizeof(arena_window_present_frame_v1),
          .abi_version = ARENA_WINDOW_PRESENT_ABI_VERSION_V1,
          .native_window_generation = window_generation,
          .source_generation = source_generation,
          .frame_sequence = sequence,
          .cancellation_requested = 0U,
          .reserved_must_be_zero = 0U};
}

void expect_unchanged(const arena_window_present_receipt_v1& before,
                      const arena_window_present_receipt_v1& after) {
  assert(std::memcmp(&before, &after, sizeof(before)) == 0);
}

}  // namespace

int main() {
  arena_window_present_capabilities_v1 capabilities{};
  assert(arena_window_present_get_capabilities_v1(&capabilities) == ARENA_RESULT_OK);
  assert(capabilities.struct_size == sizeof(capabilities));
  assert(capabilities.direct_recording_source_ticket_available == 0U);
  assert((capabilities.feature_flags & ARENA_WINDOW_PRESENT_FEATURE_CPU_UPLOAD_REQUIRED_V1) != 0U);

  FakePlatform fake{};
  auto owner_config = config(fake);
  arena_window_present_owner_handle_v1 owner = 0U;
  assert(arena_window_present_owner_create_v1(&owner_config, &owner) == ARENA_RESULT_OK);
  assert(owner != 0U);
  fake.owner = owner;
  auto bad_config = owner_config;
  bad_config.abi_version = 99U;
  arena_window_present_owner_handle_v1 untouched_handle = UINT64_C(0xfeed);
  assert(arena_window_present_owner_create_v1(&bad_config, &untouched_handle) == ARENA_RESULT_UNSUPPORTED_ABI_VERSION);
  assert(untouched_handle == UINT64_C(0xfeed));
  auto invalid_window = window();
  assert(arena_window_present_owner_bind_window_v1(UINT64_C(1), &invalid_window) == ARENA_RESULT_INVALID_HANDLE);
  auto wrong_window_version = window();
  wrong_window_version.abi_version = 2U;
  assert(arena_window_present_owner_bind_window_v1(owner, &wrong_window_version) == ARENA_RESULT_UNSUPPORTED_ABI_VERSION);
  auto malformed_window = window();
  malformed_window.reserved_must_be_zero = 1U;
  assert(arena_window_present_owner_bind_window_v1(owner, &malformed_window) == ARENA_RESULT_INVALID_ARGUMENT);

  // Registry capacity is fixed and additional slots are no-window owners.
  arena_window_present_owner_handle_v1 extras[3]{};
  for (auto& extra : extras) {
    assert(arena_window_present_owner_create_v1(&owner_config, &extra) == ARENA_RESULT_OK);
  }
  arena_window_present_owner_handle_v1 capacity_sentinel = UINT64_C(0xbeef);
  assert(arena_window_present_owner_create_v1(&owner_config, &capacity_sentinel) == ARENA_RESULT_HANDLE_CAPACITY_EXHAUSTED);
  assert(capacity_sentinel == UINT64_C(0xbeef));
  for (const auto extra : extras) {
    assert(arena_window_present_owner_destroy_v1(extra) == ARENA_RESULT_OK);
  }

  auto first_window = window();
  assert(arena_window_present_owner_bind_window_v1(owner, &first_window) == ARENA_RESULT_OK);
  assert(fake.creates == 1U);
  arena_window_present_receipt_v1 receipt{};
  auto initial_frame = frame();
  assert(arena_window_present_owner_present_v1(owner, &initial_frame, &receipt) == ARENA_RESULT_OK);
  assert(receipt.direct_recorded == 0U && receipt.cpu_upload_required == 1U);

  // Cancellation and every rejected input leave a caller output byte-identical.
  arena_window_present_receipt_v1 sentinel{};
  std::memset(&sentinel, 0xa5, sizeof(sentinel));
  const auto before = sentinel;
  auto cancelled = frame();
  cancelled.cancellation_requested = 1U;
  assert(arena_window_present_owner_present_v1(owner, &cancelled, &sentinel) == ARENA_RESULT_RENDER_CANCELLED);
  expect_unchanged(before, sentinel);
  auto stale_frame = frame(1U, 6U, 2U);
  assert(arena_window_present_owner_present_v1(owner, &stale_frame, &sentinel) == ARENA_RESULT_RENDER_SOURCE_CHANGED);
  expect_unchanged(before, sentinel);
  auto wrong_frame_version = frame();
  wrong_frame_version.abi_version = 2U;
  assert(arena_window_present_owner_present_v1(owner, &wrong_frame_version, &sentinel) == ARENA_RESULT_UNSUPPORTED_ABI_VERSION);
  expect_unchanged(before, sentinel);
  auto malformed_frame = frame();
  malformed_frame.reserved_must_be_zero = 1U;
  assert(arena_window_present_owner_present_v1(owner, &malformed_frame, &sentinel) == ARENA_RESULT_INVALID_ARGUMENT);
  expect_unchanged(before, sentinel);
  auto duplicate_frame = frame(1U, 8U, 1U);
  assert(arena_window_present_owner_present_v1(owner, &duplicate_frame, &sentinel) == ARENA_RESULT_RENDER_SOURCE_CHANGED);
  expect_unchanged(before, sentinel);

  // Resize destroys the old host surface, fences old window/frame generations,
  // and only resumes after a deliberate recreate.
  auto resized = window(2U);
  resized.width = 2560U;
  resized.height = 1440U;
  assert(arena_window_present_owner_resize_v1(owner, &resized) == ARENA_RESULT_OK);
  assert(fake.destroys == 1U);
  auto old_window_frame = frame(1U, 9U, 2U);
  assert(arena_window_present_owner_present_v1(owner, &old_window_frame, &sentinel) == ARENA_RESULT_RENDER_SOURCE_CHANGED);
  expect_unchanged(before, sentinel);
  assert(arena_window_present_owner_recreate_surface_v1(owner) == ARENA_RESULT_OK);
  assert(fake.creates == 2U);
  auto fresh_frame = frame(2U, 9U, 1U);
  assert(arena_window_present_owner_present_v1(owner, &fresh_frame, &receipt) == ARENA_RESULT_OK);
  assert(receipt.surface_generation == 2U);

  // Minimize never creates a surface; restoring via a newer generation does.
  auto minimized = window(3U, 1U);
  assert(arena_window_present_owner_resize_v1(owner, &minimized) == ARENA_RESULT_OK);
  assert(fake.destroys == 2U);
  auto minimized_frame = frame(3U, 10U, 1U);
  assert(arena_window_present_owner_present_v1(owner, &minimized_frame, &sentinel) == ARENA_RESULT_RENDER_SOURCE_CHANGED);
  auto restored = window(4U);
  assert(arena_window_present_owner_resize_v1(owner, &restored) == ARENA_RESULT_OK);
  assert(arena_window_present_owner_recreate_surface_v1(owner) == ARENA_RESULT_OK);
  assert(fake.creates == 3U);

  assert(arena_window_present_owner_notify_device_lost_v1(owner) == ARENA_RESULT_OK);
  assert(fake.destroys == 3U);
  auto lost_frame = frame(4U, 11U, 1U);
  assert(arena_window_present_owner_present_v1(owner, &lost_frame, &sentinel) == ARENA_RESULT_RENDER_SOURCE_CHANGED);
  fake.fail_create = true;
  assert(arena_window_present_owner_recreate_surface_v1(owner) == ARENA_RESULT_RENDER_REJECTED);
  fake.fail_create = false;
  assert(arena_window_present_owner_recreate_surface_v1(owner) == ARENA_RESULT_OK);
  assert(fake.creates == 5U);

  // Callbacks run after the registry lock is released. Reentry is rejected
  // deterministically rather than deadlocking, while the outer operation
  // still completes. This also tests a second device-loss/recovery cycle.
  fake.reenter = true;
  assert(arena_window_present_owner_notify_device_lost_v1(owner) == ARENA_RESULT_OK);
  assert(fake.reentrant_result == ARENA_RESULT_RENDER_REJECTED);
  assert(arena_window_present_owner_recreate_surface_v1(owner) == ARENA_RESULT_OK);
  assert(fake.reentrant_result == ARENA_RESULT_RENDER_REJECTED);
  fake.reenter = false;

  // An exception cannot cross the C ABI. It becomes a fail-closed internal
  // error, retaining the borrowed window for a later release/recovery.
  assert(arena_window_present_owner_notify_device_lost_v1(owner) == ARENA_RESULT_OK);
  fake.throw_create = true;
  assert(arena_window_present_owner_recreate_surface_v1(owner) == ARENA_RESULT_INTERNAL_FAILURE);
  fake.throw_create = false;
  assert(arena_window_present_owner_recreate_surface_v1(owner) == ARENA_RESULT_OK);
  fake.throw_destroy = true;
  assert(arena_window_present_owner_notify_device_lost_v1(owner) == ARENA_RESULT_INTERNAL_FAILURE);
  assert(arena_window_present_owner_release_window_v1(owner, 44U, 4U) == ARENA_RESULT_INTERNAL_FAILURE);
  fake.throw_destroy = false;
  // Failed teardown retains the opaque ticket, so recreation is forbidden
  // until a later successful destroy proves the host resource is gone.
  assert(arena_window_present_owner_recreate_surface_v1(owner) == ARENA_RESULT_RENDER_REJECTED);
  assert(arena_window_present_owner_notify_device_lost_v1(owner) == ARENA_RESULT_OK);
  assert(arena_window_present_owner_recreate_surface_v1(owner) == ARENA_RESULT_OK);

  // Destroying a borrowed window while still bound, or destroying its owner,
  // is rejected. Release is the mandatory teardown-before-window transition.
  assert(arena_window_present_owner_window_will_destroy_v1(owner, 44U, 4U) == ARENA_RESULT_RENDER_REJECTED);
  assert(arena_window_present_owner_destroy_v1(owner) == ARENA_RESULT_RENDER_REJECTED);
  assert(arena_window_present_owner_release_window_v1(owner, 44U, 4U) == ARENA_RESULT_OK);
  assert(fake.destroys == 9U);
  assert(arena_window_present_owner_window_will_destroy_v1(owner, 44U, 4U) == ARENA_RESULT_RENDER_SOURCE_CHANGED);
  assert(arena_window_present_owner_destroy_v1(owner) == ARENA_RESULT_OK);
  auto destroyed_frame = frame(4U, 12U, 1U);
  assert(arena_window_present_owner_present_v1(owner, &destroyed_frame, &sentinel) == ARENA_RESULT_INVALID_HANDLE);
  expect_unchanged(before, sentinel);

  // Slot reuse gets a new generation; the destroyed owner remains stale.
  arena_window_present_owner_handle_v1 reused = 0U;
  assert(arena_window_present_owner_create_v1(&owner_config, &reused) == ARENA_RESULT_OK);
  assert(reused != owner);
  assert(arena_window_present_owner_destroy_v1(owner) == ARENA_RESULT_INVALID_HANDLE);
  assert(arena_window_present_owner_destroy_v1(reused) == ARENA_RESULT_OK);

  std::cout << "window presentation owner v1 tests passed\n";
  return 0;
}
