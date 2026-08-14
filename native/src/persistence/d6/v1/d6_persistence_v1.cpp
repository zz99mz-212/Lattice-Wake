#include "persistence/d6/v1/d6_persistence_v1.hpp"


#include <limits>
#include <new>

namespace latticewake::persistence::d6::v1 {
namespace {

constexpr std::array<std::byte, 4> kMagic = {std::byte{'L'}, std::byte{'W'},
                                               std::byte{'D'}, std::byte{'6'}};
constexpr std::size_t kHeaderBytes = 60U;
static_assert(kHeaderBytes == kD6PersistenceWireHeaderBytes);
constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

void append_u8(std::vector<std::byte>& out, std::uint8_t value) {
  out.push_back(static_cast<std::byte>(value));
}
void append_u16(std::vector<std::byte>& out, std::uint16_t value) {
  append_u8(out, static_cast<std::uint8_t>(value));
  append_u8(out, static_cast<std::uint8_t>(value >> 8U));
}
void append_u32(std::vector<std::byte>& out, std::uint32_t value) {
  for (unsigned shift = 0U; shift < 32U; shift += 8U)
    append_u8(out, static_cast<std::uint8_t>(value >> shift));
}
void append_u64(std::vector<std::byte>& out, std::uint64_t value) {
  for (unsigned shift = 0U; shift < 64U; shift += 8U)
    append_u8(out, static_cast<std::uint8_t>(value >> shift));
}
void append_i64(std::vector<std::byte>& out, std::int64_t value) {
  append_u64(out, static_cast<std::uint64_t>(value));
}

struct Reader final {
  std::span<const std::byte> bytes{};
  std::size_t offset = 0U;
  [[nodiscard]] bool take_u8(std::uint8_t& value) noexcept {
    if (offset == bytes.size()) return false;
    value = std::to_integer<std::uint8_t>(bytes[offset++]); return true;
  }
  [[nodiscard]] bool take_u16(std::uint16_t& value) noexcept {
    std::uint8_t a = 0U, b = 0U;
    if (!take_u8(a) || !take_u8(b)) return false;
    value = static_cast<std::uint16_t>(a | (static_cast<std::uint16_t>(b) << 8U));
    return true;
  }
  [[nodiscard]] bool take_u32(std::uint32_t& value) noexcept {
    value = 0U; for (unsigned shift = 0U; shift < 32U; shift += 8U) {
      std::uint8_t byte = 0U; if (!take_u8(byte)) return false;
      value |= static_cast<std::uint32_t>(byte) << shift;
    } return true;
  }
  [[nodiscard]] bool take_u64(std::uint64_t& value) noexcept {
    value = 0U; for (unsigned shift = 0U; shift < 64U; shift += 8U) {
      std::uint8_t byte = 0U; if (!take_u8(byte)) return false;
      value |= static_cast<std::uint64_t>(byte) << shift;
    } return true;
  }
  [[nodiscard]] bool take_i64(std::int64_t& value) noexcept {
    std::uint64_t bits = 0U; if (!take_u64(bits)) return false;
    value = static_cast<std::int64_t>(bits); return true;
  }
  [[nodiscard]] bool take_bool(bool& value) noexcept {
    std::uint8_t raw = 0U; if (!take_u8(raw) || raw > 1U) return false;
    value = raw != 0U; return true;
  }
  [[nodiscard]] bool take_bytes(std::size_t count, std::vector<std::byte>& value) {
    if (count > bytes.size() - offset) return false;
    value.assign(bytes.begin() + static_cast<std::ptrdiff_t>(offset),
                 bytes.begin() + static_cast<std::ptrdiff_t>(offset + count));
    offset += count; return true;
  }
  [[nodiscard]] bool done() const noexcept { return offset == bytes.size(); }
};

[[nodiscard]] std::uint64_t checksum(std::span<const std::byte> input) noexcept {
  std::uint64_t value = kFnvOffset;
  for (const std::byte byte : input) { value ^= std::to_integer<std::uint8_t>(byte); value *= kFnvPrime; }
  return value;
}

// SHA-256 is the content-address identity for this standalone durable payload.
// FNV-1a in the adjacent header field remains only a fast accidental-corruption
// checksum; no admission decision relies on it.
[[nodiscard]] std::array<std::byte, 32U> sha256(std::span<const std::byte> input) noexcept {
  constexpr std::array<std::uint32_t, 64U> k{
      0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
  std::array<std::uint32_t, 8U> h{0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
  auto rotr=[](std::uint32_t x,unsigned n) noexcept { return (x>>n)|(x<<(32U-n)); };
  auto block=[&](const std::byte* p) noexcept { std::array<std::uint32_t,64U>w{}; for(unsigned i=0;i<16;++i) w[i]=(std::to_integer<std::uint32_t>(p[4*i])<<24)|(std::to_integer<std::uint32_t>(p[4*i+1])<<16)|(std::to_integer<std::uint32_t>(p[4*i+2])<<8)|std::to_integer<std::uint32_t>(p[4*i+3]); for(unsigned i=16;i<64;++i){auto s0=rotr(w[i-15],7)^rotr(w[i-15],18)^(w[i-15]>>3);auto s1=rotr(w[i-2],17)^rotr(w[i-2],19)^(w[i-2]>>10);w[i]=w[i-16]+s0+w[i-7]+s1;} auto a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],z=h[7];for(unsigned i=0;i<64;++i){auto s1=rotr(e,6)^rotr(e,11)^rotr(e,25);auto ch=(e&f)^((~e)&g);auto t1=z+s1+ch+k[i]+w[i];auto s0=rotr(a,2)^rotr(a,13)^rotr(a,22);auto maj=(a&b)^(a&c)^(b&c);auto t2=s0+maj;z=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;}h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=z;};
  std::size_t offset=0; while(offset+64U<=input.size()){block(input.data()+offset);offset+=64U;} std::array<std::byte,128U> tail{};const auto remain=input.size()-offset;for(std::size_t i=0;i<remain;++i)tail[i]=input[offset+i];tail[remain]=std::byte{0x80};const auto bits=static_cast<std::uint64_t>(input.size())*8U;const auto pad=remain>=56U?128U:64U;for(unsigned i=0;i<8;++i)tail[pad-1U-i]=static_cast<std::byte>(bits>>(i*8U));block(tail.data());if(pad==128U)block(tail.data()+64U);std::array<std::byte,32U> out{};for(unsigned i=0;i<8;++i)for(unsigned j=0;j<4;++j)out[4*i+j]=static_cast<std::byte>(h[i]>>(24U-8U*j));return out;
}

void append_heads(std::vector<std::byte>& out,
                  const migrations::high_dimensions::ContractHeads& value) {
  append_u64(out, value.universe_head); append_u64(out, value.topology_head);
  append_u64(out, value.law_head); append_u64(out, value.content_head);
}
[[nodiscard]] bool read_heads(Reader& in,
                               migrations::high_dimensions::ContractHeads& value) noexcept {
  return in.take_u64(value.universe_head) && in.take_u64(value.topology_head) &&
         in.take_u64(value.law_head) && in.take_u64(value.content_head);
}
void append_receipt(std::vector<std::byte>& out,
                    const migrations::high_dimensions::MigrationReceipt& value) {
  append_u32(out, value.tool_version); append_u32(out, value.policy_version);
  append_u8(out, value.predecessor_dimension); append_u8(out, value.successor_dimension);
  append_u64(out, value.predecessor_schema_digest); append_u64(out, value.successor_schema_digest);
  append_heads(out, value.predecessor_heads); append_heads(out, value.successor_heads);
  append_u64(out, value.policy_digest); append_u64(out, value.policy_evidence_head);
  append_u64(out, value.source_digest); append_u64(out, value.destination_digest);
}
[[nodiscard]] bool read_receipt(Reader& in,
                                 migrations::high_dimensions::MigrationReceipt& value) noexcept {
  return in.take_u32(value.tool_version) && in.take_u32(value.policy_version) &&
         in.take_u8(value.predecessor_dimension) && in.take_u8(value.successor_dimension) &&
         in.take_u64(value.predecessor_schema_digest) && in.take_u64(value.successor_schema_digest) &&
         read_heads(in, value.predecessor_heads) && read_heads(in, value.successor_heads) &&
         in.take_u64(value.policy_digest) && in.take_u64(value.policy_evidence_head) &&
         in.take_u64(value.source_digest) && in.take_u64(value.destination_digest);
}

void append_session(std::vector<std::byte>& out,
                    const sim::progression::high_dimensions::HighDimensionSessionImage& value) {
  append_u32(out, value.version); append_u8(out, value.active ? 1U : 0U);
  append_u8(out, value.objective_complete ? 1U : 0U); append_u8(out, value.dimension);
  append_u64(out, value.policy_digest); append_u64(out, value.migration_destination_digest);
  append_u64(out, value.external_authority_contract_id); append_u64(out, value.external_authority_head);
  append_u64(out, value.external_attestation_digest); append_u64(out, value.substrate_manifest_digest);
  append_u64(out, value.substrate_chunk_digest); append_u64(out, value.substrate_evidence_head);
  append_u64(out, value.tick); append_u64(out, value.canonical_head); append_u64(out, value.actor_identity);
  append_u64(out, value.predecessor_campaign_hash); append_u8(out, static_cast<std::uint8_t>(value.runtime_scope));
  append_u64(out, value.inherited_energy); append_u64(out, value.inherited_cooldown_until_tick);
  append_u8(out, value.threat_resolution_operational ? 1U : 0U); append_u64(out, value.node_id);
  for (const auto axis : value.axes) append_i64(out, axis);
  append_u16(out, value.used_axis_mask); append_u64(out, value.selected_route_id);
  append_u8(out, value.next_route_step); append_u8(out, value.transit_pending ? 1U : 0U);
  append_u64(out, value.pending_transition_id); append_u64(out, value.arrival_tick); append_u64(out, value.image_digest);
}
[[nodiscard]] bool read_session(Reader& in,
    sim::progression::high_dimensions::HighDimensionSessionImage& value) noexcept {
  std::uint8_t scope = 0U;
  if (!in.take_u32(value.version) || !in.take_bool(value.active) || !in.take_bool(value.objective_complete) ||
      !in.take_u8(value.dimension) || !in.take_u64(value.policy_digest) ||
      !in.take_u64(value.migration_destination_digest) || !in.take_u64(value.external_authority_contract_id) ||
      !in.take_u64(value.external_authority_head) || !in.take_u64(value.external_attestation_digest) ||
      !in.take_u64(value.substrate_manifest_digest) || !in.take_u64(value.substrate_chunk_digest) ||
      !in.take_u64(value.substrate_evidence_head) || !in.take_u64(value.tick) ||
      !in.take_u64(value.canonical_head) || !in.take_u64(value.actor_identity) ||
      !in.take_u64(value.predecessor_campaign_hash) || !in.take_u8(scope) ||
      !in.take_u64(value.inherited_energy) || !in.take_u64(value.inherited_cooldown_until_tick) ||
      !in.take_bool(value.threat_resolution_operational) || !in.take_u64(value.node_id)) return false;
  if (scope != static_cast<std::uint8_t>(sim::progression::high_dimensions::HighDimensionRuntimeScope::TraversalConsequences)) return false;
  value.runtime_scope = static_cast<sim::progression::high_dimensions::HighDimensionRuntimeScope>(scope);
  for (auto& axis : value.axes) if (!in.take_i64(axis)) return false;
  return in.take_u16(value.used_axis_mask) && in.take_u64(value.selected_route_id) &&
         in.take_u8(value.next_route_step) && in.take_bool(value.transit_pending) &&
         in.take_u64(value.pending_transition_id) && in.take_u64(value.arrival_tick) &&
         in.take_u64(value.image_digest);
}

void append_state(std::vector<std::byte>& out,
                  const sim::progression::d6::v1::D6CampaignPersistenceImage& value) {
  append_u32(out, value.version); append_u64(out, value.predecessor_campaign_hash);
  append_u64(out, value.predecessor_d5_image_digest); append_u64(out, value.proposal_digest);
  append_receipt(out, value.migration); append_session(out, value.session);
  append_u32(out, value.transcript.version); append_u32(out, static_cast<std::uint32_t>(value.transcript.entry_count));
  for (const auto& entry : value.transcript.entries) {
    append_u8(out, static_cast<std::uint8_t>(entry.intent.kind)); append_u64(out, entry.intent.route_id);
    append_u64(out, entry.intent.transition_id); append_u64(out, entry.intent.authority_head);
    append_u64(out, entry.intent.target_tick); append_u64(out, entry.canonical_hash);
  }
  append_u64(out, value.transcript.final_canonical_hash); append_u64(out, value.canonical_hash);
}
[[nodiscard]] bool read_state(Reader& in,
    sim::progression::d6::v1::D6CampaignPersistenceImage& value) noexcept {
  std::uint32_t count = 0U;
  if (!in.take_u32(value.version) || !in.take_u64(value.predecessor_campaign_hash) ||
      !in.take_u64(value.predecessor_d5_image_digest) || !in.take_u64(value.proposal_digest) ||
      !read_receipt(in, value.migration) || !read_session(in, value.session) ||
      !in.take_u32(value.transcript.version) || !in.take_u32(count) ||
      count > value.transcript.entries.size()) return false;
  value.transcript.entry_count = count;
  for (auto& entry : value.transcript.entries) {
    std::uint8_t kind = 0U;
    if (!in.take_u8(kind) || kind < static_cast<std::uint8_t>(sim::progression::high_dimensions::HighDimensionIntentKind::SelectRoute) ||
        kind > static_cast<std::uint8_t>(sim::progression::high_dimensions::HighDimensionIntentKind::AdvanceToCooldown) ||
        !in.take_u64(entry.intent.route_id) || !in.take_u64(entry.intent.transition_id) ||
        !in.take_u64(entry.intent.authority_head) || !in.take_u64(entry.intent.target_tick) || !in.take_u64(entry.canonical_hash)) return false;
    entry.intent.kind = static_cast<sim::progression::high_dimensions::HighDimensionIntentKind>(kind);
    const auto index = static_cast<std::size_t>(&entry - value.transcript.entries.data());
    if (index >= count &&
        (entry.intent.kind != sim::progression::high_dimensions::HighDimensionIntentKind::SelectRoute ||
         entry.intent.route_id != 0U || entry.intent.transition_id != 0U ||
         entry.intent.authority_head != 0U || entry.intent.target_tick != 0U ||
         entry.canonical_hash != 0U)) return false;
  }
  return in.take_u64(value.transcript.final_canonical_hash) && in.take_u64(value.canonical_hash);
}

[[nodiscard]] bool canonical_state_shape(
    const sim::progression::d6::v1::D6CampaignPersistenceImage& value) noexcept {
  if (value.version !=
          sim::progression::d6::v1::kD6CampaignPersistenceImageVersion ||
      value.transcript.version !=
          sim::progression::d6::v1::kD6CampaignStateVersion ||
      value.transcript.entry_count > value.transcript.entries.size() ||
      value.canonical_hash == 0U ||
      value.transcript.final_canonical_hash != value.canonical_hash) {
    return false;
  }
  for (std::size_t index = 0U; index < value.transcript.entry_count; ++index) {
    const auto& entry = value.transcript.entries[index];
    if (entry.canonical_hash == 0U ||
        entry.intent.kind < sim::progression::high_dimensions::
                                HighDimensionIntentKind::SelectRoute ||
        entry.intent.kind > sim::progression::high_dimensions::
                                HighDimensionIntentKind::AdvanceToCooldown) {
      return false;
    }
  }
  for (std::size_t index = value.transcript.entry_count;
       index < value.transcript.entries.size(); ++index) {
    const auto& entry = value.transcript.entries[index];
    if (entry.intent.kind != sim::progression::high_dimensions::
                                 HighDimensionIntentKind::SelectRoute ||
        entry.intent.route_id != 0U || entry.intent.transition_id != 0U ||
        entry.intent.authority_head != 0U || entry.intent.target_tick != 0U ||
        entry.canonical_hash != 0U) {
      return false;
    }
  }
  return true;
}

}  // namespace

std::array<std::byte, 32U> compute_d6_persistence_payload_sha256_v1(
    const std::span<const std::byte> payload) noexcept {
  return sha256(payload);
}

D6PersistenceStatusV1 encode_d6_persistence_package_v1(
    const D6PersistencePackageV1& source, std::vector<std::byte>& encoded) noexcept {
  try {
    if (source.version != kD6PersistenceWireVersion ||
        !canonical_state_shape(source.state) ||
        source.migration.receipt != source.state.migration ||
        source.migration.original_bytes.empty() || source.migration.successor_bytes.empty() ||
        source.migration.original_bytes.size() > kMaximumD6PersistenceMigrationBytes ||
        source.migration.successor_bytes.size() > kMaximumD6PersistenceMigrationBytes ||
        source.predecessor_save.empty() ||
        source.predecessor_save.size() > kMaximumArtifactHeaderBytes + kMaximumArtifactPayloadBytes) return D6PersistenceStatusV1::InvalidPayload;
    ResumableSave predecessor{};
    if (decode_resumable_save(source.predecessor_save, predecessor) != ArtifactError::None ||
        predecessor.phase != sim::progression::CampaignPhase::D5 ||
        predecessor.campaign_state == nullptr ||
        predecessor.campaign_state->campaign_hash != source.state.predecessor_campaign_hash)
      return D6PersistenceStatusV1::InvalidPayload;
    std::vector<std::byte> payload;
    payload.reserve(4096U + source.predecessor_save.size() + source.migration.original_bytes.size() + source.migration.successor_bytes.size());
    append_u32(payload, static_cast<std::uint32_t>(source.predecessor_save.size()));
    payload.insert(payload.end(), source.predecessor_save.begin(), source.predecessor_save.end());
    append_state(payload, source.state);
    append_u32(payload, static_cast<std::uint32_t>(source.migration.original_bytes.size()));
    payload.insert(payload.end(), source.migration.original_bytes.begin(), source.migration.original_bytes.end());
    append_u32(payload, static_cast<std::uint32_t>(source.migration.successor_bytes.size()));
    payload.insert(payload.end(), source.migration.successor_bytes.begin(), source.migration.successor_bytes.end());
    if (payload.size() > kMaximumD6PersistencePayloadBytes) return D6PersistenceStatusV1::LimitExceeded;
    std::vector<std::byte> candidate;
    candidate.reserve(kHeaderBytes + payload.size()); candidate.insert(candidate.end(), kMagic.begin(), kMagic.end());
    append_u32(candidate, kD6PersistenceWireVersion); append_u32(candidate, kD6PersistenceLittleEndianMarker);
    append_u64(candidate, static_cast<std::uint64_t>(payload.size())); append_u64(candidate, checksum(payload));
    const auto digest = sha256(payload); candidate.insert(candidate.end(), digest.begin(), digest.end());
    candidate.insert(candidate.end(), payload.begin(), payload.end());
    if (candidate.size() > kMaximumD6PersistenceWireBytes)
      return D6PersistenceStatusV1::LimitExceeded;
    encoded = std::move(candidate); return D6PersistenceStatusV1::Encoded;
  } catch (const std::bad_alloc&) { return D6PersistenceStatusV1::AllocationFailure;
  } catch (const std::length_error&) { return D6PersistenceStatusV1::LimitExceeded; }
}

D6PersistenceStatusV1 decode_d6_persistence_package_v1(
    std::span<const std::byte> encoded, D6PersistencePackageV1& decoded) noexcept {
  try {
    if (encoded.size() < kHeaderBytes) return D6PersistenceStatusV1::Truncated;
    for (std::size_t index = 0U; index < kMagic.size(); ++index) if (encoded[index] != kMagic[index]) return D6PersistenceStatusV1::InvalidPayload;
    Reader header{encoded.subspan(4U, kHeaderBytes - 4U)}; std::uint32_t version = 0U, endian = 0U; std::uint64_t bytes = 0U, expected = 0U;
    std::array<std::byte,32U> expected_digest{};
    if (!header.take_u32(version) || !header.take_u32(endian) || !header.take_u64(bytes) || !header.take_u64(expected)) return D6PersistenceStatusV1::Truncated;
    for(auto& byte: expected_digest){std::uint8_t raw=0U;if(!header.take_u8(raw))return D6PersistenceStatusV1::Truncated;byte=static_cast<std::byte>(raw);} if (!header.done()) return D6PersistenceStatusV1::Truncated;
    if (version != kD6PersistenceWireVersion) return D6PersistenceStatusV1::UnsupportedVersion;
    if (endian != kD6PersistenceLittleEndianMarker || bytes > kMaximumD6PersistencePayloadBytes) return D6PersistenceStatusV1::InvalidPayload;
    if (bytes != encoded.size() - kHeaderBytes) return D6PersistenceStatusV1::Truncated;
    const auto payload = encoded.subspan(kHeaderBytes); if (checksum(payload) != expected) return D6PersistenceStatusV1::ChecksumMismatch;
    if (sha256(payload) != expected_digest) return D6PersistenceStatusV1::DigestMismatch;
    Reader in{payload}; D6PersistencePackageV1 candidate{};
    std::uint32_t predecessor_bytes = 0U;
    if (!in.take_u32(predecessor_bytes) || predecessor_bytes == 0U ||
        predecessor_bytes > kMaximumArtifactHeaderBytes + kMaximumArtifactPayloadBytes ||
        !in.take_bytes(predecessor_bytes, candidate.predecessor_save)) return D6PersistenceStatusV1::InvalidPayload;
    if (!read_state(in, candidate.state)) return D6PersistenceStatusV1::InvalidPayload;
    std::uint32_t original = 0U, successor = 0U;
    if (!in.take_u32(original) || original == 0U || original > kMaximumD6PersistenceMigrationBytes || !in.take_bytes(original, candidate.migration.original_bytes) ||
        !in.take_u32(successor) || successor == 0U || successor > kMaximumD6PersistenceMigrationBytes || !in.take_bytes(successor, candidate.migration.successor_bytes) || !in.done()) return D6PersistenceStatusV1::InvalidPayload;
    candidate.migration.receipt = candidate.state.migration;
    ResumableSave predecessor{};
    if (decode_resumable_save(candidate.predecessor_save, predecessor) != ArtifactError::None ||
        predecessor.phase != sim::progression::CampaignPhase::D5 ||
        predecessor.campaign_state == nullptr ||
        predecessor.campaign_state->campaign_hash != candidate.state.predecessor_campaign_hash)
      return D6PersistenceStatusV1::InvalidPayload;
    decoded = std::move(candidate); return D6PersistenceStatusV1::Decoded;
  } catch (const std::bad_alloc&) { return D6PersistenceStatusV1::AllocationFailure;
  } catch (const std::length_error&) { return D6PersistenceStatusV1::LimitExceeded; }
}

D6PersistenceStatusV1 export_d6_persistence_package_v1(
    const sim::Simulation& source, D6PersistencePackageV1& output) noexcept {
  try {
    sim::progression::d6::v1::D6CampaignPersistenceImage state{};
    std::shared_ptr<const sim::progression::d6::v1::D6CampaignPersistenceMaterialV1>
        material{};
    if (!source.export_d6_campaign_state(state) ||
        !source.export_d6_persistence_material(material) || material == nullptr ||
        material->predecessor_campaign.phase != sim::progression::CampaignPhase::D5 ||
        material->predecessor_campaign.campaign_hash !=
            state.predecessor_campaign_hash ||
        material->predecessor_campaign.d5.image_digest !=
            state.predecessor_d5_image_digest ||
        material->migration.receipt != state.migration ||
        material->migration.original_bytes.empty() ||
        material->migration.successor_bytes.empty() ||
        material->migration.original_bytes.size() >
            kMaximumD6PersistenceMigrationBytes ||
        material->migration.successor_bytes.size() >
            kMaximumD6PersistenceMigrationBytes) {
      return D6PersistenceStatusV1::StateRejected;
    }

    std::shared_ptr<const ResumableClimateSetup> climate_setup{};
    const bool climate_enabled =
        material->predecessor_campaign.d4_anchor.d4.climate.enabled;
    if (climate_enabled !=
        static_cast<bool>(material->predecessor_climate_setup)) {
      return D6PersistenceStatusV1::StateRejected;
    }
    if (climate_enabled) {
      const auto& source_setup = *material->predecessor_climate_setup;
      if (source_setup.emitted_event_count >
          source_setup.emitted_events.size()) {
        return D6PersistenceStatusV1::StateRejected;
      }
      auto retained_setup = std::make_shared<ResumableClimateSetup>();
      retained_setup->manifest = source_setup.manifest;
      retained_setup->evolution_contract_version =
          source_setup.evolution_contract_version;
      retained_setup->manifest_digest = source_setup.manifest_digest;
      retained_setup->input_digest = source_setup.input_digest;
      retained_setup->output_digest = source_setup.output_digest;
      retained_setup->universe_tick = source_setup.universe_tick;
      retained_setup->deterministic_seed = source_setup.deterministic_seed;
      retained_setup->scalar_cpu_fallback_complete =
          source_setup.scalar_cpu_fallback_complete;
      retained_setup->emitted_event_count = source_setup.emitted_event_count;
      for (std::size_t index = 0U;
           index < retained_setup->emitted_event_count; ++index) {
        retained_setup->emitted_events[index] = source_setup.emitted_events[index];
      }
      climate_setup = std::move(retained_setup);
    }

    // Aliasing shares the immutable cutover material rather than copying a
    // second CampaignStateImage.  The artifact encoder consumes it
    // synchronously and retains no pointer in the resulting wire bytes.
    const std::shared_ptr<const sim::progression::CampaignStateImage>
        predecessor_campaign{material, &material->predecessor_campaign};
    ResumableSave predecessor{};
    predecessor.base_state = material->predecessor_campaign.d4_anchor;
    predecessor.phase = sim::progression::CampaignPhase::D5;
    predecessor.source_schema = ResumableSaveSourceSchema::CampaignStateV11;
    predecessor.campaign_state = predecessor_campaign;
    predecessor.climate_setup = std::move(climate_setup);

    D6PersistencePackageV1 candidate{};
    if (encode_resumable_save(predecessor, candidate.predecessor_save) !=
        ArtifactError::None) {
      return D6PersistenceStatusV1::StateRejected;
    }
    candidate.state = state;
    candidate.migration = material->migration;
    if (candidate.predecessor_save.empty() ||
        candidate.predecessor_save.size() >
            kMaximumArtifactHeaderBytes + kMaximumArtifactPayloadBytes) {
      return D6PersistenceStatusV1::LimitExceeded;
    }
    output = std::move(candidate);
    return D6PersistenceStatusV1::Encoded;
  } catch (const std::bad_alloc&) {
    return D6PersistenceStatusV1::AllocationFailure;
  } catch (const std::length_error&) {
    return D6PersistenceStatusV1::LimitExceeded;
  }
}

}  // namespace latticewake::persistence::d6::v1
