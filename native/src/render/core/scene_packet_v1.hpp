#pragma once

#include "render/scene3d/scene3d_renderer.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace latticewake::render::core {

inline constexpr std::uint32_t kScenePacketSchemaV1 = 1;
inline constexpr std::size_t kMaximumScenePacketRecordsV1 = 1728;

enum class ScenePacketErrorV1 : std::uint8_t {
  None = 0,
  InvalidFrame,
  InvalidCamera,
  InvalidTier,
  CapacityExceeded,
  MissingIdentity,
  DuplicateIdentity,
  AllocationFailed,
};

enum class ScenePrimitiveV1 : std::uint32_t {
  Line = 1,
  Disc = 2,
  Diamond = 3,
  PortalBorder = 4,
};

enum class SceneSemanticV1 : std::uint32_t {
  SurveyedSegment = 1,
  WayfarerActor = 2,
  EchoActor = 3,
  UnclassifiedActor = 4,
  PatternCue = 5,
  TextCue = 6,
  AudioCue = 7,
  GeneralCue = 8,
  PortalThreshold = 9,
};

enum SceneRecordFlagV1 : std::uint32_t {
  SceneRecordVisibleV1 = UINT32_C(1) << 0U,
  SceneRecordHighContrastV1 = UINT32_C(1) << 1U,
  SceneRecordOutlinedV1 = UINT32_C(1) << 2U,
};

// Exactly 64 bytes and directly uploadable.  It contains only derived
// presentation data; no pointer or canonical simulation object can cross this
// boundary.
struct ScenePacketRecordV1 final {
  std::uint64_t stable_id{};
  std::uint64_t descriptor_digest{};
  SceneSemanticV1 semantic{SceneSemanticV1::GeneralCue};
  std::uint32_t accessibility_pattern_id{};
  ScenePrimitiveV1 primitive{ScenePrimitiveV1::Disc};
  std::uint32_t rgba{};
  std::int32_t x0{};
  std::int32_t y0{};
  std::int32_t x1{};
  std::int32_t y1{};
  std::uint32_t depth0{UINT32_MAX};
  std::uint32_t depth1{UINT32_MAX};
  std::uint32_t radius{};
  std::uint32_t flags{};

  friend constexpr bool operator==(const ScenePacketRecordV1&,
                                   const ScenePacketRecordV1&) = default;
};
static_assert(sizeof(ScenePacketRecordV1) == 64);

struct ScenePacketHeaderV1 final {
  std::uint32_t schema_version{kScenePacketSchemaV1};
  std::uint32_t structure_size{sizeof(ScenePacketHeaderV1)};
  std::uint64_t source_generation{};
  std::uint64_t simulation_tick{};
  // Consumer correlation identity copied verbatim. Rendering never interprets
  // this hash as state and cannot use the packet to mutate canonical state.
  std::uint64_t canonical_state_hash{};
  std::uint64_t projection_hash{};
  std::uint64_t packet_hash{};
  std::uint64_t camera_id{};
  std::uint64_t camera_revision{};
  std::uint32_t width{};
  std::uint32_t height{};
  std::uint32_t record_count{};
  std::uint32_t accessibility_mode{};

  friend constexpr bool operator==(const ScenePacketHeaderV1&,
                                   const ScenePacketHeaderV1&) = default;
};

class ScenePacketV1 final {
 public:
  ScenePacketV1() = default;

  [[nodiscard]] const ScenePacketHeaderV1& header() const noexcept;
  [[nodiscard]] std::span<const ScenePacketRecordV1> records() const noexcept;

 private:
  friend struct ScenePacketBuildAccessV1;
  ScenePacketHeaderV1 header_{};
  std::array<ScenePacketRecordV1, kMaximumScenePacketRecordsV1> records_{};
};

struct ScenePacketBuildResultV1 final {
  ScenePacketErrorV1 error{ScenePacketErrorV1::None};
  std::shared_ptr<const ScenePacketV1> packet{};

  [[nodiscard]] bool ok() const noexcept {
    return error == ScenePacketErrorV1::None && packet != nullptr;
  }
};

// Each successful build dynamically allocates one independently owned packet
// and copies all admitted records into it. This is not a steady-state
// allocation-free queue contract.
[[nodiscard]] ScenePacketBuildResultV1 build_scene_packet_v1(
    const scene3d::Scene3dFrameV1& frame, scene3d::ResolutionTier tier,
    const scene3d::Camera3d& camera) noexcept;

}  // namespace latticewake::render::core
