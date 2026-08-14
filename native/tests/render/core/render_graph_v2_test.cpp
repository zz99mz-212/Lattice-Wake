#include "render/core/render_graph_v2.hpp"

#include <array>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <vector>

using namespace latticewake::render::core;

namespace {

void executable_barrier_and_lifetime_plan() {
  const std::array resources{
      GraphResourceV2{0, 4096, 256, true, false, false},
      GraphResourceV2{1, 8192, 256, false, false, true},
      GraphResourceV2{2, 8192, 256, false, true, false},
  };
  const std::array<GraphPassIdV2, 0> none{};
  const std::array upload_uses{
      GraphUseV2{0, StageComputeV2, AccessShaderReadV2,
                 ResourceLayoutV2::ShaderRead},
      GraphUseV2{1, StageComputeV2, AccessShaderWriteV2,
                 ResourceLayoutV2::General},
  };
  const std::array raster_dependencies{GraphPassIdV2{0}};
  const std::array raster_uses{
      GraphUseV2{1, StageComputeV2, AccessShaderReadV2,
                 ResourceLayoutV2::ShaderRead},
      GraphUseV2{2, StageComputeV2, AccessShaderWriteV2,
                 ResourceLayoutV2::General},
  };
  const std::array passes{
      GraphPassV2{0, QueueClassV2::Compute, none, upload_uses},
      GraphPassV2{1, QueueClassV2::Compute, raster_dependencies, raster_uses},
  };
  const auto compiled = compile_render_graph_v2(resources, passes);
  assert(compiled.ok());
  assert((compiled.graph.schedule == std::vector<GraphPassIdV2>{0, 1}));
  assert(compiled.graph.barriers.size() == 1);
  assert(compiled.graph.barriers[0].resource == 1);
  assert(compiled.graph.barriers[0].old_layout == ResourceLayoutV2::General);
  assert(compiled.graph.barriers[0].new_layout ==
         ResourceLayoutV2::ShaderRead);
  assert(!compiled.graph.barriers[0].queue_ownership_transfer);
  assert(compiled.graph.plan_hash != 0);
  assert(compiled.graph.declared_bytes == 20480);
}

void queue_transfer_and_transient_aliasing() {
  const std::array resources{
      GraphResourceV2{0, 4096, 256, false, false, true},
      GraphResourceV2{1, 2048, 128, false, false, true},
  };
  const std::array<GraphPassIdV2, 0> none{};
  const std::array first_uses{GraphUseV2{
      0, StageTransferV2, AccessTransferWriteV2,
      ResourceLayoutV2::TransferDestination}};
  const std::array second_dependencies{GraphPassIdV2{0}};
  const std::array second_uses{GraphUseV2{
      1, StageComputeV2, AccessShaderWriteV2, ResourceLayoutV2::General}};
  const std::array passes{
      GraphPassV2{0, QueueClassV2::Transfer, none, first_uses},
      GraphPassV2{1, QueueClassV2::Compute, second_dependencies, second_uses},
  };
  const auto compiled = compile_render_graph_v2(resources, passes);
  assert(compiled.ok());
  assert(compiled.graph.lifetimes.size() == 2);
  assert(compiled.graph.lifetimes[0].alias_slot ==
         compiled.graph.lifetimes[1].alias_slot);
  assert(compiled.graph.transient_peak_bytes == 4096);
}

void negative_controls() {
  const std::array resources{
      GraphResourceV2{0, 1024, 64, false, false, true}};
  const std::array<GraphPassIdV2, 0> none{};
  const std::array read_before_write{GraphUseV2{
      0, StageComputeV2, AccessShaderReadV2, ResourceLayoutV2::ShaderRead}};
  const std::array passes{
      GraphPassV2{0, QueueClassV2::Compute, none, read_before_write}};
  assert(compile_render_graph_v2(resources, passes).error ==
         GraphErrorV2::ReadBeforeWrite);

  const std::array invalid_alignment{
      GraphResourceV2{0, 1024, 3, false, false, true}};
  assert(compile_render_graph_v2(invalid_alignment, passes).error ==
         GraphErrorV2::InvalidArgument);

  GraphLimitsV2 tiny{};
  tiny.max_device_bytes = 512;
  assert(compile_render_graph_v2(resources, passes, tiny).error ==
         GraphErrorV2::CapacityExceeded);

  const std::array external_output_read_only{
      GraphResourceV2{0, 1024, 64, true, true, false}};
  assert(compile_render_graph_v2(external_output_read_only, passes).error ==
         GraphErrorV2::MissingOutputWrite);

  const std::array invalid_queue_passes{GraphPassV2{
      0, static_cast<QueueClassV2>(255), none, read_before_write}};
  assert(compile_render_graph_v2(resources, invalid_queue_passes).error ==
         GraphErrorV2::NonCanonicalInput);

  const std::array incompatible_present_use{GraphUseV2{
      0, StageComputeV2, AccessShaderWriteV2, ResourceLayoutV2::Present}};
  const std::array incompatible_present_pass{GraphPassV2{
      0, QueueClassV2::Compute, none, incompatible_present_use}};
  assert(compile_render_graph_v2(resources, incompatible_present_pass).error ==
         GraphErrorV2::NonCanonicalInput);

  const std::array invalid_layout_use{GraphUseV2{
      0, StageComputeV2, AccessShaderWriteV2,
      static_cast<ResourceLayoutV2>(255)}};
  const std::array invalid_layout_pass{GraphPassV2{
      0, QueueClassV2::Compute, none, invalid_layout_use}};
  assert(compile_render_graph_v2(resources, invalid_layout_pass).error ==
         GraphErrorV2::NonCanonicalInput);

  const std::array invalid_access_use{GraphUseV2{
      0, StageComputeV2, UINT32_C(1) << 31U, ResourceLayoutV2::General}};
  const std::array invalid_access_pass{GraphPassV2{
      0, QueueClassV2::Compute, none, invalid_access_use}};
  assert(compile_render_graph_v2(resources, invalid_access_pass).error ==
         GraphErrorV2::NonCanonicalInput);
}

}  // namespace

int main() {
  executable_barrier_and_lifetime_plan();
  queue_transfer_and_transient_aliasing();
  negative_controls();
  std::cout << "render graph v2 contracts passed\n";
  return 0;
}
