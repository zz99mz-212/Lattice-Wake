#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace latticewake::render::core {

using GraphResourceIdV2 = std::uint32_t;
using GraphPassIdV2 = std::uint32_t;

enum class GraphErrorV2 : std::uint8_t {
  None = 0,
  InvalidArgument,
  NonCanonicalInput,
  UnknownResource,
  UnknownPass,
  Cycle,
  ReadBeforeWrite,
  MissingOutputWrite,
  CapacityExceeded,
  Overflow,
};

enum class QueueClassV2 : std::uint8_t {
  Graphics = 1,
  Compute = 2,
  Transfer = 3,
};

enum class ResourceLayoutV2 : std::uint8_t {
  Undefined = 0,
  General,
  TransferSource,
  TransferDestination,
  ShaderRead,
  Present,
};

enum PipelineStageBitsV2 : std::uint32_t {
  StageNoneV2 = 0,
  StageHostV2 = UINT32_C(1) << 0U,
  StageTransferV2 = UINT32_C(1) << 1U,
  StageComputeV2 = UINT32_C(1) << 2U,
  StageGraphicsV2 = UINT32_C(1) << 3U,
  StagePresentV2 = UINT32_C(1) << 4U,
};

enum ResourceAccessBitsV2 : std::uint32_t {
  AccessNoneV2 = 0,
  AccessHostWriteV2 = UINT32_C(1) << 0U,
  AccessTransferReadV2 = UINT32_C(1) << 1U,
  AccessTransferWriteV2 = UINT32_C(1) << 2U,
  AccessShaderReadV2 = UINT32_C(1) << 3U,
  AccessShaderWriteV2 = UINT32_C(1) << 4U,
  AccessPresentReadV2 = UINT32_C(1) << 5U,
};

struct GraphResourceV2 final {
  GraphResourceIdV2 id{};
  std::size_t byte_size{};
  std::size_t alignment{1};
  bool external_input{};
  bool external_output{};
  bool transient{};
};

struct GraphUseV2 final {
  GraphResourceIdV2 resource{};
  std::uint32_t stages{};
  std::uint32_t access{};
  ResourceLayoutV2 layout{ResourceLayoutV2::Undefined};
};

struct GraphPassV2 final {
  GraphPassIdV2 id{};
  QueueClassV2 queue{QueueClassV2::Graphics};
  std::span<const GraphPassIdV2> dependencies{};
  std::span<const GraphUseV2> uses{};
};

struct GraphLimitsV2 final {
  std::size_t max_passes{64};
  std::size_t max_resources{128};
  std::size_t max_edges{512};
  std::size_t max_uses{1024};
  std::size_t max_barriers{1024};
  std::size_t max_device_bytes{64U * 1024U * 1024U};
};

struct ResourceLifetimeV2 final {
  GraphResourceIdV2 resource{};
  std::size_t first_schedule_index{};
  std::size_t last_schedule_index{};
  std::uint32_t alias_slot{UINT32_MAX};
};

struct BarrierPlanV2 final {
  GraphResourceIdV2 resource{};
  GraphPassIdV2 before_pass{};
  GraphPassIdV2 after_pass{};
  QueueClassV2 source_queue{QueueClassV2::Graphics};
  QueueClassV2 destination_queue{QueueClassV2::Graphics};
  std::uint32_t source_stages{};
  std::uint32_t destination_stages{};
  std::uint32_t source_access{};
  std::uint32_t destination_access{};
  ResourceLayoutV2 old_layout{ResourceLayoutV2::Undefined};
  ResourceLayoutV2 new_layout{ResourceLayoutV2::Undefined};
  bool queue_ownership_transfer{};
};

struct ExecutableGraphV2 final {
  std::vector<GraphPassIdV2> schedule{};
  std::vector<ResourceLifetimeV2> lifetimes{};
  std::vector<BarrierPlanV2> barriers{};
  std::size_t declared_bytes{};
  std::size_t transient_peak_bytes{};
  std::uint64_t plan_hash{};
};

struct GraphCompileResultV2 final {
  GraphErrorV2 error{GraphErrorV2::None};
  ExecutableGraphV2 graph{};
  [[nodiscard]] bool ok() const noexcept { return error == GraphErrorV2::None; }
};

[[nodiscard]] GraphCompileResultV2 compile_render_graph_v2(
    std::span<const GraphResourceV2> resources,
    std::span<const GraphPassV2> passes,
    const GraphLimitsV2& limits = {});

}  // namespace latticewake::render::core
