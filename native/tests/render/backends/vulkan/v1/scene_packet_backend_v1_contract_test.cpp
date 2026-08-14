#include "render/backends/vulkan/v1/scene_packet_backend_v1.hpp"

#include <array>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

using namespace latticewake;
using namespace latticewake::render;
namespace backend = latticewake::render::backends::vulkan::v1;

namespace {

std::vector<std::uint32_t> read_spirv(const char *path) {
  std::ifstream input(path, std::ios::binary);
  assert(input.is_open());
  const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(input),
                                        std::istreambuf_iterator<char>()};
  assert(!input.bad());
  assert(!bytes.empty() && bytes.size() % sizeof(std::uint32_t) == 0);
  std::vector<std::uint32_t> words(bytes.size() / sizeof(std::uint32_t));
  std::memcpy(words.data(), bytes.data(), bytes.size());
  return words;
}

backend::ShaderIdentityContractV1 read_identity_manifest(const char *path) {
  std::ifstream input(path);
  assert(input.is_open());
  backend::ShaderIdentityContractV1 result{};
  std::size_t fields{};
  std::string line{};
  while (std::getline(input, line)) {
    const std::size_t separator = line.find('=');
    assert(separator != std::string::npos);
    const std::string key = line.substr(0, separator);
    const std::string value = line.substr(separator + 1U);
    if (key == "schema_version")
      result.schema_version = static_cast<std::uint32_t>(std::stoul(value));
    else if (key == "source_sha256")
      result.source_sha256 = value;
    else if (key == "spirv_sha256")
      result.spirv_sha256 = value;
    else if (key == "compiler_id")
      result.compiler_id = value;
    else if (key == "validator_id")
      result.validator_id = value;
    else if (key == "target_env")
      result.target_env = value;
    else if (key == "entry_point")
      result.entry_point = value;
    else if (key == "workgroup_x")
      result.workgroup_x = static_cast<std::uint32_t>(std::stoul(value));
    else if (key == "workgroup_y")
      result.workgroup_y = static_cast<std::uint32_t>(std::stoul(value));
    else if (key == "workgroup_z")
      result.workgroup_z = static_cast<std::uint32_t>(std::stoul(value));
    else
      assert(false);
    ++fields;
  }
  assert(!input.bad() && fields == 10);
  return result;
}

projection::ProjectedPointV1 point(std::int64_t x, std::int64_t y,
                                   std::int64_t z) {
  projection::ProjectedPointV1 result{};
  result.visible[0].whole = x;
  result.visible[1].whole = y;
  result.visible[2].whole = z;
  return result;
}

projection::ProjectedPointV1 overflow_disc_point() {
  projection::ProjectedPointV1 result = point(-11'708, 32, 0);
  // -11708 + 0.25 projects to x=-65536 exactly at 640x360 with the
  // default camera. Pixel x=0 therefore has delta=65536: the old shader's
  // signed 32-bit square wrapped to zero and falsely covered the pixel.
  result.visible[0].fraction_units = UINT64_C(1) << 62U;
  result.visible[0].fraction_sign = 1;
  return result;
}

scene3d::Scene3dFrameV1 make_frame() {
  scene3d::Scene3dFrameV1 value{};
  value.source_generation = 3;
  value.simulation_tick = 5;
  value.canonical_state_hash = 7;
  value.projection_hash = 11;
  value.selected_frame.camera_id = 13;
  value.selected_frame.camera_revision = 17;
  value.segment_count = 1;
  value.segments[0].segment_id = 101;
  value.segments[0].endpoint_a = point(-8, -4, 0);
  value.segments[0].endpoint_b = point(8, 4, 2);
  value.actor_count = 2;
  value.actors[0].actor_id = 201;
  value.actors[0].actor_type_id = 1;
  value.actors[0].position = point(0, 0, 1);
  value.actors[1].actor_id = 202;
  value.actors[1].actor_type_id = 2;
  value.actors[1].position = point(3, 2, 1);
  value.cue_count = 1;
  value.cues[0].cue_id = 301;
  value.cues[0].cue_type_id = 3;
  value.cues[0].position = point(-3, 2, 1);
  value.portal_preview_count = 1;
  value.portal_previews[0].preview_id = 401;
  value.portal_previews[0].risk_basis_points = 6000;
  value.portal_previews[0].source = point(4, -2, 1);
  return value;
}

core::ExecutableGraphV2 make_graph() {
  const std::array resources{
      core::GraphResourceV2{0, 4096, 256, true, false, false},
      core::GraphResourceV2{1, 8192, 256, false, false, true},
      core::GraphResourceV2{2, 8192, 256, false, true, false},
  };
  const std::array<core::GraphPassIdV2, 0> none{};
  const std::array first_uses{
      core::GraphUseV2{0, core::StageComputeV2, core::AccessShaderReadV2,
                       core::ResourceLayoutV2::ShaderRead},
      core::GraphUseV2{1, core::StageComputeV2, core::AccessShaderWriteV2,
                       core::ResourceLayoutV2::General},
  };
  const std::array dependencies{core::GraphPassIdV2{0}};
  const std::array second_uses{
      core::GraphUseV2{1, core::StageComputeV2, core::AccessShaderReadV2,
                       core::ResourceLayoutV2::ShaderRead},
      core::GraphUseV2{2, core::StageComputeV2, core::AccessShaderWriteV2,
                       core::ResourceLayoutV2::General},
  };
  const std::array passes{
      core::GraphPassV2{0, core::QueueClassV2::Compute, none, first_uses},
      core::GraphPassV2{1, core::QueueClassV2::Compute, dependencies,
                        second_uses},
  };
  const auto compiled = core::compile_render_graph_v2(resources, passes);
  assert(compiled.ok());
  return compiled.graph;
}

void large_disc_arithmetic_is_exact() {
  scene3d::Scene3dFrameV1 source{};
  source.source_generation = 3;
  source.simulation_tick = 5;
  source.canonical_state_hash = 7;
  source.projection_hash = 11;
  source.selected_frame.camera_id = 13;
  source.selected_frame.camera_revision = 17;
  source.actor_count = 1;
  source.actors[0].actor_id = 901;
  source.actors[0].actor_type_id = 1;
  source.actors[0].position = overflow_disc_point();
  const auto built = core::build_scene_packet_v1(
      source, scene3d::ResolutionTier::Performance, scene3d::Camera3d{});
  assert(built.ok());
  assert(built.packet->records().size() == 1);
  const core::ScenePacketRecordV1 projected = built.packet->records()[0];
  assert(projected.primitive == core::ScenePrimitiveV1::Disc);
  assert(projected.x0 == -65'536 && projected.y0 == 0);
  assert(!backend::procedural_record_covers_pixel_v1(projected, 0, 0));

  core::ScenePacketRecordV1 boundary = projected;
  boundary.radius = 4096;
  boundary.x0 = -4096;
  assert(backend::procedural_record_covers_pixel_v1(boundary, 0, 0));
  boundary.x0 = -4097;
  assert(!backend::procedural_record_covers_pixel_v1(boundary, 0, 0));
  boundary.x0 = -46'340;
  assert(!backend::procedural_record_covers_pixel_v1(boundary, 0, 0));
  boundary.x0 = -46'341;
  assert(!backend::procedural_record_covers_pixel_v1(boundary, 0, 0));
  boundary.x0 = -65'536;
  assert(!backend::procedural_record_covers_pixel_v1(boundary, 0, 0));
}

void immutable_contract_hashes_are_revalidated() {
  const auto built = core::build_scene_packet_v1(
      make_frame(), scene3d::ResolutionTier::Performance, scene3d::Camera3d{});
  assert(built.ok());
  const core::ExecutableGraphV2 graph = make_graph();
  const backend::WorkloadValidationV1 valid =
      backend::validate_workload_v1(*built.packet, graph);
  assert(valid.ok());
  assert(valid.recomputed_packet_hash == built.packet->header().packet_hash);
  assert(valid.recomputed_graph_hash == graph.plan_hash);

  core::ExecutableGraphV2 stale_hash = graph;
  ++stale_hash.plan_hash;
  assert(backend::validate_workload_v1(*built.packet, stale_hash).error ==
         backend::BackendErrorV1::InvalidGraph);

  core::ExecutableGraphV2 duplicate_pass = graph;
  duplicate_pass.schedule[1] = duplicate_pass.schedule[0];
  assert(backend::validate_workload_v1(*built.packet, duplicate_pass).error ==
         backend::BackendErrorV1::InvalidGraph);

  core::ExecutableGraphV2 excessive_lifetime = graph;
  excessive_lifetime.lifetimes[0].last_schedule_index =
      excessive_lifetime.schedule.size();
  assert(
      backend::validate_workload_v1(*built.packet, excessive_lifetime).error ==
      backend::BackendErrorV1::InvalidGraph);
}

void invalid_shader_fails_before_loader_or_resources() {
  const auto built = core::build_scene_packet_v1(
      make_frame(), scene3d::ResolutionTier::Performance, scene3d::Camera3d{});
  assert(built.ok());
  const std::array invalid_shader{std::uint32_t{0}};
  auto created = backend::create_scene_packet_backend_v1(
      invalid_shader, backend::expected_shader_identity_contract_v1(),
      *built.packet, make_graph());
  assert(!created.ok());
  assert(created.error == backend::BackendErrorV1::InvalidShader);
  assert(created.backend != nullptr);
  assert(!created.backend->ready());
  assert(created.backend->receipt().runtime.loader_attempts == 0);
  assert(created.backend->receipt().runtime.instances_created == 0);
  assert(created.backend->receipt().runtime.devices_created == 0);
  assert(created.backend->receipt().runtime.live_allocations == 0);
}

void invalid_configuration_is_fail_closed() {
  const auto built = core::build_scene_packet_v1(
      make_frame(), scene3d::ResolutionTier::Performance, scene3d::Camera3d{});
  assert(built.ok());
  const std::array shader_header{std::uint32_t{0x07230203U}, 0U, 0U, 0U, 0U};
  backend::BackendConfigV1 config{};
  config.budget.device_fraction_numerator = 2;
  config.budget.device_fraction_denominator = 1;
  auto created = backend::create_scene_packet_backend_v1(
      shader_header, backend::expected_shader_identity_contract_v1(),
      *built.packet, make_graph(), config);
  assert(created.error == backend::BackendErrorV1::InvalidConfiguration);
  assert(created.backend->receipt().runtime.loader_attempts == 0);
}

void shader_identity_is_cryptographic_and_fail_closed(
    std::span<const std::uint32_t> shader) {
  const backend::ShaderIdentityContractV1 official =
      backend::expected_shader_identity_contract_v1();
  assert(backend::validate_shader_identity_v1(shader, official) ==
         backend::BackendErrorV1::None);

  auto wrong = official;
  wrong.schema_version = 2;
  assert(backend::validate_shader_identity_v1(shader, wrong) ==
         backend::BackendErrorV1::ShaderProvenanceMismatch);
  wrong = official;
  wrong.source_sha256[0] = wrong.source_sha256[0] == '0' ? '1' : '0';
  assert(backend::validate_shader_identity_v1(shader, wrong) ==
         backend::BackendErrorV1::ShaderProvenanceMismatch);
  wrong = official;
  wrong.spirv_sha256[0] = wrong.spirv_sha256[0] == '0' ? '1' : '0';
  assert(backend::validate_shader_identity_v1(shader, wrong) ==
         backend::BackendErrorV1::ShaderProvenanceMismatch);
  wrong = official;
  wrong.compiler_id = "shaderc v2023.7";
  assert(backend::validate_shader_identity_v1(shader, wrong) ==
         backend::BackendErrorV1::ShaderProvenanceMismatch);
  wrong = official;
  wrong.validator_id = "SPIRV-Tools v2025.1";
  assert(backend::validate_shader_identity_v1(shader, wrong) ==
         backend::BackendErrorV1::ShaderProvenanceMismatch);
  wrong = official;
  wrong.target_env = "vulkan1.2";
  assert(backend::validate_shader_identity_v1(shader, wrong) ==
         backend::BackendErrorV1::ShaderProvenanceMismatch);
  wrong = official;
  wrong.entry_point = "not_main";
  assert(backend::validate_shader_identity_v1(shader, wrong) ==
         backend::BackendErrorV1::ShaderProvenanceMismatch);
  wrong = official;
  wrong.workgroup_x = 16;
  assert(backend::validate_shader_identity_v1(shader, wrong) ==
         backend::BackendErrorV1::ShaderProvenanceMismatch);

  std::vector<std::uint32_t> altered(shader.begin(), shader.end());
  altered.back() ^= 1U;
  assert(backend::validate_shader_identity_v1(altered, official) ==
         backend::BackendErrorV1::ShaderIdentityMismatch);
}

} // namespace

int main(int argc, char **argv) {
  assert(argc == 3);
  const auto shader = read_spirv(argv[1]);
  assert(read_identity_manifest(argv[2]) ==
         backend::expected_shader_identity_contract_v1());
  shader_identity_is_cryptographic_and_fail_closed(shader);
  large_disc_arithmetic_is_exact();
  immutable_contract_hashes_are_revalidated();
  invalid_shader_fails_before_loader_or_resources();
  invalid_configuration_is_fail_closed();
  std::cout << "ScenePacket Vulkan v1 host contracts passed\n";
  return 0;
}
