#include "physics/dynamics/contracts/dynamics_contract_v1.hpp"

#include <limits>
#include <utility>

namespace latticewake::physics::dynamics::contracts {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::uint32_t kBaselineBroadphasePairs = 496;
constexpr std::uint32_t kBaselineCcdWorkUnits = 512;

struct Encoder final {
  std::uint64_t hash = kFnvOffset;
  std::uint32_t size = 0;

  void byte(std::uint8_t value) noexcept {
    hash ^= value;
    hash *= kFnvPrime;
    ++size;
  }
  void u16(std::uint16_t value) noexcept {
    byte(static_cast<std::uint8_t>(value));
    byte(static_cast<std::uint8_t>(value >> 8U));
  }
  void u32(std::uint32_t value) noexcept {
    for (std::uint32_t i = 0; i < 4; ++i)
      byte(static_cast<std::uint8_t>(value >> (i * 8U)));
  }
  void u64(std::uint64_t value) noexcept {
    for (std::uint32_t i = 0; i < 8; ++i)
      byte(static_cast<std::uint8_t>(value >> (i * 8U)));
  }
  void i64(std::int64_t value) noexcept { u64(static_cast<std::uint64_t>(value)); }
};

template <std::size_t Count>
bool all_zero(const std::array<std::uint8_t, Count>& values) noexcept {
  for (const auto value : values)
    if (value != 0) return false;
  return true;
}

template <typename Value>
bool object_is_zero(const Value& value) noexcept {
  const auto* bytes = reinterpret_cast<const unsigned char*>(&value);
  for (std::size_t i = 0; i < sizeof(Value); ++i)
    if (bytes[i] != 0) return false;
  return true;
}

bool valid_dimension(std::uint8_t dimension) noexcept {
  return dimension >= kMinimumOperationalDimensionV1 &&
         dimension <= kMaximumOperationalDimensionV1;
}

std::uint16_t active_axis_mask(std::uint8_t dimension) noexcept {
  return static_cast<std::uint16_t>((UINT32_C(1) << dimension) - 1U);
}

std::size_t plane_count(std::uint8_t dimension) noexcept {
  return (static_cast<std::size_t>(dimension) * (dimension - 1U)) / 2U;
}

bool valid_unit_kind(UnitKindV1 kind) noexcept {
  return kind >= UnitKindV1::Length && kind <= UnitKindV1::Damping;
}

bool valid_q32(std::int64_t value) noexcept {
  return value != std::numeric_limits<std::int64_t>::min();
}

bool bounded_unit_q32(std::int64_t value) noexcept {
  return valid_q32(value) && value >= -kFixedPointOneV1 && value <= kFixedPointOneV1;
}

void encode_unit(Encoder& encoder, const UnitDefinitionV1& value) noexcept {
  encoder.u32(value.unit_id);
  encoder.byte(static_cast<std::uint8_t>(value.kind));
  encoder.byte(value.q_fractional_bits);
  encoder.u16(value.reserved0);
  encoder.u64(value.scale_numerator);
  encoder.u64(value.scale_denominator);
}

void encode_metric(Encoder& encoder, const MetricDefinitionV1& value) noexcept {
  encoder.u64(value.metric_id);
  encoder.u64(value.metric_head);
  encoder.byte(value.dimension);
  for (const auto reserved : value.reserved) encoder.byte(reserved);
  for (const auto coefficient : value.diagonal_q32) encoder.i64(coefficient);
}

void encode_law(Encoder& encoder, const DynamicsLawV1& value) noexcept {
  encoder.u32(value.contract_version);
  encoder.u32(0);
  encoder.u64(value.law_id);
  encoder.u64(value.law_generation);
  encoder.u64(value.law_head);
  encoder.u64(value.parent_law_head);
  encoder.u64(value.universe_id);
  encoder.u64(value.world_id);
  encoder.u64(value.axis_schema_digest);
  encoder.u64(value.coordinate_head);
  encoder.u64(value.reference_frame_id);
  encoder.u64(value.axis_ablation_receipt_id);
  encoder.u16(value.operational_axis_mask);
  encoder.byte(value.dimension);
  encoder.byte(value.substeps);
  encoder.byte(value.solver_iterations);
  for (const auto reserved : value.reserved0) encoder.byte(reserved);
  encoder.u32(value.tick_hz);
  encoder.u32(value.length_unit_id);
  encoder.u32(value.mass_unit_id);
  encoder.u32(value.time_unit_id);
  encoder.u32(value.velocity_unit_id);
  encoder.u32(value.force_unit_id);
  encoder.u32(value.angular_rate_unit_id);
  encoder.u32(value.compliance_unit_id);
  encoder.u32(value.damping_unit_id);
  encode_metric(encoder, value.metric);
  encoder.byte(static_cast<std::uint8_t>(value.broadphase));
  encoder.byte(static_cast<std::uint8_t>(value.ccd));
  for (const auto reserved : value.reserved1) encoder.byte(reserved);
  for (const auto& unit : value.units) encode_unit(encoder, unit);
  encoder.u32(value.max_bodies);
  encoder.u32(value.max_contacts);
  encoder.u32(value.max_broadphase_pairs);
  encoder.u32(value.max_ccd_work_units);
  for (const auto reserved : value.reserved2) encoder.byte(reserved);
}

void encode_shape(Encoder& encoder, const ShapeDescriptorV1& value) noexcept {
  encoder.byte(static_cast<std::uint8_t>(value.kind));
  encoder.byte(value.dimension);
  encoder.u16(value.reserved0);
  encoder.u32(value.length_unit_id);
  encoder.i64(value.radius_q32);
  for (const auto extent : value.half_extents_q32) encoder.i64(extent);
}

void encode_orientation(Encoder& encoder, const NDimensionalOrientationV1& value) noexcept {
  encoder.byte(value.dimension);
  for (const auto reserved : value.reserved) encoder.byte(reserved);
  for (const auto component : value.frame_q32) encoder.i64(component);
  for (const auto component : value.angular_velocity_q32) encoder.i64(component);
}

void encode_body(Encoder& encoder, const BodyStateV1& value) noexcept {
  encoder.u64(value.body_id);
  encoder.u64(value.stable_order_key);
  encoder.u64(value.law_head);
  encoder.u64(value.coordinate_head);
  encoder.u64(value.metric_head);
  encoder.u64(value.reference_frame_id);
  encoder.u32(value.material_id);
  encoder.u32(value.length_unit_id);
  encoder.u32(value.mass_unit_id);
  encoder.u32(value.velocity_unit_id);
  encoder.u32(value.force_unit_id);
  encoder.u32(value.angular_rate_unit_id);
  encoder.byte(value.dimension);
  for (const auto reserved : value.reserved0) encoder.byte(reserved);
  encoder.i64(value.mass_q32);
  encoder.i64(value.inverse_mass_q32);
  for (const auto component : value.position_q32) encoder.i64(component);
  for (const auto component : value.velocity_q32) encoder.i64(component);
  for (const auto component : value.force_q32) encoder.i64(component);
  encode_shape(encoder, value.shape);
  encode_orientation(encoder, value.orientation);
  for (const auto reserved : value.reserved1) encoder.byte(reserved);
}

void encode_material(Encoder& encoder, const MaterialV1& value) noexcept {
  encoder.u32(value.material_id);
  encoder.u32(value.reserved0);
  encoder.u64(value.law_head);
  encoder.u64(value.stable_order_key);
  encoder.i64(value.friction_q32);
  encoder.i64(value.restitution_q32);
  encoder.i64(value.compliance_q32);
  encoder.i64(value.damping_q32);
  for (const auto reserved : value.reserved1) encoder.byte(reserved);
}

void encode_contact(Encoder& encoder, const ContactV1& value) noexcept {
  encoder.u64(value.contact_id);
  encoder.u64(value.stable_order_key);
  encoder.u64(value.law_head);
  encoder.u64(value.metric_head);
  encoder.u64(value.body_a_id);
  encoder.u64(value.body_b_id);
  encoder.byte(value.dimension);
  for (const auto reserved : value.reserved0) encoder.byte(reserved);
  encoder.i64(value.penetration_q32);
  for (const auto component : value.normal_q32) encoder.i64(component);
  for (const auto reserved : value.reserved1) encoder.byte(reserved);
}

Encoder encode_body_set(const BodySetV1& value) noexcept {
  Encoder encoder{};
  encoder.u32(value.contract_version);
  encoder.u32(0);
  encoder.u32(value.body_count);
  for (const auto reserved : value.reserved) encoder.byte(reserved);
  for (const auto& body : value.bodies) encode_body(encoder, body);
  return encoder;
}

Encoder encode_material_set(const MaterialSetV1& value) noexcept {
  Encoder encoder{};
  encoder.u32(value.contract_version);
  encoder.u32(0);
  encoder.u32(value.material_count);
  for (const auto reserved : value.reserved) encoder.byte(reserved);
  for (const auto& material : value.materials) encode_material(encoder, material);
  return encoder;
}

Encoder encode_contact_set(const ContactSetV1& value) noexcept {
  Encoder encoder{};
  encoder.u32(value.contract_version);
  encoder.u32(0);
  encoder.u32(value.contact_count);
  for (const auto reserved : value.reserved) encoder.byte(reserved);
  for (const auto& contact : value.contacts) encode_contact(encoder, contact);
  return encoder;
}

const UnitDefinitionV1* find_unit(const DynamicsLawV1& law, std::uint32_t id) noexcept {
  for (const auto& unit : law.units)
    if (unit.unit_id == id) return &unit;
  return nullptr;
}

bool has_kind(const DynamicsLawV1& law, std::uint32_t id, UnitKindV1 kind) noexcept {
  const auto* unit = find_unit(law, id);
  return unit != nullptr && unit->kind == kind;
}

bool valid_active_and_inactive_vector(const std::array<std::int64_t, kMaximumAxesV1>& values,
                                      std::uint8_t dimension) noexcept {
  for (std::size_t i = 0; i < kMaximumAxesV1; ++i) {
    if (!valid_q32(values[i])) return false;
    if (i >= dimension && values[i] != 0) return false;
  }
  return true;
}

bool valid_orientation(const NDimensionalOrientationV1& orientation,
                       std::uint8_t dimension) noexcept {
  if (orientation.dimension != dimension || !all_zero(orientation.reserved)) return false;
  for (std::size_t row = 0; row < kMaximumAxesV1; ++row) {
    std::size_t nonzero = 0;
    for (std::size_t column = 0; column < kMaximumAxesV1; ++column) {
      const auto value = orientation.frame_q32[row * kMaximumAxesV1 + column];
      if (!valid_q32(value)) return false;
      if (row >= dimension || column >= dimension) {
        if (value != 0) return false;
      } else {
        // V1 admits exact signed-permutation frames. This is an orthogonal
        // Q32 representation with no rounding ambiguity; later solvers may
        // extend the versioned validator to general fixed-point frames.
        if (value != 0 && value != kFixedPointOneV1 && value != -kFixedPointOneV1)
          return false;
        if (value != 0) ++nonzero;
      }
    }
    if (row < dimension && nonzero != 1) return false;
  }
  for (std::size_t column = 0; column < dimension; ++column) {
    std::size_t nonzero = 0;
    for (std::size_t row = 0; row < dimension; ++row)
      if (orientation.frame_q32[row * kMaximumAxesV1 + column] != 0) ++nonzero;
    if (nonzero != 1) return false;
  }
  const auto active_planes = plane_count(dimension);
  for (std::size_t plane = 0; plane < kMaximumPlanesV1; ++plane)
    if (!valid_q32(orientation.angular_velocity_q32[plane]) ||
        (plane >= active_planes && orientation.angular_velocity_q32[plane] != 0))
      return false;
  return true;
}

bool valid_shape(const ShapeDescriptorV1& shape, const DynamicsLawV1& law) noexcept {
  if (shape.dimension != law.dimension || shape.length_unit_id != law.length_unit_id ||
      shape.reserved0 != 0 || !valid_q32(shape.radius_q32))
    return false;
  if (shape.kind == ShapeKindV1::Hypersphere) {
    if (shape.radius_q32 <= 0) return false;
    for (const auto extent : shape.half_extents_q32)
      if (extent != 0) return false;
    return true;
  }
  if (shape.kind != ShapeKindV1::Hyperbox || shape.radius_q32 != 0) return false;
  for (std::size_t axis = 0; axis < kMaximumAxesV1; ++axis) {
    const auto extent = shape.half_extents_q32[axis];
    if (!valid_q32(extent) || (axis < law.dimension ? extent <= 0 : extent != 0)) return false;
  }
  return true;
}

bool receipt_matches(const DynamicsLawV1& law, const DynamicsApplicationContextV1& context,
                     const DynamicsValidationReceiptV1& receipt) noexcept {
  const auto expected = validate_law_v1(law, context);
  return expected.status == DynamicsStatusV1::Ready && receipt == expected;
}

bool material_exists(const MaterialSetV1& materials, std::uint32_t id) noexcept {
  for (std::size_t i = 0; i < materials.material_count; ++i)
    if (materials.materials[i].material_id == id) return true;
  return false;
}

bool body_exists(const BodySetV1& bodies, std::uint64_t id) noexcept {
  for (std::size_t i = 0; i < bodies.body_count; ++i)
    if (bodies.bodies[i].body_id == id) return true;
  return false;
}

DynamicsStatusV1 validate_materials(const DynamicsLawV1& law,
                                    const MaterialSetV1& materials) noexcept {
  if (materials.contract_version != kDynamicsContractVersionV1)
    return DynamicsStatusV1::UnsupportedContractVersion;
  if (!all_zero(materials.reserved)) return DynamicsStatusV1::ReservedNonZero;
  if (materials.material_count > kMaximumMaterialsV1) return DynamicsStatusV1::CapacityExceeded;
  if (materials.canonical_size != canonical_material_set_size_v1(materials) ||
      materials.canonical_size > kMaximumMaterialSetCanonicalBytesV1)
    return DynamicsStatusV1::NonCanonicalSize;
  if (materials.canonical_digest != canonical_material_set_digest_v1(materials))
    return DynamicsStatusV1::NonCanonicalDigest;
  std::uint64_t prior_key = 0;
  for (std::size_t i = 0; i < materials.material_count; ++i) {
    const auto& material = materials.materials[i];
    if (material.material_id == 0 || material.stable_order_key == 0)
      return DynamicsStatusV1::InvalidMaterial;
    if (material.stable_order_key <= prior_key) return DynamicsStatusV1::DuplicateOrUnsortedOrderKey;
    for (std::size_t earlier = 0; earlier < i; ++earlier)
      if (materials.materials[earlier].material_id == material.material_id)
        return DynamicsStatusV1::DuplicateOrUnsortedOrderKey;
    if (material.reserved0 != 0 || !all_zero(material.reserved1))
      return DynamicsStatusV1::ReservedNonZero;
    if (material.law_head != law.law_head) return DynamicsStatusV1::StaleLawHead;
    if (!valid_q32(material.friction_q32) || !valid_q32(material.restitution_q32) ||
        !valid_q32(material.compliance_q32) || !valid_q32(material.damping_q32))
      return DynamicsStatusV1::FixedPointRangeOverflow;
    if (material.friction_q32 < 0 || material.restitution_q32 < 0 ||
        material.restitution_q32 > kFixedPointOneV1 || material.compliance_q32 < 0 ||
        material.damping_q32 < 0)
      return DynamicsStatusV1::InvalidMaterial;
    prior_key = material.stable_order_key;
  }
  for (std::size_t i = materials.material_count; i < kMaximumMaterialsV1; ++i)
    if (!object_is_zero(materials.materials[i])) return DynamicsStatusV1::ReservedNonZero;
  return DynamicsStatusV1::Ready;
}

DynamicsStatusV1 validate_bodies(const DynamicsLawV1& law, const BodySetV1& bodies,
                                 const MaterialSetV1& materials) noexcept {
  if (bodies.contract_version != kDynamicsContractVersionV1)
    return DynamicsStatusV1::UnsupportedContractVersion;
  if (!all_zero(bodies.reserved)) return DynamicsStatusV1::ReservedNonZero;
  if (bodies.body_count > law.max_bodies) return DynamicsStatusV1::CapacityExceeded;
  if (bodies.canonical_size != canonical_body_set_size_v1(bodies) ||
      bodies.canonical_size > kMaximumBodySetCanonicalBytesV1)
    return DynamicsStatusV1::NonCanonicalSize;
  if (bodies.canonical_digest != canonical_body_set_digest_v1(bodies))
    return DynamicsStatusV1::NonCanonicalDigest;
  std::uint64_t prior_key = 0;
  for (std::size_t i = 0; i < bodies.body_count; ++i) {
    const auto& body = bodies.bodies[i];
    if (body.body_id == 0 || body.stable_order_key == 0 || body.dimension != law.dimension)
      return DynamicsStatusV1::InvalidBody;
    if (body.stable_order_key <= prior_key) return DynamicsStatusV1::DuplicateOrUnsortedOrderKey;
    for (std::size_t earlier = 0; earlier < i; ++earlier)
      if (bodies.bodies[earlier].body_id == body.body_id)
        return DynamicsStatusV1::DuplicateOrUnsortedOrderKey;
    if (!all_zero(body.reserved0) || !all_zero(body.reserved1))
      return DynamicsStatusV1::ReservedNonZero;
    if (body.law_head != law.law_head) return DynamicsStatusV1::StaleLawHead;
    if (body.coordinate_head != law.coordinate_head || body.reference_frame_id != law.reference_frame_id)
      return DynamicsStatusV1::StaleCoordinateHead;
    if (body.metric_head != law.metric.metric_head) return DynamicsStatusV1::StaleMetricHead;
    if (body.length_unit_id != law.length_unit_id || body.mass_unit_id != law.mass_unit_id ||
        body.velocity_unit_id != law.velocity_unit_id || body.force_unit_id != law.force_unit_id ||
        body.angular_rate_unit_id != law.angular_rate_unit_id)
      return DynamicsStatusV1::UnitMismatch;
    if (!material_exists(materials, body.material_id)) return DynamicsStatusV1::UnknownReference;
    if (!valid_q32(body.mass_q32) || !valid_q32(body.inverse_mass_q32))
      return DynamicsStatusV1::FixedPointRangeOverflow;
    if (body.mass_q32 < 0 ||
        body.inverse_mass_q32 < 0 || ((body.mass_q32 == 0) != (body.inverse_mass_q32 == 0)) ||
        !valid_active_and_inactive_vector(body.position_q32, law.dimension) ||
        !valid_active_and_inactive_vector(body.velocity_q32, law.dimension) ||
        !valid_active_and_inactive_vector(body.force_q32, law.dimension))
      return DynamicsStatusV1::InvalidBody;
    if (!valid_shape(body.shape, law)) return DynamicsStatusV1::InvalidShape;
    if (!valid_orientation(body.orientation, law.dimension)) return DynamicsStatusV1::InvalidOrientation;
    prior_key = body.stable_order_key;
  }
  for (std::size_t i = bodies.body_count; i < kMaximumBodiesV1; ++i)
    if (!object_is_zero(bodies.bodies[i])) return DynamicsStatusV1::ReservedNonZero;
  return DynamicsStatusV1::Ready;
}

DynamicsStatusV1 validate_contacts(const DynamicsLawV1& law, const BodySetV1& bodies,
                                   const ContactSetV1& contacts) noexcept {
  if (contacts.contract_version != kDynamicsContractVersionV1)
    return DynamicsStatusV1::UnsupportedContractVersion;
  if (!all_zero(contacts.reserved)) return DynamicsStatusV1::ReservedNonZero;
  if (contacts.contact_count > law.max_contacts) return DynamicsStatusV1::CapacityExceeded;
  if (contacts.canonical_size != canonical_contact_set_size_v1(contacts) ||
      contacts.canonical_size > kMaximumContactSetCanonicalBytesV1)
    return DynamicsStatusV1::NonCanonicalSize;
  if (contacts.canonical_digest != canonical_contact_set_digest_v1(contacts))
    return DynamicsStatusV1::NonCanonicalDigest;
  std::uint64_t prior_key = 0;
  for (std::size_t i = 0; i < contacts.contact_count; ++i) {
    const auto& contact = contacts.contacts[i];
    if (contact.contact_id == 0 || contact.stable_order_key == 0 || contact.dimension != law.dimension ||
        !all_zero(contact.reserved0) ||
        !all_zero(contact.reserved1))
      return DynamicsStatusV1::InvalidContact;
    if (contact.stable_order_key <= prior_key) return DynamicsStatusV1::DuplicateOrUnsortedOrderKey;
    for (std::size_t earlier = 0; earlier < i; ++earlier)
      if (contacts.contacts[earlier].contact_id == contact.contact_id)
        return DynamicsStatusV1::DuplicateOrUnsortedOrderKey;
    if (contact.law_head != law.law_head) return DynamicsStatusV1::StaleLawHead;
    if (contact.metric_head != law.metric.metric_head) return DynamicsStatusV1::StaleMetricHead;
    if (contact.body_a_id == 0 || contact.body_b_id == 0 || contact.body_a_id == contact.body_b_id ||
        !body_exists(bodies, contact.body_a_id) || !body_exists(bodies, contact.body_b_id) ||
        !valid_active_and_inactive_vector(contact.normal_q32, law.dimension))
      return DynamicsStatusV1::InvalidContact;
    if (!valid_q32(contact.penetration_q32)) return DynamicsStatusV1::FixedPointRangeOverflow;
    if (contact.penetration_q32 < 0) return DynamicsStatusV1::InvalidContact;
    bool has_normal = false;
    for (std::size_t axis = 0; axis < law.dimension; ++axis) {
      if (!bounded_unit_q32(contact.normal_q32[axis])) return DynamicsStatusV1::InvalidContact;
      has_normal = has_normal || contact.normal_q32[axis] != 0;
    }
    if (!has_normal) return DynamicsStatusV1::InvalidContact;
    prior_key = contact.stable_order_key;
  }
  for (std::size_t i = contacts.contact_count; i < kMaximumContactsV1; ++i)
    if (!object_is_zero(contacts.contacts[i])) return DynamicsStatusV1::ReservedNonZero;
  return DynamicsStatusV1::Ready;
}

std::uint64_t context_digest(const DynamicsApplicationContextV1& context) noexcept {
  Encoder encoder{};
  encoder.u64(context.universe_id);
  encoder.u64(context.world_id);
  encoder.u64(context.axis_schema_digest);
  encoder.u64(context.coordinate_head);
  encoder.u64(context.reference_frame_id);
  encoder.u64(context.metric_head);
  encoder.u64(context.active_law_head);
  return encoder.hash;
}

std::uint64_t validation_receipt_digest(const DynamicsValidationReceiptV1& receipt) noexcept {
  Encoder encoder{};
  encoder.byte(static_cast<std::uint8_t>(receipt.status));
  for (const auto reserved : receipt.reserved0) encoder.byte(reserved);
  encoder.u64(receipt.law_id);
  encoder.u64(receipt.law_generation);
  encoder.u64(receipt.law_head);
  encoder.u64(receipt.law_digest);
  encoder.u64(receipt.context_digest);
  return encoder.hash;
}

std::uint64_t admission_receipt_digest(const DynamicsAdmissionReceiptV1& receipt) noexcept {
  Encoder encoder{};
  encoder.byte(static_cast<std::uint8_t>(receipt.status));
  for (const auto reserved : receipt.reserved0) encoder.byte(reserved);
  encoder.u64(receipt.law_head);
  encoder.u64(receipt.law_digest);
  encoder.u64(receipt.body_set_digest);
  encoder.u64(receipt.material_set_digest);
  encoder.u64(receipt.contact_set_digest);
  return encoder.hash;
}

}  // namespace

std::uint32_t canonical_law_size_v1(const DynamicsLawV1& value) noexcept {
  Encoder encoder{};
  encode_law(encoder, value);
  return encoder.size;
}

std::uint64_t canonical_law_digest_v1(const DynamicsLawV1& value) noexcept {
  Encoder encoder{};
  encode_law(encoder, value);
  return encoder.hash;
}

void seal_law_v1(DynamicsLawV1& value) noexcept {
  value.canonical_size = canonical_law_size_v1(value);
  value.canonical_digest = canonical_law_digest_v1(value);
}

std::uint32_t canonical_body_set_size_v1(const BodySetV1& value) noexcept {
  return encode_body_set(value).size;
}

std::uint64_t canonical_body_set_digest_v1(const BodySetV1& value) noexcept {
  return encode_body_set(value).hash;
}

void seal_body_set_v1(BodySetV1& value) noexcept {
  value.canonical_size = canonical_body_set_size_v1(value);
  value.canonical_digest = canonical_body_set_digest_v1(value);
}

std::uint32_t canonical_material_set_size_v1(const MaterialSetV1& value) noexcept {
  return encode_material_set(value).size;
}

std::uint64_t canonical_material_set_digest_v1(const MaterialSetV1& value) noexcept {
  return encode_material_set(value).hash;
}

void seal_material_set_v1(MaterialSetV1& value) noexcept {
  value.canonical_size = canonical_material_set_size_v1(value);
  value.canonical_digest = canonical_material_set_digest_v1(value);
}

std::uint32_t canonical_contact_set_size_v1(const ContactSetV1& value) noexcept {
  return encode_contact_set(value).size;
}

std::uint64_t canonical_contact_set_digest_v1(const ContactSetV1& value) noexcept {
  return encode_contact_set(value).hash;
}

void seal_contact_set_v1(ContactSetV1& value) noexcept {
  value.canonical_size = canonical_contact_set_size_v1(value);
  value.canonical_digest = canonical_contact_set_digest_v1(value);
}

DynamicsStatusV1 validate_law_v1(const DynamicsLawV1& law) noexcept {
  if (law.contract_version != kDynamicsContractVersionV1)
    return DynamicsStatusV1::UnsupportedContractVersion;
  if (!all_zero(law.reserved0) || !all_zero(law.reserved1) || !all_zero(law.reserved2))
    return DynamicsStatusV1::ReservedNonZero;
  if (law.canonical_size != canonical_law_size_v1(law) ||
      law.canonical_size > kMaximumLawCanonicalBytesV1)
    return DynamicsStatusV1::NonCanonicalSize;
  if (law.canonical_digest != canonical_law_digest_v1(law))
    return DynamicsStatusV1::NonCanonicalDigest;
  if (law.law_id == 0 || law.law_generation == 0 || law.law_head == 0 || law.universe_id == 0 ||
      law.world_id == 0 || law.axis_schema_digest == 0 || law.coordinate_head == 0 ||
      law.reference_frame_id == 0 || law.axis_ablation_receipt_id == 0)
    return DynamicsStatusV1::InvalidIdentifier;
  if (!valid_dimension(law.dimension)) return DynamicsStatusV1::InvalidDimension;
  if (law.operational_axis_mask != active_axis_mask(law.dimension))
    return DynamicsStatusV1::AxisAblationRejected;
  if (law.tick_hz != kCanonicalTickHzV1 || law.substeps < kMinimumSubstepsV1 ||
      law.substeps > kMaximumSubstepsV1 || law.solver_iterations < kMinimumSolverIterationsV1 ||
      law.solver_iterations > kMaximumSolverIterationsV1)
    return DynamicsStatusV1::InvalidTickPolicy;
  if (law.max_bodies != kMaximumBodiesV1 || law.max_contacts != kMaximumContactsV1 ||
      law.max_broadphase_pairs != kBaselineBroadphasePairs ||
      law.max_ccd_work_units != kBaselineCcdWorkUnits)
    return DynamicsStatusV1::InvalidSolverBudget;
  if (law.broadphase != BroadphasePolicyV1::StableSweepAndPrune)
    return DynamicsStatusV1::InvalidBroadphasePolicy;
  if (law.ccd != CcdPolicyV1::ConservativeAdvancement) return DynamicsStatusV1::InvalidCcdPolicy;
  if (law.metric.metric_id == 0 || law.metric.metric_head == 0 || law.metric.dimension != law.dimension ||
      !all_zero(law.metric.reserved))
    return DynamicsStatusV1::InvalidMetric;
  for (std::size_t axis = 0; axis < kMaximumAxesV1; ++axis) {
    const auto coefficient = law.metric.diagonal_q32[axis];
    if (!valid_q32(coefficient) || (axis < law.dimension ? coefficient <= 0 : coefficient != 0))
      return DynamicsStatusV1::InvalidMetric;
  }
  const std::array<std::pair<std::uint32_t, UnitKindV1>, kMaximumUnitsV1> required = {{
      {law.length_unit_id, UnitKindV1::Length}, {law.mass_unit_id, UnitKindV1::Mass},
      {law.time_unit_id, UnitKindV1::Time}, {law.velocity_unit_id, UnitKindV1::Velocity},
      {law.force_unit_id, UnitKindV1::Force}, {law.angular_rate_unit_id, UnitKindV1::AngularRate},
      {law.compliance_unit_id, UnitKindV1::Compliance}, {law.damping_unit_id, UnitKindV1::Damping},
  }};
  for (std::size_t i = 0; i < law.units.size(); ++i) {
    const auto& unit = law.units[i];
    if (unit.unit_id == 0 || !valid_unit_kind(unit.kind) ||
        unit.q_fractional_bits != kFixedPointFractionalBitsV1 || unit.reserved0 != 0 ||
        unit.scale_numerator == 0 || unit.scale_denominator == 0)
      return DynamicsStatusV1::InvalidUnit;
    for (std::size_t earlier = 0; earlier < i; ++earlier)
      if (law.units[earlier].unit_id == unit.unit_id) return DynamicsStatusV1::InvalidUnit;
  }
  for (const auto& required_unit : required)
    if (!has_kind(law, required_unit.first, required_unit.second)) return DynamicsStatusV1::UnitMismatch;
  return DynamicsStatusV1::Ready;
}

DynamicsValidationReceiptV1 validate_law_v1(
    const DynamicsLawV1& law, const DynamicsApplicationContextV1& context) noexcept {
  DynamicsValidationReceiptV1 receipt{};
  receipt.status = validate_law_v1(law);
  if (receipt.status != DynamicsStatusV1::Ready) return receipt;
  if (context.universe_id != law.universe_id || context.world_id != law.world_id ||
      context.axis_schema_digest != law.axis_schema_digest ||
      context.reference_frame_id != law.reference_frame_id)
    return receipt = {.status = DynamicsStatusV1::ForeignApplicationContext};
  if (context.coordinate_head != law.coordinate_head) return receipt = {.status = DynamicsStatusV1::StaleCoordinateHead};
  if (context.metric_head != law.metric.metric_head) return receipt = {.status = DynamicsStatusV1::StaleMetricHead};
  if (context.active_law_head != law.law_head) return receipt = {.status = DynamicsStatusV1::StaleLawHead};
  receipt = {.status = DynamicsStatusV1::Ready,
             .law_id = law.law_id,
             .law_generation = law.law_generation,
             .law_head = law.law_head,
             .law_digest = law.canonical_digest,
             .context_digest = context_digest(context)};
  receipt.receipt_digest = validation_receipt_digest(receipt);
  return receipt;
}

DynamicsStatusV1 validate_detail_request_v1(const DynamicsLawV1& law,
                                             const DerivedDetailRequestV1& request) noexcept {
  if (validate_law_v1(law) != DynamicsStatusV1::Ready) return validate_law_v1(law);
  if (request.tier != DerivedDetailTierV1::Consumer && request.tier != DerivedDetailTierV1::Prosumer)
    return DynamicsStatusV1::InvalidIdentifier;
  if (!all_zero(request.reserved0) || request.reserved1 != 0)
    return DynamicsStatusV1::ReservedNonZero;
  return request.law_digest == law.canonical_digest ? DynamicsStatusV1::Ready
                                                     : DynamicsStatusV1::NonCanonicalDigest;
}

DynamicsStatusV1 admit_dynamics_state_v1(
    const DynamicsLawV1& law, const DynamicsApplicationContextV1& context,
    const DynamicsValidationReceiptV1& law_receipt, const BodySetV1& bodies,
    const MaterialSetV1& materials, const ContactSetV1& contacts,
    bool cancellation_requested, DynamicsAdmissionReceiptV1& output) noexcept {
  if (cancellation_requested) return DynamicsStatusV1::Cancelled;
  if (!receipt_matches(law, context, law_receipt)) return DynamicsStatusV1::InvalidReceipt;
  const auto material_status = validate_materials(law, materials);
  if (material_status != DynamicsStatusV1::Ready) return material_status;
  const auto body_status = validate_bodies(law, bodies, materials);
  if (body_status != DynamicsStatusV1::Ready) return body_status;
  const auto contact_status = validate_contacts(law, bodies, contacts);
  if (contact_status != DynamicsStatusV1::Ready) return contact_status;
  DynamicsAdmissionReceiptV1 candidate{.status = DynamicsStatusV1::Ready,
                                       .law_head = law.law_head,
                                       .law_digest = law.canonical_digest,
                                       .body_set_digest = bodies.canonical_digest,
                                       .material_set_digest = materials.canonical_digest,
                                       .contact_set_digest = contacts.canonical_digest};
  candidate.receipt_digest = admission_receipt_digest(candidate);
  output = candidate;
  return DynamicsStatusV1::Ready;
}

}  // namespace latticewake::physics::dynamics::contracts
