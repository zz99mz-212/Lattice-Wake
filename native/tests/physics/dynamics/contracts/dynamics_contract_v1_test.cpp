#include "physics/dynamics/contracts/dynamics_contract_v1.hpp"

#include <cstdlib>
#include <iostream>
#include <limits>

namespace dynamics = latticewake::physics::dynamics::contracts;

namespace {

void expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    std::exit(1);
  }
}

dynamics::DynamicsLawV1 make_law(std::uint8_t dimension) {
  dynamics::DynamicsLawV1 law{};
  law.law_id = 100;
  law.law_generation = 2;
  law.law_head = 900;
  law.parent_law_head = 800;
  law.universe_id = 101;
  law.world_id = 202;
  law.axis_schema_digest = 303;
  law.coordinate_head = 404;
  law.reference_frame_id = 505;
  law.axis_ablation_receipt_id = 606;
  law.dimension = dimension;
  law.operational_axis_mask = static_cast<std::uint16_t>((UINT32_C(1) << dimension) - 1U);
  law.tick_hz = dynamics::kCanonicalTickHzV1;
  law.substeps = 3;
  law.solver_iterations = 3;
  law.length_unit_id = 1;
  law.mass_unit_id = 2;
  law.time_unit_id = 3;
  law.velocity_unit_id = 4;
  law.force_unit_id = 5;
  law.angular_rate_unit_id = 6;
  law.compliance_unit_id = 7;
  law.damping_unit_id = 8;
  law.metric.metric_id = 707;
  law.metric.metric_head = 808;
  law.metric.dimension = dimension;
  for (std::size_t axis = 0; axis < dimension; ++axis)
    law.metric.diagonal_q32[axis] = dynamics::kFixedPointOneV1;
  law.broadphase = dynamics::BroadphasePolicyV1::StableSweepAndPrune;
  law.ccd = dynamics::CcdPolicyV1::ConservativeAdvancement;
  law.max_bodies = dynamics::kMaximumBodiesV1;
  law.max_contacts = dynamics::kMaximumContactsV1;
  law.max_broadphase_pairs = 496;
  law.max_ccd_work_units = 512;
  for (std::size_t index = 0; index < law.units.size(); ++index) {
    law.units[index] = {.unit_id = static_cast<std::uint32_t>(index + 1),
                        .kind = static_cast<dynamics::UnitKindV1>(index + 1),
                        .q_fractional_bits = dynamics::kFixedPointFractionalBitsV1,
                        .scale_numerator = 1,
                        .scale_denominator = 1};
  }
  dynamics::seal_law_v1(law);
  return law;
}

dynamics::DynamicsApplicationContextV1 context_for(const dynamics::DynamicsLawV1& law) {
  return {.universe_id = law.universe_id,
          .world_id = law.world_id,
          .axis_schema_digest = law.axis_schema_digest,
          .coordinate_head = law.coordinate_head,
          .reference_frame_id = law.reference_frame_id,
          .metric_head = law.metric.metric_head,
          .active_law_head = law.law_head};
}

dynamics::MaterialSetV1 materials_for(const dynamics::DynamicsLawV1& law) {
  dynamics::MaterialSetV1 materials{};
  materials.material_count = 1;
  materials.materials[0] = {.material_id = 7,
                             .law_head = law.law_head,
                             .stable_order_key = 70,
                             .friction_q32 = dynamics::kFixedPointOneV1,
                             .restitution_q32 = dynamics::kFixedPointOneV1 / 2,
                             .compliance_q32 = 0,
                             .damping_q32 = dynamics::kFixedPointOneV1 / 4};
  dynamics::seal_material_set_v1(materials);
  return materials;
}

dynamics::BodySetV1 bodies_for(const dynamics::DynamicsLawV1& law) {
  dynamics::BodySetV1 bodies{};
  bodies.body_count = 1;
  auto& body = bodies.bodies[0];
  body.body_id = 10;
  body.stable_order_key = 100;
  body.law_head = law.law_head;
  body.coordinate_head = law.coordinate_head;
  body.metric_head = law.metric.metric_head;
  body.reference_frame_id = law.reference_frame_id;
  body.material_id = 7;
  body.length_unit_id = law.length_unit_id;
  body.mass_unit_id = law.mass_unit_id;
  body.velocity_unit_id = law.velocity_unit_id;
  body.force_unit_id = law.force_unit_id;
  body.angular_rate_unit_id = law.angular_rate_unit_id;
  body.dimension = law.dimension;
  body.mass_q32 = dynamics::kFixedPointOneV1;
  body.inverse_mass_q32 = dynamics::kFixedPointOneV1;
  body.shape = {.kind = dynamics::ShapeKindV1::Hypersphere,
                .dimension = law.dimension,
                .length_unit_id = law.length_unit_id,
                .radius_q32 = dynamics::kFixedPointOneV1};
  body.orientation.dimension = law.dimension;
  for (std::size_t axis = 0; axis < law.dimension; ++axis)
    body.orientation.frame_q32[axis * dynamics::kMaximumAxesV1 + axis] =
        dynamics::kFixedPointOneV1;
  dynamics::seal_body_set_v1(bodies);
  return bodies;
}

dynamics::ContactSetV1 contacts_for() {
  dynamics::ContactSetV1 contacts{};
  dynamics::seal_contact_set_v1(contacts);
  return contacts;
}

bool same_receipt(const dynamics::DynamicsAdmissionReceiptV1& left,
                  const dynamics::DynamicsAdmissionReceiptV1& right) {
  return left.status == right.status && left.law_head == right.law_head &&
         left.law_digest == right.law_digest && left.body_set_digest == right.body_set_digest &&
         left.material_set_digest == right.material_set_digest &&
         left.contact_set_digest == right.contact_set_digest &&
         left.receipt_digest == right.receipt_digest;
}

void test_roundtrip_d4_to_d12_and_budget_literals() {
  static_assert(sizeof(dynamics::BodySetV1) <= dynamics::kMaximumBodySetCanonicalBytesV1);
  static_assert(sizeof(dynamics::ContactSetV1) <= dynamics::kMaximumContactSetCanonicalBytesV1);
  for (std::uint8_t dimension = dynamics::kMinimumOperationalDimensionV1;
       dimension <= dynamics::kMaximumOperationalDimensionV1; ++dimension) {
    const auto law = make_law(dimension);
    const auto context = context_for(law);
    const auto receipt = dynamics::validate_law_v1(law, context);
    const auto materials = materials_for(law);
    const auto bodies = bodies_for(law);
    const auto contacts = contacts_for();
    dynamics::DynamicsAdmissionReceiptV1 admitted{};
    expect(dynamics::validate_law_v1(law) == dynamics::DynamicsStatusV1::Ready &&
               receipt.status == dynamics::DynamicsStatusV1::Ready &&
               dynamics::admit_dynamics_state_v1(law, context, receipt, bodies, materials, contacts,
                                                  false, admitted) == dynamics::DynamicsStatusV1::Ready &&
               admitted.status == dynamics::DynamicsStatusV1::Ready,
           "each literal D4-D12 law round-trips through deterministic state admission");
    expect(law.tick_hz == 60 && law.substeps >= 2 && law.substeps <= 4 &&
               law.solver_iterations >= 2 && law.solver_iterations <= 4 && law.max_bodies == 32 &&
               law.max_contacts == 128 && law.max_broadphase_pairs == 496 &&
               law.max_ccd_work_units == 512 &&
               law.canonical_size <= dynamics::kMaximumLawCanonicalBytesV1 &&
               bodies.canonical_size <= dynamics::kMaximumBodySetCanonicalBytesV1 &&
               contacts.canonical_size <= dynamics::kMaximumContactSetCanonicalBytesV1,
           "literal 60Hz, 2-4 iteration, fixed-capacity body/contact and work budgets remain pinned");
  }
}

void test_heads_units_axis_ablation_and_order_reject() {
  const auto law = make_law(4);
  const auto context = context_for(law);
  const auto receipt = dynamics::validate_law_v1(law, context);
  const auto materials = materials_for(law);
  const auto bodies = bodies_for(law);
  const auto contacts = contacts_for();
  auto ablated = law;
  ablated.operational_axis_mask = 0x7U;
  dynamics::seal_law_v1(ablated);
  expect(dynamics::validate_law_v1(ablated) == dynamics::DynamicsStatusV1::AxisAblationRejected,
         "a missing operational axis rejects rather than decorative dimension labeling");
  auto stale_context = context;
  ++stale_context.active_law_head;
  expect(dynamics::validate_law_v1(law, stale_context).status == dynamics::DynamicsStatusV1::StaleLawHead,
         "stale law head rejects before body admission");
  auto stale_body = bodies;
  ++stale_body.bodies[0].coordinate_head;
  dynamics::seal_body_set_v1(stale_body);
  dynamics::DynamicsAdmissionReceiptV1 output{};
  expect(dynamics::admit_dynamics_state_v1(law, context, receipt, stale_body, materials, contacts,
                                            false, output) == dynamics::DynamicsStatusV1::StaleCoordinateHead,
         "stale coordinate/frame head rejects before a future solver can consume it");
  auto mismatched = bodies;
  mismatched.bodies[0].velocity_unit_id++;
  dynamics::seal_body_set_v1(mismatched);
  expect(dynamics::admit_dynamics_state_v1(law, context, receipt, mismatched, materials, contacts,
                                            false, output) == dynamics::DynamicsStatusV1::UnitMismatch,
         "body unit mismatch rejects before a solver can consume it");
  auto duplicate = bodies;
  duplicate.body_count = 2;
  duplicate.bodies[1] = duplicate.bodies[0];
  duplicate.bodies[1].body_id = 11;
  dynamics::seal_body_set_v1(duplicate);
  expect(dynamics::admit_dynamics_state_v1(law, context, receipt, duplicate, materials, contacts,
                                            false, output) ==
             dynamics::DynamicsStatusV1::DuplicateOrUnsortedOrderKey,
         "duplicate stable order keys reject deterministically");
}

void test_canonical_reserved_range_and_cancellation_negative_controls() {
  const auto law = make_law(4);
  const auto context = context_for(law);
  const auto receipt = dynamics::validate_law_v1(law, context);
  const auto materials = materials_for(law);
  const auto contacts = contacts_for();
  const auto bodies = bodies_for(law);
  auto tampered = law;
  ++tampered.canonical_digest;
  expect(dynamics::validate_law_v1(tampered) == dynamics::DynamicsStatusV1::NonCanonicalDigest,
         "tampered canonical law digest rejects");
  auto reserved = bodies;
  reserved.bodies[0].reserved1[0] = 1;
  dynamics::seal_body_set_v1(reserved);
  dynamics::DynamicsAdmissionReceiptV1 output{};
  expect(dynamics::admit_dynamics_state_v1(law, context, receipt, reserved, materials, contacts,
                                            false, output) == dynamics::DynamicsStatusV1::ReservedNonZero,
         "reserved nonzero body bytes reject");
  auto overflow = bodies;
  overflow.bodies[0].mass_q32 = std::numeric_limits<std::int64_t>::min();
  dynamics::seal_body_set_v1(overflow);
  expect(dynamics::admit_dynamics_state_v1(law, context, receipt, overflow, materials, contacts,
                                            false, output) ==
             dynamics::DynamicsStatusV1::FixedPointRangeOverflow,
         "unrepresentable fixed-point range rejects without wraparound");
  output = {.status = dynamics::DynamicsStatusV1::InvalidReceipt,
            .law_head = 3,
            .law_digest = 4,
            .body_set_digest = 5,
            .material_set_digest = 6,
            .contact_set_digest = 7,
            .receipt_digest = 8};
  const auto before = output;
  expect(dynamics::admit_dynamics_state_v1(law, context, receipt, bodies, materials, contacts,
                                            true, output) == dynamics::DynamicsStatusV1::Cancelled &&
               same_receipt(output, before),
         "cancellation leaves caller output unchanged");
  auto detail = dynamics::DerivedDetailRequestV1{.tier = dynamics::DerivedDetailTierV1::Consumer,
                                                  .law_digest = law.canonical_digest,
                                                  .requested_visual_detail = 1};
  const auto canonical_digest = law.canonical_digest;
  detail.tier = dynamics::DerivedDetailTierV1::Prosumer;
  expect(dynamics::validate_detail_request_v1(law, detail) == dynamics::DynamicsStatusV1::Ready &&
               canonical_digest == law.canonical_digest,
         "hardware tier changes only derived detail and never canonical physics rules");
}

}  // namespace

int main() {
  test_roundtrip_d4_to_d12_and_budget_literals();
  test_heads_units_axis_ablation_and_order_reject();
  test_canonical_reserved_range_and_cancellation_negative_controls();
  return 0;
}
