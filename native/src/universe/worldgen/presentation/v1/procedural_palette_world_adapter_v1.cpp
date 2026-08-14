#include "universe/worldgen/presentation/v1/procedural_palette_world_adapter_v1.hpp"

#include <algorithm>
#include <limits>

namespace latticewake::universe::worldgen::presentation::v1 {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

void hash_byte(std::uint64_t &hash, std::uint8_t value) noexcept {
  hash ^= value;
  hash *= kFnvPrime;
}

void hash_u16(std::uint64_t &hash, std::uint16_t value) noexcept {
  hash_byte(hash, static_cast<std::uint8_t>(value & 0xffU));
  hash_byte(hash, static_cast<std::uint8_t>((value >> 8U) & 0xffU));
}

void hash_i16(std::uint64_t &hash, std::int16_t value) noexcept {
  hash_u16(hash, static_cast<std::uint16_t>(value));
}

void hash_u32(std::uint64_t &hash, std::uint32_t value) noexcept {
  for (unsigned shift = 0U; shift < 32U; shift += 8U)
    hash_byte(hash, static_cast<std::uint8_t>((value >> shift) & 0xffU));
}

void hash_u64(std::uint64_t &hash, std::uint64_t value) noexcept {
  for (unsigned shift = 0U; shift < 64U; shift += 8U)
    hash_byte(hash, static_cast<std::uint8_t>((value >> shift) & 0xffU));
}

void hash_i64(std::uint64_t &hash, std::int64_t value) noexcept {
  hash_u64(hash, static_cast<std::uint64_t>(value));
}

void hash_bool(std::uint64_t &hash, bool value) noexcept {
  hash_byte(hash, static_cast<std::uint8_t>(value ? 1U : 0U));
}

[[nodiscard]] std::uint64_t mix(std::uint64_t value) noexcept {
  value ^= value >> 30U;
  value *= UINT64_C(0xbf58476d1ce4e5b9);
  value ^= value >> 27U;
  value *= UINT64_C(0x94d049bb133111eb);
  return value ^ (value >> 31U);
}

[[nodiscard]] std::uint64_t derive(std::uint64_t base, std::uint64_t domain,
                                   std::uint64_t ordinal) noexcept {
  const std::uint64_t result =
      mix(base ^ mix(domain) ^ mix(ordinal + UINT64_C(0x9e3779b97f4a7c15)));
  return result == 0U ? mix(domain ^ ordinal ^ UINT64_C(1)) : result;
}

[[nodiscard]] bool checked_add(std::uint64_t left, std::uint64_t right,
                               std::uint64_t &output) noexcept {
  if (left > std::numeric_limits<std::uint64_t>::max() - right) return false;
  output = left + right;
  return true;
}

[[nodiscard]] bool valid_domains(
    const DomainSeparatedGenerationKeyV1 &key) noexcept {
  const std::array<std::uint64_t, 6U> domains{
      key.adapter_domain, key.spectral_domain, key.spatial_material_domain,
      key.spatial_lighting_domain, key.semantic_domain,
      key.accessibility_domain};
  for (std::size_t index = 0U; index < domains.size(); ++index) {
    if (domains[index] == 0U) return false;
    for (std::size_t prior = 0U; prior < index; ++prior)
      if (domains[prior] == domains[index]) return false;
  }
  return true;
}

[[nodiscard]] OrientationV1 orientation_from_codec(
    mobius::OrientationV1 orientation) noexcept {
  return orientation == mobius::OrientationV1::Reflected
             ? OrientationV1::Reflected
             : OrientationV1::Normal;
}

[[nodiscard]] StatusV1 map_substrate_status(
    substrate::SubstrateStatusV1 status, bool chunk) noexcept {
  if (status == substrate::SubstrateStatusV1::Valid) return StatusV1::Valid;
  if (status == substrate::SubstrateStatusV1::UnsupportedVersion)
    return StatusV1::UnsupportedVersion;
  return chunk ? StatusV1::InvalidChunk : StatusV1::InvalidWorld;
}

[[nodiscard]] bool cancelled(const PresentationControlV1 &control,
                             std::uint64_t work) noexcept {
  return (control.cancel_requested != nullptr &&
          control.cancel_requested->load(std::memory_order_relaxed)) ||
         (control.cancel_after_work_units != 0U &&
          work >= control.cancel_after_work_units);
}

[[nodiscard]] StatusV1 consume_work(const PresentationControlV1 &control,
                                    std::uint64_t amount,
                                    std::uint64_t &work) noexcept {
  if (cancelled(control, work)) return StatusV1::Cancelled;
  if (!checked_add(work, amount, work)) return StatusV1::ArithmeticOverflow;
  if (control.maximum_work_units != 0U &&
      work > control.maximum_work_units)
    return StatusV1::WorkBudgetExceeded;
  if (cancelled(control, work)) return StatusV1::Cancelled;
  return StatusV1::Valid;
}

[[nodiscard]] bool same_generation_key(
    const DomainSeparatedGenerationKeyV1 &key,
    const substrate::SparseChunkV1 &chunk) noexcept {
  return key.substrate_key == chunk.key &&
         key.substrate_key.version == substrate::kChunkVersionV1;
}

[[nodiscard]] const substrate::PlaneManifestV1 *find_plane(
    const substrate::HighDimensionWorldManifestV1 &world,
    std::uint64_t identity) noexcept {
  for (std::size_t index = 0U; index < world.plane_count; ++index) {
    if (world.planes[index].identity == identity) return &world.planes[index];
  }
  return nullptr;
}

[[nodiscard]] const substrate::PlaneSeamV1 *find_seam(
    const substrate::SparseChunkV1 &chunk, std::uint64_t identity) noexcept {
  for (std::size_t index = 0U; index < chunk.seam_count; ++index) {
    if (chunk.seams[index].identity == identity) return &chunk.seams[index];
  }
  return nullptr;
}

[[nodiscard]] std::uint64_t base_key(
    const PresentationRequestV1 &request) noexcept {
  std::uint64_t value = substrate::compute_generation_key_digest(
      request.generation_key.substrate_key);
  value ^= request.world_receipt->receipt_digest;
  value ^= request.chunk_receipt->receipt_digest;
  value ^= request.law_receipt->receipt_digest;
  value ^= request.plane_receipt->receipt_digest;
  return derive(value, request.generation_key.adapter_domain,
                request.generation_key.substrate_key.world_ordinal);
}

[[nodiscard]] std::uint16_t narrow_u16(std::uint64_t value) noexcept {
  return static_cast<std::uint16_t>(value & UINT64_C(0xffff));
}

[[nodiscard]] std::int16_t narrow_i16(std::uint64_t value) noexcept {
  return static_cast<std::int16_t>(static_cast<std::uint16_t>(value &
                                                               UINT64_C(0xffff)));
}

[[nodiscard]] std::uint8_t palette_band(std::uint64_t value) noexcept {
  return static_cast<std::uint8_t>(value % kMaximumPaletteBandsV1);
}

[[nodiscard]] std::uint64_t semantic_pattern_digest(
    const PresentationDescriptorV1 &descriptor) noexcept {
  std::uint64_t hash = kFnvOffset;
  for (std::size_t index = 0U; index < descriptor.pattern_count; ++index) {
    const auto &pattern = descriptor.patterns[index];
    hash_u64(hash, pattern.identity);
    hash_u64(hash, pattern.source_identity);
    hash_byte(hash, static_cast<std::uint8_t>(pattern.kind));
    hash_byte(hash, pattern.axis_index);
    hash_byte(hash, pattern.severity);
    hash_u16(hash, pattern.glyph_code);
    hash_u16(hash, pattern.pulse_q15);
    hash_u64(hash, pattern.semantic_mask);
  }
  return hash;
}

[[nodiscard]] std::uint64_t descriptor_digest(
    const PresentationDescriptorV1 &descriptor) noexcept {
  std::uint64_t hash = kFnvOffset;
  hash_u32(hash, descriptor.version);
  hash_u64(hash, descriptor.adapter_identity);
  hash_u64(hash, descriptor.manifest_digest);
  hash_u64(hash, descriptor.generation_key_digest);
  hash_u64(hash, descriptor.chunk_digest);
  hash_u64(hash, descriptor.law_receipt_digest);
  hash_u64(hash, descriptor.plane_receipt_digest);
  hash_byte(hash, static_cast<std::uint8_t>(descriptor.spectral_topology));
  hash_byte(hash, static_cast<std::uint8_t>(descriptor.spatial_topology));
  hash_u64(hash, descriptor.spectral_seam.seam_hash);
  hash_u64(hash, descriptor.spatial_seam.seam_hash);
  hash_byte(hash, descriptor.palette_count);
  hash_byte(hash, descriptor.material_count);
  hash_byte(hash, descriptor.lighting_count);
  hash_byte(hash, descriptor.region_count);
  hash_byte(hash, descriptor.pattern_count);
  hash_u64(hash, descriptor.generation_work_units);
  for (std::size_t index = 0U; index < descriptor.palette_count; ++index) {
    const auto &point = descriptor.palette[index];
    hash_u64(hash, point.identity);
    hash_byte(hash, point.band);
    hash_byte(hash, static_cast<std::uint8_t>(point.orientation));
    hash_u16(hash, point.hue_turn_q16);
    hash_u16(hash, point.chroma_q15);
    hash_u16(hash, point.lightness_q15);
    hash_u16(hash, point.luminance_q15);
    hash_u16(hash, point.semantic_pattern_mask);
  }
  for (std::size_t index = 0U; index < descriptor.material_count; ++index) {
    const auto &material = descriptor.materials[index];
    hash_u64(hash, material.identity);
    hash_u64(hash, material.source_node_identity);
    hash_byte(hash, material.palette_band);
    hash_byte(hash, static_cast<std::uint8_t>(material.orientation));
    hash_u16(hash, material.roughness_q15);
    hash_u16(hash, material.metallic_q15);
    hash_u16(hash, material.transmission_q15);
    hash_u16(hash, material.emission_q15);
    hash_u32(hash, material.semantic_mask);
  }
  for (std::size_t index = 0U; index < descriptor.lighting_count; ++index) {
    const auto &light = descriptor.lighting[index];
    hash_u64(hash, light.identity);
    hash_u64(hash, light.source_node_identity);
    hash_byte(hash, static_cast<std::uint8_t>(light.orientation));
    hash_i16(hash, light.direction_x_q15);
    hash_i16(hash, light.direction_y_q15);
    hash_i16(hash, light.direction_z_q15);
    hash_u16(hash, light.intensity_q15);
    hash_u16(hash, light.temperature_q15);
    hash_byte(hash, light.first_band);
    hash_byte(hash, light.last_band);
    hash_u32(hash, light.semantic_mask);
  }
  for (std::size_t index = 0U; index < descriptor.region_count; ++index) {
    const auto &region = descriptor.regions[index];
    hash_u64(hash, region.identity);
    hash_u64(hash, region.source_identity);
    hash_byte(hash, static_cast<std::uint8_t>(region.kind));
    hash_byte(hash, static_cast<std::uint8_t>(region.orientation));
    hash_u16(hash, region.spatial_u);
    hash_u16(hash, region.spatial_v);
    hash_byte(hash, region.palette_band);
    hash_u64(hash, region.semantic_mask);
  }
  hash_bool(hash, descriptor.accessibility.color_ablation);
  hash_byte(hash, descriptor.accessibility.non_color_pattern_count);
  hash_u16(hash, descriptor.accessibility.required_non_color_channel_mask);
  hash_u64(hash, descriptor.accessibility.ablation_domain);
  hash_u64(hash, descriptor.accessibility.pattern_digest);
  return hash;
}

[[nodiscard]] StatusV1 append_pattern(
    PresentationDescriptorV1 &candidate,
    const SemanticPatternV1 &pattern,
    const PresentationControlV1 &control, std::uint64_t &work) noexcept {
  if (candidate.pattern_count >= kMaximumSemanticPatternsV1)
    return StatusV1::ArithmeticOverflow;
  const StatusV1 status = consume_work(control, 1U, work);
  if (status != StatusV1::Valid) return status;
  candidate.patterns[candidate.pattern_count] = pattern;
  ++candidate.pattern_count;
  return StatusV1::Valid;
}

[[nodiscard]] std::uint64_t pattern_mask_for_axis(
    const substrate::AxisOperationalManifestV1 &axis) noexcept {
  return static_cast<std::uint64_t>(axis.projection_relevance) |
         (static_cast<std::uint64_t>(axis.objective_dependency_bit) << 16U);
}

} // namespace

std::uint64_t compute_world_receipt_digest(
    const WorldReceiptV1 &receipt) noexcept {
  std::uint64_t hash = kFnvOffset;
  hash_u32(hash, receipt.version);
  hash_u64(hash, receipt.manifest_digest);
  hash_u64(hash, receipt.universe_identity);
  hash_u64(hash, receipt.world_identity);
  hash_byte(hash, receipt.dimension);
  hash_u64(hash, receipt.axis_schema_digest);
  hash_u64(hash, receipt.topology_epoch);
  hash_u64(hash, receipt.law_head);
  hash_u64(hash, receipt.content_head);
  hash_u64(hash, receipt.policy_digest);
  hash_u64(hash, receipt.evidence_head);
  return derive(hash, kReceiptDomainV1, 1U);
}

std::uint64_t compute_chunk_receipt_digest(
    const ChunkReceiptV1 &receipt) noexcept {
  std::uint64_t hash = kFnvOffset;
  hash_u32(hash, receipt.version);
  hash_u32(hash, receipt.admission.version);
  hash_u64(hash, receipt.admission.manifest_digest);
  hash_u64(hash, receipt.admission.key_digest);
  hash_u64(hash, receipt.admission.chunk_digest);
  hash_u64(hash, receipt.admission.evidence_head);
  hash_u16(hash, receipt.admission.reachable_node_count);
  hash_byte(hash, receipt.admission.axis_ablation_proof_count);
  hash_byte(hash, receipt.admission.inverse_seam_pair_count);
  hash_u32(hash, receipt.admission.logical_resident_bytes);
  hash_u64(hash, receipt.admission.validation_work_units);
  hash_u64(hash, receipt.generation_key_digest);
  hash_u64(hash, receipt.generation_work_units);
  hash_u32(hash, receipt.logical_resident_bytes);
  return derive(hash, kReceiptDomainV1, 2U);
}

std::uint64_t compute_law_receipt_digest(const LawReceiptV1 &receipt) noexcept {
  std::uint64_t hash = kFnvOffset;
  hash_u32(hash, receipt.version);
  hash_u64(hash, receipt.law_head);
  hash_u64(hash, receipt.time_law_generation);
  hash_u64(hash, receipt.causality_law_generation);
  hash_u64(hash, receipt.boundary_law_generation);
  hash_u64(hash, receipt.matter_law_generation);
  hash_u64(hash, receipt.canonical_tick_unit_identity);
  hash_i64(hash, receipt.ordinary_corridor_delta_cells);
  hash_byte(hash, static_cast<std::uint8_t>(receipt.seam_rotation_quarter_turns));
  hash_u32(hash, receipt.maximum_risk_basis_points);
  hash_u64(hash, receipt.minimum_transit_ticks);
  hash_u64(hash, receipt.minimum_cooldown_ticks);
  hash_bool(hash, receipt.axes_are_spatial_only);
  hash_bool(hash, receipt.seam_non_plane_coordinates_are_preserved);
  hash_bool(hash, receipt.causal_predecessor_must_not_be_later);
  hash_bool(hash, receipt.gpu_canonical_authority_forbidden);
  return derive(hash, kReceiptDomainV1, 3U);
}

std::uint64_t compute_plane_receipt_digest(
    const PlaneReceiptV1 &receipt) noexcept {
  std::uint64_t hash = kFnvOffset;
  hash_u32(hash, receipt.version);
  hash_u64(hash, receipt.plane_identity);
  hash_byte(hash, receipt.axis_a);
  hash_byte(hash, receipt.axis_b);
  for (const auto value : receipt.witness_chunk_minimum_cell)
    hash_i64(hash, value);
  hash_u64(hash, receipt.forward_seam_identity);
  hash_u64(hash, receipt.inverse_seam_identity);
  hash_byte(hash, static_cast<std::uint8_t>(receipt.quarter_turn));
  return derive(hash, kReceiptDomainV1, 4U);
}

StatusV1 make_world_receipt(
    const substrate::HighDimensionWorldManifestV1 &world,
    WorldReceiptV1 &output) noexcept {
  if (world.version != substrate::kManifestVersionV1)
    return StatusV1::UnsupportedVersion;
  if (map_substrate_status(substrate::validate_world_manifest(world), false) !=
      StatusV1::Valid)
    return StatusV1::InvalidWorld;
  WorldReceiptV1 candidate{};
  candidate.manifest_digest = world.manifest_digest;
  candidate.universe_identity = world.session_entry_schema.universe_id;
  candidate.world_identity = world.session_entry_schema.world_id;
  candidate.dimension = world.dimension;
  candidate.axis_schema_digest = world.session_entry_schema.schema_digest;
  candidate.topology_epoch = world.session_entry_schema.topology_epoch;
  candidate.law_head = world.laws.law_head;
  candidate.content_head = world.laws.content_head;
  candidate.policy_digest = world.session_bridge.policy_digest;
  candidate.evidence_head = world.session_bridge.policy_evidence_head;
  candidate.receipt_digest = compute_world_receipt_digest(candidate);
  output = candidate;
  return StatusV1::Valid;
}

StatusV1 make_chunk_receipt(
    const substrate::HighDimensionWorldManifestV1 &world,
    const substrate::SparseChunkV1 &chunk,
    const substrate::ChunkAdmissionV1 &admission,
    ChunkReceiptV1 &output) noexcept {
  if (world.version != substrate::kManifestVersionV1 ||
      chunk.version != substrate::kChunkVersionV1)
    return StatusV1::UnsupportedVersion;
  substrate::ChunkAdmissionV1 expected{};
  if (substrate::admit_chunk(world, chunk, expected) !=
          substrate::SubstrateStatusV1::Valid ||
      expected != admission)
    return StatusV1::InvalidChunkReceipt;
  ChunkReceiptV1 candidate{};
  candidate.admission = admission;
  candidate.generation_key_digest = chunk.key_digest;
  candidate.generation_work_units = chunk.generation_work_units;
  candidate.logical_resident_bytes = chunk.logical_resident_bytes;
  candidate.receipt_digest = compute_chunk_receipt_digest(candidate);
  output = candidate;
  return StatusV1::Valid;
}

StatusV1 make_law_receipt(
    const substrate::HighDimensionWorldManifestV1 &world,
    LawReceiptV1 &output) noexcept {
  if (world.version != substrate::kManifestVersionV1)
    return StatusV1::UnsupportedVersion;
  if (map_substrate_status(substrate::validate_world_manifest(world), false) !=
      StatusV1::Valid)
    return StatusV1::InvalidWorld;
  const auto &law = world.laws;
  LawReceiptV1 candidate{};
  candidate.law_head = law.law_head;
  candidate.time_law_generation = law.time_law_generation;
  candidate.causality_law_generation = law.causality_law_generation;
  candidate.boundary_law_generation = law.boundary_law_generation;
  candidate.matter_law_generation = law.matter_law_generation;
  candidate.canonical_tick_unit_identity = law.canonical_tick_unit_identity;
  candidate.ordinary_corridor_delta_cells = law.ordinary_corridor_delta_cells;
  candidate.seam_rotation_quarter_turns = law.seam_rotation_quarter_turns;
  candidate.maximum_risk_basis_points = law.maximum_risk_basis_points;
  candidate.minimum_transit_ticks = law.minimum_transit_ticks;
  candidate.minimum_cooldown_ticks = law.minimum_cooldown_ticks;
  candidate.axes_are_spatial_only = law.axes_are_spatial_only;
  candidate.seam_non_plane_coordinates_are_preserved =
      law.seam_non_plane_coordinates_are_preserved;
  candidate.causal_predecessor_must_not_be_later =
      law.causal_predecessor_must_not_be_later;
  candidate.gpu_canonical_authority_forbidden =
      law.gpu_canonical_authority_forbidden;
  candidate.receipt_digest = compute_law_receipt_digest(candidate);
  output = candidate;
  return StatusV1::Valid;
}

StatusV1 make_plane_receipt(
    const substrate::HighDimensionWorldManifestV1 &world,
    const substrate::SparseChunkV1 &chunk, PlaneReceiptV1 &output) noexcept {
  if (world.version != substrate::kManifestVersionV1 ||
      chunk.version != substrate::kChunkVersionV1)
    return StatusV1::UnsupportedVersion;
  const auto *plane = find_plane(world, chunk.plane_realization.plane_identity);
  if (plane == nullptr ||
      plane->witness_chunk_minimum_cell !=
          chunk.plane_realization.chunk_minimum_cell)
    return StatusV1::InvalidPlaneReceipt;
  PlaneReceiptV1 candidate{};
  candidate.plane_identity = plane->identity;
  candidate.axis_a = plane->axis_a;
  candidate.axis_b = plane->axis_b;
  candidate.witness_chunk_minimum_cell = plane->witness_chunk_minimum_cell;
  candidate.forward_seam_identity =
      chunk.plane_realization.forward_seam_identity;
  candidate.inverse_seam_identity =
      chunk.plane_realization.inverse_seam_identity;
  for (std::size_t index = 0U; index < chunk.seam_count; ++index) {
    const auto &seam = chunk.seams[index];
    if (seam.identity == candidate.forward_seam_identity) {
      candidate.quarter_turn = seam.quarter_turn;
      break;
    }
  }
  if (candidate.forward_seam_identity == 0U ||
      candidate.inverse_seam_identity == 0U || candidate.quarter_turn == 0)
    return StatusV1::InvalidPlaneReceipt;
  candidate.receipt_digest = compute_plane_receipt_digest(candidate);
  output = candidate;
  return StatusV1::Valid;
}

StatusV1 build_presentation_descriptor(
    const PresentationRequestV1 &request,
    PresentationDescriptorV1 &output) noexcept {
  if (request.world == nullptr || request.chunk == nullptr ||
      request.world_receipt == nullptr || request.chunk_receipt == nullptr ||
      request.law_receipt == nullptr || request.plane_receipt == nullptr)
    return StatusV1::NullInput;
  if (!valid_domains(request.generation_key))
    return StatusV1::InvalidGenerationKey;
  const auto &world = *request.world;
  const auto &chunk = *request.chunk;
  if (world.version != substrate::kManifestVersionV1 ||
      chunk.version != substrate::kChunkVersionV1)
    return StatusV1::UnsupportedVersion;
  if (map_substrate_status(substrate::validate_world_manifest(world), false) !=
      StatusV1::Valid)
    return StatusV1::InvalidWorld;
  if (!same_generation_key(request.generation_key, chunk))
    return StatusV1::InvalidGenerationKey;
  if (request.generation_key.substrate_key.universe_identity !=
          world.session_entry_schema.universe_id ||
      request.generation_key.substrate_key.world_identity !=
          world.session_entry_schema.world_id ||
      request.generation_key.substrate_key.dimension != world.dimension ||
      request.generation_key.substrate_key.axis_schema_digest !=
          world.session_entry_schema.schema_digest ||
      request.generation_key.substrate_key.topology_epoch !=
          world.session_entry_schema.topology_epoch)
    return StatusV1::InvalidGenerationKey;
  if (compute_world_receipt_digest(*request.world_receipt) !=
          request.world_receipt->receipt_digest ||
      request.world_receipt->manifest_digest != world.manifest_digest ||
      request.world_receipt->universe_identity !=
          world.session_entry_schema.universe_id ||
      request.world_receipt->world_identity !=
          world.session_entry_schema.world_id ||
      request.world_receipt->dimension != world.dimension ||
      request.world_receipt->axis_schema_digest !=
          world.session_entry_schema.schema_digest ||
      request.world_receipt->topology_epoch !=
          world.session_entry_schema.topology_epoch ||
      request.world_receipt->law_head != world.laws.law_head ||
      request.world_receipt->content_head != world.laws.content_head ||
      request.world_receipt->policy_digest != world.session_bridge.policy_digest ||
      request.world_receipt->evidence_head !=
          world.session_bridge.policy_evidence_head)
    return StatusV1::InvalidWorldReceipt;

  substrate::ChunkAdmissionV1 expected_admission{};
  if (substrate::admit_chunk(world, chunk, expected_admission) !=
          substrate::SubstrateStatusV1::Valid)
    return StatusV1::InvalidChunk;
  const auto &chunk_receipt = *request.chunk_receipt;
  if (compute_chunk_receipt_digest(chunk_receipt) !=
          chunk_receipt.receipt_digest ||
      chunk_receipt.admission != expected_admission ||
      chunk_receipt.generation_key_digest != chunk.key_digest ||
      chunk_receipt.generation_work_units != chunk.generation_work_units ||
      chunk_receipt.logical_resident_bytes != chunk.logical_resident_bytes)
    return StatusV1::InvalidChunkReceipt;

  const auto &law = world.laws;
  const auto &law_receipt = *request.law_receipt;
  if (compute_law_receipt_digest(law_receipt) != law_receipt.receipt_digest ||
      law_receipt.law_head != law.law_head ||
      law_receipt.time_law_generation != law.time_law_generation ||
      law_receipt.causality_law_generation != law.causality_law_generation ||
      law_receipt.boundary_law_generation != law.boundary_law_generation ||
      law_receipt.matter_law_generation != law.matter_law_generation ||
      law_receipt.canonical_tick_unit_identity !=
          law.canonical_tick_unit_identity ||
      law_receipt.ordinary_corridor_delta_cells !=
          law.ordinary_corridor_delta_cells ||
      law_receipt.seam_rotation_quarter_turns != law.seam_rotation_quarter_turns ||
      law_receipt.maximum_risk_basis_points != law.maximum_risk_basis_points ||
      law_receipt.minimum_transit_ticks != law.minimum_transit_ticks ||
      law_receipt.minimum_cooldown_ticks != law.minimum_cooldown_ticks ||
      law_receipt.axes_are_spatial_only != law.axes_are_spatial_only ||
      law_receipt.seam_non_plane_coordinates_are_preserved !=
          law.seam_non_plane_coordinates_are_preserved ||
      law_receipt.causal_predecessor_must_not_be_later !=
          law.causal_predecessor_must_not_be_later ||
      law_receipt.gpu_canonical_authority_forbidden !=
          law.gpu_canonical_authority_forbidden)
    return StatusV1::InvalidLawReceipt;

  const auto *plane = find_plane(world, chunk.plane_realization.plane_identity);
  const auto &plane_receipt = *request.plane_receipt;
  const auto *forward_seam =
      find_seam(chunk, chunk.plane_realization.forward_seam_identity);
  if (plane == nullptr ||
      forward_seam == nullptr ||
      compute_plane_receipt_digest(plane_receipt) !=
          plane_receipt.receipt_digest ||
      plane_receipt.plane_identity != plane->identity ||
      plane_receipt.axis_a != plane->axis_a ||
      plane_receipt.axis_b != plane->axis_b ||
      plane_receipt.witness_chunk_minimum_cell !=
          plane->witness_chunk_minimum_cell ||
      plane_receipt.witness_chunk_minimum_cell !=
          chunk.plane_realization.chunk_minimum_cell ||
      plane_receipt.forward_seam_identity !=
          chunk.plane_realization.forward_seam_identity ||
      plane_receipt.inverse_seam_identity !=
          chunk.plane_realization.inverse_seam_identity ||
      plane_receipt.quarter_turn != forward_seam->quarter_turn ||
      forward_seam->plane_identity != plane_receipt.plane_identity ||
      forward_seam->axis_a != plane_receipt.axis_a ||
      forward_seam->axis_b != plane_receipt.axis_b)
    return StatusV1::InvalidPlaneReceipt;

  // The source dimensions are operationally bounded by the admitted world,
  // but this adapter emits only a fixed 64-band palette and sparse records.
  if (world.dimension < 6U || world.dimension > 12U || chunk.node_count == 0U ||
      chunk.node_count > substrate::kMaximumChunkNodesV1 ||
      chunk.seam_count > substrate::kMaximumChunkSeamsV1 ||
      static_cast<std::size_t>(chunk.node_count) + chunk.seam_count >
          kMaximumRegionDescriptorsV1)
    return StatusV1::UnsupportedDimension;

  PresentationDescriptorV1 candidate{};
  candidate.manifest_digest = world.manifest_digest;
  candidate.generation_key_digest =
      substrate::compute_generation_key_digest(request.generation_key.substrate_key);
  candidate.chunk_digest = chunk.chunk_digest;
  candidate.law_receipt_digest = law_receipt.receipt_digest;
  candidate.plane_receipt_digest = plane_receipt.receipt_digest;
  candidate.spectral_topology = mobius::TopologyV1::Mobius;
  candidate.spatial_topology = mobius::TopologyV1::Mobius;

  // Verify both axes of the presentation through the codec-owned Möbius
  // authority.  Width/height are sparse presentation extents; neither is a
  // product of all world axes.
  mobius::FrameLayoutV1 spectral_layout{};
  spectral_layout.topology = mobius::TopologyV1::Mobius;
  spectral_layout.width = static_cast<std::uint32_t>(kMaximumPaletteBandsV1);
  spectral_layout.height = std::max<std::uint32_t>(
      2U, static_cast<std::uint32_t>(chunk.node_count) + chunk.seam_count);
  spectral_layout.channel_count = 1U;
  mobius::FrameLayoutV1 spatial_layout{};
  spatial_layout.topology = mobius::TopologyV1::Mobius;
  spatial_layout.width = std::max<std::uint32_t>(
      2U, static_cast<std::uint32_t>(chunk.node_count) + chunk.seam_count);
  spatial_layout.height = std::max<std::uint32_t>(2U, world.dimension);
  spatial_layout.channel_count = 1U;
  mobius::ExecutionControlV1 codec_control{
      .cancelled = request.control.cancel_requested};
  if (mobius::verify_seam(spectral_layout, codec_control,
                          candidate.spectral_seam) != mobius::ErrorV1::None)
    return (request.control.cancel_requested != nullptr &&
                    request.control.cancel_requested->load(
                        std::memory_order_relaxed))
               ? StatusV1::Cancelled
               : StatusV1::CodecSeamRejected;
  if (mobius::verify_seam(spatial_layout, codec_control,
                          candidate.spatial_seam) != mobius::ErrorV1::None)
    return (request.control.cancel_requested != nullptr &&
                    request.control.cancel_requested->load(
                        std::memory_order_relaxed))
               ? StatusV1::Cancelled
               : StatusV1::CodecSeamRejected;

  std::uint64_t work = 0U;
  StatusV1 status = consume_work(request.control,
                                 candidate.spectral_seam.work_units,
                                 work);
  if (status != StatusV1::Valid) return status;
  status = consume_work(request.control, candidate.spatial_seam.work_units, work);
  if (status != StatusV1::Valid) return status;
  const std::uint64_t key_base = base_key(request);

  // Spectral palette: every point is procedural, bounded, and fixed-point.
  // Alternating lifted strips deliberately cross the codec seam so the color
  // field receives the same single reflection as spatial traversal.
  candidate.palette_count = static_cast<std::uint8_t>(kMaximumPaletteBandsV1);
  for (std::size_t index = 0U; index < kMaximumPaletteBandsV1; ++index) {
    status = consume_work(request.control, 1U, work);
    if (status != StatusV1::Valid) return status;
    mobius::OrientedCoordinateV1 oriented{};
    const std::int64_t strip_offset = (index & 1U) != 0U
                                          ? static_cast<std::int64_t>(
                                                spectral_layout.width)
                                          : 0;
    const std::int64_t lifted_u = static_cast<std::int64_t>(index) +
                                  strip_offset;
    const auto orientation_status = mobius::normalize_lifted(
        spectral_layout, lifted_u,
        static_cast<std::int64_t>(index % spectral_layout.height), oriented);
    if (orientation_status != mobius::ErrorV1::None)
      return StatusV1::CodecSeamRejected;
    const std::uint64_t random = derive(
        key_base, request.generation_key.spectral_domain,
        static_cast<std::uint64_t>(index));
    auto &point = candidate.palette[index];
    point.identity = derive(random, request.generation_key.spectral_domain,
                            UINT64_C(0x1000) + index);
    point.band = static_cast<std::uint8_t>(index);
    point.orientation = orientation_from_codec(oriented.orientation);
    point.hue_turn_q16 = narrow_u16(random >> 16U);
    point.chroma_q15 = request.accessibility_color_ablation
                           ? 0U
                           : static_cast<std::uint16_t>(UINT16_C(7000) +
                                                        (random & UINT64_C(0x4fff)));
    point.lightness_q15 = static_cast<std::uint16_t>(UINT16_C(9000) +
                                                      ((random >> 20U) &
                                                       UINT64_C(0x5fff)));
    point.luminance_q15 = static_cast<std::uint16_t>(UINT16_C(7000) +
                                                      ((random >> 36U) &
                                                       UINT64_C(0x6fff)));
    point.semantic_pattern_mask = static_cast<std::uint16_t>(
        UINT16_C(1) << (static_cast<unsigned>(index) % 16U));
  }

  // Sparse spatial material, lighting, and region controls are emitted only
  // for generated nodes/seams.  There is no hidden 6D..12D grid walk.
  candidate.material_count = static_cast<std::uint8_t>(chunk.node_count);
  candidate.lighting_count = static_cast<std::uint8_t>(chunk.node_count);
  candidate.region_count = static_cast<std::uint8_t>(
      static_cast<std::size_t>(chunk.node_count) + chunk.seam_count);
  for (std::size_t index = 0U; index < chunk.node_count; ++index) {
    status = consume_work(request.control, 2U, work);
    if (status != StatusV1::Valid) return status;
    const auto &node = chunk.nodes[index];
    mobius::OrientedCoordinateV1 oriented{};
    const std::uint32_t spatial_width = spatial_layout.width;
    const std::int64_t strip_offset = (index & 1U) != 0U
                                          ? static_cast<std::int64_t>(
                                                spatial_width)
                                          : 0;
    const std::int64_t lifted_u = static_cast<std::int64_t>(index) +
                                  strip_offset;
    if (mobius::normalize_lifted(
            spatial_layout, lifted_u,
            static_cast<std::int64_t>(index % spatial_layout.height), oriented) !=
        mobius::ErrorV1::None)
      return StatusV1::CodecSeamRejected;
    const auto orientation = orientation_from_codec(oriented.orientation);
    const std::uint64_t material_random = derive(
        key_base, request.generation_key.spatial_material_domain, node.identity);
    const std::uint64_t lighting_random = derive(
        key_base, request.generation_key.spatial_lighting_domain, node.identity);
    auto &material = candidate.materials[index];
    material.identity = derive(material_random,
                               request.generation_key.spatial_material_domain,
                               UINT64_C(0x2000) + index);
    material.source_node_identity = node.identity;
    material.palette_band = palette_band(material_random);
    material.orientation = orientation;
    material.roughness_q15 = narrow_u16(UINT64_C(4000) +
                                        ((material_random >> 8U) &
                                         UINT64_C(0x6fff)));
    material.metallic_q15 = narrow_u16((material_random >> 23U) &
                                       UINT64_C(0x3fff));
    material.transmission_q15 = narrow_u16((material_random >> 37U) &
                                           UINT64_C(0x2fff));
    material.emission_q15 = narrow_u16((material_random >> 51U) &
                                       UINT64_C(0x1fff));
    material.semantic_mask = static_cast<std::uint32_t>(
        (static_cast<std::uint64_t>(node.axial_adjacency_mask) << 16U) |
        (static_cast<std::uint64_t>(index) + 1U));

    auto &lighting = candidate.lighting[index];
    lighting.identity = derive(lighting_random,
                               request.generation_key.spatial_lighting_domain,
                               UINT64_C(0x3000) + index);
    lighting.source_node_identity = node.identity;
    lighting.orientation = orientation;
    lighting.direction_x_q15 = narrow_i16(lighting_random >> 3U);
    lighting.direction_y_q15 = narrow_i16(lighting_random >> 19U);
    lighting.direction_z_q15 = narrow_i16(lighting_random >> 35U);
    lighting.intensity_q15 = narrow_u16(UINT64_C(8000) +
                                       ((lighting_random >> 43U) &
                                        UINT64_C(0x5fff)));
    lighting.temperature_q15 = narrow_u16(UINT64_C(9000) +
                                          ((lighting_random >> 7U) &
                                           UINT64_C(0x5fff)));
    lighting.first_band = palette_band(lighting_random >> 8U);
    lighting.last_band = palette_band(lighting_random >> 24U);
    lighting.semantic_mask = material.semantic_mask;

    auto &region = candidate.regions[index];
    region.identity = derive(material_random, kWorldPresentationDomainV1,
                             UINT64_C(0x4000) + index);
    region.source_identity = node.identity;
    region.kind = RegionKindV1::Node;
    region.orientation = orientation;
    region.spatial_u = static_cast<std::uint16_t>(oriented.u);
    region.spatial_v = static_cast<std::uint16_t>(oriented.v);
    region.palette_band = material.palette_band;
    region.semantic_mask = static_cast<std::uint64_t>(node.axial_adjacency_mask);
  }
  for (std::size_t index = 0U; index < chunk.seam_count; ++index) {
    status = consume_work(request.control, 1U, work);
    if (status != StatusV1::Valid) return status;
    const auto &seam = chunk.seams[index];
    const std::size_t region_index = static_cast<std::size_t>(chunk.node_count) +
                                     index;
    mobius::OrientedCoordinateV1 oriented{};
    const std::int64_t lifted_u = static_cast<std::int64_t>(region_index) +
                                  ((region_index & 1U) != 0U
                                       ? static_cast<std::int64_t>(spatial_layout.width)
                                       : 0);
    if (mobius::normalize_lifted(
            spatial_layout, lifted_u,
            static_cast<std::int64_t>(index % spatial_layout.height), oriented) !=
        mobius::ErrorV1::None)
      return StatusV1::CodecSeamRejected;
    const std::uint64_t random = derive(
        key_base, request.generation_key.spatial_material_domain, seam.identity);
    auto &region = candidate.regions[region_index];
    region.identity = derive(random, kWorldPresentationDomainV1,
                             UINT64_C(0x5000) + index);
    region.source_identity = seam.identity;
    region.kind = RegionKindV1::Seam;
    region.orientation = orientation_from_codec(oriented.orientation);
    region.spatial_u = static_cast<std::uint16_t>(oriented.u);
    region.spatial_v = static_cast<std::uint16_t>(oriented.v);
    region.palette_band = palette_band(random);
    region.semantic_mask = static_cast<std::uint64_t>(seam.cutset_id) |
                           (static_cast<std::uint64_t>(seam.axis_a) << 8U) |
                           (static_cast<std::uint64_t>(seam.axis_b) << 16U);
  }

  // The semantic stream deliberately carries enough non-color information
  // for color-blind, monochrome, and low-saturation presentations: axis
  // contours, route ribbons, portal previews, twist markers, content markers,
  // and temporal/cutset warnings remain unchanged under color ablation.
  for (std::uint8_t axis = 0U; axis < world.dimension; ++axis) {
    SemanticPatternV1 pattern{};
    const auto &axis_manifest = world.axes[axis];
    pattern.identity = derive(key_base, request.generation_key.semantic_domain,
                              UINT64_C(0x6000) + axis_manifest.identity);
    pattern.source_identity = axis_manifest.identity;
    pattern.kind = SemanticPatternKindV1::AxisContour;
    pattern.axis_index = axis;
    pattern.severity = static_cast<std::uint8_t>(
        (axis_manifest.objective_dependency_bit != 0U ? 3U : 1U));
    pattern.glyph_code = static_cast<std::uint16_t>(0x2400U + axis);
    pattern.pulse_q15 = static_cast<std::uint16_t>(
        UINT16_C(7000) + (axis_manifest.generation_work_units_per_node * 257U));
    pattern.semantic_mask = pattern_mask_for_axis(axis_manifest);
    status = append_pattern(candidate, pattern, request.control, work);
    if (status != StatusV1::Valid) return status;
  }
  for (std::size_t index = 0U; index < chunk.node_count; ++index) {
    const auto &node = chunk.nodes[index];
    SemanticPatternV1 pattern{};
    pattern.identity = derive(key_base, request.generation_key.semantic_domain,
                              UINT64_C(0x7000) + node.identity);
    pattern.source_identity = node.identity;
    pattern.kind = SemanticPatternKindV1::RouteRibbon;
    pattern.axis_index = static_cast<std::uint8_t>(index % world.dimension);
    pattern.severity = 2U;
    pattern.glyph_code = static_cast<std::uint16_t>(0x25b6U + (index % 4U));
    pattern.pulse_q15 = static_cast<std::uint16_t>(UINT16_C(8000) +
                                                    (node.axial_adjacency_mask *
                                                     211U));
    pattern.semantic_mask = static_cast<std::uint64_t>(node.axial_adjacency_mask);
    status = append_pattern(candidate, pattern, request.control, work);
    if (status != StatusV1::Valid) return status;
  }
  for (std::size_t index = 0U; index < chunk.seam_count; ++index) {
    const auto &seam = chunk.seams[index];
    SemanticPatternV1 pattern{};
    pattern.identity = derive(key_base, request.generation_key.semantic_domain,
                              UINT64_C(0x8000) + seam.identity);
    pattern.source_identity = seam.identity;
    pattern.kind = (seam.cutset_id != 0U) ? SemanticPatternKindV1::CutsetWarning
                                          : SemanticPatternKindV1::SeamReflection;
    pattern.axis_index = seam.axis_a;
    pattern.severity = seam.risk_basis_points > 5000U ? 3U : 2U;
    pattern.glyph_code = seam.cutset_id != 0U ? 0x26a0U : 0x27f3U;
    pattern.pulse_q15 = static_cast<std::uint16_t>(
        UINT16_C(9000) + (seam.risk_basis_points % UINT16_C(20000)));
    pattern.semantic_mask = static_cast<std::uint64_t>(seam.axis_a) |
                            (static_cast<std::uint64_t>(seam.axis_b) << 8U) |
                            (static_cast<std::uint64_t>(seam.cutset_id) << 16U);
    status = append_pattern(candidate, pattern, request.control, work);
    if (status != StatusV1::Valid) return status;
  }
  for (std::size_t index = 0U; index < chunk.habitat_count; ++index) {
    const auto &entry = chunk.habitats[index];
    SemanticPatternV1 pattern{};
    pattern.identity = derive(key_base, request.generation_key.semantic_domain,
                              UINT64_C(0x9000) + entry.identity);
    pattern.source_identity = entry.identity;
    pattern.kind = SemanticPatternKindV1::HabitatMarker;
    pattern.axis_index = static_cast<std::uint8_t>(index % world.dimension);
    pattern.severity = 1U;
    pattern.glyph_code = 0x2302U;
    pattern.pulse_q15 = 10000U;
    pattern.semantic_mask = entry.supported_axis_mask;
    status = append_pattern(candidate, pattern, request.control, work);
    if (status != StatusV1::Valid) return status;
  }
  for (std::size_t index = 0U; index < chunk.resource_count; ++index) {
    const auto &entry = chunk.resources[index];
    SemanticPatternV1 pattern{};
    pattern.identity = derive(key_base, request.generation_key.semantic_domain,
                              UINT64_C(0xa000) + entry.identity);
    pattern.source_identity = entry.identity;
    pattern.kind = SemanticPatternKindV1::ResourceMarker;
    pattern.axis_index = static_cast<std::uint8_t>(index % world.dimension);
    pattern.severity = 1U;
    pattern.glyph_code = 0x25c8U;
    pattern.pulse_q15 = static_cast<std::uint16_t>(
        UINT16_C(5000) + (entry.bounded_yield % UINT16_C(20000)));
    pattern.semantic_mask = entry.kind == substrate::ResourceKindV1::TransitEnergy
                                ? UINT64_C(1)
                                : UINT64_C(2);
    status = append_pattern(candidate, pattern, request.control, work);
    if (status != StatusV1::Valid) return status;
  }
  for (std::size_t index = 0U; index < chunk.event_count; ++index) {
    const auto &entry = chunk.events[index];
    SemanticPatternV1 pattern{};
    pattern.identity = derive(key_base, request.generation_key.semantic_domain,
                              UINT64_C(0xb000) + entry.identity);
    pattern.source_identity = entry.identity;
    pattern.kind = SemanticPatternKindV1::EventMarker;
    pattern.axis_index = static_cast<std::uint8_t>(index % world.dimension);
    pattern.severity = entry.kind == substrate::EventKindV1::CutsetShift ? 3U : 1U;
    pattern.glyph_code = entry.kind == substrate::EventKindV1::CutsetShift
                             ? 0x21bbU
                             : 0x25ccU;
    pattern.pulse_q15 = static_cast<std::uint16_t>(
        UINT16_C(6000) + (entry.earliest_tick_offset % UINT16_C(24000)));
    pattern.semantic_mask = entry.affected_axis_mask;
    status = append_pattern(candidate, pattern, request.control, work);
    if (status != StatusV1::Valid) return status;
  }

  candidate.accessibility.color_ablation =
      request.accessibility_color_ablation;
  candidate.accessibility.non_color_pattern_count = candidate.pattern_count;
  candidate.accessibility.required_non_color_channel_mask =
      UINT16_C(0x000f); // contour, glyph, pulse, geometry
  candidate.accessibility.ablation_domain =
      request.generation_key.accessibility_domain;
  candidate.accessibility.pattern_digest = semantic_pattern_digest(candidate);
  candidate.generation_work_units = work;
  candidate.descriptor_digest = descriptor_digest(candidate);
  output = candidate;
  return StatusV1::Valid;
}

const char *status_name(StatusV1 status) noexcept {
  switch (status) {
  case StatusV1::Valid:
    return "valid";
  case StatusV1::NullInput:
    return "null-input";
  case StatusV1::UnsupportedVersion:
    return "unsupported-version";
  case StatusV1::InvalidWorld:
    return "invalid-world";
  case StatusV1::InvalidWorldReceipt:
    return "invalid-world-receipt";
  case StatusV1::InvalidChunk:
    return "invalid-chunk";
  case StatusV1::InvalidChunkReceipt:
    return "invalid-chunk-receipt";
  case StatusV1::InvalidLawReceipt:
    return "invalid-law-receipt";
  case StatusV1::InvalidPlaneReceipt:
    return "invalid-plane-receipt";
  case StatusV1::InvalidGenerationKey:
    return "invalid-generation-key";
  case StatusV1::UnsupportedDimension:
    return "unsupported-dimension";
  case StatusV1::InvalidTopology:
    return "invalid-topology";
  case StatusV1::CodecSeamRejected:
    return "codec-seam-rejected";
  case StatusV1::Cancelled:
    return "cancelled";
  case StatusV1::WorkBudgetExceeded:
    return "work-budget-exceeded";
  case StatusV1::ArithmeticOverflow:
    return "arithmetic-overflow";
  }
  return "unknown";
}

} // namespace latticewake::universe::worldgen::presentation::v1
