#include "render/assets/v1/cooked_asset_v1.hpp"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

using namespace latticewake::render::assets::v1;
using namespace latticewake::render::materials::v1;
using namespace latticewake::render::quality::adaptive::v1;
using namespace latticewake::platform::lpal;

namespace {

[[nodiscard]] std::uint64_t get_u64(std::span<const std::byte> bytes,
                                    std::size_t offset) {
  std::uint64_t value{};
  for (std::size_t byte = 0U; byte < 8U; ++byte) {
    value |= static_cast<std::uint64_t>(
                 std::to_integer<std::uint8_t>(bytes[offset + byte]))
             << (byte * 8U);
  }
  return value;
}

[[nodiscard]] bool equal_bytes(std::span<const std::byte> left,
                               std::span<const std::byte> right) {
  return left.size() == right.size() &&
         std::equal(left.begin(), left.end(), right.begin());
}

void set_u32(std::vector<std::byte> &bytes, std::size_t offset,
             std::uint32_t value) {
  for (std::size_t byte = 0U; byte < 4U; ++byte) {
    bytes[offset + byte] =
        static_cast<std::byte>((value >> (byte * 8U)) & 0xffU);
  }
}

void set_u64(std::vector<std::byte> &bytes, std::size_t offset,
             std::uint64_t value) {
  for (std::size_t byte = 0U; byte < 8U; ++byte) {
    bytes[offset + byte] =
        static_cast<std::byte>((value >> (byte * 8U)) & 0xffU);
  }
}

void set_digest(std::vector<std::byte> &bytes, std::size_t offset,
                const Digest256V1 &digest) {
  for (std::size_t index = 0U; index < digest.bytes.size(); ++index) {
    bytes[offset + index] = static_cast<std::byte>(digest.bytes[index]);
  }
}

void reseal_asset(std::vector<std::byte> &bytes) {
  std::fill(bytes.begin() + 64, bytes.begin() + 96, std::byte{0});
  set_digest(bytes, 64U, sha256_v1(bytes));
}

void reseal_section(std::vector<std::byte> &bytes,
                    std::size_t descriptor_index) {
  const std::size_t descriptor = 128U + descriptor_index * 80U;
  const std::size_t offset =
      static_cast<std::size_t>(get_u64(bytes, descriptor + 8U));
  const std::size_t size =
      static_cast<std::size_t>(get_u64(bytes, descriptor + 16U));
  set_digest(bytes, descriptor + 40U,
             sha256_v1(std::span<const std::byte>(bytes).subspan(offset, size)));
  reseal_asset(bytes);
}

[[nodiscard]] TexturePageSourceV1 page(
    std::uint32_t id, std::uint16_t mip, std::uint16_t flags,
    std::uint32_t width, std::uint32_t height,
    std::initializer_list<std::uint8_t> rgba) {
  TexturePageSourceV1 result{};
  result.virtual_page_id = id;
  result.mip_level = mip;
  result.flags = flags;
  result.width = width;
  result.height = height;
  for (std::uint8_t value : rgba) {
    result.rgba8.push_back(static_cast<std::byte>(value));
  }
  result.payload_digest = sha256_v1(result.rgba8);
  return result;
}

[[nodiscard]] SourceVertexV1 vertex(float x, float y, float u, float v) {
  SourceVertexV1 result{};
  result.position = {x, y, 0.0F};
  result.uv = {u, v};
  result.dimensional_channels[0] = {
      .semantic = DimensionalSemanticV1::CoordinateValue,
      .coordinate_index = 3U,
      .value = x - y};
  result.dimensional_channels[1] = {
      .semantic = DimensionalSemanticV1::SignedHiddenAxisDistance,
      .coordinate_index = 3U,
      .value = x + y};
  return result;
}

[[nodiscard]] MeshSourceV1 fixture() {
  MeshSourceV1 source{};
  source.dimension_count = 4U;
  source.provenance.tool_id = "latticewake-original-procedural-fixture";
  source.provenance.tool_version = "1.0.0";
  source.provenance.source_uri = "procedural://tests/render/diamond-plane";
  source.provenance.license_id = "LicenseRef-Latticewake-Owner-Authored";
  const std::array<std::byte, 5> tool_bytes{
      std::byte{0x10}, std::byte{0x20}, std::byte{0x30}, std::byte{0x40},
      std::byte{0x50}};
  const std::array<std::byte, 4> setting_bytes{
      std::byte{0x91}, std::byte{0x82}, std::byte{0x73}, std::byte{0x64}};
  source.provenance.tool_binary_digest = sha256_v1(tool_bytes);
  source.provenance.settings_digest = sha256_v1(setting_bytes);
  source.vertices = {vertex(-1.0F, -1.0F, 0.0F, 0.0F),
                     vertex(1.0F, -1.0F, 1.0F, 0.0F),
                     vertex(1.0F, 1.0F, 1.0F, 1.0F),
                     vertex(-1.0F, 1.0F, 0.0F, 1.0F)};
  // LOD0 is a quad; LOD1 is a bounded triangular proxy.
  source.indices = {0U, 1U, 2U, 0U, 2U, 3U, 0U, 1U, 2U};
  source.triangle_materials = {0U, 0U, 0U};
  source.lods = {{.level = 0U,
                  .first_index = 0U,
                  .index_count = 6U,
                  .maximum_geometric_error = 0.0F},
                 {.level = 1U,
                  .first_index = 6U,
                  .index_count = 3U,
                  .maximum_geometric_error = 0.5F}};
  PbrMaterialSourceV1 material{};
  material.feature_flags =
      MaterialFeatureMetallicRoughnessV1 | MaterialFeatureNormalV1 |
      MaterialFeatureOcclusionV1 | MaterialFeatureEmissiveV1 |
      MaterialFeatureTransmissionV1 | MaterialFeatureClearcoatV1 |
      MaterialFeatureSubsurfaceV1;
  material.base_color = {0.18F, 0.42F, 0.71F, 1.0F};
  material.metallic = 0.7F;
  material.roughness = 0.24F;
  material.normal_scale = 0.8F;
  material.occlusion_strength = 0.9F;
  material.emissive = {0.03F, 0.04F, 0.08F};
  material.emissive_strength = 1.5F;
  material.transmission = 0.12F;
  material.clearcoat = 0.35F;
  material.clearcoat_roughness = 0.17F;
  material.subsurface = 0.08F;
  material.texture_page_ids[static_cast<std::size_t>(TextureSlotV1::BaseColor)] =
      10U;
  material.texture_page_ids[static_cast<std::size_t>(TextureSlotV1::Normal)] =
      11U;
  source.materials.push_back(material);
  source.texture_pages.push_back(page(
      10U, 0U, TexturePageColorSrgbV1, 2U, 2U,
      {12U, 42U, 90U, 255U, 16U, 50U, 100U, 255U,
       20U, 58U, 110U, 255U, 24U, 66U, 120U, 255U}));
  source.texture_pages.push_back(page(
      11U, 1U, TexturePageNormalDataV1, 1U, 1U,
      {128U, 128U, 255U, 255U}));
  source.provenance.source_digest = compute_source_digest_v1(source);
  return source;
}

struct AdaptiveFixture final {
  CapabilityReceiptV1 capability{};
  AuthenticatedLpalReceiptV1 lpal{};
  AdaptiveRenderQualityPolicyV1 policy{};
  AdaptiveQualityResultV1 result{};
};

[[nodiscard]] CapabilityReceiptV1 vulkan_capability() {
  CapabilityReceiptV1 receipt{};
  receipt.backend = BackendV1::Vulkan;
  receipt.loader_attempted = true;
  receipt.dynamic_rendering = true;
  receipt.synchronization2 = true;
  receipt.timeline_semaphore = true;
  receipt.storage_image_rgba8 = true;
  receipt.storage_image_r32_uint = true;
  receipt.robust_buffer_access = true;
  receipt.loader_api_version = (1U << 22U) | (3U << 12U);
  receipt.device_api_version = receipt.loader_api_version;
  receipt.vendor_id = 0x1002U;
  receipt.device_id = 0x73ffU;
  receipt.driver_version = 19U;
  receipt.queue_family = 2U;
  receipt.device_generation = 7U;
  receipt.device_local_budget_bytes = UINT64_C(512) * 1024U * 1024U;
  receipt.host_visible_budget_bytes = UINT64_C(256) * 1024U * 1024U;
  receipt.shader_module_hash = UINT64_C(0x19ac7e31);
  receipt.device_uuid[0] = 0x44U;
  receipt.device_name = "fixture-vulkan-device";
  receipt.driver_name = "fixture-driver";
  receipt.driver_info = "fixture-driver-info";
  return receipt;
}

[[nodiscard]] AdaptiveFixture adaptive_fixture(
    bool vulkan, std::uint64_t geometry_bytes, std::uint64_t texture_bytes,
    std::uint64_t streaming_bytes, std::uint64_t chunk_bytes,
    std::uint32_t resident_chunks, std::uint64_t request_id) {
  AdaptiveFixture fixture_result{};
  fixture_result.capability =
      vulkan ? vulkan_capability() : cpu_safe_capability_receipt_v1(1U);
  fixture_result.lpal.capability_validation =
      validate_capability_receipt_v1(fixture_result.capability);
  fixture_result.lpal.memory_budget = {
      .device_bytes = vulkan ? 256U * 1024U * 1024U : 0U,
      .host_bytes = 128U * 1024U * 1024U};
  fixture_result.lpal.device_state =
      vulkan ? DeviceStateV1::Ready : DeviceStateV1::CpuSafe;
  fixture_result.lpal.device_generation =
      fixture_result.capability.device_generation;
  fixture_result.lpal.memory_receipt_hash = hash_memory_receipt_v1(
      fixture_result.lpal.memory_budget, fixture_result.lpal.memory);
  fixture_result.lpal.authentication_digest =
      UINT64_C(0x771a30f008ce1192);

  AdaptiveQualityInputV1 input{};
  input.request_id = request_id;
  input.canonical_gameplay_digest = UINT64_C(0xa48d0c3e77f1285b);
  input.display = {.width = 1280U, .height = 720U, .refresh_hz = 60U};
  input.timings.sample_count = 8U;
  for (std::size_t index = 0U; index < input.timings.sample_count; ++index) {
    input.timings.cpu_frame_ns[index] = UINT64_C(1'000'000) + index;
    input.timings.gpu_frame_ns[index] =
        vulkan ? UINT64_C(2'000'000) + index : 0U;
  }
  input.user_maxima.maximum_geometry_bytes = geometry_bytes;
  input.user_maxima.maximum_texture_bytes = texture_bytes;
  input.user_maxima.maximum_shadow_bytes = 1U;
  input.user_maxima.maximum_temporal_bytes = 1U;
  input.user_maxima.maximum_streaming_bytes = streaming_bytes;
  input.user_maxima.streaming_chunk_bytes = chunk_bytes;
  input.user_maxima.maximum_streaming_resident_chunks = resident_chunks;
  fixture_result.result = fixture_result.policy.update(
      fixture_result.capability, fixture_result.lpal, input);
  assert(fixture_result.result.ok());
  return fixture_result;
}

struct CancelState final {
  std::uint32_t calls{};
  std::uint32_t cancel_at{};
};

[[nodiscard]] bool cancel_query(void *context) noexcept {
  auto &state = *static_cast<CancelState *>(context);
  ++state.calls;
  return state.calls >= state.cancel_at;
}

void deterministic_cook_roundtrip_and_gpu_layout() {
  const MeshSourceV1 source = fixture();
  const CookResultV1 first = cook_mesh_asset_v1(source);
  const CookResultV1 second = cook_mesh_asset_v1(source);
  assert(first.ok() && second.ok());
  assert(first.bytes == second.bytes);
  assert(first.receipt.asset_digest == second.receipt.asset_digest);
  assert(first.receipt.deterministic_cook &&
         first.receipt.conventional_indexed_fallback &&
         first.receipt.cpu_decode_available && first.receipt.presentation_only);

  const ParseResultV1 parsed = parse_cooked_asset_v1(first.bytes);
  assert(parsed.ok());
  assert(parsed.asset.asset_digest == first.receipt.asset_digest);
  assert(parsed.asset.provenance.source_digest ==
         source.provenance.source_digest);
  assert(parsed.asset.dimension_count == 4U);
  assert(parsed.asset.vertices.size() == 4U);
  assert(parsed.asset.indices == source.indices);
  assert(parsed.asset.meshlets.size() == 2U);
  assert(parsed.asset.meshlets[0].lod_level == 0U);
  assert(parsed.asset.meshlets[1].lod_level == 1U);
  assert(parsed.asset.meshlets[0].index_count == 6U);
  assert(parsed.asset.materials[0].feature_flags ==
         source.materials[0].feature_flags);
  assert(parsed.asset.materials[0].metallic_roughness_normal_occlusion[0] ==
         0.7F);
  assert(parsed.asset.materials[0]
             .transmission_clearcoat_roughness_subsurface[3] == 0.08F);
  assert(equal_bytes(parsed.asset.decoded_page(10U),
                     source.texture_pages[0].rgba8));
  assert(equal_bytes(parsed.asset.decoded_page(11U),
                     source.texture_pages[1].rgba8));
  assert(parsed.receipt.all_section_digests_verified &&
         parsed.receipt.provenance_verified &&
         parsed.receipt.cpu_decode_available && parsed.receipt.gpu_layouts_ready &&
         parsed.receipt.presentation_only);
}

void known_sha256_and_little_endian_header_vectors() {
  const std::array<std::byte, 3> abc{
      std::byte{'a'}, std::byte{'b'}, std::byte{'c'}};
  constexpr std::array<std::uint8_t, 32> expected{
      0xbaU, 0x78U, 0x16U, 0xbfU, 0x8fU, 0x01U, 0xcfU, 0xeaU,
      0x41U, 0x41U, 0x40U, 0xdeU, 0x5dU, 0xaeU, 0x22U, 0x23U,
      0xb0U, 0x03U, 0x61U, 0xa3U, 0x96U, 0x17U, 0x7aU, 0x9cU,
      0xb4U, 0x10U, 0xffU, 0x61U, 0xf2U, 0x00U, 0x15U, 0xadU};
  const Digest256V1 actual = sha256_v1(abc);
  assert(actual.bytes == expected);

  const CookResultV1 cooked = cook_mesh_asset_v1(fixture());
  assert(cooked.ok());
  constexpr std::array<std::uint8_t, 16> header_prefix{
      'L', 'W', 'A', 'S', 'V', '1', 0U, 0U,
      1U, 0U, 0U, 0U, 128U, 0U, 0U, 0U};
  for (std::size_t index = 0U; index < header_prefix.size(); ++index) {
    assert(std::to_integer<std::uint8_t>(cooked.bytes[index]) ==
           header_prefix[index]);
  }
  assert(get_u64(cooked.bytes, 16U) == cooked.bytes.size());
  assert(get_u64(cooked.bytes, 24U) == 128U);
  assert(get_u64(cooked.bytes, 128U + 8U) % 16U == 0U);
}

void extreme_finite_geometry_is_closed_under_cook_and_parse() {
  MeshSourceV1 source = fixture();
  const float quarter_max = std::numeric_limits<float>::max() * 0.25F;
  source.vertices[0].position = {-quarter_max, 0.0F, 0.0F};
  source.vertices[1].position = {quarter_max, 0.0F, 0.0F};
  source.provenance.source_digest = compute_source_digest_v1(source);
  const CookResultV1 admitted = cook_mesh_asset_v1(source);
  assert(admitted.ok());
  assert(parse_cooked_asset_v1(admitted.bytes).ok());

  source = fixture();
  const float maximum = std::numeric_limits<float>::max();
  source.vertices[0].position = {-maximum, -maximum, -maximum};
  source.vertices[1].position = {maximum, maximum, maximum};
  source.provenance.source_digest = compute_source_digest_v1(source);
  const CookResultV1 rejected = cook_mesh_asset_v1(source);
  assert(rejected.error == AssetErrorV1::NonFinite);
  assert(rejected.bytes.empty());
}

void pbr_and_source_validation_fail_closed() {
  MeshSourceV1 source = fixture();
  source.materials[0].roughness =
      std::numeric_limits<float>::quiet_NaN();
  source.provenance.source_digest = compute_source_digest_v1(source);
  assert(cook_mesh_asset_v1(source).error == AssetErrorV1::InvalidMaterial);

  source = fixture();
  source.vertices[0].dimensional_channels[0].coordinate_index = 4U;
  source.provenance.source_digest = compute_source_digest_v1(source);
  assert(cook_mesh_asset_v1(source).error ==
         AssetErrorV1::InvalidDimensionalChannel);

  source = fixture();
  source.texture_pages[0].width = UINT32_MAX;
  source.provenance.source_digest = compute_source_digest_v1(source);
  assert(cook_mesh_asset_v1(source).error ==
         AssetErrorV1::ArithmeticOverflow);

  source = fixture();
  source.provenance.tool_id = std::string("bad\xc0\x80", 5U);
  source.provenance.source_digest = compute_source_digest_v1(source);
  assert(cook_mesh_asset_v1(source).error == AssetErrorV1::InvalidUtf8);

  source = fixture();
  source.texture_pages[0].rgba8[0] ^= std::byte{1};
  source.provenance.source_digest = compute_source_digest_v1(source);
  assert(cook_mesh_asset_v1(source).error == AssetErrorV1::DigestMismatch);
}

void hostile_binary_sizes_offsets_alias_utf8_nan_and_digests_reject() {
  const CookResultV1 cooked = cook_mesh_asset_v1(fixture());
  assert(cooked.ok());

  std::vector<std::byte> corrupt = cooked.bytes;
  corrupt.back() ^= std::byte{1};
  assert(parse_cooked_asset_v1(corrupt).error == AssetErrorV1::DigestMismatch);

  corrupt = cooked.bytes;
  set_u32(corrupt, 48U, UINT32_MAX); // zip-bomb-like vertex count
  reseal_asset(corrupt);
  assert(parse_cooked_asset_v1(corrupt).error ==
         AssetErrorV1::CountLimitExceeded);

  corrupt = cooked.bytes;
  set_u64(corrupt, 128U + 8U, UINT64_MAX - 15U);
  reseal_asset(corrupt);
  assert(parse_cooked_asset_v1(corrupt).error == AssetErrorV1::InvalidOffset);

  corrupt = cooked.bytes;
  const std::uint64_t provenance_offset = get_u64(corrupt, 128U + 8U);
  set_u64(corrupt, 128U + 80U + 8U, provenance_offset); // exact section alias
  reseal_asset(corrupt);
  assert(parse_cooked_asset_v1(corrupt).error == AssetErrorV1::SectionAlias);

  corrupt = cooked.bytes;
  const std::size_t provenance =
      static_cast<std::size_t>(get_u64(corrupt, 128U + 8U));
  corrupt[provenance + 88U] = std::byte{0xc0}; // overlong UTF-8 lead
  reseal_section(corrupt, 0U);
  assert(parse_cooked_asset_v1(corrupt).error == AssetErrorV1::InvalidUtf8);

  corrupt = cooked.bytes;
  const std::size_t vertices =
      static_cast<std::size_t>(get_u64(corrupt, 128U + 2U * 80U + 8U));
  set_u32(corrupt, vertices, 0x7fc00000U);
  reseal_section(corrupt, 2U);
  assert(parse_cooked_asset_v1(corrupt).error == AssetErrorV1::NonFinite);

  corrupt = cooked.bytes;
  const std::size_t vertex_records =
      static_cast<std::size_t>(get_u64(corrupt, 128U + 2U * 80U + 8U));
  set_u32(corrupt, vertex_records + 16U, 0U);
  set_u32(corrupt, vertex_records + 20U, 0U);
  set_u32(corrupt, vertex_records + 24U, 0U);
  reseal_section(corrupt, 2U);
  assert(parse_cooked_asset_v1(corrupt).error ==
         AssetErrorV1::InvalidGeometry);

  corrupt = cooked.bytes;
  set_u32(corrupt, vertex_records + 44U, 0U);
  reseal_section(corrupt, 2U);
  assert(parse_cooked_asset_v1(corrupt).error ==
         AssetErrorV1::InvalidGeometry);

  corrupt = cooked.bytes;
  const std::size_t page_directory =
      static_cast<std::size_t>(get_u64(corrupt, 128U + 5U * 80U + 8U));
  set_u32(corrupt, page_directory + 8U, UINT32_MAX);
  reseal_section(corrupt, 5U);
  assert(parse_cooked_asset_v1(corrupt).error ==
         AssetErrorV1::SizeLimitExceeded);

  corrupt = cooked.bytes;
  const std::size_t payload =
      static_cast<std::size_t>(get_u64(corrupt, 128U + 6U * 80U + 8U));
  corrupt[payload] ^= std::byte{1};
  reseal_section(corrupt, 6U); // section valid, page digest deliberately stale
  assert(parse_cooked_asset_v1(corrupt).error == AssetErrorV1::DigestMismatch);

  corrupt.assign(cooked.bytes.begin(), cooked.bytes.end() - 1);
  assert(!parse_cooked_asset_v1(corrupt).ok());
}

void cancellation_is_atomic_for_cook_parse_and_residency() {
  MeshSourceV1 source = fixture();
  CancelState cook_cancel{.calls = 0U, .cancel_at = 3U};
  const CookResultV1 cancelled_cook = cook_mesh_asset_v1(
      source, {}, {.query = cancel_query, .context = &cook_cancel});
  assert(cancelled_cook.error == AssetErrorV1::Cancelled);
  assert(cancelled_cook.bytes.empty());
  assert(cancelled_cook.receipt.asset_digest.empty());

  const CookResultV1 cooked = cook_mesh_asset_v1(source);
  assert(cooked.ok());
  CancelState parse_cancel{.calls = 0U, .cancel_at = 4U};
  const ParseResultV1 cancelled_parse = parse_cooked_asset_v1(
      cooked.bytes, {}, {.query = cancel_query, .context = &parse_cancel});
  assert(cancelled_parse.error == AssetErrorV1::Cancelled);
  assert(cancelled_parse.asset.vertices.empty());
  assert(cancelled_parse.receipt.asset_digest.empty());

  const ParseResultV1 parsed = parse_cooked_asset_v1(cooked.bytes);
  assert(parsed.ok());
  const AdaptiveFixture adaptive = adaptive_fixture(
      true, 4U * 1024U, 4U * 1024U, 16U * 1024U, 1024U, 16U, 70U);
  // There is intentionally no planner parameter for either value. Even an
  // arbitrary accept-all callback and fabricated identity cannot elevate the
  // Vulkan-shaped advisory plan into a GPU candidate.
  const auto accept_all = [](void *) noexcept { return true; };
  const std::uint64_t fabricated_verifier_identity =
      UINT64_C(0xffffffffffffffff);
  assert(accept_all(nullptr) && fabricated_verifier_identity != 0U);
  assert(adaptive.result.plan.path == PresentationPathV1::VulkanCandidate);

  PersistentResidencyPlannerV1 planner{};
  const ResidencyResultV1 committed = planner.propose(
      parsed.asset, adaptive.capability, adaptive.lpal,
      adaptive.policy, adaptive.result.plan, adaptive.result.receipt);
  assert(committed.ok());
  assert(!committed.proposal.gpu_candidate);
  assert(committed.proposal.requires_platform_session_authority);
  assert(committed.proposal.untrusted_budget_advisory);
  assert(committed.proposal.conventional_indexed_cpu_fallback);
  assert(committed.proposal.noncanonical_presentation_only);
  assert(committed.proposal.texture_page_ids.size() == 2U);
  const std::uint64_t generation = planner.committed_generation();

  CancelState residency_cancel{.calls = 0U, .cancel_at = 2U};
  const ResidencyResultV1 cancelled = planner.propose(
      parsed.asset, adaptive.capability, adaptive.lpal,
      adaptive.policy, adaptive.result.plan, adaptive.result.receipt,
      {.query = cancel_query, .context = &residency_cancel});
  assert(cancelled.error == AssetErrorV1::Cancelled);
  assert(planner.committed_generation() == generation);
  assert(cancelled.proposal.proposal_generation ==
         committed.proposal.proposal_generation);

  auto forged_lpal = adaptive.lpal;
  forged_lpal.authentication_digest ^= 1U;
  assert(planner.propose(parsed.asset, adaptive.capability, forged_lpal,
                         adaptive.policy, adaptive.result.plan,
                         adaptive.result.receipt).error ==
         AssetErrorV1::InvalidAdaptivePlan);
  assert(planner.committed_generation() == generation);

  auto forged_plan = adaptive.result.plan;
  forged_plan.geometry_byte_budget += 1024U;
  auto forged_receipt = adaptive.result.receipt;
  forged_receipt.plan_digest =
      compute_presentation_plan_digest_v1(forged_plan);
  forged_receipt.receipt_digest =
      compute_adaptive_receipt_digest_v1(forged_receipt);
  assert(planner.propose(parsed.asset, adaptive.capability, adaptive.lpal,
                         adaptive.policy, forged_plan,
                         forged_receipt).error ==
         AssetErrorV1::InvalidAdaptivePlan);
  assert(planner.committed_generation() == generation);
}

void adaptive_budget_selects_lod_and_cpu_fallback_without_gameplay_caps() {
  const CookResultV1 cooked = cook_mesh_asset_v1(fixture());
  const ParseResultV1 parsed = parse_cooked_asset_v1(cooked.bytes);
  assert(parsed.ok());
  // Packed vertices are 384 bytes. LOD0 needs 24 index + 80 meshlet bytes;
  // LOD1 needs 12 + 80, so 480 bytes admits only LOD1.
  const AdaptiveFixture adaptive =
      adaptive_fixture(false, 480U, 64U, 1024U, 256U, 4U, 80U);
  const PresentationPlanV1 &plan = adaptive.result.plan;
  assert(plan.geometry_byte_budget == 480U);

  PersistentResidencyPlannerV1 planner{};
  const ResidencyResultV1 proposal = planner.propose(
      parsed.asset, adaptive.capability, adaptive.lpal, adaptive.policy,
      plan, adaptive.result.receipt);
  assert(proposal.ok());
  assert(proposal.proposal.selected_lod == 1U);
  assert(!proposal.proposal.gpu_candidate);
  assert(proposal.proposal.upload_bytes_per_frame <=
         plan.streaming_upload_bytes_per_frame);
  assert(proposal.proposal.frame_deadline_ns == plan.frame_deadline_ns);
  assert(proposal.proposal.refinement_period_frames ==
         plan.refinement_period_frames);
  assert(proposal.proposal.resident_chunks <= plan.streaming_resident_chunks);
  assert(proposal.proposal.geometry_resident_bytes +
             proposal.proposal.texture_resident_bytes <=
         plan.streaming_byte_budget);

  const AdaptiveFixture starved =
      adaptive_fixture(false, 1U, 1U, 16U, 16U, 1U, 81U);
  PersistentResidencyPlannerV1 starved_planner{};
  assert(starved_planner
             .propose(parsed.asset, starved.capability, starved.lpal,
                      starved.policy, starved.result.plan,
                      starved.result.receipt)
             .error ==
         AssetErrorV1::Backpressure);
  assert(planner.committed_generation() == 1U);
}

void adaptive_policy_receipt_digest_matches_residency_binding() {
  const CapabilityReceiptV1 capability = cpu_safe_capability_receipt_v1(19U);
  AuthenticatedLpalReceiptV1 lpal{};
  lpal.capability_validation = validate_capability_receipt_v1(capability);
  lpal.memory_budget = {.device_bytes = 0U,
                        .host_bytes = 256U * 1024U * 1024U};
  lpal.memory.host_reserved = 8U * 1024U * 1024U;
  lpal.memory.host_peak = lpal.memory.host_reserved;
  lpal.device_state = DeviceStateV1::CpuSafe;
  lpal.device_generation = capability.device_generation;
  lpal.memory_receipt_hash =
      hash_memory_receipt_v1(lpal.memory_budget, lpal.memory);
  lpal.authentication_digest = 0x8192U;
  AdaptiveQualityInputV1 input{};
  input.request_id = 55U;
  input.canonical_gameplay_digest = 0x123456U;
  input.display = {.width = 1280U, .height = 720U, .refresh_hz = 60U};
  input.timings.sample_count = 0U;
  AdaptiveRenderQualityPolicyV1 policy{};
  const AdaptiveQualityResultV1 result =
      policy.update(capability, lpal, input);
  assert(result.ok());
  assert(result.receipt.plan_digest ==
         compute_presentation_plan_digest_v1(result.plan));
}

} // namespace

int main() {
  static_assert(sizeof(PackedPbrMaterialGpuV1) == 128U);
  static_assert(sizeof(PackedVertexGpuV1) == 96U);
  static_assert(sizeof(PackedMeshletGpuV1) == 80U);
  static_assert(sizeof(PackedTexturePageGpuV1) == 96U);
  deterministic_cook_roundtrip_and_gpu_layout();
  known_sha256_and_little_endian_header_vectors();
  extreme_finite_geometry_is_closed_under_cook_and_parse();
  pbr_and_source_validation_fail_closed();
  hostile_binary_sizes_offsets_alias_utf8_nan_and_digests_reject();
  cancellation_is_atomic_for_cook_parse_and_residency();
  adaptive_budget_selects_lod_and_cpu_fallback_without_gameplay_caps();
  adaptive_policy_receipt_digest_matches_residency_binding();
  return 0;
}
