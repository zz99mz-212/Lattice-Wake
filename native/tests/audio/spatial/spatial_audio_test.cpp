#include "audio/spatial/spatial_audio.hpp"

#include <atomic>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>

namespace {

std::atomic<std::size_t> allocation_count{0};
std::uint64_t reference_hash = 0;
latticewake::audio::spatial::OperationCountsV1 maximum_counts{};

[[gnu::noinline]] void *counted_allocate(std::size_t size) {
  allocation_count.fetch_add(1, std::memory_order_relaxed);
  if (void *memory = std::malloc(size)) {
    return memory;
  }
  throw std::bad_alloc{};
}

using namespace latticewake::audio::spatial;

RenderInputV1 make_input(std::uint8_t dimension = 6,
                         LayoutV1 layout = LayoutV1::Binaural,
                         std::uint16_t frames = 64) {
  RenderInputV1 input{};
  input.observation_generation = 77;
  input.listener.observation_generation = 77;
  input.listener.listener_id = 10;
  input.listener.schema_id = 20 + dimension;
  input.listener.dimension = dimension;
  input.listener.known_axis_mask =
      static_cast<std::uint16_t>((UINT32_C(1) << dimension) - UINT32_C(1));
  input.listener.visible_axis = {0, 1, 2};
  input.listener.visible_sign = {1, 1, 1};
  for (std::size_t axis = 0; axis < dimension; ++axis) {
    input.listener.axis_signatures[axis] = {
        .axis_id = 1'000 + axis,
        .tone_millihz = static_cast<std::uint32_t>(220'000 + axis * 31'000),
        .interval_millicents = static_cast<std::uint16_t>(axis * 137),
        .haptic_period_ms = static_cast<std::uint16_t>(80 + axis * 17),
    };
  }
  input.device = {
      .device_generation = 1,
      .sample_rate = 48'000,
      .frames = frames,
      .voice_budget = 8,
      .layout = layout,
  };
  return input;
}

SourceRecordV1 make_source(const RenderInputV1 &input, std::uint64_t id,
                           std::int32_t x_q16, bool critical = false) {
  SourceRecordV1 source{};
  source.observation_generation = input.observation_generation;
  source.source_id = id;
  source.event_sequence = 100 + id;
  source.kind = CueKindV1::HiddenAxisThreat;
  source.priority = static_cast<std::uint8_t>(10 + id);
  source.accessibility_critical = critical;
  source.caption_id = critical ? 5'000 + id : 0;
  source.visual_cue_id = critical ? 6'000 + id : 0;
  source.haptic_pattern_id = critical ? 7'000 + id : 0;
  source.position_q16[0] = x_q16;
  source.position_q16[2] = 2 * 65'536;
  if (input.listener.dimension > 4) {
    source.position_q16[4] = 3 * 65'536;
  }
  source.known_axis_mask = static_cast<std::uint16_t>(
      (UINT32_C(1) << input.listener.dimension) - UINT32_C(1));
  source.hidden_axis_mask = input.listener.dimension > 4 ? UINT16_C(1) << 4 : 0;
  source.direct_gain_q15 = 24'576;
  source.frame_count = input.device.frames;
  for (std::size_t frame = 0; frame < source.frame_count; ++frame) {
    source.mono_samples[frame] = frame == 0 ? 0.75F : 0.1F;
  }
  return source;
}

float energy(const RenderOutputV1 &output, std::size_t channel) {
  float result = 0.0F;
  for (std::size_t frame = 0; frame < output.frame_count; ++frame) {
    result += std::abs(output.planar_samples[channel][frame]);
  }
  return result;
}

void deterministic_dimensional_render_and_no_allocation() {
  SpatialAudioEngineV1 engine{};
  auto input = make_input();
  input.sources.source_count = 2;
  input.sources.sources[0] = make_source(input, 1, 65'536, true);
  input.sources.sources[0].kind = CueKindV1::PortalDestination;
  input.sources.sources[0].portal_destination_signature = 0xabc;
  input.sources.sources[0].portal_wet_basis_points = 2'000;
  input.sources.sources[1] = make_source(input, 2, -65'536);
  input.sources.sources[1].kind = CueKindV1::Weather;
  input.sources.sources[1].weather_absorption_basis_points = 3'000;
  input.sources.sources[1].causal_delay_frames = 2;

  RenderOutputV1 first{};
  RenderOutputV1 second{};
  const auto before = allocation_count.load(std::memory_order_relaxed);
  assert(engine.render(input, {}, first) == RenderErrorV1::None);
  const auto after = allocation_count.load(std::memory_order_relaxed);
  assert(before == after);
  assert(engine.render(input, {}, second) == RenderErrorV1::None);
  assert(first.presentation_hash != 0);
  reference_hash = first.presentation_hash;
  assert(first.presentation_hash == second.presentation_hash);
  assert(first.rendered_voice_count == 2);
  assert(first.channel_count == 2);
  assert(first.operations.sample_voice_iterations == 2 * input.device.frames);
  assert(first.semantic_cues[0].hidden_axis_id == 1'004);
  assert(first.semantic_cues[0].hidden_axis_tone_millihz == 344'000);
  assert(first.semantic_cues[0].portal_destination_signature == 0xabc);
  assert(first.semantic_cues[0].visible_octant_x == 1);
  assert(first.semantic_cues[1].visible_octant_x == -1);
  assert(first.peak_absolute_sample <= 1.0F);
}

void layouts_and_axis_ranges_are_bounded() {
  SpatialAudioEngineV1 engine{};
  const LayoutV1 layouts[] = {LayoutV1::Mono, LayoutV1::Stereo,
                              LayoutV1::Binaural, LayoutV1::FirstOrderAmbisonic,
                              LayoutV1::Surround51};
  const std::uint8_t expected[] = {1, 2, 2, 4, 6};
  for (std::size_t index = 0; index < std::size(layouts); ++index) {
    auto input = make_input(12, layouts[index], 32);
    input.sources.source_count = 1;
    input.sources.sources[0] = make_source(input, 1, 65'536);
    input.sources.sources[0].hidden_axis_mask = UINT16_C(1) << 11;
    RenderOutputV1 output{};
    assert(engine.render(input, {}, output) == RenderErrorV1::None);
    assert(output.channel_count == expected[index]);
    assert(output.semantic_cues[0].hidden_axis_id == 1'011);
  }

  for (std::uint8_t dimension = 4; dimension <= 12; ++dimension) {
    auto input = make_input(dimension, LayoutV1::Mono, 16);
    input.sources.source_count = 1;
    input.sources.sources[0] = make_source(input, 1, 0);
    RenderOutputV1 output{};
    assert(engine.render(input, {}, output) == RenderErrorV1::None);
  }
}

void binaural_direction_and_mono_equivalence() {
  SpatialAudioEngineV1 engine{};
  auto right = make_input(6, LayoutV1::Binaural);
  right.sources.source_count = 1;
  right.sources.sources[0] = make_source(right, 1, 3 * 65'536);
  RenderOutputV1 right_output{};
  assert(engine.render(right, {}, right_output) == RenderErrorV1::None);
  assert(energy(right_output, 1) > energy(right_output, 0));

  auto left = right;
  left.sources.sources[0].position_q16[0] = -3 * 65'536;
  RenderOutputV1 left_output{};
  assert(engine.render(left, {}, left_output) == RenderErrorV1::None);
  assert(energy(left_output, 0) > energy(left_output, 1));

  right.device.layout = LayoutV1::Mono;
  left.device.layout = LayoutV1::Mono;
  RenderOutputV1 mono_right{};
  RenderOutputV1 mono_left{};
  assert(engine.render(right, {}, mono_right) == RenderErrorV1::None);
  assert(engine.render(left, {}, mono_left) == RenderErrorV1::None);
  for (std::size_t frame = 0; frame < right.device.frames; ++frame) {
    assert(mono_right.planar_samples[0][frame] ==
           mono_left.planar_samples[0][frame]);
  }
}

void voice_stealing_preserves_critical_cues() {
  SpatialAudioEngineV1 engine{};
  auto input = make_input();
  input.device.voice_budget = 1;
  input.sources.source_count = 2;
  input.sources.sources[0] = make_source(input, 1, 0, false);
  input.sources.sources[0].priority = 250;
  input.sources.sources[1] = make_source(input, 2, 0, true);
  input.sources.sources[1].priority = 1;
  RenderOutputV1 output{};
  assert(engine.render(input, {}, output) == RenderErrorV1::None);
  assert(output.rendered_voice_count == 1);
  assert(output.stolen_voice_count == 1);
  assert(output.semantic_cues[0].voice_stolen);
  assert(output.semantic_cues[1].rendered);

  input.sources.sources[0] = make_source(input, 1, 0, true);
  input.sources.sources[0].haptic_pattern_id = 0;
  assert(engine.render(input, {}, output) ==
         RenderErrorV1::MissingCriticalEquivalent);
  input.sources.sources[0].haptic_pattern_id = 7'001;
  assert(engine.render(input, {}, output) ==
         RenderErrorV1::CriticalVoiceCapacity);
}

void device_loss_cancellation_and_backpressure_fail_safe() {
  SpatialAudioEngineV1 engine{};
  auto input = make_input();
  input.sources.source_count = 1;
  input.sources.sources[0] = make_source(input, 1, 0, true);
  RenderOutputV1 output{};

  engine.lose_device(1);
  assert(engine.render(input, {}, output) == RenderErrorV1::DeviceLost);
  assert(output.semantic_cues[0].caption_id != 0);
  assert(!output.semantic_cues[0].rendered);
  assert(energy(output, 0) == 0.0F);
  assert(engine.recover_device(2));
  input.device.device_generation = 2;
  assert(engine.render(input, {}, output) == RenderErrorV1::None);

  std::atomic_bool cancel{true};
  assert(engine.render(input, {.cancellation_requested = &cancel}, output) ==
         RenderErrorV1::Cancelled);
  assert(!output.semantic_cues[0].rendered);
  assert(energy(output, 0) == 0.0F);

  input.sources.source_count = kMaximumSubmittedSources + 1;
  assert(engine.render(input, {}, output) == RenderErrorV1::Backpressure);
}

void malformed_records_and_accelerator_claims_fail_closed() {
  SpatialAudioEngineV1 engine{};
  auto input = make_input();
  input.sources.source_count = 1;
  input.sources.sources[0] = make_source(input, 1, 0);
  RenderOutputV1 output{};

  input.sources.sources[1].source_id = 99;
  assert(engine.render(input, {}, output) == RenderErrorV1::InvalidSource);
  input.sources.sources[1] = {};
  input.sources.sources[0].known_axis_mask = UINT16_C(1) << 10;
  assert(engine.render(input, {}, output) == RenderErrorV1::InvalidSource);
  input.sources.sources[0] = make_source(input, 1, 0);
  input.sources.sources[0].mono_samples[4] =
      std::numeric_limits<float>::infinity();
  assert(engine.render(input, {}, output) == RenderErrorV1::InvalidSource);
  input.sources.sources[0] = make_source(input, 1, 0);
  input.sources.sources[0].frame_count =
      std::numeric_limits<std::uint16_t>::max();
  assert(engine.render(input, {}, output) == RenderErrorV1::InvalidSource);
  input.sources.sources[0] = make_source(input, 1, 0);
  input.sources.sources[0].mono_samples[input.device.frames] = 0.25F;
  assert(engine.render(input, {}, output) == RenderErrorV1::InvalidSource);

  AccelerationEvidenceV1 evidence{};
  evidence.module_digest = 1;
  evidence.measurement_digest = 2;
  evidence.total_path_p95_ns = 3;
  evidence.capability_present = true;
  evidence.exact_cpu_parity = true;
  evidence.measured_benefit = true;
  evidence.quarantined = false;
  assert(!kSpirvSpatialAudioImplemented);
  assert(select_backend(evidence) == BackendV1::ScalarCpu);
}

void limiter_contains_overload() {
  SpatialAudioEngineV1 engine{};
  auto input = make_input(6, LayoutV1::Mono, 16);
  input.sources.source_count = 8;
  input.device.voice_budget = 8;
  for (std::size_t index = 0; index < input.sources.source_count; ++index) {
    input.sources.sources[index] = make_source(input, index + 1, 0);
    input.sources.sources[index].direct_gain_q15 = 4 * 32'768;
    for (std::size_t frame = 0; frame < input.device.frames; ++frame) {
      input.sources.sources[index].mono_samples[frame] = 4.0F;
    }
  }
  RenderOutputV1 output{};
  assert(engine.render(input, {}, output) == RenderErrorV1::None);
  assert(output.pre_limiter_clip_count > 0);
  assert(output.peak_absolute_sample == 1.0F);
}

void maximum_block_has_declared_linear_work() {
  SpatialAudioEngineV1 engine{};
  auto input = make_input(12, LayoutV1::Surround51,
                          static_cast<std::uint16_t>(kMaximumFramesPerBlock));
  input.device.voice_budget = kMaximumRenderedVoices;
  input.sources.source_count = kMaximumSubmittedSources;
  for (std::size_t index = 0; index < input.sources.source_count; ++index) {
    input.sources.sources[index] = make_source(input, index + 1, 0);
  }
  RenderOutputV1 output{};
  const auto before = allocation_count.load(std::memory_order_relaxed);
  assert(engine.render(input, {}, output) == RenderErrorV1::None);
  const auto after = allocation_count.load(std::memory_order_relaxed);
  assert(before == after);
  assert(output.operations.source_records_validated ==
         kMaximumSubmittedSources);
  assert(output.operations.sample_voice_iterations ==
         kMaximumRenderedVoices * kMaximumFramesPerBlock);
  assert(output.operations.voice_rank_comparisons <=
         kMaximumSubmittedSources * kMaximumRenderedVoices);
  maximum_counts = output.operations;
}

} // namespace

[[gnu::noinline]] void *operator new(std::size_t size) {
  return counted_allocate(size);
}

[[gnu::noinline]] void *operator new[](std::size_t size) {
  return counted_allocate(size);
}

[[gnu::noinline]] void operator delete(void *memory) noexcept {
  std::free(memory);
}

[[gnu::noinline]] void operator delete[](void *memory) noexcept {
  std::free(memory);
}

[[gnu::noinline]] void operator delete(void *memory, std::size_t) noexcept {
  std::free(memory);
}

[[gnu::noinline]] void operator delete[](void *memory, std::size_t) noexcept {
  std::free(memory);
}

int main() {
  deterministic_dimensional_render_and_no_allocation();
  layouts_and_axis_ranges_are_bounded();
  binaural_direction_and_mono_equivalence();
  voice_stealing_preserves_critical_cues();
  device_loss_cancellation_and_backpressure_fail_safe();
  malformed_records_and_accelerator_claims_fail_closed();
  limiter_contains_overload();
  maximum_block_has_declared_linear_work();
  std::printf(
      "spatial_audio_e1 hash=%016llx input_bytes=%zu output_bytes=%zu "
      "engine_bytes=%zu capacities=%zux%zux%zu "
      "max_sample_iterations=%llu max_rank_comparisons=%llu\n",
      static_cast<unsigned long long>(reference_hash), sizeof(RenderInputV1),
      sizeof(RenderOutputV1), sizeof(SpatialAudioEngineV1),
      kMaximumSubmittedSources, kMaximumFramesPerBlock, kMaximumOutputChannels,
      static_cast<unsigned long long>(maximum_counts.sample_voice_iterations),
      static_cast<unsigned long long>(maximum_counts.voice_rank_comparisons));
  return 0;
}
