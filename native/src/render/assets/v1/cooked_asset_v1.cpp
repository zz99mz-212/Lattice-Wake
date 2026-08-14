#include "render/assets/v1/cooked_asset_v1.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <new>
#include <string_view>
#include <utility>

namespace latticewake::render::assets::v1 {
namespace {

constexpr std::array<std::byte, 8> kMagic{
    std::byte{'L'}, std::byte{'W'}, std::byte{'A'}, std::byte{'S'},
    std::byte{'V'}, std::byte{'1'}, std::byte{0},   std::byte{0}};
constexpr std::uint32_t kSectionCount = 7U;
constexpr std::size_t kHeaderBytes = 128U;
constexpr std::size_t kSectionDescriptorBytes = 80U;
constexpr std::size_t kTableBytes =
    kSectionCount * kSectionDescriptorBytes;
constexpr std::size_t kFirstSectionOffset = kHeaderBytes + kTableBytes;
constexpr std::size_t kAssetDigestOffset = 64U;
constexpr std::size_t kSourceDigestOffset = 96U;
constexpr std::uint32_t kProvenanceSchema = 1U;
constexpr std::uint64_t kMaximumStringBytes = 512U;
constexpr std::uint32_t kKnownTexturePageFlags =
    TexturePageColorSrgbV1 | TexturePageNormalDataV1 |
    TexturePageLinearDataV1;
constexpr std::uint64_t kHashOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kHashPrime = UINT64_C(1099511628211);

enum class SectionKind : std::uint32_t {
  Provenance = 1U,
  Materials = 2U,
  Vertices = 3U,
  Indices = 4U,
  Meshlets = 5U,
  TextureDirectory = 6U,
  TexturePayload = 7U,
};

template <typename T>
[[nodiscard]] bool checked_add(T left, T right, T &result) noexcept {
  static_assert(std::is_unsigned_v<T>);
  if (right > std::numeric_limits<T>::max() - left) {
    return false;
  }
  result = static_cast<T>(left + right);
  return true;
}

template <typename T>
[[nodiscard]] bool checked_multiply(T left, T right, T &result) noexcept {
  static_assert(std::is_unsigned_v<T>);
  if (left != 0U && right > std::numeric_limits<T>::max() / left) {
    return false;
  }
  result = static_cast<T>(left * right);
  return true;
}

[[nodiscard]] bool fits_u32(std::size_t value) noexcept {
  return value <= std::numeric_limits<std::uint32_t>::max();
}

[[nodiscard]] bool valid_utf8(std::string_view text) noexcept {
  if (text.empty() || text.size() > kMaximumStringBytes) {
    return false;
  }
  std::size_t index = 0U;
  while (index < text.size()) {
    const auto lead = static_cast<std::uint8_t>(text[index]);
    if (lead == 0U || lead < 0x20U || lead == 0x7fU) {
      return false;
    }
    if (lead < 0x80U) {
      ++index;
      continue;
    }
    std::size_t count{};
    std::uint32_t codepoint{};
    std::uint32_t minimum{};
    if ((lead & 0xe0U) == 0xc0U) {
      count = 2U;
      codepoint = lead & 0x1fU;
      minimum = 0x80U;
    } else if ((lead & 0xf0U) == 0xe0U) {
      count = 3U;
      codepoint = lead & 0x0fU;
      minimum = 0x800U;
    } else if ((lead & 0xf8U) == 0xf0U) {
      count = 4U;
      codepoint = lead & 0x07U;
      minimum = 0x10000U;
    } else {
      return false;
    }
    if (count > text.size() - index) {
      return false;
    }
    for (std::size_t byte = 1U; byte < count; ++byte) {
      const auto continuation =
          static_cast<std::uint8_t>(text[index + byte]);
      if ((continuation & 0xc0U) != 0x80U) {
        return false;
      }
      codepoint = (codepoint << 6U) | (continuation & 0x3fU);
    }
    if (codepoint < minimum || codepoint > 0x10ffffU ||
        (codepoint >= 0xd800U && codepoint <= 0xdfffU)) {
      return false;
    }
    index += count;
  }
  return true;
}

class Sha256 final {
public:
  void update(std::span<const std::byte> bytes) noexcept {
    total_bytes_ += static_cast<std::uint64_t>(bytes.size());
    for (std::byte byte : bytes) {
      buffer_[buffer_size_++] = byte;
      if (buffer_size_ == buffer_.size()) {
        process(buffer_.data());
        buffer_size_ = 0U;
      }
    }
  }

  [[nodiscard]] Digest256V1 finish() noexcept {
    const std::uint64_t bit_count = total_bytes_ * UINT64_C(8);
    buffer_[buffer_size_++] = std::byte{0x80};
    if (buffer_size_ > 56U) {
      while (buffer_size_ < buffer_.size()) {
        buffer_[buffer_size_++] = std::byte{0};
      }
      process(buffer_.data());
      buffer_size_ = 0U;
    }
    while (buffer_size_ < 56U) {
      buffer_[buffer_size_++] = std::byte{0};
    }
    for (std::size_t byte = 0U; byte < 8U; ++byte) {
      buffer_[63U - byte] =
          static_cast<std::byte>((bit_count >> (byte * 8U)) & 0xffU);
    }
    process(buffer_.data());
    Digest256V1 digest{};
    for (std::size_t index = 0U; index < state_.size(); ++index) {
      digest.bytes[index * 4U] =
          static_cast<std::uint8_t>(state_[index] >> 24U);
      digest.bytes[index * 4U + 1U] =
          static_cast<std::uint8_t>(state_[index] >> 16U);
      digest.bytes[index * 4U + 2U] =
          static_cast<std::uint8_t>(state_[index] >> 8U);
      digest.bytes[index * 4U + 3U] =
          static_cast<std::uint8_t>(state_[index]);
    }
    return digest;
  }

private:
  static constexpr std::array<std::uint32_t, 64> kRound{
      0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U,
      0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
      0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U,
      0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
      0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
      0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
      0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
      0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
      0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U,
      0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
      0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U,
      0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
      0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U,
      0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
      0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
      0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U};

  [[nodiscard]] static constexpr std::uint32_t rotate_right(
      std::uint32_t value, unsigned count) noexcept {
    return (value >> count) | (value << (32U - count));
  }

  void process(const std::byte *block) noexcept {
    std::array<std::uint32_t, 64> words{};
    for (std::size_t index = 0U; index < 16U; ++index) {
      const std::size_t offset = index * 4U;
      words[index] =
          (static_cast<std::uint32_t>(
               std::to_integer<std::uint8_t>(block[offset]))
           << 24U) |
          (static_cast<std::uint32_t>(
               std::to_integer<std::uint8_t>(block[offset + 1U]))
           << 16U) |
          (static_cast<std::uint32_t>(
               std::to_integer<std::uint8_t>(block[offset + 2U]))
           << 8U) |
          static_cast<std::uint32_t>(
              std::to_integer<std::uint8_t>(block[offset + 3U]));
    }
    for (std::size_t index = 16U; index < words.size(); ++index) {
      const std::uint32_t s0 = rotate_right(words[index - 15U], 7U) ^
                               rotate_right(words[index - 15U], 18U) ^
                               (words[index - 15U] >> 3U);
      const std::uint32_t s1 = rotate_right(words[index - 2U], 17U) ^
                               rotate_right(words[index - 2U], 19U) ^
                               (words[index - 2U] >> 10U);
      words[index] = words[index - 16U] + s0 + words[index - 7U] + s1;
    }
    std::uint32_t a = state_[0];
    std::uint32_t b = state_[1];
    std::uint32_t c = state_[2];
    std::uint32_t d = state_[3];
    std::uint32_t e = state_[4];
    std::uint32_t f = state_[5];
    std::uint32_t g = state_[6];
    std::uint32_t h = state_[7];
    for (std::size_t index = 0U; index < words.size(); ++index) {
      const std::uint32_t sum1 = rotate_right(e, 6U) ^
                                 rotate_right(e, 11U) ^
                                 rotate_right(e, 25U);
      const std::uint32_t choose = (e & f) ^ (~e & g);
      const std::uint32_t temporary1 =
          h + sum1 + choose + kRound[index] + words[index];
      const std::uint32_t sum0 = rotate_right(a, 2U) ^
                                 rotate_right(a, 13U) ^
                                 rotate_right(a, 22U);
      const std::uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
      const std::uint32_t temporary2 = sum0 + majority;
      h = g;
      g = f;
      f = e;
      e = d + temporary1;
      d = c;
      c = b;
      b = a;
      a = temporary1 + temporary2;
    }
    state_[0] += a;
    state_[1] += b;
    state_[2] += c;
    state_[3] += d;
    state_[4] += e;
    state_[5] += f;
    state_[6] += g;
    state_[7] += h;
  }

  std::array<std::uint32_t, 8> state_{
      0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
      0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U};
  std::array<std::byte, 64> buffer_{};
  std::size_t buffer_size_{};
  std::uint64_t total_bytes_{};
};

class Bytes final {
public:
  std::vector<std::byte> data{};

  void u8(std::uint8_t value) { data.push_back(static_cast<std::byte>(value)); }
  void u16(std::uint16_t value) {
    u8(static_cast<std::uint8_t>(value));
    u8(static_cast<std::uint8_t>(value >> 8U));
  }
  void u32(std::uint32_t value) {
    for (std::size_t byte = 0U; byte < 4U; ++byte) {
      u8(static_cast<std::uint8_t>(value >> (byte * 8U)));
    }
  }
  void u64(std::uint64_t value) {
    for (std::size_t byte = 0U; byte < 8U; ++byte) {
      u8(static_cast<std::uint8_t>(value >> (byte * 8U)));
    }
  }
  void f32(float value) { u32(std::bit_cast<std::uint32_t>(value)); }
  void digest(const Digest256V1 &value) {
    for (std::uint8_t byte : value.bytes) {
      u8(byte);
    }
  }
  void append(std::span<const std::byte> bytes) {
    data.insert(data.end(), bytes.begin(), bytes.end());
  }
  void string(std::string_view value) {
    append(std::as_bytes(std::span(value.data(), value.size())));
  }
  void pad(std::size_t alignment) {
    while ((data.size() % alignment) != 0U) {
      data.push_back(std::byte{0});
    }
  }
};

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

class Reader final {
public:
  explicit Reader(std::span<const std::byte> bytes) noexcept : bytes_(bytes) {}

  [[nodiscard]] bool u8(std::size_t offset, std::uint8_t &value) const noexcept {
    if (offset >= bytes_.size()) {
      return false;
    }
    value = std::to_integer<std::uint8_t>(bytes_[offset]);
    return true;
  }
  [[nodiscard]] bool u16(std::size_t offset,
                         std::uint16_t &value) const noexcept {
    std::uint8_t lo{};
    std::uint8_t hi{};
    if (!u8(offset, lo) || !u8(offset + 1U, hi)) {
      return false;
    }
    value = static_cast<std::uint16_t>(lo | (hi << 8U));
    return true;
  }
  [[nodiscard]] bool u32(std::size_t offset,
                         std::uint32_t &value) const noexcept {
    if (offset > bytes_.size() || bytes_.size() - offset < 4U) {
      return false;
    }
    value = 0U;
    for (std::size_t byte = 0U; byte < 4U; ++byte) {
      value |= static_cast<std::uint32_t>(
                   std::to_integer<std::uint8_t>(bytes_[offset + byte]))
               << (byte * 8U);
    }
    return true;
  }
  [[nodiscard]] bool u64(std::size_t offset,
                         std::uint64_t &value) const noexcept {
    if (offset > bytes_.size() || bytes_.size() - offset < 8U) {
      return false;
    }
    value = 0U;
    for (std::size_t byte = 0U; byte < 8U; ++byte) {
      value |= static_cast<std::uint64_t>(
                   std::to_integer<std::uint8_t>(bytes_[offset + byte]))
               << (byte * 8U);
    }
    return true;
  }
  [[nodiscard]] bool f32(std::size_t offset, float &value) const noexcept {
    std::uint32_t bits{};
    if (!u32(offset, bits)) {
      return false;
    }
    value = std::bit_cast<float>(bits);
    return true;
  }
  [[nodiscard]] bool digest(std::size_t offset,
                            Digest256V1 &value) const noexcept {
    if (offset > bytes_.size() || bytes_.size() - offset < kDigestBytesV1) {
      return false;
    }
    for (std::size_t index = 0U; index < value.bytes.size(); ++index) {
      value.bytes[index] =
          std::to_integer<std::uint8_t>(bytes_[offset + index]);
    }
    return true;
  }
  [[nodiscard]] std::span<const std::byte>
  slice(std::size_t offset, std::size_t size) const noexcept {
    if (offset > bytes_.size() || size > bytes_.size() - offset) {
      return {};
    }
    return bytes_.subspan(offset, size);
  }

private:
  std::span<const std::byte> bytes_{};
};

[[nodiscard]] bool all_zero(std::span<const std::byte> bytes) noexcept {
  return std::all_of(bytes.begin(), bytes.end(),
                     [](std::byte byte) { return byte == std::byte{0}; });
}

[[nodiscard]] Digest256V1 sha256_with_zeroed_asset_digest(
    std::span<const std::byte> bytes) noexcept {
  Sha256 hash{};
  hash.update(bytes.first(kAssetDigestOffset));
  const std::array<std::byte, kDigestBytesV1> zero{};
  hash.update(zero);
  hash.update(bytes.subspan(kAssetDigestOffset + kDigestBytesV1));
  return hash.finish();
}

void append_material(Bytes &bytes,
                     const materials::v1::PackedPbrMaterialGpuV1 &material) {
  bytes.u32(material.feature_flags);
  bytes.u32(material.alpha_mode);
  bytes.u32(material.double_sided);
  bytes.u32(material.reserved0);
  for (float value : material.base_color) bytes.f32(value);
  for (float value : material.emissive_and_strength) bytes.f32(value);
  for (float value : material.metallic_roughness_normal_occlusion)
    bytes.f32(value);
  for (float value : material.transmission_clearcoat_roughness_subsurface)
    bytes.f32(value);
  for (float value : material.alpha_and_reserved) bytes.f32(value);
  for (std::uint32_t value : material.texture_page_ids) bytes.u32(value);
}

void append_vertex(Bytes &bytes, const PackedVertexGpuV1 &vertex) {
  for (float value : vertex.position) bytes.f32(value);
  for (float value : vertex.normal) bytes.f32(value);
  for (float value : vertex.tangent) bytes.f32(value);
  for (float value : vertex.uv_and_reserved) bytes.f32(value);
  for (std::uint32_t value : vertex.dimensional_semantics) bytes.u32(value);
  for (float value : vertex.dimensional_values) bytes.f32(value);
}

void append_meshlet(Bytes &bytes, const PackedMeshletGpuV1 &meshlet) {
  bytes.u32(meshlet.first_index);
  bytes.u32(meshlet.index_count);
  bytes.u32(meshlet.minimum_vertex);
  bytes.u32(meshlet.maximum_vertex);
  bytes.u32(meshlet.lod_level);
  bytes.u32(meshlet.material_index);
  bytes.u32(meshlet.flags);
  bytes.u32(meshlet.reserved0);
  for (float value : meshlet.bounding_sphere) bytes.f32(value);
  for (float value : meshlet.aabb_min_and_error) bytes.f32(value);
  for (float value : meshlet.aabb_max_and_reserved) bytes.f32(value);
}

void append_page(Bytes &bytes, const PackedTexturePageGpuV1 &page) {
  bytes.u32(page.virtual_page_id);
  bytes.u32(page.mip_level);
  bytes.u32(page.width);
  bytes.u32(page.height);
  bytes.u32(page.format);
  bytes.u32(page.flags);
  bytes.u32(page.reserved0);
  bytes.u32(page.reserved1);
  bytes.u64(page.payload_offset);
  bytes.u64(page.encoded_bytes);
  bytes.u64(page.decoded_bytes);
  bytes.digest(page.payload_digest);
  bytes.u64(page.reserved2);
}

[[nodiscard]] bool finite_array(std::span<const float> values) noexcept {
  return std::all_of(values.begin(), values.end(),
                     [](float value) { return std::isfinite(value); });
}

[[nodiscard]] bool valid_semantic(DimensionalSemanticV1 semantic) noexcept {
  return semantic >= DimensionalSemanticV1::Unused &&
         semantic <= DimensionalSemanticV1::TransitionPreviewWeight;
}

[[nodiscard]] std::uint32_t pack_semantic(
    const DimensionalCoordinateChannelV1 &channel) noexcept {
  return static_cast<std::uint32_t>(channel.semantic) |
         (static_cast<std::uint32_t>(channel.coordinate_index) << 8U);
}

[[nodiscard]] AssetErrorV1 validate_limits(
    const AssetUnitLimitsV1 &limits) noexcept {
  if (limits.maximum_encoded_bytes < kFirstSectionOffset ||
      limits.maximum_decoded_texture_bytes == 0U ||
      limits.maximum_vertices == 0U || limits.maximum_indices == 0U ||
      limits.maximum_meshlets == 0U || limits.maximum_materials == 0U ||
      limits.maximum_texture_pages == 0U || limits.maximum_lods == 0U) {
    return AssetErrorV1::InvalidArgument;
  }
  return AssetErrorV1::None;
}

[[nodiscard]] bool page_exists(const MeshSourceV1 &source,
                               std::uint32_t id) noexcept {
  return std::any_of(source.texture_pages.begin(), source.texture_pages.end(),
                     [id](const TexturePageSourceV1 &page) {
                       return page.virtual_page_id == id;
                     });
}

[[nodiscard]] std::uint16_t expected_page_flag(std::size_t slot) noexcept {
  if (slot == static_cast<std::size_t>(materials::v1::TextureSlotV1::BaseColor) ||
      slot == static_cast<std::size_t>(materials::v1::TextureSlotV1::Emissive)) {
    return TexturePageColorSrgbV1;
  }
  if (slot == static_cast<std::size_t>(materials::v1::TextureSlotV1::Normal)) {
    return TexturePageNormalDataV1;
  }
  return TexturePageLinearDataV1;
}

[[nodiscard]] const TexturePageSourceV1 *source_page(
    const MeshSourceV1 &source, std::uint32_t id) noexcept {
  const auto found = std::find_if(
      source.texture_pages.begin(), source.texture_pages.end(),
      [id](const TexturePageSourceV1 &page) {
        return page.virtual_page_id == id;
      });
  return found == source.texture_pages.end() ? nullptr : &*found;
}

[[nodiscard]] AssetErrorV1 validate_source(
    const MeshSourceV1 &source, const AssetUnitLimitsV1 &limits,
    CancellationViewV1 cancellation) noexcept {
  if (source.contract_version != kCookedAssetContractV1) {
    return AssetErrorV1::InvalidVersion;
  }
  if (source.dimension_count < 4U || source.dimension_count > 12U) {
    return AssetErrorV1::InvalidGeometry;
  }
  const auto &provenance = source.provenance;
  if (!valid_utf8(provenance.tool_id) ||
      !valid_utf8(provenance.tool_version) ||
      !valid_utf8(provenance.source_uri) ||
      !valid_utf8(provenance.license_id)) {
    return AssetErrorV1::InvalidUtf8;
  }
  if (provenance.source_digest.empty() ||
      provenance.tool_binary_digest.empty() ||
      provenance.settings_digest.empty()) {
    return AssetErrorV1::InvalidProvenance;
  }
  if (source.vertices.empty() || source.indices.empty() ||
      source.lods.empty() || source.materials.empty()) {
    return AssetErrorV1::InvalidGeometry;
  }
  if (source.vertices.size() > limits.maximum_vertices ||
      source.indices.size() > limits.maximum_indices ||
      source.lods.size() > limits.maximum_lods ||
      source.materials.size() > limits.maximum_materials ||
      source.texture_pages.size() > limits.maximum_texture_pages ||
      !fits_u32(source.vertices.size()) || !fits_u32(source.indices.size()) ||
      !fits_u32(source.materials.size()) ||
      !fits_u32(source.texture_pages.size())) {
    return AssetErrorV1::CountLimitExceeded;
  }
  if ((source.indices.size() % 3U) != 0U ||
      source.triangle_materials.size() != source.indices.size() / 3U) {
    return AssetErrorV1::InvalidGeometry;
  }
  for (const SourceVertexV1 &vertex : source.vertices) {
    if (cancellation.cancelled()) return AssetErrorV1::Cancelled;
    if (!finite_array(vertex.position) || !finite_array(vertex.normal) ||
        !finite_array(vertex.tangent) || !finite_array(vertex.uv)) {
      return AssetErrorV1::NonFinite;
    }
    const float normal_length = vertex.normal[0] * vertex.normal[0] +
                                vertex.normal[1] * vertex.normal[1] +
                                vertex.normal[2] * vertex.normal[2];
    if (normal_length < 0.25F || normal_length > 2.25F ||
        (vertex.tangent[3] != -1.0F && vertex.tangent[3] != 1.0F)) {
      return AssetErrorV1::InvalidGeometry;
    }
    bool unused_seen = false;
    for (const auto &channel : vertex.dimensional_channels) {
      if (!valid_semantic(channel.semantic) || channel.reserved != 0U ||
          !std::isfinite(channel.value)) {
        return !std::isfinite(channel.value)
                   ? AssetErrorV1::NonFinite
                   : AssetErrorV1::InvalidDimensionalChannel;
      }
      if (channel.semantic == DimensionalSemanticV1::Unused) {
        if (channel.coordinate_index != 0U || channel.value != 0.0F) {
          return AssetErrorV1::InvalidDimensionalChannel;
        }
        unused_seen = true;
      } else if (unused_seen ||
                 channel.coordinate_index >= source.dimension_count) {
        return AssetErrorV1::InvalidDimensionalChannel;
      }
    }
  }
  for (std::uint32_t index : source.indices) {
    if (index >= source.vertices.size()) return AssetErrorV1::InvalidGeometry;
  }
  for (std::uint32_t material : source.triangle_materials) {
    if (material >= source.materials.size())
      return AssetErrorV1::InvalidMaterial;
  }
  std::uint64_t expected_first = 0U;
  for (std::size_t index = 0U; index < source.lods.size(); ++index) {
    const LodRangeSourceV1 &lod = source.lods[index];
    std::uint64_t end{};
    if (lod.level != index || lod.first_index != expected_first ||
        lod.index_count == 0U || (lod.index_count % 3U) != 0U ||
        !std::isfinite(lod.maximum_geometric_error) ||
        lod.maximum_geometric_error < 0.0F ||
        !checked_add<std::uint64_t>(lod.first_index, lod.index_count, end) ||
        end > source.indices.size()) {
      return !std::isfinite(lod.maximum_geometric_error)
                 ? AssetErrorV1::NonFinite
                 : AssetErrorV1::InvalidGeometry;
    }
    expected_first = end;
  }
  if (expected_first != source.indices.size()) {
    return AssetErrorV1::InvalidGeometry;
  }
  for (const auto &material : source.materials) {
    if (materials::v1::validate_pbr_material_v1(material) !=
        materials::v1::MaterialErrorV1::None) {
      return AssetErrorV1::InvalidMaterial;
    }
    for (std::size_t slot = 0U; slot < material.texture_page_ids.size(); ++slot) {
      const std::uint32_t page_id = material.texture_page_ids[slot];
      if (page_id != materials::v1::kNoTexturePageV1 &&
          !page_exists(source, page_id)) {
        return AssetErrorV1::InvalidTexture;
      }
      if (page_id != materials::v1::kNoTexturePageV1) {
        const TexturePageSourceV1 *page = source_page(source, page_id);
        if (page == nullptr || page->flags != expected_page_flag(slot)) {
          return AssetErrorV1::InvalidTexture;
        }
      }
    }
  }
  std::uint64_t decoded_total{};
  for (std::size_t index = 0U; index < source.texture_pages.size(); ++index) {
    if (cancellation.cancelled()) return AssetErrorV1::Cancelled;
    const auto &page = source.texture_pages[index];
    if (page.format != kRawRgba8TextureFormatV1 || page.width == 0U ||
        page.height == 0U || page.payload_digest.empty() || page.flags == 0U ||
        (page.flags & ~kKnownTexturePageFlags) != 0U ||
        (page.flags & (page.flags - 1U)) != 0U) {
      return AssetErrorV1::InvalidTexture;
    }
    for (std::size_t earlier = 0U; earlier < index; ++earlier) {
      if (source.texture_pages[earlier].virtual_page_id ==
          page.virtual_page_id) {
        return AssetErrorV1::InvalidTexture;
      }
    }
    std::uint64_t pixels{};
    std::uint64_t bytes{};
    if (!checked_multiply<std::uint64_t>(page.width, page.height, pixels) ||
        !checked_multiply<std::uint64_t>(pixels, 4U, bytes) ||
        bytes != page.rgba8.size() ||
        !checked_add(decoded_total, bytes, decoded_total)) {
      return AssetErrorV1::ArithmeticOverflow;
    }
    if (decoded_total > limits.maximum_decoded_texture_bytes) {
      return AssetErrorV1::SizeLimitExceeded;
    }
    if (sha256_v1(page.rgba8) != page.payload_digest) {
      return AssetErrorV1::DigestMismatch;
    }
  }
  return AssetErrorV1::None;
}

[[nodiscard]] PackedVertexGpuV1 pack_vertex(const SourceVertexV1 &source) {
  PackedVertexGpuV1 packed{};
  packed.position = {source.position[0], source.position[1],
                     source.position[2], 1.0F};
  packed.normal = {source.normal[0], source.normal[1], source.normal[2], 0.0F};
  packed.tangent = source.tangent;
  packed.uv_and_reserved = {source.uv[0], source.uv[1], 0.0F, 0.0F};
  for (std::size_t index = 0U; index < source.dimensional_channels.size();
       ++index) {
    packed.dimensional_semantics[index] =
        pack_semantic(source.dimensional_channels[index]);
    packed.dimensional_values[index] =
        source.dimensional_channels[index].value;
  }
  return packed;
}

[[nodiscard]] AssetErrorV1 build_meshlet(
    const MeshSourceV1 &source, const LodRangeSourceV1 &lod,
    std::uint32_t first, std::uint32_t count,
    std::uint32_t material_index, PackedMeshletGpuV1 &result) noexcept {
  result = {};
  result.first_index = first;
  result.index_count = count;
  result.minimum_vertex = std::numeric_limits<std::uint32_t>::max();
  result.material_index = material_index;
  result.lod_level = lod.level;
  std::array<float, 3> minimum{
      std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
      std::numeric_limits<float>::max()};
  std::array<float, 3> maximum{
      std::numeric_limits<float>::lowest(),
      std::numeric_limits<float>::lowest(),
      std::numeric_limits<float>::lowest()};
  for (std::uint32_t offset = 0U; offset < count; ++offset) {
    const std::uint32_t vertex_index = source.indices[first + offset];
    result.minimum_vertex = std::min(result.minimum_vertex, vertex_index);
    result.maximum_vertex = std::max(result.maximum_vertex, vertex_index);
    const auto &position = source.vertices[vertex_index].position;
    for (std::size_t axis = 0U; axis < 3U; ++axis) {
      minimum[axis] = std::min(minimum[axis], position[axis]);
      maximum[axis] = std::max(maximum[axis], position[axis]);
    }
  }
  std::array<double, 3> center{};
  for (std::size_t axis = 0U; axis < 3U; ++axis) {
    center[axis] =
        (static_cast<double>(minimum[axis]) +
         static_cast<double>(maximum[axis])) *
        0.5;
    if (!std::isfinite(center[axis]) ||
        std::abs(center[axis]) > std::numeric_limits<float>::max()) {
      return AssetErrorV1::NonFinite;
    }
  }
  double radius_squared{};
  for (std::uint32_t offset = 0U; offset < count; ++offset) {
    const auto &position = source.vertices[source.indices[first + offset]].position;
    const double x = static_cast<double>(position[0]) - center[0];
    const double y = static_cast<double>(position[1]) - center[1];
    const double z = static_cast<double>(position[2]) - center[2];
    radius_squared = std::max(radius_squared, x * x + y * y + z * z);
  }
  const double radius = std::sqrt(radius_squared);
  if (!std::isfinite(radius) ||
      radius > std::numeric_limits<float>::max()) {
    return AssetErrorV1::NonFinite;
  }
  result.bounding_sphere = {
      static_cast<float>(center[0]), static_cast<float>(center[1]),
      static_cast<float>(center[2]), static_cast<float>(radius)};
  result.aabb_min_and_error = {minimum[0], minimum[1], minimum[2],
                               lod.maximum_geometric_error};
  result.aabb_max_and_reserved = {maximum[0], maximum[1], maximum[2], 0.0F};
  return AssetErrorV1::None;
}

[[nodiscard]] AssetErrorV1 build_meshlets(
    const MeshSourceV1 &source, const AssetUnitLimitsV1 &limits,
    std::vector<PackedMeshletGpuV1> &meshlets,
    CancellationViewV1 cancellation) {
  meshlets.clear();
  for (const LodRangeSourceV1 &lod : source.lods) {
    const std::uint32_t end = lod.first_index + lod.index_count;
    std::uint32_t cursor = lod.first_index;
    while (cursor < end) {
      if (cancellation.cancelled()) return AssetErrorV1::Cancelled;
      const std::uint32_t material = source.triangle_materials[cursor / 3U];
      const std::uint32_t first = cursor;
      std::array<std::uint32_t, kMaximumMeshletVerticesV1> unique{};
      std::size_t unique_count{};
      std::uint32_t triangles{};
      while (cursor < end && triangles < kMaximumMeshletTrianglesV1 &&
             source.triangle_materials[cursor / 3U] == material) {
        std::size_t new_vertices{};
        for (std::size_t corner = 0U; corner < 3U; ++corner) {
          const std::uint32_t candidate = source.indices[cursor + corner];
          const bool found = std::find(unique.begin(),
                                       unique.begin() +
                                           static_cast<std::ptrdiff_t>(unique_count),
                                       candidate) !=
                             unique.begin() +
                                 static_cast<std::ptrdiff_t>(unique_count);
          if (!found) ++new_vertices;
        }
        if (unique_count + new_vertices > kMaximumMeshletVerticesV1) break;
        for (std::size_t corner = 0U; corner < 3U; ++corner) {
          const std::uint32_t candidate = source.indices[cursor + corner];
          if (std::find(unique.begin(),
                        unique.begin() +
                            static_cast<std::ptrdiff_t>(unique_count),
                        candidate) ==
              unique.begin() + static_cast<std::ptrdiff_t>(unique_count)) {
            unique[unique_count++] = candidate;
          }
        }
        cursor += 3U;
        ++triangles;
      }
      if (triangles == 0U) return AssetErrorV1::InvalidGeometry;
      if (meshlets.size() >= limits.maximum_meshlets)
        return AssetErrorV1::CountLimitExceeded;
      PackedMeshletGpuV1 meshlet{};
      const AssetErrorV1 meshlet_error =
          build_meshlet(source, lod, first, cursor - first, material, meshlet);
      if (meshlet_error != AssetErrorV1::None) return meshlet_error;
      meshlets.push_back(meshlet);
    }
  }
  return AssetErrorV1::None;
}

struct Section final {
  SectionKind kind{};
  std::uint32_t alignment{16U};
  std::uint32_t count{};
  std::uint32_t stride{};
  std::uint64_t decoded_bytes{};
  std::uint64_t offset{};
  Bytes payload{};
  Digest256V1 digest{};
};

void append_digest_source(Bytes &bytes, const Digest256V1 &digest) {
  bytes.digest(digest);
}

[[nodiscard]] Digest256V1 compute_source_digest_impl(
    const MeshSourceV1 &source) {
  Bytes bytes{};
  bytes.u32(source.contract_version);
  bytes.u32(source.dimension_count);
  bytes.u32(static_cast<std::uint32_t>(source.provenance.tool_id.size()));
  bytes.string(source.provenance.tool_id);
  bytes.u32(static_cast<std::uint32_t>(source.provenance.tool_version.size()));
  bytes.string(source.provenance.tool_version);
  bytes.u32(static_cast<std::uint32_t>(source.provenance.source_uri.size()));
  bytes.string(source.provenance.source_uri);
  bytes.u32(static_cast<std::uint32_t>(source.provenance.license_id.size()));
  bytes.string(source.provenance.license_id);
  append_digest_source(bytes, source.provenance.tool_binary_digest);
  append_digest_source(bytes, source.provenance.settings_digest);
  bytes.u64(source.vertices.size());
  for (const SourceVertexV1 &vertex : source.vertices) {
    for (float value : vertex.position) bytes.f32(value);
    for (float value : vertex.normal) bytes.f32(value);
    for (float value : vertex.tangent) bytes.f32(value);
    for (float value : vertex.uv) bytes.f32(value);
    for (const auto &channel : vertex.dimensional_channels) {
      bytes.u8(static_cast<std::uint8_t>(channel.semantic));
      bytes.u8(channel.coordinate_index);
      bytes.u16(channel.reserved);
      bytes.f32(channel.value);
    }
  }
  bytes.u64(source.indices.size());
  for (std::uint32_t value : source.indices) bytes.u32(value);
  bytes.u64(source.triangle_materials.size());
  for (std::uint32_t value : source.triangle_materials) bytes.u32(value);
  bytes.u64(source.lods.size());
  for (const LodRangeSourceV1 &lod : source.lods) {
    bytes.u32(lod.level);
    bytes.u32(lod.first_index);
    bytes.u32(lod.index_count);
    bytes.f32(lod.maximum_geometric_error);
  }
  bytes.u64(source.materials.size());
  for (const auto &material : source.materials) {
    const auto packed = materials::v1::pack_pbr_material_v1(material);
    append_material(bytes, packed.material);
  }
  bytes.u64(source.texture_pages.size());
  for (const TexturePageSourceV1 &page : source.texture_pages) {
    bytes.u32(page.virtual_page_id);
    bytes.u16(page.mip_level);
    bytes.u16(page.flags);
    bytes.u32(page.width);
    bytes.u32(page.height);
    bytes.u32(page.format);
    bytes.digest(page.payload_digest);
    bytes.u64(page.rgba8.size());
    bytes.append(page.rgba8);
  }
  return sha256_v1(bytes.data);
}

[[nodiscard]] bool read_material(Reader reader, std::size_t base,
                                 materials::v1::PackedPbrMaterialGpuV1 &out) {
  std::size_t cursor = base;
  auto u32 = [&](std::uint32_t &value) {
    const bool ok = reader.u32(cursor, value);
    cursor += 4U;
    return ok;
  };
  auto f32 = [&](float &value) {
    const bool ok = reader.f32(cursor, value);
    cursor += 4U;
    return ok;
  };
  if (!u32(out.feature_flags) || !u32(out.alpha_mode) ||
      !u32(out.double_sided) || !u32(out.reserved0)) return false;
  for (float &v : out.base_color) if (!f32(v)) return false;
  for (float &v : out.emissive_and_strength) if (!f32(v)) return false;
  for (float &v : out.metallic_roughness_normal_occlusion)
    if (!f32(v)) return false;
  for (float &v : out.transmission_clearcoat_roughness_subsurface)
    if (!f32(v)) return false;
  for (float &v : out.alpha_and_reserved) if (!f32(v)) return false;
  for (std::uint32_t &v : out.texture_page_ids) if (!u32(v)) return false;
  return cursor == base + sizeof(out);
}

[[nodiscard]] bool read_vertex(Reader reader, std::size_t base,
                               PackedVertexGpuV1 &out) {
  std::size_t cursor = base;
  auto f32 = [&](float &value) {
    const bool ok = reader.f32(cursor, value);
    cursor += 4U;
    return ok;
  };
  auto u32 = [&](std::uint32_t &value) {
    const bool ok = reader.u32(cursor, value);
    cursor += 4U;
    return ok;
  };
  for (float &v : out.position) if (!f32(v)) return false;
  for (float &v : out.normal) if (!f32(v)) return false;
  for (float &v : out.tangent) if (!f32(v)) return false;
  for (float &v : out.uv_and_reserved) if (!f32(v)) return false;
  for (std::uint32_t &v : out.dimensional_semantics) if (!u32(v)) return false;
  for (float &v : out.dimensional_values) if (!f32(v)) return false;
  return cursor == base + sizeof(out);
}

[[nodiscard]] bool read_meshlet(Reader reader, std::size_t base,
                                PackedMeshletGpuV1 &out) {
  std::size_t cursor = base;
  auto u32 = [&](std::uint32_t &value) {
    const bool ok = reader.u32(cursor, value);
    cursor += 4U;
    return ok;
  };
  auto f32 = [&](float &value) {
    const bool ok = reader.f32(cursor, value);
    cursor += 4U;
    return ok;
  };
  if (!u32(out.first_index) || !u32(out.index_count) ||
      !u32(out.minimum_vertex) || !u32(out.maximum_vertex) ||
      !u32(out.lod_level) || !u32(out.material_index) || !u32(out.flags) ||
      !u32(out.reserved0)) return false;
  for (float &v : out.bounding_sphere) if (!f32(v)) return false;
  for (float &v : out.aabb_min_and_error) if (!f32(v)) return false;
  for (float &v : out.aabb_max_and_reserved) if (!f32(v)) return false;
  return cursor == base + sizeof(out);
}

[[nodiscard]] bool read_page(Reader reader, std::size_t base,
                             PackedTexturePageGpuV1 &out) {
  std::size_t cursor = base;
  auto u32 = [&](std::uint32_t &value) {
    const bool ok = reader.u32(cursor, value);
    cursor += 4U;
    return ok;
  };
  auto u64 = [&](std::uint64_t &value) {
    const bool ok = reader.u64(cursor, value);
    cursor += 8U;
    return ok;
  };
  if (!u32(out.virtual_page_id) || !u32(out.mip_level) || !u32(out.width) ||
      !u32(out.height) || !u32(out.format) || !u32(out.flags) ||
      !u32(out.reserved0) || !u32(out.reserved1) ||
      !u64(out.payload_offset) || !u64(out.encoded_bytes) ||
      !u64(out.decoded_bytes) || !reader.digest(cursor, out.payload_digest))
    return false;
  cursor += kDigestBytesV1;
  if (!u64(out.reserved2)) return false;
  return cursor == base + sizeof(out);
}

struct ParsedSection final {
  SectionKind kind{};
  std::uint32_t alignment{};
  std::uint64_t offset{};
  std::uint64_t encoded_bytes{};
  std::uint64_t decoded_bytes{};
  std::uint32_t count{};
  std::uint32_t stride{};
  Digest256V1 digest{};
};

void hash_byte(std::uint64_t &hash, std::uint8_t value) noexcept {
  hash ^= value;
  hash *= kHashPrime;
}

template <typename T>
void hash_integer(std::uint64_t &hash, T value) noexcept {
  using Raw = std::remove_cv_t<T>;
  if constexpr (std::is_same_v<Raw, bool>) {
    hash_byte(hash, value ? 1U : 0U);
  } else {
    using Unsigned = std::make_unsigned_t<Raw>;
    std::uint64_t bits =
        static_cast<std::uint64_t>(static_cast<Unsigned>(value));
    for (std::size_t byte = 0U; byte < sizeof(Raw); ++byte) {
      hash_byte(hash, static_cast<std::uint8_t>(bits & UINT64_C(0xff)));
      bits >>= 8U;
    }
  }
}

[[nodiscard]] std::uint64_t plan_digest_impl(
    const quality::adaptive::v1::PresentationPlanV1 &plan) noexcept {
  std::uint64_t hash = kHashOffset;
  hash_integer(hash, plan.contract_version);
  hash_integer(hash, plan.plan_generation);
  hash_integer(hash, static_cast<std::uint8_t>(plan.path));
  hash_integer(hash, static_cast<std::uint8_t>(plan.reason));
  hash_integer(hash, plan.resolution_scale_permyriad);
  hash_integer(hash, plan.render_width);
  hash_integer(hash, plan.render_height);
  hash_integer(hash, plan.geometry_detail_per_record);
  hash_integer(hash, plan.geometry_byte_budget);
  hash_integer(hash, plan.texture_byte_budget);
  hash_integer(hash, plan.lighting_samples_per_pixel);
  hash_integer(hash, plan.shadow_samples_per_pixel);
  hash_integer(hash, plan.shadow_byte_budget);
  hash_integer(hash, plan.volumetric_samples_per_pixel);
  hash_integer(hash, plan.temporal_history_frames);
  hash_integer(hash, plan.temporal_byte_budget);
  hash_integer(hash, plan.particles_per_emitter);
  hash_integer(hash, plan.presentation_hz);
  hash_integer(hash, plan.frame_interval_ns);
  hash_integer(hash, plan.frame_deadline_ns);
  hash_integer(hash, plan.refinement_period_frames);
  hash_integer(hash, plan.streaming_resident_chunks);
  hash_integer(hash, plan.streaming_byte_budget);
  hash_integer(hash, plan.streaming_chunk_bytes);
  hash_integer(hash, plan.streaming_upload_bytes_per_frame);
  hash_integer(hash, plan.reserved_memory_headroom_bytes);
  hash_integer(hash, plan.presentation_memory_budget);
  hash_integer(hash, plan.chunked_refinement);
  hash_integer(hash, plan.graceful_cpu_fallback);
  hash_integer(hash, plan.preserve_critical_cue_geometry);
  hash_integer(hash, plan.patterned_critical_signals);
  hash_integer(hash, plan.text_equivalents);
  hash_integer(hash, plan.reduced_motion);
  hash_integer(hash, plan.photosensitive_mode);
  hash_integer(hash, plan.minimum_critical_cue_pixels);
  hash_integer(hash, plan.full_identical_game);
  hash_integer(hash, plan.canonical_simulation_unchanged);
  hash_integer(hash, plan.topology_and_actor_count_unchanged);
  hash_integer(hash, plan.legal_intents_ai_physics_unchanged);
  hash_integer(hash, plan.save_replay_unchanged);
  return hash;
}

[[nodiscard]] std::uint64_t adaptive_receipt_digest_impl(
    const quality::adaptive::v1::AdaptiveQualityReceiptV1 &receipt) noexcept {
  std::uint64_t hash = kHashOffset;
  hash_integer(hash, receipt.contract_version);
  hash_integer(hash, receipt.request_id);
  hash_integer(hash, receipt.canonical_gameplay_digest);
  hash_integer(hash, receipt.capability_receipt_hash);
  hash_integer(hash, receipt.memory_receipt_hash);
  hash_integer(hash, receipt.lpal_authentication_digest);
  hash_integer(hash, receipt.device_generation);
  hash_integer(hash, receipt.timing_window_hash);
  hash_integer(hash, receipt.input_requirements_hash);
  hash_integer(hash, receipt.event_digest);
  hash_integer(hash, receipt.plan_digest);
  hash_integer(hash, receipt.noncanonical_presentation_only);
  return hash;
}

[[nodiscard]] const ParsedSection *find_section(
    const std::array<ParsedSection, kSectionCount> &sections,
    SectionKind kind) noexcept {
  const auto found = std::find_if(
      sections.begin(), sections.end(),
      [kind](const ParsedSection &section) { return section.kind == kind; });
  return found == sections.end() ? nullptr : &*found;
}

[[nodiscard]] bool valid_plan(
    const platform::lpal::CapabilityReceiptV1 &capability,
    const quality::adaptive::v1::AuthenticatedLpalReceiptV1 &lpal,
    const quality::adaptive::v1::AdaptiveRenderQualityPolicyV1 &policy,
    const quality::adaptive::v1::PresentationPlanV1 &plan,
    const quality::adaptive::v1::AdaptiveQualityReceiptV1 &receipt) noexcept {
  using namespace quality::adaptive::v1;
  const platform::lpal::CapabilityValidationV1 capability_validation =
      platform::lpal::validate_capability_receipt_v1(capability);
  if (!capability_validation.ok() ||
      lpal.contract_version != kAdaptiveRenderQualityContractV1 ||
      !lpal.capability_validation.ok() ||
      lpal.capability_validation.receipt_hash !=
          capability_validation.receipt_hash ||
      receipt.capability_receipt_hash != capability_validation.receipt_hash ||
      lpal.memory_receipt_hash == 0U ||
      lpal.memory_receipt_hash != receipt.memory_receipt_hash ||
      lpal.memory_receipt_hash !=
          hash_memory_receipt_v1(lpal.memory_budget, lpal.memory) ||
      lpal.authentication_digest == 0U ||
      lpal.authentication_digest != receipt.lpal_authentication_digest ||
      capability.device_generation != lpal.device_generation ||
      lpal.device_generation != receipt.device_generation ||
      lpal.memory_budget.host_bytes == 0U ||
      lpal.memory.host_reserved > lpal.memory_budget.host_bytes ||
      lpal.memory.host_peak > lpal.memory_budget.host_bytes ||
      lpal.memory.host_peak < lpal.memory.host_reserved ||
      lpal.memory.device_reserved > lpal.memory_budget.device_bytes ||
      lpal.memory.device_peak > lpal.memory_budget.device_bytes ||
      lpal.memory.device_peak < lpal.memory.device_reserved) {
    return false;
  }
  if (capability.backend == platform::lpal::BackendV1::Vulkan &&
      (lpal.memory_budget.device_bytes == 0U ||
       lpal.memory_budget.device_bytes > capability.device_local_budget_bytes ||
       lpal.memory_budget.host_bytes > capability.host_visible_budget_bytes)) {
    return false;
  }
  std::uint64_t planned_memory{};
  if (!checked_add(plan.geometry_byte_budget, plan.texture_byte_budget,
                   planned_memory) ||
      !checked_add(planned_memory, plan.shadow_byte_budget, planned_memory) ||
      !checked_add(planned_memory, plan.temporal_byte_budget, planned_memory) ||
      !checked_add(planned_memory, plan.streaming_byte_budget, planned_memory)) {
    return false;
  }
  return plan.contract_version == kAdaptiveRenderQualityContractV1 &&
         policy.initialized() &&
         policy.committed_generation() == plan.plan_generation &&
         policy.committed_plan_digest() == receipt.plan_digest &&
         receipt.contract_version == kAdaptiveRenderQualityContractV1 &&
         plan.plan_generation != 0U && receipt.request_id != 0U &&
         receipt.canonical_gameplay_digest != 0U &&
         receipt.plan_digest != 0U && receipt.receipt_digest != 0U &&
         receipt.timing_window_hash != 0U &&
         receipt.input_requirements_hash != 0U &&
         receipt.receipt_digest == adaptive_receipt_digest_impl(receipt) &&
         receipt.plan_digest == plan_digest_impl(plan) &&
         receipt.noncanonical_presentation_only &&
         (plan.path == PresentationPathV1::ScalarCpu ||
          plan.path == PresentationPathV1::VulkanCandidate) &&
         plan.geometry_byte_budget != 0U && plan.texture_byte_budget != 0U &&
         plan.streaming_byte_budget != 0U && plan.streaming_chunk_bytes != 0U &&
         plan.streaming_upload_bytes_per_frame != 0U &&
         plan.streaming_resident_chunks != 0U && plan.frame_deadline_ns != 0U &&
         plan.refinement_period_frames != 0U && plan.chunked_refinement &&
         plan.streaming_upload_bytes_per_frame <= plan.streaming_byte_budget &&
         plan.presentation_memory_budget != 0U &&
         planned_memory <= plan.presentation_memory_budget &&
         ((plan.path == PresentationPathV1::VulkanCandidate &&
           capability.backend == platform::lpal::BackendV1::Vulkan &&
           lpal.device_state == platform::lpal::DeviceStateV1::Ready) ||
          (plan.path == PresentationPathV1::ScalarCpu &&
           (lpal.device_state == platform::lpal::DeviceStateV1::CpuSafe ||
            lpal.device_state == platform::lpal::DeviceStateV1::Ready ||
            lpal.device_state == platform::lpal::DeviceStateV1::Lost))) &&
         plan.graceful_cpu_fallback && plan.full_identical_game &&
         plan.canonical_simulation_unchanged &&
         plan.topology_and_actor_count_unchanged &&
         plan.legal_intents_ai_physics_unchanged && plan.save_replay_unchanged;
}

} // namespace

bool Digest256V1::empty() const noexcept {
  return std::all_of(bytes.begin(), bytes.end(),
                     [](std::uint8_t byte) { return byte == 0U; });
}

Digest256V1 sha256_v1(std::span<const std::byte> bytes) noexcept {
  Sha256 hash{};
  hash.update(bytes);
  return hash.finish();
}

Digest256V1 compute_source_digest_v1(const MeshSourceV1 &source) noexcept {
  try {
    return compute_source_digest_impl(source);
  } catch (...) {
    return {};
  }
}

std::uint64_t compute_presentation_plan_digest_v1(
    const quality::adaptive::v1::PresentationPlanV1 &plan) noexcept {
  return plan_digest_impl(plan);
}

std::uint64_t compute_adaptive_receipt_digest_v1(
    const quality::adaptive::v1::AdaptiveQualityReceiptV1 &receipt) noexcept {
  return adaptive_receipt_digest_impl(receipt);
}

CookResultV1 cook_mesh_asset_v1(const MeshSourceV1 &source,
                                const AssetUnitLimitsV1 &limits,
                                CancellationViewV1 cancellation) noexcept {
  CookResultV1 result{};
  try {
    result.error = validate_limits(limits);
    if (result.error != AssetErrorV1::None) return result;
    if (cancellation.cancelled()) {
      result.error = AssetErrorV1::Cancelled;
      return result;
    }
    result.error = validate_source(source, limits, cancellation);
    if (result.error != AssetErrorV1::None) return result;
    if (compute_source_digest_impl(source) != source.provenance.source_digest) {
      result.error = AssetErrorV1::DigestMismatch;
      return result;
    }

    std::vector<materials::v1::PackedPbrMaterialGpuV1> materials{};
    materials.reserve(source.materials.size());
    for (const auto &material : source.materials) {
      materials.push_back(materials::v1::pack_pbr_material_v1(material).material);
    }
    std::vector<PackedVertexGpuV1> vertices{};
    vertices.reserve(source.vertices.size());
    for (const SourceVertexV1 &vertex : source.vertices) {
      if (cancellation.cancelled()) {
        result.error = AssetErrorV1::Cancelled;
        return result;
      }
      vertices.push_back(pack_vertex(vertex));
    }
    std::vector<PackedMeshletGpuV1> meshlets{};
    result.error = build_meshlets(source, limits, meshlets, cancellation);
    if (result.error != AssetErrorV1::None) return result;

    Section provenance{.kind = SectionKind::Provenance,
                       .alignment = 16U,
                       .count = 1U,
                       .stride = 0U};
    provenance.payload.u32(kProvenanceSchema);
    provenance.payload.u32(
        static_cast<std::uint32_t>(source.provenance.tool_id.size()));
    provenance.payload.u32(
        static_cast<std::uint32_t>(source.provenance.tool_version.size()));
    provenance.payload.u32(
        static_cast<std::uint32_t>(source.provenance.source_uri.size()));
    provenance.payload.u32(
        static_cast<std::uint32_t>(source.provenance.license_id.size()));
    provenance.payload.u32(0U);
    provenance.payload.digest(source.provenance.tool_binary_digest);
    provenance.payload.digest(source.provenance.settings_digest);
    provenance.payload.string(source.provenance.tool_id);
    provenance.payload.string(source.provenance.tool_version);
    provenance.payload.string(source.provenance.source_uri);
    provenance.payload.string(source.provenance.license_id);
    provenance.decoded_bytes = provenance.payload.data.size();

    Section material_section{.kind = SectionKind::Materials,
                             .alignment = 16U,
                             .count = static_cast<std::uint32_t>(materials.size()),
                             .stride = sizeof(materials::v1::PackedPbrMaterialGpuV1)};
    for (const auto &material : materials)
      append_material(material_section.payload, material);
    material_section.decoded_bytes = material_section.payload.data.size();

    Section vertex_section{.kind = SectionKind::Vertices,
                           .alignment = 16U,
                           .count = static_cast<std::uint32_t>(vertices.size()),
                           .stride = sizeof(PackedVertexGpuV1)};
    for (const auto &vertex : vertices) append_vertex(vertex_section.payload, vertex);
    vertex_section.decoded_bytes = vertex_section.payload.data.size();

    Section index_section{.kind = SectionKind::Indices,
                          .alignment = 16U,
                          .count = static_cast<std::uint32_t>(source.indices.size()),
                          .stride = sizeof(std::uint32_t)};
    for (std::uint32_t index : source.indices) index_section.payload.u32(index);
    index_section.decoded_bytes = index_section.payload.data.size();

    Section meshlet_section{.kind = SectionKind::Meshlets,
                            .alignment = 16U,
                            .count = static_cast<std::uint32_t>(meshlets.size()),
                            .stride = sizeof(PackedMeshletGpuV1)};
    for (const auto &meshlet : meshlets)
      append_meshlet(meshlet_section.payload, meshlet);
    meshlet_section.decoded_bytes = meshlet_section.payload.data.size();

    Section page_payload{.kind = SectionKind::TexturePayload,
                         .alignment = 16U,
                         .count = static_cast<std::uint32_t>(source.texture_pages.size()),
                         .stride = 0U};
    std::vector<PackedTexturePageGpuV1> pages{};
    pages.reserve(source.texture_pages.size());
    std::uint64_t decoded_texture_bytes{};
    for (const TexturePageSourceV1 &source_page : source.texture_pages) {
      page_payload.payload.pad(4U);
      PackedTexturePageGpuV1 page{};
      page.virtual_page_id = source_page.virtual_page_id;
      page.mip_level = source_page.mip_level;
      page.width = source_page.width;
      page.height = source_page.height;
      page.format = source_page.format;
      page.flags = source_page.flags;
      page.payload_offset = page_payload.payload.data.size();
      page.encoded_bytes = source_page.rgba8.size();
      page.decoded_bytes = source_page.rgba8.size();
      page.payload_digest = source_page.payload_digest;
      page_payload.payload.append(source_page.rgba8);
      decoded_texture_bytes += source_page.rgba8.size();
      pages.push_back(page);
    }
    page_payload.decoded_bytes = decoded_texture_bytes;

    Section page_directory{.kind = SectionKind::TextureDirectory,
                           .alignment = 16U,
                           .count = static_cast<std::uint32_t>(pages.size()),
                           .stride = sizeof(PackedTexturePageGpuV1)};
    for (const auto &page : pages) append_page(page_directory.payload, page);
    page_directory.decoded_bytes = page_directory.payload.data.size();

    std::array<Section, kSectionCount> sections{
        std::move(provenance), std::move(material_section),
        std::move(vertex_section), std::move(index_section),
        std::move(meshlet_section), std::move(page_directory),
        std::move(page_payload)};

    Bytes file{};
    file.data.resize(kFirstSectionOffset, std::byte{0});
    std::copy(kMagic.begin(), kMagic.end(), file.data.begin());
    set_u32(file.data, 8U, kCookedAssetContractV1);
    set_u32(file.data, 12U, kHeaderBytes);
    set_u64(file.data, 24U, kHeaderBytes);
    set_u32(file.data, 32U, kSectionCount);
    set_u32(file.data, 36U, 0U);
    set_u32(file.data, 40U, source.dimension_count);
    set_u32(file.data, 44U, static_cast<std::uint32_t>(materials.size()));
    set_u32(file.data, 48U, static_cast<std::uint32_t>(vertices.size()));
    set_u32(file.data, 52U, static_cast<std::uint32_t>(source.indices.size()));
    set_u32(file.data, 56U, static_cast<std::uint32_t>(meshlets.size()));
    set_u32(file.data, 60U, static_cast<std::uint32_t>(pages.size()));
    set_digest(file.data, kSourceDigestOffset, source.provenance.source_digest);

    for (std::size_t index = 0U; index < sections.size(); ++index) {
      if (cancellation.cancelled()) {
        result.error = AssetErrorV1::Cancelled;
        return result;
      }
      file.pad(sections[index].alignment);
      sections[index].offset = file.data.size();
      sections[index].digest = sha256_v1(sections[index].payload.data);
      file.append(sections[index].payload.data);
      const std::size_t descriptor =
          kHeaderBytes + index * kSectionDescriptorBytes;
      set_u32(file.data, descriptor,
              static_cast<std::uint32_t>(sections[index].kind));
      set_u32(file.data, descriptor + 4U, sections[index].alignment);
      set_u64(file.data, descriptor + 8U, sections[index].offset);
      set_u64(file.data, descriptor + 16U,
              sections[index].payload.data.size());
      set_u64(file.data, descriptor + 24U, sections[index].decoded_bytes);
      set_u32(file.data, descriptor + 32U, sections[index].count);
      set_u32(file.data, descriptor + 36U, sections[index].stride);
      set_digest(file.data, descriptor + 40U, sections[index].digest);
    }
    if (file.data.size() > limits.maximum_encoded_bytes) {
      result.error = AssetErrorV1::SizeLimitExceeded;
      return result;
    }
    set_u64(file.data, 16U, file.data.size());
    const Digest256V1 asset_digest =
        sha256_with_zeroed_asset_digest(file.data);
    set_digest(file.data, kAssetDigestOffset, asset_digest);
    if (cancellation.cancelled()) {
      result.error = AssetErrorV1::Cancelled;
      return result;
    }
    result.bytes = std::move(file.data);
    result.receipt.source_digest = source.provenance.source_digest;
    result.receipt.settings_digest = source.provenance.settings_digest;
    result.receipt.asset_digest = asset_digest;
    result.receipt.encoded_bytes = result.bytes.size();
    result.receipt.decoded_texture_bytes = decoded_texture_bytes;
    result.receipt.vertex_count = static_cast<std::uint32_t>(vertices.size());
    result.receipt.index_count =
        static_cast<std::uint32_t>(source.indices.size());
    result.receipt.meshlet_count =
        static_cast<std::uint32_t>(meshlets.size());
    result.receipt.material_count =
        static_cast<std::uint32_t>(materials.size());
    result.receipt.texture_page_count = static_cast<std::uint32_t>(pages.size());
    result.receipt.deterministic_cook = true;
    result.receipt.cpu_decode_available = true;
    result.receipt.conventional_indexed_fallback = true;
    result.receipt.presentation_only = true;
    return result;
  } catch (const std::bad_alloc &) {
    result = {};
    result.error = AssetErrorV1::AllocationFailed;
    return result;
  } catch (...) {
    result = {};
    result.error = AssetErrorV1::InvalidArgument;
    return result;
  }
}

std::span<const std::byte>
ParsedAssetV1::decoded_page(std::uint32_t virtual_page_id) const noexcept {
  const auto found = std::find_if(
      texture_pages.begin(), texture_pages.end(),
      [virtual_page_id](const PackedTexturePageGpuV1 &page) {
        return page.virtual_page_id == virtual_page_id;
      });
  if (found == texture_pages.end() ||
      found->payload_offset > decoded_texture_payload.size() ||
      found->decoded_bytes >
          decoded_texture_payload.size() - found->payload_offset) {
    return {};
  }
  return std::span<const std::byte>(decoded_texture_payload)
      .subspan(static_cast<std::size_t>(found->payload_offset),
               static_cast<std::size_t>(found->decoded_bytes));
}

ParseResultV1 parse_cooked_asset_v1(std::span<const std::byte> bytes,
                                    const AssetUnitLimitsV1 &limits,
                                    CancellationViewV1 cancellation) noexcept {
  ParseResultV1 result{};
  try {
    result.error = validate_limits(limits);
    if (result.error != AssetErrorV1::None) return result;
    if (cancellation.cancelled()) {
      result.error = AssetErrorV1::Cancelled;
      return result;
    }
    if (bytes.size() < kFirstSectionOffset ||
        bytes.size() > limits.maximum_encoded_bytes) {
      result.error = AssetErrorV1::SizeLimitExceeded;
      return result;
    }
    if (!std::equal(kMagic.begin(), kMagic.end(), bytes.begin())) {
      result.error = AssetErrorV1::InvalidVersion;
      return result;
    }
    Reader reader(bytes);
    std::uint32_t version{};
    std::uint32_t header_bytes{};
    std::uint64_t file_bytes{};
    std::uint64_t table_offset{};
    std::uint32_t section_count{};
    std::uint32_t flags{};
    std::uint32_t dimension_count{};
    std::uint32_t material_count{};
    std::uint32_t vertex_count{};
    std::uint32_t index_count{};
    std::uint32_t meshlet_count{};
    std::uint32_t page_count{};
    Digest256V1 asset_digest{};
    Digest256V1 source_digest{};
    if (!reader.u32(8U, version) || !reader.u32(12U, header_bytes) ||
        !reader.u64(16U, file_bytes) || !reader.u64(24U, table_offset) ||
        !reader.u32(32U, section_count) || !reader.u32(36U, flags) ||
        !reader.u32(40U, dimension_count) ||
        !reader.u32(44U, material_count) ||
        !reader.u32(48U, vertex_count) || !reader.u32(52U, index_count) ||
        !reader.u32(56U, meshlet_count) || !reader.u32(60U, page_count) ||
        !reader.digest(kAssetDigestOffset, asset_digest) ||
        !reader.digest(kSourceDigestOffset, source_digest)) {
      result.error = AssetErrorV1::InvalidOffset;
      return result;
    }
    if (version != kCookedAssetContractV1 || header_bytes != kHeaderBytes ||
        table_offset != kHeaderBytes || section_count != kSectionCount ||
        flags != 0U) {
      result.error = AssetErrorV1::InvalidVersion;
      return result;
    }
    if (file_bytes != bytes.size() || dimension_count < 4U ||
        dimension_count > 12U || asset_digest.empty() ||
        source_digest.empty()) {
      result.error = AssetErrorV1::InvalidArgument;
      return result;
    }
    if (material_count == 0U || vertex_count == 0U || index_count == 0U ||
        meshlet_count == 0U || material_count > limits.maximum_materials ||
        vertex_count > limits.maximum_vertices ||
        index_count > limits.maximum_indices ||
        meshlet_count > limits.maximum_meshlets ||
        page_count > limits.maximum_texture_pages) {
      result.error = AssetErrorV1::CountLimitExceeded;
      return result;
    }
    if (sha256_with_zeroed_asset_digest(bytes) != asset_digest) {
      result.error = AssetErrorV1::DigestMismatch;
      return result;
    }

    std::array<ParsedSection, kSectionCount> sections{};
    for (std::size_t index = 0U; index < sections.size(); ++index) {
      if (cancellation.cancelled()) {
        result.error = AssetErrorV1::Cancelled;
        return result;
      }
      const std::size_t base = kHeaderBytes + index * kSectionDescriptorBytes;
      std::uint32_t kind{};
      std::uint64_t reserved{};
      if (!reader.u32(base, kind) ||
          !reader.u32(base + 4U, sections[index].alignment) ||
          !reader.u64(base + 8U, sections[index].offset) ||
          !reader.u64(base + 16U, sections[index].encoded_bytes) ||
          !reader.u64(base + 24U, sections[index].decoded_bytes) ||
          !reader.u32(base + 32U, sections[index].count) ||
          !reader.u32(base + 36U, sections[index].stride) ||
          !reader.digest(base + 40U, sections[index].digest) ||
          !reader.u64(base + 72U, reserved)) {
        result.error = AssetErrorV1::InvalidOffset;
        return result;
      }
      sections[index].kind = static_cast<SectionKind>(kind);
      if (kind != index + 1U || reserved != 0U ||
          sections[index].alignment != 16U ||
          (sections[index].offset % sections[index].alignment) != 0U) {
        result.error = reserved != 0U ? AssetErrorV1::InvalidArgument
                                     : AssetErrorV1::MisalignedSection;
        return result;
      }
      std::uint64_t end{};
      if (sections[index].offset < kFirstSectionOffset ||
          !checked_add(sections[index].offset,
                       sections[index].encoded_bytes, end) ||
          end > bytes.size()) {
        result.error = AssetErrorV1::InvalidOffset;
        return result;
      }
      if (index != 0U) {
        std::uint64_t previous_end{};
        static_cast<void>(checked_add(sections[index - 1U].offset,
                                      sections[index - 1U].encoded_bytes,
                                      previous_end));
        if (sections[index].offset < previous_end) {
          result.error = AssetErrorV1::SectionAlias;
          return result;
        }
        if (!all_zero(bytes.subspan(static_cast<std::size_t>(previous_end),
                                    static_cast<std::size_t>(
                                        sections[index].offset - previous_end)))) {
          result.error = AssetErrorV1::InvalidOffset;
          return result;
        }
      } else if (!all_zero(bytes.subspan(
                     kFirstSectionOffset,
                     static_cast<std::size_t>(sections[index].offset -
                                              kFirstSectionOffset)))) {
        result.error = AssetErrorV1::InvalidOffset;
        return result;
      }
      const auto payload = bytes.subspan(
          static_cast<std::size_t>(sections[index].offset),
          static_cast<std::size_t>(sections[index].encoded_bytes));
      if (sha256_v1(payload) != sections[index].digest) {
        result.error = AssetErrorV1::DigestMismatch;
        return result;
      }
    }
    const auto &last = sections.back();
    if (last.offset + last.encoded_bytes != bytes.size()) {
      result.error = AssetErrorV1::InvalidOffset;
      return result;
    }

    const ParsedSection *provenance =
        find_section(sections, SectionKind::Provenance);
    const ParsedSection *materials = find_section(sections, SectionKind::Materials);
    const ParsedSection *vertices = find_section(sections, SectionKind::Vertices);
    const ParsedSection *indices = find_section(sections, SectionKind::Indices);
    const ParsedSection *meshlets = find_section(sections, SectionKind::Meshlets);
    const ParsedSection *page_directory =
        find_section(sections, SectionKind::TextureDirectory);
    const ParsedSection *page_payload =
        find_section(sections, SectionKind::TexturePayload);
    if (provenance == nullptr || materials == nullptr || vertices == nullptr ||
        indices == nullptr || meshlets == nullptr || page_directory == nullptr ||
        page_payload == nullptr) {
      result.error = AssetErrorV1::InvalidArgument;
      return result;
    }
    const auto exact_section = [](const ParsedSection &section,
                                  std::uint32_t count,
                                  std::uint32_t stride) noexcept {
      std::uint64_t expected{};
      return section.count == count && section.stride == stride &&
             checked_multiply<std::uint64_t>(count, stride, expected) &&
             section.encoded_bytes == expected &&
             section.decoded_bytes == expected;
    };
    if (!exact_section(*materials, material_count,
                       sizeof(materials::v1::PackedPbrMaterialGpuV1)) ||
        !exact_section(*vertices, vertex_count, sizeof(PackedVertexGpuV1)) ||
        !exact_section(*indices, index_count, sizeof(std::uint32_t)) ||
        !exact_section(*meshlets, meshlet_count, sizeof(PackedMeshletGpuV1)) ||
        !exact_section(*page_directory, page_count,
                       sizeof(PackedTexturePageGpuV1)) ||
        provenance->count != 1U || provenance->stride != 0U ||
        provenance->decoded_bytes != provenance->encoded_bytes ||
        page_payload->count != page_count || page_payload->stride != 0U ||
        page_payload->decoded_bytes > limits.maximum_decoded_texture_bytes) {
      result.error = AssetErrorV1::CountLimitExceeded;
      return result;
    }

    ParsedAssetV1 candidate{};
    candidate.asset_digest = asset_digest;
    candidate.dimension_count = dimension_count;
    Reader provenance_reader(bytes.subspan(
        static_cast<std::size_t>(provenance->offset),
        static_cast<std::size_t>(provenance->encoded_bytes)));
    std::uint32_t provenance_schema{};
    std::array<std::uint32_t, 4> lengths{};
    std::uint32_t reserved{};
    if (!provenance_reader.u32(0U, provenance_schema) ||
        !provenance_reader.u32(4U, lengths[0]) ||
        !provenance_reader.u32(8U, lengths[1]) ||
        !provenance_reader.u32(12U, lengths[2]) ||
        !provenance_reader.u32(16U, lengths[3]) ||
        !provenance_reader.u32(20U, reserved) || provenance_schema != 1U ||
        reserved != 0U ||
        !provenance_reader.digest(24U,
                                  candidate.provenance.tool_binary_digest) ||
        !provenance_reader.digest(56U, candidate.provenance.settings_digest) ||
        candidate.provenance.tool_binary_digest.empty() ||
        candidate.provenance.settings_digest.empty()) {
      result.error = AssetErrorV1::InvalidProvenance;
      return result;
    }
    std::uint64_t string_total{};
    for (std::uint32_t length : lengths) {
      if (length == 0U || length > kMaximumStringBytes ||
          !checked_add<std::uint64_t>(string_total, length, string_total)) {
        result.error = AssetErrorV1::InvalidUtf8;
        return result;
      }
    }
    if (88U + string_total != provenance->encoded_bytes) {
      result.error = AssetErrorV1::InvalidOffset;
      return result;
    }
    std::size_t string_cursor = 88U;
    std::array<std::string *, 4> destinations{
        &candidate.provenance.tool_id, &candidate.provenance.tool_version,
        &candidate.provenance.source_uri, &candidate.provenance.license_id};
    for (std::size_t index = 0U; index < lengths.size(); ++index) {
      const auto value = provenance_reader.slice(string_cursor, lengths[index]);
      destinations[index]->assign(
          reinterpret_cast<const char *>(value.data()), value.size());
      if (!valid_utf8(*destinations[index])) {
        result.error = AssetErrorV1::InvalidUtf8;
        return result;
      }
      string_cursor += lengths[index];
    }
    candidate.provenance.source_digest = source_digest;

    Reader material_reader(bytes.subspan(
        static_cast<std::size_t>(materials->offset),
        static_cast<std::size_t>(materials->encoded_bytes)));
    candidate.materials.resize(material_count);
    for (std::size_t index = 0U; index < candidate.materials.size(); ++index) {
      if (!read_material(material_reader, index * sizeof(candidate.materials[0]),
                         candidate.materials[index]) ||
          materials::v1::validate_packed_pbr_material_v1(
              candidate.materials[index]) !=
              materials::v1::MaterialErrorV1::None) {
        result.error = AssetErrorV1::InvalidMaterial;
        return result;
      }
    }

    Reader vertex_reader(bytes.subspan(
        static_cast<std::size_t>(vertices->offset),
        static_cast<std::size_t>(vertices->encoded_bytes)));
    candidate.vertices.resize(vertex_count);
    for (std::size_t index = 0U; index < candidate.vertices.size(); ++index) {
      auto &vertex = candidate.vertices[index];
      if (!read_vertex(vertex_reader, index * sizeof(vertex), vertex) ||
          !finite_array(vertex.position) || !finite_array(vertex.normal) ||
          !finite_array(vertex.tangent) ||
          !finite_array(vertex.uv_and_reserved) ||
          !finite_array(vertex.dimensional_values) || vertex.position[3] != 1.0F ||
          vertex.normal[3] != 0.0F || vertex.uv_and_reserved[2] != 0.0F ||
          vertex.uv_and_reserved[3] != 0.0F) {
        result.error = AssetErrorV1::NonFinite;
        return result;
      }
      const float normal_length =
          vertex.normal[0] * vertex.normal[0] +
          vertex.normal[1] * vertex.normal[1] +
          vertex.normal[2] * vertex.normal[2];
      if (!std::isfinite(normal_length) || normal_length < 0.25F ||
          normal_length > 2.25F ||
          (vertex.tangent[3] != -1.0F && vertex.tangent[3] != 1.0F)) {
        result.error = !std::isfinite(normal_length)
                           ? AssetErrorV1::NonFinite
                           : AssetErrorV1::InvalidGeometry;
        return result;
      }
      bool unused_seen = false;
      for (std::size_t channel = 0U;
           channel < kDimensionalChannelsPerVertexV1; ++channel) {
        const std::uint32_t packed = vertex.dimensional_semantics[channel];
        if ((packed & 0xffff0000U) != 0U) {
          result.error = AssetErrorV1::InvalidDimensionalChannel;
          return result;
        }
        const auto semantic =
            static_cast<DimensionalSemanticV1>(packed & 0xffU);
        const std::uint32_t coordinate = (packed >> 8U) & 0xffU;
        if (!valid_semantic(semantic) ||
            (semantic == DimensionalSemanticV1::Unused &&
             (coordinate != 0U || vertex.dimensional_values[channel] != 0.0F)) ||
            (semantic != DimensionalSemanticV1::Unused &&
             (unused_seen || coordinate >= dimension_count))) {
          result.error = AssetErrorV1::InvalidDimensionalChannel;
          return result;
        }
        unused_seen = unused_seen || semantic == DimensionalSemanticV1::Unused;
      }
    }

    Reader index_reader(bytes.subspan(static_cast<std::size_t>(indices->offset),
                                      static_cast<std::size_t>(indices->encoded_bytes)));
    candidate.indices.resize(index_count);
    for (std::size_t index = 0U; index < candidate.indices.size(); ++index) {
      if (!index_reader.u32(index * 4U, candidate.indices[index]) ||
          candidate.indices[index] >= candidate.vertices.size()) {
        result.error = AssetErrorV1::InvalidGeometry;
        return result;
      }
    }

    Reader meshlet_reader(bytes.subspan(
        static_cast<std::size_t>(meshlets->offset),
        static_cast<std::size_t>(meshlets->encoded_bytes)));
    candidate.meshlets.resize(meshlet_count);
    std::uint64_t expected_index = 0U;
    std::uint32_t previous_lod{};
    for (std::size_t index = 0U; index < candidate.meshlets.size(); ++index) {
      auto &meshlet = candidate.meshlets[index];
      if (!read_meshlet(meshlet_reader, index * sizeof(meshlet), meshlet) ||
          meshlet.first_index != expected_index || meshlet.index_count == 0U ||
          (meshlet.index_count % 3U) != 0U ||
          meshlet.index_count > kMaximumMeshletTrianglesV1 * 3U ||
          meshlet.minimum_vertex > meshlet.maximum_vertex ||
          meshlet.maximum_vertex >= vertex_count ||
          meshlet.material_index >= material_count || meshlet.flags != 0U ||
          meshlet.reserved0 != 0U || !finite_array(meshlet.bounding_sphere) ||
          !finite_array(meshlet.aabb_min_and_error) ||
          !finite_array(meshlet.aabb_max_and_reserved) ||
          meshlet.bounding_sphere[3] < 0.0F ||
          meshlet.aabb_min_and_error[3] < 0.0F ||
          meshlet.aabb_max_and_reserved[3] != 0.0F ||
          (index == 0U && meshlet.lod_level != 0U) ||
          (index != 0U &&
           (meshlet.lod_level < previous_lod ||
            meshlet.lod_level > previous_lod + 1U))) {
        result.error = AssetErrorV1::InvalidGeometry;
        return result;
      }
      std::uint64_t meshlet_end{};
      if (!checked_add<std::uint64_t>(expected_index, meshlet.index_count,
                                      meshlet_end) ||
          meshlet_end > candidate.indices.size()) {
        result.error = AssetErrorV1::InvalidGeometry;
        return result;
      }
      std::array<std::uint32_t, kMaximumMeshletVerticesV1> unique{};
      std::size_t unique_count{};
      std::uint32_t actual_min = std::numeric_limits<std::uint32_t>::max();
      std::uint32_t actual_max{};
      for (std::uint64_t at = expected_index; at < meshlet_end; ++at) {
        const std::uint32_t vertex = candidate.indices[static_cast<std::size_t>(at)];
        actual_min = std::min(actual_min, vertex);
        actual_max = std::max(actual_max, vertex);
        if (std::find(unique.begin(),
                      unique.begin() + static_cast<std::ptrdiff_t>(unique_count),
                      vertex) ==
            unique.begin() + static_cast<std::ptrdiff_t>(unique_count)) {
          if (unique_count == unique.size()) {
            result.error = AssetErrorV1::InvalidGeometry;
            return result;
          }
          unique[unique_count++] = vertex;
        }
        const auto &position = candidate.vertices[vertex].position;
        double distance_squared{};
        for (std::size_t axis = 0U; axis < 3U; ++axis) {
          if (meshlet.aabb_min_and_error[axis] >
                  meshlet.aabb_max_and_reserved[axis] ||
              position[axis] < meshlet.aabb_min_and_error[axis] ||
              position[axis] > meshlet.aabb_max_and_reserved[axis]) {
            result.error = AssetErrorV1::InvalidGeometry;
            return result;
          }
          const double delta = static_cast<double>(position[axis]) -
                               meshlet.bounding_sphere[axis];
          distance_squared += delta * delta;
        }
        const double radius = meshlet.bounding_sphere[3];
        const double tolerance =
            std::max(1.0, radius * radius) * 0.00001;
        if (distance_squared > radius * radius + tolerance) {
          result.error = AssetErrorV1::InvalidGeometry;
          return result;
        }
      }
      if (actual_min != meshlet.minimum_vertex || actual_max != meshlet.maximum_vertex) {
        result.error = AssetErrorV1::InvalidGeometry;
        return result;
      }
      expected_index = meshlet_end;
      previous_lod = meshlet.lod_level;
    }
    if (expected_index != candidate.indices.size()) {
      result.error = AssetErrorV1::InvalidGeometry;
      return result;
    }

    Reader page_reader(bytes.subspan(
        static_cast<std::size_t>(page_directory->offset),
        static_cast<std::size_t>(page_directory->encoded_bytes)));
    const auto encoded_page_bytes = bytes.subspan(
        static_cast<std::size_t>(page_payload->offset),
        static_cast<std::size_t>(page_payload->encoded_bytes));
    candidate.texture_pages.resize(page_count);
    candidate.decoded_texture_payload.assign(encoded_page_bytes.begin(),
                                              encoded_page_bytes.end());
    std::uint64_t previous_end{};
    std::uint64_t decoded_total{};
    for (std::size_t index = 0U; index < candidate.texture_pages.size(); ++index) {
      auto &page = candidate.texture_pages[index];
      if (!read_page(page_reader, index * sizeof(page), page) ||
          page.format != kRawRgba8TextureFormatV1 || page.width == 0U ||
          page.height == 0U || page.reserved0 != 0U || page.reserved1 != 0U ||
          page.reserved2 != 0U ||
          page.flags == 0U || (page.flags & ~kKnownTexturePageFlags) != 0U ||
          (page.flags & (page.flags - 1U)) != 0U ||
          page.payload_digest.empty() || page.encoded_bytes != page.decoded_bytes ||
          (page.payload_offset % 4U) != 0U || page.payload_offset < previous_end) {
        result.error = AssetErrorV1::InvalidTexture;
        return result;
      }
      for (std::size_t earlier = 0U; earlier < index; ++earlier) {
        if (candidate.texture_pages[earlier].virtual_page_id == page.virtual_page_id) {
          result.error = AssetErrorV1::InvalidTexture;
          return result;
        }
      }
      std::uint64_t pixels{};
      std::uint64_t expected_bytes{};
      std::uint64_t page_end{};
      if (!checked_multiply<std::uint64_t>(page.width, page.height, pixels) ||
          !checked_multiply<std::uint64_t>(pixels, 4U, expected_bytes) ||
          expected_bytes != page.decoded_bytes ||
          !checked_add(page.payload_offset, page.encoded_bytes, page_end) ||
          page_end > encoded_page_bytes.size() ||
          !checked_add(decoded_total, page.decoded_bytes, decoded_total) ||
          decoded_total > limits.maximum_decoded_texture_bytes) {
        result.error = AssetErrorV1::SizeLimitExceeded;
        return result;
      }
      if (!all_zero(encoded_page_bytes.subspan(
              static_cast<std::size_t>(previous_end),
              static_cast<std::size_t>(page.payload_offset - previous_end)))) {
        result.error = AssetErrorV1::InvalidOffset;
        return result;
      }
      const auto payload = encoded_page_bytes.subspan(
          static_cast<std::size_t>(page.payload_offset),
          static_cast<std::size_t>(page.encoded_bytes));
      if (sha256_v1(payload) != page.payload_digest) {
        result.error = AssetErrorV1::DigestMismatch;
        return result;
      }
      previous_end = page_end;
    }
    if (!all_zero(encoded_page_bytes.subspan(static_cast<std::size_t>(previous_end)))) {
      result.error = AssetErrorV1::InvalidOffset;
      return result;
    }
    if (decoded_total != page_payload->decoded_bytes) {
      result.error = AssetErrorV1::InvalidTexture;
      return result;
    }
    for (const auto &material : candidate.materials) {
      for (std::size_t slot = 0U; slot < material.texture_page_ids.size();
           ++slot) {
        const std::uint32_t page_id = material.texture_page_ids[slot];
        if (page_id != materials::v1::kNoTexturePageV1 &&
            candidate.decoded_page(page_id).empty()) {
          result.error = AssetErrorV1::InvalidTexture;
          return result;
        }
        if (page_id != materials::v1::kNoTexturePageV1) {
          const auto page = std::find_if(
              candidate.texture_pages.begin(), candidate.texture_pages.end(),
              [page_id](const PackedTexturePageGpuV1 &entry) {
                return entry.virtual_page_id == page_id;
              });
          if (page == candidate.texture_pages.end() ||
              page->flags != expected_page_flag(slot)) {
            result.error = AssetErrorV1::InvalidTexture;
            return result;
          }
        }
      }
    }
    if (cancellation.cancelled()) {
      result.error = AssetErrorV1::Cancelled;
      return result;
    }
    result.asset = std::move(candidate);
    result.receipt.asset_digest = asset_digest;
    result.receipt.source_digest = source_digest;
    result.receipt.admitted_encoded_bytes = bytes.size();
    result.receipt.admitted_decoded_texture_bytes = decoded_total;
    result.receipt.admitted_sections = kSectionCount;
    result.receipt.admitted_meshlets = meshlet_count;
    result.receipt.admitted_texture_pages = page_count;
    result.receipt.all_section_digests_verified = true;
    result.receipt.provenance_verified = true;
    result.receipt.cpu_decode_available = true;
    result.receipt.gpu_layouts_ready = true;
    result.receipt.presentation_only = true;
    return result;
  } catch (const std::bad_alloc &) {
    result = {};
    result.error = AssetErrorV1::AllocationFailed;
    return result;
  } catch (...) {
    result = {};
    result.error = AssetErrorV1::InvalidArgument;
    return result;
  }
}

ResidencyResultV1 PersistentResidencyPlannerV1::propose(
    const ParsedAssetV1 &asset,
    const platform::lpal::CapabilityReceiptV1 &capability,
    const quality::adaptive::v1::AuthenticatedLpalReceiptV1 &lpal,
    const quality::adaptive::v1::AdaptiveRenderQualityPolicyV1 &policy,
    const quality::adaptive::v1::PresentationPlanV1 &plan,
    const quality::adaptive::v1::AdaptiveQualityReceiptV1 &receipt,
    CancellationViewV1 cancellation) noexcept {
  ResidencyResultV1 result{};
  const auto fail = [&](AssetErrorV1 error) {
    ResidencyResultV1 failed{};
    failed.error = error;
    failed.proposal = committed_;
    return failed;
  };
  try {
    if (cancellation.cancelled()) return fail(AssetErrorV1::Cancelled);
    if (!valid_plan(capability, lpal, policy, plan, receipt) ||
        asset.asset_digest.empty() ||
        asset.vertices.empty() || asset.indices.empty() || asset.meshlets.empty()) {
      return fail(AssetErrorV1::InvalidAdaptivePlan);
    }
    if (generation_ != 0U &&
        (receipt.device_generation < device_generation_ ||
         plan.plan_generation < adaptive_plan_generation_ ||
         (plan.plan_generation == adaptive_plan_generation_ &&
          receipt.plan_digest != adaptive_plan_digest_))) {
      return fail(AssetErrorV1::StaleGeneration);
    }
    if (generation_ == std::numeric_limits<std::uint64_t>::max()) {
      return fail(AssetErrorV1::ArithmeticOverflow);
    }

    ResidencyProposalV1 candidate{};
    candidate.proposal_generation = generation_ + 1U;
    candidate.adaptive_plan_generation = plan.plan_generation;
    candidate.adaptive_plan_digest = receipt.plan_digest;
    candidate.device_generation = receipt.device_generation;
    candidate.asset_digest = asset.asset_digest;
    candidate.chunk_bytes = plan.streaming_chunk_bytes;
    candidate.upload_bytes_per_frame =
        std::min(plan.streaming_upload_bytes_per_frame,
                 plan.streaming_chunk_bytes);
    candidate.frame_deadline_ns = plan.frame_deadline_ns;
    candidate.refinement_period_frames = plan.refinement_period_frames;
    // Capability and authentication fields are structurally validated above
    // only to bind the advisory budget to the committed adaptive result. They
    // are caller-supplied E1 metadata, not a trusted hardware session. GPU
    // candidacy therefore remains impossible in this contract generation.
    candidate.gpu_candidate = false;

    const std::uint64_t vertex_bytes =
        static_cast<std::uint64_t>(asset.vertices.size()) * sizeof(PackedVertexGpuV1);
    std::uint32_t maximum_lod{};
    for (const auto &meshlet : asset.meshlets)
      maximum_lod = std::max(maximum_lod, meshlet.lod_level);
    bool lod_selected = false;
    const std::uint64_t geometry_budget =
        std::min(plan.geometry_byte_budget, plan.streaming_byte_budget);
    for (std::uint32_t lod = 0U; lod <= maximum_lod; ++lod) {
      std::uint64_t index_bytes{};
      std::uint64_t meshlet_bytes{};
      std::vector<std::uint32_t> selected{};
      for (std::size_t index = 0U; index < asset.meshlets.size(); ++index) {
        if (asset.meshlets[index].lod_level == lod) {
          selected.push_back(static_cast<std::uint32_t>(index));
          index_bytes += static_cast<std::uint64_t>(asset.meshlets[index].index_count) *
                         sizeof(std::uint32_t);
          meshlet_bytes += sizeof(PackedMeshletGpuV1);
        }
      }
      std::uint64_t total{};
      if (!selected.empty() && checked_add(vertex_bytes, index_bytes, total) &&
          checked_add(total, meshlet_bytes, total) && total <= geometry_budget) {
        candidate.selected_lod = lod;
        candidate.geometry_resident_bytes = total;
        candidate.meshlet_indices = std::move(selected);
        lod_selected = true;
        break;
      }
    }
    if (!lod_selected) return fail(AssetErrorV1::Backpressure);

    std::vector<const PackedTexturePageGpuV1 *> ordered{};
    ordered.reserve(asset.texture_pages.size());
    for (const auto &page : asset.texture_pages) ordered.push_back(&page);
    std::sort(ordered.begin(), ordered.end(),
              [](const PackedTexturePageGpuV1 *left,
                 const PackedTexturePageGpuV1 *right) {
                if (left->mip_level != right->mip_level)
                  return left->mip_level > right->mip_level;
                return left->virtual_page_id < right->virtual_page_id;
              });
    const std::uint64_t texture_budget =
        std::min(plan.texture_byte_budget,
                 plan.streaming_byte_budget - candidate.geometry_resident_bytes);
    for (const PackedTexturePageGpuV1 *page : ordered) {
      std::uint64_t next{};
      if (!checked_add(candidate.texture_resident_bytes, page->decoded_bytes, next))
        return fail(AssetErrorV1::Backpressure);
      if (next <= texture_budget) {
        candidate.texture_page_ids.push_back(page->virtual_page_id);
        candidate.texture_resident_bytes = next;
      }
    }
    std::uint64_t total{};
    if (!checked_add(candidate.geometry_resident_bytes,
                     candidate.texture_resident_bytes, total))
      return fail(AssetErrorV1::Backpressure);
    const std::uint64_t resident_chunks =
        total / candidate.chunk_bytes +
        static_cast<std::uint64_t>((total % candidate.chunk_bytes) != 0U);
    if (resident_chunks > std::numeric_limits<std::uint32_t>::max()) {
      return fail(AssetErrorV1::Backpressure);
    }
    candidate.resident_chunks = static_cast<std::uint32_t>(resident_chunks);
    if (candidate.resident_chunks == 0U ||
        candidate.resident_chunks > plan.streaming_resident_chunks ||
        total > plan.streaming_byte_budget ||
        candidate.upload_bytes_per_frame == 0U) {
      return fail(AssetErrorV1::Backpressure);
    }
    if (cancellation.cancelled()) return fail(AssetErrorV1::Cancelled);
    // All potentially allocating publication copies complete before state is
    // changed. The remaining vector moves use identical standard allocators.
    result.proposal = candidate;
    generation_ = candidate.proposal_generation;
    device_generation_ = candidate.device_generation;
    adaptive_plan_generation_ = candidate.adaptive_plan_generation;
    adaptive_plan_digest_ = candidate.adaptive_plan_digest;
    committed_ = std::move(candidate);
    return result;
  } catch (const std::bad_alloc &) {
    return fail(AssetErrorV1::AllocationFailed);
  } catch (...) {
    return fail(AssetErrorV1::InvalidArgument);
  }
}

} // namespace latticewake::render::assets::v1
