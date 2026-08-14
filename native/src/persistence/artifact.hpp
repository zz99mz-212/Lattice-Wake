#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "sim/commands/command.hpp"
#include "sim/tick/simulation.hpp"

namespace latticewake::persistence {

// SAV-001 is a source-local persistence proof, not a public C ABI.  The
// checksum is FNV-1a-64 for accidental-corruption detection only; it is not a
// cryptographic integrity, authentication, or anti-tamper mechanism.
constexpr std::uint16_t kArtifactFormatVersion = 1;
constexpr std::uint32_t kLittleEndianMarker = 0x01020304U;
constexpr std::size_t kArtifactHeaderBytes = 180U;
constexpr std::size_t kMaximumArtifactHeaderBytes = 256U;
constexpr std::size_t kMaximumArtifactPayloadBytes = 8U * 1024U * 1024U;
constexpr std::size_t kMaximumChunksPerArtifact = 65536U;
constexpr std::size_t kMaximumChunkPayloadBytes = 1024U * 1024U;
constexpr std::size_t kMaximumReplayTicks = 4096U;
constexpr std::size_t kMaximumDecodedRetainedBytes = 4U * 1024U * 1024U;
constexpr std::size_t kMaximumDiagnosticTextBytes = 4096U;

enum class ArtifactKind : std::uint16_t {
  // This artifact is an observed immutable snapshot.  It is intentionally
  // not resumable until SAV-003 supplies a canonical core state import.
  ObservedSnapshot = 1,
  Replay = 2,
  CrashJournal = 3,
  Diagnostic = 4,
  // A resumable save is a canonical simulation checkpoint.  It is distinct
  // from an ObservedSnapshot, which remains a non-resumable consumer surface.
  ResumableSave = 5,
};

enum class ArtifactError : std::uint8_t {
  None = 0,
  Truncated,
  WrongMagic,
  UnsupportedVersion,
  InvalidKind,
  IncompatibleEndian,
  Oversize,
  ChecksumMismatch,
  MalformedChunk,
  UnknownCriticalChunk,
  ChunkNotAllowed,
  MissingRequiredChunk,
  DuplicateRequiredChunk,
  InvalidPayload,
  LimitExceeded,
  SemanticOrder,
  AllocationFailure,
  ReplayDiverged,
  CheckpointRejected,
};

enum class ChunkType : std::uint32_t {
  // CoreSnapshot v1 retains the frozen 36-byte LegacyPair configuration.
  // CoreSnapshot v3 begins with the exact 64-byte profile metadata v3 record.
  CoreSnapshot = 1,
  // ReplayMetadata v1/v2 retain their frozen LegacyPair layouts. Version 3
  // carries profile metadata v3 followed by one fixed content-setup image.
  ReplayMetadata = 2,
  ReplayTick = 3,
  HashCheckpoint = 4,
  // CrashMetadata v1 retains the frozen LegacyPair layout; v3 begins with the
  // exact profile metadata v3 record. These selectors never create actors.
  CrashMetadata = 5,
  DiagnosticText = 6,
  // Presentation bytes have no route into canonical persistence.
  VisualCapture = 7,
  SaveMetadata = 8,
  SaveTranscriptTick = 9,
  // Schema-v8 resumable saves contain one complete, age-independent base
  // state, including compact D4 encounter, completion, Return Vow, population
  // admission, and climate images when those systems are enabled. The envelope
  // remains LWRS version 1.
  SaveBaseState = 10,
  // Schema-v6 D5 campaign delta.  The paired SaveBaseState remains the
  // immutable D4 anchor; this chunk is never valid by itself.
  SaveCampaignState = 11,
  // Replay-v2 appends one trusted simulation-exported D4->D5 cutover image,
  // followed by sequential D5 intents and their active campaign hashes.
  ReplayD5Cutover = 12,
  ReplayD5Intent = 13,
  ReplayD5FinalCheckpoint = 14,
  // Replay v4 admits the sealed, pointer-free MixedSeven bootstrap before
  // any D4 tick. Bootstrap wire v1 is read-only historical ABI recovery;
  // wire v2 is the current explicit field codec. It is critical: without it
  // the imported MixedSeven authority cannot cold-start.
  ReplayMixedSevenBootstrap = 15,
  // Replay v5 roots a continuation segment in a fully validated imported D5
  // campaign image. It is mutually exclusive with ReplayD5Cutover, whose
  // root is reconstructed from preceding D4 fixed ticks.
  ReplayD5SegmentAnchor = 16,
};

constexpr std::uint16_t kChunkFlagCritical = 1U;

// ReplayMixedSevenBootstrap v1 was an accidentally ABI-shaped native object
// image. It remains decode-only for already recorded replays. New writers use
// v2: a fixed-width, padding-free little-endian field stream. These constants
// are source-local persistence contract values, not a public ABI.
constexpr std::uint16_t kReplayMixedSevenBootstrapWireVersionV1 = 1U;
constexpr std::uint16_t kReplayMixedSevenBootstrapWireVersionV2 = 2U;
constexpr std::size_t kReplayMixedSevenBootstrapLegacyBytesV1 = 5792U;
constexpr std::size_t kReplayMixedSevenBootstrapBytesV2 = 5678U;

// Every artifact pins the compatibility identities necessary to interpret it.
// Digests are opaque stable values; their algorithms are owned by the relevant
// engine/topology/law/content contracts, not by this envelope.
struct ArtifactIdentity {
  std::uint64_t engine_generation = 0;
  std::uint64_t build_identity = 0;
  std::uint64_t universe_generation = 0;
  std::uint64_t topology_generation = 0;
  std::uint64_t law_generation = 0;
  std::uint64_t content_generation = 0;
  std::uint64_t mod_generation = 0;
  std::uint64_t seed_identity = 0;
  std::uint64_t generator_identity = 0;
  std::uint64_t ai_identity = 0;
  std::uint64_t engine_digest = 0;
  std::uint64_t universe_digest = 0;
  std::uint64_t topology_digest = 0;
  std::uint64_t law_digest = 0;
  std::uint64_t content_digest = 0;
  std::uint64_t mod_digest = 0;
  std::uint64_t generator_digest = 0;
  std::uint64_t ai_digest = 0;
};

struct ArtifactStreamInfo {
  ArtifactKind kind = ArtifactKind::ObservedSnapshot;
  std::uint16_t format_version = 0;
  std::uint16_t header_bytes = 0;
  std::uint32_t canonical_encoding_version = 0;
  std::uint32_t tick_rate_hz = 0;
  std::uint32_t payload_bytes = 0;
  ArtifactIdentity identity{};
};

struct ChunkView {
  ChunkType type = ChunkType::CoreSnapshot;
  std::uint16_t version = 0;
  std::span<const std::byte> payload{};
};

// The framing parser never allocates for, retains, or exposes chunk payloads.
// It validates envelope structure and the aggregate checksum first.  Semantic
// callbacks therefore run only in decoder second passes over verified bytes.
class ArtifactStreamParser final {
 public:
  ArtifactStreamParser() = default;

  [[nodiscard]] ArtifactError consume(std::span<const std::byte> input) noexcept;
  [[nodiscard]] ArtifactError finish() noexcept;
  [[nodiscard]] ArtifactError status() const noexcept { return error_; }
  [[nodiscard]] bool has_header() const noexcept { return header_complete_; }
  [[nodiscard]] ArtifactStreamInfo info() const noexcept { return info_; }
  [[nodiscard]] std::size_t retained_byte_count() const noexcept { return header_size_; }

 private:
  [[nodiscard]] ArtifactError parse_prefix() noexcept;
  [[nodiscard]] ArtifactError parse_complete_header() noexcept;
  [[nodiscard]] ArtifactError begin_chunk() noexcept;

  std::array<std::byte, kMaximumArtifactHeaderBytes> header_{};
  std::size_t header_size_ = 0;
  std::size_t header_bytes_ = 0;
  bool prefix_complete_ = false;
  bool header_complete_ = false;
  ArtifactStreamInfo info_{};
  std::size_t payload_remaining_ = 0;
  std::uint64_t expected_checksum_ = 0;
  std::uint64_t checksum_ = 0;
  std::array<std::byte, 12> chunk_header_{};
  std::size_t chunk_header_size_ = 0;
  std::size_t chunk_payload_remaining_ = 0;
  std::size_t chunk_count_ = 0;
  ArtifactError error_ = ArtifactError::None;
};

struct ObservedSnapshot {
  ArtifactIdentity identity{};
  sim::SimulationConfig configuration{};
  // Observed state is diagnostic/export data only.  It cannot restore the
  // simulation and is deliberately not named or advertised as resumable state.
  sim::ImmutableSnapshot observed_state{};
};

struct ReplayTick {
  std::uint64_t tick = 0;
  std::vector<sim::Command> commands{};
};

struct HashCheckpoint {
  std::uint64_t tick = 0;
  std::uint64_t canonical_hash = 0;
};

// D5 intents are deliberately separate from D4 fixed ticks: their legal
// target ticks may repeat during seam commitment. sequence is therefore the
// replay order, while canonical_hash is the mandatory post-intent campaign
// checkpoint.
struct ReplayD5Intent {
  std::uint64_t sequence = 0;
  sim::progression::D5Intent intent{};
  std::uint64_t canonical_hash = 0;
};

struct ReplayD5FinalCheckpoint {
  std::uint64_t intent_count = 0;
  std::uint64_t canonical_hash = 0;
};

constexpr std::uint32_t kReplayD5SegmentAnchorVersion = 1U;

struct ResumableClimateSetup;

// A versioned continuation root for a D5 campaign loaded from a durable save.
// The complete pointer-free campaign image is required because no D4 command
// prefix may be manufactured after cold import. `root_campaign_hash` binds the
// segment to the exact admitted campaign head before its first successor
// intent; the terminal checkpoint binds the complete continuation.
struct ReplayD5SegmentAnchor final {
  std::uint32_t version = kReplayD5SegmentAnchorVersion;
  sim::progression::CampaignStateImage campaign{};
  // Immutable setup is present exactly when the anchor's D4 climate state is
  // enabled. It is serialized inside this versioned segment, never by address.
  std::shared_ptr<const ResumableClimateSetup> climate_setup{};
  std::uint64_t root_campaign_hash = 0;
};

// The assembly proposal and receipt are both trivially-copyable, pointer-free
// source contracts. Version 1 is explicitly little-endian-host-only and the
// codec rejects any other native endian; replay imports only through
// Simulation's sealed overload.
struct ReplayMixedSevenBootstrapV1 {
  sim::bootstrap::mixed_v2::MixedSevenBootstrapProposalV1 proposal{};
  sim::bootstrap::mixed_v2::MixedSevenBootstrapReceiptV1 receipt{};
};

struct Replay {
  ArtifactIdentity identity{};
  sim::SimulationConfig configuration{};
  std::vector<ReplayTick> ticks{};
  std::vector<HashCheckpoint> checkpoints{};
  std::optional<ReplayMixedSevenBootstrapV1> mixed_seven_bootstrap{};
  // Empty preserves byte/semantic compatibility with D4-only replay v1.
  std::optional<sim::progression::D5ReplayCutoverImage> d5_cutover{};
  std::optional<ReplayD5SegmentAnchor> d5_segment_anchor{};
  std::vector<ReplayD5Intent> d5_intents{};
  // Required whenever a D5 cutover is present. It makes a truncated or
  // selectively omitted D5 intent sequence distinguishable from a valid
  // replay prefix without serializing a second mutable authority image.
  std::optional<ReplayD5FinalCheckpoint> d5_final_checkpoint{};
};

struct CrashJournal {
  ArtifactIdentity identity{};
  sim::SimulationConfig configuration{};
  std::uint64_t last_committed_tick = 0;
  std::uint64_t last_canonical_hash = 0;
  std::vector<ReplayTick> unflushed_ticks{};
};

struct DiagnosticRecord {
  ArtifactIdentity identity{};
  std::uint64_t session_id = 0;
  std::uint64_t tick = 0;
  std::string text{};
};

enum class ResumableSaveSourceSchema : std::uint16_t {
  LegacyTranscriptV1 = 1,
  CanonicalBaseStateV2 = 2,
  CanonicalBaseStateV3 = 3,
  // Version 4 adds the two explicit D4 content-admission images.  The
  // envelope remains LWRS v1; this is solely the critical base-state chunk
  // version.
  CanonicalBaseStateV4 = 4,
  // Version 5 adds the canonical one-shot D4 completion image.  Completion
  // is part of the canonical hash, so v5 is required for every newly written
  // resumable save; earlier schemas are accepted only as incomplete history.
  CanonicalBaseStateV5 = 5,
  // Version 6 adds the forward/return D4 Return Vow evidence. New writers
  // never omit it; older artifacts can only migrate where their absence is
  // semantically provable as the canonical empty image.
  CanonicalBaseStateV6 = 6,
  // Version 7 adds the optional, sealed D4 population-admission witness. Its
  // false/default image is the only migration result for v5/v6 base chunks;
  // no writer can omit a populated witness.
  CanonicalBaseStateV7 = 7,
  // Version 8 adds the D4 resident-profile selector and eight reserved issuer
  // lanes. The current runtime keeps the new lanes zero until a separately
  // admitted population cutover makes them operational.
  CanonicalBaseStateV8 = 8,
  CanonicalBaseStateV9 = 9,
  CanonicalBaseStateV10 = 10,
  // Version 6 is a two-chunk campaign image: a v5 D4 anchor plus a bounded
  // D5 successor delta with a mandatory phase discriminator.
  CampaignStateV6 = 6,
  // Version 7 retains the same bounded D5 successor delta but pins a v7 D4
  // anchor, including the population witness when it has been admitted.
  CampaignStateV7 = 7,
  // Version 8 pins the schema-only resident profile in its D4 anchor.
  CampaignStateV8 = 8,
  // Version 9 retains the V9 D4 anchor and writes CAMPAIGN-STATE-001 V2,
  // whose completed D5 images carry the replayable native provenance ledger.
  CampaignStateV9 = 9,
  // Version 10 writes CAMPAIGN-STATE-001 V3, binding the source-revalidated
  // D4 continuity witness and explicit D5 aftermath choice into the campaign.
  CampaignStateV10 = 10,
  // Version 11 writes CAMPAIGN-STATE-001 V4, preserving the bounded faction
  // claim, causal counterevidence, and explicit confrontation transition.
  CampaignStateV11 = 11,
};

// Pointer-free startup material needed to recreate a climate-enabled D4
// environment before Simulation validates/imports the canonical base image.
// The durable codec owns its explicit LE representation; this in-memory image
// never transfers a manifest pointer across the persistence boundary.
struct ResumableClimateSetup final {
  universe::climate::ClimateManifestSpec manifest{};
  std::uint32_t evolution_contract_version =
      gameplay::climate::evolution::kClimateEvolutionContractVersion;
  std::uint64_t manifest_digest = 0;
  std::uint64_t input_digest = 0;
  std::uint64_t output_digest = 0;
  std::uint64_t universe_tick = 0;
  std::uint64_t deterministic_seed = 0;
  bool scalar_cpu_fallback_complete = false;
  std::size_t emitted_event_count = 0;
  std::array<universe::climate::WeatherEvent,
             sim::integration::kD4ClimatePersistenceEventCapacity>
      emitted_events{};
};

struct ResumableSave {
  ArtifactIdentity identity{};
  // Writers emit v8 for LegacyPair, v9 only for explicitly imported v9
  // authority, and v10 for a fully admitted seven-owner MixedSeven core.
  // A successfully decoded v1 transcript is
  // reconstructed through Simulation and converted to this base state in
  // memory; source_schema records only where the value came from.
  ResumableSaveSourceSchema source_schema =
      ResumableSaveSourceSchema::CanonicalBaseStateV8;
  sim::checkpoint::CanonicalBaseState base_state{};
  sim::progression::CampaignPhase phase = sim::progression::CampaignPhase::D4;
  // Present only for the D5 phase. The simulation owns semantic admission;
  // persistence only transports this fixed pointer-free image.
  std::shared_ptr<const sim::progression::CampaignStateImage> campaign_state{};
  // Heap-owned and shared only as immutable plain startup material. This
  // avoids turning ordinary save values/decoder frames into multi-megabyte
  // stack objects; artifact bytes still contain no pointers.
  std::shared_ptr<const ResumableClimateSetup> climate_setup{};
};

[[nodiscard]] ArtifactError encode_observed_snapshot(const ObservedSnapshot& source,
                                                      std::vector<std::byte>& encoded);
[[nodiscard]] ArtifactError decode_observed_snapshot(std::span<const std::byte> encoded,
                                                      ObservedSnapshot& decoded) noexcept;

[[nodiscard]] ArtifactError encode_replay(const Replay& source,
                                           std::vector<std::byte>& encoded);
[[nodiscard]] ArtifactError decode_replay(std::span<const std::byte> encoded,
                                           Replay& decoded) noexcept;
// Cold replay independently requires one sequential checkpoint for every
// stored tick before any simulation mutation occurs.
[[nodiscard]] ArtifactError replay_cold(const Replay& replay,
                                         sim::ImmutableSnapshot& final_state) noexcept;

[[nodiscard]] ArtifactError encode_crash_journal(const CrashJournal& source,
                                                  std::vector<std::byte>& encoded);
[[nodiscard]] ArtifactError decode_crash_journal(std::span<const std::byte> encoded,
                                                  CrashJournal& decoded) noexcept;

[[nodiscard]] ArtifactError encode_diagnostic(const DiagnosticRecord& source,
                                               std::vector<std::byte>& encoded);
[[nodiscard]] ArtifactError decode_diagnostic(std::span<const std::byte> encoded,
                                               DiagnosticRecord& decoded) noexcept;

// The persistence layer owns the little-endian envelope and bytes.  The
// simulation owns export/import validation and is the only authority allowed
// to reconstruct, validate, and atomically publish canonical state.
[[nodiscard]] ArtifactError encode_resumable_save(const ResumableSave& source,
                                                   std::vector<std::byte>& encoded);
[[nodiscard]] ArtifactError decode_resumable_save(std::span<const std::byte> encoded,
                                                   ResumableSave& decoded) noexcept;
[[nodiscard]] ArtifactError import_resumable_save(const ResumableSave& source,
                                                   sim::Simulation& target) noexcept;

}  // namespace latticewake::persistence
