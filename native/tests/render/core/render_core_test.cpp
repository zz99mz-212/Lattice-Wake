#include "render_core.hpp"

#include <array>
#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <vector>

using namespace latticewake::render::core;

namespace {

struct CancelAfter final {
  std::size_t calls{};
  std::size_t cancel_on{};
};

bool cancel_after(void* context) noexcept {
  auto& state = *static_cast<CancelAfter*>(context);
  ++state.calls;
  return state.calls >= state.cancel_on;
}

FrameInput frame(std::uint64_t id,
                 std::uint64_t epoch,
                 std::span<const DrawRecord> records,
                 std::uint32_t width = 4,
                 std::uint32_t height = 3) {
  return FrameInput{FrameHeader{77, epoch, id, width, height, Rgba8{1, 2, 3, 255}},
                    records};
}

void graph_happy_path_and_barriers() {
  const std::array resources{
      ResourceRecord{0, ResourceKind::ImmutableRecords, 128, true, false, false},
      ResourceRecord{1, ResourceKind::Scratch, 256, false, false, true},
      ResourceRecord{2, ResourceKind::Rgba8Image, 256, false, true, false},
  };
  const std::array<PassId, 0> no_dependencies{};
  const std::array p0_declarations{
      DeclaredAccess{0, AccessMode::Read},
      DeclaredAccess{1, AccessMode::Write},
  };
  const std::array p0_commands{
      ResourceCommand{0, CommandKind::Read},
      ResourceCommand{1, CommandKind::Write},
  };
  const std::array p1_dependencies{PassId{0}};
  const std::array p1_declarations{
      DeclaredAccess{1, AccessMode::ReadWrite},
      DeclaredAccess{2, AccessMode::Write},
  };
  const std::array p1_commands{
      ResourceCommand{1, CommandKind::Read},
      ResourceCommand{2, CommandKind::Write},
      ResourceCommand{1, CommandKind::Release},
  };
  const std::array passes{
      PassRecord{0, no_dependencies, p0_declarations, p0_commands},
      PassRecord{1, p1_dependencies, p1_declarations, p1_commands},
  };
  const GraphCompileResult compiled = compile_graph(resources, passes);
  assert(compiled.ok());
  assert((compiled.graph.schedule == std::vector<PassId>{0, 1}));
  assert(compiled.graph.lifetimes.size() == 3);
  assert(compiled.graph.lifetimes[1].released_by == 1);
  assert(compiled.graph.barriers.size() == 1);
  assert(compiled.graph.barriers[0].resource == 1);
  assert(compiled.graph.declared_resource_bytes == 640);
}

GraphCompileResult compile_single(std::span<const ResourceRecord> resources,
                                  std::span<const DeclaredAccess> declarations,
                                  std::span<const ResourceCommand> commands,
                                  GraphLimits limits = {}) {
  const std::array<PassId, 0> dependencies{};
  const std::array passes{PassRecord{0, dependencies, declarations, commands}};
  return compile_graph(resources, passes, limits);
}

void graph_negative_controls() {
  const std::array one_external{
      ResourceRecord{0, ResourceKind::ImmutableRecords, 8, true, false, false}};
  const std::array read_decl{DeclaredAccess{0, AccessMode::Read}};
  const std::array write_command{ResourceCommand{0, CommandKind::Write}};
  assert(compile_single(one_external, read_decl, write_command).error ==
         CoreError::UndeclaredAccess);
  const std::array immutable_read_write_decl{
      DeclaredAccess{0, AccessMode::ReadWrite}};
  assert(compile_single(one_external, immutable_read_write_decl, write_command).error ==
         CoreError::UndeclaredAccess);

  const std::array backwards_dependency{PassId{1}};
  const std::array<PassId, 0> no_dependencies{};
  const std::array read_only_command{ResourceCommand{0, CommandKind::Read}};
  const std::array backwards_valid{
      PassRecord{0, backwards_dependency, read_decl, read_only_command},
      PassRecord{1, no_dependencies, read_decl, read_only_command},
  };
  const GraphCompileResult backwards_compiled =
      compile_graph(one_external, backwards_valid);
  assert(backwards_compiled.ok());
  assert((backwards_compiled.graph.schedule == std::vector<PassId>{1, 0}));

  const std::array transient{
      ResourceRecord{0, ResourceKind::Scratch, 8, false, false, true}};
  const std::array write_decl{DeclaredAccess{0, AccessMode::Write}};
  const std::array read_command{ResourceCommand{0, CommandKind::Read}};
  const std::array honest_read_decl{DeclaredAccess{0, AccessMode::Read}};
  assert(compile_single(transient, honest_read_decl, read_command).error ==
         CoreError::ReadBeforeWrite);

  const std::array write_only{ResourceCommand{0, CommandKind::Write}};
  assert(compile_single(transient, write_decl, write_only).error ==
         CoreError::MissingRelease);

  const std::array release_then_read{
      ResourceCommand{0, CommandKind::Write},
      ResourceCommand{0, CommandKind::Release},
      ResourceCommand{0, CommandKind::Read},
  };
  const std::array read_write_decl{DeclaredAccess{0, AccessMode::ReadWrite}};
  assert(compile_single(transient, read_write_decl, release_then_read).error ==
         CoreError::UseAfterRelease);

  const std::array two_resources{
      ResourceRecord{0, ResourceKind::Scratch, 8, false, false, true},
      ResourceRecord{1, ResourceKind::Scratch, 8, false, false, true},
  };
  const std::array p0_dependency{PassId{1}};
  const std::array p1_dependency{PassId{0}};
  const std::array decl0{DeclaredAccess{0, AccessMode::Write}};
  const std::array decl1{DeclaredAccess{1, AccessMode::Write}};
  const std::array commands0{
      ResourceCommand{0, CommandKind::Write},
      ResourceCommand{0, CommandKind::Release},
  };
  const std::array commands1{
      ResourceCommand{1, CommandKind::Write},
      ResourceCommand{1, CommandKind::Release},
  };
  const std::array cyclic{
      PassRecord{0, p0_dependency, decl0, commands0},
      PassRecord{1, p1_dependency, decl1, commands1},
  };
  assert(compile_graph(two_resources, cyclic).error == CoreError::Cycle);

  GraphLimits tiny{};
  tiny.max_resource_bytes = 4;
  assert(compile_single(transient, write_decl, write_only, tiny).error ==
         CoreError::LimitExceeded);

  const std::size_t more_than_half =
      std::numeric_limits<std::size_t>::max() / 2 + 1;
  const std::array overflow_resources{
      ResourceRecord{0, ResourceKind::Scratch, more_than_half, false, false, true},
      ResourceRecord{1, ResourceKind::Scratch, more_than_half, false, false, true},
  };
  GraphLimits broad{};
  broad.max_resource_bytes = std::numeric_limits<std::size_t>::max();
  broad.max_total_resource_bytes = std::numeric_limits<std::size_t>::max();
  const std::array both_declared{
      DeclaredAccess{0, AccessMode::Write},
      DeclaredAccess{1, AccessMode::Write},
  };
  const std::array both_released{
      ResourceCommand{0, CommandKind::Write},
      ResourceCommand{0, CommandKind::Release},
      ResourceCommand{1, CommandKind::Write},
      ResourceCommand{1, CommandKind::Release},
  };
  assert(compile_single(overflow_resources, both_declared, both_released, broad).error ==
         CoreError::Overflow);
}

void deterministic_offscreen_reference() {
  const std::array records{
      DrawRecord{4, 0, PrimitiveKind::SolidRectangle, -2, -2, 2, 2,
                 Rgba8{10, 20, 30, 255}},
      DrawRecord{9, 1, PrimitiveKind::SolidRectangle, 1, 1, 4, 3,
                 Rgba8{200, 100, 50, 255}},
      DrawRecord{12, 2, PrimitiveKind::SolidRectangle, 8, 8, 9, 9,
                 Rgba8{255, 0, 0, 255}},
  };
  std::array<std::uint8_t, 4 * 3 * 4> pixels{};
  CpuReferenceRenderer renderer{};
  const RenderResult rendered = renderer.render(
      frame(1, 1, records), ImageTarget{pixels.data(), pixels.size(), 16, 4, 3});
  assert(rendered.ok());
  assert(rendered.stats.submitted_records == 3);
  assert(rendered.stats.visible_records == 2);
  assert(rendered.stats.culled_records == 1);
  assert(rendered.stats.shaded_fragments == 10);
  assert(rendered.stats.scratch_bytes == pixels.size());
  assert(rendered.stats.rgba_hash == 0xc4bb5509158f69adULL);

  const auto pixel = [&](std::size_t x, std::size_t y) {
    const std::size_t offset = (y * 4 + x) * 4;
    return Rgba8{pixels[offset], pixels[offset + 1], pixels[offset + 2],
                 pixels[offset + 3]};
  };
  assert(pixel(0, 0) == (Rgba8{10, 20, 30, 255}));
  assert(pixel(1, 1) == (Rgba8{200, 100, 50, 255}));
  assert(pixel(3, 0) == (Rgba8{1, 2, 3, 255}));
}

void renderer_atomic_negatives() {
  const std::array records{
      DrawRecord{1, 0, PrimitiveKind::SolidRectangle, 0, 0, 4, 3,
                 Rgba8{9, 8, 7, 255}}};
  CpuReferenceRenderer renderer{};
  std::array<std::uint8_t, 48> target{};
  target.fill(0xA5);
  const auto original = target;

  CancelAfter cancellation{0, 5};
  const RenderResult cancelled = renderer.render(
      frame(1, 1, records), ImageTarget{target.data(), target.size(), 16, 4, 3},
      CancellationView{cancel_after, &cancellation});
  assert(cancelled.error == CoreError::Cancelled);
  assert(target == original);

  const RenderResult short_output = renderer.render(
      frame(1, 1, records), ImageTarget{target.data(), target.size() - 1, 16, 4, 3});
  assert(short_output.error == CoreError::Overflow);
  assert(target == original);

  const RenderResult stride_overflow = renderer.render(
      frame(1, 1, records),
      ImageTarget{target.data(), std::numeric_limits<std::size_t>::max(),
                  std::numeric_limits<std::size_t>::max(), 4, 3});
  assert(stride_overflow.error == CoreError::Overflow);
  assert(target == original);

  std::array<DrawRecord, 2> aliased_records{
      records[0],
      DrawRecord{2, 1, PrimitiveKind::SolidRectangle, 0, 0, 1, 1,
                 Rgba8{1, 2, 3, 4}},
  };
  auto* aliased = reinterpret_cast<std::uint8_t*>(aliased_records.data());
  const RenderResult overlap = renderer.render(
      frame(1, 1, aliased_records),
      ImageTarget{aliased, sizeof(aliased_records), 16, 4, 3});
  assert(overlap.error == CoreError::OutputOverlap);

  RenderLimits fragment_limited{};
  fragment_limited.max_fragments = 11;
  const std::array two_overdrawn{
      DrawRecord{1, 0, PrimitiveKind::SolidRectangle, 0, 0, 4, 3,
                 Rgba8{1, 1, 1, 255}},
      DrawRecord{2, 1, PrimitiveKind::SolidRectangle, 0, 0, 1, 1,
                 Rgba8{2, 2, 2, 255}},
  };
  CpuReferenceRenderer limited{fragment_limited};
  const RenderResult limited_result = limited.render(
      frame(2, 1, two_overdrawn),
      ImageTarget{target.data(), target.size(), 16, 4, 3});
  assert(limited_result.error == CoreError::LimitExceeded);
  assert(target == original);
}

void triple_queue_contract() {
  TripleFrameQueue queue{FrameQueueConfig{77, 5, 4, 3, 8, 4096}};
  std::array records{
      DrawRecord{1, 0, PrimitiveKind::SolidRectangle, 0, 0, 1, 1,
                 Rgba8{1, 2, 3, 4}}};
  assert(queue.submit(frame(10, 5, records)) == CoreError::None);
  records[0].color = Rgba8{99, 99, 99, 99};
  assert(queue.submit(frame(11, 5, records)) == CoreError::None);
  assert(queue.submit(frame(12, 5, records)) == CoreError::None);
  assert(queue.occupied() == 3);
  assert(queue.submit(frame(13, 5, records)) == CoreError::Backpressure);

  const AcquireResult first = queue.acquire_oldest();
  assert(first.ok());
  assert(first.lease.frame_id == 10);
  const ViewResult first_view = queue.view(first.lease);
  assert(first_view.ok());
  assert(first_view.frame.records.size() == 1);
  assert(first_view.frame.records[0].color == (Rgba8{1, 2, 3, 4}));
  assert(queue.complete(first.lease) == CoreError::None);
  assert(queue.view(first.lease).error == CoreError::StaleLease);
  assert(queue.complete(first.lease) == CoreError::StaleLease);
  assert(queue.submit(frame(13, 5, records)) == CoreError::None);
  assert(queue.submit(frame(13, 5, records)) == CoreError::StaleFrame);
  assert(queue.cancel_pending(5, 12) == CoreError::None);
  assert(queue.cancel_pending(5, 12) == CoreError::StaleFrame);

  const AcquireResult second = queue.acquire_oldest();
  assert(second.ok() && second.lease.frame_id == 11);
  assert(queue.resize(6, 8, 6) == CoreError::None);
  assert(queue.occupied() == 0);
  assert(queue.view(second.lease).error == CoreError::StaleLease);
  assert(queue.submit(frame(14, 5, records)) == CoreError::StaleFrame);
  assert(queue.submit(frame(1, 6, records, 8, 6)) == CoreError::None);
  const AcquireResult resized = queue.acquire_oldest();
  assert(resized.ok());
  assert(queue.cancel(resized.lease) == CoreError::None);
  assert(queue.occupied() == 0);
}

}  // namespace

int main() {
  graph_happy_path_and_barriers();
  graph_negative_controls();
  deterministic_offscreen_reference();
  renderer_atomic_negatives();
  triple_queue_contract();
  std::cout << "render core contract tests passed\n";
  return 0;
}
