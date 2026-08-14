#pragma once

#include "render/backends/vulkan/v1/scene_packet_backend_v1.hpp"
#include "render/core/render_graph_v2.hpp"
#include "render/core/scene_packet_v1.hpp"
#include "render/scene3d/scene3d_renderer.hpp"

#include <cstdint>
#include <memory>

namespace latticewake::render::scene3d::gpu::v1 {

inline constexpr std::uint32_t kScene3dGpuAdapterContractVersionV1 = 1;

// This is a presentation-path result.  It deliberately does not reuse
// backend errors as game or simulation errors: a device rejection changes
// only where the immutable projection is presented.
enum class AdapterErrorV1 : std::uint8_t {
  None = 0,
  InvalidSubmission,
  PacketProjectionMismatch,
  CameraBindingMismatch,
  GraphBindingMismatch,
  UnsupportedGraph,
  PublicGrammarParityUnavailable,
  MissingCpuFallbackTarget,
  CpuFallbackRejected,
  GpuImageUnavailable,
};

enum class RenderPathV1 : std::uint8_t {
  CpuFallback = 0,
  GpuPrimary,
};

// A committed CPU frame remains successful even when the optional GPU path is
// unavailable.  Keeping this separate from AdapterErrorV1 avoids collapsing a
// device loss into a generic presentation failure or turning a usable CPU
// frame into an error merely because it was deliberately degraded.
enum class FallbackReasonV1 : std::uint8_t {
  None = 0,
  InvalidSubmission,
  PacketProjectionMismatch,
  CameraBindingMismatch,
  GraphBindingMismatch,
  UnsupportedGraph,
  PublicGrammarParityUnavailable,
  BackendUnavailable,
  Cancelled,
  DeviceLost,
  DeadlineExceeded,
  Backpressure,
  StaleFrame,
  AcceleratorRejected,
  AcceleratorFailure,
  GpuImageUnavailable,
  MissingCpuFallbackTarget,
};

// The current ScenePacket Vulkan shader is a procedural coverage proof.  It
// does not implement the full public Scene3D grammar (checker background,
// depth, silhouettes, accents, patterns, particles, and overlap telemetry).
// Therefore no adapter instance may silently call it GPU-primary.  This
// source-local admission constant is intentionally not caller-settable; it
// can become true only when a later owned shader/renderer lane supplies an
// independently verified exact grammar fixture and updates this contract.
inline constexpr bool kPublicGrammarParityAdmittedV1 = false;

enum class CompletionModeV1 : std::uint8_t {
  ProducerWaited = 0,
  ExternalSemaphore = 1,
};

enum class QueueOwnershipV1 : std::uint8_t {
  ProducerExclusive = 0,
  Concurrent = 1,
  ExternalTransferRequired = 2,
};

// A value-only handoff to the presentation adapter.  It carries no backend
// pointer, release callback, allocator, or lifetime authority.  The adapter
// that created the ticket remains the sole owner of the image lease and must
// receive the matching AdapterReceiptV1 in release_gpu_frame().  The current
// backend synchronously waits its producer queue, so the semaphore is zero
// and presentation can treat the image as ready immediately.  The explicit
// fields prevent a future asynchronous backend from silently omitting its
// wait/ownership contract.
struct PresentationCompletionTicketV1 final {
  std::uint32_t contract_version{kScene3dGpuAdapterContractVersionV1};
  std::uint64_t source_generation{};
  std::uint64_t frame_id{};
  std::uint64_t device_generation{};
  std::uintptr_t source_image{};
  std::uintptr_t source_image_view{};
  std::uintptr_t completion_semaphore{};
  std::uint32_t source_format{};
  std::uint32_t source_layout{};
  std::uint32_t width{};
  std::uint32_t height{};
  std::uint32_t producer_queue_family{UINT32_MAX};
  CompletionModeV1 completion_mode{CompletionModeV1::ProducerWaited};
  QueueOwnershipV1 queue_ownership{QueueOwnershipV1::ProducerExclusive};
  bool ready{};
  bool external_wait_required{};

  [[nodiscard]] bool valid() const noexcept {
    return contract_version == kScene3dGpuAdapterContractVersionV1 &&
           source_generation != 0 && frame_id != 0 &&
           device_generation != 0 && source_image != 0 &&
           source_image_view != 0 && width != 0 && height != 0 && ready &&
           producer_queue_family != UINT32_MAX &&
           ((completion_mode == CompletionModeV1::ProducerWaited &&
             completion_semaphore == 0 && !external_wait_required) ||
            (completion_mode == CompletionModeV1::ExternalSemaphore &&
             completion_semaphore != 0 && external_wait_required));
  }
};

// All pointers are borrowed for one synchronous call.  The owner must keep
// the immutable projection, packet, and graph alive until submit() returns.
// The adapter never stores or mutates any of them.  Preparing a packet and
// compiling a graph happen outside the steady-state GPU submission path;
// consequently submit() performs no C++ allocation and no packet readback.
struct PreparedFrameV1 final {
  const Scene3dFrameV1* projection{};
  const core::ScenePacketV1* packet{};
  const core::ExecutableGraphV2* graph{};
  ResolutionTier tier{ResolutionTier::Performance};
  Camera3d camera{};
  std::uint64_t frame_id{};
  // These are preparation-time bindings.  submit() recomputes every digest
  // from the borrowed immutable values and rejects a stale/swapped object;
  // no metadata-only camera or graph comparison is sufficient.
  std::uint64_t projection_digest{};
  std::uint64_t packet_digest{};
  std::uint64_t graph_digest{};
  std::uint64_t camera_digest{};
};

struct AdapterReceiptV1 final {
  AdapterErrorV1 error{AdapterErrorV1::None};
  // A degraded CPU frame is still a successful presentation.  This optional
  // field records why the GPU candidate was not used without turning an
  // otherwise committed CPU frame into a gameplay/render failure.
  FallbackReasonV1 fallback_reason{FallbackReasonV1::None};
  RenderPathV1 path{RenderPathV1::CpuFallback};
  Scene3dReceipt cpu_receipt{};
  backends::vulkan::v1::BackendErrorV1 accelerator_error{
      backends::vulkan::v1::BackendErrorV1::None};
  backends::vulkan::v1::FrameReceiptV1 accelerator_frame{};
  backends::vulkan::v1::PublishedImageV1 gpu_image{};
  PresentationCompletionTicketV1 presentation_ticket{};
  bool committed{};
  bool target_written{};
  bool gpu_lease_active{};
  bool steady_state_allocation_free{};
  bool steady_state_readback_free{};

  [[nodiscard]] bool ok() const noexcept {
    return error == AdapterErrorV1::None && committed;
  }
  [[nodiscard]] bool gpu_primary() const noexcept {
    return path == RenderPathV1::GpuPrimary && committed &&
           presentation_ticket.valid();
  }
};

// Stable, endian-independent preparation digests.  The packet and graph
// digests include all admitted fields, not merely the producer metadata or
// plan_hash.  A zero result means the object is structurally malformed or
// exceeds the bounded contract and is never admissible for GPU submission.
[[nodiscard]] std::uint64_t projection_digest_v1(
    const Scene3dFrameV1& projection) noexcept;
[[nodiscard]] std::uint64_t packet_digest_v1(
    const core::ScenePacketV1& packet) noexcept;
[[nodiscard]] std::uint64_t executable_graph_digest_v1(
    const core::ExecutableGraphV2& graph) noexcept;
[[nodiscard]] std::uint64_t camera_digest_v1(
    const Camera3d& camera) noexcept;

// The backend records one compute dispatch over one persistent input storage
// buffer and one persistent RGBA output image.  Its public graph value omits
// the original resource/use declarations, so this adapter admits only the
// exact canonical one-pass/two-resource representation below.  Any other
// schedule, lifetime, barrier, or byte plan is rejected before Vulkan submit;
// a plan_hash alone is never treated as execution evidence.
[[nodiscard]] bool executable_graph_is_represented_v1(
    const core::ScenePacketV1& packet,
    const core::ExecutableGraphV2& graph) noexcept;

[[nodiscard]] FallbackReasonV1 fallback_reason_for_backend_error_v1(
    backends::vulkan::v1::BackendErrorV1 error) noexcept;

// A persistent GPU backend is optional.  Ownership is transferred to this
// adapter so backend lifetime and image leases share one generation.  Passing
// a null or non-ready backend is legal and selects CPU fallback per call.
class Scene3dGpuAdapterV1 final {
 public:
  explicit Scene3dGpuAdapterV1(
      std::unique_ptr<backends::vulkan::v1::ScenePacketBackendV1> backend =
          {}) noexcept;
  ~Scene3dGpuAdapterV1();

  Scene3dGpuAdapterV1(const Scene3dGpuAdapterV1&) = delete;
  Scene3dGpuAdapterV1& operator=(const Scene3dGpuAdapterV1&) = delete;
  Scene3dGpuAdapterV1(Scene3dGpuAdapterV1&&) = delete;
  Scene3dGpuAdapterV1& operator=(Scene3dGpuAdapterV1&&) = delete;

  [[nodiscard]] bool gpu_ready() const noexcept;
  [[nodiscard]] backends::vulkan::v1::BackendErrorV1 gpu_initialization_error()
      const noexcept;
  [[nodiscard]] const backends::vulkan::v1::BackendReceiptV1& gpu_receipt()
      const noexcept;
  [[nodiscard]] bool public_grammar_parity_admitted() const noexcept {
    return kPublicGrammarParityAdmittedV1;
  }

  // On GpuPrimary, fallback_target may be null because the caller consumes
  // the returned opaque image through the presentation adapter.  If the GPU
  // path rejects, a non-null target is required and is committed only by the
  // CPU renderer after its final cancellation check.  No GPU output is copied
  // to host memory here.
  [[nodiscard]] AdapterReceiptV1 submit(
      const PreparedFrameV1& frame, Scene3dTarget* fallback_target,
      CancellationView cancellation = {}) noexcept;

  // Convenience form for callers already using the public Scene3D frame
  // contract.  It only assembles borrowed references; packet preparation and
  // graph compilation remain outside this call.
  [[nodiscard]] AdapterReceiptV1 submit(
      const Scene3dFrameV1& projection, const core::ScenePacketV1& packet,
      const core::ExecutableGraphV2& graph, ResolutionTier tier,
      const Camera3d& camera, std::uint64_t frame_id,
      Scene3dTarget* fallback_target,
      CancellationView cancellation = {}) noexcept {
    return submit(PreparedFrameV1{.projection = &projection,
                                  .packet = &packet,
                                  .graph = &graph,
                                  .tier = tier,
                                  .camera = camera,
                                  .frame_id = frame_id,
                                  .projection_digest =
                                      projection_digest_v1(projection),
                                  .packet_digest = packet_digest_v1(packet),
                                  .graph_digest =
                                      executable_graph_digest_v1(graph),
                                  .camera_digest = camera_digest_v1(camera)},
                  fallback_target, cancellation);
  }

  // Releases exactly the GPU image lease returned by a successful submit.
  // The receipt is not reusable after release.  CPU fallback receipts are
  // harmlessly rejected with StaleFrame by the underlying backend.
  [[nodiscard]] backends::vulkan::v1::BackendErrorV1 release_gpu_frame(
      const AdapterReceiptV1& receipt) noexcept;

 private:
  [[nodiscard]] AdapterReceiptV1 cpu_fallback(
      const PreparedFrameV1& frame, Scene3dTarget* fallback_target,
      AdapterReceiptV1 result, CancellationView cancellation) noexcept;
  [[nodiscard]] static Scene3dStats packet_stats(
      const core::ScenePacketV1& packet, ResolutionTier tier) noexcept;

  std::unique_ptr<backends::vulkan::v1::ScenePacketBackendV1> backend_{};
  CpuScene3dRenderer cpu_{};
};

}  // namespace latticewake::render::scene3d::gpu::v1
