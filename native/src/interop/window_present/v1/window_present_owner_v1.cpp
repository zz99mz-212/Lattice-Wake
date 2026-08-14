#include "interop/window_present/v1/window_present_owner_v1.hpp"

#include <array>
#include <cstdint>
#include <mutex>

namespace {

constexpr uint32_t kHandleGenerationShift = 32U;

struct Owner final {
  uint32_t generation = 1U;
  uint32_t slot_index = 0U;
  uint64_t callback_epoch = 0U;
  bool live = false;
  bool attached = false;
  bool callback_in_flight = false;
  arena_window_present_platform_v1 platform{};
  uint32_t maximum_width = 0U;
  uint32_t maximum_height = 0U;
  uint32_t maximum_frames_in_flight = 0U;
  uint64_t window_token = 0U;
  uint64_t window_generation = 0U;
  uint64_t surface_ticket = 0U;
  uint64_t surface_generation = 0U;
  uint64_t last_source_generation = 0U;
  uint64_t last_frame_sequence = 0U;
  uint32_t width = 0U;
  uint32_t height = 0U;
  uint32_t state = ARENA_WINDOW_PRESENT_STATE_EMPTY_V1;
};

enum class CallbackKind : uint32_t { Create, Destroy };

struct CallbackTask final {
  CallbackKind kind{};
  arena_window_present_platform_v1 platform{};
  uint32_t slot_index = 0U;
  uint32_t owner_generation = 0U;
  uint64_t callback_epoch = 0U;
  uint64_t native_window_token = 0U;
  uint64_t native_window_generation = 0U;
  uint64_t surface_ticket = 0U;
  uint32_t width = 0U;
  uint32_t height = 0U;
};

struct CallbackResult final {
  bool completed = false;
  bool threw = false;
  uint64_t surface_ticket = 0U;
};

std::array<Owner, ARENA_WINDOW_PRESENT_MAXIMUM_OWNERS_V1> g_owners{};
std::mutex g_owners_mutex{};
thread_local uint32_t g_platform_callback_depth = 0U;

class PlatformCallbackScope final {
 public:
  PlatformCallbackScope() noexcept { ++g_platform_callback_depth; }
  ~PlatformCallbackScope() { --g_platform_callback_depth; }
  PlatformCallbackScope(const PlatformCallbackScope&) = delete;
  PlatformCallbackScope& operator=(const PlatformCallbackScope&) = delete;
};

[[nodiscard]] bool called_from_platform_callback() noexcept {
  return g_platform_callback_depth != 0U;
}

[[nodiscard]] bool valid_struct(uint32_t supplied, size_t expected) noexcept {
  return supplied == expected;
}

[[nodiscard]] bool valid_version(uint32_t version) noexcept {
  return version == ARENA_WINDOW_PRESENT_ABI_VERSION_V1;
}

[[nodiscard]] bool valid_extent(uint32_t width, uint32_t height,
                                const Owner& owner) noexcept {
  return width > 0U && height > 0U && width <= owner.maximum_width &&
         height <= owner.maximum_height;
}

[[nodiscard]] arena_result validate_window(
    const arena_window_present_window_v1& window, const Owner& owner) noexcept {
  if (!valid_struct(window.struct_size, sizeof(window))) {
    return ARENA_RESULT_INVALID_STRUCT_SIZE;
  }
  if (!valid_version(window.abi_version)) {
    return ARENA_RESULT_UNSUPPORTED_ABI_VERSION;
  }
  if (window.native_window_token == 0U || window.native_window_generation == 0U ||
      window.reserved_must_be_zero != 0U || window.minimized > 1U ||
      (window.minimized == 0U && !valid_extent(window.width, window.height, owner))) {
    return ARENA_RESULT_INVALID_ARGUMENT;
  }
  return ARENA_RESULT_OK;
}

[[nodiscard]] uint64_t make_handle(size_t index, uint32_t generation) noexcept {
  return (static_cast<uint64_t>(generation) << kHandleGenerationShift) |
         static_cast<uint64_t>(index + 1U);
}

[[nodiscard]] Owner* find_owner(
    arena_window_present_owner_handle_v1 handle) noexcept {
  const uint32_t raw_index = static_cast<uint32_t>(handle);
  const uint32_t generation =
      static_cast<uint32_t>(handle >> kHandleGenerationShift);
  if (raw_index == 0U || raw_index > g_owners.size() || generation == 0U) {
    return nullptr;
  }
  Owner& owner = g_owners[raw_index - 1U];
  return owner.live && owner.generation == generation ? &owner : nullptr;
}

[[nodiscard]] arena_result stable_owner(Owner* owner) noexcept {
  if (owner == nullptr) return ARENA_RESULT_INVALID_HANDLE;
  return owner->callback_in_flight ? ARENA_RESULT_RENDER_REJECTED
                                   : ARENA_RESULT_OK;
}

void clear_attachment(Owner& owner) noexcept {
  owner.attached = false;
  owner.window_token = 0U;
  owner.window_generation = 0U;
  owner.surface_ticket = 0U;
  owner.width = 0U;
  owner.height = 0U;
  owner.state = ARENA_WINDOW_PRESENT_STATE_EMPTY_V1;
  owner.last_source_generation = 0U;
  owner.last_frame_sequence = 0U;
}

[[nodiscard]] CallbackTask begin_create_locked(Owner& owner) noexcept {
  owner.callback_in_flight = true;
  ++owner.callback_epoch;
  if (owner.callback_epoch == 0U) ++owner.callback_epoch;
  return {.kind = CallbackKind::Create,
          .platform = owner.platform,
          .slot_index = owner.slot_index,
          .owner_generation = owner.generation,
          .callback_epoch = owner.callback_epoch,
          .native_window_token = owner.window_token,
          .native_window_generation = owner.window_generation,
          .width = owner.width,
          .height = owner.height};
}

[[nodiscard]] CallbackTask begin_destroy_locked(Owner& owner) noexcept {
  owner.callback_in_flight = true;
  ++owner.callback_epoch;
  if (owner.callback_epoch == 0U) ++owner.callback_epoch;
  return {.kind = CallbackKind::Destroy,
          .platform = owner.platform,
          .slot_index = owner.slot_index,
          .owner_generation = owner.generation,
          .callback_epoch = owner.callback_epoch,
          .surface_ticket = owner.surface_ticket};
}

[[nodiscard]] CallbackResult run_callback(const CallbackTask& task) noexcept {
  CallbackResult result{};
  PlatformCallbackScope scope{};
  try {
    if (task.kind == CallbackKind::Create) {
      uint64_t ticket = 0U;
      if (task.platform.create_surface(task.platform.context,
                                       task.native_window_token,
                                       task.native_window_generation,
                                       task.width, task.height, &ticket) != 0U &&
          ticket != 0U) {
        result.completed = true;
        result.surface_ticket = ticket;
      }
    } else {
      task.platform.destroy_surface(task.platform.context, task.surface_ticket);
      result.completed = true;
    }
  } catch (...) {
    result.threw = true;
  }
  return result;
}

[[nodiscard]] Owner* complete_callback_locked(const CallbackTask& task) noexcept {
  if (task.slot_index >= g_owners.size()) return nullptr;
  Owner& owner = g_owners[task.slot_index];
  if (!owner.live || owner.generation != task.owner_generation ||
      !owner.callback_in_flight || owner.callback_epoch != task.callback_epoch) {
    return nullptr;
  }
  owner.callback_in_flight = false;
  return &owner;
}

[[nodiscard]] arena_result callback_entry_guard() noexcept {
  return called_from_platform_callback() ? ARENA_RESULT_RENDER_REJECTED
                                         : ARENA_RESULT_OK;
}

}  // namespace

extern "C" arena_result arena_window_present_get_capabilities_v1(
    arena_window_present_capabilities_v1* out_capabilities) {
  if (callback_entry_guard() != ARENA_RESULT_OK) return ARENA_RESULT_RENDER_REJECTED;
  if (out_capabilities == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
  arena_window_present_capabilities_v1 candidate{};
  candidate.struct_size = sizeof(candidate);
  candidate.abi_version = ARENA_WINDOW_PRESENT_ABI_VERSION_V1;
  candidate.feature_flags = ARENA_WINDOW_PRESENT_FEATURE_BORROWED_WINDOW_V1 |
                            ARENA_WINDOW_PRESENT_FEATURE_GENERATION_FENCING_V1 |
                            ARENA_WINDOW_PRESENT_FEATURE_DEVICE_LOSS_RECOVERY_V1 |
                            ARENA_WINDOW_PRESENT_FEATURE_CPU_UPLOAD_REQUIRED_V1;
  candidate.maximum_owners = ARENA_WINDOW_PRESENT_MAXIMUM_OWNERS_V1;
  candidate.maximum_width = ARENA_WINDOW_PRESENT_MAXIMUM_WIDTH_V1;
  candidate.maximum_height = ARENA_WINDOW_PRESENT_MAXIMUM_HEIGHT_V1;
  candidate.maximum_frames_in_flight =
      ARENA_WINDOW_PRESENT_MAXIMUM_FRAMES_IN_FLIGHT_V1;
  candidate.direct_recording_source_ticket_available = 0U;
  *out_capabilities = candidate;
  return ARENA_RESULT_OK;
}

extern "C" arena_result arena_window_present_owner_create_v1(
    const arena_window_present_owner_config_v1* config,
    arena_window_present_owner_handle_v1* out_owner) {
  if (callback_entry_guard() != ARENA_RESULT_OK) return ARENA_RESULT_RENDER_REJECTED;
  if (config == nullptr || out_owner == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
  if (!valid_struct(config->struct_size, sizeof(*config)) ||
      !valid_struct(config->platform.struct_size, sizeof(config->platform))) {
    return ARENA_RESULT_INVALID_STRUCT_SIZE;
  }
  if (!valid_version(config->abi_version) ||
      !valid_version(config->platform.abi_version)) {
    return ARENA_RESULT_UNSUPPORTED_ABI_VERSION;
  }
  if (config->platform.create_surface == nullptr ||
      config->platform.destroy_surface == nullptr || config->maximum_width == 0U ||
      config->maximum_height == 0U ||
      config->maximum_width > ARENA_WINDOW_PRESENT_MAXIMUM_WIDTH_V1 ||
      config->maximum_height > ARENA_WINDOW_PRESENT_MAXIMUM_HEIGHT_V1 ||
      config->maximum_frames_in_flight == 0U ||
      config->maximum_frames_in_flight >
          ARENA_WINDOW_PRESENT_MAXIMUM_FRAMES_IN_FLIGHT_V1 ||
      config->reserved_must_be_zero != 0U) {
    return ARENA_RESULT_INVALID_ARGUMENT;
  }
  std::lock_guard<std::mutex> lock(g_owners_mutex);
  for (size_t index = 0; index < g_owners.size(); ++index) {
    Owner& owner = g_owners[index];
    if (owner.live) continue;
    const uint32_t saved_generation = owner.generation == 0U ? 1U : owner.generation;
    owner = Owner{};
    owner.generation = saved_generation;
    owner.slot_index = static_cast<uint32_t>(index);
    owner.live = true;
    owner.platform = config->platform;
    owner.maximum_width = config->maximum_width;
    owner.maximum_height = config->maximum_height;
    owner.maximum_frames_in_flight = config->maximum_frames_in_flight;
    *out_owner = make_handle(index, owner.generation);
    return ARENA_RESULT_OK;
  }
  return ARENA_RESULT_HANDLE_CAPACITY_EXHAUSTED;
}

extern "C" arena_result arena_window_present_owner_bind_window_v1(
    arena_window_present_owner_handle_v1 handle,
    const arena_window_present_window_v1* window) {
  if (callback_entry_guard() != ARENA_RESULT_OK) return ARENA_RESULT_RENDER_REJECTED;
  if (window == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
  CallbackTask task{};
  {
    std::lock_guard<std::mutex> lock(g_owners_mutex);
    Owner* owner = find_owner(handle);
    const arena_result owner_result = stable_owner(owner);
    if (owner_result != ARENA_RESULT_OK) return owner_result;
    const arena_result window_result = validate_window(*window, *owner);
    if (window_result != ARENA_RESULT_OK) return window_result;
    if (owner->attached) return ARENA_RESULT_RENDER_REJECTED;
    owner->attached = true;
    owner->window_token = window->native_window_token;
    owner->window_generation = window->native_window_generation;
    owner->width = window->width;
    owner->height = window->height;
    owner->state = window->minimized != 0U
                       ? ARENA_WINDOW_PRESENT_STATE_MINIMIZED_V1
                       : ARENA_WINDOW_PRESENT_STATE_RESIZE_PENDING_V1;
    if (window->minimized != 0U) return ARENA_RESULT_OK;
    task = begin_create_locked(*owner);
  }
  const CallbackResult callback = run_callback(task);
  std::lock_guard<std::mutex> lock(g_owners_mutex);
  Owner* owner = complete_callback_locked(task);
  if (owner == nullptr) return ARENA_RESULT_INTERNAL_FAILURE;
  if (!callback.completed) {
    owner->surface_ticket = 0U;
    owner->state = ARENA_WINDOW_PRESENT_STATE_DEVICE_LOST_V1;
    return callback.threw ? ARENA_RESULT_INTERNAL_FAILURE : ARENA_RESULT_RENDER_REJECTED;
  }
  owner->surface_ticket = callback.surface_ticket;
  ++owner->surface_generation;
  if (owner->surface_generation == 0U) ++owner->surface_generation;
  owner->state = ARENA_WINDOW_PRESENT_STATE_READY_V1;
  return ARENA_RESULT_OK;
}

extern "C" arena_result arena_window_present_owner_resize_v1(
    arena_window_present_owner_handle_v1 handle,
    const arena_window_present_window_v1* window) {
  if (callback_entry_guard() != ARENA_RESULT_OK) return ARENA_RESULT_RENDER_REJECTED;
  if (window == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
  CallbackTask task{};
  {
    std::lock_guard<std::mutex> lock(g_owners_mutex);
    Owner* owner = find_owner(handle);
    const arena_result owner_result = stable_owner(owner);
    if (owner_result != ARENA_RESULT_OK) return owner_result;
    const arena_result window_result = validate_window(*window, *owner);
    if (window_result != ARENA_RESULT_OK) return window_result;
    if (!owner->attached || owner->window_token != window->native_window_token ||
        window->native_window_generation <= owner->window_generation) {
      return ARENA_RESULT_RENDER_SOURCE_CHANGED;
    }
    if (owner->surface_ticket == 0U) {
      owner->window_generation = window->native_window_generation;
      owner->width = window->width;
      owner->height = window->height;
      owner->last_source_generation = 0U;
      owner->last_frame_sequence = 0U;
      owner->state = window->minimized != 0U
                         ? ARENA_WINDOW_PRESENT_STATE_MINIMIZED_V1
                         : ARENA_WINDOW_PRESENT_STATE_RESIZE_PENDING_V1;
      return ARENA_RESULT_OK;
    }
    task = begin_destroy_locked(*owner);
  }
  const CallbackResult callback = run_callback(task);
  std::lock_guard<std::mutex> lock(g_owners_mutex);
  Owner* owner = complete_callback_locked(task);
  if (owner == nullptr) return ARENA_RESULT_INTERNAL_FAILURE;
  if (!callback.completed) {
    owner->state = ARENA_WINDOW_PRESENT_STATE_DEVICE_LOST_V1;
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
  owner->surface_ticket = 0U;
  owner->window_generation = window->native_window_generation;
  owner->width = window->width;
  owner->height = window->height;
  owner->last_source_generation = 0U;
  owner->last_frame_sequence = 0U;
  owner->state = window->minimized != 0U ? ARENA_WINDOW_PRESENT_STATE_MINIMIZED_V1
                                         : ARENA_WINDOW_PRESENT_STATE_RESIZE_PENDING_V1;
  return ARENA_RESULT_OK;
}

extern "C" arena_result arena_window_present_owner_recreate_surface_v1(
    arena_window_present_owner_handle_v1 handle) {
  if (callback_entry_guard() != ARENA_RESULT_OK) return ARENA_RESULT_RENDER_REJECTED;
  CallbackTask task{};
  {
    std::lock_guard<std::mutex> lock(g_owners_mutex);
    Owner* owner = find_owner(handle);
    const arena_result owner_result = stable_owner(owner);
    if (owner_result != ARENA_RESULT_OK) return owner_result;
    if (!owner->attached || owner->state == ARENA_WINDOW_PRESENT_STATE_MINIMIZED_V1 ||
        owner->state == ARENA_WINDOW_PRESENT_STATE_READY_V1 ||
        owner->surface_ticket != 0U) {
      return ARENA_RESULT_RENDER_REJECTED;
    }
    task = begin_create_locked(*owner);
  }
  const CallbackResult callback = run_callback(task);
  std::lock_guard<std::mutex> lock(g_owners_mutex);
  Owner* owner = complete_callback_locked(task);
  if (owner == nullptr) return ARENA_RESULT_INTERNAL_FAILURE;
  if (!callback.completed) {
    owner->state = ARENA_WINDOW_PRESENT_STATE_DEVICE_LOST_V1;
    return callback.threw ? ARENA_RESULT_INTERNAL_FAILURE : ARENA_RESULT_RENDER_REJECTED;
  }
  owner->surface_ticket = callback.surface_ticket;
  ++owner->surface_generation;
  if (owner->surface_generation == 0U) ++owner->surface_generation;
  owner->state = ARENA_WINDOW_PRESENT_STATE_READY_V1;
  return ARENA_RESULT_OK;
}

extern "C" arena_result arena_window_present_owner_notify_device_lost_v1(
    arena_window_present_owner_handle_v1 handle) {
  if (callback_entry_guard() != ARENA_RESULT_OK) return ARENA_RESULT_RENDER_REJECTED;
  CallbackTask task{};
  {
    std::lock_guard<std::mutex> lock(g_owners_mutex);
    Owner* owner = find_owner(handle);
    const arena_result owner_result = stable_owner(owner);
    if (owner_result != ARENA_RESULT_OK) return owner_result;
    if (!owner->attached) return ARENA_RESULT_RENDER_REJECTED;
    if (owner->surface_ticket == 0U) {
      owner->state = ARENA_WINDOW_PRESENT_STATE_DEVICE_LOST_V1;
      return ARENA_RESULT_OK;
    }
    task = begin_destroy_locked(*owner);
  }
  const CallbackResult callback = run_callback(task);
  std::lock_guard<std::mutex> lock(g_owners_mutex);
  Owner* owner = complete_callback_locked(task);
  if (owner == nullptr) return ARENA_RESULT_INTERNAL_FAILURE;
  owner->state = ARENA_WINDOW_PRESENT_STATE_DEVICE_LOST_V1;
  // A failed destroy leaves the opaque ticket intact. The host must retry a
  // destroy through device-loss/release before it can recreate or release the
  // borrowed window; clearing it would forge teardown success.
  if (!callback.completed) return ARENA_RESULT_INTERNAL_FAILURE;
  owner->surface_ticket = 0U;
  return ARENA_RESULT_OK;
}

extern "C" arena_result arena_window_present_owner_release_window_v1(
    arena_window_present_owner_handle_v1 handle, uint64_t token,
    uint64_t generation) {
  if (callback_entry_guard() != ARENA_RESULT_OK) return ARENA_RESULT_RENDER_REJECTED;
  CallbackTask task{};
  {
    std::lock_guard<std::mutex> lock(g_owners_mutex);
    Owner* owner = find_owner(handle);
    const arena_result owner_result = stable_owner(owner);
    if (owner_result != ARENA_RESULT_OK) return owner_result;
    if (!owner->attached || token != owner->window_token ||
        generation != owner->window_generation) {
      return ARENA_RESULT_RENDER_SOURCE_CHANGED;
    }
    if (owner->surface_ticket == 0U) {
      clear_attachment(*owner);
      return ARENA_RESULT_OK;
    }
    task = begin_destroy_locked(*owner);
  }
  const CallbackResult callback = run_callback(task);
  std::lock_guard<std::mutex> lock(g_owners_mutex);
  Owner* owner = complete_callback_locked(task);
  if (owner == nullptr) return ARENA_RESULT_INTERNAL_FAILURE;
  if (!callback.completed) {
    owner->state = ARENA_WINDOW_PRESENT_STATE_DEVICE_LOST_V1;
    return ARENA_RESULT_INTERNAL_FAILURE;
  }
  clear_attachment(*owner);
  return ARENA_RESULT_OK;
}

extern "C" arena_result arena_window_present_owner_window_will_destroy_v1(
    arena_window_present_owner_handle_v1 handle, uint64_t token,
    uint64_t generation) {
  if (callback_entry_guard() != ARENA_RESULT_OK) return ARENA_RESULT_RENDER_REJECTED;
  std::lock_guard<std::mutex> lock(g_owners_mutex);
  Owner* owner = find_owner(handle);
  const arena_result owner_result = stable_owner(owner);
  if (owner_result != ARENA_RESULT_OK) return owner_result;
  if (!owner->attached || token != owner->window_token ||
      generation != owner->window_generation) {
    return ARENA_RESULT_RENDER_SOURCE_CHANGED;
  }
  return ARENA_RESULT_RENDER_REJECTED;
}

extern "C" arena_result arena_window_present_owner_destroy_v1(
    arena_window_present_owner_handle_v1 handle) {
  if (callback_entry_guard() != ARENA_RESULT_OK) return ARENA_RESULT_RENDER_REJECTED;
  std::lock_guard<std::mutex> lock(g_owners_mutex);
  Owner* owner = find_owner(handle);
  const arena_result owner_result = stable_owner(owner);
  if (owner_result != ARENA_RESULT_OK) return owner_result;
  if (owner->attached) return ARENA_RESULT_RENDER_REJECTED;
  uint32_t next_generation = owner->generation + 1U;
  if (next_generation == 0U) ++next_generation;
  owner->live = false;
  owner->generation = next_generation;
  return ARENA_RESULT_OK;
}

extern "C" arena_result arena_window_present_owner_present_v1(
    arena_window_present_owner_handle_v1 handle,
    const arena_window_present_frame_v1* frame,
    arena_window_present_receipt_v1* out_receipt) {
  if (callback_entry_guard() != ARENA_RESULT_OK) return ARENA_RESULT_RENDER_REJECTED;
  if (frame == nullptr || out_receipt == nullptr) return ARENA_RESULT_INVALID_ARGUMENT;
  if (!valid_struct(frame->struct_size, sizeof(*frame))) {
    return ARENA_RESULT_INVALID_STRUCT_SIZE;
  }
  if (!valid_version(frame->abi_version)) return ARENA_RESULT_UNSUPPORTED_ABI_VERSION;
  if (frame->reserved_must_be_zero != 0U ||
      frame->native_window_generation == 0U || frame->source_generation == 0U ||
      frame->frame_sequence == 0U) {
    return ARENA_RESULT_INVALID_ARGUMENT;
  }
  if (frame->cancellation_requested != 0U) return ARENA_RESULT_RENDER_CANCELLED;
  std::lock_guard<std::mutex> lock(g_owners_mutex);
  Owner* owner = find_owner(handle);
  const arena_result owner_result = stable_owner(owner);
  if (owner_result != ARENA_RESULT_OK) return owner_result;
  if (!owner->attached ||
      frame->native_window_generation != owner->window_generation ||
      owner->state != ARENA_WINDOW_PRESENT_STATE_READY_V1) {
    return ARENA_RESULT_RENDER_SOURCE_CHANGED;
  }
  if (frame->source_generation < owner->last_source_generation ||
      frame->frame_sequence <= owner->last_frame_sequence) {
    return ARENA_RESULT_RENDER_SOURCE_CHANGED;
  }
  arena_window_present_receipt_v1 candidate{};
  candidate.struct_size = sizeof(candidate);
  candidate.abi_version = ARENA_WINDOW_PRESENT_ABI_VERSION_V1;
  candidate.native_window_generation = owner->window_generation;
  candidate.surface_generation = owner->surface_generation;
  candidate.source_generation = frame->source_generation;
  candidate.frame_sequence = frame->frame_sequence;
  candidate.state = owner->state;
  candidate.direct_recorded = 0U;
  candidate.cpu_upload_required = 1U;
  owner->last_source_generation = frame->source_generation;
  owner->last_frame_sequence = frame->frame_sequence;
  *out_receipt = candidate;
  return ARENA_RESULT_OK;
}
