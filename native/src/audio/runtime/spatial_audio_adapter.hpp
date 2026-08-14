#pragma once

#include <cstddef>
#include <cstdint>

#include "audio/spatial/spatial_audio.hpp"
#include "projection/projection_frame.hpp"

namespace latticewake::audio::runtime {

// A source-local presentation bridge.  It accepts only an already acquired,
// immutable ProjectionPayloadV1 and produces a copied scalar-audio input.  It
// neither retains pointers into projection/simulation state nor has any path
// to issue a simulation command.
constexpr std::uint32_t kProjectionSpatialAudioAdapterVersionV1 = 1;

enum class ProjectionSpatialAudioStatusV1 : std::uint8_t {
  Ready = 0,
  InvalidProjection,
  InvalidDevice,
  ListenerUnavailable,
  InvalidDisclosedRecord,
  SourceCapacityExceeded,
};

struct ProjectionSpatialAudioReceiptV1 final {
  ProjectionSpatialAudioStatusV1 status =
      ProjectionSpatialAudioStatusV1::InvalidProjection;
  std::uint64_t observation_generation = 0;
  std::uint64_t listener_actor_id = 0;
  std::uint8_t submitted_source_count = 0;
  std::uint8_t actor_source_count = 0;
  std::uint8_t accessibility_cue_source_count = 0;
  std::uint8_t portal_source_count = 0;
  std::uint64_t source_record_writes = 0;

  [[nodiscard]] constexpr bool ready() const noexcept {
    return status == ProjectionSpatialAudioStatusV1::Ready;
  }
};

// `payload` must be the immutable result of acquire_projection_frame_v1 at
// exactly its source_generation. `listener_actor_id` is a presentation choice;
// it is resolved against disclosed actor records and never changes canonical
// actor ownership. On rejection `output` is unchanged. The adapter does no
// heap allocation and the resulting input is valid for SpatialAudioEngineV1's
// scalar CPU path.
[[nodiscard]] ProjectionSpatialAudioStatusV1
build_spatial_audio_input_from_projection_v1(
    const projection::ProjectionPayloadV1& payload,
    std::uint64_t listener_actor_id,
    const spatial::DeviceFormatV1& device,
    spatial::RenderInputV1& output,
    ProjectionSpatialAudioReceiptV1& receipt) noexcept;

}  // namespace latticewake::audio::runtime
