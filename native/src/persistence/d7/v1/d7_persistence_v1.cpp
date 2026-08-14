#include "persistence/d7/v1/d7_persistence_v1.hpp"

#include <algorithm>
#include <limits>
#include <memory>
#include <new>

namespace latticewake::persistence::d7::v1 {
namespace {

namespace campaign = sim::progression::d7::v1;
namespace high = sim::progression::high_dimensions;
namespace migration = migrations::high_dimensions;

constexpr std::array<std::byte, 4U> kMagic{
    std::byte{'L'}, std::byte{'W'}, std::byte{'D'}, std::byte{'7'}};
constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

void put_u8(std::vector<std::byte>& out, std::uint8_t value) {
  out.push_back(static_cast<std::byte>(value));
}
void put_u16(std::vector<std::byte>& out, std::uint16_t value) {
  put_u8(out, static_cast<std::uint8_t>(value));
  put_u8(out, static_cast<std::uint8_t>(value >> 8U));
}
void put_u32(std::vector<std::byte>& out, std::uint32_t value) {
  for (unsigned shift = 0U; shift < 32U; shift += 8U)
    put_u8(out, static_cast<std::uint8_t>(value >> shift));
}
void put_u64(std::vector<std::byte>& out, std::uint64_t value) {
  for (unsigned shift = 0U; shift < 64U; shift += 8U)
    put_u8(out, static_cast<std::uint8_t>(value >> shift));
}
void put_i64(std::vector<std::byte>& out, std::int64_t value) {
  put_u64(out, static_cast<std::uint64_t>(value));
}

struct Reader final {
  std::span<const std::byte> bytes{};
  std::size_t offset = 0U;
  [[nodiscard]] bool u8(std::uint8_t& value) noexcept {
    if (offset >= bytes.size()) return false;
    value = std::to_integer<std::uint8_t>(bytes[offset++]);
    return true;
  }
  [[nodiscard]] bool u16(std::uint16_t& value) noexcept {
    std::uint8_t a = 0U, b = 0U;
    if (!u8(a) || !u8(b)) return false;
    value = static_cast<std::uint16_t>(a |
            (static_cast<std::uint16_t>(b) << 8U));
    return true;
  }
  [[nodiscard]] bool u32(std::uint32_t& value) noexcept {
    value = 0U;
    for (unsigned shift = 0U; shift < 32U; shift += 8U) {
      std::uint8_t byte = 0U;
      if (!u8(byte)) return false;
      value |= static_cast<std::uint32_t>(byte) << shift;
    }
    return true;
  }
  [[nodiscard]] bool u64(std::uint64_t& value) noexcept {
    value = 0U;
    for (unsigned shift = 0U; shift < 64U; shift += 8U) {
      std::uint8_t byte = 0U;
      if (!u8(byte)) return false;
      value |= static_cast<std::uint64_t>(byte) << shift;
    }
    return true;
  }
  [[nodiscard]] bool i64(std::int64_t& value) noexcept {
    std::uint64_t bits = 0U;
    if (!u64(bits)) return false;
    value = static_cast<std::int64_t>(bits);
    return true;
  }
  [[nodiscard]] bool boolean(bool& value) noexcept {
    std::uint8_t raw = 0U;
    if (!u8(raw) || raw > 1U) return false;
    value = raw != 0U;
    return true;
  }
  [[nodiscard]] bool bytes_into(std::size_t count,
                                std::vector<std::byte>& value) {
    if (count > bytes.size() - offset) return false;
    value.assign(bytes.begin() + static_cast<std::ptrdiff_t>(offset),
                 bytes.begin() + static_cast<std::ptrdiff_t>(offset + count));
    offset += count;
    return true;
  }
  [[nodiscard]] bool done() const noexcept { return offset == bytes.size(); }
};

[[nodiscard]] std::uint64_t checksum(
    std::span<const std::byte> bytes) noexcept {
  std::uint64_t result = kFnvOffset;
  for (const auto byte : bytes) {
    result ^= std::to_integer<std::uint8_t>(byte);
    result *= kFnvPrime;
  }
  return result;
}

void put_heads(std::vector<std::byte>& out,
               const migration::ContractHeads& value) {
  put_u64(out, value.universe_head); put_u64(out, value.topology_head);
  put_u64(out, value.law_head); put_u64(out, value.content_head);
}
[[nodiscard]] bool get_heads(Reader& in,
                             migration::ContractHeads& value) noexcept {
  return in.u64(value.universe_head) && in.u64(value.topology_head) &&
         in.u64(value.law_head) && in.u64(value.content_head);
}
void put_receipt(std::vector<std::byte>& out,
                 const migration::MigrationReceipt& value) {
  put_u32(out, value.tool_version); put_u32(out, value.policy_version);
  put_u8(out, value.predecessor_dimension); put_u8(out, value.successor_dimension);
  put_u64(out, value.predecessor_schema_digest);
  put_u64(out, value.successor_schema_digest);
  put_heads(out, value.predecessor_heads); put_heads(out, value.successor_heads);
  put_u64(out, value.policy_digest); put_u64(out, value.policy_evidence_head);
  put_u64(out, value.source_digest); put_u64(out, value.destination_digest);
}
[[nodiscard]] bool get_receipt(Reader& in,
                               migration::MigrationReceipt& value) noexcept {
  return in.u32(value.tool_version) && in.u32(value.policy_version) &&
         in.u8(value.predecessor_dimension) && in.u8(value.successor_dimension) &&
         in.u64(value.predecessor_schema_digest) &&
         in.u64(value.successor_schema_digest) &&
         get_heads(in, value.predecessor_heads) &&
         get_heads(in, value.successor_heads) && in.u64(value.policy_digest) &&
         in.u64(value.policy_evidence_head) && in.u64(value.source_digest) &&
         in.u64(value.destination_digest);
}

void put_session(std::vector<std::byte>& out,
                 const high::HighDimensionSessionImage& value) {
  put_u32(out, value.version); put_u8(out, value.active ? 1U : 0U);
  put_u8(out, value.objective_complete ? 1U : 0U); put_u8(out, value.dimension);
  put_u64(out, value.policy_digest); put_u64(out, value.migration_destination_digest);
  put_u64(out, value.external_authority_contract_id);
  put_u64(out, value.external_authority_head);
  put_u64(out, value.external_attestation_digest);
  put_u64(out, value.substrate_manifest_digest);
  put_u64(out, value.substrate_chunk_digest); put_u64(out, value.substrate_evidence_head);
  put_u64(out, value.tick); put_u64(out, value.canonical_head);
  put_u64(out, value.actor_identity); put_u64(out, value.predecessor_campaign_hash);
  put_u8(out, static_cast<std::uint8_t>(value.runtime_scope));
  put_u64(out, value.inherited_energy); put_u64(out, value.inherited_cooldown_until_tick);
  put_u8(out, value.threat_resolution_operational ? 1U : 0U);
  put_u64(out, value.node_id);
  for (const auto axis : value.axes) put_i64(out, axis);
  put_u16(out, value.used_axis_mask); put_u64(out, value.selected_route_id);
  put_u8(out, value.next_route_step); put_u8(out, value.transit_pending ? 1U : 0U);
  put_u64(out, value.pending_transition_id); put_u64(out, value.arrival_tick);
  put_u64(out, value.image_digest);
}
[[nodiscard]] bool get_session(Reader& in,
                               high::HighDimensionSessionImage& value) noexcept {
  std::uint8_t scope = 0U;
  if (!in.u32(value.version) || !in.boolean(value.active) ||
      !in.boolean(value.objective_complete) || !in.u8(value.dimension) ||
      !in.u64(value.policy_digest) || !in.u64(value.migration_destination_digest) ||
      !in.u64(value.external_authority_contract_id) ||
      !in.u64(value.external_authority_head) ||
      !in.u64(value.external_attestation_digest) ||
      !in.u64(value.substrate_manifest_digest) ||
      !in.u64(value.substrate_chunk_digest) ||
      !in.u64(value.substrate_evidence_head) || !in.u64(value.tick) ||
      !in.u64(value.canonical_head) || !in.u64(value.actor_identity) ||
      !in.u64(value.predecessor_campaign_hash) || !in.u8(scope) ||
      !in.u64(value.inherited_energy) ||
      !in.u64(value.inherited_cooldown_until_tick) ||
      !in.boolean(value.threat_resolution_operational) || !in.u64(value.node_id))
    return false;
  if (scope != static_cast<std::uint8_t>(high::HighDimensionRuntimeScope::TopologyOnly))
    return false;
  value.runtime_scope = high::HighDimensionRuntimeScope::TopologyOnly;
  for (auto& axis : value.axes)
    if (!in.i64(axis)) return false;
  return in.u16(value.used_axis_mask) && in.u64(value.selected_route_id) &&
         in.u8(value.next_route_step) && in.boolean(value.transit_pending) &&
         in.u64(value.pending_transition_id) && in.u64(value.arrival_tick) &&
         in.u64(value.image_digest);
}

void put_state(std::vector<std::byte>& out,
               const campaign::D7CampaignPersistenceImageV1& value) {
  put_u32(out, value.version); put_u64(out, value.predecessor_d6_canonical_hash);
  put_u64(out, value.predecessor_d6_session_image_digest);
  put_u64(out, value.predecessor_d6_proposal_digest);
  put_receipt(out, value.predecessor_d6_migration);
  out.insert(out.end(), value.predecessor_d6_wire_sha256.begin(),
             value.predecessor_d6_wire_sha256.end());
  put_u64(out, value.proposal_digest); put_receipt(out, value.migration);
  put_session(out, value.session);
  put_u32(out, value.cutsets.version); put_u64(out, value.cutsets.epoch);
  put_u8(out, value.cutsets.closed_cutset_id);
  put_u8(out, value.cutsets.pending_cutset_id);
  put_u8(out, value.cutsets.reroute_required ? 1U : 0U);
  put_u8(out, value.cutsets.reroute_count);
  put_u64(out, value.cutsets.challenged_route_id);
  put_u32(out, value.transcript.version); put_u32(out, value.transcript.entry_count);
  for (const auto& entry : value.transcript.entries) {
    put_u8(out, static_cast<std::uint8_t>(entry.intent.kind));
    put_u64(out, entry.intent.route_id); put_u64(out, entry.intent.transition_id);
    put_u64(out, entry.intent.authority_head); put_u64(out, entry.intent.target_tick);
    put_u64(out, entry.canonical_hash);
  }
  put_u64(out, value.transcript.final_canonical_hash);
  put_u64(out, value.canonical_hash);
}

[[nodiscard]] bool get_state(
    Reader& in, campaign::D7CampaignPersistenceImageV1& value) noexcept {
  if (!in.u32(value.version) || !in.u64(value.predecessor_d6_canonical_hash) ||
      !in.u64(value.predecessor_d6_session_image_digest) ||
      !in.u64(value.predecessor_d6_proposal_digest) ||
      !get_receipt(in, value.predecessor_d6_migration))
    return false;
  for (auto& byte : value.predecessor_d6_wire_sha256) {
    std::uint8_t raw = 0U;
    if (!in.u8(raw)) return false;
    byte = static_cast<std::byte>(raw);
  }
  if (!in.u64(value.proposal_digest) || !get_receipt(in, value.migration) ||
      !get_session(in, value.session) || !in.u32(value.cutsets.version) ||
      !in.u64(value.cutsets.epoch) || !in.u8(value.cutsets.closed_cutset_id) ||
      !in.u8(value.cutsets.pending_cutset_id) ||
      !in.boolean(value.cutsets.reroute_required) ||
      !in.u8(value.cutsets.reroute_count) ||
      !in.u64(value.cutsets.challenged_route_id) ||
      !in.u32(value.transcript.version) ||
      !in.u32(value.transcript.entry_count) ||
      value.transcript.entry_count > value.transcript.entries.size()) return false;
  for (auto& entry : value.transcript.entries) {
    std::uint8_t kind = 0U;
    if (!in.u8(kind) || kind > static_cast<std::uint8_t>(
                            high::HighDimensionIntentKind::SettleTransition) ||
        !in.u64(entry.intent.route_id) ||
        !in.u64(entry.intent.transition_id) ||
        !in.u64(entry.intent.authority_head) ||
        !in.u64(entry.intent.target_tick) || !in.u64(entry.canonical_hash))
      return false;
    entry.intent.kind = static_cast<high::HighDimensionIntentKind>(kind);
  }
  return in.u64(value.transcript.final_canonical_hash) &&
         in.u64(value.canonical_hash);
}

[[nodiscard]] bool zero_sha(const std::array<std::byte, 32U>& value) noexcept {
  return std::all_of(value.begin(), value.end(),
                     [](std::byte byte) { return byte == std::byte{0}; });
}

[[nodiscard]] bool valid_shape(
    const D7PersistencePackageV1& package) {
  const auto& state = package.state;
  if (package.version != kD7PersistenceWireVersionV1 ||
      package.predecessor_d6_wire.empty() ||
      package.predecessor_d6_wire.size() > d6::v1::kMaximumD6PersistenceWireBytes ||
      state.version != campaign::kD7CampaignPersistenceImageVersionV1 ||
      state.predecessor_d6_canonical_hash == 0U ||
      zero_sha(state.predecessor_d6_wire_sha256) ||
      d7_sha256_v1(package.predecessor_d6_wire) !=
          state.predecessor_d6_wire_sha256 ||
      state.predecessor_d6_session_image_digest == 0U ||
      state.predecessor_d6_proposal_digest == 0U ||
      state.proposal_digest == 0U || state.session.dimension != 7U ||
      !state.session.active ||
      state.session.runtime_scope != high::HighDimensionRuntimeScope::TopologyOnly ||
      state.session.threat_resolution_operational ||
      state.session.image_digest == 0U ||
      state.session.image_digest !=
          high::compute_high_dimension_session_image_digest(state.session) ||
      state.cutsets.version != campaign::kD7CutsetPolicyVersionV1 ||
      state.cutsets.closed_cutset_id > 2U ||
      state.cutsets.pending_cutset_id > 2U || state.cutsets.reroute_count > 1U ||
      state.transcript.version != campaign::kD7CampaignStateVersionV1 ||
      state.transcript.entry_count > state.transcript.entries.size() ||
      state.canonical_hash == 0U ||
      state.transcript.final_canonical_hash != state.canonical_hash ||
      package.migration.receipt != state.migration ||
      package.migration.original_bytes.empty() ||
      package.migration.successor_bytes.empty() ||
      package.migration.original_bytes.size() >
          migration::kMaximumHighDimensionMigrationBytes ||
      package.migration.successor_bytes.size() >
          migration::kMaximumHighDimensionMigrationBytes ||
      migration::document_digest(package.migration.original_bytes) !=
          state.migration.source_digest ||
      migration::document_digest(package.migration.successor_bytes) !=
          state.migration.destination_digest)
    return false;
  campaign::D7PredecessorD6IdentityV1 predecessor{};
  campaign::D7ProgressionProposalV1 predecessor_binding{};
  predecessor_binding.actor_identity = state.session.actor_identity;
  predecessor_binding.predecessor_d6_canonical_hash =
      state.predecessor_d6_canonical_hash;
  predecessor_binding.predecessor_d6_session_image_digest =
      state.predecessor_d6_session_image_digest;
  predecessor_binding.predecessor_d6_proposal_digest =
      state.predecessor_d6_proposal_digest;
  predecessor_binding.predecessor_d6_migration =
      state.predecessor_d6_migration;
  predecessor_binding.predecessor_d6_wire_sha256 =
      state.predecessor_d6_wire_sha256;
  if (!campaign::admit_d7_predecessor_d6_wire_v1(
          package.predecessor_d6_wire, predecessor_binding, predecessor))
    return false;
  migration::SessionDocument successor{};
  if (migration::decode_document(package.migration.successor_bytes, successor) !=
          migration::MigrationError::None ||
      successor.receipt != state.migration) return false;
  for (std::size_t index = 0U; index < state.transcript.entries.size(); ++index) {
    const auto& entry = state.transcript.entries[index];
    if (index < state.transcript.entry_count) {
      if (entry.canonical_hash == 0U ||
          entry.intent.kind > high::HighDimensionIntentKind::SettleTransition)
        return false;
    } else if (entry.intent != campaign::D7IntentV1{} ||
               entry.canonical_hash != 0U) {
      return false;
    }
  }
  return true;
}

}  // namespace

std::array<std::byte, 32U> d7_sha256_v1(
    std::span<const std::byte> bytes) noexcept {
  return d6::v1::compute_d6_persistence_payload_sha256_v1(bytes);
}

D7PersistenceStatusV1 encode_d7_persistence_package_v1(
    const D7PersistencePackageV1& source,
    std::vector<std::byte>& output) noexcept {
  try {
    if (!valid_shape(source)) return D7PersistenceStatusV1::InvalidPayload;
    std::vector<std::byte> payload{};
    payload.reserve(4096U + source.predecessor_d6_wire.size() +
                    source.migration.original_bytes.size() +
                    source.migration.successor_bytes.size());
    put_u32(payload, static_cast<std::uint32_t>(source.predecessor_d6_wire.size()));
    payload.insert(payload.end(), source.predecessor_d6_wire.begin(),
                   source.predecessor_d6_wire.end());
    put_state(payload, source.state);
    put_u32(payload, static_cast<std::uint32_t>(source.migration.original_bytes.size()));
    payload.insert(payload.end(), source.migration.original_bytes.begin(),
                   source.migration.original_bytes.end());
    put_u32(payload, static_cast<std::uint32_t>(source.migration.successor_bytes.size()));
    payload.insert(payload.end(), source.migration.successor_bytes.begin(),
                   source.migration.successor_bytes.end());
    if (payload.size() > kMaximumD7PersistencePayloadBytesV1)
      return D7PersistenceStatusV1::LimitExceeded;
    std::vector<std::byte> candidate{};
    candidate.reserve(kD7PersistenceWireHeaderBytesV1 + payload.size());
    candidate.insert(candidate.end(), kMagic.begin(), kMagic.end());
    put_u32(candidate, kD7PersistenceWireVersionV1);
    put_u32(candidate, kD7PersistenceLittleEndianMarkerV1);
    put_u64(candidate, payload.size()); put_u64(candidate, checksum(payload));
    const auto digest = d7_sha256_v1(payload);
    candidate.insert(candidate.end(), digest.begin(), digest.end());
    candidate.insert(candidate.end(), payload.begin(), payload.end());
    if (candidate.size() > kMaximumD7PersistenceWireBytesV1)
      return D7PersistenceStatusV1::LimitExceeded;
    output = std::move(candidate);
    return D7PersistenceStatusV1::Encoded;
  } catch (const std::bad_alloc&) {
    return D7PersistenceStatusV1::AllocationFailure;
  } catch (const std::length_error&) {
    return D7PersistenceStatusV1::LimitExceeded;
  }
}

D7PersistenceStatusV1 decode_d7_persistence_package_v1(
    std::span<const std::byte> bytes, D7PersistencePackageV1& output) noexcept {
  try {
    if (bytes.size() < kD7PersistenceWireHeaderBytesV1)
      return D7PersistenceStatusV1::Truncated;
    if (!std::equal(kMagic.begin(), kMagic.end(), bytes.begin()))
      return D7PersistenceStatusV1::InvalidPayload;
    Reader header{bytes.subspan(4U, kD7PersistenceWireHeaderBytesV1 - 4U)};
    std::uint32_t version = 0U, endian = 0U;
    std::uint64_t payload_size = 0U, expected_checksum = 0U;
    std::array<std::byte, 32U> expected_digest{};
    if (!header.u32(version) || !header.u32(endian) ||
        !header.u64(payload_size) || !header.u64(expected_checksum))
      return D7PersistenceStatusV1::Truncated;
    for (auto& byte : expected_digest) {
      std::uint8_t raw = 0U;
      if (!header.u8(raw)) return D7PersistenceStatusV1::Truncated;
      byte = static_cast<std::byte>(raw);
    }
    if (!header.done()) return D7PersistenceStatusV1::Truncated;
    if (version != kD7PersistenceWireVersionV1)
      return D7PersistenceStatusV1::UnsupportedVersion;
    if (endian != kD7PersistenceLittleEndianMarkerV1 ||
        payload_size > kMaximumD7PersistencePayloadBytesV1)
      return D7PersistenceStatusV1::InvalidPayload;
    if (payload_size != bytes.size() - kD7PersistenceWireHeaderBytesV1)
      return D7PersistenceStatusV1::Truncated;
    const auto payload = bytes.subspan(kD7PersistenceWireHeaderBytesV1);
    if (checksum(payload) != expected_checksum)
      return D7PersistenceStatusV1::ChecksumMismatch;
    if (d7_sha256_v1(payload) != expected_digest)
      return D7PersistenceStatusV1::DigestMismatch;
    Reader in{payload};
    D7PersistencePackageV1 candidate{};
    std::uint32_t predecessor_size = 0U, source_size = 0U, successor_size = 0U;
    if (!in.u32(predecessor_size) ||
        predecessor_size > d6::v1::kMaximumD6PersistenceWireBytes ||
        !in.bytes_into(predecessor_size, candidate.predecessor_d6_wire) ||
        !get_state(in, candidate.state) || !in.u32(source_size) ||
        source_size > migration::kMaximumHighDimensionMigrationBytes ||
        !in.bytes_into(source_size, candidate.migration.original_bytes) ||
        !in.u32(successor_size) ||
        successor_size > migration::kMaximumHighDimensionMigrationBytes ||
        !in.bytes_into(successor_size, candidate.migration.successor_bytes) ||
        !in.done()) return D7PersistenceStatusV1::InvalidPayload;
    candidate.migration.receipt = candidate.state.migration;
    if (!valid_shape(candidate)) return D7PersistenceStatusV1::InvalidPayload;
    output = std::move(candidate);
    return D7PersistenceStatusV1::Decoded;
  } catch (const std::bad_alloc&) {
    return D7PersistenceStatusV1::AllocationFailure;
  } catch (const std::length_error&) {
    return D7PersistenceStatusV1::LimitExceeded;
  }
}

D7PersistenceStatusV1 export_d7_persistence_package_v1(
    const campaign::D7CampaignStateV1& source,
    D7PersistencePackageV1& output) noexcept {
  try {
    campaign::D7CampaignPersistenceImageV1 image{};
    std::shared_ptr<const campaign::D7CampaignPersistenceMaterialV1> material{};
    if (!source.export_persistence_image(image) ||
        !source.export_persistence_material(material) || !material)
      return D7PersistenceStatusV1::InvalidPayload;
    D7PersistencePackageV1 candidate{};
    candidate.predecessor_d6_wire = material->predecessor_d6_wire;
    candidate.state = image;
    candidate.migration = material->migration;
    if (!valid_shape(candidate)) return D7PersistenceStatusV1::InvalidPayload;
    output = std::move(candidate);
    return D7PersistenceStatusV1::Encoded;
  } catch (const std::bad_alloc&) {
    return D7PersistenceStatusV1::AllocationFailure;
  }
}

}  // namespace latticewake::persistence::d7::v1
