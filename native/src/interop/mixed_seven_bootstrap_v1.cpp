#include "arena/mixed_seven_bootstrap_v1.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

#include "sim/bootstrap/mixed_v3/mixed_seven_production_factory_v1.hpp"

namespace {

static_assert(sizeof(arena_mixed_seven_bootstrap_request_v1) == ARENA_MIXED_SEVEN_BOOTSTRAP_REQUEST_BYTES_V1);
static_assert(sizeof(arena_mixed_seven_bootstrap_handoff_v1) == ARENA_MIXED_SEVEN_BOOTSTRAP_HANDOFF_BYTES_V1);
static_assert(alignof(arena_mixed_seven_bootstrap_request_v1) == alignof(std::uint64_t));
static_assert(offsetof(arena_mixed_seven_bootstrap_request_v1, content_root_bytes) == 40U);
static_assert(offsetof(arena_mixed_seven_bootstrap_handoff_v1, msv2_transport_sha256) == 88U);

[[nodiscard]] bool overlap(const void* left, std::size_t left_size, const void* right, std::size_t right_size) noexcept {
  const auto left_begin = reinterpret_cast<std::uintptr_t>(left);
  const auto right_begin = reinterpret_cast<std::uintptr_t>(right);
  if (left_begin > UINTPTR_MAX - left_size || right_begin > UINTPTR_MAX - right_size) return true;
  return left_begin < right_begin + right_size && right_begin < left_begin + left_size;
}

[[nodiscard]] bool request_valid(const arena_mixed_seven_bootstrap_request_v1& request) noexcept {
  return request.struct_size == sizeof(request) && request.abi_version == ARENA_MIXED_SEVEN_BOOTSTRAP_ABI_VERSION_V1 &&
      request.content_root_byte_count > 0U && request.content_root_byte_count < ARENA_MIXED_SEVEN_BOOTSTRAP_CONTENT_ROOT_MAX_BYTES_V1 &&
      request.session_id != 0U && request.master_seed != 0U && request.cancellation_requested <= 1U &&
      request.user_policy == ARENA_MIXED_SEVEN_USER_POLICY_OPT_IN_V1 &&
      std::memchr(request.content_root_bytes, 0, request.content_root_byte_count) == nullptr &&
      std::all_of(request.content_root_bytes + request.content_root_byte_count,
                  request.content_root_bytes + ARENA_MIXED_SEVEN_BOOTSTRAP_CONTENT_ROOT_MAX_BYTES_V1,
                  [](const std::uint8_t value) { return value == 0U; }) &&
      std::all_of(std::begin(request.reserved0), std::end(request.reserved0), [](const std::uint8_t value) { return value == 0U; });
}

}  // namespace

extern "C" arena_mixed_seven_bootstrap_status_v1 arena_simulation_create_mixed_seven_bootstrap_v1(
    const arena_mixed_seven_bootstrap_request_v1* request, const uint32_t request_bytes,
    arena_simulation_handle* out_handle, arena_mixed_seven_bootstrap_handoff_v1* out_handoff,
    const uint32_t handoff_bytes) {
  if (request == nullptr || out_handle == nullptr || out_handoff == nullptr || request_bytes != sizeof(*request) ||
      handoff_bytes != sizeof(*out_handoff) || (reinterpret_cast<std::uintptr_t>(request) & 7U) != 0U ||
      (reinterpret_cast<std::uintptr_t>(out_handle) & 7U) != 0U || (reinterpret_cast<std::uintptr_t>(out_handoff) & 7U) != 0U ||
      overlap(request, sizeof(*request), out_handle, sizeof(*out_handle)) ||
      overlap(request, sizeof(*request), out_handoff, sizeof(*out_handoff)) ||
      overlap(out_handle, sizeof(*out_handle), out_handoff, sizeof(*out_handoff)) || !request_valid(*request))
    return ARENA_MIXED_SEVEN_BOOTSTRAP_INVALID_REQUEST_V1;
  const auto result = latticewake::sim::bootstrap::mixed_v3::create_and_publish_v1(
      {.content_root = std::string_view(reinterpret_cast<const char*>(request->content_root_bytes), request->content_root_byte_count),
       .session_id = request->session_id, .master_seed = request->master_seed,
       .cancelled = request->cancellation_requested != 0U}, out_handle);
  if (result.status == ARENA_MIXED_SEVEN_BOOTSTRAP_READY_V1) *out_handoff = result.handoff;
  return result.status;
}
