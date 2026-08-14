#include "physics/dynamics/solver/d4_rigid_contact_solver_v1.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>

namespace latticewake::physics::dynamics::solver {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint64_t kLimbMask = UINT64_C(0xffffffff);
constexpr std::int64_t kOne = contracts::kFixedPointOneV1;
constexpr std::size_t kMaximumPairs =
    (contracts::kMaximumBodiesV1 * (contracts::kMaximumBodiesV1 - 1U)) / 2U;

struct Encoder final {
  std::uint64_t hash = kFnvOffset;
  void byte(std::uint8_t value) noexcept {
    hash ^= value;
    hash *= kFnvPrime;
  }
  void u32(std::uint32_t value) noexcept {
    for (std::uint32_t i = 0; i < 4; ++i)
      byte(static_cast<std::uint8_t>(value >> (i * 8U)));
  }
  void u64(std::uint64_t value) noexcept {
    for (std::uint32_t i = 0; i < 8; ++i)
      byte(static_cast<std::uint8_t>(value >> (i * 8U)));
  }
};

bool all_zero(const std::array<std::uint8_t, 1>& value) noexcept {
  return value[0] == 0;
}

bool receipt_reserved_zero(const contracts::DynamicsAdmissionReceiptV1& receipt) noexcept {
  for (const auto value : receipt.reserved0)
    if (value != 0) return false;
  return true;
}

std::uint64_t admission_digest(
    const contracts::DynamicsAdmissionReceiptV1& receipt) noexcept {
  Encoder encoder{};
  encoder.byte(static_cast<std::uint8_t>(receipt.status));
  for (const auto value : receipt.reserved0) encoder.byte(value);
  encoder.u64(receipt.law_head);
  encoder.u64(receipt.law_digest);
  encoder.u64(receipt.body_set_digest);
  encoder.u64(receipt.material_set_digest);
  encoder.u64(receipt.contact_set_digest);
  return encoder.hash;
}

std::uint64_t magnitude(std::int64_t value) noexcept {
  return value < 0 ? static_cast<std::uint64_t>(-(value + 1)) + 1U
                   : static_cast<std::uint64_t>(value);
}

bool signed_from_magnitude(std::uint64_t value, bool negative,
                           std::int64_t& output) noexcept {
  constexpr auto kMax = static_cast<std::uint64_t>(
      std::numeric_limits<std::int64_t>::max());
  if (value > kMax) return false;
  const auto signed_value = static_cast<std::int64_t>(value);
  output = negative ? -signed_value : signed_value;
  return true;
}

bool add_checked(std::int64_t left, std::int64_t right,
                 std::int64_t& output) noexcept {
  if ((right > 0 && left > std::numeric_limits<std::int64_t>::max() - right) ||
      (right < 0 && left < std::numeric_limits<std::int64_t>::min() - right))
    return false;
  output = left + right;
  return output != std::numeric_limits<std::int64_t>::min();
}

bool sub_checked(std::int64_t left, std::int64_t right,
                 std::int64_t& output) noexcept {
  if (right == std::numeric_limits<std::int64_t>::min()) return false;
  return add_checked(left, -right, output);
}

// Portable two-limb multiplication. The Q32.32 result truncates toward zero.
bool multiply_q32(std::int64_t left, std::int64_t right,
                  std::int64_t& output) noexcept {
  if (left == std::numeric_limits<std::int64_t>::min() ||
      right == std::numeric_limits<std::int64_t>::min())
    return false;
  const auto a = magnitude(left);
  const auto b = magnitude(right);
  const auto a0 = a & kLimbMask;
  const auto a1 = a >> 32U;
  const auto b0 = b & kLimbMask;
  const auto b1 = b >> 32U;
  const auto p00 = a0 * b0;
  const auto p01 = a0 * b1;
  const auto p10 = a1 * b0;
  const auto p11 = a1 * b1;
  const auto middle = (p00 >> 32U) + (p01 & kLimbMask) + (p10 & kLimbMask);
  const auto limb1 = middle & kLimbMask;
  const auto upper = (p01 >> 32U) + (p10 >> 32U) + (p11 & kLimbMask) +
                     (middle >> 32U);
  const auto limb2 = upper & kLimbMask;
  const auto limb3 = (p11 >> 32U) + (upper >> 32U);
  if (limb3 != 0) return false;
  return signed_from_magnitude(limb1 | (limb2 << 32U),
                               (left < 0) != (right < 0), output);
}

bool divide_q32(std::int64_t numerator, std::int64_t denominator,
                std::int64_t& output) noexcept {
  if (numerator == std::numeric_limits<std::int64_t>::min() ||
      denominator == std::numeric_limits<std::int64_t>::min() || denominator == 0)
    return false;
  const auto a = magnitude(numerator);
  const auto b = magnitude(denominator);
  const auto whole = a / b;
  if (whole > UINT64_C(0x7fffffff)) return false;
  auto remainder = a % b;
  std::uint64_t fraction = 0;
  for (std::uint32_t bit = 0; bit < 32; ++bit) {
    fraction <<= 1U;
    if (remainder >= b - remainder) {
      remainder = remainder - (b - remainder);
      fraction |= 1U;
    } else {
      remainder += remainder;
    }
  }
  return signed_from_magnitude((whole << 32U) | fraction,
                               (numerator < 0) != (denominator < 0), output);
}

bool sqrt_q32(std::int64_t value, std::int64_t& output) noexcept {
  if (value < 0) return false;
  std::int64_t low = 0;
  // floor(sqrt(INT64_MAX / 2^32) * 2^32), plus one for the search bound.
  std::int64_t high = INT64_C(199036874833920);
  while (low + 1 < high) {
    const auto middle = low + (high - low) / 2;
    std::int64_t square = 0;
    if (!multiply_q32(middle, middle, square) || square > value)
      high = middle;
    else
      low = middle;
  }
  output = low;
  return true;
}

struct WorkCounter final {
  std::uint32_t used = 0;
  std::uint32_t deadline = 0;

  bool consume(std::uint32_t amount = 1) noexcept {
    if (amount > deadline - used) return false;
    used += amount;
    return true;
  }
};

struct Pair final {
  std::uint8_t a = 0;
  std::uint8_t b = 0;
};

struct Interval final {
  std::int64_t minimum = 0;
  std::int64_t maximum = 0;
  std::uint64_t order_key = 0;
  std::uint64_t body_id = 0;
  std::uint8_t body_index = 0;
};

struct GeneratedContact final {
  Pair pair{};
  contracts::ContactV1 contact{};
};

std::int64_t axis_extent(const contracts::BodyStateV1& body,
                         std::size_t axis) noexcept {
  return body.shape.kind == contracts::ShapeKindV1::Hypersphere
             ? body.shape.radius_q32
             : body.shape.half_extents_q32[axis];
}

bool predict_full_tick(const contracts::BodyStateV1& body,
                       std::array<std::int64_t, 4>& predicted) noexcept {
  const std::int64_t tick_dt = kOne / 60;
  for (std::size_t axis = 0; axis < 4; ++axis) {
    std::int64_t acceleration = 0;
    std::int64_t delta_velocity = 0;
    std::int64_t velocity = body.velocity_q32[axis];
    std::int64_t delta_position = 0;
    if (body.inverse_mass_q32 != 0) {
      if (!multiply_q32(body.force_q32[axis], body.inverse_mass_q32, acceleration) ||
          !multiply_q32(acceleration, tick_dt, delta_velocity) ||
          !add_checked(velocity, delta_velocity, velocity))
        return false;
    }
    if (!multiply_q32(velocity, tick_dt, delta_position) ||
        !add_checked(body.position_q32[axis], delta_position, predicted[axis]))
      return false;
  }
  return true;
}

bool ranges_overlap(std::int64_t minimum_a, std::int64_t maximum_a,
                    std::int64_t minimum_b, std::int64_t maximum_b) noexcept {
  return minimum_a <= maximum_b && minimum_b <= maximum_a;
}

SolverStatusV1 build_broadphase_pairs(
    const contracts::DynamicsLawV1& law, const contracts::BodySetV1& bodies,
    std::array<Pair, kMaximumPairs>& pairs, std::size_t& pair_count,
    WorkCounter& work) noexcept {
  std::array<Interval, contracts::kMaximumBodiesV1> intervals{};
  std::array<std::array<std::int64_t, 4>, contracts::kMaximumBodiesV1> predicted{};
  for (std::size_t index = 0; index < bodies.body_count; ++index) {
    if (!predict_full_tick(bodies.bodies[index], predicted[index]))
      return SolverStatusV1::FixedPointOverflow;
    const auto extent = axis_extent(bodies.bodies[index], 0);
    std::int64_t start_minimum = 0;
    std::int64_t start_maximum = 0;
    std::int64_t end_minimum = 0;
    std::int64_t end_maximum = 0;
    if (!sub_checked(bodies.bodies[index].position_q32[0], extent, start_minimum) ||
        !add_checked(bodies.bodies[index].position_q32[0], extent, start_maximum) ||
        !sub_checked(predicted[index][0], extent, end_minimum) ||
        !add_checked(predicted[index][0], extent, end_maximum))
      return SolverStatusV1::FixedPointOverflow;
    intervals[index] = {.minimum = std::min(start_minimum, end_minimum),
                        .maximum = std::max(start_maximum, end_maximum),
                        .order_key = bodies.bodies[index].stable_order_key,
                        .body_id = bodies.bodies[index].body_id,
                        .body_index = static_cast<std::uint8_t>(index)};
  }
  std::sort(intervals.begin(), intervals.begin() + bodies.body_count,
            [](const Interval& left, const Interval& right) {
              if (left.minimum != right.minimum) return left.minimum < right.minimum;
              if (left.order_key != right.order_key) return left.order_key < right.order_key;
              return left.body_id < right.body_id;
            });
  pair_count = 0;
  for (std::size_t i = 0; i < bodies.body_count; ++i) {
    for (std::size_t j = i + 1; j < bodies.body_count; ++j) {
      if (intervals[j].minimum > intervals[i].maximum) break;
      const auto index_a = static_cast<std::size_t>(intervals[i].body_index);
      const auto index_b = static_cast<std::size_t>(intervals[j].body_index);
      bool overlap = true;
      for (std::size_t axis = 1; axis < 4 && overlap; ++axis) {
        const auto extent_a = axis_extent(bodies.bodies[index_a], axis);
        const auto extent_b = axis_extent(bodies.bodies[index_b], axis);
        std::int64_t start_min_a = 0;
        std::int64_t start_max_a = 0;
        std::int64_t end_min_a = 0;
        std::int64_t end_max_a = 0;
        std::int64_t start_min_b = 0;
        std::int64_t start_max_b = 0;
        std::int64_t end_min_b = 0;
        std::int64_t end_max_b = 0;
        if (!sub_checked(bodies.bodies[index_a].position_q32[axis], extent_a, start_min_a) ||
            !add_checked(bodies.bodies[index_a].position_q32[axis], extent_a, start_max_a) ||
            !sub_checked(predicted[index_a][axis], extent_a, end_min_a) ||
            !add_checked(predicted[index_a][axis], extent_a, end_max_a) ||
            !sub_checked(bodies.bodies[index_b].position_q32[axis], extent_b, start_min_b) ||
            !add_checked(bodies.bodies[index_b].position_q32[axis], extent_b, start_max_b) ||
            !sub_checked(predicted[index_b][axis], extent_b, end_min_b) ||
            !add_checked(predicted[index_b][axis], extent_b, end_max_b))
          return SolverStatusV1::FixedPointOverflow;
        overlap = ranges_overlap(std::min(start_min_a, end_min_a),
                                 std::max(start_max_a, end_max_a),
                                 std::min(start_min_b, end_min_b),
                                 std::max(start_max_b, end_max_b));
      }
      if (!overlap) continue;
      if (!work.consume()) return SolverStatusV1::WorkUnitDeadlineExceeded;
      if (pair_count >= law.max_broadphase_pairs || pair_count >= pairs.size())
        return SolverStatusV1::BroadphaseCapacityExceeded;
      auto a = intervals[i].body_index;
      auto b = intervals[j].body_index;
      const auto& body_a = bodies.bodies[a];
      const auto& body_b = bodies.bodies[b];
      if (body_b.body_id < body_a.body_id) std::swap(a, b);
      pairs[pair_count++] = {.a = a, .b = b};
    }
  }
  std::sort(pairs.begin(), pairs.begin() + pair_count,
            [&bodies](const Pair& left, const Pair& right) {
              const auto left_a = bodies.bodies[left.a].body_id;
              const auto right_a = bodies.bodies[right.a].body_id;
              if (left_a != right_a) return left_a < right_a;
              return bodies.bodies[left.b].body_id < bodies.bodies[right.b].body_id;
            });
  return SolverStatusV1::Ready;
}

bool vector_distance_and_normal(
    const std::array<std::int64_t, contracts::kMaximumAxesV1>& delta,
    std::array<std::int64_t, contracts::kMaximumAxesV1>& normal,
    std::int64_t& distance) noexcept {
  std::int64_t squared = 0;
  for (std::size_t axis = 0; axis < 4; ++axis) {
    std::int64_t component = 0;
    if (!multiply_q32(delta[axis], delta[axis], component) ||
        !add_checked(squared, component, squared))
      return false;
  }
  if (!sqrt_q32(squared, distance)) return false;
  if (distance == 0) return true;
  for (std::size_t axis = 0; axis < 4; ++axis) {
    if (!divide_q32(delta[axis], distance, normal[axis])) return false;
    normal[axis] = std::clamp(normal[axis], -kOne, kOne);
  }
  return true;
}

SolverStatusV1 sphere_sphere_contact(const contracts::BodyStateV1& a,
                                     const contracts::BodyStateV1& b,
                                     contracts::ContactV1& contact,
                                     bool& touching) noexcept {
  std::array<std::int64_t, contracts::kMaximumAxesV1> delta{};
  for (std::size_t axis = 0; axis < 4; ++axis)
    if (!sub_checked(b.position_q32[axis], a.position_q32[axis], delta[axis]))
      return SolverStatusV1::FixedPointOverflow;
  std::int64_t distance = 0;
  if (!vector_distance_and_normal(delta, contact.normal_q32, distance))
    return SolverStatusV1::FixedPointOverflow;
  std::int64_t radii = 0;
  if (!add_checked(a.shape.radius_q32, b.shape.radius_q32, radii))
    return SolverStatusV1::FixedPointOverflow;
  touching = distance <= radii;
  if (!touching) return SolverStatusV1::Ready;
  if (!sub_checked(radii, distance, contact.penetration_q32))
    return SolverStatusV1::FixedPointOverflow;
  if (distance == 0)
    contact.normal_q32[0] = a.body_id < b.body_id ? kOne : -kOne;
  return SolverStatusV1::Ready;
}

SolverStatusV1 box_box_contact(const contracts::BodyStateV1& a,
                               const contracts::BodyStateV1& b,
                               contracts::ContactV1& contact,
                               bool& touching) noexcept {
  touching = true;
  auto best_penetration = std::numeric_limits<std::int64_t>::max();
  std::size_t best_axis = 0;
  std::int64_t best_delta = 0;
  for (std::size_t axis = 0; axis < 4; ++axis) {
    std::int64_t delta = 0;
    std::int64_t total_extent = 0;
    std::int64_t penetration = 0;
    if (!sub_checked(b.position_q32[axis], a.position_q32[axis], delta) ||
        !add_checked(a.shape.half_extents_q32[axis],
                     b.shape.half_extents_q32[axis], total_extent) ||
        !sub_checked(total_extent, static_cast<std::int64_t>(magnitude(delta)), penetration))
      return SolverStatusV1::FixedPointOverflow;
    if (penetration < 0) {
      touching = false;
      return SolverStatusV1::Ready;
    }
    if (penetration < best_penetration) {
      best_penetration = penetration;
      best_axis = axis;
      best_delta = delta;
    }
  }
  contact.penetration_q32 = best_penetration;
  contact.normal_q32[best_axis] =
      best_delta == 0 ? (a.body_id < b.body_id ? kOne : -kOne)
                      : (best_delta > 0 ? kOne : -kOne);
  return SolverStatusV1::Ready;
}

SolverStatusV1 sphere_box_contact(const contracts::BodyStateV1& sphere,
                                  const contracts::BodyStateV1& box,
                                  contracts::ContactV1& contact,
                                  bool& touching) noexcept {
  std::array<std::int64_t, contracts::kMaximumAxesV1> delta{};
  bool outside = false;
  std::int64_t nearest_face = std::numeric_limits<std::int64_t>::max();
  std::size_t nearest_axis = 0;
  std::int64_t nearest_relative = 0;
  for (std::size_t axis = 0; axis < 4; ++axis) {
    std::int64_t relative = 0;
    if (!sub_checked(sphere.position_q32[axis], box.position_q32[axis], relative))
      return SolverStatusV1::FixedPointOverflow;
    const auto extent = box.shape.half_extents_q32[axis];
    const auto clamped = std::clamp(relative, -extent, extent);
    if (!sub_checked(clamped, relative, delta[axis]))
      return SolverStatusV1::FixedPointOverflow;
    outside = outside || delta[axis] != 0;
    std::int64_t face_distance = 0;
    if (!sub_checked(extent, static_cast<std::int64_t>(magnitude(relative)), face_distance))
      return SolverStatusV1::FixedPointOverflow;
    if (face_distance < nearest_face) {
      nearest_face = face_distance;
      nearest_axis = axis;
      nearest_relative = relative;
    }
  }
  std::int64_t distance = 0;
  if (!vector_distance_and_normal(delta, contact.normal_q32, distance))
    return SolverStatusV1::FixedPointOverflow;
  if (outside) {
    touching = distance <= sphere.shape.radius_q32;
    if (touching && !sub_checked(sphere.shape.radius_q32, distance,
                                 contact.penetration_q32))
      return SolverStatusV1::FixedPointOverflow;
    return SolverStatusV1::Ready;
  }
  touching = true;
  if (!add_checked(sphere.shape.radius_q32, nearest_face,
                   contact.penetration_q32))
    return SolverStatusV1::FixedPointOverflow;
  contact.normal_q32[nearest_axis] = nearest_relative >= 0 ? -kOne : kOne;
  return SolverStatusV1::Ready;
}

SolverStatusV1 discrete_contact(const contracts::BodyStateV1& a,
                                const contracts::BodyStateV1& b,
                                contracts::ContactV1& contact,
                                bool& touching) noexcept {
  contact = {};
  if (a.shape.kind == contracts::ShapeKindV1::Hypersphere &&
      b.shape.kind == contracts::ShapeKindV1::Hypersphere)
    return sphere_sphere_contact(a, b, contact, touching);
  if (a.shape.kind == contracts::ShapeKindV1::Hyperbox &&
      b.shape.kind == contracts::ShapeKindV1::Hyperbox)
    return box_box_contact(a, b, contact, touching);
  if (a.shape.kind == contracts::ShapeKindV1::Hypersphere)
    return sphere_box_contact(a, b, contact, touching);
  const auto status = sphere_box_contact(b, a, contact, touching);
  if (status == SolverStatusV1::Ready && touching)
    for (std::size_t axis = 0; axis < 4; ++axis)
      contact.normal_q32[axis] = -contact.normal_q32[axis];
  return status;
}

SolverStatusV1 integrate_body(contracts::BodyStateV1& body,
                              std::int64_t dt) noexcept {
  if (body.inverse_mass_q32 == 0) return SolverStatusV1::Ready;
  for (std::size_t axis = 0; axis < 4; ++axis) {
    std::int64_t acceleration = 0;
    std::int64_t delta_velocity = 0;
    std::int64_t delta_position = 0;
    if (!multiply_q32(body.force_q32[axis], body.inverse_mass_q32, acceleration) ||
        !multiply_q32(acceleration, dt, delta_velocity) ||
        !add_checked(body.velocity_q32[axis], delta_velocity,
                     body.velocity_q32[axis]) ||
        !multiply_q32(body.velocity_q32[axis], dt, delta_position) ||
        !add_checked(body.position_q32[axis], delta_position,
                     body.position_q32[axis]))
      return SolverStatusV1::FixedPointOverflow;
  }
  return SolverStatusV1::Ready;
}

// Conservative swept Minkowski AABB. For sphere corners it may stop early,
// but never later than a supported primitive's exact impact.
SolverStatusV1 swept_contact(
    contracts::BodyStateV1& a, contracts::BodyStateV1& b,
    const std::array<std::int64_t, 4>& old_a,
    const std::array<std::int64_t, 4>& old_b,
    contracts::ContactV1& contact, bool& hit) noexcept {
  std::int64_t entry = 0;
  std::int64_t exit = kOne;
  std::size_t entry_axis = 0;
  bool initially_inside_swept_bounds = true;
  for (std::size_t axis = 0; axis < 4; ++axis) {
    std::int64_t relative_start = 0;
    std::int64_t move_a = 0;
    std::int64_t move_b = 0;
    std::int64_t relative_move = 0;
    std::int64_t extent = 0;
    if (!sub_checked(old_b[axis], old_a[axis], relative_start) ||
        !sub_checked(a.position_q32[axis], old_a[axis], move_a) ||
        !sub_checked(b.position_q32[axis], old_b[axis], move_b) ||
        !sub_checked(move_b, move_a, relative_move) ||
        !add_checked(axis_extent(a, axis), axis_extent(b, axis), extent))
      return SolverStatusV1::FixedPointOverflow;
    if (relative_move == 0) {
      if (relative_start < -extent || relative_start > extent) {
        hit = false;
        return SolverStatusV1::Ready;
      }
      continue;
    }
    initially_inside_swept_bounds =
        initially_inside_swept_bounds && relative_start >= -extent &&
        relative_start <= extent;
    std::int64_t negative_extent = -extent;
    std::int64_t near_numerator = 0;
    std::int64_t far_numerator = 0;
    std::int64_t near_time = 0;
    std::int64_t far_time = 0;
    if (!sub_checked(negative_extent, relative_start, near_numerator) ||
        !sub_checked(extent, relative_start, far_numerator) ||
        !divide_q32(near_numerator, relative_move, near_time) ||
        !divide_q32(far_numerator, relative_move, far_time))
      return SolverStatusV1::FixedPointOverflow;
    if (near_time > far_time) std::swap(near_time, far_time);
    if (near_time > entry) {
      entry = near_time;
      entry_axis = axis;
    }
    exit = std::min(exit, far_time);
    if (entry > exit) {
      hit = false;
      return SolverStatusV1::Ready;
    }
  }
  // An exact discrete test already handled real initial contact. Remaining
  // swept-bound containment is either separation from a prior impact or a
  // conservative sphere-corner false positive; neither is a new time of impact.
  if (initially_inside_swept_bounds) {
    hit = false;
    return SolverStatusV1::Ready;
  }
  if (entry < 0 || entry > kOne) {
    hit = false;
    return SolverStatusV1::Ready;
  }
  for (std::size_t axis = 0; axis < 4; ++axis) {
    std::int64_t move_a = 0;
    std::int64_t move_b = 0;
    std::int64_t scaled_a = 0;
    std::int64_t scaled_b = 0;
    if (!sub_checked(a.position_q32[axis], old_a[axis], move_a) ||
        !sub_checked(b.position_q32[axis], old_b[axis], move_b) ||
        !multiply_q32(move_a, entry, scaled_a) ||
        !multiply_q32(move_b, entry, scaled_b) ||
        !add_checked(old_a[axis], scaled_a, a.position_q32[axis]) ||
        !add_checked(old_b[axis], scaled_b, b.position_q32[axis]))
      return SolverStatusV1::FixedPointOverflow;
  }
  std::int64_t impact_relative = 0;
  if (!sub_checked(b.position_q32[entry_axis], a.position_q32[entry_axis],
                   impact_relative))
    return SolverStatusV1::FixedPointOverflow;
  contact = {};
  contact.normal_q32[entry_axis] = impact_relative >= 0 ? kOne : -kOne;
  contact.penetration_q32 = 0;
  hit = true;
  return SolverStatusV1::Ready;
}

const contracts::MaterialV1* find_material(
    const contracts::MaterialSetV1& materials, std::uint32_t material_id) noexcept {
  for (std::size_t index = 0; index < materials.material_count; ++index)
    if (materials.materials[index].material_id == material_id)
      return &materials.materials[index];
  return nullptr;
}

bool dot_relative_velocity(const contracts::BodyStateV1& a,
                           const contracts::BodyStateV1& b,
                           const contracts::ContactV1& contact,
                           std::int64_t& dot) noexcept {
  dot = 0;
  for (std::size_t axis = 0; axis < 4; ++axis) {
    std::int64_t relative = 0;
    std::int64_t component = 0;
    if (!sub_checked(b.velocity_q32[axis], a.velocity_q32[axis], relative) ||
        !multiply_q32(relative, contact.normal_q32[axis], component) ||
        !add_checked(dot, component, dot))
      return false;
  }
  return true;
}

SolverStatusV1 apply_contact_response(
    contracts::BodyStateV1& a, contracts::BodyStateV1& b,
    const contracts::MaterialSetV1& materials,
    const contracts::ContactV1& contact, bool correct_position) noexcept {
  const auto* material_a = find_material(materials, a.material_id);
  const auto* material_b = find_material(materials, b.material_id);
  if (material_a == nullptr || material_b == nullptr) return SolverStatusV1::InvalidInput;
  std::int64_t inverse_mass_sum = 0;
  if (!add_checked(a.inverse_mass_q32, b.inverse_mass_q32, inverse_mass_sum))
    return SolverStatusV1::FixedPointOverflow;
  if (inverse_mass_sum == 0)
    return contact.penetration_q32 > 0 ? SolverStatusV1::UnsupportedInitialOverlap
                                       : SolverStatusV1::Ready;
  std::int64_t compliance_sum = 0;
  std::int64_t damping_sum = 0;
  if (!add_checked(material_a->compliance_q32, material_b->compliance_q32,
                   compliance_sum) ||
      !add_checked(material_a->damping_q32, material_b->damping_q32,
                   damping_sum))
    return SolverStatusV1::FixedPointOverflow;
  const auto compliance = compliance_sum / 2;
  const auto damping = damping_sum / 2;
  std::int64_t effective_mass = 0;
  if (!add_checked(inverse_mass_sum, compliance, effective_mass) || effective_mass <= 0)
    return SolverStatusV1::FixedPointOverflow;

  std::int64_t normal_speed = 0;
  if (!dot_relative_velocity(a, b, contact, normal_speed))
    return SolverStatusV1::FixedPointOverflow;
  std::int64_t normal_impulse = 0;
  if (normal_speed < 0) {
    const auto restitution =
        std::min(material_a->restitution_q32, material_b->restitution_q32);
    std::int64_t restitution_factor = 0;
    std::int64_t numerator = 0;
    std::int64_t damping_factor = 0;
    if (!add_checked(kOne, restitution, restitution_factor) ||
        !multiply_q32(-normal_speed, restitution_factor, numerator) ||
        !divide_q32(numerator, effective_mass, normal_impulse) ||
        !add_checked(kOne, damping, damping_factor) ||
        !divide_q32(normal_impulse, damping_factor, normal_impulse))
      return SolverStatusV1::FixedPointOverflow;
    for (std::size_t axis = 0; axis < 4; ++axis) {
      std::int64_t axis_impulse = 0;
      std::int64_t delta_a = 0;
      std::int64_t delta_b = 0;
      if (!multiply_q32(contact.normal_q32[axis], normal_impulse, axis_impulse) ||
          !multiply_q32(axis_impulse, a.inverse_mass_q32, delta_a) ||
          !multiply_q32(axis_impulse, b.inverse_mass_q32, delta_b) ||
          !sub_checked(a.velocity_q32[axis], delta_a, a.velocity_q32[axis]) ||
          !add_checked(b.velocity_q32[axis], delta_b, b.velocity_q32[axis]))
        return SolverStatusV1::FixedPointOverflow;
    }

    std::array<std::int64_t, contracts::kMaximumAxesV1> tangent{};
    std::int64_t tangent_squared = 0;
    std::int64_t post_impulse_normal_speed = 0;
    if (!dot_relative_velocity(a, b, contact, post_impulse_normal_speed))
      return SolverStatusV1::FixedPointOverflow;
    for (std::size_t axis = 0; axis < 4; ++axis) {
      std::int64_t relative = 0;
      std::int64_t normal_component = 0;
      std::int64_t square = 0;
      if (!sub_checked(b.velocity_q32[axis], a.velocity_q32[axis], relative) ||
          !multiply_q32(post_impulse_normal_speed, contact.normal_q32[axis],
                        normal_component) ||
          !sub_checked(relative, normal_component, tangent[axis]) ||
          !multiply_q32(tangent[axis], tangent[axis], square) ||
          !add_checked(tangent_squared, square, tangent_squared))
        return SolverStatusV1::FixedPointOverflow;
    }
    std::int64_t tangent_speed = 0;
    if (!sqrt_q32(tangent_squared, tangent_speed))
      return SolverStatusV1::FixedPointOverflow;
    if (tangent_speed > 0) {
      std::int64_t tangent_impulse = 0;
      std::int64_t friction_limit = 0;
      const auto friction =
          std::min(material_a->friction_q32, material_b->friction_q32);
      if (!divide_q32(tangent_speed, inverse_mass_sum, tangent_impulse) ||
          !multiply_q32(friction, normal_impulse, friction_limit))
        return SolverStatusV1::FixedPointOverflow;
      tangent_impulse = std::min(tangent_impulse, friction_limit);
      for (std::size_t axis = 0; axis < 4; ++axis) {
        std::int64_t direction = 0;
        std::int64_t axis_impulse = 0;
        std::int64_t delta_a = 0;
        std::int64_t delta_b = 0;
        if (!divide_q32(tangent[axis], tangent_speed, direction) ||
            !multiply_q32(direction, tangent_impulse, axis_impulse) ||
            !multiply_q32(axis_impulse, a.inverse_mass_q32, delta_a) ||
            !multiply_q32(axis_impulse, b.inverse_mass_q32, delta_b) ||
            !add_checked(a.velocity_q32[axis], delta_a, a.velocity_q32[axis]) ||
            !sub_checked(b.velocity_q32[axis], delta_b, b.velocity_q32[axis]))
          return SolverStatusV1::FixedPointOverflow;
      }
    }
  }

  if (correct_position && contact.penetration_q32 > 0) {
    std::int64_t correction = 0;
    if (!divide_q32(contact.penetration_q32, effective_mass, correction))
      return SolverStatusV1::FixedPointOverflow;
    for (std::size_t axis = 0; axis < 4; ++axis) {
      std::int64_t axis_correction = 0;
      std::int64_t delta_a = 0;
      std::int64_t delta_b = 0;
      if (!multiply_q32(contact.normal_q32[axis], correction, axis_correction) ||
          !multiply_q32(axis_correction, a.inverse_mass_q32, delta_a) ||
          !multiply_q32(axis_correction, b.inverse_mass_q32, delta_b) ||
          !sub_checked(a.position_q32[axis], delta_a, a.position_q32[axis]) ||
          !add_checked(b.position_q32[axis], delta_b, b.position_q32[axis]))
        return SolverStatusV1::FixedPointOverflow;
    }
  }
  return SolverStatusV1::Ready;
}

std::uint64_t pair_contact_id(std::uint64_t body_a, std::uint64_t body_b) noexcept {
  Encoder encoder{};
  encoder.u64(body_a);
  encoder.u64(body_b);
  return encoder.hash == 0 ? 1 : encoder.hash;
}

void fill_contact_identity(const contracts::DynamicsLawV1& law,
                           const contracts::BodyStateV1& a,
                           const contracts::BodyStateV1& b,
                           contracts::ContactV1& contact) noexcept {
  contact.contact_id = pair_contact_id(a.body_id, b.body_id);
  contact.law_head = law.law_head;
  contact.metric_head = law.metric.metric_head;
  contact.body_a_id = a.body_id;
  contact.body_b_id = b.body_id;
  contact.dimension = kD4SolverDimensionV1;
}

SolverStatusV1 validate_solver_inputs(
    const contracts::DynamicsLawV1& law, const contracts::BodySetV1& bodies,
    const contracts::MaterialSetV1& materials,
    const contracts::ContactSetV1& contacts,
    const contracts::DynamicsAdmissionReceiptV1& receipt,
    const SolverExecutionV1& execution) noexcept {
  if (execution.work_unit_deadline == 0 ||
      execution.work_unit_deadline > kMaximumSolverWorkUnitsV1 ||
      execution.simulated_worker_lanes == 0 || execution.simulated_worker_lanes > 8 ||
      !all_zero(execution.reserved))
    return SolverStatusV1::InvalidExecutionBudget;
  if (law.dimension != kD4SolverDimensionV1) return SolverStatusV1::UnsupportedDimension;
  if (contracts::validate_law_v1(law) != contracts::DynamicsStatusV1::Ready)
    return SolverStatusV1::NonCanonicalInput;
  for (std::size_t axis = 0; axis < 4; ++axis)
    if (law.metric.diagonal_q32[axis] != kOne)
      return SolverStatusV1::UnsupportedMetricOrOrientation;
  if (bodies.body_count > contracts::kMaximumBodiesV1 ||
      materials.material_count > contracts::kMaximumMaterialsV1 ||
      contacts.contact_count > contracts::kMaximumContactsV1)
    return SolverStatusV1::InvalidInput;
  if (bodies.canonical_size != contracts::canonical_body_set_size_v1(bodies) ||
      bodies.canonical_digest != contracts::canonical_body_set_digest_v1(bodies) ||
      materials.canonical_size != contracts::canonical_material_set_size_v1(materials) ||
      materials.canonical_digest != contracts::canonical_material_set_digest_v1(materials) ||
      contacts.canonical_size != contracts::canonical_contact_set_size_v1(contacts) ||
      contacts.canonical_digest != contracts::canonical_contact_set_digest_v1(contacts))
    return SolverStatusV1::NonCanonicalInput;
  if (receipt.status != contracts::DynamicsStatusV1::Ready ||
      !receipt_reserved_zero(receipt) || receipt.law_head != law.law_head ||
      receipt.law_digest != law.canonical_digest ||
      receipt.body_set_digest != bodies.canonical_digest ||
      receipt.material_set_digest != materials.canonical_digest ||
      receipt.contact_set_digest != contacts.canonical_digest ||
      receipt.receipt_digest != admission_digest(receipt))
    return SolverStatusV1::InvalidAdmissionReceipt;
  std::uint64_t prior_body_key = 0;
  for (std::size_t index = 0; index < bodies.body_count; ++index) {
    const auto& body = bodies.bodies[index];
    if (body.body_id == 0 || body.stable_order_key == 0 ||
        body.stable_order_key <= prior_body_key || body.dimension != kD4SolverDimensionV1 ||
        body.law_head != law.law_head)
      return SolverStatusV1::DuplicateIdentityOrOrderKey;
    if (body.shape.kind == contracts::ShapeKindV1::Hyperbox) {
      for (std::size_t row = 0; row < 4; ++row)
        for (std::size_t column = 0; column < 4; ++column) {
          const auto expected = row == column ? kOne : 0;
          if (body.orientation.frame_q32[row * contracts::kMaximumAxesV1 + column] !=
              expected)
            return SolverStatusV1::UnsupportedMetricOrOrientation;
        }
    }
    for (std::size_t earlier = 0; earlier < index; ++earlier)
      if (bodies.bodies[earlier].body_id == body.body_id)
        return SolverStatusV1::DuplicateIdentityOrOrderKey;
    prior_body_key = body.stable_order_key;
  }
  std::uint64_t prior_material_key = 0;
  for (std::size_t index = 0; index < materials.material_count; ++index) {
    const auto& material = materials.materials[index];
    if (material.material_id == 0 || material.stable_order_key == 0 ||
        material.stable_order_key <= prior_material_key)
      return SolverStatusV1::DuplicateIdentityOrOrderKey;
    for (std::size_t earlier = 0; earlier < index; ++earlier)
      if (materials.materials[earlier].material_id == material.material_id)
        return SolverStatusV1::DuplicateIdentityOrOrderKey;
    prior_material_key = material.stable_order_key;
  }
  return SolverStatusV1::Ready;
}

bool cancelled(const SolverExecutionV1& execution, SolverPhaseV1 phase) noexcept {
  return execution.cancel_before_phase == phase;
}

}  // namespace

std::uint64_t solver_receipt_digest_v1(const SolverReceiptV1& receipt) noexcept {
  Encoder encoder{};
  encoder.byte(static_cast<std::uint8_t>(receipt.status));
  for (const auto value : receipt.reserved) encoder.byte(value);
  encoder.u32(receipt.solver_version);
  encoder.byte(receipt.dimension);
  encoder.byte(receipt.substeps);
  encoder.byte(receipt.solver_iterations);
  encoder.byte(receipt.reserved0);
  encoder.u64(receipt.law_digest);
  encoder.u64(receipt.admission_receipt_digest);
  encoder.u64(receipt.input_body_set_digest);
  encoder.u64(receipt.input_material_set_digest);
  encoder.u64(receipt.input_contact_set_digest);
  encoder.u64(receipt.output_body_set_digest);
  encoder.u64(receipt.output_contact_set_digest);
  encoder.u32(receipt.broadphase_pairs);
  encoder.u32(receipt.ccd_work_units);
  encoder.u32(receipt.total_work_units);
  encoder.u32(receipt.reserved1);
  return encoder.hash;
}

SolverStatusV1 solve_d4_rigid_contacts_v1(
    const contracts::DynamicsLawV1& law, const contracts::BodySetV1& bodies,
    const contracts::MaterialSetV1& materials,
    const contracts::ContactSetV1& admitted_contacts,
    const contracts::DynamicsAdmissionReceiptV1& admission_receipt,
    const SolverExecutionV1& execution, SolverOutputV1& output) noexcept {
  if (cancelled(execution, SolverPhaseV1::Admission)) return SolverStatusV1::Cancelled;
  const auto input_status = validate_solver_inputs(
      law, bodies, materials, admitted_contacts, admission_receipt, execution);
  if (input_status != SolverStatusV1::Ready) return input_status;

  SolverOutputV1 candidate{};
  candidate.bodies = bodies;
  WorkCounter work{.deadline = execution.work_unit_deadline};
  std::array<Pair, kMaximumPairs> pairs{};
  std::size_t pair_count = 0;
  if (cancelled(execution, SolverPhaseV1::Broadphase)) return SolverStatusV1::Cancelled;
  auto status = build_broadphase_pairs(law, bodies, pairs, pair_count, work);
  if (status != SolverStatusV1::Ready) return status;

  std::array<GeneratedContact, contracts::kMaximumContactsV1> events{};
  std::size_t event_count = 0;
  std::uint32_t ccd_work_units = 0;
  const auto substep_denominator =
      static_cast<std::int64_t>(law.tick_hz * law.substeps);
  const auto dt = kOne / substep_denominator;
  for (std::uint8_t substep = 0; substep < law.substeps; ++substep) {
    if (cancelled(execution, SolverPhaseV1::Integration)) return SolverStatusV1::Cancelled;
    std::array<std::array<std::int64_t, 4>, contracts::kMaximumBodiesV1> old_positions{};
    for (std::size_t index = 0; index < candidate.bodies.body_count; ++index) {
      for (std::size_t axis = 0; axis < 4; ++axis)
        old_positions[index][axis] = candidate.bodies.bodies[index].position_q32[axis];
      if (!work.consume()) return SolverStatusV1::WorkUnitDeadlineExceeded;
      status = integrate_body(candidate.bodies.bodies[index], dt);
      if (status != SolverStatusV1::Ready) return status;
    }

    if (cancelled(execution, SolverPhaseV1::ContactGeneration))
      return SolverStatusV1::Cancelled;
    std::array<GeneratedContact, contracts::kMaximumContactsV1> current{};
    std::size_t current_count = 0;
    for (std::size_t pair_index = 0; pair_index < pair_count; ++pair_index) {
      if (!work.consume()) return SolverStatusV1::WorkUnitDeadlineExceeded;
      auto& body_a = candidate.bodies.bodies[pairs[pair_index].a];
      auto& body_b = candidate.bodies.bodies[pairs[pair_index].b];
      contracts::ContactV1 contact{};
      bool touching = false;
      status = discrete_contact(body_a, body_b, contact, touching);
      if (status != SolverStatusV1::Ready) return status;
      if (!touching) {
        if (ccd_work_units >= law.max_ccd_work_units)
          return SolverStatusV1::CcdWorkCapacityExceeded;
        ++ccd_work_units;
        status = swept_contact(body_a, body_b, old_positions[pairs[pair_index].a],
                               old_positions[pairs[pair_index].b], contact, touching);
        if (status != SolverStatusV1::Ready) return status;
      }
      if (!touching) continue;
      if (current_count >= current.size())
        return SolverStatusV1::ContactCapacityExceeded;
      fill_contact_identity(law, body_a, body_b, contact);
      current[current_count++] = {.pair = pairs[pair_index], .contact = contact};
      auto existing = event_count;
      for (std::size_t index = 0; index < event_count; ++index)
        if (events[index].contact.body_a_id == contact.body_a_id &&
            events[index].contact.body_b_id == contact.body_b_id) {
          existing = index;
          break;
        }
      if (existing == event_count) {
        if (event_count >= events.size()) return SolverStatusV1::ContactCapacityExceeded;
        ++event_count;
      }
      events[existing] = {.pair = pairs[pair_index], .contact = contact};
    }

    if (cancelled(execution, SolverPhaseV1::ConstraintSolve))
      return SolverStatusV1::Cancelled;
    for (std::uint8_t iteration = 0; iteration < law.solver_iterations; ++iteration) {
      for (std::size_t index = 0; index < current_count; ++index) {
        if (!work.consume()) return SolverStatusV1::WorkUnitDeadlineExceeded;
        auto& body_a = candidate.bodies.bodies[current[index].pair.a];
        auto& body_b = candidate.bodies.bodies[current[index].pair.b];
        status = apply_contact_response(body_a, body_b, materials,
                                        current[index].contact, iteration == 0);
        if (status != SolverStatusV1::Ready) return status;
      }
    }
  }

  std::sort(events.begin(), events.begin() + event_count,
            [](const GeneratedContact& left, const GeneratedContact& right) {
              if (left.contact.body_a_id != right.contact.body_a_id)
                return left.contact.body_a_id < right.contact.body_a_id;
              return left.contact.body_b_id < right.contact.body_b_id;
            });
  candidate.contacts.contact_count = static_cast<std::uint32_t>(event_count);
  for (std::size_t index = 0; index < event_count; ++index) {
    events[index].contact.stable_order_key = static_cast<std::uint64_t>(index + 1);
    candidate.contacts.contacts[index] = events[index].contact;
  }
  contracts::seal_body_set_v1(candidate.bodies);
  contracts::seal_contact_set_v1(candidate.contacts);
  candidate.receipt = {
      .status = SolverStatusV1::Ready,
      .solver_version = kD4RigidContactSolverVersionV1,
      .dimension = kD4SolverDimensionV1,
      .substeps = law.substeps,
      .solver_iterations = law.solver_iterations,
      .law_digest = law.canonical_digest,
      .admission_receipt_digest = admission_receipt.receipt_digest,
      .input_body_set_digest = bodies.canonical_digest,
      .input_material_set_digest = materials.canonical_digest,
      .input_contact_set_digest = admitted_contacts.canonical_digest,
      .output_body_set_digest = candidate.bodies.canonical_digest,
      .output_contact_set_digest = candidate.contacts.canonical_digest,
      .broadphase_pairs = static_cast<std::uint32_t>(pair_count),
      .ccd_work_units = ccd_work_units,
      .total_work_units = work.used,
  };
  candidate.receipt.receipt_digest = solver_receipt_digest_v1(candidate.receipt);
  if (cancelled(execution, SolverPhaseV1::Commit)) return SolverStatusV1::Cancelled;
  output = candidate;
  return SolverStatusV1::Ready;
}

}  // namespace latticewake::physics::dynamics::solver
