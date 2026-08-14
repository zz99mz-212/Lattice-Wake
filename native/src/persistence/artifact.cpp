#include "persistence/artifact.hpp"
#include "persistence/profile_metadata/profile_metadata_codec_v3.hpp"

#include <bit>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>
#include <utility>

namespace latticewake::persistence {
namespace {

constexpr std::uint64_t kFnvOffsetBasis = 14695981039346656037ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;
constexpr std::size_t kEnvelopePrefixBytes = 36U;
constexpr std::size_t kIdentityBytes = 18U * sizeof(std::uint64_t);
constexpr std::size_t kConfigurationBytes = 36U;
constexpr std::size_t kSnapshotBytes = kConfigurationBytes + 24U;
constexpr std::size_t kCrashMetadataBytes = kConfigurationBytes + 16U;
constexpr std::size_t kProfileSnapshotBytes =
    profile_metadata::kProfileMetadataEncodedBytesV3 + 24U;
constexpr std::size_t kProfileCrashMetadataBytes =
    profile_metadata::kProfileMetadataEncodedBytesV3 + 16U;
constexpr std::size_t kProfileReplayMetadataBytes =
    profile_metadata::kProfileMetadataEncodedBytesV3 + 32U;
constexpr std::size_t kCommandPrefixBytes = 59U;
constexpr std::size_t kSaveMetadataBytes = 200U;
constexpr std::size_t kLegacySaveMetadataIssuerCount = 4U;

static_assert(kEnvelopePrefixBytes + kIdentityBytes == kArtifactHeaderBytes);

[[nodiscard]] constexpr bool checked_add(std::size_t left, std::size_t right,
                                         std::size_t& result) noexcept {
  if (left > std::numeric_limits<std::size_t>::max() - right) return false;
  result = left + right;
  return true;
}

[[nodiscard]] constexpr bool valid_kind(ArtifactKind kind) noexcept {
  return kind == ArtifactKind::ObservedSnapshot || kind == ArtifactKind::Replay ||
         kind == ArtifactKind::CrashJournal || kind == ArtifactKind::Diagnostic ||
         kind == ArtifactKind::ResumableSave;
}

[[nodiscard]] constexpr std::array<std::byte, 4> magic_for(ArtifactKind kind) noexcept {
  switch (kind) {
    case ArtifactKind::ObservedSnapshot: return {std::byte{'L'}, std::byte{'W'}, std::byte{'O'}, std::byte{'S'}};
    case ArtifactKind::Replay: return {std::byte{'L'}, std::byte{'W'}, std::byte{'R'}, std::byte{'P'}};
    case ArtifactKind::CrashJournal: return {std::byte{'L'}, std::byte{'W'}, std::byte{'C'}, std::byte{'J'}};
    case ArtifactKind::Diagnostic: return {std::byte{'L'}, std::byte{'W'}, std::byte{'D'}, std::byte{'G'}};
    case ArtifactKind::ResumableSave: return {std::byte{'L'}, std::byte{'W'}, std::byte{'R'}, std::byte{'S'}};
  }
  return {};
}

[[nodiscard]] constexpr bool known_chunk(std::uint32_t type) noexcept {
  return type >= static_cast<std::uint32_t>(ChunkType::CoreSnapshot) &&
         type <= static_cast<std::uint32_t>(ChunkType::ReplayD5SegmentAnchor);
}

[[nodiscard]] constexpr bool supported_chunk_version(ChunkType type,
                                                     std::uint16_t version) noexcept {
  return type == ChunkType::ReplayMetadata
             ? (version == 1U || version == 2U || version == 3U)
         : type == ChunkType::CoreSnapshot || type == ChunkType::CrashMetadata
             ? (version == 1U || version == 3U)
         : type == ChunkType::SaveBaseState
             ? (version == 2U || version == 3U || version == 4U || version == 5U ||
                version == 6U || version == 7U || version == 8U || version == 9U ||
                version == 10U)
         : type == ChunkType::SaveCampaignState
             ? (version == 1U || version == 2U || version == 3U || version == 4U)
         : type == ChunkType::ReplayMixedSevenBootstrap
             ? (version == kReplayMixedSevenBootstrapWireVersionV1 ||
                version == kReplayMixedSevenBootstrapWireVersionV2)
         : type == ChunkType::ReplayD5SegmentAnchor
             ? (version == 1U || version == 2U || version == 3U || version == 4U)
         : type == ChunkType::ReplayD5Cutover
             ? (version == 1U || version == 2U || version == 3U || version == 4U)
                                           : version == 1U;
}

[[nodiscard]] constexpr bool chunk_allowed(ArtifactKind kind, ChunkType type) noexcept {
  switch (kind) {
    case ArtifactKind::ObservedSnapshot: return type == ChunkType::CoreSnapshot;
    case ArtifactKind::Replay: return type == ChunkType::ReplayMetadata || type == ChunkType::ReplayTick ||
                                      type == ChunkType::HashCheckpoint ||
                                      type == ChunkType::ReplayD5Cutover ||
                                      type == ChunkType::ReplayD5Intent ||
                                      type == ChunkType::ReplayD5FinalCheckpoint ||
                                      type == ChunkType::ReplayMixedSevenBootstrap ||
                                      type == ChunkType::ReplayD5SegmentAnchor;
    case ArtifactKind::CrashJournal: return type == ChunkType::CrashMetadata || type == ChunkType::ReplayTick;
    case ArtifactKind::Diagnostic: return type == ChunkType::DiagnosticText;
    case ArtifactKind::ResumableSave:
      return type == ChunkType::SaveMetadata || type == ChunkType::SaveTranscriptTick ||
             type == ChunkType::SaveBaseState || type == ChunkType::SaveCampaignState;
  }
  return false;
}

void checksum_byte(std::uint64_t& value, std::byte byte) noexcept {
  value ^= std::to_integer<std::uint8_t>(byte);
  value *= kFnvPrime;
}

[[nodiscard]] std::uint64_t checksum(std::span<const std::byte> bytes) noexcept {
  std::uint64_t result = kFnvOffsetBasis;
  for (const std::byte value : bytes) checksum_byte(result, value);
  return result;
}

void append_u16(std::vector<std::byte>& output, std::uint16_t value) {
  output.push_back(static_cast<std::byte>(value));
  output.push_back(static_cast<std::byte>(value >> 8U));
}

void append_u32(std::vector<std::byte>& output, std::uint32_t value) {
  for (unsigned shift = 0; shift < 32U; shift += 8U) {
    output.push_back(static_cast<std::byte>(value >> shift));
  }
}

void append_u64(std::vector<std::byte>& output, std::uint64_t value) {
  for (unsigned shift = 0; shift < 64U; shift += 8U) {
    output.push_back(static_cast<std::byte>(value >> shift));
  }
}

[[nodiscard]] std::uint16_t read_u16(const std::byte* input) noexcept {
  return static_cast<std::uint16_t>(std::to_integer<std::uint16_t>(input[0]) |
                                    (std::to_integer<std::uint16_t>(input[1]) << 8U));
}

[[nodiscard]] std::uint32_t read_u32(const std::byte* input) noexcept {
  std::uint32_t result = 0;
  for (unsigned shift = 0; shift < 32U; shift += 8U) {
    result |= std::to_integer<std::uint32_t>(input[shift / 8U]) << shift;
  }
  return result;
}

[[nodiscard]] std::uint64_t read_u64(const std::byte* input) noexcept {
  std::uint64_t result = 0;
  for (unsigned shift = 0; shift < 64U; shift += 8U) {
    result |= std::to_integer<std::uint64_t>(input[shift / 8U]) << shift;
  }
  return result;
}

[[nodiscard]] ArtifactIdentity resolved_identity(ArtifactIdentity source,
                                                 const sim::SimulationConfig* config) noexcept {
  const auto fallback = [](std::uint64_t value, std::uint64_t fallback_value) noexcept {
    return value == 0U ? fallback_value : value;
  };
  source.engine_generation = fallback(source.engine_generation, 1U);
  source.build_identity = fallback(source.build_identity, 1U);
  source.universe_generation = fallback(source.universe_generation, 1U);
  source.topology_generation = fallback(source.topology_generation, 1U);
  source.law_generation = fallback(source.law_generation,
                                   config == nullptr ? 1U : config->ruleset_generation);
  source.content_generation = fallback(source.content_generation,
                                       config == nullptr ? 1U : config->content_compatibility_generation);
  source.mod_generation = fallback(source.mod_generation, 1U);
  source.seed_identity = fallback(source.seed_identity, config == nullptr ? 1U : config->master_seed);
  source.generator_identity = fallback(source.generator_identity, 1U);
  source.ai_identity = fallback(source.ai_identity, 1U);
  source.engine_digest = fallback(source.engine_digest, 1U);
  source.universe_digest = fallback(source.universe_digest, 1U);
  source.topology_digest = fallback(source.topology_digest, 1U);
  source.law_digest = fallback(source.law_digest, 1U);
  source.content_digest = fallback(source.content_digest, 1U);
  source.mod_digest = fallback(source.mod_digest, 1U);
  source.generator_digest = fallback(source.generator_digest, 1U);
  source.ai_digest = fallback(source.ai_digest, 1U);
  return source;
}

[[nodiscard]] bool identity_matches_config(const ArtifactIdentity& identity,
                                            const sim::SimulationConfig& config) noexcept {
  return identity.seed_identity == config.master_seed &&
         identity.law_generation == config.ruleset_generation &&
         identity.content_generation == config.content_compatibility_generation;
}

[[nodiscard]] sim::SimulationConfig config_from_image(
    const sim::checkpoint::ConfigurationImage& image) noexcept {
  return sim::SimulationConfig{
      .session_id = image.session_id,
      .master_seed = image.master_seed,
      .ruleset_generation = image.ruleset_generation,
      .content_compatibility_generation = image.content_compatibility_generation,
      .tick_pipeline_version = image.tick_pipeline_version,
      .resident_profile = image.resident_profile,
      .content_setup = image.content_setup,
  };
}

[[nodiscard]] bool resumable_identity_is_admissible(
    const ArtifactIdentity& identity, const sim::SimulationConfig& config) noexcept {
  // This integrated D4 vertical slice has one admitted universe/topology
  // generation.  New topology/law/content contracts must add their own
  // compatibility mapping rather than silently reinterpreting this save.
  return identity_matches_config(identity, config) &&
         identity.engine_generation == 1U && identity.build_identity == 1U &&
         identity.universe_generation == 1U && identity.topology_generation == 1U &&
         identity.mod_generation == 1U && identity.generator_identity == 1U &&
         identity.ai_identity == 1U && identity.engine_digest == 1U &&
         identity.universe_digest == 1U && identity.topology_digest == 1U &&
         identity.law_digest == 1U && identity.content_digest == 1U &&
         identity.mod_digest == 1U && identity.generator_digest == 1U &&
         identity.ai_digest == 1U;
}

void append_identity(std::vector<std::byte>& output, const ArtifactIdentity& identity) {
  const std::array values = {
      identity.engine_generation, identity.build_identity, identity.universe_generation,
      identity.topology_generation, identity.law_generation, identity.content_generation,
      identity.mod_generation, identity.seed_identity, identity.generator_identity, identity.ai_identity,
      identity.engine_digest, identity.universe_digest, identity.topology_digest, identity.law_digest,
      identity.content_digest, identity.mod_digest, identity.generator_digest, identity.ai_digest,
  };
  for (const std::uint64_t value : values) append_u64(output, value);
}

[[nodiscard]] ArtifactIdentity read_identity(const std::byte* input) noexcept {
  ArtifactIdentity result;
  std::array<std::uint64_t*, 18> fields = {
      &result.engine_generation, &result.build_identity, &result.universe_generation,
      &result.topology_generation, &result.law_generation, &result.content_generation,
      &result.mod_generation, &result.seed_identity, &result.generator_identity, &result.ai_identity,
      &result.engine_digest, &result.universe_digest, &result.topology_digest, &result.law_digest,
      &result.content_digest, &result.mod_digest, &result.generator_digest, &result.ai_digest,
  };
  for (std::size_t index = 0; index < fields.size(); ++index) *fields[index] = read_u64(input + index * 8U);
  return result;
}

void append_config(std::vector<std::byte>& output, const sim::SimulationConfig& config) {
  append_u64(output, config.session_id);
  append_u64(output, config.master_seed);
  append_u64(output, config.ruleset_generation);
  append_u64(output, config.content_compatibility_generation);
  append_u32(output, config.tick_pipeline_version);
}

[[nodiscard]] bool read_config(std::span<const std::byte> input,
                               sim::SimulationConfig& config) noexcept {
  if (input.size() != kConfigurationBytes) return false;
  config.session_id = read_u64(input.data());
  config.master_seed = read_u64(input.data() + 8U);
  config.ruleset_generation = read_u64(input.data() + 16U);
  config.content_compatibility_generation = read_u64(input.data() + 24U);
  config.tick_pipeline_version = read_u32(input.data() + 32U);
  // The fixed 36-byte config record predates resident profiles. It can only
  // represent the original two-resident-compatible selector.
  config.resident_profile = sim::D4ResidentProfile::LegacyPair;
  return true;
}

[[nodiscard]] profile_metadata::ProfileMetadataV3 profile_metadata_from_config(
    const sim::SimulationConfig& config) noexcept {
  return {.session_id = config.session_id,
          .master_seed = config.master_seed,
          .ruleset_generation = config.ruleset_generation,
          .content_compatibility_generation =
              config.content_compatibility_generation,
          .tick_pipeline_version = config.tick_pipeline_version,
          .resident_profile = config.resident_profile};
}

void apply_profile_metadata(const profile_metadata::ProfileMetadataV3& source,
                            sim::SimulationConfig& config) noexcept {
  config.session_id = source.session_id;
  config.master_seed = source.master_seed;
  config.ruleset_generation = source.ruleset_generation;
  config.content_compatibility_generation =
      source.content_compatibility_generation;
  config.tick_pipeline_version = source.tick_pipeline_version;
  config.resident_profile = source.resident_profile;
}

[[nodiscard]] bool append_profile_metadata_v3(
    std::vector<std::byte>& output,
    const sim::SimulationConfig& config) {
  profile_metadata::EncodedProfileMetadataV3 encoded{};
  if (profile_metadata::encode_profile_metadata_v3(
          profile_metadata_from_config(config), false, encoded) !=
      profile_metadata::ProfileMetadataStatusV3::Ready)
    return false;
  output.insert(output.end(), encoded.begin(), encoded.end());
  return true;
}

[[nodiscard]] bool read_profile_metadata_v3(
    std::span<const std::byte> input,
    sim::SimulationConfig& config) noexcept {
  profile_metadata::ProfileMetadataV3 decoded{};
  if (profile_metadata::decode_profile_metadata_v3(input, false, decoded) !=
      profile_metadata::ProfileMetadataStatusV3::Ready)
    return false;
  apply_profile_metadata(decoded, config);
  return true;
}

void append_command(std::vector<std::byte>& output, const sim::Command& command) {
  append_u32(output, command.envelope_version);
  append_u64(output, command.session_id);
  append_u64(output, command.target_tick);
  append_u32(output, command.issuer_id);
  append_u64(output, command.issuer_sequence);
  append_u16(output, static_cast<std::uint16_t>(command.kind));
  append_u32(output, command.actor_id);
  append_u64(output, command.ruleset_generation);
  append_u64(output, command.content_compatibility_generation);
  append_u32(output, command.tick_pipeline_version);
  output.push_back(static_cast<std::byte>(command.payload_size));
  for (std::size_t index = 0; index < command.payload_size; ++index) output.push_back(command.payload[index]);
}

[[nodiscard]] bool read_command(std::span<const std::byte> input, std::size_t& offset,
                                sim::Command& command) noexcept {
  std::size_t prefix_end = 0;
  if (!checked_add(offset, kCommandPrefixBytes, prefix_end) || prefix_end > input.size()) return false;
  const std::byte* cursor = input.data() + offset;
  command.envelope_version = read_u32(cursor);
  command.session_id = read_u64(cursor + 4U);
  command.target_tick = read_u64(cursor + 12U);
  command.issuer_id = read_u32(cursor + 20U);
  command.issuer_sequence = read_u64(cursor + 24U);
  command.kind = static_cast<sim::ActionKind>(read_u16(cursor + 32U));
  command.actor_id = read_u32(cursor + 34U);
  command.ruleset_generation = read_u64(cursor + 38U);
  command.content_compatibility_generation = read_u64(cursor + 46U);
  command.tick_pipeline_version = read_u32(cursor + 54U);
  command.payload_size = std::to_integer<std::uint8_t>(cursor[58U]);
  std::size_t payload_end = 0;
  if (command.payload_size > command.payload.size() ||
      !checked_add(prefix_end, command.payload_size, payload_end) || payload_end > input.size()) return false;
  command.payload.fill(std::byte{0});
  for (std::size_t index = 0; index < command.payload_size; ++index) command.payload[index] = input[prefix_end + index];
  offset = payload_end;
  return true;
}

[[nodiscard]] ArtifactError append_chunk(std::vector<std::byte>& payload, ChunkType type,
                                         std::span<const std::byte> content,
                                         std::uint16_t version = 1U) {
  if (content.size() > kMaximumChunkPayloadBytes || content.size() > std::numeric_limits<std::uint32_t>::max()) {
    return ArtifactError::Oversize;
  }
  std::size_t total = 0;
  if (!checked_add(payload.size(), 12U, total) || !checked_add(total, content.size(), total) ||
      total > kMaximumArtifactPayloadBytes) return ArtifactError::Oversize;
  append_u32(payload, static_cast<std::uint32_t>(type));
  append_u16(payload, kChunkFlagCritical);
  append_u16(payload, version);
  append_u32(payload, static_cast<std::uint32_t>(content.size()));
  payload.insert(payload.end(), content.begin(), content.end());
  return ArtifactError::None;
}

[[nodiscard]] ArtifactError finish_envelope(ArtifactKind kind, ArtifactIdentity identity,
                                            const sim::SimulationConfig* config,
                                            std::vector<std::byte>& payload,
                                            std::vector<std::byte>& encoded) {
  if (payload.size() > kMaximumArtifactPayloadBytes || payload.size() > std::numeric_limits<std::uint32_t>::max()) {
    return ArtifactError::Oversize;
  }
  std::vector<std::byte> result;
  result.reserve(kArtifactHeaderBytes + payload.size());
  const auto magic = magic_for(kind);
  result.insert(result.end(), magic.begin(), magic.end());
  append_u16(result, kArtifactFormatVersion);
  append_u16(result, static_cast<std::uint16_t>(kind));
  append_u32(result, kLittleEndianMarker);
  append_u16(result, static_cast<std::uint16_t>(kArtifactHeaderBytes));
  append_u16(result, 0U);
  append_u32(result, sim::kCanonicalHashEncodingVersion);
  append_u32(result, sim::kTickRateHz);
  append_u32(result, static_cast<std::uint32_t>(payload.size()));
  append_u64(result, checksum(payload));
  append_identity(result, resolved_identity(identity, config));
  result.insert(result.end(), payload.begin(), payload.end());
  encoded = std::move(result);
  return ArtifactError::None;
}

[[nodiscard]] ArtifactError encode_tick(const ReplayTick& tick, std::vector<std::byte>& content) {
  if (tick.tick == 0U || tick.commands.size() > sim::kMaximumCommandsPerTick) return ArtifactError::LimitExceeded;
  append_u64(content, tick.tick);
  append_u32(content, static_cast<std::uint32_t>(tick.commands.size()));
  for (const sim::Command& command : tick.commands) {
    if (command.target_tick != tick.tick || command.payload_size > command.payload.size()) {
      return ArtifactError::InvalidPayload;
    }
    std::size_t expanded = 0;
    if (!checked_add(content.size(), kCommandPrefixBytes + command.payload_size, expanded) ||
        expanded > kMaximumChunkPayloadBytes) return ArtifactError::Oversize;
    append_command(content, command);
  }
  return ArtifactError::None;
}

struct RetainedBudget final {
  std::size_t retained = 0;
  [[nodiscard]] bool reserve(std::size_t bytes) noexcept {
    std::size_t next = 0;
    if (!checked_add(retained, bytes, next) || next > kMaximumDecodedRetainedBytes) return false;
    retained = next;
    return true;
  }
};

[[nodiscard]] ArtifactError decode_tick(std::span<const std::byte> content, ReplayTick& tick,
                                        RetainedBudget& budget) {
  if (content.size() < 12U) return ArtifactError::InvalidPayload;
  tick.tick = read_u64(content.data());
  const std::uint32_t command_count = read_u32(content.data() + 8U);
  if (tick.tick == 0U || command_count > sim::kMaximumCommandsPerTick ||
      !budget.reserve(static_cast<std::size_t>(command_count) * sizeof(sim::Command))) {
    return ArtifactError::LimitExceeded;
  }
  tick.commands.reserve(command_count);
  std::size_t offset = 12U;
  for (std::uint32_t index = 0; index < command_count; ++index) {
    sim::Command command;
    if (!read_command(content, offset, command) || command.target_tick != tick.tick) {
      return ArtifactError::InvalidPayload;
    }
    tick.commands.push_back(command);
  }
  return offset == content.size() ? ArtifactError::None : ArtifactError::InvalidPayload;
}

[[nodiscard]] ArtifactError decode_checkpoint_tick(
    std::span<const std::byte> content, sim::CheckpointTick& tick,
    RetainedBudget& budget) {
  if (content.size() < 12U) return ArtifactError::InvalidPayload;
  tick.tick = read_u64(content.data());
  const std::uint32_t command_count = read_u32(content.data() + 8U);
  if (tick.tick == 0U || command_count > tick.commands.size() ||
      !budget.reserve(sizeof(sim::CheckpointTick)))
    return ArtifactError::LimitExceeded;
  tick.command_count = command_count;
  std::size_t offset = 12U;
  for (std::uint32_t index = 0; index < command_count; ++index) {
    if (!read_command(content, offset, tick.commands[index]) ||
        tick.commands[index].target_tick != tick.tick)
      return ArtifactError::InvalidPayload;
  }
  for (std::size_t index = command_count; index < tick.commands.size(); ++index)
    tick.commands[index] = sim::Command{};
  return offset == content.size() ? ArtifactError::None : ArtifactError::InvalidPayload;
}

[[nodiscard]] bool read_save_metadata(std::span<const std::byte> input,
                                      sim::SimulationCheckpoint& checkpoint) noexcept {
  if (input.size() != kSaveMetadataBytes ||
      !read_config(input.first(kConfigurationBytes), checkpoint.configuration))
    return false;
  const std::byte* cursor = input.data() + kConfigurationBytes;
  checkpoint.version = read_u32(cursor); cursor += 4U;
  checkpoint.canonical.tick = read_u64(cursor); cursor += 8U;
  checkpoint.canonical.session_id = read_u64(cursor); cursor += 8U;
  checkpoint.canonical.ruleset_generation = read_u64(cursor); cursor += 8U;
  checkpoint.canonical.content_compatibility_generation = read_u64(cursor); cursor += 8U;
  checkpoint.canonical.tick_pipeline_version = read_u32(cursor); cursor += 4U;
  checkpoint.canonical.actor0_axis0 = static_cast<std::int64_t>(read_u64(cursor)); cursor += 8U;
  checkpoint.canonical.combat_entropy = read_u64(cursor); cursor += 8U;
  checkpoint.canonical.accepted_command_count = read_u64(cursor); cursor += 8U;
  checkpoint.canonical.last_issuer_sequence = read_u64(cursor); cursor += 8U;
  for (std::uint64_t& value : checkpoint.random_domain_states) { value = read_u64(cursor); cursor += 8U; }
  checkpoint.issuer_sequences.fill(0U);
  for (std::size_t lane = 0; lane < kLegacySaveMetadataIssuerCount; ++lane) {
    checkpoint.issuer_sequences[lane] = read_u64(cursor);
    cursor += 8U;
  }
  checkpoint.canonical_hash = read_u64(cursor); cursor += 8U;
  const std::uint32_t count = read_u32(cursor);
  return count <= sim::kMaximumCheckpointTicks &&
         count == checkpoint.canonical.tick;
}

// Schema-v2 base-state wire codec. Every scalar has an explicit width and is
// little-endian; counts are u32 and booleans are canonical {0,1} u8 values.
// Inactive fixed-capacity tails are reconstructed as canonical defaults and
// are never admitted as hidden payload storage.
struct StateReader final {
  std::span<const std::byte> bytes{};
  std::size_t offset = 0;

  [[nodiscard]] bool take_u8(std::uint8_t& value) noexcept {
    if (offset == bytes.size()) return false;
    value = std::to_integer<std::uint8_t>(bytes[offset++]);
    return true;
  }
  [[nodiscard]] bool take_u16(std::uint16_t& value) noexcept {
    if (bytes.size() - offset < 2U) return false;
    value = read_u16(bytes.data() + offset);
    offset += 2U;
    return true;
  }
  [[nodiscard]] bool take_u32(std::uint32_t& value) noexcept {
    if (bytes.size() - offset < 4U) return false;
    value = read_u32(bytes.data() + offset);
    offset += 4U;
    return true;
  }
  [[nodiscard]] bool take_u64(std::uint64_t& value) noexcept {
    if (bytes.size() - offset < 8U) return false;
    value = read_u64(bytes.data() + offset);
    offset += 8U;
    return true;
  }
  [[nodiscard]] bool done() const noexcept { return offset == bytes.size(); }
};

// MixedSeven replay bootstrap codec -------------------------------------------------
//
// v1 was emitted as two C++ objects.  Its 5,792-byte shape contains 114 ABI
// alignment bytes and had no ABI marker beyond the envelope endian marker.
// We retain a narrow, read-only map of that *one* historical little-endian
// layout so previously recorded fixture replays can be recovered without ever
// copying bytes into a native object.  The former spacers are ignored exactly
// as the old object writer did: they are not declared state or a hidden
// payload channel.  v2 writes the same declared fields in order, with no
// spacers and no dependence on sizeof/alignof/padding.

void append_bootstrap_u8(std::vector<std::byte>& output, std::uint8_t value) {
  output.push_back(static_cast<std::byte>(value));
}

template <std::size_t Count>
void append_bootstrap_bytes(std::vector<std::byte>& output,
                            const std::array<std::uint8_t, Count>& values) {
  for (const auto value : values) append_bootstrap_u8(output, value);
}

template <std::size_t Count>
[[nodiscard]] bool read_bootstrap_bytes(
    StateReader& reader, std::array<std::uint8_t, Count>& values) noexcept {
  for (auto& value : values)
    if (!reader.take_u8(value)) return false;
  return true;
}

[[nodiscard]] bool skip_legacy_bootstrap_padding(StateReader& reader,
                                                  std::size_t count) noexcept {
  if (reader.offset > reader.bytes.size() ||
      count > reader.bytes.size() - reader.offset)
    return false;
  reader.offset += count;
  return true;
}

[[nodiscard]] bool take_optional_legacy_bootstrap_padding(
    StateReader& reader, bool legacy_v1, std::size_t count) noexcept {
  return !legacy_v1 || skip_legacy_bootstrap_padding(reader, count);
}

void append_bootstrap_heads(
    std::vector<std::byte>& output,
    const sim::bootstrap::mixed_v2::MixedSevenBootstrapHeadsV1& value) {
  const auto& heads = value.resident;
  append_u64(output, heads.configuration_head);
  append_u64(output, heads.content_catalog_head);
  append_u64(output, heads.faction_catalog_head);
  append_u64(output, heads.doctrine_catalog_head);
  append_u64(output, heads.embodiment_catalog_head);
  append_u64(output, heads.status_catalog_head);
  append_u64(output, value.d4_law_generation_head);
  append_u64(output, value.d4_habitat_head);
}

[[nodiscard]] bool read_bootstrap_heads(
    StateReader& reader,
    sim::bootstrap::mixed_v2::MixedSevenBootstrapHeadsV1& value) noexcept {
  auto& heads = value.resident;
  return reader.take_u64(heads.configuration_head) &&
         reader.take_u64(heads.content_catalog_head) &&
         reader.take_u64(heads.faction_catalog_head) &&
         reader.take_u64(heads.doctrine_catalog_head) &&
         reader.take_u64(heads.embodiment_catalog_head) &&
         reader.take_u64(heads.status_catalog_head) &&
         reader.take_u64(value.d4_law_generation_head) &&
         reader.take_u64(value.d4_habitat_head);
}

void append_bootstrap_string_identity(
    std::vector<std::byte>& output,
    const content::mixed_v2::binding::StringIdentityV1& value) {
  append_u16(output, value.string_index);
}

[[nodiscard]] bool read_bootstrap_string_identity(
    StateReader& reader,
    content::mixed_v2::binding::StringIdentityV1& value) noexcept {
  return reader.take_u16(value.string_index);
}

void append_bootstrap_roster_binding(
    std::vector<std::byte>& output,
    const sim::bootstrap::mixed_v2::MixedSevenBootstrapRosterBindingV1& value) {
  const auto& content = value.content;
  append_bootstrap_u8(output, content.lane);
  append_bootstrap_u8(output, static_cast<std::uint8_t>(content.role));
  append_bootstrap_u8(output, content.active);
  append_bootstrap_u8(output, content.tell_count);
  append_bootstrap_string_identity(output, content.content_identity);
  append_bootstrap_string_identity(output, content.faction_catalog_identity);
  append_bootstrap_string_identity(output, content.faction_identity);
  append_bootstrap_string_identity(output, content.faction_doctrine_identity);
  append_bootstrap_string_identity(output, content.actor_doctrine_identity);
  for (const auto& tell : content.tell_identities)
    append_bootstrap_string_identity(output, tell);
  append_bootstrap_string_identity(output, content.primary_action_identity);
  append_bootstrap_string_identity(output, content.boss_parent_identity);
  append_u64(output, value.stable_identity);
  append_u64(output, value.faction_binding_identity);
  append_bootstrap_u8(output, value.issuer_lane);
  append_bootstrap_bytes(output, value.reserved);
}

[[nodiscard]] bool read_bootstrap_roster_binding(
    StateReader& reader,
    sim::bootstrap::mixed_v2::MixedSevenBootstrapRosterBindingV1& value,
    bool legacy_v1) noexcept {
  auto& content = value.content;
  std::uint8_t role = 0U;
  if (!reader.take_u8(content.lane) || !reader.take_u8(role) ||
      !reader.take_u8(content.active) || !reader.take_u8(content.tell_count) ||
      !read_bootstrap_string_identity(reader, content.content_identity) ||
      !read_bootstrap_string_identity(reader, content.faction_catalog_identity) ||
      !read_bootstrap_string_identity(reader, content.faction_identity) ||
      !read_bootstrap_string_identity(reader, content.faction_doctrine_identity) ||
      !read_bootstrap_string_identity(reader, content.actor_doctrine_identity))
    return false;
  content.role = static_cast<content::mixed_v2::binding::MixedSevenLaneRoleV1>(role);
  for (auto& tell : content.tell_identities)
    if (!read_bootstrap_string_identity(reader, tell)) return false;
  return read_bootstrap_string_identity(reader, content.primary_action_identity) &&
         read_bootstrap_string_identity(reader, content.boss_parent_identity) &&
         take_optional_legacy_bootstrap_padding(reader, legacy_v1, 2U) &&
         reader.take_u64(value.stable_identity) &&
         reader.take_u64(value.faction_binding_identity) &&
         reader.take_u8(value.issuer_lane) &&
         read_bootstrap_bytes(reader, value.reserved);
}

void append_bootstrap_manifest(
    std::vector<std::byte>& output,
    const sim::actors::embodiment::EmbodimentManifestV1& value) {
  append_u32(output, value.contract_version);
  append_u32(output, value.canonical_size);
  append_u64(output, value.canonical_digest);
  append_u64(output, value.stable_identity);
  append_u64(output, value.generation_seed);
  append_u64(output, value.receipts.law_generation_head);
  append_u64(output, value.receipts.habitat_receipt_id);
  append_u64(output, value.receipts.material_receipt_id);
  append_u64(output, value.receipts.climate_receipt_id);
  append_bootstrap_u8(output, static_cast<std::uint8_t>(value.superfamily));
  append_bootstrap_u8(output, static_cast<std::uint8_t>(value.support_medium));
  append_bootstrap_u8(output, static_cast<std::uint8_t>(value.respiration));
  append_bootstrap_u8(output, static_cast<std::uint8_t>(value.origin));
  append_bootstrap_u8(output, value.segment_count);
  append_bootstrap_u8(output, value.joint_or_interface_count);
  append_bootstrap_u8(output, value.sense_count);
  append_bootstrap_u8(output, value.equipment_interface_count);
  append_bootstrap_u8(output, value.locomotion_count);
  append_bootstrap_u8(output, value.hydration_required);
  append_bootstrap_u8(output, value.thermal_regulation);
  append_bootstrap_u8(output, value.metabolism_or_power);
  append_bootstrap_u8(output, value.manipulation_capability);
  append_bootstrap_u8(output, value.damage_repair_capability);
  append_bootstrap_u8(output, value.observation_limit);
  append_bootstrap_bytes(output, value.reserved0);
  append_u64(output, value.culture_receipt_id);
  append_u64(output, value.faction_receipt_id);
  append_u64(output, value.role_receipt_id);
  append_u64(output, value.ethical_disposition_receipt_id);
  append_u16(output, value.dimensional_access.supported_axis_mask);
  append_u16(output, value.dimensional_access.stable_plane_mask);
  append_u16(output, value.dimensional_access.hidden_axis_sense_mask);
  append_bootstrap_u8(output, value.dimensional_access.transit_posture_id);
  append_bootstrap_u8(output, value.dimensional_access.equipment_retention);
  append_bootstrap_bytes(output, value.dimensional_access.reserved);
  for (const auto& segment : value.segments) {
    append_u32(output, segment.stable_segment_id);
    append_u32(output, segment.parent_segment_id);
    append_u16(output, segment.attachment_load_units);
    append_u16(output, segment.reachable_manipulation_units);
  }
  for (const auto locomotion : value.locomotion)
    append_bootstrap_u8(output, static_cast<std::uint8_t>(locomotion));
  append_bootstrap_bytes(output, value.senses);
  append_bootstrap_bytes(output, value.equipment_interfaces);
  for (const auto reserved : value.reserved1) append_u64(output, reserved);
}

[[nodiscard]] bool read_bootstrap_manifest(
    StateReader& reader, sim::actors::embodiment::EmbodimentManifestV1& value,
    bool legacy_v1) noexcept {
  std::uint8_t superfamily = 0U, support_medium = 0U, respiration = 0U, origin = 0U;
  if (!reader.take_u32(value.contract_version) || !reader.take_u32(value.canonical_size) ||
      !reader.take_u64(value.canonical_digest) || !reader.take_u64(value.stable_identity) ||
      !reader.take_u64(value.generation_seed) ||
      !reader.take_u64(value.receipts.law_generation_head) ||
      !reader.take_u64(value.receipts.habitat_receipt_id) ||
      !reader.take_u64(value.receipts.material_receipt_id) ||
      !reader.take_u64(value.receipts.climate_receipt_id) ||
      !reader.take_u8(superfamily) || !reader.take_u8(support_medium) ||
      !reader.take_u8(respiration) || !reader.take_u8(origin) ||
      !reader.take_u8(value.segment_count) || !reader.take_u8(value.joint_or_interface_count) ||
      !reader.take_u8(value.sense_count) || !reader.take_u8(value.equipment_interface_count) ||
      !reader.take_u8(value.locomotion_count) || !reader.take_u8(value.hydration_required) ||
      !reader.take_u8(value.thermal_regulation) || !reader.take_u8(value.metabolism_or_power) ||
      !reader.take_u8(value.manipulation_capability) || !reader.take_u8(value.damage_repair_capability) ||
      !reader.take_u8(value.observation_limit) || !read_bootstrap_bytes(reader, value.reserved0) ||
      !take_optional_legacy_bootstrap_padding(reader, legacy_v1, 4U) ||
      !reader.take_u64(value.culture_receipt_id) || !reader.take_u64(value.faction_receipt_id) ||
      !reader.take_u64(value.role_receipt_id) || !reader.take_u64(value.ethical_disposition_receipt_id) ||
      !reader.take_u16(value.dimensional_access.supported_axis_mask) ||
      !reader.take_u16(value.dimensional_access.stable_plane_mask) ||
      !reader.take_u16(value.dimensional_access.hidden_axis_sense_mask) ||
      !reader.take_u8(value.dimensional_access.transit_posture_id) ||
      !reader.take_u8(value.dimensional_access.equipment_retention) ||
      !read_bootstrap_bytes(reader, value.dimensional_access.reserved) ||
      !take_optional_legacy_bootstrap_padding(reader, legacy_v1, 2U))
    return false;
  value.superfamily = static_cast<sim::actors::embodiment::MorphologySuperfamilyV1>(superfamily);
  value.support_medium = static_cast<sim::actors::embodiment::SupportMediumV1>(support_medium);
  value.respiration = static_cast<sim::actors::embodiment::RespirationModeV1>(respiration);
  value.origin = static_cast<sim::actors::embodiment::OriginGrammarV1>(origin);
  for (auto& segment : value.segments) {
    if (!reader.take_u32(segment.stable_segment_id) || !reader.take_u32(segment.parent_segment_id) ||
        !reader.take_u16(segment.attachment_load_units) ||
        !reader.take_u16(segment.reachable_manipulation_units)) return false;
  }
  for (auto& locomotion : value.locomotion) {
    std::uint8_t encoded = 0U;
    if (!reader.take_u8(encoded)) return false;
    locomotion = static_cast<sim::actors::embodiment::LocomotionModeV1>(encoded);
  }
  if (!read_bootstrap_bytes(reader, value.senses) ||
      !read_bootstrap_bytes(reader, value.equipment_interfaces) ||
      !take_optional_legacy_bootstrap_padding(reader, legacy_v1, 4U))
    return false;
  for (auto& reserved : value.reserved1)
    if (!reader.take_u64(reserved)) return false;
  return true;
}

void append_bootstrap_generation_result(
    std::vector<std::byte>& output,
    const actors::generation::embodiment::D4GenerationResultV2& value) {
  append_bootstrap_manifest(output, value.manifest);
  append_u32(output, value.admission.contract_version);
  append_u32(output, value.admission.canonical_size);
  append_u64(output, value.admission.manifest_digest);
  append_u64(output, value.admission.stable_identity);
  append_u64(output, value.admission.law_generation_head);
  append_u64(output, value.admission.habitat_receipt_id);
  append_u16(output, value.admission.mechanical_domain_count);
  append_u16(output, value.admission.retained_bytes);
  append_u32(output, value.admission.scratch_bytes);
  append_u64(output, value.admission.candidate_work_units);
  const auto& receipt = value.receipt;
  append_u32(output, receipt.contract_version);
  append_u32(output, receipt.canonical_size);
  append_u64(output, receipt.canonical_digest);
  append_u64(output, receipt.request_digest);
  append_u64(output, receipt.manifest_digest);
  append_u64(output, receipt.stable_identity);
  append_u64(output, receipt.d4_habitat_head);
  append_u64(output, receipt.catalog_generation_head);
  append_u64(output, receipt.faction_identity);
  append_u64(output, receipt.faction_receipt_id);
  append_u16(output, receipt.retained_bytes);
  append_u16(output, receipt.candidate_work_units);
  append_u16(output, receipt.operational_axis_mask);
  append_bootstrap_u8(output, receipt.operational_dimension);
  append_bootstrap_u8(output, static_cast<std::uint8_t>(receipt.axis_schema));
  append_bootstrap_u8(output, static_cast<std::uint8_t>(receipt.morphology));
  append_bootstrap_u8(output, static_cast<std::uint8_t>(receipt.support_medium));
  append_bootstrap_bytes(output, receipt.reserved);
}

[[nodiscard]] bool read_bootstrap_generation_result(
    StateReader& reader, actors::generation::embodiment::D4GenerationResultV2& value,
    bool legacy_v1) noexcept {
  std::uint8_t axis_schema = 0U, morphology = 0U, support_medium = 0U;
  auto& receipt = value.receipt;
  if (!read_bootstrap_manifest(reader, value.manifest, legacy_v1) ||
      !reader.take_u32(value.admission.contract_version) ||
      !reader.take_u32(value.admission.canonical_size) ||
      !reader.take_u64(value.admission.manifest_digest) ||
      !reader.take_u64(value.admission.stable_identity) ||
      !reader.take_u64(value.admission.law_generation_head) ||
      !reader.take_u64(value.admission.habitat_receipt_id) ||
      !reader.take_u16(value.admission.mechanical_domain_count) ||
      !reader.take_u16(value.admission.retained_bytes) ||
      !reader.take_u32(value.admission.scratch_bytes) ||
      !reader.take_u64(value.admission.candidate_work_units) ||
      !reader.take_u32(receipt.contract_version) || !reader.take_u32(receipt.canonical_size) ||
      !reader.take_u64(receipt.canonical_digest) || !reader.take_u64(receipt.request_digest) ||
      !reader.take_u64(receipt.manifest_digest) || !reader.take_u64(receipt.stable_identity) ||
      !reader.take_u64(receipt.d4_habitat_head) || !reader.take_u64(receipt.catalog_generation_head) ||
      !reader.take_u64(receipt.faction_identity) || !reader.take_u64(receipt.faction_receipt_id) ||
      !reader.take_u16(receipt.retained_bytes) || !reader.take_u16(receipt.candidate_work_units) ||
      !reader.take_u16(receipt.operational_axis_mask) ||
      !reader.take_u8(receipt.operational_dimension) || !reader.take_u8(axis_schema) ||
      !reader.take_u8(morphology) || !reader.take_u8(support_medium) ||
      !read_bootstrap_bytes(reader, receipt.reserved) ||
      !take_optional_legacy_bootstrap_padding(reader, legacy_v1, 2U))
    return false;
  receipt.axis_schema = static_cast<actors::generation::embodiment::OperationalAxisSchemaV2>(axis_schema);
  receipt.morphology = static_cast<sim::actors::embodiment::MorphologySuperfamilyV1>(morphology);
  receipt.support_medium = static_cast<sim::actors::embodiment::SupportMediumV1>(support_medium);
  return true;
}

void append_bootstrap_resident_state(
    std::vector<std::byte>& output,
    const sim::state::mixed_resident::MixedResidentStateV1& value) {
  append_u32(output, value.contract_version);
  append_u32(output, value.canonical_size);
  append_u64(output, value.canonical_digest);
  const auto& heads = value.heads;
  append_u64(output, heads.configuration_head); append_u64(output, heads.content_catalog_head);
  append_u64(output, heads.faction_catalog_head); append_u64(output, heads.doctrine_catalog_head);
  append_u64(output, heads.embodiment_catalog_head); append_u64(output, heads.status_catalog_head);
  append_u64(output, value.universe_id); append_u64(output, value.world_id);
  append_u64(output, value.axis_schema_digest); append_u64(output, value.state_tick);
  append_bootstrap_u8(output, value.dimension); append_bootstrap_u8(output, value.active_lane_count);
  append_bootstrap_bytes(output, value.reserved);
  for (const auto& lane : value.lanes) {
    append_u64(output, lane.stable_identity); append_u64(output, lane.faction_binding_identity);
    append_u64(output, lane.content_binding_head); append_u64(output, lane.faction_binding_head);
    append_u64(output, lane.doctrine_binding_head); append_u64(output, lane.embodiment_binding_head);
    append_u64(output, lane.issuer_sequence); append_u64(output, lane.issuer_sequence_head);
    append_u64(output, lane.coordinate.coordinate_head); append_u64(output, lane.coordinate.reference_frame_id);
    for (const auto axis : lane.coordinate.axes) append_u64(output, static_cast<std::uint64_t>(axis));
    append_u32(output, lane.health_status.current_health); append_u32(output, lane.health_status.maximum_health);
    append_u32(output, lane.health_status.status_mask); append_u32(output, lane.health_status.reserved0);
    append_u64(output, lane.health_status.status_head);
    append_u64(output, lane.boss.parent_identity); append_u64(output, lane.boss.phase_head);
    append_u32(output, lane.boss.phase_generation); append_bootstrap_u8(output, lane.boss.component_ordinal);
    append_bootstrap_u8(output, lane.boss.active); append_bootstrap_u8(output, lane.boss.retired);
    append_bootstrap_u8(output, lane.boss.reserved0);
    append_bootstrap_u8(output, static_cast<std::uint8_t>(lane.role));
    append_bootstrap_u8(output, static_cast<std::uint8_t>(lane.team));
    append_bootstrap_u8(output, lane.lane); append_bootstrap_u8(output, lane.reserved0);
    append_bootstrap_bytes(output, lane.reserved1);
  }
}

[[nodiscard]] bool read_bootstrap_resident_state(
    StateReader& reader, sim::state::mixed_resident::MixedResidentStateV1& value,
    bool legacy_v1) noexcept {
  if (!reader.take_u32(value.contract_version) || !reader.take_u32(value.canonical_size) ||
      !reader.take_u64(value.canonical_digest)) return false;
  auto& heads = value.heads;
  if (!reader.take_u64(heads.configuration_head) || !reader.take_u64(heads.content_catalog_head) ||
      !reader.take_u64(heads.faction_catalog_head) || !reader.take_u64(heads.doctrine_catalog_head) ||
      !reader.take_u64(heads.embodiment_catalog_head) || !reader.take_u64(heads.status_catalog_head) ||
      !reader.take_u64(value.universe_id) || !reader.take_u64(value.world_id) ||
      !reader.take_u64(value.axis_schema_digest) || !reader.take_u64(value.state_tick) ||
      !reader.take_u8(value.dimension) || !reader.take_u8(value.active_lane_count) ||
      !read_bootstrap_bytes(reader, value.reserved)) return false;
  for (auto& lane : value.lanes) {
    std::uint8_t role = 0U, team = 0U;
    if (!reader.take_u64(lane.stable_identity) || !reader.take_u64(lane.faction_binding_identity) ||
        !reader.take_u64(lane.content_binding_head) || !reader.take_u64(lane.faction_binding_head) ||
        !reader.take_u64(lane.doctrine_binding_head) || !reader.take_u64(lane.embodiment_binding_head) ||
        !reader.take_u64(lane.issuer_sequence) || !reader.take_u64(lane.issuer_sequence_head) ||
        !reader.take_u64(lane.coordinate.coordinate_head) || !reader.take_u64(lane.coordinate.reference_frame_id)) return false;
    for (auto& axis : lane.coordinate.axes) { std::uint64_t encoded = 0U; if (!reader.take_u64(encoded)) return false; axis = static_cast<std::int64_t>(encoded); }
    if (!reader.take_u32(lane.health_status.current_health) || !reader.take_u32(lane.health_status.maximum_health) ||
        !reader.take_u32(lane.health_status.status_mask) || !reader.take_u32(lane.health_status.reserved0) ||
        !reader.take_u64(lane.health_status.status_head) || !reader.take_u64(lane.boss.parent_identity) ||
        !reader.take_u64(lane.boss.phase_head) || !reader.take_u32(lane.boss.phase_generation) ||
        !reader.take_u8(lane.boss.component_ordinal) || !reader.take_u8(lane.boss.active) ||
        !reader.take_u8(lane.boss.retired) || !reader.take_u8(lane.boss.reserved0) ||
        !reader.take_u8(role) || !reader.take_u8(team) || !reader.take_u8(lane.lane) ||
        !reader.take_u8(lane.reserved0) || !read_bootstrap_bytes(reader, lane.reserved1) ||
        !take_optional_legacy_bootstrap_padding(reader, legacy_v1, 4U)) return false;
    lane.role = static_cast<sim::state::mixed_resident::ResidentRoleV1>(role);
    lane.team = static_cast<sim::state::mixed_resident::ResidentTeamV1>(team);
  }
  return true;
}

void append_bootstrap_resident_receipt(
    std::vector<std::byte>& output,
    const sim::state::mixed_resident::MixedResidentValidationReceiptV1& value) {
  append_u32(output, value.contract_version); append_u32(output, value.canonical_size);
  append_u64(output, value.canonical_digest);
  append_bootstrap_u8(output, static_cast<std::uint8_t>(value.status));
  append_bootstrap_bytes(output, value.reserved);
  append_u64(output, value.state_digest); append_u64(output, value.context_digest);
  append_u16(output, value.work_units); append_bootstrap_bytes(output, value.reserved1);
}

[[nodiscard]] bool read_bootstrap_resident_receipt(
    StateReader& reader,
    sim::state::mixed_resident::MixedResidentValidationReceiptV1& value) noexcept {
  std::uint8_t status = 0U;
  if (!reader.take_u32(value.contract_version) || !reader.take_u32(value.canonical_size) ||
      !reader.take_u64(value.canonical_digest) || !reader.take_u8(status) ||
      !read_bootstrap_bytes(reader, value.reserved) || !reader.take_u64(value.state_digest) ||
      !reader.take_u64(value.context_digest) || !reader.take_u16(value.work_units) ||
      !read_bootstrap_bytes(reader, value.reserved1)) return false;
  value.status = static_cast<sim::state::mixed_resident::MixedResidentStateStatusV1>(status);
  return true;
}

void append_bootstrap_proposal(
    std::vector<std::byte>& output,
    const sim::bootstrap::mixed_v2::MixedSevenBootstrapProposalV1& value) {
  append_u32(output, value.contract_version);
  append_bootstrap_heads(output, value.heads);
  append_u64(output, value.deterministic_generation_seed);
  for (const auto& binding : value.roster) append_bootstrap_roster_binding(output, binding);
  for (const auto& embodiment : value.actor_embodiments)
    append_bootstrap_generation_result(output, embodiment);
  append_bootstrap_resident_state(output, value.residents.state);
  append_bootstrap_resident_receipt(output, value.residents.receipt);
  append_bootstrap_bytes(output, value.reserved);
}

[[nodiscard]] bool read_bootstrap_proposal(
    StateReader& reader,
    sim::bootstrap::mixed_v2::MixedSevenBootstrapProposalV1& value,
    bool legacy_v1) noexcept {
  if (!reader.take_u32(value.contract_version) ||
      !take_optional_legacy_bootstrap_padding(reader, legacy_v1, 4U) ||
      !read_bootstrap_heads(reader, value.heads) ||
      !reader.take_u64(value.deterministic_generation_seed)) return false;
  for (auto& binding : value.roster)
    if (!read_bootstrap_roster_binding(reader, binding, legacy_v1)) return false;
  for (auto& embodiment : value.actor_embodiments)
    if (!read_bootstrap_generation_result(reader, embodiment, legacy_v1)) return false;
  return read_bootstrap_resident_state(reader, value.residents.state, legacy_v1) &&
         read_bootstrap_resident_receipt(reader, value.residents.receipt) &&
         read_bootstrap_bytes(reader, value.reserved) &&
         take_optional_legacy_bootstrap_padding(reader, legacy_v1, 4U);
}

void append_bootstrap_receipt(
    std::vector<std::byte>& output,
    const sim::bootstrap::mixed_v2::MixedSevenBootstrapReceiptV1& value) {
  append_bootstrap_u8(output, value.runtime_authority ? 1U : 0U);
  append_bootstrap_u8(output, value.active_roster_count);
  append_u16(output, value.work_units);
  append_u32(output, value.contract_version);
  append_bootstrap_bytes(output, value.source_transport_sha256.bytes);
  append_u64(output, value.resident_state_digest);
  append_u64(output, value.proposal_digest);
  append_u64(output, value.receipt_digest);
}

[[nodiscard]] bool read_bootstrap_receipt(
    StateReader& reader,
    sim::bootstrap::mixed_v2::MixedSevenBootstrapReceiptV1& value) noexcept {
  std::uint8_t runtime_authority = 0U;
  if (!reader.take_u8(runtime_authority) || runtime_authority > 1U ||
      !reader.take_u8(value.active_roster_count) || !reader.take_u16(value.work_units) ||
      !reader.take_u32(value.contract_version) ||
      !read_bootstrap_bytes(reader, value.source_transport_sha256.bytes) ||
      !reader.take_u64(value.resident_state_digest) || !reader.take_u64(value.proposal_digest) ||
      !reader.take_u64(value.receipt_digest)) return false;
  value.runtime_authority = runtime_authority != 0U;
  return true;
}

[[nodiscard]] ArtifactError encode_mixed_seven_bootstrap(
    const ReplayMixedSevenBootstrapV1& source, std::vector<std::byte>& output) {
  using namespace sim::bootstrap::mixed_v2;
  if (validate_mixed_seven_bootstrap_v1(source.proposal, source.receipt) !=
      MixedSevenBootstrapStatusV1::Ready) return ArtifactError::InvalidPayload;
  output.clear();
  output.reserve(kReplayMixedSevenBootstrapBytesV2);
  append_bootstrap_proposal(output, source.proposal);
  append_bootstrap_receipt(output, source.receipt);
  return output.size() == kReplayMixedSevenBootstrapBytesV2 ? ArtifactError::None
                                                              : ArtifactError::InvalidPayload;
}

[[nodiscard]] ArtifactError decode_mixed_seven_bootstrap(
    std::span<const std::byte> input, std::uint16_t wire_version,
    ReplayMixedSevenBootstrapV1& output) noexcept {
  const bool legacy_v1 = wire_version == kReplayMixedSevenBootstrapWireVersionV1;
  if ((legacy_v1 && input.size() != kReplayMixedSevenBootstrapLegacyBytesV1) ||
      (!legacy_v1 && (wire_version != kReplayMixedSevenBootstrapWireVersionV2 ||
                      input.size() != kReplayMixedSevenBootstrapBytesV2)))
    return ArtifactError::InvalidPayload;
  ReplayMixedSevenBootstrapV1 candidate{};
  StateReader reader{input};
  if (!read_bootstrap_proposal(reader, candidate.proposal, legacy_v1) ||
      !read_bootstrap_receipt(reader, candidate.receipt) || !reader.done())
    return ArtifactError::InvalidPayload;
  if (sim::bootstrap::mixed_v2::validate_mixed_seven_bootstrap_v1(
          candidate.proposal, candidate.receipt) !=
      sim::bootstrap::mixed_v2::MixedSevenBootstrapStatusV1::Ready)
    return ArtifactError::InvalidPayload;
  output = candidate;
  return ArtifactError::None;
}

// D4ContentSetup is deliberately encoded as 32 bytes, independent of C++
// layout: {u32, u64, u32, u32, 3 * {u8, u16, u8}}.  It appears twice in a
// v4+ base state, once in ConfigurationImage and once in EnvironmentPins,
// because both canonical authorities independently bind the catalog and the
// executable Q/W/D map.  Never serialize its padding or raw object bytes.
constexpr std::size_t kD4ContentSetupWireBytes = 32U;
static_assert(kD4ContentSetupWireBytes ==
              4U + 8U + 4U + 4U +
                  sim::kD4ContentControlBindingCount * (1U + 2U + 1U));

void append_content_setup(std::vector<std::byte>& output,
                          const sim::D4ContentSetup& setup) {
  append_u32(output, setup.contract_version);
  append_u64(output, setup.catalog_digest);
  append_u32(output, setup.content_generation);
  append_u32(output, setup.canonical_bytes);
  for (const auto& binding : setup.active_controls) {
    output.push_back(static_cast<std::byte>(binding.control));
    append_u16(output, static_cast<std::uint16_t>(binding.action));
    output.push_back(static_cast<std::byte>(binding.content_entry));
  }
}

[[nodiscard]] bool read_content_setup(StateReader& reader,
                                      sim::D4ContentSetup& setup) noexcept {
  if (!reader.take_u32(setup.contract_version) ||
      !reader.take_u64(setup.catalog_digest) ||
      !reader.take_u32(setup.content_generation) ||
      !reader.take_u32(setup.canonical_bytes))
    return false;
  for (auto& binding : setup.active_controls) {
    std::uint8_t control = 0;
    std::uint16_t action = 0;
    if (!reader.take_u8(control) || !reader.take_u16(action) ||
        !reader.take_u8(binding.content_entry))
      return false;
    binding.control = static_cast<sim::D4ContentControl>(control);
    binding.action = static_cast<sim::ActionKind>(action);
  }
  return true;
}

[[nodiscard]] bool read_replay_config(std::span<const std::byte> input,
                                      std::uint16_t version,
                                      sim::SimulationConfig& config) noexcept {
  if (version == 1U) return read_config(input, config);
  if (version == 3U) {
    if (input.size() != kProfileReplayMetadataBytes ||
        !read_profile_metadata_v3(
            input.first(profile_metadata::kProfileMetadataEncodedBytesV3),
            config))
      return false;
    StateReader reader{
        input.subspan(profile_metadata::kProfileMetadataEncodedBytesV3)};
    return read_content_setup(reader, config.content_setup) && reader.done() &&
           (config.content_setup == sim::D4ContentSetup{} ||
            sim::valid_d4_content_setup(config.content_setup));
  }
  if (version != 2U || input.size() != kConfigurationBytes + 32U ||
      !read_config(input.first(kConfigurationBytes), config)) {
    return false;
  }
  StateReader reader{input.subspan(kConfigurationBytes)};
  return read_content_setup(reader, config.content_setup) && reader.done() &&
         sim::valid_d4_content_setup(config.content_setup);
}

[[nodiscard]] constexpr bool content_setup_empty(
    const sim::D4ContentSetup& setup) noexcept {
  return setup == sim::D4ContentSetup{};
}

[[nodiscard]] bool content_setup_is_admissible(
    const sim::checkpoint::CanonicalBaseState& state) noexcept {
  const auto& configuration = state.configuration.content_setup;
  const auto& environment = state.environment.content_setup;
  if (configuration != environment) return false;
  if (content_setup_empty(configuration)) return true;
  return sim::valid_d4_content_setup(configuration) &&
         configuration.content_generation ==
             state.configuration.content_compatibility_generation;
}

void append_coordinate(std::vector<std::byte>& output,
                       const universe::Coordinate& coordinate) {
  output.push_back(static_cast<std::byte>(coordinate.dimension));
  append_u64(output, coordinate.schema_digest);
  append_u64(output, coordinate.universe_id);
  append_u64(output, coordinate.world_id);
  append_u64(output, coordinate.topology_epoch);
  for (const std::int64_t axis : coordinate.axes)
    append_u64(output, static_cast<std::uint64_t>(axis));
  append_u64(output, coordinate.edge_progress.edge_id);
  append_u64(output, coordinate.edge_progress.units);
}

[[nodiscard]] bool read_coordinate(StateReader& reader,
                                   universe::Coordinate& coordinate) noexcept {
  std::uint64_t axis = 0;
  if (!reader.take_u8(coordinate.dimension) ||
      !reader.take_u64(coordinate.schema_digest) ||
      !reader.take_u64(coordinate.universe_id) ||
      !reader.take_u64(coordinate.world_id) ||
      !reader.take_u64(coordinate.topology_epoch))
    return false;
  for (std::int64_t& value : coordinate.axes) {
    if (!reader.take_u64(axis)) return false;
    value = std::bit_cast<std::int64_t>(axis);
  }
  return reader.take_u64(coordinate.edge_progress.edge_id) &&
         reader.take_u64(coordinate.edge_progress.units);
}

void append_actor_id(std::vector<std::byte>& output,
                     sim::actors::ActorId id) {
  append_u32(output, id.slot);
  append_u32(output, id.generation);
}

[[nodiscard]] bool read_actor_id(StateReader& reader,
                                 sim::actors::ActorId& id) noexcept {
  return reader.take_u32(id.slot) && reader.take_u32(id.generation);
}

void append_actor(std::vector<std::byte>& output,
                  const sim::actors::ActorView& actor) {
  append_actor_id(output, actor.id);
  append_u64(output, actor.identity.universe_generation);
  append_u64(output, actor.identity.spawn_serial);
  append_u64(output, actor.content_generation);
  output.push_back(static_cast<std::byte>(actor.archetype.classification));
  append_u32(output, actor.archetype.stable_id);
  append_u64(output, actor.archetype.generation);
  output.push_back(static_cast<std::byte>(actor.team));
  const std::array resources = {
      actor.resources.vitality.current.milli_units,
      actor.resources.vitality.maximum.milli_units,
      actor.resources.stability.current.milli_units,
      actor.resources.stability.maximum.milli_units,
      actor.resources.lattice_energy.current.milli_units,
      actor.resources.lattice_energy.maximum.milli_units,
      actor.resources.supplies.current.milli_units,
      actor.resources.supplies.maximum.milli_units,
  };
  for (const std::int32_t value : resources)
    append_u32(output, static_cast<std::uint32_t>(value));
  append_u32(output, static_cast<std::uint32_t>(actor.inventory_count));
  for (std::size_t index = 0; index < actor.inventory_count; ++index) {
    append_u32(output, actor.inventory[index].item_id);
    append_u64(output, actor.inventory[index].content_generation);
  }
  append_u32(output, static_cast<std::uint32_t>(actor.status_count));
  for (std::size_t index = 0; index < actor.status_count; ++index) {
    const auto& status = actor.statuses[index];
    output.push_back(static_cast<std::byte>(status.kind));
    output.push_back(static_cast<std::byte>(status.time_basis));
    append_u32(output, static_cast<std::uint32_t>(status.intensity.milli_units));
    append_u32(output, status.remaining_ticks);
  }
  output.push_back(actor.defeated ? std::byte{1} : std::byte{0});
}

[[nodiscard]] bool read_actor(StateReader& reader,
                              sim::actors::ActorView& actor) noexcept {
  std::uint8_t classification = 0;
  std::uint8_t team = 0;
  std::uint32_t scalar = 0;
  if (!read_actor_id(reader, actor.id) ||
      !reader.take_u64(actor.identity.universe_generation) ||
      !reader.take_u64(actor.identity.spawn_serial) ||
      !reader.take_u64(actor.content_generation) ||
      !reader.take_u8(classification) ||
      !reader.take_u32(actor.archetype.stable_id) ||
      !reader.take_u64(actor.archetype.generation) || !reader.take_u8(team))
    return false;
  actor.archetype.classification =
      static_cast<sim::actors::ArchetypeClass>(classification);
  actor.team = static_cast<sim::actors::Team>(team);
  std::array<sim::actors::FixedResource*, 8> resources = {
      &actor.resources.vitality.current, &actor.resources.vitality.maximum,
      &actor.resources.stability.current, &actor.resources.stability.maximum,
      &actor.resources.lattice_energy.current,
      &actor.resources.lattice_energy.maximum,
      &actor.resources.supplies.current, &actor.resources.supplies.maximum,
  };
  for (auto* resource : resources) {
    if (!reader.take_u32(scalar)) return false;
    resource->milli_units = std::bit_cast<std::int32_t>(scalar);
  }
  std::uint32_t count = 0;
  if (!reader.take_u32(count) || count > actor.inventory.size()) return false;
  actor.inventory_count = count;
  for (std::size_t index = 0; index < actor.inventory_count; ++index) {
    if (!reader.take_u32(actor.inventory[index].item_id) ||
        !reader.take_u64(actor.inventory[index].content_generation))
      return false;
  }
  if (!reader.take_u32(count) || count > actor.statuses.size()) return false;
  actor.status_count = count;
  for (std::size_t index = 0; index < actor.status_count; ++index) {
    std::uint8_t kind = 0;
    std::uint8_t basis = 0;
    if (!reader.take_u8(kind) || !reader.take_u8(basis) ||
        !reader.take_u32(scalar) ||
        !reader.take_u32(actor.statuses[index].remaining_ticks))
      return false;
    actor.statuses[index].kind = static_cast<sim::actors::StatusKind>(kind);
    actor.statuses[index].time_basis =
        static_cast<sim::actors::StatusTimeBasis>(basis);
    actor.statuses[index].intensity.milli_units =
        std::bit_cast<std::int32_t>(scalar);
  }
  std::uint8_t defeated = 0;
  if (!reader.take_u8(defeated) || defeated > 1U) return false;
  actor.defeated = defeated != 0U;
  return true;
}

void append_transit(std::vector<std::byte>& output,
                    const universe::ActorTransitState& transit) {
  append_u64(output, transit.actor_id);
  output.push_back(static_cast<std::byte>(transit.actor_class));
  append_coordinate(output, transit.position);
  append_u64(output, transit.node_id);
  output.push_back(static_cast<std::byte>(transit.phase));
  append_u64(output, transit.energy);
  append_u64(output, transit.cooldown_until_tick);
  append_u64(output, transit.state_head);
  append_u64(output, transit.active_seam_id);
  append_coordinate(output, transit.transit_origin);
  append_u64(output, transit.origin_node_id);
  append_coordinate(output, transit.pending_destination);
  append_u64(output, transit.pending_destination_node_id);
  append_u64(output, transit.departure_tick);
  append_u64(output, transit.arrival_tick);
  output.push_back(static_cast<std::byte>(transit.pending_occupancy_policy));
}

[[nodiscard]] bool read_transit(StateReader& reader,
                                universe::ActorTransitState& transit) noexcept {
  std::uint8_t phase = 0;
  std::uint8_t policy = 0;
  if (!reader.take_u64(transit.actor_id) ||
      !reader.take_u8(transit.actor_class) ||
      !read_coordinate(reader, transit.position) ||
      !reader.take_u64(transit.node_id) || !reader.take_u8(phase) ||
      !reader.take_u64(transit.energy) ||
      !reader.take_u64(transit.cooldown_until_tick) ||
      !reader.take_u64(transit.state_head) ||
      !reader.take_u64(transit.active_seam_id) ||
      !read_coordinate(reader, transit.transit_origin) ||
      !reader.take_u64(transit.origin_node_id) ||
      !read_coordinate(reader, transit.pending_destination) ||
      !reader.take_u64(transit.pending_destination_node_id) ||
      !reader.take_u64(transit.departure_tick) ||
      !reader.take_u64(transit.arrival_tick) || !reader.take_u8(policy))
    return false;
  transit.phase = static_cast<universe::ActorTransitState::Phase>(phase);
  transit.pending_occupancy_policy =
      static_cast<universe::OccupancyPolicy>(policy);
  return true;
}

// This is deliberately a local wire representation, rather than a raw copy
// of WeatherEvent.  The source structure contains size_t and may acquire
// layout padding; resumable artifacts must remain little-endian plain data.
void append_weather_event(std::vector<std::byte>& output,
                          const universe::climate::WeatherEvent& event) {
  const std::array identity = {
      event.event_id, event.manifest_id, event.manifest_generation,
      event.manifest_digest, event.universe_id, event.world_id,
      event.world_head, event.law_head, event.topology_head,
      event.event_type_id, event.cause_forcing_id, event.season_id,
      event.zone_id, event.start_universe_tick, event.end_universe_tick,
      event.update_cadence_ticks, event.forecast.model_id,
      event.forecast.issued_universe_tick, event.forecast.earliest_start_tick,
      event.forecast.latest_start_tick,
  };
  for (const std::uint64_t value : identity) append_u64(output, value);
  append_u32(output, event.forecast.confidence_basis_points);
  append_u32(output, static_cast<std::uint32_t>(event.effect_count));
  for (std::size_t index = 0; index < event.effect_count; ++index) {
    output.push_back(static_cast<std::byte>(event.effects[index].kind));
    append_u64(output, event.effects[index].unit_id);
    append_u64(output,
               static_cast<std::uint64_t>(event.effects[index].value));
  }
  append_u32(output, event.manifest_schema_version);
}

[[nodiscard]] bool read_weather_event(
    StateReader& reader, universe::climate::WeatherEvent& event) noexcept {
  std::array<std::uint64_t*, 20> identity = {
      &event.event_id, &event.manifest_id, &event.manifest_generation,
      &event.manifest_digest, &event.universe_id, &event.world_id,
      &event.world_head, &event.law_head, &event.topology_head,
      &event.event_type_id, &event.cause_forcing_id, &event.season_id,
      &event.zone_id, &event.start_universe_tick, &event.end_universe_tick,
      &event.update_cadence_ticks, &event.forecast.model_id,
      &event.forecast.issued_universe_tick,
      &event.forecast.earliest_start_tick, &event.forecast.latest_start_tick,
  };
  for (std::uint64_t* value : identity)
    if (!reader.take_u64(*value)) return false;
  std::uint32_t effect_count = 0;
  if (!reader.take_u32(event.forecast.confidence_basis_points) ||
      !reader.take_u32(effect_count) || effect_count > event.effects.size())
    return false;
  event.effect_count = effect_count;
  for (std::size_t index = 0; index < event.effect_count; ++index) {
    std::uint8_t kind = 0;
    std::uint64_t signed_value = 0;
    if (!reader.take_u8(kind) || !reader.take_u64(event.effects[index].unit_id) ||
        !reader.take_u64(signed_value))
      return false;
    event.effects[index].kind =
        static_cast<universe::climate::WeatherEffectKind>(kind);
    event.effects[index].value = std::bit_cast<std::int64_t>(signed_value);
  }
  return reader.take_u32(event.manifest_schema_version);
}

void append_climate_image(std::vector<std::byte>& output,
                          const sim::checkpoint::D4ClimateImage& climate) {
  output.push_back(climate.enabled ? std::byte{1} : std::byte{0});
  append_u64(output, climate.state_id);
  append_u64(output, climate.generation);
  append_u64(output, climate.output_digest);
  append_u64(output, climate.seed);
  const std::array context = {
      climate.context.universe_id, climate.context.world_id,
      climate.context.world_head, climate.context.universe_law_head,
      climate.context.celestial_solution_head, climate.context.topology_head,
      climate.context.material_head, climate.context.field_head,
  };
  for (const std::uint64_t value : context) append_u64(output, value);
  append_u32(output, static_cast<std::uint32_t>(climate.event_count));
  for (std::size_t index = 0; index < climate.event_count; ++index)
    append_weather_event(output, climate.events[index]);
}

[[nodiscard]] ArtifactError read_climate_image(
    StateReader& reader, sim::checkpoint::D4ClimateImage& climate) noexcept {
  std::uint8_t enabled = 0;
  if (!reader.take_u8(enabled) || enabled > 1U || !reader.take_u64(climate.state_id) ||
      !reader.take_u64(climate.generation) ||
      !reader.take_u64(climate.output_digest) || !reader.take_u64(climate.seed) ||
      !reader.take_u64(climate.context.universe_id) ||
      !reader.take_u64(climate.context.world_id) ||
      !reader.take_u64(climate.context.world_head) ||
      !reader.take_u64(climate.context.universe_law_head) ||
      !reader.take_u64(climate.context.celestial_solution_head) ||
      !reader.take_u64(climate.context.topology_head) ||
      !reader.take_u64(climate.context.material_head) ||
      !reader.take_u64(climate.context.field_head))
    return ArtifactError::InvalidPayload;
  climate.enabled = enabled != 0U;
  std::uint32_t event_count = 0;
  if (!reader.take_u32(event_count) || event_count > climate.events.size())
    return event_count > climate.events.size() ? ArtifactError::LimitExceeded
                                               : ArtifactError::InvalidPayload;
  climate.event_count = event_count;
  for (std::size_t index = 0; index < climate.event_count; ++index)
    if (!read_weather_event(reader, climate.events[index]))
      return ArtifactError::InvalidPayload;
  // Omitted fixed-capacity tails remain zero-initialized.  The inactive form
  // has no payload space for hidden state and is rejected before Simulation
  // is asked to reconstruct a candidate.
  if (climate.enabled ||
      (climate.state_id == 0U && climate.generation == 0U &&
       climate.output_digest == 0U && climate.seed == 0U &&
       climate.context.universe_id == 0U && climate.context.world_id == 0U &&
       climate.context.world_head == 0U &&
       climate.context.universe_law_head == 0U &&
       climate.context.celestial_solution_head == 0U &&
       climate.context.topology_head == 0U &&
       climate.context.material_head == 0U && climate.context.field_head == 0U &&
       climate.event_count == 0U))
    return ArtifactError::None;
  return ArtifactError::InvalidPayload;
}

// SAV-003 deliberately owns a plain, fixed-width encoding for this image
// rather than copying the in-memory object representation. Encounter state is
// canonical simulation state; this persistence consumer only transports it.
void append_encounter_image(
    std::vector<std::byte>& output,
    const sim::checkpoint::D4EncounterImage& encounter) {
  append_u32(output, encounter.version);
  const std::array identity = {
      encounter.encounter_id, encounter.content_head, encounter.roster_head,
      encounter.player_champion_id, encounter.ghost_id,
      encounter.enemy_champion_id, encounter.boss_id, encounter.objective_id,
      encounter.objective_head, encounter.fountain_id,
      encounter.telegraph_tick, encounter.guard_tick,
  };
  for (const std::uint64_t value : identity) append_u64(output, value);
  append_u32(output, encounter.fountain_stock);
  append_u32(output, encounter.boss_strike_count);
  append_u32(output, encounter.objective_guard_count);
  output.push_back(static_cast<std::byte>(encounter.boss_phase));
}

// Completion has a separate fixed-width wire image even though it is compact:
// copying its native layout would serialize padding and make endian behavior
// host-dependent.  The simulation remains the only semantic validator.
void append_completion_image(
    std::vector<std::byte>& output,
    const sim::checkpoint::D4CompletionImage& completion) {
  append_u32(output, completion.version);
  output.push_back(static_cast<std::byte>(completion.event_count));
  append_u64(output, completion.event_identity);
  append_u32(output, completion.event_version);
  append_u64(output, completion.committed_tick);
  append_u64(output, completion.objective_id);
  append_u64(output, completion.objective_head);
  append_u32(output, completion.objective_guard_count);
  append_u32(output, completion.boss_strike_count);
  append_u64(output, completion.facts_digest);
}

[[nodiscard]] ArtifactError read_completion_image(
    StateReader& reader,
    sim::checkpoint::D4CompletionImage& completion) noexcept {
  if (!reader.take_u32(completion.version) ||
      !reader.take_u8(completion.event_count) ||
      !reader.take_u64(completion.event_identity) ||
      !reader.take_u32(completion.event_version) ||
      !reader.take_u64(completion.committed_tick) ||
      !reader.take_u64(completion.objective_id) ||
      !reader.take_u64(completion.objective_head) ||
      !reader.take_u32(completion.objective_guard_count) ||
      !reader.take_u32(completion.boss_strike_count) ||
      !reader.take_u64(completion.facts_digest))
    return ArtifactError::InvalidPayload;
  // Fail before the state digest is checked, preserving a bounded and
  // unambiguous error for malformed bool-like/event-count bytes.
  return completion.event_count <= 1U ? ArtifactError::None
                                      : ArtifactError::LimitExceeded;
}

// POP-D4-003 has a fixed, pointer-free LE transport image.  The admission
// contract deliberately owns semantic validation; this codec only preserves
// every sealed scalar without copying native padding or depending on host
// enum/layout/endian representation.  It is 390 bytes at its two-resident
// capacity, below the admission contract's 1 KiB bound and needs no decode
// allocation.
constexpr std::size_t kPopulationAdmissionWireBytes = 390U;
static_assert(kPopulationAdmissionWireBytes < 1024U);

void append_population_admission_image(
    std::vector<std::byte>& output,
    const sim::actors::population::D4PopulationAdmissionResultV1& result) {
  const auto& receipt = result.receipt;
  append_u32(output, receipt.contract_version);
  append_u32(output, receipt.canonical_size);
  append_u64(output, receipt.canonical_digest);
  append_u64(output, receipt.population_identity);
  append_u64(output, receipt.population_state_digest);
  append_u64(output, receipt.enemy_roster_digest);
  append_u64(output, receipt.event_head);
  append_u64(output, receipt.pending_event_identity);
  append_u64(output, receipt.pending_event_sequence);
  append_u16(output, receipt.retained_bytes);
  append_u16(output, receipt.scratch_bytes);
  append_u16(output, receipt.candidate_work_units);
  output.push_back(static_cast<std::byte>(receipt.binding_count));
  output.push_back(static_cast<std::byte>(receipt.pending_event_count));
  for (const std::uint8_t value : receipt.reserved)
    output.push_back(static_cast<std::byte>(value));
  for (const auto& binding : result.bindings) {
    append_u32(output, binding.contract_version);
    append_u32(output, binding.canonical_size);
    append_u64(output, binding.canonical_digest);
    append_u64(output, binding.population_identity);
    append_u64(output, binding.population_state_digest);
    append_u64(output, binding.enemy_roster_identity);
    append_u64(output, binding.enemy_roster_digest);
    append_u64(output, binding.resident_identity);
    append_u64(output, binding.law_generation_head);
    append_u64(output, binding.habitat_receipt_id);
    append_u64(output, binding.faction_receipt_id);
    append_u64(output, binding.doctrine_receipt_id);
    append_u64(output, binding.event_head);
    append_u64(output, binding.lifecycle_proper_time);
    append_u64(output, binding.transit_state_head);
    append_u64(output, binding.issuer_sequence_head);
    append_u64(output, binding.stable_actor_identity.universe_generation);
    append_u64(output, binding.stable_actor_identity.spawn_serial);
    append_actor_id(output, binding.actor_id);
    output.push_back(static_cast<std::byte>(binding.resident_index));
    output.push_back(static_cast<std::byte>(binding.roster_entry_index));
    output.push_back(static_cast<std::byte>(binding.transit_lane));
    output.push_back(static_cast<std::byte>(binding.issuer_lane));
    output.push_back(static_cast<std::byte>(binding.resident_role));
    output.push_back(static_cast<std::byte>(binding.roster_tier));
    output.push_back(static_cast<std::byte>(binding.lifecycle));
    output.push_back(static_cast<std::byte>(binding.doctrine));
    for (const std::uint8_t value : binding.reserved)
      output.push_back(static_cast<std::byte>(value));
  }
}

[[nodiscard]] ArtifactError read_population_admission_image(
    StateReader& reader,
    sim::actors::population::D4PopulationAdmissionResultV1& result) noexcept {
  auto& receipt = result.receipt;
  if (!reader.take_u32(receipt.contract_version) ||
      !reader.take_u32(receipt.canonical_size) ||
      !reader.take_u64(receipt.canonical_digest) ||
      !reader.take_u64(receipt.population_identity) ||
      !reader.take_u64(receipt.population_state_digest) ||
      !reader.take_u64(receipt.enemy_roster_digest) ||
      !reader.take_u64(receipt.event_head) ||
      !reader.take_u64(receipt.pending_event_identity) ||
      !reader.take_u64(receipt.pending_event_sequence) ||
      !reader.take_u16(receipt.retained_bytes) ||
      !reader.take_u16(receipt.scratch_bytes) ||
      !reader.take_u16(receipt.candidate_work_units) ||
      !reader.take_u8(receipt.binding_count) ||
      !reader.take_u8(receipt.pending_event_count))
    return ArtifactError::InvalidPayload;
  for (std::uint8_t& value : receipt.reserved)
    if (!reader.take_u8(value)) return ArtifactError::InvalidPayload;
  for (auto& binding : result.bindings) {
    std::uint8_t role = 0;
    std::uint8_t tier = 0;
    std::uint8_t lifecycle = 0;
    if (!reader.take_u32(binding.contract_version) ||
        !reader.take_u32(binding.canonical_size) ||
        !reader.take_u64(binding.canonical_digest) ||
        !reader.take_u64(binding.population_identity) ||
        !reader.take_u64(binding.population_state_digest) ||
        !reader.take_u64(binding.enemy_roster_identity) ||
        !reader.take_u64(binding.enemy_roster_digest) ||
        !reader.take_u64(binding.resident_identity) ||
        !reader.take_u64(binding.law_generation_head) ||
        !reader.take_u64(binding.habitat_receipt_id) ||
        !reader.take_u64(binding.faction_receipt_id) ||
        !reader.take_u64(binding.doctrine_receipt_id) ||
        !reader.take_u64(binding.event_head) ||
        !reader.take_u64(binding.lifecycle_proper_time) ||
        !reader.take_u64(binding.transit_state_head) ||
        !reader.take_u64(binding.issuer_sequence_head) ||
        !reader.take_u64(binding.stable_actor_identity.universe_generation) ||
        !reader.take_u64(binding.stable_actor_identity.spawn_serial) ||
        !read_actor_id(reader, binding.actor_id) ||
        !reader.take_u8(binding.resident_index) ||
        !reader.take_u8(binding.roster_entry_index) ||
        !reader.take_u8(binding.transit_lane) ||
        !reader.take_u8(binding.issuer_lane) || !reader.take_u8(role) ||
        !reader.take_u8(tier) || !reader.take_u8(lifecycle) ||
        !reader.take_u8(binding.doctrine))
      return ArtifactError::InvalidPayload;
    binding.resident_role =
        static_cast<::latticewake::actors::population::ResidentRoleV1>(role);
    binding.roster_tier =
        static_cast<sim::encounter::generation::EnemyTierV1>(tier);
    binding.lifecycle =
        static_cast<::latticewake::actors::population::ResidentLifecycleV1>(
            lifecycle);
    for (std::uint8_t& value : binding.reserved)
      if (!reader.take_u8(value)) return ArtifactError::InvalidPayload;
  }
  return ArtifactError::None;
}

// Return Vow evidence has an explicit LE image.  It must never be represented
// by a C++ object copy: Coordinate contains host layout and this boundary must
// reject non-canonical boolean values before a candidate reaches Simulation.
void append_return_vow_image(
    std::vector<std::byte>& output,
    const sim::checkpoint::D4ReturnVowImage& return_vow) {
  output.push_back(return_vow.forward_settled ? std::byte{1} : std::byte{0});
  output.push_back(return_vow.return_settled ? std::byte{1} : std::byte{0});
  append_u64(output, return_vow.forward_arrival_tick);
  append_u64(output, return_vow.return_arrival_tick);
  append_coordinate(output, return_vow.origin);
  append_coordinate(output, return_vow.folded_destination);
}

[[nodiscard]] ArtifactError read_return_vow_image(
    StateReader& reader,
    sim::checkpoint::D4ReturnVowImage& return_vow) noexcept {
  std::uint8_t forward = 0;
  std::uint8_t returned = 0;
  if (!reader.take_u8(forward) || !reader.take_u8(returned) || forward > 1U ||
      returned > 1U || !reader.take_u64(return_vow.forward_arrival_tick) ||
      !reader.take_u64(return_vow.return_arrival_tick) ||
      !read_coordinate(reader, return_vow.origin) ||
      !read_coordinate(reader, return_vow.folded_destination)) {
    return ArtifactError::InvalidPayload;
  }
  return_vow.forward_settled = forward != 0U;
  return_vow.return_settled = returned != 0U;
  return ArtifactError::None;
}

void append_completion_attestation(
    std::vector<std::byte>& output,
    const sim::progression::D4CompletionAttestation& value) {
  append_u32(output, value.version);
  append_u64(output, value.session_id);
  append_u64(output, value.committed_tick);
  append_u64(output, value.d4_state_digest);
  append_u64(output, value.d4_canonical_hash);
  append_u64(output, value.d4_schema_digest);
  append_u64(output, value.source_document_digest);
  append_u64(output, value.completion_event_identity);
  append_u32(output, value.completion_event_version);
  append_u64(output, value.completion_facts_digest);
  append_u64(output, value.objective_id);
  append_u64(output, value.objective_head);
  append_u32(output, value.objective_guard_count);
  append_u32(output, value.boss_strike_count);
  append_u64(output, value.attestation_digest);
}

void append_d5_session_state_image(
    std::vector<std::byte>& output,
    const sim::progression::D5SessionStateImage& d5) {
  append_u32(output, d5.version);
  output.push_back(d5.active ? std::byte{1} : std::byte{0});
  output.push_back(d5.objective_complete ? std::byte{1} : std::byte{0});
  append_u64(output, d5.d4_state_digest);
  append_u64(output, d5.migration_destination_digest);
  append_u64(output, d5.policy_digest);
  append_u64(output, d5.canonical_head);
  append_u64(output, d5.tick);
  append_transit(output, d5.actor);
  append_u64(output, d5.selected_route_id);
  output.push_back(static_cast<std::byte>(d5.next_route_step));
  append_u64(output, d5.image_digest);
}

[[nodiscard]] bool read_d5_session_state_image(
    StateReader& reader, sim::progression::D5SessionStateImage& d5) noexcept {
  std::uint8_t active = 0U;
  std::uint8_t objective_complete = 0U;
  if (!reader.take_u32(d5.version) || !reader.take_u8(active) ||
      !reader.take_u8(objective_complete) || active > 1U ||
      objective_complete > 1U || !reader.take_u64(d5.d4_state_digest) ||
      !reader.take_u64(d5.migration_destination_digest) ||
      !reader.take_u64(d5.policy_digest) || !reader.take_u64(d5.canonical_head) ||
      !reader.take_u64(d5.tick) || !read_transit(reader, d5.actor) ||
      !reader.take_u64(d5.selected_route_id) || !reader.take_u8(d5.next_route_step) ||
      !reader.take_u64(d5.image_digest)) return false;
  d5.active = active != 0U;
  d5.objective_complete = objective_complete != 0U;
  return true;
}

void append_d5_completion_provenance(
    std::vector<std::byte>& output,
    const sim::progression::D5CompletionProvenanceV1& value) {
  append_u32(output, value.version);
  output.push_back(value.issued ? std::byte{1} : std::byte{0});
  append_u64(output, value.issuance_sequence);
  append_u64(output, value.session_id);
  append_u32(output, value.predecessor_campaign_version);
  append_u64(output, value.predecessor_campaign_hash);
  append_u64(output, value.d4_anchor_state_digest);
  append_u64(output, value.d4_anchor_canonical_hash);
  append_u64(output, value.d4_completion_attestation_digest);
  append_u64(output, value.d4_completion_facts_digest);
  append_u64(output, value.content_digest);
  append_u64(output, value.climate_manifest_digest);
  append_u64(output, value.worldgen_candidate_digest);
  append_u64(output, value.worldgen_admission_head);
  append_u64(output, value.d4_to_d5_migration_source_digest);
  append_u64(output, value.d4_to_d5_migration_destination_digest);
  append_u64(output, value.d5_policy_digest);
  append_u64(output, value.d5_image_digest);
  append_u64(output, value.d5_canonical_head);
  append_u64(output, value.d5_committed_tick);
  append_u64(output, value.d5_actor_identity);
  append_d5_session_state_image(output, value.pre_completion_state);
  output.push_back(static_cast<std::byte>(value.completion_intent.kind));
  append_u64(output, value.completion_intent.route_id);
  append_u64(output, value.completion_intent.transition_id);
  append_u64(output, value.completion_intent.authority_head);
  append_u64(output, value.completion_intent.target_tick);
  append_u64(output, value.completion_event_identity);
  append_u32(output, value.completion_event_version);
  append_u64(output, value.provenance_digest);
}

[[nodiscard]] bool read_d5_completion_provenance(
    StateReader& reader, sim::progression::D5CompletionProvenanceV1& value) noexcept {
  std::uint8_t issued = 0U;
  std::uint8_t intent_kind = 0U;
  if (!reader.take_u32(value.version) || !reader.take_u8(issued) || issued > 1U ||
      !reader.take_u64(value.issuance_sequence) || !reader.take_u64(value.session_id) ||
      !reader.take_u32(value.predecessor_campaign_version) ||
      !reader.take_u64(value.predecessor_campaign_hash) ||
      !reader.take_u64(value.d4_anchor_state_digest) ||
      !reader.take_u64(value.d4_anchor_canonical_hash) ||
      !reader.take_u64(value.d4_completion_attestation_digest) ||
      !reader.take_u64(value.d4_completion_facts_digest) ||
      !reader.take_u64(value.content_digest) || !reader.take_u64(value.climate_manifest_digest) ||
      !reader.take_u64(value.worldgen_candidate_digest) ||
      !reader.take_u64(value.worldgen_admission_head) ||
      !reader.take_u64(value.d4_to_d5_migration_source_digest) ||
      !reader.take_u64(value.d4_to_d5_migration_destination_digest) ||
      !reader.take_u64(value.d5_policy_digest) || !reader.take_u64(value.d5_image_digest) ||
      !reader.take_u64(value.d5_canonical_head) || !reader.take_u64(value.d5_committed_tick) ||
      !reader.take_u64(value.d5_actor_identity) ||
      !read_d5_session_state_image(reader, value.pre_completion_state) ||
      !reader.take_u8(intent_kind) ||
      !reader.take_u64(value.completion_intent.route_id) ||
      !reader.take_u64(value.completion_intent.transition_id) ||
      !reader.take_u64(value.completion_intent.authority_head) ||
      !reader.take_u64(value.completion_intent.target_tick) ||
      !reader.take_u64(value.completion_event_identity) ||
      !reader.take_u32(value.completion_event_version) ||
      !reader.take_u64(value.provenance_digest)) return false;
  value.issued = issued != 0U;
  value.completion_intent.kind = static_cast<sim::progression::D5IntentKind>(intent_kind);
  return true;
}

void append_d5_consequence_state(
    std::vector<std::byte>& output,
    const sim::progression::D5ConsequenceState& value) {
  append_u32(output, value.version);
  output.push_back(static_cast<std::byte>(value.dimension));
  append_u64(output, value.continuity_digest);
  append_u64(output, value.admitted_overlay_digest);
  append_u64(output, value.parent_d4_anchor_digest);
  append_u64(output, value.canonical_head);
  output.push_back(static_cast<std::byte>(value.choice));
  output.push_back(static_cast<std::byte>(value.route_condition));
  output.push_back(static_cast<std::byte>(value.recovery_route_available ? 1U : 0U));
  append_u64(output, value.roster_count);
  for (const auto& entry : value.roster) {
    append_u64(output, entry.identity.universe_generation);
    append_u64(output, entry.identity.spawn_serial);
    output.push_back(static_cast<std::byte>(entry.inherited_condition));
    output.push_back(static_cast<std::byte>(entry.aftermath));
  }
  append_u64(output, value.faction_count);
  for (const auto& faction : value.factions) {
    append_u64(output, faction.content_id);
    append_u64(output, faction.source_content_head);
    output.push_back(static_cast<std::byte>(faction.aftermath));
    append_u16(output, static_cast<std::uint16_t>(faction.stewardship_delta));
  }
  append_u64(output, value.scar_count);
  for (const auto& scar : value.scars) {
    append_u64(output, scar.predecessor.id);
    append_u64(output, scar.predecessor.predecessor_id);
    append_u64(output, scar.predecessor.node_id);
    append_u64(output, scar.predecessor.observation_tick);
    output.push_back(static_cast<std::byte>(scar.aftermath));
  }
  append_u64(output, value.state_digest);
}

[[nodiscard]] bool read_d5_consequence_state(
    StateReader& reader, sim::progression::D5ConsequenceState& value) noexcept {
  std::uint8_t dimension = 0U;
  std::uint8_t choice = 0U;
  std::uint8_t route = 0U;
  std::uint8_t recovery = 0U;
  std::uint64_t roster_count = 0U;
  std::uint64_t faction_count = 0U;
  std::uint64_t scar_count = 0U;
  if (!reader.take_u32(value.version) || !reader.take_u8(dimension) ||
      !reader.take_u64(value.continuity_digest) ||
      !reader.take_u64(value.admitted_overlay_digest) ||
      !reader.take_u64(value.parent_d4_anchor_digest) ||
      !reader.take_u64(value.canonical_head) || !reader.take_u8(choice) ||
      !reader.take_u8(route) || !reader.take_u8(recovery) || recovery > 1U ||
      !reader.take_u64(roster_count) || roster_count > value.roster.size())
    return false;
  value.dimension = dimension;
  value.choice = static_cast<sim::progression::D5AftermathChoice>(choice);
  value.route_condition =
      static_cast<sim::progression::D5RouteCondition>(route);
  value.recovery_route_available = recovery != 0U;
  value.roster_count = static_cast<std::size_t>(roster_count);
  for (auto& entry : value.roster) {
    std::uint8_t condition = 0U;
    std::uint8_t aftermath = 0U;
    if (!reader.take_u64(entry.identity.universe_generation) ||
        !reader.take_u64(entry.identity.spawn_serial) ||
        !reader.take_u8(condition) || !reader.take_u8(aftermath))
      return false;
    entry.inherited_condition =
        static_cast<sim::progression::D5ContinuityActorCondition>(condition);
    entry.aftermath =
        static_cast<sim::progression::D5RosterAftermath>(aftermath);
  }
  if (!reader.take_u64(faction_count) || faction_count > value.factions.size())
    return false;
  value.faction_count = static_cast<std::size_t>(faction_count);
  for (auto& faction : value.factions) {
    std::uint8_t aftermath = 0U;
    std::uint16_t stewardship = 0U;
    if (!reader.take_u64(faction.content_id) ||
        !reader.take_u64(faction.source_content_head) ||
        !reader.take_u8(aftermath) || !reader.take_u16(stewardship))
      return false;
    faction.aftermath =
        static_cast<sim::progression::D5FactionAftermath>(aftermath);
    faction.stewardship_delta = static_cast<std::int16_t>(stewardship);
  }
  if (!reader.take_u64(scar_count) || scar_count > value.scars.size())
    return false;
  value.scar_count = static_cast<std::size_t>(scar_count);
  for (auto& scar : value.scars) {
    std::uint8_t aftermath = 0U;
    if (!reader.take_u64(scar.predecessor.id) ||
        !reader.take_u64(scar.predecessor.predecessor_id) ||
        !reader.take_u64(scar.predecessor.node_id) ||
        !reader.take_u64(scar.predecessor.observation_tick) ||
        !reader.take_u8(aftermath))
      return false;
    scar.aftermath =
        static_cast<sim::progression::D5WorldScarAftermath>(aftermath);
  }
  return reader.take_u64(value.state_digest);
}

void append_d5_deception_state(
    std::vector<std::byte>& output,
    const sim::progression::D5DeceptionState& value) {
  append_u32(output, value.version);
  output.push_back(static_cast<std::byte>(value.dimension));
  output.push_back(static_cast<std::byte>(value.phase));
  output.push_back(static_cast<std::byte>(value.mode));
  append_u64(output, value.continuity_digest);
  append_u64(output, value.admitted_overlay_digest);
  append_u64(output, value.parent_d4_anchor_digest);
  append_u64(output, value.consequence_head);
  append_u64(output, value.deceiver_faction_content_id);
  append_u64(output, value.harmed_faction_content_id);
  append_u64(output, value.harmed_actor.universe_generation);
  append_u64(output, value.harmed_actor.spawn_serial);
  append_u64(output, value.truth_event_id);
  append_u64(output, value.confrontation_event_id);
  append_u16(output, value.player_belief_confidence_basis_points);
  append_u16(output, value.deceiver_belief_confidence_basis_points);
  append_u16(output, value.harmed_belief_confidence_basis_points);
  for (const auto& evidence : value.evidence) {
    append_u64(output, evidence.evidence_id);
    append_u64(output, evidence.truth_event_id);
    append_u64(output, evidence.source_faction_content_id);
    output.push_back(static_cast<std::byte>(evidence.kind));
    append_u32(output, evidence.disclosed_fields);
    append_u32(output, evidence.concealed_fields);
    append_u16(output, evidence.confidence_basis_points);
    append_u64(output, evidence.available_tick);
    append_u64(output, evidence.causal_chain_head);
  }
  output.push_back(static_cast<std::byte>(value.available_evidence_count));
  append_u64(output, value.evidence_chain_head);
  append_u64(output, value.state_digest);
}

[[nodiscard]] bool read_d5_deception_state(
    StateReader& reader, sim::progression::D5DeceptionState& value) noexcept {
  std::uint8_t dimension = 0U;
  std::uint8_t phase = 0U;
  std::uint8_t mode = 0U;
  if (!reader.take_u32(value.version) || !reader.take_u8(dimension) ||
      !reader.take_u8(phase) || !reader.take_u8(mode) ||
      !reader.take_u64(value.continuity_digest) ||
      !reader.take_u64(value.admitted_overlay_digest) ||
      !reader.take_u64(value.parent_d4_anchor_digest) ||
      !reader.take_u64(value.consequence_head) ||
      !reader.take_u64(value.deceiver_faction_content_id) ||
      !reader.take_u64(value.harmed_faction_content_id) ||
      !reader.take_u64(value.harmed_actor.universe_generation) ||
      !reader.take_u64(value.harmed_actor.spawn_serial) ||
      !reader.take_u64(value.truth_event_id) ||
      !reader.take_u64(value.confrontation_event_id) ||
      !reader.take_u16(value.player_belief_confidence_basis_points) ||
      !reader.take_u16(value.deceiver_belief_confidence_basis_points) ||
      !reader.take_u16(value.harmed_belief_confidence_basis_points))
    return false;
  value.dimension = dimension;
  value.phase = static_cast<sim::progression::D5RevelationPhase>(phase);
  value.mode = static_cast<sim::progression::D5DeceptionMode>(mode);
  for (auto& evidence : value.evidence) {
    std::uint8_t kind = 0U;
    if (!reader.take_u64(evidence.evidence_id) ||
        !reader.take_u64(evidence.truth_event_id) ||
        !reader.take_u64(evidence.source_faction_content_id) ||
        !reader.take_u8(kind) || !reader.take_u32(evidence.disclosed_fields) ||
        !reader.take_u32(evidence.concealed_fields) ||
        !reader.take_u16(evidence.confidence_basis_points) ||
        !reader.take_u64(evidence.available_tick) ||
        !reader.take_u64(evidence.causal_chain_head))
      return false;
    evidence.kind = static_cast<sim::progression::D5EvidenceKind>(kind);
  }
  return reader.take_u8(value.available_evidence_count) &&
         reader.take_u64(value.evidence_chain_head) &&
         reader.take_u64(value.state_digest);
}

[[nodiscard]] bool read_completion_attestation(
    StateReader& reader, sim::progression::D4CompletionAttestation& value) noexcept {
  return reader.take_u32(value.version) && reader.take_u64(value.session_id) &&
         reader.take_u64(value.committed_tick) &&
         reader.take_u64(value.d4_state_digest) &&
         reader.take_u64(value.d4_canonical_hash) &&
         reader.take_u64(value.d4_schema_digest) &&
         reader.take_u64(value.source_document_digest) &&
         reader.take_u64(value.completion_event_identity) &&
         reader.take_u32(value.completion_event_version) &&
         reader.take_u64(value.completion_facts_digest) &&
         reader.take_u64(value.objective_id) && reader.take_u64(value.objective_head) &&
         reader.take_u32(value.objective_guard_count) &&
         reader.take_u32(value.boss_strike_count) &&
         reader.take_u64(value.attestation_digest);
}

void append_campaign_state_delta(
    std::vector<std::byte>& output,
    const sim::progression::CampaignStateImage& image) {
  append_u32(output, image.version);
  output.push_back(static_cast<std::byte>(image.phase));
  append_completion_attestation(output, image.completion);
  const auto& link = image.worldgen_link;
  append_u32(output, link.version);
  output.push_back(static_cast<std::byte>(link.topology_authority));
  append_u64(output, link.policy_digest);
  append_u64(output, link.policy_topology_head);
  append_u64(output, link.schema_digest);
  append_u64(output, link.content_head);
  append_u64(output, link.world_seed);
  append_u64(output, link.world_candidate_digest);
  append_u64(output, link.world_admission_evidence_head);
  append_u16(output, link.mandatory_axis_mask);
  const auto& receipt = image.migration_receipt;
  append_u32(output, receipt.tool_version);
  append_u32(output, receipt.policy_version);
  append_u64(output, receipt.policy_id);
  append_u64(output, receipt.decision_id);
  append_u64(output, receipt.mandatory_axis_policy_digest);
  append_u64(output, receipt.mandatory_axis_evidence_head);
  append_u64(output, receipt.source_digest);
  append_u64(output, receipt.destination_digest);
  append_d5_session_state_image(output, image.d5);
  // CAMPAIGN-STATE-001 V1 remains byte-identical. V2 appends the one-shot
  // completion witness; V3 appends consequence, and V4 appends the bounded
  // claim/revelation evidence. Older decoders cannot reinterpret the layout.
  if (image.version >= sim::progression::kCampaignStateImageVersionV2) {
    append_d5_completion_provenance(output, image.completion_provenance);
  }
  if (image.version >= sim::progression::kCampaignStateImageVersionV3) {
    append_d5_consequence_state(output, image.consequence);
  }
  if (image.version >= sim::progression::kCampaignStateImageVersion) {
    append_d5_deception_state(output, image.deception);
  }
  append_u64(output, image.campaign_hash);
}

[[nodiscard]] ArtifactError read_campaign_state_delta(
    std::span<const std::byte> input,
    sim::progression::CampaignStateImage& image) noexcept {
  StateReader reader{input};
  std::uint8_t phase = 0;
  std::uint8_t topology_authority = 0;
  auto& link = image.worldgen_link;
  auto& receipt = image.migration_receipt;
  auto& d5 = image.d5;
  if (!reader.take_u32(image.version) || !reader.take_u8(phase) ||
      !read_completion_attestation(reader, image.completion) ||
      !reader.take_u32(link.version) || !reader.take_u8(topology_authority) ||
      !reader.take_u64(link.policy_digest) ||
      !reader.take_u64(link.policy_topology_head) ||
      !reader.take_u64(link.schema_digest) || !reader.take_u64(link.content_head) ||
      !reader.take_u64(link.world_seed) ||
      !reader.take_u64(link.world_candidate_digest) ||
      !reader.take_u64(link.world_admission_evidence_head) ||
      !reader.take_u16(link.mandatory_axis_mask) ||
      !reader.take_u32(receipt.tool_version) || !reader.take_u32(receipt.policy_version) ||
      !reader.take_u64(receipt.policy_id) || !reader.take_u64(receipt.decision_id) ||
      !reader.take_u64(receipt.mandatory_axis_policy_digest) ||
      !reader.take_u64(receipt.mandatory_axis_evidence_head) ||
      !reader.take_u64(receipt.source_digest) || !reader.take_u64(receipt.destination_digest) ||
      !read_d5_session_state_image(reader, d5))
    return ArtifactError::InvalidPayload;
  if (image.version != sim::progression::kCampaignStateImageVersionV1 &&
      image.version != sim::progression::kCampaignStateImageVersionV2 &&
      image.version != sim::progression::kCampaignStateImageVersionV3 &&
      image.version != sim::progression::kCampaignStateImageVersion)
    return ArtifactError::InvalidPayload;
  if (image.version >= sim::progression::kCampaignStateImageVersionV2 &&
      !read_d5_completion_provenance(reader, image.completion_provenance))
    return ArtifactError::InvalidPayload;
  if (image.version >= sim::progression::kCampaignStateImageVersionV3 &&
      !read_d5_consequence_state(reader, image.consequence))
    return ArtifactError::InvalidPayload;
  if (image.version >= sim::progression::kCampaignStateImageVersion &&
      !read_d5_deception_state(reader, image.deception))
    return ArtifactError::InvalidPayload;
  if (!reader.take_u64(image.campaign_hash) || !reader.done())
    return ArtifactError::InvalidPayload;
  if (
      phase != static_cast<std::uint8_t>(sim::progression::CampaignPhase::D5) ||
      topology_authority != static_cast<std::uint8_t>(
          universe::progression::D5CutoverTopologyAuthority::MandatoryAxisPolicy))
    return ArtifactError::InvalidPayload;
  image.phase = sim::progression::CampaignPhase::D5;
  image.policy = universe::progression::make_d5_live_product_fixture();
  link.topology_authority =
      universe::progression::D5CutoverTopologyAuthority::MandatoryAxisPolicy;
  return ArtifactError::None;
}

[[nodiscard]] ArtifactError encode_d5_replay_cutover(
    const sim::progression::D5ReplayCutoverImage& source,
    std::vector<std::byte>& output) {
  if (source.version != sim::progression::kD5ReplayCutoverImageVersion ||
      source.expected_d4_canonical_hash == 0U ||
      source.campaign.d4_anchor.canonical_hash != 0U ||
      source.campaign.d4_anchor.state_digest != 0U ||
      source.campaign.phase != sim::progression::CampaignPhase::D5 ||
      source.campaign.d5.tick != source.campaign.completion.committed_tick ||
      source.campaign.d5.objective_complete ||
      source.campaign.d5.selected_route_id != 0U ||
      source.campaign.d5.next_route_step != 0U ||
      source.campaign.d5.actor.phase != universe::ActorTransitState::Phase::AtNode) {
    return ArtifactError::InvalidPayload;
  }
  append_u32(output, source.version);
  append_u64(output, source.expected_d4_canonical_hash);
  append_campaign_state_delta(output, source.campaign);
  return output.size() <= kMaximumChunkPayloadBytes ? ArtifactError::None
                                                     : ArtifactError::Oversize;
}

[[nodiscard]] ArtifactError decode_d5_replay_cutover(
    std::span<const std::byte> input,
    sim::progression::D5ReplayCutoverImage& output) noexcept {
  if (input.size() <= 12U) return ArtifactError::InvalidPayload;
  sim::progression::D5ReplayCutoverImage candidate{};
  candidate.version = read_u32(input.data());
  candidate.expected_d4_canonical_hash = read_u64(input.data() + 4U);
  if (candidate.version != sim::progression::kD5ReplayCutoverImageVersion ||
      candidate.expected_d4_canonical_hash == 0U ||
      read_campaign_state_delta(input.subspan(12U), candidate.campaign) !=
          ArtifactError::None ||
      candidate.campaign.d5.tick != candidate.campaign.completion.committed_tick ||
      candidate.campaign.d5.objective_complete ||
      candidate.campaign.d5.selected_route_id != 0U ||
      candidate.campaign.d5.next_route_step != 0U ||
      candidate.campaign.d5.actor.phase !=
          universe::ActorTransitState::Phase::AtNode) {
    return ArtifactError::InvalidPayload;
  }
  output = candidate;
  return ArtifactError::None;
}

[[nodiscard]] ArtifactError encode_base_state_content(
    const sim::checkpoint::CanonicalBaseState& state,
    const std::shared_ptr<const ResumableClimateSetup>& climate_setup,
    std::vector<std::byte>& output);
[[nodiscard]] ArtifactError decode_base_state_content(
    std::span<const std::byte> input, std::uint16_t wire_version,
    ResumableSave& decoded) noexcept;

[[nodiscard]] ArtifactError encode_d5_replay_segment_anchor(
    const ReplayD5SegmentAnchor& source, std::vector<std::byte>& output) {
  if (source.version != kReplayD5SegmentAnchorVersion ||
      source.root_campaign_hash == 0U ||
      source.campaign.phase != sim::progression::CampaignPhase::D5 ||
      source.campaign.campaign_hash != source.root_campaign_hash ||
      source.campaign.d4_anchor.canonical_hash == 0U ||
      source.campaign.d4_anchor.state_digest == 0U ||
      source.campaign.d4_anchor.d4.climate.enabled !=
          static_cast<bool>(source.climate_setup)) {
    return ArtifactError::InvalidPayload;
  }
  std::vector<std::byte> base;
  const ArtifactError encoded_base = encode_base_state_content(
      source.campaign.d4_anchor, source.climate_setup, base);
  if (encoded_base != ArtifactError::None ||
      base.size() > kMaximumChunkPayloadBytes ||
      source.campaign.d4_anchor.version > std::numeric_limits<std::uint16_t>::max()) {
    return encoded_base == ArtifactError::None ? ArtifactError::Oversize : encoded_base;
  }
  append_u32(output, source.version);
  append_u16(output, static_cast<std::uint16_t>(source.campaign.d4_anchor.version));
  append_u32(output, static_cast<std::uint32_t>(base.size()));
  output.insert(output.end(), base.begin(), base.end());
  append_campaign_state_delta(output, source.campaign);
  append_u64(output, source.root_campaign_hash);
  return output.size() <= kMaximumChunkPayloadBytes ? ArtifactError::None
                                                     : ArtifactError::Oversize;
}

[[nodiscard]] ArtifactError decode_d5_replay_segment_anchor(
    std::span<const std::byte> input, ReplayD5SegmentAnchor& output) noexcept {
  try {
  constexpr std::size_t kPrefixBytes = 10U;
  constexpr std::size_t kSuffixBytes = 8U;
  if (input.size() <= kPrefixBytes + kSuffixBytes) return ArtifactError::InvalidPayload;
  ReplayD5SegmentAnchor candidate{};
  candidate.version = read_u32(input.data());
  const std::uint16_t base_wire_version = read_u16(input.data() + 4U);
  const std::uint32_t base_bytes = read_u32(input.data() + 6U);
  if (candidate.version != kReplayD5SegmentAnchorVersion ||
      base_bytes > input.size() - kPrefixBytes - kSuffixBytes ||
      base_bytes == 0U || (base_wire_version != 8U && base_wire_version != 9U &&
                           base_wire_version != 10U)) {
    return ArtifactError::InvalidPayload;
  }
  ResumableSave base{};
  const auto base_span = input.subspan(kPrefixBytes, base_bytes);
  const ArtifactError decoded_base =
      decode_base_state_content(base_span, base_wire_version, base);
  if (decoded_base != ArtifactError::None) return decoded_base;
  const auto delta_start = kPrefixBytes + base_bytes;
  if (read_campaign_state_delta(input.subspan(delta_start,
                                               input.size() - delta_start - kSuffixBytes),
                                candidate.campaign) != ArtifactError::None) {
    return ArtifactError::InvalidPayload;
  }
  candidate.campaign.d4_anchor = base.base_state;
  candidate.climate_setup = std::move(base.climate_setup);
  candidate.root_campaign_hash = read_u64(input.data() + input.size() - kSuffixBytes);
  if (candidate.root_campaign_hash == 0U ||
      candidate.root_campaign_hash != candidate.campaign.campaign_hash ||
      candidate.campaign.d4_anchor.canonical_hash == 0U ||
      candidate.campaign.d4_anchor.state_digest == 0U ||
      candidate.campaign.d4_anchor.d4.climate.enabled !=
          static_cast<bool>(candidate.climate_setup)) {
    return ArtifactError::InvalidPayload;
  }
  output = std::move(candidate);
  return ArtifactError::None;
  } catch (const std::bad_alloc&) {
    return ArtifactError::AllocationFailure;
  } catch (const std::length_error&) {
    return ArtifactError::LimitExceeded;
  }
}

[[nodiscard]] ArtifactError encode_d5_replay_intent(
    const ReplayD5Intent& source, std::vector<std::byte>& output) {
  if (source.sequence == 0U || source.canonical_hash == 0U) {
    return ArtifactError::SemanticOrder;
  }
  append_u64(output, source.sequence);
  output.push_back(static_cast<std::byte>(source.intent.kind));
  append_u64(output, source.intent.route_id);
  append_u64(output, source.intent.transition_id);
  append_u64(output, source.intent.authority_head);
  append_u64(output, source.intent.target_tick);
  append_u64(output, source.canonical_hash);
  return ArtifactError::None;
}

[[nodiscard]] ArtifactError decode_d5_replay_intent(
    std::span<const std::byte> input, ReplayD5Intent& output) noexcept {
  constexpr std::size_t kD5ReplayIntentBytes = 49U;
  if (input.size() != kD5ReplayIntentBytes) return ArtifactError::InvalidPayload;
  ReplayD5Intent candidate{};
  candidate.sequence = read_u64(input.data());
  candidate.intent.kind = static_cast<sim::progression::D5IntentKind>(
      std::to_integer<std::uint8_t>(input[8U]));
  candidate.intent.route_id = read_u64(input.data() + 9U);
  candidate.intent.transition_id = read_u64(input.data() + 17U);
  candidate.intent.authority_head = read_u64(input.data() + 25U);
  candidate.intent.target_tick = read_u64(input.data() + 33U);
  candidate.canonical_hash = read_u64(input.data() + 41U);
  if (candidate.sequence == 0U || candidate.canonical_hash == 0U) {
    return ArtifactError::SemanticOrder;
  }
  output = candidate;
  return ArtifactError::None;
}

[[nodiscard]] ArtifactError read_encounter_image(
    StateReader& reader, sim::checkpoint::D4EncounterImage& encounter) noexcept {
  std::uint8_t phase = 0;
  if (!reader.take_u32(encounter.version) ||
      !reader.take_u64(encounter.encounter_id) ||
      !reader.take_u64(encounter.content_head) ||
      !reader.take_u64(encounter.roster_head) ||
      !reader.take_u64(encounter.player_champion_id) ||
      !reader.take_u64(encounter.ghost_id) ||
      !reader.take_u64(encounter.enemy_champion_id) ||
      !reader.take_u64(encounter.boss_id) ||
      !reader.take_u64(encounter.objective_id) ||
      !reader.take_u64(encounter.objective_head) ||
      !reader.take_u64(encounter.fountain_id) ||
      !reader.take_u64(encounter.telegraph_tick) ||
      !reader.take_u64(encounter.guard_tick) ||
      !reader.take_u32(encounter.fountain_stock) ||
      !reader.take_u32(encounter.boss_strike_count) ||
      !reader.take_u32(encounter.objective_guard_count) ||
      !reader.take_u8(phase))
    return ArtifactError::InvalidPayload;
  encounter.boss_phase = phase;
  return ArtifactError::None;
}

void append_manifest_spec(std::vector<std::byte>& output,
                          const universe::climate::ClimateManifestSpec& spec) {
  append_u32(output, spec.schema_version);
  const std::array identity = {spec.manifest_id, spec.generation, spec.universe_id,
                               spec.world_id, spec.world_head, spec.universe_law_head,
                               spec.celestial_solution_head, spec.topology_head,
                               spec.material_head, spec.field_head, spec.weather_grammar_id,
                               spec.forecast_model_id, spec.cpu_fallback_id};
  for (const auto value : identity) append_u64(output, value);
  append_u64(output, spec.calendar.calendar_id);
  output.push_back(static_cast<std::byte>(spec.calendar.mode));
  append_u64(output, spec.calendar.epoch_universe_tick);
  append_u64(output, spec.calendar.cycle_duration.numerator);
  append_u64(output, spec.calendar.cycle_duration.denominator);
  append_u32(output, static_cast<std::uint32_t>(spec.calendar.season_count));
  for (std::size_t i = 0; i < spec.calendar.season_count; ++i) {
    append_u64(output, spec.calendar.seasons[i].season_id);
    append_u64(output, spec.calendar.seasons[i].start_phase_numerator);
  }
  append_u32(output, static_cast<std::uint32_t>(spec.forcing_count));
  for (std::size_t i = 0; i < spec.forcing_count; ++i) {
    const auto& value = spec.forcings[i];
    append_u64(output, value.forcing_id); output.push_back(static_cast<std::byte>(value.kind));
    for (const auto field : {value.source_entity_id, value.driver_head, value.law_head,
                             value.response_field_id, value.unit_id,
                             static_cast<std::uint64_t>(value.minimum_value),
                             static_cast<std::uint64_t>(value.maximum_value)}) append_u64(output, field);
    output.push_back(value.seasonal_driver ? std::byte{1} : std::byte{0});
    for (const auto field : {value.controller_entity_id, value.energy_source_id,
                             value.failure_mode_id, value.faction_owner_id}) append_u64(output, field);
  }
  append_u32(output, static_cast<std::uint32_t>(spec.zone_count));
  for (std::size_t i = 0; i < spec.zone_count; ++i) {
    const auto& value = spec.zones[i];
    append_u64(output, value.zone_id); append_u64(output, value.topology_region_id);
    append_u64(output, value.topology_head); append_u16(output, value.active_axis_mask);
    append_u32(output, value.environmental_media_mask); append_u64(output, value.hazard_budget_units);
  }
  append_u32(output, static_cast<std::uint32_t>(spec.event_type_count));
  for (std::size_t i = 0; i < spec.event_type_count; ++i) {
    const auto& value = spec.event_types[i];
    append_u64(output, value.event_type_id); output.push_back(static_cast<std::byte>(value.family));
    output.push_back(static_cast<std::byte>(value.severity));
    for (const auto field : {value.cause_forcing_id, value.minimum_warning_lead_ticks,
                             value.shelter_rule_id, value.counterplay_rule_id,
                             value.recovery_route_rule_id}) append_u64(output, field);
    append_u32(output, static_cast<std::uint32_t>(value.effect_count));
    for (std::size_t j = 0; j < value.effect_count; ++j) {
      const auto& effect = value.effects[j]; output.push_back(static_cast<std::byte>(effect.kind));
      append_u64(output, effect.unit_id); append_u64(output, static_cast<std::uint64_t>(effect.minimum_value));
      append_u64(output, static_cast<std::uint64_t>(effect.maximum_value));
      output.push_back(effect.disclosed_to_player ? std::byte{1} : std::byte{0});
      output.push_back(static_cast<std::byte>(effect.target_scope)); output.push_back(static_cast<std::byte>(effect.combination_law));
      append_u64(output, effect.target_id); append_u64(output, static_cast<std::uint64_t>(effect.aggregate_minimum_value));
      append_u64(output, static_cast<std::uint64_t>(effect.aggregate_maximum_value));
    }
    append_u32(output, static_cast<std::uint32_t>(value.cue_count));
    for (std::size_t j = 0; j < value.cue_count; ++j) { output.push_back(static_cast<std::byte>(value.cues[j].kind)); append_u64(output, value.cues[j].cue_id); }
    append_u64(output, value.zone_id); append_u64(output, value.required_route_rule_id);
    output.push_back(static_cast<std::byte>(value.required_route_target_kind)); append_u64(output, value.required_route_target_id);
    output.push_back(static_cast<std::byte>(value.shelter_target_kind)); append_u64(output, value.shelter_target_id);
    output.push_back(static_cast<std::byte>(value.recovery_route_target_kind)); append_u64(output, value.recovery_route_target_id);
  }
  append_u32(output, static_cast<std::uint32_t>(spec.topology_binding_count));
  for (std::size_t i = 0; i < spec.topology_binding_count; ++i) {
    const auto& value = spec.topology_bindings[i]; output.push_back(static_cast<std::byte>(value.target_kind));
    append_u64(output, value.target_id); append_u64(output, value.target_head); append_u64(output, value.zone_id);
    append_u64(output, value.safety_rule_id); output.push_back(static_cast<std::byte>(value.safety_roles));
    output.push_back(value.preserved_during_weather ? std::byte{1} : std::byte{0});
  }
  const auto& budget = spec.resident_budget;
  for (const auto value : {budget.maximum_active_regions, budget.maximum_active_fronts,
                           budget.maximum_active_boundaries, budget.maximum_active_sources,
                           budget.maximum_observers, budget.maximum_active_events}) append_u32(output, value);
  append_u64(output, budget.maximum_event_duration_ticks);
  append_u32(output, budget.maximum_topology_zone_bindings);
}

[[nodiscard]] bool read_bool(StateReader& reader, bool& value) noexcept {
  std::uint8_t encoded = 0;
  if (!reader.take_u8(encoded) || encoded > 1U) return false;
  value = encoded != 0U;
  return true;
}

[[nodiscard]] bool read_manifest_spec(StateReader& reader,
                                      universe::climate::ClimateManifestSpec& spec) noexcept {
  if (!reader.take_u32(spec.schema_version)) return false;
  for (auto* field : std::array<std::uint64_t*, 13>{&spec.manifest_id, &spec.generation, &spec.universe_id, &spec.world_id, &spec.world_head, &spec.universe_law_head, &spec.celestial_solution_head, &spec.topology_head, &spec.material_head, &spec.field_head, &spec.weather_grammar_id, &spec.forecast_model_id, &spec.cpu_fallback_id}) if (!reader.take_u64(*field)) return false;
  std::uint8_t mode = 0; std::uint32_t count = 0;
  if (!reader.take_u64(spec.calendar.calendar_id) || !reader.take_u8(mode) || !reader.take_u64(spec.calendar.epoch_universe_tick) || !reader.take_u64(spec.calendar.cycle_duration.numerator) || !reader.take_u64(spec.calendar.cycle_duration.denominator) || !reader.take_u32(count) || count > spec.calendar.seasons.size()) return false;
  spec.calendar.mode = static_cast<universe::climate::SeasonalMode>(mode); spec.calendar.season_count = count;
  for (std::size_t i = 0; i < count; ++i) if (!reader.take_u64(spec.calendar.seasons[i].season_id) || !reader.take_u64(spec.calendar.seasons[i].start_phase_numerator)) return false;
  if (!reader.take_u32(count) || count > spec.forcings.size()) return false;
  spec.forcing_count = count;
  for (std::size_t i = 0; i < count; ++i) { auto& v = spec.forcings[i]; std::uint8_t kind = 0; std::uint64_t signed_value = 0; if (!reader.take_u64(v.forcing_id) || !reader.take_u8(kind) || !reader.take_u64(v.source_entity_id) || !reader.take_u64(v.driver_head) || !reader.take_u64(v.law_head) || !reader.take_u64(v.response_field_id) || !reader.take_u64(v.unit_id) || !reader.take_u64(signed_value)) return false; v.minimum_value = std::bit_cast<std::int64_t>(signed_value); if (!reader.take_u64(signed_value) || !read_bool(reader, v.seasonal_driver) || !reader.take_u64(v.controller_entity_id) || !reader.take_u64(v.energy_source_id) || !reader.take_u64(v.failure_mode_id) || !reader.take_u64(v.faction_owner_id)) return false; v.maximum_value = std::bit_cast<std::int64_t>(signed_value); v.kind = static_cast<universe::climate::ForcingKind>(kind); }
  if (!reader.take_u32(count) || count > spec.zones.size()) return false;
  spec.zone_count = count;
  for (std::size_t i = 0; i < count; ++i) { auto& v = spec.zones[i]; if (!reader.take_u64(v.zone_id) || !reader.take_u64(v.topology_region_id) || !reader.take_u64(v.topology_head) || !reader.take_u16(v.active_axis_mask) || !reader.take_u32(v.environmental_media_mask) || !reader.take_u64(v.hazard_budget_units)) return false; }
  if (!reader.take_u32(count) || count > spec.event_types.size()) return false;
  spec.event_type_count = count;
  const std::uint32_t event_type_count = count;
  for (std::size_t i = 0; i < event_type_count; ++i) {
    auto& v = spec.event_types[i]; std::uint8_t family = 0, severity = 0;
    std::uint32_t effect_count = 0;
    if (!reader.take_u64(v.event_type_id) || !reader.take_u8(family) || !reader.take_u8(severity) || !reader.take_u64(v.cause_forcing_id) || !reader.take_u64(v.minimum_warning_lead_ticks) || !reader.take_u64(v.shelter_rule_id) || !reader.take_u64(v.counterplay_rule_id) || !reader.take_u64(v.recovery_route_rule_id) || !reader.take_u32(effect_count) || effect_count > v.effects.size()) return false;
    v.family = static_cast<universe::climate::WeatherFamily>(family); v.severity = static_cast<universe::climate::HazardSeverity>(severity); v.effect_count = effect_count;
    for (std::size_t j = 0; j < effect_count; ++j) { auto& e = v.effects[j]; std::uint8_t kind = 0, scope = 0, law = 0; std::uint64_t signed_value = 0; if (!reader.take_u8(kind) || !reader.take_u64(e.unit_id) || !reader.take_u64(signed_value)) return false; e.minimum_value = std::bit_cast<std::int64_t>(signed_value); if (!reader.take_u64(signed_value)) return false; e.maximum_value = std::bit_cast<std::int64_t>(signed_value); if (!read_bool(reader, e.disclosed_to_player) || !reader.take_u8(scope) || !reader.take_u8(law) || !reader.take_u64(e.target_id) || !reader.take_u64(signed_value)) return false; e.aggregate_minimum_value = std::bit_cast<std::int64_t>(signed_value); if (!reader.take_u64(signed_value)) return false; e.aggregate_maximum_value = std::bit_cast<std::int64_t>(signed_value); e.kind = static_cast<universe::climate::WeatherEffectKind>(kind); e.target_scope = static_cast<universe::climate::EffectTargetScope>(scope); e.combination_law = static_cast<universe::climate::EffectCombinationLaw>(law); }
    std::uint32_t cue_count = 0;
    if (!reader.take_u32(cue_count) || cue_count > v.cues.size()) return false;
    v.cue_count = cue_count;
    for (std::size_t j = 0; j < cue_count; ++j) { std::uint8_t kind = 0; if (!reader.take_u8(kind) || !reader.take_u64(v.cues[j].cue_id)) return false; v.cues[j].kind = static_cast<universe::climate::AccessibilityCueKind>(kind); }
    std::uint8_t route = 0, shelter = 0, recovery = 0;
    if (!reader.take_u64(v.zone_id) || !reader.take_u64(v.required_route_rule_id) || !reader.take_u8(route) || !reader.take_u64(v.required_route_target_id) || !reader.take_u8(shelter) || !reader.take_u64(v.shelter_target_id) || !reader.take_u8(recovery) || !reader.take_u64(v.recovery_route_target_id)) return false;
    v.required_route_target_kind = static_cast<universe::climate::TopologyTargetKind>(route); v.shelter_target_kind = static_cast<universe::climate::TopologyTargetKind>(shelter); v.recovery_route_target_kind = static_cast<universe::climate::TopologyTargetKind>(recovery);
  }
  if (!reader.take_u32(count) || count > spec.topology_bindings.size()) return false;
  spec.topology_binding_count = count;
  for (std::size_t i = 0; i < count; ++i) { auto& v = spec.topology_bindings[i]; std::uint8_t kind = 0, roles = 0; if (!reader.take_u8(kind) || !reader.take_u64(v.target_id) || !reader.take_u64(v.target_head) || !reader.take_u64(v.zone_id) || !reader.take_u64(v.safety_rule_id) || !reader.take_u8(roles) || !read_bool(reader, v.preserved_during_weather)) return false; v.target_kind = static_cast<universe::climate::TopologyTargetKind>(kind); v.safety_roles = roles; }
  auto& budget = spec.resident_budget;
  return reader.take_u32(budget.maximum_active_regions) && reader.take_u32(budget.maximum_active_fronts) && reader.take_u32(budget.maximum_active_boundaries) && reader.take_u32(budget.maximum_active_sources) && reader.take_u32(budget.maximum_observers) && reader.take_u32(budget.maximum_active_events) && reader.take_u64(budget.maximum_event_duration_ticks) && reader.take_u32(budget.maximum_topology_zone_bindings);
}

void append_resumable_climate_setup(std::vector<std::byte>& output,
                                    const ResumableClimateSetup& setup) {
  append_manifest_spec(output, setup.manifest);
  append_u32(output, setup.evolution_contract_version);
  for (const auto value : {setup.manifest_digest, setup.input_digest,
                           setup.output_digest, setup.universe_tick,
                           setup.deterministic_seed}) append_u64(output, value);
  output.push_back(setup.scalar_cpu_fallback_complete ? std::byte{1} : std::byte{0});
  append_u32(output, static_cast<std::uint32_t>(setup.emitted_event_count));
  for (std::size_t i = 0; i < setup.emitted_event_count; ++i)
    append_weather_event(output, setup.emitted_events[i]);
}

[[nodiscard]] ArtifactError read_resumable_climate_setup(
    StateReader& reader, ResumableClimateSetup& setup) noexcept {
  if (!read_manifest_spec(reader, setup.manifest) ||
      !reader.take_u32(setup.evolution_contract_version) ||
      !reader.take_u64(setup.manifest_digest) ||
      !reader.take_u64(setup.input_digest) ||
      !reader.take_u64(setup.output_digest) ||
      !reader.take_u64(setup.universe_tick) ||
      !reader.take_u64(setup.deterministic_seed) ||
      !read_bool(reader, setup.scalar_cpu_fallback_complete))
    return ArtifactError::InvalidPayload;
  std::uint32_t count = 0;
  if (!reader.take_u32(count)) return ArtifactError::InvalidPayload;
  if (count > setup.emitted_events.size()) return ArtifactError::LimitExceeded;
  setup.emitted_event_count = count;
  for (std::size_t i = 0; i < count; ++i)
    if (!read_weather_event(reader, setup.emitted_events[i]))
      return ArtifactError::InvalidPayload;
  return ArtifactError::None;
}

[[nodiscard]] ArtifactError materialize_save_config(
    const sim::checkpoint::ConfigurationImage& image,
    const std::shared_ptr<const ResumableClimateSetup>& setup,
    sim::SimulationConfig& configuration,
    std::optional<universe::climate::ClimateManifest>& manifest) noexcept {
  configuration = config_from_image(image);
  if (!sim::valid_d4_resident_profile(configuration.resident_profile))
    return ArtifactError::InvalidPayload;
  if (setup == nullptr) return ArtifactError::None;
  if (setup->emitted_event_count > setup->emitted_events.size())
    return ArtifactError::LimitExceeded;
  const auto built = universe::climate::make_climate_manifest(setup->manifest);
  if (built.status != universe::climate::ManifestStatus::Valid ||
      !built.manifest.has_value()) return ArtifactError::InvalidPayload;
  manifest.emplace(*built.manifest);
  if (setup->manifest_digest != manifest->canonical_digest)
    return ArtifactError::InvalidPayload;
  configuration.climate_setup = {
      .manifest = &*manifest,
      .proposal = {.evolution_contract_version =
                       setup->evolution_contract_version,
                   .manifest_digest = setup->manifest_digest,
                   .input_digest = setup->input_digest,
                   .output_digest = setup->output_digest,
                   .universe_tick = setup->universe_tick,
                   .deterministic_seed = setup->deterministic_seed,
                   .scalar_cpu_fallback_complete =
                       setup->scalar_cpu_fallback_complete,
                   .emitted_events = std::span(setup->emitted_events.data(),
                                               setup->emitted_event_count)}};
  return ArtifactError::None;
}

void append_mixed_resident_state(std::vector<std::byte>& output,
    const sim::state::mixed_resident::MixedResidentStateV1& value) {
  append_u32(output, value.contract_version); append_u32(output, value.canonical_size);
  append_u64(output, value.canonical_digest);
  const auto& h = value.heads;
  append_u64(output, h.configuration_head); append_u64(output, h.content_catalog_head);
  append_u64(output, h.faction_catalog_head); append_u64(output, h.doctrine_catalog_head);
  append_u64(output, h.embodiment_catalog_head); append_u64(output, h.status_catalog_head);
  append_u64(output, value.universe_id); append_u64(output, value.world_id);
  append_u64(output, value.axis_schema_digest); append_u64(output, value.state_tick);
  output.push_back(static_cast<std::byte>(value.dimension));
  output.push_back(static_cast<std::byte>(value.active_lane_count));
  for (const auto byte : value.reserved) output.push_back(static_cast<std::byte>(byte));
  for (const auto& lane : value.lanes) {
    append_u64(output, lane.stable_identity); append_u64(output, lane.faction_binding_identity);
    append_u64(output, lane.content_binding_head); append_u64(output, lane.faction_binding_head);
    append_u64(output, lane.doctrine_binding_head); append_u64(output, lane.embodiment_binding_head);
    append_u64(output, lane.issuer_sequence); append_u64(output, lane.issuer_sequence_head);
    append_u64(output, lane.coordinate.coordinate_head); append_u64(output, lane.coordinate.reference_frame_id);
    for (const auto axis : lane.coordinate.axes) append_u64(output, static_cast<std::uint64_t>(axis));
    append_u32(output, lane.health_status.current_health); append_u32(output, lane.health_status.maximum_health);
    append_u32(output, lane.health_status.status_mask); append_u32(output, lane.health_status.reserved0);
    append_u64(output, lane.health_status.status_head); append_u64(output, lane.boss.parent_identity);
    append_u64(output, lane.boss.phase_head); append_u32(output, lane.boss.phase_generation);
    output.push_back(static_cast<std::byte>(lane.boss.component_ordinal));
    output.push_back(static_cast<std::byte>(lane.boss.active)); output.push_back(static_cast<std::byte>(lane.boss.retired));
    output.push_back(static_cast<std::byte>(lane.boss.reserved0)); output.push_back(static_cast<std::byte>(lane.role));
    output.push_back(static_cast<std::byte>(lane.team)); output.push_back(static_cast<std::byte>(lane.lane));
    output.push_back(static_cast<std::byte>(lane.reserved0));
    for (const auto byte : lane.reserved1) output.push_back(static_cast<std::byte>(byte));
  }
}

void append_mixed_resident_receipt(std::vector<std::byte>& output,
    const sim::state::mixed_resident::MixedResidentValidationReceiptV1& value) {
  append_u32(output, value.contract_version); append_u32(output, value.canonical_size);
  append_u64(output, value.canonical_digest); output.push_back(static_cast<std::byte>(value.status));
  for (const auto byte : value.reserved) output.push_back(static_cast<std::byte>(byte));
  append_u64(output, value.state_digest); append_u64(output, value.context_digest);
  append_u16(output, value.work_units);
  for (const auto byte : value.reserved1) output.push_back(static_cast<std::byte>(byte));
}

void append_d4_resident_binding_v2(std::vector<std::byte>& output,
    const sim::checkpoint::D4ResidentBindingImageV10& value) {
  append_u32(output, value.version); append_u32(output, value.canonical_size);
  append_u64(output, value.canonical_digest);
  append_u64(output, value.heads.configuration_head);
  append_u64(output, value.heads.content_catalog_head);
  append_u64(output, value.heads.faction_catalog_head);
  append_u64(output, value.heads.doctrine_catalog_head);
  append_u64(output, value.heads.embodiment_catalog_head);
  append_u64(output, value.heads.status_catalog_head);
  append_u64(output, value.universe_id); append_u64(output, value.world_id);
  append_u64(output, value.axis_schema_digest);
  append_u64(output, value.actor_content_generation);
  output.push_back(static_cast<std::byte>(value.active_lane_count));
  for (const auto byte : value.reserved)
    output.push_back(static_cast<std::byte>(byte));
  for (const auto& lane : value.lanes) {
    append_actor_id(output, lane.actor);
    append_u64(output, lane.stable_identity.universe_generation);
    append_u64(output, lane.stable_identity.spawn_serial);
    append_u64(output, lane.faction_binding_identity);
    append_u64(output, lane.content_binding_head);
    append_u64(output, lane.faction_binding_head);
    append_u64(output, lane.doctrine_binding_head);
    append_u64(output, lane.embodiment_binding_head);
    append_u64(output, lane.boss_parent_identity);
    append_u64(output, lane.boss_phase_head);
    append_u32(output, lane.boss_phase_generation);
    output.push_back(static_cast<std::byte>(lane.role));
    output.push_back(static_cast<std::byte>(lane.team));
    output.push_back(static_cast<std::byte>(lane.lane));
    output.push_back(static_cast<std::byte>(lane.transit_slot));
    output.push_back(static_cast<std::byte>(lane.boss_component_ordinal));
    for (const auto byte : lane.reserved)
      output.push_back(static_cast<std::byte>(byte));
  }
}

void append_d4_resident_binding_receipt_v2(std::vector<std::byte>& output,
    const sim::state::mixed_resident::D4ResidentBindingReceiptV2& value) {
  append_u32(output, value.version); append_u32(output, value.canonical_size);
  append_u64(output, value.canonical_digest);
  output.push_back(static_cast<std::byte>(value.status));
  for (const auto byte : value.reserved)
    output.push_back(static_cast<std::byte>(byte));
  append_u64(output, value.binding_digest); append_u64(output, value.roster_digest);
  append_u16(output, value.work_units);
  for (const auto byte : value.reserved1)
    output.push_back(static_cast<std::byte>(byte));
}

[[nodiscard]] ArtifactError encode_base_state_content(
    const sim::checkpoint::CanonicalBaseState& state,
    const std::shared_ptr<const ResumableClimateSetup>& climate_setup,
    std::vector<std::byte>& output) {
  if (state.d4.roster.identity_history_count >
          sim::actors::kMaximumActorIdentityHistory ||
      state.d4.roster.active_count > sim::actors::kMaximumActors ||
      state.d4.combat.event_count > sim::combat::kMaximumTrailEvents ||
      state.d4.causal.count > physics::kMaximumCausalEvents ||
      state.d4.climate.event_count >
          sim::integration::kD4ClimatePersistenceEventCapacity)
    return ArtifactError::LimitExceeded;
  // v8 is permanently LegacyPair. v9 remains the imported dual-authority
  // layout; v10 is the seven-owner binding layout. No shape heuristic selects
  // a version.
  if ((state.configuration.resident_profile == sim::D4ResidentProfile::LegacyPair &&
      state.version != sim::checkpoint::kCanonicalBaseStateLegacyPairVersion) ||
      (state.configuration.resident_profile == sim::D4ResidentProfile::MixedSeven &&
       state.version != sim::checkpoint::kCanonicalBaseStateMixedSevenVersion &&
       state.version != sim::checkpoint::kCanonicalBaseStateSingleAuthorityVersion))
    return ArtifactError::UnsupportedVersion;
  if (state.d4.climate.enabled != static_cast<bool>(climate_setup) ||
      (climate_setup != nullptr &&
       climate_setup->emitted_event_count > climate_setup->emitted_events.size()))
    return ArtifactError::InvalidPayload;
  if (!sim::valid_d4_resident_profile(state.configuration.resident_profile) ||
      !content_setup_is_admissible(state))
    return ArtifactError::InvalidPayload;
  append_u32(output, state.version);
  append_u64(output, state.configuration.session_id);
  append_u64(output, state.configuration.master_seed);
  append_u64(output, state.configuration.ruleset_generation);
  append_u64(output, state.configuration.content_compatibility_generation);
  append_u32(output, state.configuration.tick_pipeline_version);
  output.push_back(static_cast<std::byte>(state.configuration.resident_profile));
  append_content_setup(output, state.configuration.content_setup);
  output.push_back(static_cast<std::byte>(state.environment.dimension));
  const std::array environment = {
      state.environment.universe_id, state.environment.world_id,
      state.environment.topology_epoch, state.environment.schema_digest,
      state.environment.law_generation, state.environment.law_head,
      state.environment.law_receipt_digest, state.environment.seam_id,
      state.environment.seam_topology_head,
      state.environment.seam_destination_head,
      state.environment.environment_digest,
  };
  for (const std::uint64_t value : environment) append_u64(output, value);
  append_u32(output, state.environment.d4_canonical_encoding_version);
  append_u32(output, state.environment.actor_roster_encoding_version);
  append_u32(output, state.environment.combat_encoding_version);
  append_u32(output, state.environment.climate_gameplay_contract_version);
  append_u32(output, state.environment.climate_manifest_schema_version);
  append_u64(output, state.environment.climate_manifest_digest);
  append_content_setup(output, state.environment.content_setup);
  append_u64(output, state.canonical.tick);
  append_u64(output, state.canonical.session_id);
  append_u64(output, state.canonical.ruleset_generation);
  append_u64(output, state.canonical.content_compatibility_generation);
  append_u32(output, state.canonical.tick_pipeline_version);
  append_u64(output, static_cast<std::uint64_t>(state.canonical.actor0_axis0));
  append_u64(output, state.canonical.combat_entropy);
  append_u64(output, state.canonical.accepted_command_count);
  append_u64(output, state.canonical.last_issuer_sequence);
  append_u32(output, static_cast<std::uint32_t>(state.random_domain_states.size()));
  for (const std::uint64_t value : state.random_domain_states) append_u64(output, value);
  append_u32(output, static_cast<std::uint32_t>(state.issuer_sequences.size()));
  for (const std::uint64_t value : state.issuer_sequences) append_u64(output, value);
  append_u64(output, state.d4.roster.content_generation);
  append_u32(output, static_cast<std::uint32_t>(state.d4.roster.slots.size()));
  append_u32(output, static_cast<std::uint32_t>(state.d4.roster.identity_history_count));
  append_u32(output, static_cast<std::uint32_t>(state.d4.roster.active_count));
  for (const auto& slot : state.d4.roster.slots) {
    append_u32(output, slot.generation);
    output.push_back(slot.occupied ? std::byte{1} : std::byte{0});
    if (slot.occupied) append_actor(output, slot.actor);
  }
  for (std::size_t index = 0;
       index < state.d4.roster.identity_history_count; ++index) {
    append_u64(output,
               state.d4.roster.identity_history[index].universe_generation);
    append_u64(output, state.d4.roster.identity_history[index].spawn_serial);
  }
  append_actor_id(output, state.d4.player);
  append_actor_id(output, state.d4.ghost);
  output.push_back(state.d4.population_admitted ? std::byte{1} : std::byte{0});
  if (state.d4.population_admitted)
    append_population_admission_image(output, state.d4.population_admission);
  const std::size_t transit_count =
      state.version == sim::checkpoint::kCanonicalBaseStateSingleAuthorityVersion
          ? sim::integration::kD4ResidentTransitCapacityV10
          : sim::integration::kD4ResidentActorCount;
  if (state.d4.active_transit_count != transit_count)
    return ArtifactError::InvalidPayload;
  append_u32(output, static_cast<std::uint32_t>(transit_count));
  for (std::size_t slot = 0U; slot < transit_count; ++slot)
    append_transit(output, state.d4.transit[slot]);
  append_u32(output, static_cast<std::uint32_t>(state.d4.combat.event_count));
  append_u64(output, state.d4.combat.next_event_id);
  for (std::size_t index = 0; index < state.d4.combat.event_count; ++index) {
    const auto& event = state.d4.combat.events[index];
    append_u64(output, event.event_id);
    append_u64(output, event.causation_id);
    append_u64(output, event.predecessor_event_id);
    output.push_back(static_cast<std::byte>(event.kind));
    append_actor_id(output, event.source);
    append_actor_id(output, event.target);
    output.push_back(static_cast<std::byte>(event.damage_type));
    output.push_back(static_cast<std::byte>(event.time_basis));
    append_u32(output, static_cast<std::uint32_t>(event.vitality_effect.milli_units));
    append_u32(output, static_cast<std::uint32_t>(event.stability_effect.milli_units));
    append_u32(output, static_cast<std::uint32_t>(event.bleeding_intensity.milli_units));
    append_u32(output, event.remaining_ticks);
    output.push_back(event.target_defeated ? std::byte{1} : std::byte{0});
  }
  append_u64(output, state.d4.time.universe_ticks);
  append_u64(output, state.d4.time.proper_subticks);
  append_u32(output, static_cast<std::uint32_t>(state.d4.causal.count));
  for (std::size_t index = 0; index < state.d4.causal.count; ++index) {
    const auto& event = state.d4.causal.events[index];
    append_u64(output, event.id);
    append_u64(output, event.predecessor_id);
    append_u64(output, event.node_id);
    append_u64(output, event.observation_tick);
  }
  append_u64(output, state.d4.next_combat_causation_id);
  append_encounter_image(output, state.d4.encounter);
  append_completion_image(output, state.d4.completion);
  append_return_vow_image(output, state.d4.return_vow);
  append_climate_image(output, state.d4.climate);
  if (climate_setup != nullptr) append_resumable_climate_setup(output, *climate_setup);
  if (state.version == sim::checkpoint::kCanonicalBaseStateMixedSevenVersion) {
    if (!state.d4.mixed_resident_admitted ||
        sim::state::mixed_resident::validate_mixed_resident_state_v1(
            state.d4.mixed_resident,
            {.expected_heads = state.d4.mixed_resident.heads,
             .universe_id = state.d4.mixed_resident.universe_id,
             .world_id = state.d4.mixed_resident.world_id,
             .axis_schema_digest = state.d4.mixed_resident.axis_schema_digest}) !=
            sim::state::mixed_resident::MixedResidentStateStatusV1::Ready)
      return ArtifactError::InvalidPayload;
    output.push_back(std::byte{1});
    append_mixed_resident_state(output, state.d4.mixed_resident);
    append_mixed_resident_receipt(output, state.d4.mixed_receipt);
    append_u64(output, state.d4.mixed_bootstrap_identity);
    append_u64(output, state.d4.mixed_bootstrap_receipt_digest);
  } else if (state.version ==
             sim::checkpoint::kCanonicalBaseStateSingleAuthorityVersion) {
    if (!state.d4.mixed_single_authority_admitted ||
        state.d4.mixed_binding.version !=
            sim::state::mixed_resident::kD4ResidentBindingVersionV2 ||
        state.d4.mixed_binding.active_lane_count !=
            sim::integration::kD4ResidentTransitCapacityV10 ||
        state.d4.mixed_binding.canonical_size == 0U ||
        state.d4.mixed_binding.canonical_digest == 0U)
      return ArtifactError::InvalidPayload;
    output.push_back(std::byte{1});
    append_d4_resident_binding_v2(output, state.d4.mixed_binding);
    append_d4_resident_binding_receipt_v2(output,
                                           state.d4.mixed_binding_receipt);
    append_u64(output, state.d4.mixed_bootstrap_identity);
    append_u64(output, state.d4.mixed_bootstrap_receipt_digest);
  }
  append_u64(output, state.canonical_hash);
  append_u64(output, state.state_digest);
  return output.size() <= kMaximumChunkPayloadBytes ? ArtifactError::None
                                                    : ArtifactError::Oversize;
}

[[nodiscard]] bool read_mixed_resident_state(StateReader& reader,
    sim::state::mixed_resident::MixedResidentStateV1& value) noexcept {
  if (!reader.take_u32(value.contract_version) || !reader.take_u32(value.canonical_size) ||
      !reader.take_u64(value.canonical_digest)) return false;
  auto& h = value.heads;
  if (!reader.take_u64(h.configuration_head) || !reader.take_u64(h.content_catalog_head) ||
      !reader.take_u64(h.faction_catalog_head) || !reader.take_u64(h.doctrine_catalog_head) ||
      !reader.take_u64(h.embodiment_catalog_head) || !reader.take_u64(h.status_catalog_head) ||
      !reader.take_u64(value.universe_id) || !reader.take_u64(value.world_id) ||
      !reader.take_u64(value.axis_schema_digest) || !reader.take_u64(value.state_tick) ||
      !reader.take_u8(value.dimension) || !reader.take_u8(value.active_lane_count)) return false;
  for (auto& byte : value.reserved) if (!reader.take_u8(byte)) return false;
  for (auto& lane : value.lanes) {
    if (!reader.take_u64(lane.stable_identity) || !reader.take_u64(lane.faction_binding_identity) ||
        !reader.take_u64(lane.content_binding_head) || !reader.take_u64(lane.faction_binding_head) ||
        !reader.take_u64(lane.doctrine_binding_head) || !reader.take_u64(lane.embodiment_binding_head) ||
        !reader.take_u64(lane.issuer_sequence) || !reader.take_u64(lane.issuer_sequence_head) ||
        !reader.take_u64(lane.coordinate.coordinate_head) || !reader.take_u64(lane.coordinate.reference_frame_id)) return false;
    for (auto& axis : lane.coordinate.axes) { std::uint64_t raw = 0; if (!reader.take_u64(raw)) return false; axis = std::bit_cast<std::int64_t>(raw); }
    if (!reader.take_u32(lane.health_status.current_health) || !reader.take_u32(lane.health_status.maximum_health) ||
        !reader.take_u32(lane.health_status.status_mask) || !reader.take_u32(lane.health_status.reserved0) ||
        !reader.take_u64(lane.health_status.status_head) || !reader.take_u64(lane.boss.parent_identity) ||
        !reader.take_u64(lane.boss.phase_head) || !reader.take_u32(lane.boss.phase_generation) ||
        !reader.take_u8(lane.boss.component_ordinal) || !reader.take_u8(lane.boss.active) ||
        !reader.take_u8(lane.boss.retired) || !reader.take_u8(lane.boss.reserved0)) return false;
    std::uint8_t role = 0, team = 0;
    if (!reader.take_u8(role) || !reader.take_u8(team) || !reader.take_u8(lane.lane) || !reader.take_u8(lane.reserved0)) return false;
    lane.role = static_cast<sim::state::mixed_resident::ResidentRoleV1>(role);
    lane.team = static_cast<sim::state::mixed_resident::ResidentTeamV1>(team);
    for (auto& byte : lane.reserved1) if (!reader.take_u8(byte)) return false;
  }
  return true;
}

[[nodiscard]] bool read_mixed_resident_receipt(StateReader& reader,
    sim::state::mixed_resident::MixedResidentValidationReceiptV1& value) noexcept {
  std::uint8_t status = 0;
  if (!reader.take_u32(value.contract_version) || !reader.take_u32(value.canonical_size) ||
      !reader.take_u64(value.canonical_digest) || !reader.take_u8(status)) return false;
  value.status = static_cast<sim::state::mixed_resident::MixedResidentStateStatusV1>(status);
  for (auto& byte : value.reserved) if (!reader.take_u8(byte)) return false;
  if (!reader.take_u64(value.state_digest) || !reader.take_u64(value.context_digest) || !reader.take_u16(value.work_units)) return false;
  for (auto& byte : value.reserved1) if (!reader.take_u8(byte)) return false;
  return true;
}

[[nodiscard]] bool read_d4_resident_binding_v2(StateReader& reader,
    sim::checkpoint::D4ResidentBindingImageV10& value) noexcept {
  if (!reader.take_u32(value.version) || !reader.take_u32(value.canonical_size) ||
      !reader.take_u64(value.canonical_digest) ||
      !reader.take_u64(value.heads.configuration_head) ||
      !reader.take_u64(value.heads.content_catalog_head) ||
      !reader.take_u64(value.heads.faction_catalog_head) ||
      !reader.take_u64(value.heads.doctrine_catalog_head) ||
      !reader.take_u64(value.heads.embodiment_catalog_head) ||
      !reader.take_u64(value.heads.status_catalog_head) ||
      !reader.take_u64(value.universe_id) || !reader.take_u64(value.world_id) ||
      !reader.take_u64(value.axis_schema_digest) ||
      !reader.take_u64(value.actor_content_generation) ||
      !reader.take_u8(value.active_lane_count)) return false;
  for (auto& byte : value.reserved) if (!reader.take_u8(byte)) return false;
  for (auto& lane : value.lanes) {
    std::uint8_t role = 0U;
    std::uint8_t team = 0U;
    if (!read_actor_id(reader, lane.actor) ||
        !reader.take_u64(lane.stable_identity.universe_generation) ||
        !reader.take_u64(lane.stable_identity.spawn_serial) ||
        !reader.take_u64(lane.faction_binding_identity) ||
        !reader.take_u64(lane.content_binding_head) ||
        !reader.take_u64(lane.faction_binding_head) ||
        !reader.take_u64(lane.doctrine_binding_head) ||
        !reader.take_u64(lane.embodiment_binding_head) ||
        !reader.take_u64(lane.boss_parent_identity) ||
        !reader.take_u64(lane.boss_phase_head) ||
        !reader.take_u32(lane.boss_phase_generation) ||
        !reader.take_u8(role) || !reader.take_u8(team) ||
        !reader.take_u8(lane.lane) || !reader.take_u8(lane.transit_slot) ||
        !reader.take_u8(lane.boss_component_ordinal)) return false;
    lane.role = static_cast<sim::state::mixed_resident::ResidentRoleV1>(role);
    lane.team = static_cast<sim::state::mixed_resident::ResidentTeamV1>(team);
    for (auto& byte : lane.reserved) if (!reader.take_u8(byte)) return false;
  }
  return true;
}

[[nodiscard]] bool read_d4_resident_binding_receipt_v2(StateReader& reader,
    sim::state::mixed_resident::D4ResidentBindingReceiptV2& value) noexcept {
  std::uint8_t status = 0U;
  if (!reader.take_u32(value.version) || !reader.take_u32(value.canonical_size) ||
      !reader.take_u64(value.canonical_digest) || !reader.take_u8(status))
    return false;
  value.status =
      static_cast<sim::state::mixed_resident::D4ResidentBindingStatusV2>(status);
  for (auto& byte : value.reserved) if (!reader.take_u8(byte)) return false;
  if (!reader.take_u64(value.binding_digest) ||
      !reader.take_u64(value.roster_digest) ||
      !reader.take_u16(value.work_units)) return false;
  for (auto& byte : value.reserved1) if (!reader.take_u8(byte)) return false;
  return true;
}

[[nodiscard]] ArtifactError decode_base_state_content(
    std::span<const std::byte> input,
    std::uint16_t wire_version, ResumableSave& decoded) noexcept {
  sim::checkpoint::CanonicalBaseState state;
  StateReader reader{input};
  auto take_environment_u64 = [&](std::uint64_t& value) noexcept {
    return reader.take_u64(value);
  };
  if (!reader.take_u32(state.version) ||
      !reader.take_u64(state.configuration.session_id) ||
      !reader.take_u64(state.configuration.master_seed) ||
      !reader.take_u64(state.configuration.ruleset_generation) ||
      !reader.take_u64(state.configuration.content_compatibility_generation) ||
      !reader.take_u32(state.configuration.tick_pipeline_version) ||
      (wire_version >= 8U && ![&]() noexcept {
        std::uint8_t profile = 0;
        if (!reader.take_u8(profile)) return false;
        state.configuration.resident_profile =
            static_cast<sim::D4ResidentProfile>(profile);
        return sim::valid_d4_resident_profile(
            state.configuration.resident_profile);
      }()) ||
      (wire_version >= 4U &&
       !read_content_setup(reader, state.configuration.content_setup)) ||
      !reader.take_u8(state.environment.dimension) ||
      !take_environment_u64(state.environment.universe_id) ||
      !take_environment_u64(state.environment.world_id) ||
      !take_environment_u64(state.environment.topology_epoch) ||
      !take_environment_u64(state.environment.schema_digest) ||
      !take_environment_u64(state.environment.law_generation) ||
      !take_environment_u64(state.environment.law_head) ||
      !take_environment_u64(state.environment.law_receipt_digest) ||
      !take_environment_u64(state.environment.seam_id) ||
      !take_environment_u64(state.environment.seam_topology_head) ||
      !take_environment_u64(state.environment.seam_destination_head) ||
      !take_environment_u64(state.environment.environment_digest) ||
      !reader.take_u32(state.environment.d4_canonical_encoding_version) ||
      !reader.take_u32(state.environment.actor_roster_encoding_version) ||
      !reader.take_u32(state.environment.combat_encoding_version) ||
      !reader.take_u32(state.environment.climate_gameplay_contract_version) ||
      !reader.take_u32(state.environment.climate_manifest_schema_version) ||
      !reader.take_u64(state.environment.climate_manifest_digest) ||
      (wire_version >= 4U &&
       !read_content_setup(reader, state.environment.content_setup)) ||
      !reader.take_u64(state.canonical.tick) ||
      !reader.take_u64(state.canonical.session_id) ||
      !reader.take_u64(state.canonical.ruleset_generation) ||
      !reader.take_u64(state.canonical.content_compatibility_generation) ||
      !reader.take_u32(state.canonical.tick_pipeline_version))
    return ArtifactError::InvalidPayload;
  std::uint64_t signed64 = 0;
  if (!reader.take_u64(signed64) ||
      !reader.take_u64(state.canonical.combat_entropy) ||
      !reader.take_u64(state.canonical.accepted_command_count) ||
      !reader.take_u64(state.canonical.last_issuer_sequence))
    return ArtifactError::InvalidPayload;
  state.canonical.actor0_axis0 = std::bit_cast<std::int64_t>(signed64);
  std::uint32_t count = 0;
  if (!reader.take_u32(count) || count != state.random_domain_states.size())
    return ArtifactError::LimitExceeded;
  for (auto& value : state.random_domain_states)
    if (!reader.take_u64(value)) return ArtifactError::InvalidPayload;
  const std::size_t issuer_count = wire_version >= 8U
                                       ? state.issuer_sequences.size()
                                       : kLegacySaveMetadataIssuerCount;
  if (!reader.take_u32(count) || count != issuer_count)
    return ArtifactError::LimitExceeded;
  for (std::size_t lane = 0; lane < issuer_count; ++lane)
    if (!reader.take_u64(state.issuer_sequences[lane]))
      return ArtifactError::InvalidPayload;
  std::uint32_t history_count = 0;
  std::uint32_t active_count = 0;
  if (!reader.take_u64(state.d4.roster.content_generation) ||
      !reader.take_u32(count) || count != state.d4.roster.slots.size() ||
      !reader.take_u32(history_count) ||
      history_count > sim::actors::kMaximumActorIdentityHistory ||
      !reader.take_u32(active_count) ||
      active_count > sim::actors::kMaximumActors)
    return ArtifactError::LimitExceeded;
  state.d4.roster.identity_history_count = history_count;
  state.d4.roster.active_count = active_count;
  for (auto& slot : state.d4.roster.slots) {
    std::uint8_t occupied = 0;
    if (!reader.take_u32(slot.generation) || !reader.take_u8(occupied) ||
        occupied > 1U)
      return ArtifactError::InvalidPayload;
    slot.occupied = occupied != 0U;
    if (slot.occupied && !read_actor(reader, slot.actor))
      return ArtifactError::InvalidPayload;
  }
  for (std::size_t index = 0; index < history_count; ++index) {
    if (!reader.take_u64(
            state.d4.roster.identity_history[index].universe_generation) ||
        !reader.take_u64(state.d4.roster.identity_history[index].spawn_serial))
      return ArtifactError::InvalidPayload;
  }
  if (!read_actor_id(reader, state.d4.player) ||
      !read_actor_id(reader, state.d4.ghost))
    return ArtifactError::InvalidPayload;
  if (wire_version >= 7U) {
    std::uint8_t population_admitted = 0;
    if (!reader.take_u8(population_admitted) || population_admitted > 1U)
      return ArtifactError::InvalidPayload;
    state.d4.population_admitted = population_admitted != 0U;
    if (state.d4.population_admitted) {
      const ArtifactError population = read_population_admission_image(
          reader, state.d4.population_admission);
      if (population != ArtifactError::None) return population;
    }
  }
  const std::size_t expected_transit_count = wire_version >= 10U
      ? sim::integration::kD4ResidentTransitCapacityV10
      : sim::integration::kD4ResidentActorCount;
  if (!reader.take_u32(count) || count != expected_transit_count)
    return ArtifactError::LimitExceeded;
  state.d4.active_transit_count = expected_transit_count;
  for (std::size_t slot = 0U; slot < expected_transit_count; ++slot)
    if (!read_transit(reader, state.d4.transit[slot]))
      return ArtifactError::InvalidPayload;
  if (!reader.take_u32(count) || count > sim::combat::kMaximumTrailEvents ||
      !reader.take_u64(state.d4.combat.next_event_id))
    return ArtifactError::LimitExceeded;
  state.d4.combat.event_count = count;
  for (std::size_t index = 0; index < count; ++index) {
    auto& event = state.d4.combat.events[index];
    std::uint8_t kind = 0;
    std::uint8_t damage = 0;
    std::uint8_t basis = 0;
    std::uint8_t defeated = 0;
    std::uint32_t scalar = 0;
    if (!reader.take_u64(event.event_id) ||
        !reader.take_u64(event.causation_id) ||
        !reader.take_u64(event.predecessor_event_id) ||
        !reader.take_u8(kind) || !read_actor_id(reader, event.source) ||
        !read_actor_id(reader, event.target) || !reader.take_u8(damage) ||
        !reader.take_u8(basis) || !reader.take_u32(scalar))
      return ArtifactError::InvalidPayload;
    event.kind = static_cast<sim::combat::TrailEventKind>(kind);
    event.damage_type = static_cast<sim::combat::DamageType>(damage);
    event.time_basis = static_cast<sim::combat::CombatTimeBasis>(basis);
    event.vitality_effect.milli_units = std::bit_cast<std::int32_t>(scalar);
    if (!reader.take_u32(scalar)) return ArtifactError::InvalidPayload;
    event.stability_effect.milli_units = std::bit_cast<std::int32_t>(scalar);
    if (!reader.take_u32(scalar)) return ArtifactError::InvalidPayload;
    event.bleeding_intensity.milli_units = std::bit_cast<std::int32_t>(scalar);
    if (!reader.take_u32(event.remaining_ticks) || !reader.take_u8(defeated) ||
        defeated > 1U)
      return ArtifactError::InvalidPayload;
    event.target_defeated = defeated != 0U;
  }
  if (!reader.take_u64(state.d4.time.universe_ticks) ||
      !reader.take_u64(state.d4.time.proper_subticks) ||
      !reader.take_u32(count) || count > physics::kMaximumCausalEvents)
    return ArtifactError::LimitExceeded;
  state.d4.causal.count = count;
  for (std::size_t index = 0; index < count; ++index) {
    auto& event = state.d4.causal.events[index];
    if (!reader.take_u64(event.id) || !reader.take_u64(event.predecessor_id) ||
        !reader.take_u64(event.node_id) ||
        !reader.take_u64(event.observation_tick))
      return ArtifactError::InvalidPayload;
  }
  if (!reader.take_u64(state.d4.next_combat_causation_id))
    return ArtifactError::InvalidPayload;
  if (wire_version >= 3U) {
    const ArtifactError encounter = read_encounter_image(reader, state.d4.encounter);
    if (encounter != ArtifactError::None) return encounter;
  }
  if (wire_version >= 5U) {
    const ArtifactError completion = read_completion_image(reader, state.d4.completion);
    if (completion != ArtifactError::None) return completion;
  }
  if (wire_version >= 6U) {
    const ArtifactError return_vow =
        read_return_vow_image(reader, state.d4.return_vow);
    if (return_vow != ArtifactError::None) return return_vow;
  }
  const ArtifactError climate = read_climate_image(reader, state.d4.climate);
  if (climate != ArtifactError::None) return climate;
  std::shared_ptr<ResumableClimateSetup> climate_setup;
  if (state.d4.climate.enabled) {
    try {
      climate_setup = std::make_shared<ResumableClimateSetup>();
    } catch (const std::bad_alloc&) {
      return ArtifactError::AllocationFailure;
    }
    const ArtifactError setup = read_resumable_climate_setup(reader, *climate_setup);
    if (setup != ArtifactError::None) return setup;
  }
  if (wire_version == 9U) {
    std::uint8_t admitted = 0;
    if (!reader.take_u8(admitted) || admitted != 1U ||
        !read_mixed_resident_state(reader, state.d4.mixed_resident) ||
        !read_mixed_resident_receipt(reader, state.d4.mixed_receipt) ||
        !reader.take_u64(state.d4.mixed_bootstrap_identity) ||
        !reader.take_u64(state.d4.mixed_bootstrap_receipt_digest))
      return ArtifactError::InvalidPayload;
    state.d4.mixed_resident_admitted = true;
  } else if (wire_version == 10U) {
    std::uint8_t admitted = 0U;
    if (!reader.take_u8(admitted) || admitted != 1U ||
        !read_d4_resident_binding_v2(reader, state.d4.mixed_binding) ||
        !read_d4_resident_binding_receipt_v2(
            reader, state.d4.mixed_binding_receipt) ||
        !reader.take_u64(state.d4.mixed_bootstrap_identity) ||
        !reader.take_u64(state.d4.mixed_bootstrap_receipt_digest))
      return ArtifactError::InvalidPayload;
    state.d4.mixed_single_authority_admitted = true;
  }
  if (!reader.take_u64(state.canonical_hash) ||
      !reader.take_u64(state.state_digest) || !reader.done())
    return ArtifactError::InvalidPayload;
  // The first v2-v4 base chunks retained the then-current v7 resident image
  // in their leading state-version field. v5/v6 used their wire values for
  // the narrow migrations, and v7 was its own resident image. Verify those
  // exact historical values before normalizing any missing v8 fields.
  if (state.version != sim::checkpoint::kCanonicalBaseStateVersion &&
      state.version != sim::checkpoint::kCanonicalBaseStateMixedSevenVersion &&
      state.version != sim::checkpoint::kCanonicalBaseStateSingleAuthorityVersion &&
      state.version != sim::checkpoint::kCanonicalBaseStateLegacyPairVersion &&
      !((wire_version >= 2U && wire_version <= 4U && state.version == 7U) ||
        ((wire_version == 5U || wire_version == 6U || wire_version == 7U) &&
         state.version == wire_version)))
    return ArtifactError::UnsupportedVersion;
  // Historical v2/v3 bytes did not carry the setup image. They are only
  // interpretable as the explicitly supported no-content baseline. A v4+
  // state must carry equal, valid setup pins whenever content is enabled.
  if ((wire_version < 4U && !content_setup_empty(state.configuration.content_setup)) ||
      !content_setup_is_admissible(state))
    return ArtifactError::InvalidPayload;
  // Pre-v5 artifacts cannot have carried completion.  Their missing image is
  // migratable only if it is the canonical incomplete image; completed saves
  // must never be downgraded or inferred from encounter fields.
  if (wire_version < 5U && state.d4.completion !=
                              sim::checkpoint::D4CompletionImage{})
    return ArtifactError::InvalidPayload;
  if (state.state_digest != sim::checkpoint::compute_base_state_digest(state)) {
    return ArtifactError::InvalidPayload;
  }
  // A v5 image had no Return Vow field. Only the explicitly content-free
  // canonical baseline can migrate to the empty evidence image; content-bound
  // artifacts fail closed instead of fabricating completion eligibility.
  if (wire_version == 5U) {
    if (!content_setup_empty(state.configuration.content_setup) ||
        !content_setup_empty(state.environment.content_setup)) {
      return ArtifactError::UnsupportedVersion;
    }
  }
  // Verify every historical digest in its original domain before assigning
  // defaults for absent schema fields. A decoded legacy image never becomes
  // live until it has been normalized to the resident v8 representation.
  if (wire_version < 8U) {
    state.version = sim::checkpoint::kCanonicalBaseStateLegacyPairVersion;
    state.configuration.resident_profile = sim::D4ResidentProfile::LegacyPair;
    for (std::size_t lane = kLegacySaveMetadataIssuerCount;
         lane < state.issuer_sequences.size(); ++lane)
      state.issuer_sequences[lane] = 0U;
    if (wire_version < 6U) state.d4.return_vow = {};
    if (wire_version < 7U) {
      state.d4.population_admitted = false;
      state.d4.population_admission = {};
    }
    state.state_digest = sim::checkpoint::compute_base_state_digest(state);
  }
  if ((wire_version == 8U && (state.version != sim::checkpoint::kCanonicalBaseStateLegacyPairVersion ||
      state.configuration.resident_profile != sim::D4ResidentProfile::LegacyPair)) ||
      (wire_version == 9U && (state.version != sim::checkpoint::kCanonicalBaseStateMixedSevenVersion ||
      state.configuration.resident_profile != sim::D4ResidentProfile::MixedSeven ||
      !state.d4.mixed_resident_admitted)) ||
      (wire_version == 10U &&
       (state.version != sim::checkpoint::kCanonicalBaseStateSingleAuthorityVersion ||
        state.configuration.resident_profile != sim::D4ResidentProfile::MixedSeven ||
        !state.d4.mixed_single_authority_admitted)))
    return ArtifactError::InvalidPayload;
  decoded.base_state = state;
  decoded.climate_setup = std::move(climate_setup);
  return ArtifactError::None;
}

using VerifiedChunkConsumer = ArtifactError (*)(void*, const ChunkView&) noexcept;

[[nodiscard]] ArtifactError verify_artifact(std::span<const std::byte> encoded, ArtifactKind expected,
                                            ArtifactStreamInfo& info) noexcept {
  ArtifactStreamParser parser;
  const ArtifactError consumed = parser.consume(encoded);
  if (consumed != ArtifactError::None) return consumed;
  const ArtifactError finished = parser.finish();
  if (finished != ArtifactError::None) return finished;
  info = parser.info();
  return info.kind == expected ? ArtifactError::None : ArtifactError::InvalidKind;
}

[[nodiscard]] ArtifactError walk_verified(std::span<const std::byte> encoded, const ArtifactStreamInfo& info,
                                          VerifiedChunkConsumer consumer, void* context) noexcept {
  std::size_t offset = info.header_bytes;
  std::size_t end = 0;
  if (!checked_add(offset, info.payload_bytes, end) || end != encoded.size()) return ArtifactError::MalformedChunk;
  while (offset < end) {
    std::size_t header_end = 0;
    if (!checked_add(offset, 12U, header_end) || header_end > end) return ArtifactError::MalformedChunk;
    const std::uint32_t raw_type = read_u32(encoded.data() + offset);
    const std::uint16_t flags = read_u16(encoded.data() + offset + 4U);
    const std::uint16_t version = read_u16(encoded.data() + offset + 6U);
    const std::uint32_t length = read_u32(encoded.data() + offset + 8U);
    std::size_t payload_end = 0;
    if (!checked_add(header_end, length, payload_end) || payload_end > end) return ArtifactError::MalformedChunk;
    if (known_chunk(raw_type)) {
      const ChunkType type = static_cast<ChunkType>(raw_type);
      if (!chunk_allowed(info.kind, type)) return ArtifactError::ChunkNotAllowed;
      if (!supported_chunk_version(type, version)) return ArtifactError::UnsupportedVersion;
      if (type == ChunkType::SaveBaseState && flags != kChunkFlagCritical)
        return ArtifactError::InvalidPayload;
      const ArtifactError result = consumer(context, ChunkView{.type = type, .version = version,
                                                                .payload = encoded.subspan(header_end, length)});
      if (result != ArtifactError::None) return result;
    } else if ((flags & kChunkFlagCritical) != 0U) {
      return ArtifactError::UnknownCriticalChunk;
    }
    offset = payload_end;
  }
  return ArtifactError::None;
}

struct ObservedSnapshotDecoder final {
  ObservedSnapshot result{};
  bool seen = false;
  ArtifactError consume(const ChunkView& chunk) noexcept {
    if (chunk.type != ChunkType::CoreSnapshot || seen)
      return ArtifactError::InvalidPayload;
    const std::size_t config_bytes = chunk.version == 1U
                                         ? kConfigurationBytes
                                         : profile_metadata::kProfileMetadataEncodedBytesV3;
    if ((chunk.version == 1U &&
         (chunk.payload.size() != kSnapshotBytes ||
          !read_config(chunk.payload.first(config_bytes), result.configuration))) ||
        (chunk.version == 3U &&
         (chunk.payload.size() != kProfileSnapshotBytes ||
          !read_profile_metadata_v3(chunk.payload.first(config_bytes),
                                    result.configuration))))
      return ArtifactError::InvalidPayload;
    result.observed_state.tick = read_u64(chunk.payload.data() + config_bytes);
    result.observed_state.actor0_axis0 = static_cast<std::int64_t>(
        read_u64(chunk.payload.data() + config_bytes + 8U));
    result.observed_state.canonical_hash =
        read_u64(chunk.payload.data() + config_bytes + 16U);
    seen = true;
    return ArtifactError::None;
  }
};

ArtifactError consume_observed_snapshot(void* context, const ChunkView& chunk) noexcept {
  return static_cast<ObservedSnapshotDecoder*>(context)->consume(chunk);
}

struct ReplayDecoder final {
  Replay result{};
  RetainedBudget budget{};
  bool metadata_seen = false;
  bool mixed_bootstrap_seen = false;
  bool checkpoints_started = false;
  bool d5_cutover_seen = false;
  bool d5_segment_seen = false;
  bool d5_final_seen = false;
  ArtifactError consume(const ChunkView& chunk) noexcept {
    try {
      if (chunk.type == ChunkType::ReplayMetadata) {
        if (metadata_seen || !result.ticks.empty() || !result.checkpoints.empty())
          return ArtifactError::SemanticOrder;
        if (!read_replay_config(chunk.payload, chunk.version,
                                result.configuration))
          return ArtifactError::InvalidPayload;
        metadata_seen = true;
        return ArtifactError::None;
      }
      if (chunk.type == ChunkType::ReplayTick) {
        if (!metadata_seen || checkpoints_started || d5_cutover_seen || d5_segment_seen || d5_final_seen ||
            (result.configuration.resident_profile == sim::D4ResidentProfile::MixedSeven &&
             !mixed_bootstrap_seen))
          return ArtifactError::SemanticOrder;
        if (result.ticks.size() == kMaximumReplayTicks) return ArtifactError::LimitExceeded;
        ReplayTick tick;
        const ArtifactError decoded = decode_tick(chunk.payload, tick, budget);
        if (decoded != ArtifactError::None) return decoded;
        if (tick.tick != static_cast<std::uint64_t>(result.ticks.size()) + 1U) return ArtifactError::SemanticOrder;
        result.ticks.push_back(std::move(tick));
        return ArtifactError::None;
      }
      if (chunk.type == ChunkType::ReplayMixedSevenBootstrap) {
        if (!metadata_seen || mixed_bootstrap_seen || !result.ticks.empty() ||
            !result.checkpoints.empty() || d5_cutover_seen || d5_segment_seen || d5_final_seen ||
            result.configuration.resident_profile != sim::D4ResidentProfile::MixedSeven)
          return ArtifactError::SemanticOrder;
        ReplayMixedSevenBootstrapV1 bootstrap{};
        const ArtifactError decoded = decode_mixed_seven_bootstrap(
            chunk.payload, chunk.version, bootstrap);
        if (decoded != ArtifactError::None) return decoded;
        result.mixed_seven_bootstrap = bootstrap;
        mixed_bootstrap_seen = true;
        return ArtifactError::None;
      }
      if (chunk.type == ChunkType::HashCheckpoint) {
        if (!metadata_seen || d5_cutover_seen || d5_segment_seen || d5_final_seen || chunk.payload.size() != 16U || result.checkpoints.size() == kMaximumReplayTicks ||
            result.checkpoints.size() == result.ticks.size()) return ArtifactError::LimitExceeded;
        checkpoints_started = true;
        const std::uint64_t tick = read_u64(chunk.payload.data());
        if (tick != static_cast<std::uint64_t>(result.checkpoints.size()) + 1U ||
            tick > result.ticks.size()) return ArtifactError::SemanticOrder;
        result.checkpoints.push_back(HashCheckpoint{.tick = tick, .canonical_hash = read_u64(chunk.payload.data() + 8U)});
        return ArtifactError::None;
      }
      if (chunk.type == ChunkType::ReplayD5Cutover) {
        if (!metadata_seen || d5_cutover_seen || d5_segment_seen || d5_final_seen ||
            result.checkpoints.size() != result.ticks.size()) {
          return ArtifactError::SemanticOrder;
        }
        sim::progression::D5ReplayCutoverImage cutover{};
        const ArtifactError decoded = decode_d5_replay_cutover(chunk.payload, cutover);
        if (decoded != ArtifactError::None) return decoded;
        if (chunk.version != cutover.campaign.version) return ArtifactError::SemanticOrder;
        result.d5_cutover = cutover;
        d5_cutover_seen = true;
        return ArtifactError::None;
      }
      if (chunk.type == ChunkType::ReplayD5SegmentAnchor) {
        if (!metadata_seen || d5_cutover_seen || d5_segment_seen || d5_final_seen ||
            !result.ticks.empty() || !result.checkpoints.empty() ||
            mixed_bootstrap_seen) {
          return ArtifactError::SemanticOrder;
        }
        ReplayD5SegmentAnchor anchor{};
        const ArtifactError decoded =
            decode_d5_replay_segment_anchor(chunk.payload, anchor);
        if (decoded != ArtifactError::None) return decoded;
        if (chunk.version != anchor.campaign.version) return ArtifactError::SemanticOrder;
        if (anchor.campaign.d4_anchor.configuration !=
            sim::checkpoint::ConfigurationImage{
                .session_id = result.configuration.session_id,
                .master_seed = result.configuration.master_seed,
                .ruleset_generation = result.configuration.ruleset_generation,
                .content_compatibility_generation = result.configuration.content_compatibility_generation,
                .tick_pipeline_version = result.configuration.tick_pipeline_version,
                .resident_profile = result.configuration.resident_profile,
                .content_setup = result.configuration.content_setup}) {
          return ArtifactError::SemanticOrder;
        }
        result.d5_segment_anchor = std::move(anchor);
        d5_segment_seen = true;
        return ArtifactError::None;
      }
      if (chunk.type == ChunkType::ReplayD5Intent) {
        if ((!d5_cutover_seen && !d5_segment_seen) || d5_final_seen ||
            result.d5_intents.size() == kMaximumReplayTicks - result.ticks.size() ||
            !budget.reserve(sizeof(ReplayD5Intent))) {
          return ArtifactError::LimitExceeded;
        }
        ReplayD5Intent intent{};
        const ArtifactError decoded = decode_d5_replay_intent(chunk.payload, intent);
        if (decoded != ArtifactError::None) return decoded;
        if (intent.sequence != result.d5_intents.size() + 1U)
          return ArtifactError::SemanticOrder;
        result.d5_intents.push_back(intent);
        return ArtifactError::None;
      }
      if (chunk.type == ChunkType::ReplayD5FinalCheckpoint) {
        if ((!d5_cutover_seen && !d5_segment_seen) || d5_final_seen || chunk.payload.size() != 16U)
          return ArtifactError::SemanticOrder;
        const ReplayD5FinalCheckpoint checkpoint{
            .intent_count = read_u64(chunk.payload.data()),
            .canonical_hash = read_u64(chunk.payload.data() + 8U)};
        if (checkpoint.intent_count != result.d5_intents.size() ||
            checkpoint.canonical_hash == 0U)
          return ArtifactError::SemanticOrder;
        result.d5_final_checkpoint = checkpoint;
        d5_final_seen = true;
        return ArtifactError::None;
      }
      return ArtifactError::ChunkNotAllowed;
    } catch (const std::bad_alloc&) {
      return ArtifactError::AllocationFailure;
    } catch (const std::length_error&) {
      return ArtifactError::LimitExceeded;
    }
  }
};

ArtifactError consume_replay(void* context, const ChunkView& chunk) noexcept {
  return static_cast<ReplayDecoder*>(context)->consume(chunk);
}

struct CrashDecoder final {
  CrashJournal result{};
  RetainedBudget budget{};
  bool metadata_seen = false;
  ArtifactError consume(const ChunkView& chunk) noexcept {
    try {
      if (chunk.type == ChunkType::CrashMetadata) {
        if (metadata_seen) return ArtifactError::SemanticOrder;
        const std::size_t config_bytes =
            chunk.version == 1U
                ? kConfigurationBytes
                : profile_metadata::kProfileMetadataEncodedBytesV3;
        if ((chunk.version == 1U &&
             (chunk.payload.size() != kCrashMetadataBytes ||
              !read_config(chunk.payload.first(config_bytes),
                           result.configuration))) ||
            (chunk.version == 3U &&
             (chunk.payload.size() != kProfileCrashMetadataBytes ||
              !read_profile_metadata_v3(chunk.payload.first(config_bytes),
                                        result.configuration))))
          return ArtifactError::InvalidPayload;
        result.last_committed_tick =
            read_u64(chunk.payload.data() + config_bytes);
        result.last_canonical_hash =
            read_u64(chunk.payload.data() + config_bytes + 8U);
        metadata_seen = true;
        return ArtifactError::None;
      }
      if (chunk.type != ChunkType::ReplayTick || !metadata_seen ||
          result.unflushed_ticks.size() == kMaximumReplayTicks) {
        return ArtifactError::LimitExceeded;
      }
      ReplayTick tick;
      const ArtifactError decoded = decode_tick(chunk.payload, tick, budget);
      if (decoded != ArtifactError::None) return decoded;
      result.unflushed_ticks.push_back(std::move(tick));
      return ArtifactError::None;
    } catch (const std::bad_alloc&) {
      return ArtifactError::AllocationFailure;
    } catch (const std::length_error&) {
      return ArtifactError::LimitExceeded;
    }
  }
};

ArtifactError consume_crash(void* context, const ChunkView& chunk) noexcept {
  return static_cast<CrashDecoder*>(context)->consume(chunk);
}

struct DiagnosticDecoder final {
  DiagnosticRecord result{};
  RetainedBudget budget{};
  bool seen = false;
  ArtifactError consume(const ChunkView& chunk) noexcept {
    try {
      if (chunk.type != ChunkType::DiagnosticText || seen || chunk.payload.size() < 16U ||
          chunk.payload.size() - 16U > kMaximumDiagnosticTextBytes ||
          !budget.reserve(chunk.payload.size() - 16U)) return ArtifactError::InvalidPayload;
      result.session_id = read_u64(chunk.payload.data());
      result.tick = read_u64(chunk.payload.data() + 8U);
      result.text.assign(reinterpret_cast<const char*>(chunk.payload.data() + 16U), chunk.payload.size() - 16U);
      seen = true;
      return ArtifactError::None;
    } catch (const std::bad_alloc&) {
      return ArtifactError::AllocationFailure;
    } catch (const std::length_error&) {
      return ArtifactError::LimitExceeded;
    }
  }
};

ArtifactError consume_diagnostic(void* context, const ChunkView& chunk) noexcept {
  return static_cast<DiagnosticDecoder*>(context)->consume(chunk);
}

struct ResumableSaveDecoder final {
  ResumableSave result{};
  sim::progression::CampaignStateImage campaign{};
  sim::SimulationCheckpoint legacy{};
  RetainedBudget budget{};
  enum class Mode : std::uint8_t {
    None, LegacyV1, BaseStateV2, BaseStateV3, BaseStateV4, BaseStateV5,
    BaseStateV6, BaseStateV7, BaseStateV8, BaseStateV9, BaseStateV10
  } mode = Mode::None;
  bool metadata_seen = false;
  bool campaign_seen = false;

  ArtifactError consume(const ChunkView& chunk) noexcept {
    try {
      if (chunk.type == ChunkType::SaveBaseState) {
        if (mode != Mode::None ||
            (chunk.version != 2U && chunk.version != 3U && chunk.version != 4U &&
             chunk.version != 5U && chunk.version != 6U && chunk.version != 7U &&
             chunk.version != 8U && chunk.version != 9U && chunk.version != 10U))
          return ArtifactError::SemanticOrder;
        const ArtifactError decoded =
            decode_base_state_content(chunk.payload, chunk.version, result);
        if (decoded != ArtifactError::None) return decoded;
        mode = chunk.version == 2U ? Mode::BaseStateV2
             : chunk.version == 3U ? Mode::BaseStateV3
                                  : chunk.version == 4U ? Mode::BaseStateV4
                                  : chunk.version == 5U ? Mode::BaseStateV5
                                  : chunk.version == 6U ? Mode::BaseStateV6
                                  : chunk.version == 7U ? Mode::BaseStateV7
                                  : chunk.version == 8U ? Mode::BaseStateV8
                                  : chunk.version == 9U ? Mode::BaseStateV9
                                                        : Mode::BaseStateV10;
        return ArtifactError::None;
      }
      if (chunk.type == ChunkType::SaveCampaignState) {
        if ((mode != Mode::BaseStateV5 && mode != Mode::BaseStateV6 &&
             mode != Mode::BaseStateV7 && mode != Mode::BaseStateV8 &&
             mode != Mode::BaseStateV9 && mode != Mode::BaseStateV10) ||
            campaign_seen ||
            (chunk.version != 1U && chunk.version != 2U &&
             chunk.version != 3U && chunk.version != 4U))
          return ArtifactError::SemanticOrder;
        const ArtifactError decoded = read_campaign_state_delta(chunk.payload, campaign);
        if (decoded != ArtifactError::None || chunk.version != campaign.version)
          return ArtifactError::SemanticOrder;
        campaign_seen = true;
        return ArtifactError::None;
      }
      if (chunk.type == ChunkType::SaveMetadata) {
        if (mode != Mode::None || metadata_seen ||
            !legacy.admitted_ticks.empty() ||
            !read_save_metadata(chunk.payload, legacy))
          return ArtifactError::SemanticOrder;
        legacy.admitted_ticks.reserve(
            static_cast<std::size_t>(legacy.canonical.tick));
        metadata_seen = true;
        mode = Mode::LegacyV1;
        return ArtifactError::None;
      }
      if (chunk.type != ChunkType::SaveTranscriptTick ||
          mode != Mode::LegacyV1 || !metadata_seen ||
          legacy.admitted_ticks.size() == legacy.canonical.tick)
        return ArtifactError::SemanticOrder;
      sim::CheckpointTick tick;
      const ArtifactError decoded = decode_checkpoint_tick(chunk.payload, tick, budget);
      if (decoded != ArtifactError::None) return decoded;
      if (tick.tick != legacy.admitted_ticks.size() + 1U)
        return ArtifactError::SemanticOrder;
      legacy.admitted_ticks.push_back(tick);
      return ArtifactError::None;
    } catch (const std::bad_alloc&) {
      return ArtifactError::AllocationFailure;
    } catch (const std::length_error&) {
      return ArtifactError::LimitExceeded;
    }
  }
};

ArtifactError consume_resumable_save(void* context, const ChunkView& chunk) noexcept {
  return static_cast<ResumableSaveDecoder*>(context)->consume(chunk);
}

}  // namespace

ArtifactError ArtifactStreamParser::parse_prefix() noexcept {
  const ArtifactKind kind = static_cast<ArtifactKind>(read_u16(header_.data() + 6U));
  if (!valid_kind(kind)) return ArtifactError::InvalidKind;
  const auto magic = magic_for(kind);
  for (std::size_t index = 0; index < magic.size(); ++index) if (header_[index] != magic[index]) return ArtifactError::WrongMagic;
  if (read_u16(header_.data() + 4U) != kArtifactFormatVersion) return ArtifactError::UnsupportedVersion;
  if (read_u32(header_.data() + 8U) != kLittleEndianMarker) return ArtifactError::IncompatibleEndian;
  header_bytes_ = read_u16(header_.data() + 12U);
  if (header_bytes_ < kArtifactHeaderBytes || header_bytes_ > kMaximumArtifactHeaderBytes) return ArtifactError::UnsupportedVersion;
  const std::uint32_t payload_bytes = read_u32(header_.data() + 24U);
  if (payload_bytes > kMaximumArtifactPayloadBytes) return ArtifactError::Oversize;
  info_.kind = kind;
  info_.format_version = kArtifactFormatVersion;
  info_.header_bytes = static_cast<std::uint16_t>(header_bytes_);
  info_.canonical_encoding_version = read_u32(header_.data() + 16U);
  info_.tick_rate_hz = read_u32(header_.data() + 20U);
  info_.payload_bytes = payload_bytes;
  expected_checksum_ = read_u64(header_.data() + 28U);
  prefix_complete_ = true;
  return ArtifactError::None;
}

ArtifactError ArtifactStreamParser::parse_complete_header() noexcept {
  if (info_.canonical_encoding_version != sim::kCanonicalHashEncodingVersion ||
      info_.tick_rate_hz != sim::kTickRateHz) return ArtifactError::UnsupportedVersion;
  info_.identity = read_identity(header_.data() + kEnvelopePrefixBytes);
  payload_remaining_ = info_.payload_bytes;
  checksum_ = kFnvOffsetBasis;
  header_complete_ = true;
  return ArtifactError::None;
}

ArtifactError ArtifactStreamParser::begin_chunk() noexcept {
  if (++chunk_count_ > kMaximumChunksPerArtifact) return ArtifactError::LimitExceeded;
  const std::uint32_t length = read_u32(chunk_header_.data() + 8U);
  if (length > kMaximumChunkPayloadBytes || length > payload_remaining_) return ArtifactError::Oversize;
  // Type, flags, and version are semantic. Defer them to walk_verified so an
  // aggregate checksum mismatch always wins before any payload interpretation.
  chunk_payload_remaining_ = length;
  return ArtifactError::None;
}

ArtifactError ArtifactStreamParser::consume(std::span<const std::byte> input) noexcept {
  if (error_ != ArtifactError::None) return error_;
  for (const std::byte value : input) {
    if (!header_complete_) {
      if (header_size_ == header_.size()) return error_ = ArtifactError::Oversize;
      header_[header_size_++] = value;
      if (!prefix_complete_ && header_size_ == kEnvelopePrefixBytes) {
        error_ = parse_prefix();
        if (error_ != ArtifactError::None) return error_;
      }
      if (prefix_complete_ && header_size_ == header_bytes_) {
        error_ = parse_complete_header();
        if (error_ != ArtifactError::None) return error_;
      }
      continue;
    }
    if (payload_remaining_ == 0U) return error_ = ArtifactError::MalformedChunk;
    checksum_byte(checksum_, value);
    --payload_remaining_;
    if (chunk_header_size_ < chunk_header_.size()) {
      chunk_header_[chunk_header_size_++] = value;
      if (chunk_header_size_ == chunk_header_.size()) {
        error_ = begin_chunk();
        if (error_ != ArtifactError::None) return error_;
        if (chunk_payload_remaining_ == 0U) chunk_header_size_ = 0U;
      }
    } else {
      --chunk_payload_remaining_;
      if (chunk_payload_remaining_ == 0U) chunk_header_size_ = 0U;
    }
  }
  return ArtifactError::None;
}

ArtifactError ArtifactStreamParser::finish() noexcept {
  if (error_ != ArtifactError::None) return error_;
  if (!header_complete_ || payload_remaining_ != 0U || chunk_header_size_ != 0U || chunk_payload_remaining_ != 0U) {
    return error_ = ArtifactError::Truncated;
  }
  return checksum_ == expected_checksum_ ? ArtifactError::None : (error_ = ArtifactError::ChecksumMismatch);
}

ArtifactError encode_observed_snapshot(const ObservedSnapshot& source, std::vector<std::byte>& encoded) {
  try {
    if (!sim::valid_d4_resident_profile(
            source.configuration.resident_profile))
      return ArtifactError::InvalidPayload;
    const bool profile_v3 = source.configuration.resident_profile ==
                            sim::D4ResidentProfile::MixedSeven;
    std::vector<std::byte> snapshot;
    snapshot.reserve(profile_v3 ? kProfileSnapshotBytes : kSnapshotBytes);
    if (profile_v3) {
      if (!append_profile_metadata_v3(snapshot, source.configuration))
        return ArtifactError::InvalidPayload;
    } else {
      // LegacyPair deliberately retains the exact historical v1 bytes.
      append_config(snapshot, source.configuration);
    }
    append_u64(snapshot, source.observed_state.tick);
    append_u64(snapshot, static_cast<std::uint64_t>(source.observed_state.actor0_axis0));
    append_u64(snapshot, source.observed_state.canonical_hash);
    std::vector<std::byte> payload;
    const ArtifactError appended = append_chunk(
        payload, ChunkType::CoreSnapshot, snapshot, profile_v3 ? 3U : 1U);
    return appended == ArtifactError::None ? finish_envelope(ArtifactKind::ObservedSnapshot, source.identity,
        &source.configuration, payload, encoded) : appended;
  } catch (const std::bad_alloc&) { return ArtifactError::AllocationFailure;
  } catch (const std::length_error&) { return ArtifactError::AllocationFailure; }
}

ArtifactError decode_observed_snapshot(std::span<const std::byte> encoded, ObservedSnapshot& decoded) noexcept {
  try {
    ArtifactStreamInfo info;
    const ArtifactError verified = verify_artifact(encoded, ArtifactKind::ObservedSnapshot, info);
    if (verified != ArtifactError::None) return verified;
    ObservedSnapshotDecoder decoder;
    const ArtifactError walked = walk_verified(encoded, info, consume_observed_snapshot, &decoder);
    if (walked != ArtifactError::None) return walked;
    if (!decoder.seen || !identity_matches_config(info.identity, decoder.result.configuration)) return ArtifactError::MissingRequiredChunk;
    decoder.result.identity = info.identity;
    decoded = decoder.result;
    return ArtifactError::None;
  } catch (const std::bad_alloc&) { return ArtifactError::AllocationFailure;
  } catch (const std::length_error&) { return ArtifactError::LimitExceeded; }
}

ArtifactError encode_replay(const Replay& source, std::vector<std::byte>& encoded) {
  try {
    // Replay metadata v1 has no pointer-free climate setup material. Refuse a
    // climate-enabled source rather than silently replaying under a different
    // environment; resumable saves carry the required setup explicitly.
    if (source.configuration.climate_setup.manifest != nullptr ||
        !sim::valid_d4_resident_profile(
            source.configuration.resident_profile))
      return ArtifactError::InvalidPayload;
    if (source.ticks.size() > kMaximumReplayTicks ||
        source.checkpoints.size() != source.ticks.size() ||
        source.d5_intents.size() > kMaximumReplayTicks - source.ticks.size() ||
        (source.d5_segment_anchor.has_value() &&
         (!source.ticks.empty() || !source.checkpoints.empty() ||
          source.mixed_seven_bootstrap.has_value())) ||
        (source.d5_cutover.has_value() && source.d5_segment_anchor.has_value()) ||
        ((source.d5_cutover.has_value() || source.d5_segment_anchor.has_value()) !=
         source.d5_final_checkpoint.has_value()) ||
        (!source.d5_cutover.has_value() && !source.d5_segment_anchor.has_value() &&
         !source.d5_intents.empty())) {
      return ArtifactError::LimitExceeded;
    }
    const bool mixed_profile = source.configuration.resident_profile ==
                               sim::D4ResidentProfile::MixedSeven;
    // A continuation segment carries its complete validated D4 anchor inside
    // its versioned root. Requiring an unrelated startup bootstrap would make
    // an imported MixedSeven D5 campaign impossible to replay cold.
    if ((mixed_profile && !source.mixed_seven_bootstrap.has_value() &&
         !source.d5_segment_anchor.has_value()) ||
        (!mixed_profile && source.mixed_seven_bootstrap.has_value()) ||
        (source.d5_segment_anchor.has_value() &&
         source.mixed_seven_bootstrap.has_value()))
      return ArtifactError::InvalidPayload;
    std::vector<std::byte> payload;
    std::vector<std::byte> metadata;
    const bool profile_v3 = source.configuration.resident_profile ==
                            sim::D4ResidentProfile::MixedSeven;
    const bool content_enabled = !content_setup_empty(source.configuration.content_setup);
    std::uint16_t metadata_version = 1U;
    if (profile_v3) {
      if (!append_profile_metadata_v3(metadata, source.configuration))
        return ArtifactError::InvalidPayload;
      // V3 is one exact layout. Empty content setup is encoded explicitly,
      // avoiding a second size interpretation for the same chunk version.
      append_content_setup(metadata, source.configuration.content_setup);
      metadata_version = 3U;
    } else {
      // LegacyPair deliberately retains byte-identical v1/v2 selection.
      append_config(metadata, source.configuration);
      if (content_enabled)
        append_content_setup(metadata, source.configuration.content_setup);
      metadata_version = content_enabled ? 2U : 1U;
    }
    ArtifactError result = append_chunk(payload, ChunkType::ReplayMetadata,
                                        metadata, metadata_version);
    if (result == ArtifactError::None && source.mixed_seven_bootstrap.has_value()) {
      std::vector<std::byte> bootstrap;
      result = encode_mixed_seven_bootstrap(*source.mixed_seven_bootstrap,
                                            bootstrap);
      if (result == ArtifactError::None)
        result = append_chunk(payload, ChunkType::ReplayMixedSevenBootstrap,
                              bootstrap,
                              kReplayMixedSevenBootstrapWireVersionV2);
    }
    for (std::size_t index = 0; result == ArtifactError::None && index < source.ticks.size(); ++index) {
      if (source.ticks[index].tick != static_cast<std::uint64_t>(index) + 1U) return ArtifactError::SemanticOrder;
      std::vector<std::byte> tick;
      result = encode_tick(source.ticks[index], tick);
      if (result == ArtifactError::None) result = append_chunk(payload, ChunkType::ReplayTick, tick);
    }
    for (std::size_t index = 0; result == ArtifactError::None && index < source.checkpoints.size(); ++index) {
      const HashCheckpoint& checkpoint = source.checkpoints[index];
      if (checkpoint.tick != static_cast<std::uint64_t>(index) + 1U) return ArtifactError::SemanticOrder;
      std::vector<std::byte> encoded_checkpoint;
      append_u64(encoded_checkpoint, checkpoint.tick);
      append_u64(encoded_checkpoint, checkpoint.canonical_hash);
      result = append_chunk(payload, ChunkType::HashCheckpoint, encoded_checkpoint);
    }
    if (result == ArtifactError::None && source.d5_cutover.has_value()) {
      std::vector<std::byte> cutover;
      result = encode_d5_replay_cutover(*source.d5_cutover, cutover);
      if (result == ArtifactError::None)
        result = append_chunk(payload, ChunkType::ReplayD5Cutover, cutover,
                              static_cast<std::uint16_t>(source.d5_cutover->campaign.version));
    }
    if (result == ArtifactError::None && source.d5_segment_anchor.has_value()) {
      std::vector<std::byte> anchor;
      result = encode_d5_replay_segment_anchor(*source.d5_segment_anchor, anchor);
      if (result == ArtifactError::None)
        result = append_chunk(payload, ChunkType::ReplayD5SegmentAnchor, anchor,
                              static_cast<std::uint16_t>(source.d5_segment_anchor->campaign.version));
    }
    for (std::size_t index = 0; result == ArtifactError::None &&
                               index < source.d5_intents.size(); ++index) {
      if (source.d5_intents[index].sequence != index + 1U)
        return ArtifactError::SemanticOrder;
      std::vector<std::byte> d5_intent;
      result = encode_d5_replay_intent(source.d5_intents[index], d5_intent);
      if (result == ArtifactError::None)
        result = append_chunk(payload, ChunkType::ReplayD5Intent, d5_intent);
    }
    if (result == ArtifactError::None && source.d5_final_checkpoint.has_value()) {
      const auto& checkpoint = *source.d5_final_checkpoint;
      if (checkpoint.intent_count != source.d5_intents.size() ||
          checkpoint.canonical_hash == 0U)
        return ArtifactError::SemanticOrder;
      std::vector<std::byte> final_checkpoint;
      append_u64(final_checkpoint, checkpoint.intent_count);
      append_u64(final_checkpoint, checkpoint.canonical_hash);
      result = append_chunk(payload, ChunkType::ReplayD5FinalCheckpoint,
                            final_checkpoint);
    }
    return result == ArtifactError::None ? finish_envelope(ArtifactKind::Replay, source.identity,
        &source.configuration, payload, encoded) : result;
  } catch (const std::bad_alloc&) { return ArtifactError::AllocationFailure;
  } catch (const std::length_error&) { return ArtifactError::AllocationFailure; }
}

ArtifactError decode_replay(std::span<const std::byte> encoded, Replay& decoded) noexcept {
  try {
    ArtifactStreamInfo info;
    const ArtifactError verified = verify_artifact(encoded, ArtifactKind::Replay, info);
    if (verified != ArtifactError::None) return verified;
    ReplayDecoder decoder;
    if (!decoder.budget.reserve(kMaximumReplayTicks * (sizeof(ReplayTick) + sizeof(HashCheckpoint)))) {
      return ArtifactError::LimitExceeded;
    }
    decoder.result.ticks.reserve(kMaximumReplayTicks);
    decoder.result.checkpoints.reserve(kMaximumReplayTicks);
    const ArtifactError walked = walk_verified(encoded, info, consume_replay, &decoder);
    if (walked != ArtifactError::None) return walked;
    if (!decoder.metadata_seen || decoder.result.checkpoints.size() != decoder.result.ticks.size() ||
        (decoder.result.configuration.resident_profile == sim::D4ResidentProfile::MixedSeven &&
         !decoder.result.mixed_seven_bootstrap.has_value() &&
         !decoder.result.d5_segment_anchor.has_value()) ||
        (decoder.result.configuration.resident_profile == sim::D4ResidentProfile::LegacyPair &&
         decoder.result.mixed_seven_bootstrap.has_value()) ||
        (decoder.result.d5_segment_anchor.has_value() &&
         decoder.result.mixed_seven_bootstrap.has_value()) ||
        (decoder.result.d5_cutover.has_value() &&
         decoder.result.d5_segment_anchor.has_value()) ||
        ((decoder.result.d5_cutover.has_value() ||
          decoder.result.d5_segment_anchor.has_value()) !=
         decoder.result.d5_final_checkpoint.has_value()) ||
        (!decoder.result.d5_cutover.has_value() &&
         !decoder.result.d5_segment_anchor.has_value() &&
         !decoder.result.d5_intents.empty()) ||
        !identity_matches_config(info.identity, decoder.result.configuration)) return ArtifactError::MissingRequiredChunk;
    decoder.result.identity = info.identity;
    decoded = std::move(decoder.result);
    return ArtifactError::None;
  } catch (const std::bad_alloc&) { return ArtifactError::AllocationFailure;
  } catch (const std::length_error&) { return ArtifactError::LimitExceeded; }
}

ArtifactError replay_cold(const Replay& replay, sim::ImmutableSnapshot& final_state) noexcept {
  if (replay.ticks.size() > kMaximumReplayTicks ||
      replay.checkpoints.size() != replay.ticks.size() ||
      replay.d5_intents.size() > kMaximumReplayTicks - replay.ticks.size() ||
      (replay.d5_segment_anchor.has_value() &&
       (!replay.ticks.empty() || !replay.checkpoints.empty() ||
        replay.mixed_seven_bootstrap.has_value())) ||
      (replay.d5_cutover.has_value() && replay.d5_segment_anchor.has_value()) ||
      ((replay.d5_cutover.has_value() || replay.d5_segment_anchor.has_value()) !=
       replay.d5_final_checkpoint.has_value()) ||
      (!replay.d5_cutover.has_value() && !replay.d5_segment_anchor.has_value() &&
       !replay.d5_intents.empty())) {
    return ArtifactError::InvalidPayload;
  }
  const bool mixed_profile = replay.configuration.resident_profile ==
                             sim::D4ResidentProfile::MixedSeven;
  if ((mixed_profile && !replay.mixed_seven_bootstrap.has_value() &&
       !replay.d5_segment_anchor.has_value()) ||
      (!mixed_profile && replay.mixed_seven_bootstrap.has_value()) ||
      (replay.d5_segment_anchor.has_value() &&
       replay.mixed_seven_bootstrap.has_value())) return ArtifactError::InvalidPayload;
  // Validate all sequence/cardinality conditions before constructing or advancing the authority.
  for (std::size_t index = 0; index < replay.ticks.size(); ++index) {
    const std::uint64_t expected_tick = static_cast<std::uint64_t>(index) + 1U;
    if (replay.ticks[index].tick != expected_tick || replay.checkpoints[index].tick != expected_tick ||
        replay.ticks[index].commands.size() > sim::kMaximumCommandsPerTick) return ArtifactError::SemanticOrder;
    for (const sim::Command& command : replay.ticks[index].commands) {
      if (command.target_tick != expected_tick) return ArtifactError::InvalidPayload;
    }
  }
  sim::SimulationConfig replay_configuration = replay.configuration;
  std::optional<universe::climate::ClimateManifest> replay_manifest;
  if (replay.d5_segment_anchor.has_value()) {
    const auto& anchor = *replay.d5_segment_anchor;
    const ArtifactError materialized = materialize_save_config(
        anchor.campaign.d4_anchor.configuration, anchor.climate_setup,
        replay_configuration, replay_manifest);
    if (materialized != ArtifactError::None) return materialized;
  }
  std::unique_ptr<sim::Simulation> simulation;
  try {
    simulation = std::make_unique<sim::Simulation>(replay_configuration);
  } catch (const std::bad_alloc&) {
    return ArtifactError::AllocationFailure;
  }
  if (replay.mixed_seven_bootstrap.has_value() &&
      simulation->import_mixed_seven_bootstrap(
          replay.mixed_seven_bootstrap->proposal,
          replay.mixed_seven_bootstrap->receipt) !=
          sim::MixedSevenBootstrapImportStatusV1::Imported)
    return ArtifactError::CheckpointRejected;
  for (std::size_t index = 0; index < replay.ticks.size(); ++index) {
    const sim::TickReceipt receipt =
        simulation->advance_one_tick(replay.ticks[index].commands);
    if (!receipt.committed) return ArtifactError::InvalidPayload;
    if (receipt.canonical_hash != replay.checkpoints[index].canonical_hash) return ArtifactError::ReplayDiverged;
  }
  if (replay.d5_cutover.has_value()) {
    const auto cutover = simulation->apply_d5_replay_cutover(*replay.d5_cutover);
    if (cutover == sim::progression::D5ReplayCutoverStatus::AllocationFailure)
      return ArtifactError::AllocationFailure;
    if (cutover != sim::progression::D5ReplayCutoverStatus::Applied)
      return ArtifactError::CheckpointRejected;
  } else if (replay.d5_segment_anchor.has_value()) {
    const auto& anchor = *replay.d5_segment_anchor;
    if (anchor.version != kReplayD5SegmentAnchorVersion ||
        anchor.root_campaign_hash == 0U ||
        anchor.root_campaign_hash != anchor.campaign.campaign_hash ||
        anchor.campaign.d4_anchor.configuration !=
            sim::checkpoint::ConfigurationImage{
                .session_id = replay.configuration.session_id,
                .master_seed = replay.configuration.master_seed,
                .ruleset_generation = replay.configuration.ruleset_generation,
                .content_compatibility_generation = replay.configuration.content_compatibility_generation,
                .tick_pipeline_version = replay.configuration.tick_pipeline_version,
                .resident_profile = replay.configuration.resident_profile,
                .content_setup = replay.configuration.content_setup}) {
      return ArtifactError::CheckpointRejected;
    }
    const auto imported = simulation->import_campaign_state(anchor.campaign);
    if (imported == sim::progression::CampaignStateImportStatus::AllocationFailure)
      return ArtifactError::AllocationFailure;
    if (imported != sim::progression::CampaignStateImportStatus::Imported ||
        simulation->canonical_hash() != anchor.root_campaign_hash) {
      return ArtifactError::CheckpointRejected;
    }
  }
  for (std::size_t index = 0; index < replay.d5_intents.size(); ++index) {
    const ReplayD5Intent& entry = replay.d5_intents[index];
    if (entry.sequence != index + 1U || entry.canonical_hash == 0U)
      return ArtifactError::SemanticOrder;
    const auto receipt = simulation->submit_d5_intent(entry.intent);
    if (receipt.status != sim::progression::D5IntentStatus::Committed)
      return ArtifactError::InvalidPayload;
    // D5's legacy ImmutableSnapshot cannot be the replay authority. Compare
    // the active campaign hash owned by the Simulation after every intent.
    if (simulation->canonical_hash() != entry.canonical_hash)
      return ArtifactError::ReplayDiverged;
  }
  if (replay.d5_final_checkpoint.has_value() &&
      (replay.d5_final_checkpoint->intent_count != replay.d5_intents.size() ||
       replay.d5_final_checkpoint->canonical_hash != simulation->canonical_hash())) {
    return ArtifactError::ReplayDiverged;
  }
  final_state = simulation->snapshot();
  return ArtifactError::None;
}

ArtifactError encode_crash_journal(const CrashJournal& source, std::vector<std::byte>& encoded) {
  try {
    if (source.unflushed_ticks.size() > kMaximumReplayTicks) return ArtifactError::LimitExceeded;
    if (!sim::valid_d4_resident_profile(
            source.configuration.resident_profile))
      return ArtifactError::InvalidPayload;
    const bool profile_v3 = source.configuration.resident_profile ==
                            sim::D4ResidentProfile::MixedSeven;
    std::vector<std::byte> payload;
    std::vector<std::byte> metadata;
    if (profile_v3) {
      if (!append_profile_metadata_v3(metadata, source.configuration))
        return ArtifactError::InvalidPayload;
    } else {
      // LegacyPair deliberately retains the exact historical v1 bytes.
      append_config(metadata, source.configuration);
    }
    append_u64(metadata, source.last_committed_tick);
    append_u64(metadata, source.last_canonical_hash);
    ArtifactError result = append_chunk(payload, ChunkType::CrashMetadata,
                                        metadata, profile_v3 ? 3U : 1U);
    for (const ReplayTick& tick : source.unflushed_ticks) {
      std::vector<std::byte> encoded_tick;
      result = encode_tick(tick, encoded_tick);
      if (result == ArtifactError::None) result = append_chunk(payload, ChunkType::ReplayTick, encoded_tick);
    }
    return result == ArtifactError::None ? finish_envelope(ArtifactKind::CrashJournal, source.identity,
        &source.configuration, payload, encoded) : result;
  } catch (const std::bad_alloc&) { return ArtifactError::AllocationFailure;
  } catch (const std::length_error&) { return ArtifactError::AllocationFailure; }
}

ArtifactError decode_crash_journal(std::span<const std::byte> encoded, CrashJournal& decoded) noexcept {
  try {
    ArtifactStreamInfo info;
    const ArtifactError verified = verify_artifact(encoded, ArtifactKind::CrashJournal, info);
    if (verified != ArtifactError::None) return verified;
    CrashDecoder decoder;
    if (!decoder.budget.reserve(kMaximumReplayTicks * sizeof(ReplayTick))) return ArtifactError::LimitExceeded;
    decoder.result.unflushed_ticks.reserve(kMaximumReplayTicks);
    const ArtifactError walked = walk_verified(encoded, info, consume_crash, &decoder);
    if (walked != ArtifactError::None) return walked;
    if (!decoder.metadata_seen || !identity_matches_config(info.identity, decoder.result.configuration)) return ArtifactError::MissingRequiredChunk;
    decoder.result.identity = info.identity;
    decoded = std::move(decoder.result);
    return ArtifactError::None;
  } catch (const std::bad_alloc&) { return ArtifactError::AllocationFailure;
  } catch (const std::length_error&) { return ArtifactError::LimitExceeded; }
}

ArtifactError encode_diagnostic(const DiagnosticRecord& source, std::vector<std::byte>& encoded) {
  try {
    if (source.text.size() > kMaximumDiagnosticTextBytes) return ArtifactError::LimitExceeded;
    std::vector<std::byte> text;
    text.reserve(16U + source.text.size());
    append_u64(text, source.session_id);
    append_u64(text, source.tick);
    text.insert(text.end(), reinterpret_cast<const std::byte*>(source.text.data()),
                reinterpret_cast<const std::byte*>(source.text.data() + source.text.size()));
    std::vector<std::byte> payload;
    const ArtifactError result = append_chunk(payload, ChunkType::DiagnosticText, text);
    return result == ArtifactError::None ? finish_envelope(ArtifactKind::Diagnostic, source.identity,
        nullptr, payload, encoded) : result;
  } catch (const std::bad_alloc&) { return ArtifactError::AllocationFailure;
  } catch (const std::length_error&) { return ArtifactError::AllocationFailure; }
}

ArtifactError decode_diagnostic(std::span<const std::byte> encoded, DiagnosticRecord& decoded) noexcept {
  try {
    ArtifactStreamInfo info;
    const ArtifactError verified = verify_artifact(encoded, ArtifactKind::Diagnostic, info);
    if (verified != ArtifactError::None) return verified;
    DiagnosticDecoder decoder;
    const ArtifactError walked = walk_verified(encoded, info, consume_diagnostic, &decoder);
    if (walked != ArtifactError::None) return walked;
    if (!decoder.seen) return ArtifactError::MissingRequiredChunk;
    decoder.result.identity = info.identity;
    decoded = std::move(decoder.result);
    return ArtifactError::None;
  } catch (const std::bad_alloc&) { return ArtifactError::AllocationFailure;
  } catch (const std::length_error&) { return ArtifactError::LimitExceeded; }
}

ArtifactError encode_resumable_save(const ResumableSave& source,
                                    std::vector<std::byte>& encoded) {
  try {
    const bool explicit_d4_schema =
        (source.base_state.version ==
             sim::checkpoint::kCanonicalBaseStateLegacyPairVersion &&
         source.source_schema ==
             ResumableSaveSourceSchema::CanonicalBaseStateV8) ||
        (source.base_state.version ==
             sim::checkpoint::kCanonicalBaseStateLegacyPairVersion &&
         source.source_schema ==
             ResumableSaveSourceSchema::LegacyTranscriptV1) ||
        (source.base_state.version ==
             sim::checkpoint::kCanonicalBaseStateMixedSevenVersion &&
         source.source_schema ==
             ResumableSaveSourceSchema::CanonicalBaseStateV9) ||
        (source.base_state.version ==
             sim::checkpoint::kCanonicalBaseStateSingleAuthorityVersion &&
         source.source_schema ==
             ResumableSaveSourceSchema::CanonicalBaseStateV10);
    if ((source.phase == sim::progression::CampaignPhase::D4 &&
         (source.campaign_state != nullptr || !explicit_d4_schema)) ||
        (source.phase == sim::progression::CampaignPhase::D5 &&
         (source.campaign_state == nullptr ||
          (source.source_schema != ResumableSaveSourceSchema::CampaignStateV6 &&
           source.source_schema != ResumableSaveSourceSchema::CampaignStateV7 &&
           source.source_schema != ResumableSaveSourceSchema::CampaignStateV8 &&
           source.source_schema != ResumableSaveSourceSchema::CampaignStateV9 &&
           source.source_schema != ResumableSaveSourceSchema::CampaignStateV10 &&
           source.source_schema != ResumableSaveSourceSchema::CampaignStateV11))) ||
        (source.phase != sim::progression::CampaignPhase::D4 &&
         source.phase != sim::progression::CampaignPhase::D5))
      return ArtifactError::InvalidPayload;
    sim::SimulationConfig configuration;
    std::optional<universe::climate::ClimateManifest> manifest;
    const ArtifactError materialized = materialize_save_config(
        source.base_state.configuration, source.climate_setup, configuration,
        manifest);
    if (materialized != ArtifactError::None) return materialized;
    auto validator = std::make_unique<sim::Simulation>(configuration);
    const auto validation = validator->import_base_state(source.base_state);
    if (validation == sim::checkpoint::BaseStateImportStatus::UnsupportedVersion)
      return ArtifactError::UnsupportedVersion;
    if (validation != sim::checkpoint::BaseStateImportStatus::Imported)
      return ArtifactError::InvalidPayload;
    std::vector<std::byte> payload;
    std::vector<std::byte> state_bytes;
    const ArtifactError encoded_state =
        encode_base_state_content(source.base_state, source.climate_setup,
                                  state_bytes);
    if (encoded_state != ArtifactError::None) return encoded_state;
    const ArtifactError result = append_chunk(
        payload, ChunkType::SaveBaseState, state_bytes,
        static_cast<std::uint16_t>(source.base_state.version));
    if (result != ArtifactError::None) return result;
    if (source.phase == sim::progression::CampaignPhase::D5) {
      const auto& campaign = *source.campaign_state;
      if (campaign.phase != sim::progression::CampaignPhase::D5 ||
          (campaign.version == sim::progression::kCampaignStateImageVersion &&
           source.source_schema != ResumableSaveSourceSchema::CampaignStateV11) ||
          (campaign.version == sim::progression::kCampaignStateImageVersionV3 &&
           source.source_schema != ResumableSaveSourceSchema::CampaignStateV10) ||
          (campaign.version == sim::progression::kCampaignStateImageVersionV2 &&
           source.source_schema != ResumableSaveSourceSchema::CampaignStateV9) ||
          campaign.d4_anchor.state_digest != source.base_state.state_digest ||
          campaign.d4_anchor.canonical_hash != source.base_state.canonical_hash)
        return ArtifactError::InvalidPayload;
      // Validate by rebuilding a private native authority; a persistence
      // caller never receives a route to set campaign internals directly.
      if (validator->import_campaign_state(campaign) !=
          sim::progression::CampaignStateImportStatus::Imported)
        return ArtifactError::InvalidPayload;
      std::vector<std::byte> campaign_bytes;
      append_campaign_state_delta(campaign_bytes, campaign);
      if (campaign_bytes.size() > kMaximumChunkPayloadBytes)
        return ArtifactError::Oversize;
      const ArtifactError campaign_result = append_chunk(
          payload, ChunkType::SaveCampaignState, campaign_bytes,
          static_cast<std::uint16_t>(campaign.version));
      if (campaign_result != ArtifactError::None) return campaign_result;
    }
    return finish_envelope(ArtifactKind::ResumableSave, source.identity,
                           &configuration, payload, encoded);
  } catch (const std::bad_alloc&) {
    return ArtifactError::AllocationFailure;
  } catch (const std::length_error&) {
    return ArtifactError::AllocationFailure;
  }
}

ArtifactError decode_resumable_save(std::span<const std::byte> encoded,
                                    ResumableSave& decoded) noexcept {
  try {
    ArtifactStreamInfo info;
    const ArtifactError verified =
        verify_artifact(encoded, ArtifactKind::ResumableSave, info);
    if (verified != ArtifactError::None) return verified;
    ResumableSaveDecoder decoder;
    const ArtifactError walked =
        walk_verified(encoded, info, consume_resumable_save, &decoder);
    if (walked != ArtifactError::None) return walked;
    if (decoder.mode == ResumableSaveDecoder::Mode::None)
      return ArtifactError::MissingRequiredChunk;
    if (decoder.mode == ResumableSaveDecoder::Mode::LegacyV1) {
      if (!decoder.metadata_seen ||
          decoder.legacy.admitted_ticks.size() != decoder.legacy.canonical.tick ||
          !identity_matches_config(info.identity, decoder.legacy.configuration))
        return ArtifactError::MissingRequiredChunk;
      auto legacy_authority =
          std::make_unique<sim::Simulation>(decoder.legacy.configuration);
      switch (legacy_authority->import_checkpoint(decoder.legacy)) {
        case sim::CheckpointImportStatus::Imported: break;
        case sim::CheckpointImportStatus::AllocationFailure:
          return ArtifactError::AllocationFailure;
        case sim::CheckpointImportStatus::LimitExceeded:
          return ArtifactError::LimitExceeded;
        case sim::CheckpointImportStatus::UnsupportedVersion:
          return ArtifactError::UnsupportedVersion;
        case sim::CheckpointImportStatus::IncompatibleConfiguration:
        case sim::CheckpointImportStatus::InvalidTranscript:
        case sim::CheckpointImportStatus::StateMismatch:
          return ArtifactError::CheckpointRejected;
      }
      if (!legacy_authority->export_base_state(decoder.result.base_state))
        return ArtifactError::CheckpointRejected;
      decoder.result.source_schema =
          ResumableSaveSourceSchema::LegacyTranscriptV1;
    } else {
      sim::SimulationConfig configuration;
      std::optional<universe::climate::ClimateManifest> manifest;
      const ArtifactError materialized = materialize_save_config(
          decoder.result.base_state.configuration,
          decoder.result.climate_setup, configuration, manifest);
      if (materialized != ArtifactError::None) return materialized;
      if (!identity_matches_config(info.identity, configuration))
        return ArtifactError::CheckpointRejected;
      auto validator = std::make_unique<sim::Simulation>(configuration);
      const auto status = validator->import_base_state(decoder.result.base_state);
      if (status == sim::checkpoint::BaseStateImportStatus::UnsupportedVersion)
        return ArtifactError::UnsupportedVersion;
      if (status != sim::checkpoint::BaseStateImportStatus::Imported)
        return ArtifactError::CheckpointRejected;
      decoder.result.source_schema =
          decoder.mode == ResumableSaveDecoder::Mode::BaseStateV2
              ? ResumableSaveSourceSchema::CanonicalBaseStateV2
              : decoder.mode == ResumableSaveDecoder::Mode::BaseStateV3
                    ? ResumableSaveSourceSchema::CanonicalBaseStateV3
                    : decoder.mode == ResumableSaveDecoder::Mode::BaseStateV4
                          ? ResumableSaveSourceSchema::CanonicalBaseStateV4
                          : decoder.mode == ResumableSaveDecoder::Mode::BaseStateV5
                                ? ResumableSaveSourceSchema::CanonicalBaseStateV5
                          : decoder.mode == ResumableSaveDecoder::Mode::BaseStateV6
                                ? ResumableSaveSourceSchema::CanonicalBaseStateV6
                                : decoder.mode == ResumableSaveDecoder::Mode::BaseStateV7
                                      ? ResumableSaveSourceSchema::CanonicalBaseStateV7
                                      : decoder.mode == ResumableSaveDecoder::Mode::BaseStateV8
                                            ? ResumableSaveSourceSchema::CanonicalBaseStateV8
                                      : decoder.mode == ResumableSaveDecoder::Mode::BaseStateV9
                                            ? ResumableSaveSourceSchema::CanonicalBaseStateV9
                                            : ResumableSaveSourceSchema::CanonicalBaseStateV10;
      decoder.result.phase = sim::progression::CampaignPhase::D4;
      if (decoder.campaign_seen) {
        decoder.campaign.d4_anchor = decoder.result.base_state;
        // Structural decoding is deliberately checksum-first.  Semantic
        // campaign revalidation occurs through a cold Simulation candidate
        // before the decoded value is published.
        if (validator->import_campaign_state(decoder.campaign) !=
            sim::progression::CampaignStateImportStatus::Imported)
          return ArtifactError::CheckpointRejected;
        decoder.result.phase = sim::progression::CampaignPhase::D5;
        decoder.result.source_schema =
            decoder.campaign.version == sim::progression::kCampaignStateImageVersion
                ? ResumableSaveSourceSchema::CampaignStateV11
                : decoder.campaign.version ==
                          sim::progression::kCampaignStateImageVersionV3
                      ? ResumableSaveSourceSchema::CampaignStateV10
                : decoder.campaign.version ==
                          sim::progression::kCampaignStateImageVersionV2
                      ? ResumableSaveSourceSchema::CampaignStateV9
                : decoder.mode == ResumableSaveDecoder::Mode::BaseStateV8 ||
                  decoder.mode == ResumableSaveDecoder::Mode::BaseStateV9 ||
                  decoder.mode == ResumableSaveDecoder::Mode::BaseStateV10
                ? ResumableSaveSourceSchema::CampaignStateV8
                : decoder.mode == ResumableSaveDecoder::Mode::BaseStateV7
                      ? ResumableSaveSourceSchema::CampaignStateV7
                      : ResumableSaveSourceSchema::CampaignStateV6;
        decoder.result.campaign_state = std::make_shared<sim::progression::CampaignStateImage>(
            decoder.campaign);
      }
    }
    decoder.result.identity = info.identity;
    decoded = std::move(decoder.result);
    return ArtifactError::None;
  } catch (const std::bad_alloc&) {
    return ArtifactError::AllocationFailure;
  } catch (const std::length_error&) {
    return ArtifactError::LimitExceeded;
  }
}

ArtifactError import_resumable_save(const ResumableSave& source,
                                    sim::Simulation& target) noexcept {
  sim::SimulationConfig configuration;
  std::optional<universe::climate::ClimateManifest> manifest;
  const ArtifactError materialized = materialize_save_config(
      source.base_state.configuration, source.climate_setup, configuration,
      manifest);
  if (materialized != ArtifactError::None) return materialized;
  if (!resumable_identity_is_admissible(source.identity,
                                        configuration)) {
    return ArtifactError::CheckpointRejected;
  }
  if (source.phase == sim::progression::CampaignPhase::D5) {
    if ((source.source_schema != ResumableSaveSourceSchema::CampaignStateV6 &&
         source.source_schema != ResumableSaveSourceSchema::CampaignStateV7 &&
         source.source_schema != ResumableSaveSourceSchema::CampaignStateV8 &&
         source.source_schema != ResumableSaveSourceSchema::CampaignStateV9 &&
         source.source_schema != ResumableSaveSourceSchema::CampaignStateV10 &&
         source.source_schema != ResumableSaveSourceSchema::CampaignStateV11) ||
        source.campaign_state == nullptr ||
        (source.campaign_state->version ==
             sim::progression::kCampaignStateImageVersion &&
         source.source_schema != ResumableSaveSourceSchema::CampaignStateV11) ||
        (source.campaign_state->version ==
             sim::progression::kCampaignStateImageVersionV3 &&
         source.source_schema != ResumableSaveSourceSchema::CampaignStateV10) ||
        (source.campaign_state->version ==
             sim::progression::kCampaignStateImageVersionV2 &&
         source.source_schema != ResumableSaveSourceSchema::CampaignStateV9) ||
        source.campaign_state->d4_anchor.state_digest != source.base_state.state_digest ||
        source.campaign_state->d4_anchor.canonical_hash != source.base_state.canonical_hash)
      return ArtifactError::CheckpointRejected;
    switch (target.import_campaign_state(*source.campaign_state)) {
      case sim::progression::CampaignStateImportStatus::Imported:
        return ArtifactError::None;
      case sim::progression::CampaignStateImportStatus::AllocationFailure:
        return ArtifactError::AllocationFailure;
      case sim::progression::CampaignStateImportStatus::UnsupportedVersion:
        return ArtifactError::UnsupportedVersion;
      case sim::progression::CampaignStateImportStatus::AlreadyInD5:
      case sim::progression::CampaignStateImportStatus::InvalidPhase:
      case sim::progression::CampaignStateImportStatus::InvalidAnchor:
      case sim::progression::CampaignStateImportStatus::InvalidCompletion:
      case sim::progression::CampaignStateImportStatus::InvalidPolicy:
      case sim::progression::CampaignStateImportStatus::InvalidWorldgenLink:
      case sim::progression::CampaignStateImportStatus::InvalidMigration:
      case sim::progression::CampaignStateImportStatus::InvalidSession:
      case sim::progression::CampaignStateImportStatus::InvalidConsequence:
      case sim::progression::CampaignStateImportStatus::InvalidDeception:
      case sim::progression::CampaignStateImportStatus::InvalidCompletionProvenance:
      case sim::progression::CampaignStateImportStatus::HashMismatch:
        return ArtifactError::CheckpointRejected;
    }
    return ArtifactError::CheckpointRejected;
  }
  if (source.phase != sim::progression::CampaignPhase::D4 ||
      source.campaign_state != nullptr)
    return ArtifactError::CheckpointRejected;
  switch (target.import_base_state(source.base_state)) {
    case sim::checkpoint::BaseStateImportStatus::Imported:
      return ArtifactError::None;
    case sim::checkpoint::BaseStateImportStatus::UnsupportedVersion:
      return ArtifactError::UnsupportedVersion;
    case sim::checkpoint::BaseStateImportStatus::IncompatibleConfiguration:
    case sim::checkpoint::BaseStateImportStatus::IncompatibleEnvironment:
    case sim::checkpoint::BaseStateImportStatus::StateDigestMismatch:
    case sim::checkpoint::BaseStateImportStatus::InvalidRoster:
    case sim::checkpoint::BaseStateImportStatus::InvalidTransit:
    case sim::checkpoint::BaseStateImportStatus::InvalidCombat:
    case sim::checkpoint::BaseStateImportStatus::InvalidTimeOrCausality:
    case sim::checkpoint::BaseStateImportStatus::InvalidIssuerState:
    case sim::checkpoint::BaseStateImportStatus::InvalidEncounter:
    case sim::checkpoint::BaseStateImportStatus::InvalidReturnVow:
    case sim::checkpoint::BaseStateImportStatus::InvalidPopulationAdmission:
    case sim::checkpoint::BaseStateImportStatus::CanonicalHashMismatch:
      return ArtifactError::CheckpointRejected;
  }
  return ArtifactError::CheckpointRejected;
}

}  // namespace latticewake::persistence
