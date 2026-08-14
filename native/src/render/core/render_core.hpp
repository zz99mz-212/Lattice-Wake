#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace latticewake::render::core {

using ResourceId = std::uint32_t;
using PassId = std::uint32_t;

enum class CoreError : std::uint8_t {
  None,
  InvalidArgument,
  LimitExceeded,
  Overflow,
  DuplicateId,
  NonCanonicalInput,
  UnknownResource,
  UnknownPass,
  Cycle,
  UndeclaredAccess,
  ReadBeforeWrite,
  UseAfterRelease,
  MissingRelease,
  MissingOutputWrite,
  Backpressure,
  QueueEmpty,
  StaleFrame,
  StaleLease,
  OutputOverlap,
  Cancelled,
};

enum class ResourceKind : std::uint8_t {
  ImmutableRecords,
  Rgba8Image,
  Scratch,
};

struct ResourceRecord final {
  ResourceId id{};
  ResourceKind kind{ResourceKind::Scratch};
  std::size_t byte_size{};
  bool external_input{};
  bool external_output{};
  bool transient{};
};

enum class AccessMode : std::uint8_t {
  Read,
  Write,
  ReadWrite,
};

struct DeclaredAccess final {
  ResourceId resource{};
  AccessMode mode{AccessMode::Read};
};

enum class CommandKind : std::uint8_t {
  Read,
  Write,
  Release,
};

struct ResourceCommand final {
  ResourceId resource{};
  CommandKind kind{CommandKind::Read};
};

// Pass ids are dense and equal to their position. Dependency and declaration
// spans must be strictly increasing. These canonical forms keep compilation
// deterministic and linear in the submitted graph size.
struct PassRecord final {
  PassId id{};
  std::span<const PassId> dependencies{};
  std::span<const DeclaredAccess> declarations{};
  std::span<const ResourceCommand> commands{};
};

struct GraphLimits final {
  std::size_t max_passes{64};
  std::size_t max_resources{128};
  std::size_t max_edges{512};
  std::size_t max_declarations{512};
  std::size_t max_commands{1024};
  std::size_t max_barriers{1024};
  std::size_t max_resource_bytes{64U * 1024U * 1024U};
  std::size_t max_total_resource_bytes{256U * 1024U * 1024U};
};

struct ResourceLifetime final {
  ResourceId resource{};
  PassId first_pass{};
  PassId last_pass{};
  std::optional<PassId> released_by{};
};

struct ResourceBarrier final {
  ResourceId resource{};
  PassId before_pass{};
  AccessMode previous{AccessMode::Read};
  AccessMode next{AccessMode::Read};
};

struct CompiledGraph final {
  std::vector<PassId> schedule{};
  std::vector<ResourceLifetime> lifetimes{};
  std::vector<ResourceBarrier> barriers{};
  std::size_t declared_resource_bytes{};
};

struct GraphCompileResult final {
  CoreError error{CoreError::None};
  CompiledGraph graph{};

  [[nodiscard]] bool ok() const noexcept { return error == CoreError::None; }
};

[[nodiscard]] GraphCompileResult compile_graph(
    std::span<const ResourceRecord> resources,
    std::span<const PassRecord> passes,
    const GraphLimits& limits = {});

struct Rgba8 final {
  std::uint8_t r{};
  std::uint8_t g{};
  std::uint8_t b{};
  std::uint8_t a{255};

  friend constexpr bool operator==(const Rgba8&, const Rgba8&) = default;
};

enum class PrimitiveKind : std::uint8_t {
  SolidRectangle,
};

// Generic copied projection record. Coordinates are integer pixel edges and
// do not expose or own canonical simulation objects.
struct DrawRecord final {
  std::uint64_t stable_id{};
  std::int32_t layer{};
  PrimitiveKind kind{PrimitiveKind::SolidRectangle};
  std::int32_t x0{};
  std::int32_t y0{};
  std::int32_t x1{};
  std::int32_t y1{};
  Rgba8 color{};
};

struct FrameHeader final {
  std::uint64_t stream_id{};
  std::uint64_t epoch{};
  std::uint64_t frame_id{};
  std::uint32_t width{};
  std::uint32_t height{};
  Rgba8 clear{};
};

struct FrameInput final {
  FrameHeader header{};
  std::span<const DrawRecord> records{};
};

struct ImageTarget final {
  std::uint8_t* rgba{};
  std::size_t byte_length{};
  std::size_t row_stride{};
  std::uint32_t width{};
  std::uint32_t height{};
};

using CancelQuery = bool (*)(void*) noexcept;

struct CancellationView final {
  CancelQuery query{};
  void* context{};

  [[nodiscard]] bool cancelled() const noexcept {
    return query != nullptr && query(context);
  }
};

struct RenderLimits final {
  std::uint32_t max_width{4096};
  std::uint32_t max_height{4096};
  std::size_t max_pixels{16U * 1024U * 1024U};
  std::size_t max_records{262144};
  std::size_t max_fragments{64U * 1024U * 1024U};
  std::size_t max_scratch_bytes{64U * 1024U * 1024U};
};

struct RenderStats final {
  std::size_t submitted_records{};
  std::size_t visible_records{};
  std::size_t culled_records{};
  std::size_t shaded_fragments{};
  std::size_t scratch_bytes{};
  std::uint64_t rgba_hash{};
};

struct RenderResult final {
  CoreError error{CoreError::None};
  RenderStats stats{};

  [[nodiscard]] bool ok() const noexcept { return error == CoreError::None; }
};

class CpuReferenceRenderer final {
 public:
  explicit CpuReferenceRenderer(RenderLimits limits = {}) : limits_(limits) {}

  // The target is updated only after the complete frame has rendered into a
  // private scratch image. Cancellation and every validation failure leave it
  // byte-for-byte unchanged.
  [[nodiscard]] RenderResult render(const FrameInput& frame,
                                    const ImageTarget& target,
                                    CancellationView cancellation = {});

 private:
  RenderLimits limits_{};
  std::vector<std::uint8_t> scratch_{};
};

struct FrameQueueConfig final {
  std::uint64_t stream_id{};
  std::uint64_t epoch{1};
  std::uint32_t width{};
  std::uint32_t height{};
  std::size_t max_records{262144};
  std::size_t max_frame_bytes{64U * 1024U * 1024U};
};

struct FrameLease final {
  std::uint8_t slot{};
  std::uint64_t generation{};
  std::uint64_t epoch{};
  std::uint64_t frame_id{};
};

struct QueuedFrameView final {
  FrameHeader header{};
  std::span<const DrawRecord> records{};
};

struct AcquireResult final {
  CoreError error{CoreError::None};
  FrameLease lease{};

  [[nodiscard]] bool ok() const noexcept { return error == CoreError::None; }
};

struct ViewResult final {
  CoreError error{CoreError::None};
  QueuedFrameView frame{};

  [[nodiscard]] bool ok() const noexcept { return error == CoreError::None; }
};

// Exactly three owned frame slots. Submit copies projection records, so a
// producer can immediately release its source snapshot without extending any
// simulation-state lifetime into rendering.
class TripleFrameQueue final {
 public:
  static constexpr std::size_t kSlotCount = 3;

  explicit TripleFrameQueue(FrameQueueConfig config);

  [[nodiscard]] CoreError submit(const FrameInput& frame);
  [[nodiscard]] AcquireResult acquire_oldest() noexcept;
  // A returned span is valid only while this exact lease remains acquired.
  // Complete, cancel, or resize invalidates it; reacquire via a fresh token.
  [[nodiscard]] ViewResult view(const FrameLease& lease) const noexcept;
  [[nodiscard]] CoreError complete(const FrameLease& lease) noexcept;
  [[nodiscard]] CoreError cancel(const FrameLease& lease) noexcept;
  [[nodiscard]] CoreError cancel_pending(std::uint64_t epoch,
                                         std::uint64_t frame_id) noexcept;
  [[nodiscard]] CoreError resize(std::uint64_t new_epoch,
                                 std::uint32_t width,
                                 std::uint32_t height) noexcept;
  [[nodiscard]] std::size_t occupied() const noexcept;
  [[nodiscard]] const FrameQueueConfig& config() const noexcept { return config_; }

 private:
  enum class SlotState : std::uint8_t { Free, Ready, Acquired };
  struct Slot final {
    SlotState state{SlotState::Free};
    std::uint64_t generation{1};
    FrameHeader header{};
    std::vector<DrawRecord> records{};
  };

  [[nodiscard]] bool lease_matches(const FrameLease& lease) const noexcept;
  [[nodiscard]] CoreError release(const FrameLease& lease) noexcept;
  [[nodiscard]] CoreError invalidate_slot(Slot& slot) noexcept;

  FrameQueueConfig config_{};
  std::array<Slot, kSlotCount> slots_{};
  std::uint64_t last_submitted_frame_{};
  bool has_submitted_frame_{};
};

}  // namespace latticewake::render::core
