#include "content/mixed_v2/mixed_seven_reader_v1.hpp"

#include <array>
#include <cstring>

namespace latticewake::content::mixed_v2 {
namespace {

constexpr std::uint32_t kMagic = 0x3256534dU;  // Explicit little-endian "MSV2".
constexpr std::uint16_t kVersion = 1U;
constexpr std::uint16_t kSchemaVersion = 2U;
constexpr std::uint32_t kProfileGeneration = 2U;
constexpr std::uint8_t kLaneCount = 8U;
constexpr std::uint8_t kActorCount = 7U;
constexpr std::uint8_t kBossCount = 1U;
constexpr std::uint8_t kLoreCount = 4U;

class Reader final {
 public:
  explicit Reader(std::span<const std::byte> bytes) noexcept : bytes_(bytes) {}
  [[nodiscard]] std::size_t consumed() const noexcept { return cursor_; }
  [[nodiscard]] std::size_t remaining() const noexcept { return bytes_.size() - cursor_; }
  [[nodiscard]] bool u8(std::uint8_t& value) noexcept {
    if (remaining() < 1U) return false;
    value = std::to_integer<std::uint8_t>(bytes_[cursor_++]);
    return true;
  }
  [[nodiscard]] bool u16(std::uint16_t& value) noexcept {
    std::uint8_t low = 0U;
    std::uint8_t high = 0U;
    if (!u8(low) || !u8(high)) return false;
    const std::uint16_t low_word = static_cast<std::uint16_t>(low);
    const std::uint16_t high_word = static_cast<std::uint16_t>(
        static_cast<std::uint16_t>(high) * UINT16_C(256));
    value = static_cast<std::uint16_t>(low_word | high_word);
    return true;
  }
  [[nodiscard]] bool u32(std::uint32_t& value) noexcept {
    value = 0U;
    for (std::uint8_t shift = 0U; shift < 32U; shift += 8U) {
      std::uint8_t byte = 0U;
      if (!u8(byte)) return false;
      value |= static_cast<std::uint32_t>(byte) << shift;
    }
    return true;
  }
  [[nodiscard]] bool bytes(std::span<std::byte> destination) noexcept {
    if (remaining() < destination.size()) return false;
    for (std::size_t index = 0U; index < destination.size(); ++index) destination[index] = bytes_[cursor_++];
    return true;
  }
  [[nodiscard]] bool copy(std::span<std::byte> destination, std::size_t size) noexcept {
    if (size > destination.size() || remaining() < size) return false;
    for (std::size_t index = 0U; index < size; ++index) destination[index] = bytes_[cursor_++];
    return true;
  }

 private:
  std::span<const std::byte> bytes_;
  std::size_t cursor_ = 0U;
};

[[nodiscard]] bool cancelled(const ReadOptionsV1& options) noexcept {
  return options.cancellation != nullptr && options.cancellation(options.cancellation_context);
}

[[nodiscard]] bool utf8(std::span<const std::byte> bytes) noexcept {
  for (std::size_t index = 0U; index < bytes.size();) {
    const auto first = std::to_integer<std::uint8_t>(bytes[index]);
    if (first <= 0x7fU) { ++index; continue; }
    std::size_t following = 0U;
    std::uint32_t codepoint = 0U;
    std::uint32_t minimum = 0U;
    if (first >= 0xc2U && first <= 0xdfU) { following = 1U; codepoint = first & 0x1fU; minimum = 0x80U; }
    else if (first >= 0xe0U && first <= 0xefU) { following = 2U; codepoint = first & 0x0fU; minimum = 0x800U; }
    else if (first >= 0xf0U && first <= 0xf4U) { following = 3U; codepoint = first & 0x07U; minimum = 0x10000U; }
    else return false;
    if (bytes.size() - index <= following) return false;
    for (std::size_t offset = 1U; offset <= following; ++offset) {
      const auto next = std::to_integer<std::uint8_t>(bytes[index + offset]);
      if ((next & 0xc0U) != 0x80U) return false;
      codepoint = (codepoint << 6U) | (next & 0x3fU);
    }
    if (codepoint < minimum || codepoint > 0x10ffffU || (codepoint >= 0xd800U && codepoint <= 0xdfffU)) return false;
    index += following + 1U;
  }
  return true;
}

[[nodiscard]] int compare(const BindingProposalV1& proposal, std::span<const std::byte> scratch,
                          std::uint16_t left, std::uint16_t right) noexcept {
  const auto a = string_view(proposal, scratch, left);
  const auto b = string_view(proposal, scratch, right);
  const std::size_t shared = a.size() < b.size() ? a.size() : b.size();
  const int ordered = shared == 0U ? 0 : std::memcmp(a.data(), b.data(), shared);
  if (ordered != 0) return ordered;
  return a.size() < b.size() ? -1 : a.size() > b.size() ? 1 : 0;
}

[[nodiscard]] bool equals(const BindingProposalV1& proposal, std::span<const std::byte> scratch,
                          std::uint16_t index, std::string_view expected) noexcept {
  return string_view(proposal, scratch, index) == expected;
}

[[nodiscard]] bool nonempty_field(const BindingProposalV1& proposal, std::span<const std::byte> scratch,
                                  const RecordProposalV1& record, std::string_view key) noexcept {
  for (std::size_t offset = 0U; offset < record.field_count; ++offset) {
    const auto& field = proposal.fields[record.first_field + offset];
    if (equals(proposal, scratch, field.key, key)) return !string_view(proposal, scratch, field.value).empty();
  }
  return false;
}

[[nodiscard]] bool matching_field(const BindingProposalV1& proposal, std::span<const std::byte> scratch,
                                  const RecordProposalV1& record, std::string_view key,
                                  std::string_view expected) noexcept {
  for (std::size_t offset = 0U; offset < record.field_count; ++offset) {
    const auto& field = proposal.fields[record.first_field + offset];
    if (equals(proposal, scratch, field.key, key)) return string_view(proposal, scratch, field.value) == expected;
  }
  return false;
}

[[nodiscard]] bool reference_target_exists(const BindingProposalV1& proposal,
                                           std::span<const std::byte> scratch,
                                           std::uint16_t target, std::string_view category) noexcept {
  for (std::size_t index = 0U; index < proposal.record_count; ++index) {
    const auto& record = proposal.records[index];
    if (equals(proposal, scratch, record.category, category) && record.id == target) return true;
  }
  return false;
}

[[nodiscard]] bool component_exists(const BindingProposalV1& proposal, std::span<const std::byte> scratch,
                                    std::uint16_t target) noexcept {
  for (std::size_t record_index = 0U; record_index < proposal.record_count; ++record_index) {
    const auto& record = proposal.records[record_index];
    if (!equals(proposal, scratch, record.category, "bosses")) continue;
    for (std::size_t field = 0U; field < record.field_count; ++field) {
      const auto& candidate = proposal.fields[record.first_field + field];
      const auto key = string_view(proposal, scratch, candidate.key);
      if ((key == "components.0.id" || key == "components.1.id") && candidate.value == target) return true;
    }
  }
  return false;
}

[[nodiscard]] bool semantic_records(const BindingProposalV1& proposal,
                                    std::span<const std::byte> scratch) noexcept {
  std::size_t profiles = 0U;
  std::size_t faction_catalogs = 0U;
  std::size_t actors = 0U;
  std::size_t bosses = 0U;
  std::size_t lore = 0U;
  std::size_t rosters = 0U;
  std::size_t migrations = 0U;
  for (std::size_t index = 0U; index < proposal.record_count; ++index) {
    const auto& record = proposal.records[index];
    const auto category = string_view(proposal, scratch, record.category);
    if (category == "profile") {
      ++profiles;
      if (!equals(proposal, scratch, record.id, "profile.d4.mixed-seven") ||
          !matching_field(proposal, scratch, record, "generation", "2") ||
          !matching_field(proposal, scratch, record, "dimension", "4")) return false;
    } else if (category == "faction_catalog") {
      ++faction_catalogs;
      if (!equals(proposal, scratch, record.id, "faction-catalog.d4.common") ||
          !matching_field(proposal, scratch, record, "generation", "2")) return false;
    } else if (category == "factions") {
      if (!nonempty_field(proposal, scratch, record, "catalog_id") ||
          !nonempty_field(proposal, scratch, record, "doctrine") ||
          !nonempty_field(proposal, scratch, record, "contradiction")) return false;
    } else if (category == "abilities") {
      if (!nonempty_field(proposal, scratch, record, "tell_ids.0") ||
          !nonempty_field(proposal, scratch, record, "legal_actions.0")) return false;
    } else if (category == "tells") {
      if (!nonempty_field(proposal, scratch, record, "modalities.0") ||
          !nonempty_field(proposal, scratch, record, "presentation.name_key")) return false;
    } else if (category == "actors") {
      ++actors;
      constexpr std::array<std::string_view, 9U> kRequired = {
          "faction_id", "heads.content", "heads.law", "heads.habitat", "habitat_id",
          "doctrine", "tell_ids.0", "legal_actions.0", "training_contract.legal_intents_only"};
      for (const auto key : kRequired) if (!nonempty_field(proposal, scratch, record, key)) return false;
      if (!matching_field(proposal, scratch, record, "faction_catalog_generation", "2")) return false;
    } else if (category == "bosses") {
      ++bosses;
      constexpr std::array<std::string_view, 6U> kRequired = {
          "components.0.id", "components.0.phase", "components.0.operational_action",
          "components.1.id", "components.1.phase", "components.1.operational_action"};
      for (const auto key : kRequired) if (!nonempty_field(proposal, scratch, record, key)) return false;
    } else if (category == "lore_records") {
      ++lore;
      constexpr std::array<std::string_view, 5U> kRequired = {
          "faction_id", "fact", "claim", "perspective", "unreliable_evidence"};
      for (const auto key : kRequired) if (!nonempty_field(proposal, scratch, record, key)) return false;
    } else if (category == "encounter_roster") {
      ++rosters;
      constexpr std::array<std::string_view, 8U> kRoles = {
          "Wayfarer", "AlliedChampion", "OrdinaryHostile", "EnemyChampion", "Echo", "BossComponentA", "BossComponentB", "Reserved"};
      constexpr std::array<std::string_view, 8U> kLaneKeys = {
          ".0.lane", ".1.lane", ".2.lane", ".3.lane", ".4.lane", ".5.lane", ".6.lane", ".7.lane"};
      constexpr std::array<std::string_view, 8U> kRoleKeys = {
          ".0.role", ".1.role", ".2.role", ".3.role", ".4.role", ".5.role", ".6.role", ".7.role"};
      constexpr std::array<std::string_view, 8U> kStateKeys = {
          ".0.state", ".1.state", ".2.state", ".3.state", ".4.state", ".5.state", ".6.state", ".7.state"};
      for (std::size_t lane = 0U; lane < kRoles.size(); ++lane) {
        bool lane_ok = false;
        bool role_ok = false;
        bool state_ok = false;
        for (std::size_t field = 0U; field < record.field_count; ++field) {
          const auto& candidate = proposal.fields[record.first_field + field];
          const auto key = string_view(proposal, scratch, candidate.key);
          const auto value = string_view(proposal, scratch, candidate.value);
          if (key == kLaneKeys[lane]) lane_ok = value.size() == 1U && value[0] == static_cast<char>('0' + lane);
          if (key == kRoleKeys[lane]) role_ok = value == kRoles[lane];
          if (key == kStateKeys[lane]) state_ok = value == (lane == 7U ? "reserved" : "active");
        }
        if (!lane_ok || !role_ok || !state_ok) return false;
      }
    } else if (category == "migration") {
      ++migrations;
    } else {
      return false;
    }
  }
  return profiles == 1U && faction_catalogs == 1U && actors == kActorCount && bosses == kBossCount &&
         lore == kLoreCount && rosters == 1U && migrations == 1U;
}

[[nodiscard]] bool semantic_references(const BindingProposalV1& proposal,
                                       std::span<const std::byte> scratch) noexcept {
  for (std::size_t index = 0U; index < proposal.reference_count; ++index) {
    const auto& reference = proposal.references[index];
    const auto kind = string_view(proposal, scratch, reference.kind);
    if (kind == "faction_catalog" && !reference_target_exists(proposal, scratch, reference.target, "faction_catalog")) return false;
    if (kind == "tell" && !reference_target_exists(proposal, scratch, reference.target, "tells")) return false;
    if ((kind == "faction") && !reference_target_exists(proposal, scratch, reference.target, "factions")) return false;
    if ((kind == "action") && !reference_target_exists(proposal, scratch, reference.target, "abilities")) return false;
    if ((kind == "actor" || kind == "echo_actor") && !reference_target_exists(proposal, scratch, reference.target, "actors")) return false;
    if (kind == "boss_component" && !component_exists(proposal, scratch, reference.target)) return false;
    if (kind == "encounter" && !reference_target_exists(proposal, scratch, reference.target, "encounter_roster")) return false;
    if (kind != "faction_catalog" && kind != "tell" && kind != "faction" && kind != "action" &&
        kind != "actor" && kind != "echo_actor" && kind != "boss_component" && kind != "encounter") return false;
  }
  return true;
}

// Owner-authored local SHA-256 adaptation of content/runtime/receipt_loader.cpp
// (FIPS PUB 180-4 §6.2.2). It is private to this transport validator.
[[nodiscard]] constexpr std::uint32_t ror(std::uint32_t value, std::uint32_t count) noexcept {
  return (value >> count) | (value << (32U - count));
}

void sha_block(const std::uint8_t* block, std::array<std::uint32_t, 8U>& hash) noexcept {
  static constexpr std::array<std::uint32_t, 64U> k = {
      0x428a2f98U,0x71374491U,0xb5c0fbcfU,0xe9b5dba5U,0x3956c25bU,0x59f111f1U,0x923f82a4U,0xab1c5ed5U,
      0xd807aa98U,0x12835b01U,0x243185beU,0x550c7dc3U,0x72be5d74U,0x80deb1feU,0x9bdc06a7U,0xc19bf174U,
      0xe49b69c1U,0xefbe4786U,0x0fc19dc6U,0x240ca1ccU,0x2de92c6fU,0x4a7484aaU,0x5cb0a9dcU,0x76f988daU,
      0x983e5152U,0xa831c66dU,0xb00327c8U,0xbf597fc7U,0xc6e00bf3U,0xd5a79147U,0x06ca6351U,0x14292967U,
      0x27b70a85U,0x2e1b2138U,0x4d2c6dfcU,0x53380d13U,0x650a7354U,0x766a0abbU,0x81c2c92eU,0x92722c85U,
      0xa2bfe8a1U,0xa81a664bU,0xc24b8b70U,0xc76c51a3U,0xd192e819U,0xd6990624U,0xf40e3585U,0x106aa070U,
      0x19a4c116U,0x1e376c08U,0x2748774cU,0x34b0bcb5U,0x391c0cb3U,0x4ed8aa4aU,0x5b9cca4fU,0x682e6ff3U,
      0x748f82eeU,0x78a5636fU,0x84c87814U,0x8cc70208U,0x90befffaU,0xa4506cebU,0xbef9a3f7U,0xc67178f2U};
  std::array<std::uint32_t, 64U> words{};
  for (std::size_t index = 0U; index < 16U; ++index) words[index] =
      (static_cast<std::uint32_t>(block[index * 4U]) << 24U) | (static_cast<std::uint32_t>(block[index * 4U + 1U]) << 16U) |
      (static_cast<std::uint32_t>(block[index * 4U + 2U]) << 8U) | block[index * 4U + 3U];
  for (std::size_t index = 16U; index < words.size(); ++index) {
    const auto a = ror(words[index - 15U], 7U) ^ ror(words[index - 15U], 18U) ^ (words[index - 15U] >> 3U);
    const auto b = ror(words[index - 2U], 17U) ^ ror(words[index - 2U], 19U) ^ (words[index - 2U] >> 10U);
    words[index] = words[index - 16U] + a + words[index - 7U] + b;
  }
  auto a = hash[0]; auto b = hash[1]; auto c = hash[2]; auto d = hash[3];
  auto e = hash[4]; auto f = hash[5]; auto g = hash[6]; auto h = hash[7];
  for (std::size_t index = 0U; index < words.size(); ++index) {
    const auto s1 = ror(e, 6U) ^ ror(e, 11U) ^ ror(e, 25U);
    const auto t1 = h + s1 + ((e & f) ^ (~e & g)) + k[index] + words[index];
    const auto s0 = ror(a, 2U) ^ ror(a, 13U) ^ ror(a, 22U);
    const auto t2 = s0 + ((a & b) ^ (a & c) ^ (b & c));
    h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
  }
  hash[0] += a; hash[1] += b; hash[2] += c; hash[3] += d;
  hash[4] += e; hash[5] += f; hash[6] += g; hash[7] += h;
}

[[nodiscard]] DigestV1 sha256_segments(std::span<const std::byte> first, std::span<const std::byte> second) noexcept {
  std::array<std::uint32_t, 8U> hash = {0x6a09e667U,0xbb67ae85U,0x3c6ef372U,0xa54ff53aU,
                                         0x510e527fU,0x9b05688cU,0x1f83d9abU,0x5be0cd19U};
  std::array<std::uint8_t, 64U> block{};
  std::size_t block_size = 0U;
  std::uint64_t total = 0U;
  const auto consume = [&](std::span<const std::byte> segment) noexcept {
    for (const auto byte : segment) {
      block[block_size++] = std::to_integer<std::uint8_t>(byte);
      ++total;
      if (block_size == block.size()) { sha_block(block.data(), hash); block_size = 0U; }
    }
  };
  consume(first); consume(second);
  block[block_size++] = 0x80U;
  if (block_size > 56U) { while (block_size < block.size()) block[block_size++] = 0U; sha_block(block.data(), hash); block_size = 0U; }
  while (block_size < 56U) block[block_size++] = 0U;
  const std::uint64_t bits = total * 8U;
  for (std::size_t index = 0U; index < 8U; ++index) block[56U + index] = static_cast<std::uint8_t>(bits >> ((7U - index) * 8U));
  sha_block(block.data(), hash);
  DigestV1 output{};
  for (std::size_t index = 0U; index < hash.size(); ++index) {
    output.bytes[index * 4U] = static_cast<std::uint8_t>(hash[index] >> 24U);
    output.bytes[index * 4U + 1U] = static_cast<std::uint8_t>(hash[index] >> 16U);
    output.bytes[index * 4U + 2U] = static_cast<std::uint8_t>(hash[index] >> 8U);
    output.bytes[index * 4U + 3U] = static_cast<std::uint8_t>(hash[index]);
  }
  return output;
}

[[nodiscard]] ReadResultV1 fail(ReadStatusV1 status, std::size_t consumed) noexcept {
  return {.status = status, .bytes_consumed = static_cast<std::uint32_t>(consumed)};
}

}  // namespace

std::string_view string_view(const BindingProposalV1& proposal, std::span<const std::byte> scratch,
                             std::uint16_t index) noexcept {
  if (index >= proposal.string_count) return {};
  const auto ref = proposal.strings[index];
  if (ref.offset > scratch.size() || ref.size > scratch.size() - ref.offset) return {};
  return {reinterpret_cast<const char*>(scratch.data() + ref.offset), ref.size};
}

ReadResultV1 read_mixed_seven_v1(std::span<const std::byte> input, std::span<std::byte> scratch,
                                 BindingProposalV1& proposal, ReceiptV1& receipt,
                                 ReadOptionsV1 options) noexcept {
  if (input.empty()) return fail(ReadStatusV1::EmptyInput, 0U);
  if (input.size() > kMaximumInputBytes) return fail(ReadStatusV1::InputTooLarge, 0U);
  if (input.size() < kHeaderBytes) return fail(ReadStatusV1::Truncated, input.size());
  if (cancelled(options)) return fail(ReadStatusV1::Cancelled, 0U);
  Reader header(input.first(kHeaderBytes));
  std::uint32_t magic = 0U;
  std::uint16_t version = 0U;
  std::uint16_t schema = 0U;
  std::uint32_t generation = 0U;
  std::uint32_t payload_bytes = 0U;
  std::uint16_t string_count = 0U;
  std::uint16_t reference_count = 0U;
  std::uint8_t lanes = 0U, actors = 0U, bosses = 0U, lore = 0U;
  if (!header.u32(magic) || !header.u16(version) || !header.u16(schema) || !header.u32(generation) ||
      !header.u32(payload_bytes) || !header.u16(string_count) || !header.u16(reference_count) ||
      !header.u8(lanes) || !header.u8(actors) || !header.u8(bosses) || !header.u8(lore)) return fail(ReadStatusV1::Truncated, header.consumed());
  if (magic != kMagic) return fail(ReadStatusV1::BadMagic, header.consumed());
  if (version != kVersion) return fail(ReadStatusV1::UnsupportedVersion, header.consumed());
  if (schema != kSchemaVersion) return fail(ReadStatusV1::UnsupportedSchema, header.consumed());
  if (generation != kProfileGeneration) return fail(ReadStatusV1::UnsupportedProfileGeneration, header.consumed());
  if (payload_bytes > kMaximumPayloadBytes || input.size() != kHeaderBytes + static_cast<std::size_t>(payload_bytes)) return fail(ReadStatusV1::InvalidLength, header.consumed());
  if (string_count > kMaximumStrings || reference_count > kMaximumReferences) return fail(ReadStatusV1::CountLimitExceeded, header.consumed());
  if (lanes != kLaneCount || actors != kActorCount || bosses != kBossCount || lore != kLoreCount) return fail(ReadStatusV1::InvalidRoster, header.consumed());

  ReceiptV1 receipt_candidate{};
  receipt_candidate.format_version = version;
  receipt_candidate.schema_version = schema;
  receipt_candidate.profile_generation = generation;
  receipt_candidate.input_bytes = static_cast<std::uint32_t>(input.size());
  receipt_candidate.payload_bytes = payload_bytes;
  if (!header.bytes(std::as_writable_bytes(std::span{receipt_candidate.semantic_catalog_sha256.bytes})) ||
      !header.bytes(std::as_writable_bytes(std::span{receipt_candidate.localization_sha256.bytes})) ||
      !header.bytes(std::as_writable_bytes(std::span{receipt_candidate.transport_sha256.bytes}))) return fail(ReadStatusV1::Truncated, header.consumed());
  const auto actual_transport = sha256_segments(input.first(88U), input.subspan(kHeaderBytes));
  if (actual_transport != receipt_candidate.transport_sha256) return fail(ReadStatusV1::DigestMismatch, kHeaderBytes);
  if (cancelled(options)) return fail(ReadStatusV1::Cancelled, kHeaderBytes);

  BindingProposalV1 candidate{};
  Reader payload(input.subspan(kHeaderBytes));
  std::uint16_t encoded_count = 0U;
  if (!payload.u16(encoded_count)) return fail(ReadStatusV1::Truncated, kHeaderBytes + payload.consumed());
  if (encoded_count != string_count) return fail(ReadStatusV1::CountLimitExceeded, kHeaderBytes + payload.consumed());
  candidate.string_count = string_count;
  std::size_t scratch_used = 0U;
  for (std::size_t index = 0U; index < string_count; ++index) {
    if (cancelled(options)) return fail(ReadStatusV1::Cancelled, kHeaderBytes + payload.consumed());
    std::uint16_t length = 0U;
    if (!payload.u16(length)) return fail(ReadStatusV1::Truncated, kHeaderBytes + payload.consumed());
    if (length == 0U || length > kMaximumStringBytes || payload.remaining() < length) return fail(ReadStatusV1::Truncated, kHeaderBytes + payload.consumed());
    if (scratch_used > kMaximumStringBytes || length > kMaximumStringBytes - scratch_used ||
        scratch_used > scratch.size() || length > scratch.size() - scratch_used) {
      return fail(ReadStatusV1::ScratchTooSmall, kHeaderBytes + payload.consumed());
    }
    if (!payload.copy(scratch.subspan(scratch_used), length)) return fail(ReadStatusV1::Truncated, kHeaderBytes + payload.consumed());
    const auto text = std::span<const std::byte>(scratch.data() + scratch_used, length);
    if (!utf8(text)) return fail(ReadStatusV1::InvalidUtf8, kHeaderBytes + payload.consumed());
    candidate.strings[index] = {.offset = static_cast<std::uint16_t>(scratch_used), .size = length};
    candidate.string_bytes = static_cast<std::uint16_t>(scratch_used + length);
    if (index > 0U && compare(candidate, scratch, static_cast<std::uint16_t>(index - 1U), static_cast<std::uint16_t>(index)) >= 0) return fail(ReadStatusV1::UnsortedOrDuplicateStrings, kHeaderBytes + payload.consumed());
    scratch_used += length;
  }
  std::uint16_t encoded_refs = 0U;
  if (!payload.u16(encoded_refs)) return fail(ReadStatusV1::Truncated, kHeaderBytes + payload.consumed());
  if (encoded_refs != reference_count) return fail(ReadStatusV1::CountLimitExceeded, kHeaderBytes + payload.consumed());
  candidate.reference_count = reference_count;
  for (std::size_t index = 0U; index < reference_count; ++index) {
    if (cancelled(options)) return fail(ReadStatusV1::Cancelled, kHeaderBytes + payload.consumed());
    auto& reference = candidate.references[index];
    if (!payload.u16(reference.from) || !payload.u16(reference.kind) || !payload.u16(reference.target)) return fail(ReadStatusV1::Truncated, kHeaderBytes + payload.consumed());
    if (reference.from >= string_count || reference.kind >= string_count || reference.target >= string_count) return fail(ReadStatusV1::InvalidStringIndex, kHeaderBytes + payload.consumed());
    if (index > 0U) {
      const auto& before = candidate.references[index - 1U];
      const bool unordered = compare(candidate, scratch, before.from, reference.from) > 0 ||
          (before.from == reference.from && (compare(candidate, scratch, before.kind, reference.kind) > 0 ||
           (before.kind == reference.kind && compare(candidate, scratch, before.target, reference.target) >= 0)));
      if (unordered) return fail(ReadStatusV1::UnsortedOrDuplicateReferences, kHeaderBytes + payload.consumed());
    }
  }
  std::uint16_t record_count = 0U;
  if (!payload.u16(record_count)) return fail(ReadStatusV1::Truncated, kHeaderBytes + payload.consumed());
  if (record_count == 0U || record_count > kMaximumRecords) return fail(ReadStatusV1::CountLimitExceeded, kHeaderBytes + payload.consumed());
  candidate.record_count = record_count;
  for (std::size_t index = 0U; index < record_count; ++index) {
    if (cancelled(options)) return fail(ReadStatusV1::Cancelled, kHeaderBytes + payload.consumed());
    auto& record = candidate.records[index];
    if (!payload.u16(record.category) || !payload.u16(record.id) || !payload.u16(record.field_count)) return fail(ReadStatusV1::Truncated, kHeaderBytes + payload.consumed());
    if (record.category >= string_count || record.id >= string_count || record.field_count > kMaximumFieldsPerRecord ||
        candidate.field_count > kMaximumFields || record.field_count > kMaximumFields - candidate.field_count) return fail(ReadStatusV1::InvalidRecord, kHeaderBytes + payload.consumed());
    record.first_field = candidate.field_count;
    for (std::size_t field = 0U; field < record.field_count; ++field) {
      auto& destination = candidate.fields[candidate.field_count++];
      if (!payload.u16(destination.key) || !payload.u16(destination.value)) return fail(ReadStatusV1::Truncated, kHeaderBytes + payload.consumed());
      if (destination.key >= string_count || destination.value >= string_count) return fail(ReadStatusV1::InvalidStringIndex, kHeaderBytes + payload.consumed());
      if (field > 0U && compare(candidate, scratch, candidate.fields[candidate.field_count - 2U].key, destination.key) >= 0) return fail(ReadStatusV1::InvalidField, kHeaderBytes + payload.consumed());
    }
    for (std::size_t prior = 0U; prior < index; ++prior) if (candidate.records[prior].id == record.id) return fail(ReadStatusV1::InvalidRecord, kHeaderBytes + payload.consumed());
  }
  if (payload.remaining() != 0U) return fail(ReadStatusV1::TrailingData, kHeaderBytes + payload.consumed());
  if (cancelled(options)) return fail(ReadStatusV1::Cancelled, kHeaderBytes + payload.consumed());
  if (!semantic_records(candidate, scratch)) return fail(ReadStatusV1::InvalidRoster, input.size());
  if (!semantic_references(candidate, scratch)) return fail(ReadStatusV1::InvalidReference, input.size());
  proposal = candidate;
  receipt = receipt_candidate;
  return {.status = ReadStatusV1::Valid, .bytes_consumed = static_cast<std::uint32_t>(input.size())};
}

}  // namespace latticewake::content::mixed_v2
