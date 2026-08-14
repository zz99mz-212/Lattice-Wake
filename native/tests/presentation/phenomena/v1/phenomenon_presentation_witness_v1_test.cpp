#include "presentation/phenomena/v1/phenomenon_presentation_witness_v1.hpp"

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>

#include "content/catalog/d4_fixture.hpp"

namespace presentation =
    latticewake::presentation::phenomena::v1;
namespace wave = latticewake::physics::transport::waves::v1;
namespace manifest = latticewake::generation::manifest::v1;
namespace catalog = latticewake::content::catalog;

namespace {

void expect(const bool condition, const char *message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    std::exit(1);
  }
}

struct Fixture final {
  wave::WaveTransportContextV1 context{};
  wave::ContextAdmissionReceiptV1 admission{};
  wave::WavePacketBatchV1 packets{};
  wave::WaveObservationBatchV1 observations{};
  presentation::UnverifiedMobiusPresentationProposalV1 mobius{};
  presentation::PhenomenonPresentationScratchV1 scratch{};
};

wave::MatrixQ24V1 identity_matrix(const std::uint8_t dimension) {
  wave::MatrixQ24V1 result{};
  for (std::size_t axis = 0U; axis < dimension; ++axis)
    result.component[axis * wave::kMaximumAxesV1 + axis] = wave::kQ24OneV1;
  return result;
}

void initialize_context(wave::WaveTransportContextV1 &context,
                        const std::uint8_t dimension) {
  context.universe_id = UINT64_C(0x1001);
  context.world_id = UINT64_C(0x2002);

  context.metric.receipt_id = 11U;
  context.metric.metric_head = 12U;
  context.metric.universe_id = context.universe_id;
  context.metric.world_id = context.world_id;
  context.metric.coordinate_head = 13U;
  context.metric.dimension = dimension;
  context.metric.active_axis_mask = wave::active_axis_mask_v1(dimension);
  for (std::size_t axis = 0U; axis < dimension; ++axis)
    context.metric.diagonal_q24[axis] = wave::kQ24OneV1;
  context.metric.vacuum_speed_q24 = wave::kQ24OneV1;
  context.metric.maximum_path_length_q24 = 100 * wave::kQ24OneV1;
  wave::seal_metric_v1(context.metric);

  context.law.receipt_id = 21U;
  context.law.law_head = 22U;
  context.law.universe_id = context.universe_id;
  context.law.world_id = context.world_id;
  context.law.parent_law_head = 23U;
  context.law.metric_head = context.metric.metric_head;
  context.law.causal_head = 32U;
  context.law.dimension = dimension;
  context.law.active_axis_mask = wave::active_axis_mask_v1(dimension);
  context.law.tick_hz = wave::kCanonicalTickHzV1;
  context.law.generation = 2U;
  context.law.observer_proper_time_numerator = 1U;
  context.law.observer_proper_time_denominator = 1U;
  context.law.maximum_work_units = 100'000U;
  wave::seal_law_v1(context.law);

  context.field.field_id = 41U;
  context.field.field_head = 42U;
  context.field.universe_id = context.universe_id;
  context.field.world_id = context.world_id;
  context.field.dimension = dimension;
  context.field.maximum_mode_id = static_cast<std::uint8_t>(dimension * 4U - 1U);
  const auto mode_count = static_cast<std::uint32_t>(dimension) * 4U;
  context.field.active_mode_mask =
      mode_count == 64U ? UINT64_MAX : (UINT64_C(1) << mode_count) - 1U;
  context.field.active_mode_mask_low =
      static_cast<std::uint16_t>(context.field.active_mode_mask);
  context.field.active_polarization_mask =
      dimension >= wave::kMaximumPolarizationsV1
          ? static_cast<std::uint8_t>(UINT8_MAX)
          : static_cast<std::uint8_t>((UINT16_C(1) << dimension) - 1U);
  context.field.minimum_frequency_q24 = wave::kQ24OneV1 / 100;
  context.field.maximum_frequency_q24 = 100 * wave::kQ24OneV1;
  wave::seal_field_v1(context.field);

  context.causal.receipt_id = 31U;
  context.causal.causal_head = context.law.causal_head;
  context.causal.universe_id = context.universe_id;
  context.causal.world_id = context.world_id;
  context.causal.topology_generation = 33U;
  context.causal.law_head = context.law.law_head;
  context.causal.observation_tick = 100U;
  context.causal.maximum_transit_ticks = 20U;
  context.causal.maximum_interactions = wave::kMaximumInteractionsV1;
  wave::seal_causal_v1(context.causal);

  context.observer.observer_id = 51U;
  context.observer.node_id = 3U;
  context.observer.universe_id = context.universe_id;
  context.observer.world_id = context.world_id;
  context.observer.dimension = dimension;

  context.material_count = 2U;
  auto &vacuum = context.materials[0];
  vacuum.material_id = 1U;
  vacuum.material_head = 101U;
  vacuum.universe_id = context.universe_id;
  vacuum.world_id = context.world_id;
  vacuum.kind = wave::MediumKindV1::Vacuum;
  vacuum.dimension = dimension;
  vacuum.signal_speed_q24 = wave::kQ24OneV1;
  vacuum.refractive_index_q24 = wave::kQ24OneV1;
  vacuum.field_head = context.field.field_head;
  wave::seal_material_v1(vacuum);

  auto &gas = context.materials[1];
  gas.material_id = 10U;
  gas.material_head = 110U;
  gas.universe_id = context.universe_id;
  gas.world_id = context.world_id;
  gas.kind = wave::MediumKindV1::Gas;
  gas.dimension = dimension;
  gas.signal_speed_q24 = wave::kQ24OneV1 / 2;
  gas.refractive_index_q24 = wave::kQ24OneV1;
  gas.absorption_basis_points = 100U;
  gas.scattering_basis_points = 50U;
  gas.field_head = context.field.field_head;
  wave::seal_material_v1(gas);

  context.boundary_count = 0U;
  wave::seal_context_v1(context);
}

wave::WavePacketV1 make_packet(const std::uint8_t dimension,
                               const std::uint64_t packet_id,
                               const wave::WaveKindV1 kind,
                               const std::uint64_t medium_id) {
  wave::WavePacketV1 packet{};
  packet.packet_id = packet_id;
  packet.stable_order_key = packet_id;
  packet.source_event_id = 500U + packet_id;
  packet.source_node_id = 1U;
  packet.emitted_tick = 10U;
  packet.kind = kind;
  packet.dimension = dimension;
  packet.mode_id = 0U;
  packet.polarization_mask = 1U;
  packet.medium_id = medium_id;
  packet.direction.component[0] = wave::kQ24OneV1;
  packet.path_length_q24 = 4 * wave::kQ24OneV1;
  packet.frequency_q24 = 4 * wave::kQ24OneV1;
  packet.amplitude_q24 = wave::kQ24OneV1;
  packet.emission_redshift_q24 = wave::kQ24OneV1;
  packet.causal_event_id = 700U + packet_id;
  return packet;
}

std::unique_ptr<Fixture> make_fixture(const std::uint8_t dimension) {
  auto fixture = std::make_unique<Fixture>();
  initialize_context(fixture->context, dimension);
  expect(wave::validate_context_v1(fixture->context, fixture->admission) ==
             wave::WaveTransportStatusV1::Ready,
         "fixture wave context admits");
  fixture->packets.packet_count = 2U;
  fixture->packets.packets[0] = make_packet(
      dimension, 1U, wave::WaveKindV1::PhotonLikeRadiance, 1U);
  fixture->packets.packets[1] = make_packet(
      dimension, 2U, wave::WaveKindV1::PhononLikePressure, 10U);
  expect(wave::transport_v1(fixture->context, fixture->admission,
                            fixture->packets, {}, {}, fixture->observations) ==
             wave::WaveTransportStatusV1::Ready,
         "fixture wave observations transport");
  fixture->mobius.dimension = dimension;
  fixture->mobius.active_axis_mask = wave::active_axis_mask_v1(dimension);
  fixture->mobius.mobius_identity = UINT64_C(0x9001);
  fixture->mobius.topology_generation = 33U;
  fixture->mobius.spectral_identity = UINT64_C(0xa001);
  fixture->mobius.spatial_identity = UINT64_C(0xa002);
  fixture->mobius.video_spectral_seed = UINT64_C(0xb001);
  fixture->mobius.video_spatial_seed = UINT64_C(0xb002);
  fixture->mobius.audio_spectral_seed = UINT64_C(0xc001);
  fixture->mobius.audio_spatial_seed = UINT64_C(0xc002);
  fixture->mobius.binding_digest =
      presentation::compute_unverified_mobius_presentation_proposal_digest_v1(
          fixture->mobius);
  return fixture;
}

presentation::PhenomenonPresentationProposalRequestV1 request_for(
    Fixture &fixture) {
  presentation::PhenomenonPresentationProposalRequestV1 request{};
  request.context = &fixture.context;
  request.context_admission = &fixture.admission;
  request.packets = &fixture.packets;
  static const wave::WaveInteractionBatchV1 kNoInteractions{};
  request.interactions = &kNoInteractions;
  request.observations = &fixture.observations;
  request.scratch = &fixture.scratch;
  request.observation_tick = fixture.context.causal.observation_tick;
  request.canonical_snapshot_hash = UINT64_C(0xd001);
  request.mobius = fixture.mobius;
  return request;
}

manifest::ProceduralGenerationManifestV1 make_valid_unadmitted_manifest() {
  auto catalog_image = std::make_unique<catalog::Catalog>();
  expect(catalog::admit(catalog::make_d4_fixture(), *catalog_image) ==
             catalog::AdmissionStatus::Valid,
         "manifest-negative catalog admits");
  auto bytes = std::make_unique<catalog::CanonicalBytes>();
  expect(catalog::encode_canonical(*catalog_image, *bytes) ==
             catalog::AdmissionStatus::Valid,
         "manifest-negative catalog encodes");
  manifest::ProceduralGenerationManifestRequestV1 request{};
  request.active_dimension = manifest::DimensionV1::D4;
  request.universe_seed = 101U;
  request.universe_identity = 102U;
  request.law_generation = 103U;
  request.generator_identity = 104U;
  request.generator_version = 105U;
  request.catalog_source.catalog = catalog_image.get();
  request.catalog_source.expected_catalog_digest =
      catalog::canonical_digest(*bytes);
  request.catalog_source.expected_content_generation =
      catalog_image->header.content_generation;
  for (std::size_t index = 0U; index < request.domains.size(); ++index) {
    auto &domain = request.domains[index];
    domain = manifest::default_domain_declaration_v1();
    domain.declared_active_sparse_item_count = 1U;
    domain.declared_visited_sparse_item_count = 1U;
    domain.declared_emitted_item_count = 1U;
    domain.declared_emitted_relation_count = 1U;
    domain.declared_work_units = 3U;
    domain.declared_maximum_observed_fanout = 1U;
    domain.topology_generation = 201U;
    domain.child_generation = 300U + index;
  }
  auto &color = request.domains[manifest::domain_index_v1(
      manifest::ProceduralDomainV1::MobiusColorField)];
  color.spectral_generation = 401U;
  color.spatial_generation = 402U;
  auto &audio = request.domains[manifest::domain_index_v1(
      manifest::ProceduralDomainV1::AudioTimbre)];
  audio.audio_spectral_generation = 403U;
  audio.audio_spatial_generation = 404U;
  manifest::ProceduralGenerationManifestV1 result{};
  expect(manifest::build_procedural_generation_manifest_v1(request, result) ==
             manifest::ManifestStatusV1::Ready &&
             manifest::validate_procedural_generation_manifest_v1(result) ==
                 manifest::ManifestStatusV1::Ready,
         "structurally valid proposal manifest builds without authority");
  return result;
}

bool unchanged(
    const presentation::UnverifiedPhenomenonPresentationProposalV1 &left,
    const presentation::UnverifiedPhenomenonPresentationProposalV1 &right) {
  return std::memcmp(&left, &right, sizeof(left)) == 0;
}

void test_d4_through_d12_and_descriptor_laws() {
  for (std::uint8_t dimension = wave::kMinimumOperationalDimensionV1;
       dimension <= wave::kMaximumOperationalDimensionV1; ++dimension) {
    const auto fixture = make_fixture(dimension);
    const auto request = request_for(*fixture);
    auto output = std::make_unique<
        presentation::UnverifiedPhenomenonPresentationProposalV1>();
    expect(presentation::propose_unverified_phenomenon_presentation_v1(
               request, *output) ==
                   presentation::PresentationWitnessStatusV1::ProposalReady,
           "D4-D12 unverified presentation proposal builds");
    expect(output->descriptor_count == 2U &&
               output->receipt.descriptor_count == 2U &&
               output->receipt.photon_count == 1U &&
               output->receipt.phonon_count == 1U &&
               output->receipt.arrived_count == 2U,
           "receipt counts copied photon and phonon arrivals");
    expect(output->receipt.proposal_only == 1U &&
               output->receipt.presentation_only == 1U &&
               output->receipt.canonical_state == 0U &&
               output->receipt.runtime_asset == 0U &&
               output->receipt.manifest_admitted == 0U &&
               output->receipt.observation_integrity_checked == 1U,
           "ready proposal is explicitly unadmitted and noncanonical");
    expect(output->receipt.observation_tick ==
                   fixture->context.causal.observation_tick &&
               output->receipt.canonical_snapshot_hash ==
                   request.canonical_snapshot_hash &&
               output->receipt.context_digest == fixture->context.context_digest &&
               output->receipt.observation_digest ==
                   fixture->observations.receipt.observation_digest,
           "tick, caller snapshot hash, context, and observation seals correlate");
    expect(output->receipt.work_units == 4U &&
               output->receipt.cancellation_polls == 4U,
           "wave verification plus copy work and cancellation polls are counted");
    expect(output->receipt.proposal_digest != 0U &&
               output->receipt.proposal_digest ==
                   presentation::compute_unverified_phenomenon_proposal_digest_v1(
                       *output),
           "proposal has an exact copied descriptor digest");

    const auto &photon = output->descriptors[0];
    const auto &phonon = output->descriptors[1];
    expect(photon.dimension == dimension &&
               photon.active_axis_mask == wave::active_axis_mask_v1(dimension) &&
               photon.law_head == fixture->context.law.law_head &&
               photon.field_head == fixture->context.field.field_head &&
               photon.material_id == fixture->context.materials[0].material_id,
           "descriptor copies D4-D12 axes and law/field/material identities");
    expect(photon.color.spectral_seed != photon.color.spatial_seed &&
               photon.color.spectral_seed != photon.audio.spectral_seed &&
               photon.audio.spectral_seed != photon.audio.spatial_seed,
           "video and audio spectral/spatial lanes are domain-separated");
    expect(photon.audio.physical_acoustic == 0U &&
               photon.audio.accessibility_sonification_only == 1U &&
               photon.audio.pressure_q24 == 0 &&
               photon.medium_kind == wave::MediumKindV1::Vacuum,
           "vacuum photon is visual/particle with sonification-only audio");
    expect(phonon.audio.physical_acoustic == 1U &&
               phonon.audio.accessibility_sonification_only == 0U &&
               phonon.audio.pressure_q24 > 0 &&
               phonon.medium_kind == wave::MediumKindV1::Gas,
           "physical phonon remains bound to a non-vacuum medium");
    for (const auto *descriptor : {&photon, &phonon}) {
      expect(descriptor->accessibility.shape_identity != 0U &&
                 descriptor->accessibility.pattern_identity != 0U &&
                 descriptor->accessibility.text_identity != 0U &&
                 descriptor->accessibility.haptic_identity != 0U,
             "shape, pattern, text, and haptic equivalents are always named");
      expect(descriptor->descriptor_digest ==
                 presentation::compute_phenomenon_descriptor_digest_v1(
                     *descriptor),
             "each copied descriptor digest verifies");
    }
  }
}

void test_seals_correlations_and_copy_commit() {
  const auto fixture = make_fixture(4U);
  auto request = request_for(*fixture);
  auto sentinel = std::make_unique<
      presentation::UnverifiedPhenomenonPresentationProposalV1>();
  sentinel->descriptor_count = 77U;
  sentinel->receipt.status =
      presentation::PresentationWitnessStatusV1::InvalidAxisMask;
  const auto before = std::make_unique<
      presentation::UnverifiedPhenomenonPresentationProposalV1>(*sentinel);

  auto tampered_observations =
      std::make_unique<wave::WaveObservationBatchV1>(fixture->observations);
  ++tampered_observations->observations[0].source_event_id;
  request.observations = tampered_observations.get();
  expect(presentation::propose_unverified_phenomenon_presentation_v1(
             request, *sentinel) ==
             presentation::PresentationWitnessStatusV1::InvalidObservationSeal &&
             unchanged(*sentinel, *before),
         "tampered wave observation seal rejects atomically");

  request = request_for(*fixture);
  auto bad_admission = fixture->admission;
  ++bad_admission.receipt_digest;
  request.context_admission = &bad_admission;
  expect(presentation::propose_unverified_phenomenon_presentation_v1(
             request, *sentinel) ==
             presentation::PresentationWitnessStatusV1::InvalidContextAdmission &&
             unchanged(*sentinel, *before),
         "forged context admission rejects atomically");

  request = request_for(*fixture);
  ++request.observation_tick;
  expect(presentation::propose_unverified_phenomenon_presentation_v1(
             request, *sentinel) ==
             presentation::PresentationWitnessStatusV1::InvalidTickCorrelation &&
             unchanged(*sentinel, *before),
         "wrong canonical observation tick rejects atomically");

  request = request_for(*fixture);
  request.canonical_snapshot_hash = 0U;
  expect(presentation::propose_unverified_phenomenon_presentation_v1(
             request, *sentinel) ==
             presentation::PresentationWitnessStatusV1::InvalidRequest &&
             unchanged(*sentinel, *before),
         "missing caller snapshot correlation hash rejects atomically");

  request = request_for(*fixture);
  ++request.mobius.video_spectral_seed;
  expect(presentation::propose_unverified_phenomenon_presentation_v1(
             request, *sentinel) ==
             presentation::PresentationWitnessStatusV1::InvalidMobiusBinding &&
             unchanged(*sentinel, *before),
         "mutated Möbius binding digest rejects atomically");

  request = request_for(*fixture);
  request.mobius.audio_spectral_seed = request.mobius.video_spectral_seed;
  request.mobius.binding_digest =
      presentation::compute_unverified_mobius_presentation_proposal_digest_v1(
          request.mobius);
  expect(presentation::propose_unverified_phenomenon_presentation_v1(
             request, *sentinel) ==
             presentation::PresentationWitnessStatusV1::InvalidMobiusBinding &&
             unchanged(*sentinel, *before),
         "cross-modal seed reuse rejects even with a recomputed digest");

  request = request_for(*fixture);
  request.work_budget = 1U;
  expect(presentation::propose_unverified_phenomenon_presentation_v1(
             request, *sentinel) ==
             presentation::PresentationWitnessStatusV1::WorkBudgetExceeded &&
             unchanged(*sentinel, *before),
         "insufficient bounded work budget rejects atomically");

  std::atomic_bool cancel{true};
  request = request_for(*fixture);
  request.cancellation_requested = &cancel;
  expect(presentation::propose_unverified_phenomenon_presentation_v1(
             request, *sentinel) ==
             presentation::PresentationWitnessStatusV1::Cancelled &&
             unchanged(*sentinel, *before),
         "pre-cancellation preserves caller output byte-for-byte");
}

void test_replayed_interaction_material_path() {
  auto fixture = make_fixture(4U);
  fixture->context.boundary_count = 1U;
  auto &boundary = fixture->context.boundaries[0];
  boundary.boundary_id = 20U;
  boundary.boundary_head = 120U;
  boundary.universe_id = fixture->context.universe_id;
  boundary.world_id = fixture->context.world_id;
  boundary.source_node_id = 1U;
  boundary.destination_node_id = 2U;
  boundary.transform_id = 200U;
  boundary.kind = wave::BoundaryKindV1::Refractor;
  boundary.dimension = 4U;
  boundary.medium_before_id = 1U;
  boundary.medium_after_id = 10U;
  boundary.refractive_index_before_q24 = wave::kQ24OneV1;
  boundary.refractive_index_after_q24 = wave::kQ24OneV1;
  boundary.transform = identity_matrix(4U);
  wave::seal_boundary_v1(boundary);
  wave::seal_context_v1(fixture->context);
  expect(wave::validate_context_v1(fixture->context, fixture->admission) ==
             wave::WaveTransportStatusV1::Ready,
         "interaction-path context admits");

  fixture->packets.packet_count = 1U;
  fixture->packets.packets[0] = make_packet(
      4U, 1U, wave::WaveKindV1::PhotonLikeRadiance, 1U);
  auto interactions = std::make_unique<wave::WaveInteractionBatchV1>();
  interactions->interaction_count = 1U;
  interactions->interactions[0] = {
      .packet_id = 1U,
      .boundary_index = 0U,
      .distance_from_source_q24 = wave::kQ24OneV1,
      .causal_event_id = fixture->packets.packets[0].causal_event_id};
  expect(wave::transport_v1(fixture->context, fixture->admission,
                            fixture->packets, *interactions, {},
                            fixture->observations) ==
             wave::WaveTransportStatusV1::Ready,
         "interaction-path wave batch transports");
  auto request = request_for(*fixture);
  request.interactions = interactions.get();
  auto output = std::make_unique<
      presentation::UnverifiedPhenomenonPresentationProposalV1>();
  expect(presentation::propose_unverified_phenomenon_presentation_v1(
             request, *output) ==
                 presentation::PresentationWitnessStatusV1::ProposalReady &&
             output->descriptor_count == 1U &&
             output->descriptors[0].material_id ==
                 fixture->context.materials[1].material_id &&
             output->descriptors[0].medium_kind == wave::MediumKindV1::Gas &&
             output->receipt.work_units == 10U &&
             output->receipt.cancellation_polls == 3U,
         "replayed refractor path copies material and counts verifier/copy work");
}

void test_material_law_and_manifest_authority_negatives() {
  const auto fixture = make_fixture(4U);
  auto sentinel = std::make_unique<
      presentation::UnverifiedPhenomenonPresentationProposalV1>();
  sentinel->descriptor_count = 91U;
  const auto before = std::make_unique<
      presentation::UnverifiedPhenomenonPresentationProposalV1>(*sentinel);

  auto request = request_for(*fixture);
  auto packets = std::make_unique<wave::WavePacketBatchV1>(fixture->packets);
  packets->packets[1].medium_id = 1U;
  auto vacuum_phonon = std::make_unique<wave::WaveObservationBatchV1>();
  expect(wave::transport_v1(fixture->context, fixture->admission, *packets, {},
                            {}, *vacuum_phonon) ==
             wave::WaveTransportStatusV1::MediumRequired &&
             vacuum_phonon->observation_count == 0U,
         "source wave law rejects a phonon bound to admitted vacuum material");
  expect(unchanged(*sentinel, *before),
         "failed source wave law cannot affect presentation output");

  request = request_for(*fixture);
  *packets = fixture->packets;
  packets->packets[0].source_event_id += 1U;
  request.packets = packets.get();
  expect(presentation::propose_unverified_phenomenon_presentation_v1(
             request, *sentinel) ==
             presentation::PresentationWitnessStatusV1::InvalidObservationSeal &&
             unchanged(*sentinel, *before),
         "source packet mismatch against sealed observation rejects atomically");

  request = request_for(*fixture);
  const auto proposal = make_valid_unadmitted_manifest();
  request.procedural_manifest = &proposal;
  std::uint8_t fake_admission_storage = 0U;
  std::uint8_t fake_execution_storage = 0U;
  request.manifest_admission_capability = reinterpret_cast<
      const manifest::authority::ValidatorAdmissionCapabilityV1 *>(
      &fake_admission_storage);
  request.manifest_execution_capability = reinterpret_cast<
      const manifest::authority::GeneratorExecutionVerifierCapabilityV1 *>(
      &fake_execution_storage);
  expect(presentation::propose_unverified_phenomenon_presentation_v1(
             request, *sentinel) == presentation::PresentationWitnessStatusV1::
                                      UnadmittedProceduralManifest &&
             unchanged(*sentinel, *before),
         "proposal manifest and forged capability-shaped pointers fail closed");

  request = request_for(*fixture);
  request.manifest_admission_capability = reinterpret_cast<
      const manifest::authority::ValidatorAdmissionCapabilityV1 *>(
      &fake_admission_storage);
  expect(presentation::propose_unverified_phenomenon_presentation_v1(
             request, *sentinel) == presentation::PresentationWitnessStatusV1::
                                      UnadmittedProceduralManifest &&
             unchanged(*sentinel, *before),
         "capability-shaped pointer without a manifest also fails closed");
}

void test_coherent_mobius_forgery_is_proposal_only() {
  auto fixture = make_fixture(4U);
  auto request = request_for(*fixture);
  request.mobius.mobius_identity = UINT64_C(0xf001);
  request.mobius.topology_generation = UINT64_C(0xf002);
  request.mobius.spectral_identity = UINT64_C(0xf003);
  request.mobius.spatial_identity = UINT64_C(0xf004);
  request.mobius.video_spectral_seed = UINT64_C(0xf005);
  request.mobius.video_spatial_seed = UINT64_C(0xf006);
  request.mobius.audio_spectral_seed = UINT64_C(0xf007);
  request.mobius.audio_spatial_seed = UINT64_C(0xf008);
  request.mobius.binding_digest =
      presentation::compute_unverified_mobius_presentation_proposal_digest_v1(
          request.mobius);

  auto proposal = std::make_unique<
      presentation::UnverifiedPhenomenonPresentationProposalV1>();
  expect(presentation::propose_unverified_phenomenon_presentation_v1(
             request, *proposal) ==
             presentation::PresentationWitnessStatusV1::ProposalReady &&
             proposal->receipt.proposal_only == 1U &&
             proposal->receipt.canonical_state == 0U &&
             proposal->receipt.runtime_asset == 0U &&
             proposal->receipt.manifest_admitted == 0U,
         "coherent caller-minted Möbius values can only form an unverified proposal");

  expect(presentation::build_phenomenon_presentation_witness_v1(
             request) == presentation::PresentationWitnessStatusV1::
                             MissingMobiusAdmission,
         "recomputed coherent binding cannot mint or publish a production witness");
}

} // namespace

int main() {
  test_d4_through_d12_and_descriptor_laws();
  test_seals_correlations_and_copy_commit();
  test_replayed_interaction_material_path();
  test_material_law_and_manifest_authority_negatives();
  test_coherent_mobius_forgery_is_proposal_only();
  std::cout << "phenomenon presentation witness v1 tests passed; proposal_bytes="
            << sizeof(presentation::UnverifiedPhenomenonPresentationProposalV1)
            << " scratch_bytes="
            << sizeof(presentation::PhenomenonPresentationScratchV1) << '\n';
  return 0;
}
