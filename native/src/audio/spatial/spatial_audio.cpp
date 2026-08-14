#include "audio/spatial/spatial_audio.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <type_traits>

namespace latticewake::audio::spatial {
namespace {

constexpr float kQ15Scale = 32768.0F;
constexpr float kQ16Scale = 65536.0F;
constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);
constexpr std::size_t kCancellationPollFrames = 32;

struct VoiceGeometry final {
  float x = 0.0F;
  float y = 0.0F;
  float z = 0.0F;
  float gain = 0.0F;
  float left_gain = 0.0F;
  float right_gain = 0.0F;
  std::uint8_t far_ear_delay = 0;
  bool source_is_left = false;
};

[[nodiscard]] bool zero_source(const SourceRecordV1 &source) noexcept {
  if (!(source.observation_generation == 0 && source.source_id == 0 &&
        source.event_sequence == 0 && source.priority == 0 &&
        source.kind == CueKindV1::World && !source.accessibility_critical &&
        source.caption_id == 0 && source.visual_cue_id == 0 &&
        source.haptic_pattern_id == 0 && source.known_axis_mask == 0 &&
        source.hidden_axis_mask == 0 &&
        source.portal_destination_signature == 0 &&
        source.direct_gain_q15 == 0 && source.occlusion_basis_points == 0 &&
        source.weather_absorption_basis_points == 0 &&
        source.portal_wet_basis_points == 0 &&
        source.causal_delay_frames == 0 && source.frame_count == 0)) {
    return false;
  }
  for (const auto coordinate : source.position_q16) {
    if (coordinate != 0) {
      return false;
    }
  }
  for (const auto sample : source.mono_samples) {
    if (std::bit_cast<std::uint32_t>(sample) != 0) {
      return false;
    }
  }
  return true;
}

[[nodiscard]] bool valid_layout(LayoutV1 layout) noexcept {
  return channel_count(layout) != 0;
}

[[nodiscard]] bool valid_listener(const ListenerRecordV1 &listener,
                                  std::uint64_t generation) noexcept {
  if (listener.observation_generation != generation ||
      listener.listener_id == 0 || listener.schema_id == 0 ||
      listener.dimension < 4 || listener.dimension > kMaximumSpatialAxes) {
    return false;
  }
  const std::uint16_t dimension_mask = static_cast<std::uint16_t>(
      (UINT32_C(1) << listener.dimension) - UINT32_C(1));
  if ((listener.known_axis_mask & ~dimension_mask) != 0) {
    return false;
  }
  std::uint16_t visible_mask = 0;
  for (std::size_t visible = 0; visible < 3; ++visible) {
    const auto axis = listener.visible_axis[visible];
    if (axis >= listener.dimension ||
        (listener.visible_sign[visible] != -1 &&
         listener.visible_sign[visible] != 1) ||
        (listener.known_axis_mask & (UINT16_C(1) << axis)) == 0 ||
        (visible_mask & (UINT16_C(1) << axis)) != 0) {
      return false;
    }
    visible_mask |= static_cast<std::uint16_t>(UINT16_C(1) << axis);
  }
  for (std::size_t axis = 0; axis < listener.dimension; ++axis) {
    const auto &signature = listener.axis_signatures[axis];
    if (signature.axis_id == 0 || signature.tone_millihz < 20'000 ||
        signature.tone_millihz > 24'000'000 ||
        signature.haptic_period_ms < 20 || signature.haptic_period_ms > 4'000) {
      return false;
    }
    if ((listener.known_axis_mask & (UINT16_C(1) << axis)) == 0 &&
        listener.position_q16[axis] != 0) {
      return false;
    }
  }
  for (std::size_t axis = listener.dimension; axis < kMaximumSpatialAxes;
       ++axis) {
    const auto &signature = listener.axis_signatures[axis];
    if (listener.position_q16[axis] != 0 || signature.axis_id != 0 ||
        signature.tone_millihz != 0 || signature.interval_millicents != 0 ||
        signature.haptic_period_ms != 0) {
      return false;
    }
  }
  return true;
}

[[nodiscard]] bool finite_samples(const SourceRecordV1 &source) noexcept {
  for (std::size_t frame = 0; frame < source.frame_count; ++frame) {
    if (!std::isfinite(source.mono_samples[frame]) ||
        std::abs(source.mono_samples[frame]) > 4.0F) {
      return false;
    }
  }
  return true;
}

[[nodiscard]] bool valid_source(const SourceRecordV1 &source,
                                const RenderInputV1 &input) noexcept {
  if (source.frame_count != input.device.frames ||
      source.frame_count > kMaximumFramesPerBlock) {
    return false;
  }
  const std::uint16_t dimension_mask = static_cast<std::uint16_t>(
      (UINT32_C(1) << input.listener.dimension) - UINT32_C(1));
  const auto cue_value = static_cast<std::uint8_t>(source.kind);
  std::uint16_t visible_mask = 0;
  for (const auto axis : input.listener.visible_axis) {
    visible_mask |= static_cast<std::uint16_t>(UINT16_C(1) << axis);
  }
  bool canonical_tails_are_zero = true;
  for (std::size_t axis = 0; axis < kMaximumSpatialAxes; ++axis) {
    const bool disclosed =
        (source.known_axis_mask & (UINT16_C(1) << axis)) != 0;
    if ((axis >= input.listener.dimension || !disclosed) &&
        source.position_q16[axis] != 0) {
      canonical_tails_are_zero = false;
    }
  }
  for (std::size_t frame = source.frame_count; frame < kMaximumFramesPerBlock;
       ++frame) {
    if (std::bit_cast<std::uint32_t>(source.mono_samples[frame]) != 0) {
      canonical_tails_are_zero = false;
    }
  }
  const bool portal_identity_valid =
      (source.kind == CueKindV1::PortalDestination) ==
      (source.portal_destination_signature != 0);
  return canonical_tails_are_zero && portal_identity_valid &&
         cue_value >= static_cast<std::uint8_t>(CueKindV1::World) &&
         cue_value <= static_cast<std::uint8_t>(CueKindV1::Weather) &&
         source.observation_generation == input.observation_generation &&
         source.source_id != 0 && source.event_sequence != 0 &&
         source.priority != 0 && source.direct_gain_q15 <= 4U * 32768U &&
         source.occlusion_basis_points <= 10'000 &&
         source.weather_absorption_basis_points <= 10'000 &&
         source.portal_wet_basis_points <= 10'000 &&
         source.causal_delay_frames <= input.device.frames &&
         (source.known_axis_mask & ~dimension_mask) == 0 &&
         (source.known_axis_mask & ~input.listener.known_axis_mask) == 0 &&
         (source.hidden_axis_mask & ~dimension_mask) == 0 &&
         (source.hidden_axis_mask & source.known_axis_mask) ==
             source.hidden_axis_mask &&
         (source.hidden_axis_mask & visible_mask) == 0 &&
         finite_samples(source);
}

[[nodiscard]] bool outranks(const SourceRecordV1 &left,
                            const SourceRecordV1 &right) noexcept {
  if (left.accessibility_critical != right.accessibility_critical) {
    return left.accessibility_critical;
  }
  if (left.priority != right.priority) {
    return left.priority > right.priority;
  }
  if (left.event_sequence != right.event_sequence) {
    return left.event_sequence < right.event_sequence;
  }
  return left.source_id < right.source_id;
}

[[nodiscard]] std::int8_t octant(std::int64_t value) noexcept {
  return value < 0 ? -1 : (value > 0 ? 1 : 0);
}

[[nodiscard]] std::size_t first_hidden_axis(std::uint16_t mask) noexcept {
  for (std::size_t axis = 0; axis < kMaximumSpatialAxes; ++axis) {
    if ((mask & (UINT16_C(1) << axis)) != 0) {
      return axis;
    }
  }
  return kMaximumSpatialAxes;
}

[[nodiscard]] VoiceGeometry geometry(const SourceRecordV1 &source,
                                     const ListenerRecordV1 &listener,
                                     std::uint32_t sample_rate) noexcept {
  VoiceGeometry result{};
  const auto delta = [&](std::size_t visible) noexcept {
    const auto axis = listener.visible_axis[visible];
    const auto raw = static_cast<std::int64_t>(source.position_q16[axis]) -
                     listener.position_q16[axis];
    return static_cast<float>(raw) * listener.visible_sign[visible] / kQ16Scale;
  };
  result.x = delta(0);
  result.y = delta(1);
  result.z = delta(2);
  const float distance = std::sqrt(result.x * result.x + result.y * result.y +
                                   result.z * result.z);
  const float direct = static_cast<float>(source.direct_gain_q15) / kQ15Scale;
  const float transmission =
      static_cast<float>(10'000 - source.occlusion_basis_points) / 10'000.0F;
  const float absorption =
      static_cast<float>(10'000 - source.weather_absorption_basis_points) /
      10'000.0F;
  result.gain = direct * transmission * absorption / (1.0F + distance);
  const float pan_denom =
      std::max(1.0F, std::abs(result.x) + std::abs(result.z));
  const float pan = std::clamp(result.x / pan_denom, -1.0F, 1.0F);
  // Portable parametric binaural baseline: equal-power ILD and a bounded
  // block-local ITD. It does not embed or imply any measured HRTF dataset.
  result.left_gain = std::sqrt(0.5F * (1.0F - pan));
  result.right_gain = std::sqrt(0.5F * (1.0F + pan));
  const float maximum_itd_frames = static_cast<float>(sample_rate) * 0.0007F;
  result.far_ear_delay = static_cast<std::uint8_t>(
      std::min(255.0F, std::abs(pan) * maximum_itd_frames));
  result.source_is_left = pan < 0.0F;
  return result;
}

void add_layout_sample(LayoutV1 layout, const VoiceGeometry &geo,
                       float near_sample, float far_sample, std::size_t frame,
                       RenderOutputV1 &output) noexcept {
  switch (layout) {
  case LayoutV1::Mono:
    output.planar_samples[0][frame] += near_sample * geo.gain;
    return;
  case LayoutV1::Stereo:
    output.planar_samples[0][frame] += near_sample * geo.gain * geo.left_gain;
    output.planar_samples[1][frame] += near_sample * geo.gain * geo.right_gain;
    return;
  case LayoutV1::Binaural:
    output.planar_samples[0][frame] +=
        (geo.source_is_left ? near_sample : far_sample) * geo.gain *
        geo.left_gain;
    output.planar_samples[1][frame] +=
        (geo.source_is_left ? far_sample : near_sample) * geo.gain *
        geo.right_gain;
    return;
  case LayoutV1::FirstOrderAmbisonic: {
    const float norm = std::max(
        1.0F, std::sqrt(geo.x * geo.x + geo.y * geo.y + geo.z * geo.z));
    output.planar_samples[0][frame] += near_sample * geo.gain * 0.70710678F;
    output.planar_samples[1][frame] += near_sample * geo.gain * geo.x / norm;
    output.planar_samples[2][frame] += near_sample * geo.gain * geo.y / norm;
    output.planar_samples[3][frame] += near_sample * geo.gain * geo.z / norm;
    return;
  }
  case LayoutV1::Surround51: {
    const float left = geo.left_gain;
    const float right = geo.right_gain;
    const float front = geo.z >= 0.0F ? 1.0F : 0.35F;
    const float rear = geo.z < 0.0F ? 0.85F : 0.15F;
    output.planar_samples[0][frame] += near_sample * geo.gain * left * front;
    output.planar_samples[1][frame] += near_sample * geo.gain * right * front;
    output.planar_samples[2][frame] += near_sample * geo.gain * 0.35F;
    output.planar_samples[3][frame] += near_sample * geo.gain * 0.08F;
    output.planar_samples[4][frame] += near_sample * geo.gain * left * rear;
    output.planar_samples[5][frame] += near_sample * geo.gain * right * rear;
    return;
  }
  }
}

void hash_byte(std::uint64_t &hash, std::uint8_t value) noexcept {
  hash ^= value;
  hash *= kFnvPrime;
}

template <typename Integer>
void hash_integer(std::uint64_t &hash, Integer value) noexcept {
  using Unsigned = std::make_unsigned_t<Integer>;
  const auto encoded = static_cast<Unsigned>(value);
  for (std::size_t byte = 0; byte < sizeof(Unsigned); ++byte) {
    hash_byte(hash, static_cast<std::uint8_t>(encoded >> (byte * 8U)));
  }
}

void finish_hash(RenderOutputV1 &output) noexcept {
  std::uint64_t hash = kFnvOffset;
  hash_integer(hash, static_cast<std::uint8_t>(output.error));
  hash_integer(hash, static_cast<std::uint8_t>(output.selected_backend));
  hash_integer(hash, output.device_generation);
  hash_integer(hash, output.channel_count);
  hash_integer(hash, output.frame_count);
  hash_integer(hash, output.rendered_voice_count);
  for (std::size_t channel = 0; channel < output.channel_count; ++channel) {
    for (std::size_t frame = 0; frame < output.frame_count; ++frame) {
      hash_integer(hash, std::bit_cast<std::uint32_t>(
                             output.planar_samples[channel][frame]));
    }
  }
  for (std::size_t index = 0; index < output.semantic_cue_count; ++index) {
    const auto &cue = output.semantic_cues[index];
    hash_integer(hash, cue.source_id);
    hash_integer(hash, static_cast<std::uint8_t>(cue.kind));
    hash_integer(hash, cue.caption_id);
    hash_integer(hash, cue.visual_cue_id);
    hash_integer(hash, cue.haptic_pattern_id);
    hash_integer(hash, cue.portal_destination_signature);
    hash_integer(hash, cue.hidden_axis_id);
    hash_integer(hash, cue.hidden_axis_tone_millihz);
    hash_integer(hash, cue.hidden_axis_haptic_period_ms);
    hash_integer(hash, cue.visible_octant_x);
    hash_integer(hash, cue.visible_octant_y);
    hash_integer(hash, cue.visible_octant_z);
    hash_integer(hash, static_cast<std::uint8_t>(cue.rendered));
    hash_integer(hash, static_cast<std::uint8_t>(cue.voice_stolen));
  }
  output.presentation_hash = hash;
}

void clear_audio(RenderOutputV1 &output) noexcept {
  for (auto &channel : output.planar_samples) {
    channel.fill(0.0F);
  }
  output.rendered_voice_count = 0;
  output.pre_limiter_clip_count = 0;
  output.peak_absolute_sample = 0.0F;
  for (std::size_t index = 0; index < output.semantic_cue_count; ++index) {
    output.semantic_cues[index].rendered = false;
  }
}

} // namespace

std::uint8_t channel_count(LayoutV1 layout) noexcept {
  switch (layout) {
  case LayoutV1::Mono:
    return 1;
  case LayoutV1::Stereo:
  case LayoutV1::Binaural:
    return 2;
  case LayoutV1::FirstOrderAmbisonic:
    return 4;
  case LayoutV1::Surround51:
    return 6;
  }
  return 0;
}

BackendV1 select_backend(const AccelerationEvidenceV1 &evidence) noexcept {
  if (kSpirvSpatialAudioImplemented &&
      evidence.backend == BackendV1::SpirvCompute &&
      evidence.contract_version == kSpatialAudioContractVersion &&
      evidence.module_digest != 0 && evidence.measurement_digest != 0 &&
      evidence.total_path_p95_ns != 0 && evidence.capability_present &&
      evidence.exact_cpu_parity && evidence.measured_benefit &&
      !evidence.quarantined) {
    return BackendV1::SpirvCompute;
  }
  return BackendV1::ScalarCpu;
}

void SpatialAudioEngineV1::lose_device(std::uint64_t generation) noexcept {
  if (generation == device_generation_.load(std::memory_order_acquire)) {
    device_available_.store(false, std::memory_order_release);
  }
}

bool SpatialAudioEngineV1::recover_device(std::uint64_t generation) noexcept {
  auto current = device_generation_.load(std::memory_order_acquire);
  if (generation == 0 || generation <= current) {
    return false;
  }
  while (!device_generation_.compare_exchange_weak(current, generation,
                                                   std::memory_order_acq_rel,
                                                   std::memory_order_acquire)) {
    if (generation <= current) {
      return false;
    }
  }
  device_available_.store(true, std::memory_order_release);
  return true;
}

std::uint64_t SpatialAudioEngineV1::device_generation() const noexcept {
  return device_generation_.load(std::memory_order_acquire);
}

bool SpatialAudioEngineV1::device_available() const noexcept {
  return device_available_.load(std::memory_order_acquire);
}

RenderErrorV1
SpatialAudioEngineV1::render(const RenderInputV1 &input,
                             const RenderControlV1 &control,
                             RenderOutputV1 &output) const noexcept {
  output = {};
  output.selected_backend = select_backend(input.acceleration);
  output.device_generation = input.device.device_generation;
  output.channel_count = channel_count(input.device.layout);
  output.frame_count = input.device.frames;

  if (input.contract_version != kSpatialAudioContractVersion) {
    output.error = RenderErrorV1::InvalidContract;
    return output.error;
  }
  if (!valid_listener(input.listener, input.observation_generation)) {
    output.error = RenderErrorV1::InvalidListener;
    return output.error;
  }
  if (input.device.device_generation == 0 ||
      input.device.sample_rate < kMinimumSampleRate ||
      input.device.sample_rate > kMaximumSampleRate ||
      input.device.frames == 0 ||
      input.device.frames > kMaximumFramesPerBlock ||
      input.device.voice_budget == 0 ||
      input.device.voice_budget > kMaximumRenderedVoices ||
      !valid_layout(input.device.layout)) {
    output.error = RenderErrorV1::InvalidDevice;
    return output.error;
  }
  if (input.sources.source_count > kMaximumSubmittedSources) {
    output.error = RenderErrorV1::Backpressure;
    return output.error;
  }

  std::array<std::uint8_t, kMaximumRenderedVoices> selected{};
  std::size_t selected_count = 0;
  std::size_t critical_count = 0;
  for (std::size_t index = 0; index < input.sources.source_count; ++index) {
    const auto &source = input.sources.sources[index];
    ++output.operations.source_records_validated;
    if (!valid_source(source, input)) {
      output.error = RenderErrorV1::InvalidSource;
      return output.error;
    }
    if (source.accessibility_critical) {
      ++critical_count;
      if (source.caption_id == 0 || source.visual_cue_id == 0 ||
          source.haptic_pattern_id == 0) {
        output.error = RenderErrorV1::MissingCriticalEquivalent;
        return output.error;
      }
    }
    auto &semantic = output.semantic_cues[index];
    semantic.source_id = source.source_id;
    semantic.kind = source.kind;
    semantic.caption_id = source.caption_id;
    semantic.visual_cue_id = source.visual_cue_id;
    semantic.haptic_pattern_id = source.haptic_pattern_id;
    semantic.portal_destination_signature = source.portal_destination_signature;
    const auto hidden = first_hidden_axis(source.hidden_axis_mask);
    if (hidden < input.listener.dimension) {
      const auto &signature = input.listener.axis_signatures[hidden];
      semantic.hidden_axis_id = signature.axis_id;
      semantic.hidden_axis_tone_millihz = signature.tone_millihz;
      semantic.hidden_axis_haptic_period_ms = signature.haptic_period_ms;
    }
    for (std::size_t visible = 0; visible < 3; ++visible) {
      const auto axis = input.listener.visible_axis[visible];
      const auto delta = (static_cast<std::int64_t>(source.position_q16[axis]) -
                          input.listener.position_q16[axis]) *
                         input.listener.visible_sign[visible];
      if (visible == 0) {
        semantic.visible_octant_x = octant(delta);
      } else if (visible == 1) {
        semantic.visible_octant_y = octant(delta);
      } else {
        semantic.visible_octant_z = octant(delta);
      }
    }

    std::size_t insert = selected_count;
    while (insert > 0) {
      ++output.operations.voice_rank_comparisons;
      if (!outranks(source, input.sources.sources[selected[insert - 1]])) {
        break;
      }
      if (insert < input.device.voice_budget) {
        selected[insert] = selected[insert - 1];
      }
      --insert;
    }
    if (insert < input.device.voice_budget) {
      selected[insert] = static_cast<std::uint8_t>(index);
      selected_count =
          std::min<std::size_t>(selected_count + 1, input.device.voice_budget);
    }
  }
  output.semantic_cue_count =
      static_cast<std::uint8_t>(input.sources.source_count);
  for (std::size_t index = input.sources.source_count;
       index < kMaximumSubmittedSources; ++index) {
    if (!zero_source(input.sources.sources[index])) {
      output.error = RenderErrorV1::InvalidSource;
      return output.error;
    }
  }
  if (critical_count > input.device.voice_budget) {
    output.error = RenderErrorV1::CriticalVoiceCapacity;
    finish_hash(output);
    return output.error;
  }

  for (std::size_t index = 0; index < input.sources.source_count; ++index) {
    output.semantic_cues[index].voice_stolen = true;
  }
  for (std::size_t slot = 0; slot < selected_count; ++slot) {
    auto &semantic = output.semantic_cues[selected[slot]];
    semantic.rendered = true;
    semantic.voice_stolen = false;
  }
  output.stolen_voice_count =
      static_cast<std::uint8_t>(input.sources.source_count - selected_count);

  if (!device_available() ||
      input.device.device_generation != device_generation()) {
    clear_audio(output);
    output.error = RenderErrorV1::DeviceLost;
    finish_hash(output);
    return output.error;
  }

  for (std::size_t slot = 0; slot < selected_count; ++slot) {
    const auto &source = input.sources.sources[selected[slot]];
    const auto geo = geometry(source, input.listener, input.device.sample_rate);
    const std::size_t hidden = first_hidden_axis(source.hidden_axis_mask);
    const std::uint32_t spectral_period =
        hidden < input.listener.dimension
            ? std::max<std::uint32_t>(
                  2,
                  input.device.sample_rate /
                      std::max<std::uint32_t>(
                          1,
                          input.listener.axis_signatures[hidden].tone_millihz /
                              1000U))
            : 1;
    for (std::size_t frame = 0; frame < input.device.frames; ++frame) {
      if ((frame % kCancellationPollFrames) == 0) {
        ++output.operations.cancellation_polls;
        if (control.cancellation_requested != nullptr &&
            control.cancellation_requested->load(std::memory_order_relaxed)) {
          clear_audio(output);
          output.error = RenderErrorV1::Cancelled;
          finish_hash(output);
          return output.error;
        }
      }
      ++output.operations.sample_voice_iterations;
      const std::size_t source_frame = frame >= source.causal_delay_frames
                                           ? frame - source.causal_delay_frames
                                           : kMaximumFramesPerBlock;
      const std::size_t far_source_frame =
          source_frame < kMaximumFramesPerBlock &&
                  source_frame >= geo.far_ear_delay
              ? source_frame - geo.far_ear_delay
              : kMaximumFramesPerBlock;
      float sample = source_frame < kMaximumFramesPerBlock &&
                             source_frame < source.frame_count
                         ? source.mono_samples[source_frame]
                         : 0.0F;
      float far_sample = far_source_frame < kMaximumFramesPerBlock &&
                                 far_source_frame < source.frame_count
                             ? source.mono_samples[far_source_frame]
                             : 0.0F;
      if (hidden < input.listener.dimension) {
        const auto phase = static_cast<std::uint32_t>(
            (frame + (source.event_sequence % spectral_period)) %
            spectral_period);
        sample *= phase < (spectral_period / 2U) ? 1.0F : 0.82F;
        far_sample *= phase < (spectral_period / 2U) ? 1.0F : 0.82F;
      }
      if (source.portal_wet_basis_points != 0 &&
          source_frame < source.frame_count && source_frame >= 7) {
        sample += source.mono_samples[source_frame - 7] *
                  static_cast<float>(source.portal_wet_basis_points) /
                  20'000.0F;
      }
      add_layout_sample(input.device.layout, geo, sample, far_sample, frame,
                        output);
    }
  }
  output.rendered_voice_count = static_cast<std::uint8_t>(selected_count);

  for (std::size_t channel = 0; channel < output.channel_count; ++channel) {
    for (std::size_t frame = 0; frame < output.frame_count; ++frame) {
      auto &sample = output.planar_samples[channel][frame];
      if (std::abs(sample) > 1.0F) {
        ++output.pre_limiter_clip_count;
        sample = std::clamp(sample, -1.0F, 1.0F);
      }
      output.peak_absolute_sample =
          std::max(output.peak_absolute_sample, std::abs(sample));
    }
  }
  if (!device_available() ||
      input.device.device_generation != device_generation()) {
    clear_audio(output);
    output.error = RenderErrorV1::DeviceLost;
    finish_hash(output);
    return output.error;
  }
  output.error = RenderErrorV1::None;
  finish_hash(output);
  return output.error;
}

} // namespace latticewake::audio::spatial
