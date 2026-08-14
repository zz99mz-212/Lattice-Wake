#pragma once

#include "render/materials/v1/pbr_material_v1.hpp"
#include "render/quality/adaptive/v1/adaptive_render_quality_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

namespace latticewake::render::assets::v1 {

inline constexpr std::uint32_t kCookedAssetContractV1 = 1U;
inline constexpr std::size_t kDigestBytesV1 = 32U;
inline constexpr std::size_t kDimensionalChannelsPerVertexV1 = 4U;
inline constexpr std::uint32_t kMaximumMeshletVerticesV1 = 64U;
inline constexpr std::uint32_t kMaximumMeshletTrianglesV1 = 126U;
inline constexpr std::uint32_t kRawRgba8TextureFormatV1 = 1U;

enum TexturePageFlagBitsV1 : std::uint16_t {
  TexturePageColorSrgbV1 = UINT16_C(1) << 0U,
  TexturePageNormalDataV1 = UINT16_C(1) << 1U,
  TexturePageLinearDataV1 = UINT16_C(1) << 2U,
};

struct Digest256V1 final {
  std::array<std::uint8_t, kDigestBytesV1> bytes{};

  [[nodiscard]] bool empty() const noexcept;
  friend constexpr bool operator==(const Digest256V1 &,
                                   const Digest256V1 &) = default;
};

[[nodiscard]] Digest256V1 sha256_v1(std::span<const std::byte> bytes) noexcept;

enum class DimensionalSemanticV1 : std::uint8_t {
  Unused = 0,
  CoordinateValue = 1,
  SignedHiddenAxisDistance = 2,
  CoordinatePlaneMembership = 3,
  CausalArrivalOffset = 4,
  TransitionPreviewWeight = 5,
};

struct DimensionalCoordinateChannelV1 final {
  DimensionalSemanticV1 semantic{DimensionalSemanticV1::Unused};
  std::uint8_t coordinate_index{};
  std::uint16_t reserved{};
  float value{};
};

struct SourceVertexV1 final {
  std::array<float, 3> position{};
  std::array<float, 3> normal{0.0F, 0.0F, 1.0F};
  std::array<float, 4> tangent{1.0F, 0.0F, 0.0F, 1.0F};
  std::array<float, 2> uv{};
  std::array<DimensionalCoordinateChannelV1,
             kDimensionalChannelsPerVertexV1>
      dimensional_channels{};
};

struct LodRangeSourceV1 final {
  std::uint32_t level{};
  std::uint32_t first_index{};
  std::uint32_t index_count{};
  float maximum_geometric_error{};
};

struct TexturePageSourceV1 final {
  std::uint32_t virtual_page_id{};
  std::uint16_t mip_level{};
  std::uint16_t flags{TexturePageLinearDataV1};
  std::uint32_t width{};
  std::uint32_t height{};
  std::uint32_t format{kRawRgba8TextureFormatV1};
  Digest256V1 payload_digest{};
  std::vector<std::byte> rgba8{};
};

struct AssetProvenanceV1 final {
  std::string tool_id{};
  std::string tool_version{};
  std::string source_uri{};
  std::string license_id{};
  Digest256V1 source_digest{};
  Digest256V1 tool_binary_digest{};
  Digest256V1 settings_digest{};
};

struct MeshSourceV1 final {
  std::uint32_t contract_version{kCookedAssetContractV1};
  std::uint32_t dimension_count{4U};
  AssetProvenanceV1 provenance{};
  std::vector<SourceVertexV1> vertices{};
  std::vector<std::uint32_t> indices{};
  // One material index per triangle, including every declared LOD range.
  std::vector<std::uint32_t> triangle_materials{};
  std::vector<LodRangeSourceV1> lods{};
  std::vector<materials::v1::PbrMaterialSourceV1> materials{};
  std::vector<TexturePageSourceV1> texture_pages{};
};

// These limits apply to one independently streamable cooked unit. They are
// parser/cooker safety limits, not world, campaign, actor, or gameplay caps.
struct AssetUnitLimitsV1 final {
  std::uint64_t maximum_encoded_bytes{8U * 1024U * 1024U};
  std::uint64_t maximum_decoded_texture_bytes{32U * 1024U * 1024U};
  std::uint32_t maximum_vertices{65'536U};
  std::uint32_t maximum_indices{196'608U};
  std::uint32_t maximum_meshlets{4'096U};
  std::uint32_t maximum_materials{256U};
  std::uint32_t maximum_texture_pages{256U};
  std::uint32_t maximum_lods{16U};
};

enum class AssetErrorV1 : std::uint8_t {
  None = 0,
  InvalidArgument,
  InvalidVersion,
  InvalidProvenance,
  InvalidUtf8,
  InvalidMaterial,
  InvalidGeometry,
  InvalidDimensionalChannel,
  InvalidTexture,
  NonFinite,
  CountLimitExceeded,
  SizeLimitExceeded,
  ArithmeticOverflow,
  InvalidOffset,
  MisalignedSection,
  SectionAlias,
  DigestMismatch,
  UnsupportedEncoding,
  Cancelled,
  AllocationFailed,
  InvalidAdaptivePlan,
  Backpressure,
  StaleGeneration,
};

using CancelQueryV1 = bool (*)(void *) noexcept;

struct CancellationViewV1 final {
  CancelQueryV1 query{};
  void *context{};

  [[nodiscard]] bool cancelled() const noexcept {
    return query != nullptr && query(context);
  }
};

// Exactly 96 bytes and aligned for direct storage-buffer upload.
struct alignas(16) PackedVertexGpuV1 final {
  std::array<float, 4> position{};
  std::array<float, 4> normal{};
  std::array<float, 4> tangent{};
  std::array<float, 4> uv_and_reserved{};
  std::array<std::uint32_t, kDimensionalChannelsPerVertexV1>
      dimensional_semantics{};
  std::array<float, kDimensionalChannelsPerVertexV1> dimensional_values{};

  friend constexpr bool operator==(const PackedVertexGpuV1 &,
                                   const PackedVertexGpuV1 &) = default;
};

// A meshlet retains a conventional indexed-draw range as the mandatory CPU /
// non-mesh-shader fallback. Bounds and LOD are presentation-only.
struct alignas(16) PackedMeshletGpuV1 final {
  std::uint32_t first_index{};
  std::uint32_t index_count{};
  std::uint32_t minimum_vertex{};
  std::uint32_t maximum_vertex{};
  std::uint32_t lod_level{};
  std::uint32_t material_index{};
  std::uint32_t flags{};
  std::uint32_t reserved0{};
  std::array<float, 4> bounding_sphere{};
  std::array<float, 4> aabb_min_and_error{};
  std::array<float, 4> aabb_max_and_reserved{};

  friend constexpr bool operator==(const PackedMeshletGpuV1 &,
                                   const PackedMeshletGpuV1 &) = default;
};

// Directory entry for one independently digestible raw RGBA8 virtual page.
// Payload offsets are relative to the page-payload section.
struct alignas(16) PackedTexturePageGpuV1 final {
  std::uint32_t virtual_page_id{};
  std::uint32_t mip_level{};
  std::uint32_t width{};
  std::uint32_t height{};
  std::uint32_t format{};
  std::uint32_t flags{};
  std::uint32_t reserved0{};
  std::uint32_t reserved1{};
  std::uint64_t payload_offset{};
  std::uint64_t encoded_bytes{};
  std::uint64_t decoded_bytes{};
  Digest256V1 payload_digest{};
  std::uint64_t reserved2{};

  friend constexpr bool operator==(const PackedTexturePageGpuV1 &,
                                   const PackedTexturePageGpuV1 &) = default;
};

struct CookReceiptV1 final {
  std::uint32_t contract_version{kCookedAssetContractV1};
  Digest256V1 source_digest{};
  Digest256V1 settings_digest{};
  Digest256V1 asset_digest{};
  std::uint64_t encoded_bytes{};
  std::uint64_t decoded_texture_bytes{};
  std::uint32_t vertex_count{};
  std::uint32_t index_count{};
  std::uint32_t meshlet_count{};
  std::uint32_t material_count{};
  std::uint32_t texture_page_count{};
  bool deterministic_cook{};
  bool cpu_decode_available{};
  bool conventional_indexed_fallback{};
  bool presentation_only{};
};

struct CookResultV1 final {
  AssetErrorV1 error{AssetErrorV1::None};
  std::vector<std::byte> bytes{};
  CookReceiptV1 receipt{};

  [[nodiscard]] bool ok() const noexcept {
    return error == AssetErrorV1::None;
  }
};

struct ParsedAssetV1 final {
  AssetProvenanceV1 provenance{};
  Digest256V1 asset_digest{};
  std::uint32_t dimension_count{};
  std::vector<materials::v1::PackedPbrMaterialGpuV1> materials{};
  std::vector<PackedVertexGpuV1> vertices{};
  std::vector<std::uint32_t> indices{};
  std::vector<PackedMeshletGpuV1> meshlets{};
  std::vector<PackedTexturePageGpuV1> texture_pages{};
  // Raw-RGBA CPU fallback bytes. Page offsets index this owned buffer.
  std::vector<std::byte> decoded_texture_payload{};

  [[nodiscard]] std::span<const std::byte>
  decoded_page(std::uint32_t virtual_page_id) const noexcept;
};

struct ParseReceiptV1 final {
  std::uint32_t contract_version{kCookedAssetContractV1};
  Digest256V1 asset_digest{};
  Digest256V1 source_digest{};
  std::uint64_t admitted_encoded_bytes{};
  std::uint64_t admitted_decoded_texture_bytes{};
  std::uint32_t admitted_sections{};
  std::uint32_t admitted_meshlets{};
  std::uint32_t admitted_texture_pages{};
  bool all_section_digests_verified{};
  bool provenance_verified{};
  bool cpu_decode_available{};
  bool gpu_layouts_ready{};
  bool presentation_only{};
};

struct ParseResultV1 final {
  AssetErrorV1 error{AssetErrorV1::None};
  ParsedAssetV1 asset{};
  ParseReceiptV1 receipt{};

  [[nodiscard]] bool ok() const noexcept {
    return error == AssetErrorV1::None;
  }
};

[[nodiscard]] Digest256V1
compute_source_digest_v1(const MeshSourceV1 &source) noexcept;

[[nodiscard]] CookResultV1 cook_mesh_asset_v1(
    const MeshSourceV1 &source, const AssetUnitLimitsV1 &limits = {},
    CancellationViewV1 cancellation = {}) noexcept;

[[nodiscard]] ParseResultV1 parse_cooked_asset_v1(
    std::span<const std::byte> bytes, const AssetUnitLimitsV1 &limits = {},
    CancellationViewV1 cancellation = {}) noexcept;

// Recomputes the exact adaptive-policy plan binding used by its V1 receipt.
// This validates a receipt/plan pair; it does not create or authenticate one.
[[nodiscard]] std::uint64_t compute_presentation_plan_digest_v1(
    const quality::adaptive::v1::PresentationPlanV1 &plan) noexcept;

[[nodiscard]] std::uint64_t compute_adaptive_receipt_digest_v1(
    const quality::adaptive::v1::AdaptiveQualityReceiptV1 &receipt) noexcept;

struct ResidencyProposalV1 final {
  std::uint32_t contract_version{kCookedAssetContractV1};
  std::uint64_t proposal_generation{};
  std::uint64_t adaptive_plan_generation{};
  std::uint64_t adaptive_plan_digest{};
  std::uint64_t device_generation{};
  Digest256V1 asset_digest{};
  std::uint32_t selected_lod{};
  std::vector<std::uint32_t> meshlet_indices{};
  std::vector<std::uint32_t> texture_page_ids{};
  std::uint64_t geometry_resident_bytes{};
  std::uint64_t texture_resident_bytes{};
  std::uint64_t chunk_bytes{};
  std::uint64_t upload_bytes_per_frame{};
  std::uint64_t frame_deadline_ns{};
  std::uint32_t refinement_period_frames{};
  std::uint32_t resident_chunks{};
  // V1 remains untrusted advisory metadata until a platform-owned opaque
  // LPAL session authority exists. Caller values can never elevate this.
  bool gpu_candidate{};
  bool requires_platform_session_authority{true};
  bool untrusted_budget_advisory{true};
  bool conventional_indexed_cpu_fallback{true};
  bool noncanonical_presentation_only{true};
};

struct ResidencyResultV1 final {
  AssetErrorV1 error{AssetErrorV1::None};
  ResidencyProposalV1 proposal{};

  [[nodiscard]] bool ok() const noexcept {
    return error == AssetErrorV1::None;
  }
};

// Persistent proposal state only. It neither uploads nor owns GPU objects.
// Candidate construction is local and the committed proposal changes only
// after the final cancellation and generation fences.
class PersistentResidencyPlannerV1 final {
public:
  [[nodiscard]] ResidencyResultV1 propose(
      const ParsedAssetV1 &asset,
      const platform::lpal::CapabilityReceiptV1 &capability,
      const quality::adaptive::v1::AuthenticatedLpalReceiptV1 &lpal,
      const quality::adaptive::v1::AdaptiveRenderQualityPolicyV1 &policy,
      const quality::adaptive::v1::PresentationPlanV1 &plan,
      const quality::adaptive::v1::AdaptiveQualityReceiptV1 &receipt,
      CancellationViewV1 cancellation = {}) noexcept;

  [[nodiscard]] std::uint64_t committed_generation() const noexcept {
    return generation_;
  }
  [[nodiscard]] const ResidencyProposalV1 &committed() const noexcept {
    return committed_;
  }

private:
  std::uint64_t generation_{};
  std::uint64_t device_generation_{};
  std::uint64_t adaptive_plan_generation_{};
  std::uint64_t adaptive_plan_digest_{};
  ResidencyProposalV1 committed_{};
};

static_assert(sizeof(PackedVertexGpuV1) == 96U);
static_assert(sizeof(PackedMeshletGpuV1) == 80U);
static_assert(sizeof(PackedTexturePageGpuV1) == 96U);
static_assert(alignof(PackedVertexGpuV1) == 16U);
static_assert(alignof(PackedMeshletGpuV1) == 16U);
static_assert(alignof(PackedTexturePageGpuV1) == 16U);
static_assert(std::is_trivially_copyable_v<PackedVertexGpuV1>);
static_assert(std::is_trivially_copyable_v<PackedMeshletGpuV1>);
static_assert(std::is_trivially_copyable_v<PackedTexturePageGpuV1>);
static_assert(std::is_nothrow_move_assignable_v<ResidencyProposalV1>);

} // namespace latticewake::render::assets::v1
