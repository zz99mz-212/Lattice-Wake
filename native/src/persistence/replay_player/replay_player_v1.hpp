#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

#include "persistence/artifact.hpp"

namespace latticewake::persistence::replay_player {

// SAV-001 / Goal 14.4 replay playback is a native, versioned C++ service. It
// is not a C ABI and exposes no pointers into the private Simulation it owns.
// A later root-owned ABI may copy these plain receipts into caller-owned
// buffers. SAV-003 owns migrations, not replay playback.
constexpr std::uint32_t kReplayPlayerContractVersionV1 = 1U;
constexpr std::size_t kMaximumReplayPlayerInputBytesV1 =
    kMaximumArtifactHeaderBytes + kMaximumArtifactPayloadBytes;
constexpr std::size_t kMaximumReplayPlayerOperationsV1 =
    kMaximumReplayTicks + 1U;  // one D5 cutover may follow the D4 ticks

enum class ReplayPlayerStatusV1 : std::uint8_t {
  Ready = 0,
  Advanced,
  Terminal,
  NotLoaded,
  Cancelled,
  DecodeRejected,
  ReplayRejected,
  ReplayDiverged,
  LimitExceeded,
  AllocationFailure,
};

enum class ReplayPlayerOperationV1 : std::uint8_t {
  None = 0,
  D4Tick,
  D5Cutover,
  D5Intent,
};

// All output records are caller-owned values. `artifact_error` is `None`
// whenever the player status does not arise from an artifact/simulation
// rejection. `terminal_canonical_hash` is declared from the verified replay
// metadata; it becomes proved only when a Terminal advance returns it.
struct ReplayPlayerLoadReceiptV1 final {
  std::uint32_t contract_version = kReplayPlayerContractVersionV1;
  std::uint32_t structure_size = sizeof(ReplayPlayerLoadReceiptV1);
  ReplayPlayerStatusV1 status = ReplayPlayerStatusV1::NotLoaded;
  ArtifactError artifact_error = ArtifactError::None;
  std::uint64_t d4_tick_count = 0;
  std::uint64_t d5_intent_count = 0;
  std::uint64_t terminal_canonical_hash = 0;
  std::size_t accepted_input_bytes = 0;
  // This is a declared upper bound, not a measurement of allocator overhead.
  // `decode_replay` owns the exact bounded retention accounting.
  std::size_t maximum_retained_replay_bytes = 0;
};

struct ReplayPlayerStepReceiptV1 final {
  std::uint32_t contract_version = kReplayPlayerContractVersionV1;
  std::uint32_t structure_size = sizeof(ReplayPlayerStepReceiptV1);
  ReplayPlayerStatusV1 status = ReplayPlayerStatusV1::NotLoaded;
  ReplayPlayerOperationV1 operation = ReplayPlayerOperationV1::None;
  ArtifactError artifact_error = ArtifactError::None;
  std::uint64_t operation_index = 0;
  std::uint64_t canonical_hash = 0;
  bool terminal = false;
  // This copied image is a presentation/consumer snapshot. It cannot be
  // imported and never aliases the replay authority.
  sim::ImmutableSnapshot snapshot{};
};

// One ReplayPlayerV1 is single-thread-affine: callers serialize load,
// restart, and advance for an instance. There are no callbacks, filesystem
// operations, transferred allocations, or references to a live simulation.
class ReplayPlayerV1 final {
 public:
  ReplayPlayerV1() noexcept;
  ~ReplayPlayerV1();
  ReplayPlayerV1(const ReplayPlayerV1&) = delete;
  ReplayPlayerV1& operator=(const ReplayPlayerV1&) = delete;
  ReplayPlayerV1(ReplayPlayerV1&&) = delete;
  ReplayPlayerV1& operator=(ReplayPlayerV1&&) = delete;

  // A cancellation request is checked before parsing/allocation and leaves an
  // already-loaded private session untouched. Failed loads are likewise
  // atomic: only a completely decoded, freshly initialized session replaces
  // the current one.
  [[nodiscard]] ReplayPlayerLoadReceiptV1 load(
      std::span<const std::byte> encoded,
      bool cancellation_requested = false) noexcept;

  // Cancellation is checked before simulation mutation. Every successful
  // call executes exactly one replay operation and compares its mandatory
  // canonical checkpoint. The first rejected/divergent operation permanently
  // invalidates this session; callers must load or restart to continue.
  [[nodiscard]] ReplayPlayerStepReceiptV1 advance(
      bool cancellation_requested = false) noexcept;

  // Recreates the private Simulation from the decoded configuration without
  // reparsing bytes. A failed restart retains the current session unchanged.
  [[nodiscard]] ReplayPlayerLoadReceiptV1 restart(
      bool cancellation_requested = false) noexcept;

  // These read-only copies are consumer surfaces. They do not expose the
  // private simulation or admit state back into it. A false return preserves
  // the caller's output unchanged.
  [[nodiscard]] bool copy_snapshot(sim::ImmutableSnapshot& output) const noexcept;
  [[nodiscard]] bool copy_d4_projection_snapshot_v1(
      sim::D4ProjectionSnapshotV1& output) const noexcept;

  [[nodiscard]] bool loaded() const noexcept;
  [[nodiscard]] bool terminal() const noexcept;

 private:
  struct Session;
  std::unique_ptr<Session> session_{};
};

}  // namespace latticewake::persistence::replay_player
