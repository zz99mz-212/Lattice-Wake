#include "audio/generation/universe/v1/universe_audio_generator_v1.hpp"

#include <array>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <iostream>

#include "content/catalog/d4_fixture.hpp"

namespace {

namespace audio = latticewake::audio::generation::universe::v1;
namespace catalog = latticewake::content::catalog;
namespace manifest = latticewake::generation::manifest::v1;
namespace waves = latticewake::physics::transport::waves::v1;

constexpr std::uint64_t kUniverseIdentity = UINT64_C(0x1000000000000101);
constexpr std::uint64_t kWorldIdentity = UINT64_C(0x2000000000000202);

struct Fixture final {
  catalog::Catalog catalog_image{};
  manifest::ProceduralGenerationManifestV1 manifest_image{};
  waves::LawReceiptV1 law{};
  audio::UniverseAudioGenerationRequestV1 request{};

  explicit Fixture(const std::uint8_t dimension) {
    assert(catalog::admit(catalog::make_d4_fixture(), catalog_image) ==
           catalog::AdmissionStatus::Valid);
    catalog::CanonicalBytes bytes{};
    assert(catalog::encode_canonical(catalog_image, bytes) ==
           catalog::AdmissionStatus::Valid);
    const auto catalog_digest = catalog::canonical_digest(bytes);
    assert(catalog_digest != 0U);

    manifest::ProceduralGenerationManifestRequestV1 manifest_request{};
    manifest_request.active_dimension =
        static_cast<manifest::DimensionV1>(dimension);
    manifest_request.universe_seed = UINT64_C(0x3456789abcdef012);
    manifest_request.universe_identity = kUniverseIdentity;
    manifest_request.law_generation = UINT64_C(0x1111222233334444);
    manifest_request.generator_identity = UINT64_C(0x5555666677778888);
    manifest_request.generator_version = UINT64_C(0x0100000000000001);
    manifest_request.accepted_candidate_index = 7U;
    manifest_request.catalog_source.catalog = &catalog_image;
    manifest_request.catalog_source.expected_catalog_digest = catalog_digest;
    manifest_request.catalog_source.expected_content_generation =
        catalog_image.header.content_generation;
    for (std::size_t index = 0U; index < manifest_request.domains.size();
         ++index) {
      auto &declaration = manifest_request.domains[index];
      declaration = manifest::default_domain_declaration_v1();
      declaration.declared_active_sparse_item_count =
          static_cast<std::uint32_t>(index + 3U);
      declaration.declared_visited_sparse_item_count =
          declaration.declared_active_sparse_item_count;
      declaration.declared_emitted_item_count =
          static_cast<std::uint32_t>(index + 2U);
      declaration.declared_emitted_relation_count =
          static_cast<std::uint32_t>(index + 2U);
      declaration.declared_maximum_observed_fanout = 1U;
      declaration.declared_work_units = static_cast<std::uint64_t>(
                                            declaration.declared_visited_sparse_item_count) +
                                        declaration.declared_emitted_item_count +
                                        declaration.declared_emitted_relation_count;
      declaration.topology_generation = UINT64_C(0x9000000000000001);
      declaration.child_generation = static_cast<std::uint64_t>(index + 1U);
    }
    auto &color = manifest_request.domains[manifest::domain_index_v1(
        manifest::ProceduralDomainV1::MobiusColorField)];
    color.spectral_generation = UINT64_C(0x7000000000000001);
    color.spatial_generation = UINT64_C(0x7000000000000002);
    auto &audio_domain = manifest_request.domains[manifest::domain_index_v1(
        manifest::ProceduralDomainV1::AudioTimbre)];
    audio_domain.audio_spectral_generation = UINT64_C(0x7100000000000001);
    audio_domain.audio_spatial_generation = UINT64_C(0x7100000000000002);
    assert(manifest::build_procedural_generation_manifest_v1(
               manifest_request, manifest_image) ==
           manifest::ManifestStatusV1::Ready);

    law.contract_version = waves::kWaveTransportContractVersionV1;
    law.canonical_size = 512U;
    law.receipt_id = UINT64_C(0x4000000000000404);
    law.law_head = UINT64_C(0x5000000000000505);
    law.canonical_digest = UINT64_C(0x6000000000000606);
    law.universe_id = kUniverseIdentity;
    law.world_id = kWorldIdentity;
    law.metric_head = UINT64_C(0x7000000000000707);
    law.causal_head = UINT64_C(0x8000000000000808);
    law.dimension = dimension;
    law.active_axis_mask = waves::active_axis_mask_v1(dimension);
    law.tick_hz = waves::kCanonicalTickHzV1;
    law.generation = manifest_image.law_generation;
    law.maximum_work_units = 1'000'000U;

    request.manifest = &manifest_image;
    request.law = &law;
    request.universe_identity = kUniverseIdentity;
    request.world_identity = kWorldIdentity;
    request.content_identity = UINT64_C(0xabc0000000000001);
    request.medium_context_identity = UINT64_C(0xdef0000000000002);
    request.hidden_axis_signature_mask = dimension >= 4U
                                             ? static_cast<std::uint16_t>(
                                                   UINT16_C(1) << (dimension - 1U))
                                             : static_cast<std::uint16_t>(0U);
    request.sample_rate_hz = 48'000U;
    request.time_bins = 64U;
    request.frequency_bins = 256U;
    request.spectral_basis_identity = UINT64_C(0x535045435452554d);
    request.spatial_basis_identity = UINT64_C(0x5350415449414c31);
    request.object_layout_identity = UINT64_C(0x4f424a4c41594f55);
    request.control.work_budget = audio::kMaximumWorkUnitsV1;

    auto &gas = request.materials[0];
    gas.contract_version = waves::kWaveTransportContractVersionV1;
    gas.canonical_size = 256U;
    gas.material_id = UINT64_C(0x1001);
    gas.material_head = UINT64_C(0x2001);
    gas.canonical_digest = UINT64_C(0x3001);
    gas.universe_id = kUniverseIdentity;
    gas.world_id = kWorldIdentity;
    gas.kind = waves::MediumKindV1::Gas;
    gas.dimension = dimension;
    gas.signal_speed_q24 = waves::kQ24OneV1;
    gas.refractive_index_q24 = waves::kQ24OneV1;
    gas.absorption_basis_points = 700U;
    gas.scattering_basis_points = 350U;
    auto &solid = request.materials[1];
    solid = gas;
    solid.material_id = UINT64_C(0x1002);
    solid.material_head = UINT64_C(0x2002);
    solid.canonical_digest = UINT64_C(0x3002);
    solid.kind = waves::MediumKindV1::Solid;
    solid.signal_speed_q24 = waves::kQ24OneV1 * 2;
    solid.absorption_basis_points = 1'800U;
    solid.scattering_basis_points = 1'200U;
    request.material_count = 2U;

    constexpr std::array<audio::MotifKindV1, 10U> motifs = {
        audio::MotifKindV1::AxisInterval,
        audio::MotifKindV1::WorldAmbient,
        audio::MotifKindV1::Weather,
        audio::MotifKindV1::Faction,
        audio::MotifKindV1::Champion,
        audio::MotifKindV1::Echo,
        audio::MotifKindV1::Boss,
        audio::MotifKindV1::Portal,
        audio::MotifKindV1::CausalArrival,
        audio::MotifKindV1::MaterialResonance};
    for (std::size_t index = 0U; index < motifs.size(); ++index) {
      auto &event = request.events[index];
      event.source_id = 100U + index;
      event.event_id = 1'000U + index;
      event.content_identity = 2'000U + index;
      event.motif = motifs[index];
      event.priority = static_cast<std::uint8_t>(index + 1U);
      event.hidden_axis_mask = index % 2U == 0U
                                   ? request.hidden_axis_signature_mask
                                   : 0U;
      event.disclosed_hidden_axis_mask = event.hidden_axis_mask;
      event.direct_gain_basis_points = 8'000U;
      event.occlusion_basis_points = static_cast<std::uint16_t>(index * 40U);
      event.weather_absorption_basis_points =
          static_cast<std::uint16_t>(index * 20U);
      event.portal_wet_basis_points =
          static_cast<std::uint16_t>(index * 10U);
      event.distance_q16 = static_cast<std::uint32_t>(index * 60'000U);
      event.local_velocity_q16 = static_cast<std::uint32_t>(index * 1'000U);
      event.causal_delay_ticks = static_cast<std::uint32_t>(index);
      event.medium_identity = index % 2U == 0U ? gas.material_id
                                               : solid.material_id;
      event.portal_destination_signature =
          motifs[index] == audio::MotifKindV1::Portal ? 0xabcU : 0U;
      event.causal_predecessor_id =
          motifs[index] == audio::MotifKindV1::CausalArrival ? 1U : 0U;
      event.accessibility_critical = index < 3U;
      event.caption_id = event.accessibility_critical ? 10'000U + index : 0U;
      event.visual_cue_id = event.accessibility_critical ? 20'000U + index : 0U;
      event.haptic_pattern_id = event.accessibility_critical ? 30'000U + index : 0U;
    }
    request.event_count = motifs.size();
  }
};

void codec_descriptor_is_serializable(
    const audio::UnverifiedUniverseAudioProposalV1 &value) {
  std::array<std::uint8_t, latticewake::codec::lsc::v2::kAudioDescriptorBytes>
      encoded{};
  assert(latticewake::codec::lsc::v2::encode_audio(value.codec_descriptor,
                                                   encoded));
  latticewake::codec::lsc::v2::AudioDescriptor decoded{};
  assert(latticewake::codec::lsc::v2::decode_audio(encoded, decoded));
  assert(decoded.topology == latticewake::codec::lsc::v2::Topology::Mobius);
  assert(decoded.seam_orientation ==
         latticewake::codec::lsc::v2::Orientation::Reflected);
  assert(decoded.hidden_axis_signature_mask ==
         value.hidden_axis_signature_mask);
}

void positive_is_deterministic_and_dimension_bounded() {
  for (std::uint8_t dimension = 4U; dimension <= 12U; ++dimension) {
    Fixture fixture{dimension};
    audio::UnverifiedUniverseAudioProposalV1 first{};
    assert(audio::propose_unverified_universe_audio_v1(fixture.request, first) ==
           audio::GeneratorStatusV1::UnverifiedProposal);
    assert(audio::validate_unverified_universe_audio_proposal_v1(first) ==
           audio::GeneratorStatusV1::UnverifiedProposal);
    assert(first.dimension == dimension);
    assert(first.receipt.axis_count == dimension);
    assert(first.receipt.hidden_axis_signature_mask ==
           fixture.request.hidden_axis_signature_mask);
    assert(first.mobius.spectral_topology ==
           latticewake::codec::mobius::TopologyV1::Mobius);
    assert(first.mobius.spatial_topology ==
           latticewake::codec::mobius::TopologyV1::Mobius);
    assert(first.mobius.spectral_seam_orientation ==
           latticewake::codec::mobius::OrientationV1::Reflected);
    assert(first.mobius.spatial_seam_orientation ==
           latticewake::codec::mobius::OrientationV1::Reflected);
    assert(first.mobius.video_spectral_seed != 0U &&
           first.mobius.video_spatial_seed != 0U &&
           first.mobius.audio_spectral_seed != 0U &&
           first.mobius.audio_spatial_seed != 0U);
    assert(first.mobius.audio_spectral_generation != 0U &&
           first.mobius.audio_spatial_generation != 0U &&
           first.mobius.spectral_generation !=
               first.mobius.audio_spectral_generation &&
           first.mobius.spatial_generation !=
               first.mobius.audio_spatial_generation &&
           first.mobius.spectral_seed == first.mobius.audio_spectral_seed &&
           first.mobius.spatial_seed == first.mobius.audio_spatial_seed);
    assert(first.mobius.video_spectral_seed != first.mobius.audio_spectral_seed &&
           first.mobius.video_spatial_seed != first.mobius.audio_spatial_seed);
    assert(first.receipt.semantic_only && first.receipt.procedural &&
           first.receipt.melodic_imitation_forbidden &&
           !first.receipt.pcm_authority);
    assert(first.receipt.proposal_only && !first.receipt.admitted &&
           !first.receipt.runtime_asset && !first.receipt.canonical_state);
    assert(first.receipt.critical_event_count == 3U);
    assert(first.codec_descriptor.critical_cue_count == 3U);
    for (std::size_t index = 0U; index < first.receipt.event_count; ++index) {
      const auto &event = first.events[index];
      if (!event.accessibility_critical) continue;
      assert(event.carrier_frequency_millihz >=
             audio::kMinimumAccessibleCarrierMillihzV1);
      assert(event.carrier_frequency_millihz <=
             audio::kMaximumAccessibleCarrierMillihzV1);
      assert(event.caption_id != 0U && event.visual_cue_id != 0U &&
             event.haptic_pattern_id != 0U);
    }
    codec_descriptor_is_serializable(first);

    audio::UnverifiedUniverseAudioProposalV1 second{};
    assert(audio::propose_unverified_universe_audio_v1(fixture.request, second) ==
           audio::GeneratorStatusV1::UnverifiedProposal);
    assert(first.receipt.proposal_digest == second.receipt.proposal_digest);
    assert(first.mobius.binding_digest == second.mobius.binding_digest);
    assert(first.receipt.hidden_axis_signature ==
           second.receipt.hidden_axis_signature);
  }
}

void domain_separation_changes_only_derived_observation() {
  Fixture first_fixture{7U};
  Fixture second_fixture{7U};
  second_fixture.request.content_identity++;
  audio::UnverifiedUniverseAudioProposalV1 first{};
  audio::UnverifiedUniverseAudioProposalV1 second{};
  assert(audio::propose_unverified_universe_audio_v1(first_fixture.request,
                                                      first) ==
         audio::GeneratorStatusV1::UnverifiedProposal);
  assert(audio::propose_unverified_universe_audio_v1(second_fixture.request,
                                                      second) ==
         audio::GeneratorStatusV1::UnverifiedProposal);
  assert(first.receipt.proposal_digest != second.receipt.proposal_digest);
  assert(first.mobius.binding_digest == second.mobius.binding_digest);
  assert(first.receipt.manifest_digest == second.receipt.manifest_digest);
  assert(first.receipt.law_head == second.receipt.law_head);
}

void cancellation_and_budget_are_atomic() {
  Fixture fixture{6U};
  audio::UnverifiedUniverseAudioProposalV1 baseline{};
  assert(audio::propose_unverified_universe_audio_v1(fixture.request,
                                                      baseline) ==
         audio::GeneratorStatusV1::UnverifiedProposal);

  std::atomic_bool cancelled{true};
  fixture.request.control.cancellation_requested = &cancelled;
  auto cancelled_output = baseline;
  assert(audio::propose_unverified_universe_audio_v1(fixture.request,
                                                      cancelled_output) ==
         audio::GeneratorStatusV1::Cancelled);
  assert(std::memcmp(&cancelled_output, &baseline, sizeof(baseline)) == 0);

  fixture.request.control.cancellation_requested = nullptr;
  fixture.request.control.work_budget = 1U;
  auto budget_output = baseline;
  assert(audio::propose_unverified_universe_audio_v1(fixture.request,
                                                      budget_output) ==
         audio::GeneratorStatusV1::WorkBudgetExceeded);
  assert(std::memcmp(&budget_output, &baseline, sizeof(baseline)) == 0);
}

void runtime_build_rejects_forged_capability_shaped_pointers() {
  Fixture fixture{8U};
  audio::UnverifiedUniverseAudioProposalV1 sentinel{};
  sentinel.receipt.status = audio::GeneratorStatusV1::InvalidRequest;

  auto output = sentinel;
  assert(audio::build_universe_audio_v1(fixture.request, output) ==
         audio::GeneratorStatusV1::ManifestAdmissionUnavailable);
  assert(std::memcmp(&output, &sentinel, sizeof(output)) == 0);

  alignas(std::max_align_t) std::array<std::byte, 64U> forged_admission{};
  alignas(std::max_align_t) std::array<std::byte, 64U> forged_execution{};
  fixture.request.manifest_admission_capability = reinterpret_cast<
      const manifest::authority::ValidatorAdmissionCapabilityV1 *>(
      forged_admission.data());
  fixture.request.manifest_execution_capability = reinterpret_cast<
      const manifest::authority::GeneratorExecutionVerifierCapabilityV1 *>(
      forged_execution.data());
  output = sentinel;
  assert(audio::build_universe_audio_v1(fixture.request, output) ==
         audio::GeneratorStatusV1::ManifestAdmissionUnavailable);
  assert(std::memcmp(&output, &sentinel, sizeof(output)) == 0);
}

void invalid_proposals_fail_closed() {
  Fixture fixture{4U};
  audio::UnverifiedUniverseAudioProposalV1 sentinel{};
  sentinel.receipt.status = audio::GeneratorStatusV1::InvalidRequest;
  auto output = sentinel;

  auto invalid_hidden = fixture.request;
  invalid_hidden.hidden_axis_signature_mask = UINT16_C(0x1000);
  assert(audio::propose_unverified_universe_audio_v1(invalid_hidden, output) ==
         audio::GeneratorStatusV1::InvalidAxisMask);
  assert(std::memcmp(&output, &sentinel, sizeof(output)) == 0);

  auto tampered_manifest = fixture.manifest_image;
  tampered_manifest.manifest_digest++;
  auto invalid_manifest = fixture.request;
  invalid_manifest.manifest = &tampered_manifest;
  output = sentinel;
  assert(audio::propose_unverified_universe_audio_v1(invalid_manifest, output) ==
         audio::GeneratorStatusV1::InvalidManifest);
  assert(std::memcmp(&output, &sentinel, sizeof(output)) == 0);

  auto invalid_accessibility = fixture.request;
  invalid_accessibility.events[0].caption_id = 0U;
  output = sentinel;
  assert(audio::propose_unverified_universe_audio_v1(invalid_accessibility,
                                                      output) ==
         audio::GeneratorStatusV1::InvalidAccessibility);
  assert(std::memcmp(&output, &sentinel, sizeof(output)) == 0);

  auto invalid_portal = fixture.request;
  invalid_portal.events[7].portal_destination_signature = 0U;
  output = sentinel;
  assert(audio::propose_unverified_universe_audio_v1(invalid_portal, output) ==
         audio::GeneratorStatusV1::InvalidEvent);
  assert(std::memcmp(&output, &sentinel, sizeof(output)) == 0);

  auto unknown_medium = fixture.request;
  unknown_medium.events[0].medium_identity = UINT64_C(0xffff);
  output = sentinel;
  assert(audio::propose_unverified_universe_audio_v1(unknown_medium, output) ==
         audio::GeneratorStatusV1::InvalidMedium);
  assert(std::memcmp(&output, &sentinel, sizeof(output)) == 0);
}

} // namespace

int main() {
  positive_is_deterministic_and_dimension_bounded();
  domain_separation_changes_only_derived_observation();
  cancellation_and_budget_are_atomic();
  runtime_build_rejects_forged_capability_shaped_pointers();
  invalid_proposals_fail_closed();
  std::cout << "universe_audio_generator_v1_test: ok\n";
}
