#include "audio/runtime/v1/semantic_audio_bridge_v1.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <type_traits>

namespace {

std::atomic<std::size_t> allocation_count{0};

[[gnu::noinline]] void *counted_allocate(std::size_t size) {
  allocation_count.fetch_add(1, std::memory_order_relaxed);
  if (void *memory = std::malloc(size)) return memory;
  throw std::bad_alloc{};
}

using namespace latticewake;
using namespace latticewake::audio;
using namespace latticewake::audio::runtime::v1;

constexpr std::uint64_t kGeneration = 77;
constexpr std::uint16_t kVisibleMask = UINT16_C(0x0007);

std::uint16_t full_mask(std::uint8_t dimension) {
  return static_cast<std::uint16_t>((UINT32_C(1) << dimension) - 1U);
}

SemanticProjectionHeaderV1 make_header(std::uint8_t dimension) {
  SemanticProjectionHeaderV1 header{};
  header.version = kSemanticAudioBridgeVersionV1;
  header.structure_size = sizeof(SemanticProjectionHeaderV1);
  header.source_generation = kGeneration;
  header.simulation_tick = 19;
  header.canonical_state_hash = UINT64_C(0x0123456789abcdef);
  header.schema_id = UINT64_C(0x44534f4d);
  header.listener_actor_id = 100;
  header.content_identity = UINT64_C(0x434f4e54454e54);
  header.dimension = dimension;
  header.listener_known_axis_mask = full_mask(dimension);
  header.visible_axis = {0, 1, 2};
  header.visible_sign = {1, -1, 1};
  header.format.device = {.device_generation = 1,
                          .sample_rate = 48'000,
                          .frames = 32,
                          .voice_budget = 16,
                          .layout = spatial::LayoutV1::Binaural};
  for (std::size_t axis = 0; axis < dimension; ++axis) {
    header.axes[axis] = {.axis_id = 9'000 + axis,
                         .tone_millihz =
                             static_cast<std::uint32_t>(2'000'000 +
                                                        axis * 100'000),
                         .interval_millicents =
                             static_cast<std::uint16_t>(100 + axis),
                         .haptic_period_ms =
                             static_cast<std::uint16_t>(80 + axis)};
  }
  return header;
}

void finalize_topology(SemanticProjectionHeaderV1 &header,
                       codec::mobius::TopologyV1 topology =
                           codec::mobius::TopologyV1::Mobius) {
  std::uint8_t critical = 0;
  std::uint16_t hidden = 0;
  for (std::size_t index = 0; index < header.event_count; ++index) {
    if (header.events[index].accessibility_critical) ++critical;
    hidden = static_cast<std::uint16_t>(
        hidden | header.events[index].position.known_hidden_axis_mask);
  }
  auto &metadata = header.format.topology;
  metadata.topology = topology;
  metadata.sample_rate_hz = header.format.device.sample_rate;
  metadata.time_bin_count = header.format.device.frames;
  metadata.frequency_bin_count = 64;
  metadata.spectral_basis_identity = UINT64_C(0x535045435452554d);
  metadata.spatial_basis_identity = UINT64_C(0x5350415449414c);
  metadata.object_layout_identity = UINT64_C(0x4c41594f5554);
  metadata.hidden_axis_signature_mask = hidden;
  metadata.object_count = static_cast<std::uint8_t>(
      std::min<std::size_t>(header.event_count, 8U));
  metadata.rendered_voice_count = static_cast<std::uint8_t>(
      std::min<std::size_t>(header.event_count,
                            header.format.device.voice_budget));
  metadata.accessibility_critical_cue_count = critical;
  metadata.half_twist_enabled = topology == codec::mobius::TopologyV1::Mobius;
  metadata.frequency_orientation_at_seam =
      topology == codec::mobius::TopologyV1::Mobius
          ? codec::mobius::OrientationV1::Reflected
          : codec::mobius::OrientationV1::Normal;
  metadata.phase_policy = topology == codec::mobius::TopologyV1::Mobius
                              ? codec::mobius::PhasePolicyV1::ConjugateOnTwist
                              : codec::mobius::PhasePolicyV1::PreserveComplex;
  metadata.seam_phase_turn_q31 = 0;
}

SemanticEventWitnessV1 base_event(const SemanticProjectionHeaderV1 &header,
                                  std::uint64_t id,
                                  SemanticProjectionKindV1 kind,
                                  SemanticRoleV1 role = SemanticRoleV1::None) {
  SemanticEventWitnessV1 event{};
  event.source_id = id;
  event.event_sequence = 500 + id;
  event.kind = kind;
  event.role = role;
  event.content_identity = 60'000 + id;
  event.priority = 100;
  event.direct_gain_q15 = 24'000;
  event.position.known_axis_mask = full_mask(header.dimension);
  event.position.hidden_axis_mask =
      static_cast<std::uint16_t>(full_mask(header.dimension) & ~kVisibleMask);
  event.position.known_hidden_axis_mask = event.position.hidden_axis_mask;
  event.position.position_q16[0] = static_cast<std::int32_t>(id * 65'536);
  return event;
}

void add_critical_equivalent(SemanticEventWitnessV1 &event, std::uint64_t id) {
  event.accessibility_critical = true;
  event.caption_id = 10'000 + id;
  event.visual_cue_id = 20'000 + id;
  event.haptic_pattern_id = 30'000 + id;
}

void set_hidden_identity(const SemanticProjectionHeaderV1 &header,
                         SemanticEventWitnessV1 &event) {
  const auto hidden = event.position.known_hidden_axis_mask;
  assert(hidden != 0);
  for (std::size_t axis = 0; axis < header.dimension; ++axis) {
    if ((hidden & (UINT16_C(1) << axis)) != 0) {
      event.hidden_axis_id = header.axes[axis].axis_id;
      event.hidden_axis_tone_millihz = header.axes[axis].tone_millihz;
      event.hidden_axis_haptic_period_ms = header.axes[axis].haptic_period_ms;
      return;
    }
  }
  assert(false);
}

SemanticProjectionHeaderV1 make_d4_events() {
  auto header = make_header(4);
  const auto hidden = static_cast<std::uint16_t>(UINT16_C(1) << 3U);

  header.events[0] = base_event(header, 1, SemanticProjectionKindV1::AxisThreat,
                                SemanticRoleV1::OrdinaryEnemy);
  set_hidden_identity(header, header.events[0]);

  header.events[1] = base_event(header, 2,
                                SemanticProjectionKindV1::PortalDestination);
  header.events[1].position.hidden_axis_mask = 0;
  header.events[1].position.known_hidden_axis_mask = 0;
  header.events[1].portal_destination_signature = UINT64_C(0xfeed); 
  add_critical_equivalent(header.events[1], 2);

  header.events[2] = base_event(header, 3,
                                SemanticProjectionKindV1::CausalArrival);
  header.events[2].position.hidden_axis_mask = 0;
  header.events[2].position.known_hidden_axis_mask = 0;
  header.events[2].causal_delay_frames = 4;
  add_critical_equivalent(header.events[2], 3);

  header.events[3] = base_event(header, 4,
                                SemanticProjectionKindV1::TeammateStatus,
                                SemanticRoleV1::AlliedChampion);
  header.events[3].position.hidden_axis_mask = 0;
  header.events[3].position.known_hidden_axis_mask = 0;
  add_critical_equivalent(header.events[3], 4);

  header.events[4] = base_event(header, 5,
                                SemanticProjectionKindV1::Champion,
                                SemanticRoleV1::AlliedChampion);
  header.events[4].position.hidden_axis_mask = 0;
  header.events[4].position.known_hidden_axis_mask = 0;

  header.events[5] = base_event(header, 6,
                                SemanticProjectionKindV1::EnemyChampion,
                                SemanticRoleV1::EnemyChampion);
  set_hidden_identity(header, header.events[5]);
  add_critical_equivalent(header.events[5], 6);

  header.events[6] = base_event(header, 7, SemanticProjectionKindV1::Echo,
                                SemanticRoleV1::Echo);
  set_hidden_identity(header, header.events[6]);
  add_critical_equivalent(header.events[6], 7);

  header.events[7] = base_event(header, 8,
                                SemanticProjectionKindV1::BossTelegraph,
                                SemanticRoleV1::BossComponent);
  set_hidden_identity(header, header.events[7]);
  header.events[7].boss_phase = BossPhaseV1::Telegraph;
  add_critical_equivalent(header.events[7], 8);

  header.events[8] = base_event(header, 9,
                                SemanticProjectionKindV1::BossPhase,
                                SemanticRoleV1::BossComponent);
  set_hidden_identity(header, header.events[8]);
  header.events[8].boss_phase = BossPhaseV1::Commit;

  header.events[9] = base_event(header, 10, SemanticProjectionKindV1::Bleed,
                                SemanticRoleV1::Wayfarer);
  header.events[9].position.hidden_axis_mask = 0;
  header.events[9].position.known_hidden_axis_mask = 0;
  header.events[9].time_basis = TimeBasisV1::Proper;
  header.events[9].bleed_intensity_basis_points = 3'000;
  add_critical_equivalent(header.events[9], 10);

  header.events[10] = base_event(header, 11,
                                 SemanticProjectionKindV1::Ability,
                                 SemanticRoleV1::Wayfarer);
  header.events[10].position.hidden_axis_mask = 0;
  header.events[10].position.known_hidden_axis_mask = 0;
  header.events[10].ability_slot = AbilitySlotV1::Q;
  header.events[10].content_identity = 40'001;
  add_critical_equivalent(header.events[10], 11);

  header.events[11] = base_event(header, 12,
                                 SemanticProjectionKindV1::Consumable,
                                 SemanticRoleV1::Wayfarer);
  header.events[11].position.hidden_axis_mask = 0;
  header.events[11].position.known_hidden_axis_mask = 0;
  header.events[11].ability_slot = AbilitySlotV1::D;
  header.events[11].content_identity = 40'002;

  header.events[12] = base_event(header, 13,
                                 SemanticProjectionKindV1::Fountain);
  header.events[12].position.hidden_axis_mask = 0;
  header.events[12].position.known_hidden_axis_mask = 0;
  header.events[12].content_identity = 40'003;

  header.event_count = 13;
  finalize_topology(header);
  // Keep this explicit so the test documents the D4 disclosure boundary.
  assert(header.events[0].position.known_hidden_axis_mask == hidden);
  return header;
}

void bridge_d4_preserves_all_typed_events_and_codec_consumer() {
  D4SemanticProjectionWitnessV1 witness{make_d4_events()};
  SemanticAudioBridgeOutputV1 output{};
  const auto before_allocations = allocation_count.load(std::memory_order_relaxed);
  const auto status = build_d4_semantic_audio_v1(witness, {.work_budget = 485},
                                                 output);
  const auto after_allocations = allocation_count.load(std::memory_order_relaxed);
  assert(status == SemanticAudioStatusV1::ReadyWithCodecObjectSummary);
  assert(output.receipt.ready());
  assert(before_allocations == after_allocations);
  assert(output.event_count == 13);
  assert(output.spatial_input.sources.source_count == 13);
  assert(output.receipt.source_record_writes == 13);
  assert(output.receipt.critical_event_count == 8);
  assert(output.receipt.codec_object_count == 8);
  assert(output.receipt.codec_object_summary_bounded);
  assert(output.receipt.content_identity ==
         witness.projection.content_identity);
  assert(output.receipt.roster_identity == 0);
  assert(output.receipt.topology_metadata_hash != 0);
  assert(output.receipt.validation_work_units == 69);
  assert(output.receipt.pcm_frame_work_units == 13U * 32U);
  assert(output.receipt.work_units == 69U + 13U * 32U);
  assert(output.receipt.cancellation_polls == 13U + 13U + 13U * 32U);
  assert(output.events[7].kind == SemanticProjectionKindV1::BossTelegraph);
  assert(output.events[7].boss_phase == BossPhaseV1::Telegraph);
  assert(output.events[9].time_basis == TimeBasisV1::Proper);
  assert(output.events[10].ability_slot == AbilitySlotV1::Q);
  assert(output.events[10].content_identity == 40'001);
  assert(output.spatial_cue_identities[10].source_id == 11);
  assert(output.spatial_cue_identities[10].event_content_identity == 40'001);
  assert(output.spatial_cue_identities[10].projection_content_identity ==
         witness.projection.content_identity);
  assert(output.spatial_cue_identities[10].roster_identity == 0);
  for (std::size_t index = 0; index < output.event_count; ++index) {
    const auto &source = output.spatial_input.sources.sources[index];
    const auto &identity = output.spatial_cue_identities[index];
    assert(identity.source_id == source.source_id);
    assert(identity.event_sequence == source.event_sequence);
    assert(identity.event_content_identity == output.events[index].content_identity);
  }
  assert(output.spatial_input.sources.sources[1].kind ==
         spatial::CueKindV1::PortalDestination);
  assert(output.spatial_input.sources.sources[1].portal_destination_signature ==
         UINT64_C(0xfeed));
  assert(output.spatial_input.sources.sources[7].accessibility_critical);
  assert(output.spatial_input.sources.sources[7].hidden_axis_mask ==
         (UINT16_C(1) << 3U));
  assert(output.spatial_input.acceleration.backend == spatial::BackendV1::ScalarCpu);

  const auto &carrier = output.spatial_input.sources.sources[0];
  bool saw_positive = false;
  bool saw_negative = false;
  const auto sample_rate_millihz =
      static_cast<std::uint64_t>(witness.projection.format.device.sample_rate) *
      1'000U;
  for (std::size_t frame = 0; frame < carrier.frame_count; ++frame) {
    const auto phase =
        (static_cast<std::uint64_t>(frame) *
         witness.projection.events[0].hidden_axis_tone_millihz) %
        sample_rate_millihz;
    const float expected = phase < sample_rate_millihz / 2U ? 0.25F : -0.25F;
    assert(carrier.mono_samples[frame] == expected);
    saw_positive = saw_positive || expected > 0.0F;
    saw_negative = saw_negative || expected < 0.0F;
  }
  assert(saw_positive && saw_negative);

  std::array<std::uint8_t, codec::lsc::v2::kAudioDescriptorBytes> encoded{};
  assert(codec::lsc::v2::encode_audio(output.codec_audio, encoded));
  codec::lsc::v2::AudioDescriptor decoded{};
  assert(codec::lsc::v2::decode_audio(encoded, decoded));
  assert(decoded.topology == output.codec_audio.topology);
  assert(decoded.topology == codec::lsc::v2::Topology::Mobius);
  assert(decoded.seam_orientation == codec::lsc::v2::Orientation::Reflected);
  assert(decoded.phase_policy == static_cast<std::uint8_t>(
                                     codec::mobius::PhasePolicyV1::ConjugateOnTwist));
  assert(decoded.seam_phase_turn_q31 == 0);
  assert(decoded.object_count == 8);
  assert(decoded.critical_cue_count == 8);
  assert(decoded.hidden_axis_signature_mask ==
         output.codec_audio.hidden_axis_signature_mask);

  spatial::SpatialAudioEngineV1 engine{};
  spatial::RenderOutputV1 render{};
  assert(engine.render(output.spatial_input, {}, render) ==
         spatial::RenderErrorV1::None);
  assert(render.semantic_cue_count == 13);
  assert(render.semantic_cues[1].portal_destination_signature ==
         UINT64_C(0xfeed));
  assert(render.semantic_cues[7].caption_id == 10'008);
  assert(render.presentation_hash != 0);
}

void bridge_mixed_seven_is_typed_and_deterministic() {
  auto header = make_header(7);
  header.event_count = 2;
  header.events[0] = base_event(header, 21,
                                SemanticProjectionKindV1::EnemyChampion,
                                SemanticRoleV1::EnemyChampion);
  set_hidden_identity(header, header.events[0]);
  header.events[1] = base_event(header, 22,
                                SemanticProjectionKindV1::Ability,
                                SemanticRoleV1::Wayfarer);
  header.events[1].position.hidden_axis_mask = 0;
  header.events[1].position.known_hidden_axis_mask = 0;
  header.events[1].ability_slot = AbilitySlotV1::R;
  header.events[1].content_identity = 50'001;
  finalize_topology(header);
  MixedSevenSemanticProjectionWitnessV1 witness{
      .projection = header, .roster_digest = 77, .campaign_generation = 3};
  SemanticAudioBridgeOutputV1 first{};
  SemanticAudioBridgeOutputV1 second{};
  assert(build_mixed_seven_semantic_audio_v1(witness, {.work_budget = 1'024},
                                             first) == SemanticAudioStatusV1::Ready);
  assert(build_mixed_seven_semantic_audio_v1(witness, {.work_budget = 1'024},
                                             second) == SemanticAudioStatusV1::Ready);
  assert(first.event_count == 2);
  assert(first.events[0].hidden_axis_id == header.events[0].hidden_axis_id);
  assert(first.events[1].content_identity == 50'001);
  assert(first.events[0].roster_identity == 77);
  assert(first.receipt.content_identity == header.content_identity);
  assert(first.receipt.roster_identity == 77);
  assert(first.spatial_cue_identities[1].event_content_identity == 50'001);
  assert(first.spatial_cue_identities[1].roster_identity == 77);
  assert(std::memcmp(&first, &second, sizeof(first)) == 0);
}

void rejection_is_atomic_and_fail_closed() {
  auto header = make_d4_events();
  D4SemanticProjectionWitnessV1 witness{header};
  SemanticAudioBridgeOutputV1 output{};
  output.event_count = 99;
  output.receipt.status = SemanticAudioStatusV1::Ready;
  output.receipt.canonical_state_hash = UINT64_C(0xabc);

  auto invalid = witness;
  invalid.projection.events[10].content_identity = 0;
  assert(build_d4_semantic_audio_v1(invalid, {}, output) ==
         SemanticAudioStatusV1::InvalidWitness);
  assert(output.event_count == 99);
  assert(output.receipt.status == SemanticAudioStatusV1::Ready);
  assert(output.receipt.canonical_state_hash == UINT64_C(0xabc));

  invalid = witness;
  invalid.projection.events[1].caption_id = 0;
  assert(build_d4_semantic_audio_v1(invalid, {}, output) ==
         SemanticAudioStatusV1::MissingCriticalEquivalent);
  assert(output.event_count == 99);

  invalid = witness;
  invalid.projection.dimension = 5;
  assert(build_d4_semantic_audio_v1(invalid, {}, output) ==
         SemanticAudioStatusV1::UnsupportedDimension);
  assert(output.event_count == 99);

  std::atomic_bool cancelled{true};
  assert(build_d4_semantic_audio_v1(witness,
                                    {.cancellation_requested = &cancelled},
                                    output) == SemanticAudioStatusV1::Cancelled);
  assert(output.event_count == 99);

  assert(build_d4_semantic_audio_v1(witness, {.work_budget = 1}, output) ==
         SemanticAudioStatusV1::WorkBudgetExceeded);
  assert(output.event_count == 99);
  assert(build_d4_semantic_audio_v1(witness, {.work_budget = 484}, output) ==
         SemanticAudioStatusV1::WorkBudgetExceeded);
  assert(output.event_count == 99);

  invalid = witness;
  for (std::size_t index = 0; index < 9; ++index) {
    invalid.projection.events[index].accessibility_critical = true;
    invalid.projection.events[index].caption_id = 70'000 + index;
    invalid.projection.events[index].visual_cue_id = 71'000 + index;
    invalid.projection.events[index].haptic_pattern_id = 72'000 + index;
  }
  assert(build_d4_semantic_audio_v1(invalid, {}, output) ==
         SemanticAudioStatusV1::CodecDescriptorUnrepresentable);
  assert(output.event_count == 99);

  invalid = witness;
  invalid.projection.events[0].hidden_axis_tone_millihz++;
  assert(build_d4_semantic_audio_v1(invalid, {}, output) ==
         SemanticAudioStatusV1::InvalidWitness);
  assert(output.event_count == 99);

  invalid = witness;
  invalid.projection.events[0].position.known_axis_mask &=
      static_cast<std::uint16_t>(~(UINT16_C(1) << 1U));
  invalid.projection.events[0].position.position_q16[1] = 7;
  assert(build_d4_semantic_audio_v1(invalid, {}, output) ==
         SemanticAudioStatusV1::InvalidWitness);
  assert(output.event_count == 99);

  invalid = witness;
  invalid.projection.events[0].position.position_q16[4] = 7;
  assert(build_d4_semantic_audio_v1(invalid, {}, output) ==
         SemanticAudioStatusV1::InvalidWitness);
  assert(output.event_count == 99);

  invalid = witness;
  invalid.projection.listener_known_axis_mask &=
      static_cast<std::uint16_t>(~(UINT16_C(1) << 3U));
  invalid.projection.listener_position_q16[3] = 7;
  assert(build_d4_semantic_audio_v1(invalid, {}, output) ==
         SemanticAudioStatusV1::InvalidWitness);
  assert(output.event_count == 99);

  invalid = witness;
  invalid.projection.events[0].hidden_axis_tone_millihz = 250'000;
  invalid.projection.axes[3].tone_millihz = 250'000;
  assert(build_d4_semantic_audio_v1(invalid, {}, output) ==
         SemanticAudioStatusV1::InvalidWitness);
  assert(output.event_count == 99);
}

void topology_half_twist_and_phase_are_exact() {
  auto header = make_d4_events();
  D4SemanticProjectionWitnessV1 witness{header};
  SemanticAudioBridgeOutputV1 output{};

  auto invalid = witness;
  invalid.projection.format.topology.half_twist_enabled = false;
  assert(build_d4_semantic_audio_v1(invalid, {}, output) ==
         SemanticAudioStatusV1::CodecDescriptorUnrepresentable);

  invalid = witness;
  invalid.projection.format.topology.frequency_orientation_at_seam =
      codec::mobius::OrientationV1::Normal;
  assert(build_d4_semantic_audio_v1(invalid, {}, output) ==
         SemanticAudioStatusV1::CodecDescriptorUnrepresentable);

  invalid = witness;
  invalid.projection.format.topology.phase_policy =
      codec::mobius::PhasePolicyV1::DeclaredRotation;
  invalid.projection.format.topology.seam_phase_turn_q31 = 1;
  assert(build_d4_semantic_audio_v1(invalid, {}, output) ==
         SemanticAudioStatusV1::CodecDescriptorUnrepresentable);

  invalid = witness;
  invalid.projection.format.topology.object_count = 7;
  assert(build_d4_semantic_audio_v1(invalid, {}, output) ==
         SemanticAudioStatusV1::CodecDescriptorUnrepresentable);

  auto planar = make_d4_events();
  finalize_topology(planar, codec::mobius::TopologyV1::Planar);
  D4SemanticProjectionWitnessV1 planar_witness{planar};
  assert(build_d4_semantic_audio_v1(planar_witness, {}, output) ==
         SemanticAudioStatusV1::ReadyWithCodecObjectSummary);
  assert(output.codec_audio.topology == codec::lsc::v2::Topology::Planar);
  assert(output.codec_audio.seam_orientation ==
         codec::lsc::v2::Orientation::Normal);
  assert(output.codec_audio.phase_policy == static_cast<std::uint8_t>(
                                               codec::mobius::PhasePolicyV1::PreserveComplex));
  assert(output.codec_audio.seam_phase_turn_q31 == 0);
}

void deadline_and_status_names_are_stable() {
  auto header = make_d4_events();
  D4SemanticProjectionWitnessV1 witness{header};
  SemanticAudioBridgeOutputV1 output{};
  const auto deadline = std::chrono::steady_clock::now() - std::chrono::milliseconds(1);
  assert(build_d4_semantic_audio_v1(
             witness, {.has_deadline = true, .deadline = deadline}, output) ==
         SemanticAudioStatusV1::DeadlineExceeded);
  assert(std::strcmp(semantic_audio_status_name_v1(
                        SemanticAudioStatusV1::ReadyWithCodecObjectSummary),
                    "ready-with-codec-object-summary") == 0);
}

}  // namespace

[[gnu::noinline]] void *operator new(std::size_t size) {
  return counted_allocate(size);
}
[[gnu::noinline]] void *operator new[](std::size_t size) {
  return counted_allocate(size);
}
void operator delete(void *memory) noexcept { std::free(memory); }
void operator delete[](void *memory) noexcept { std::free(memory); }
void operator delete(void *memory, std::size_t) noexcept { std::free(memory); }
void operator delete[](void *memory, std::size_t) noexcept { std::free(memory); }

static_assert(std::is_trivially_copyable_v<SemanticAudioBridgeOutputV1>);

int main() {
  bridge_d4_preserves_all_typed_events_and_codec_consumer();
  bridge_mixed_seven_is_typed_and_deterministic();
  rejection_is_atomic_and_fail_closed();
  topology_half_twist_and_phase_are_exact();
  deadline_and_status_names_are_stable();
  std::printf("semantic_audio_bridge_v1 d4_events=13 mixed_seven_events=2 "
              "codec_objects=8 cpu_fallback=1\n");
  return 0;
}
