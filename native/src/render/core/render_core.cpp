#include "render_core.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace latticewake::render::core {
namespace {

template <typename T>
[[nodiscard]] bool checked_add(T left, T right, T& result) noexcept {
  static_assert(std::is_unsigned_v<T>);
  if (right > std::numeric_limits<T>::max() - left) {
    return false;
  }
  result = static_cast<T>(left + right);
  return true;
}

template <typename T>
[[nodiscard]] bool checked_multiply(T left, T right, T& result) noexcept {
  static_assert(std::is_unsigned_v<T>);
  if (left != 0 && right > std::numeric_limits<T>::max() / left) {
    return false;
  }
  result = static_cast<T>(left * right);
  return true;
}

[[nodiscard]] bool mode_permits(AccessMode mode, CommandKind command) noexcept {
  switch (command) {
    case CommandKind::Read:
      return mode == AccessMode::Read || mode == AccessMode::ReadWrite;
    case CommandKind::Write:
    case CommandKind::Release:
      return mode == AccessMode::Write || mode == AccessMode::ReadWrite;
  }
  return false;
}

[[nodiscard]] AccessMode command_access(CommandKind command) noexcept {
  return command == CommandKind::Read ? AccessMode::Read : AccessMode::Write;
}

[[nodiscard]] bool writes(AccessMode access) noexcept {
  return access == AccessMode::Write || access == AccessMode::ReadWrite;
}

[[nodiscard]] bool canonical_draw_order(std::span<const DrawRecord> records) noexcept {
  for (std::size_t index = 1; index < records.size(); ++index) {
    const DrawRecord& previous = records[index - 1];
    const DrawRecord& current = records[index];
    if (previous.layer > current.layer ||
        (previous.layer == current.layer && previous.stable_id >= current.stable_id)) {
      return false;
    }
  }
  return true;
}

[[nodiscard]] bool ranges_overlap(const void* left,
                                  std::size_t left_size,
                                  const void* right,
                                  std::size_t right_size) noexcept {
  if (left_size == 0 || right_size == 0) {
    return false;
  }
  const auto left_start = reinterpret_cast<std::uintptr_t>(left);
  const auto right_start = reinterpret_cast<std::uintptr_t>(right);
  std::uintptr_t left_end{};
  std::uintptr_t right_end{};
  if (!checked_add(left_start, left_size, left_end) ||
      !checked_add(right_start, right_size, right_end)) {
    return true;
  }
  return left_start < right_end && right_start < left_end;
}

[[nodiscard]] std::uint64_t fnv1a64(std::span<const std::uint8_t> bytes) noexcept {
  std::uint64_t hash = 14695981039346656037ULL;
  for (std::uint8_t byte : bytes) {
    hash ^= byte;
    hash *= 1099511628211ULL;
  }
  return hash;
}

[[nodiscard]] CoreError validate_frame_shape(const FrameInput& frame,
                                             const RenderLimits& limits,
                                             std::size_t& row_bytes,
                                             std::size_t& pixel_count,
                                             std::size_t& scratch_bytes) noexcept {
  if (frame.header.width == 0 || frame.header.height == 0 ||
      frame.header.width > limits.max_width || frame.header.height > limits.max_height) {
    return CoreError::InvalidArgument;
  }
  if (frame.records.size() > limits.max_records) {
    return CoreError::LimitExceeded;
  }
  if (!canonical_draw_order(frame.records)) {
    return CoreError::NonCanonicalInput;
  }
  const std::size_t width = frame.header.width;
  const std::size_t height = frame.header.height;
  if (!checked_multiply(width, std::size_t{4}, row_bytes) ||
      !checked_multiply(width, height, pixel_count) ||
      !checked_multiply(pixel_count, std::size_t{4}, scratch_bytes)) {
    return CoreError::Overflow;
  }
  if (pixel_count > limits.max_pixels || scratch_bytes > limits.max_scratch_bytes) {
    return CoreError::LimitExceeded;
  }
  return CoreError::None;
}

}  // namespace

GraphCompileResult compile_graph(std::span<const ResourceRecord> resources,
                                 std::span<const PassRecord> passes,
                                 const GraphLimits& limits) {
  GraphCompileResult result{};
  if (resources.empty() || passes.empty()) {
    result.error = CoreError::InvalidArgument;
    return result;
  }
  if (resources.size() > std::numeric_limits<ResourceId>::max() ||
      passes.size() > std::numeric_limits<PassId>::max()) {
    result.error = CoreError::LimitExceeded;
    return result;
  }
  if (resources.size() > limits.max_resources || passes.size() > limits.max_passes) {
    result.error = CoreError::LimitExceeded;
    return result;
  }

  std::size_t total_bytes{};
  for (std::size_t index = 0; index < resources.size(); ++index) {
    const ResourceRecord& resource = resources[index];
    if (resource.id != index) {
      result.error = CoreError::NonCanonicalInput;
      return result;
    }
    if (resource.byte_size == 0) {
      result.error = CoreError::InvalidArgument;
      return result;
    }
    if (resource.byte_size > limits.max_resource_bytes) {
      result.error = CoreError::LimitExceeded;
      return result;
    }
    if (!checked_add(total_bytes, resource.byte_size, total_bytes)) {
      result.error = CoreError::Overflow;
      return result;
    }
    if (total_bytes > limits.max_total_resource_bytes) {
      result.error = CoreError::LimitExceeded;
      return result;
    }
    if ((resource.external_input || resource.external_output) && resource.transient) {
      result.error = CoreError::InvalidArgument;
      return result;
    }
  }

  std::size_t total_declarations{};
  std::size_t total_commands{};
  std::size_t total_edges{};
  std::vector<std::vector<PassId>> outgoing(passes.size());
  std::vector<std::size_t> indegree(passes.size());
  std::vector<std::optional<PassId>> declaration_owner(resources.size());
  std::vector<AccessMode> declaration_mode(resources.size());
  std::vector<std::size_t> declaration_position(resources.size());

  const auto add_edge = [&](PassId source, PassId destination) -> bool {
    if (total_edges == limits.max_edges) {
      return false;
    }
    outgoing[source].push_back(destination);
    ++indegree[destination];
    ++total_edges;
    return true;
  };

  for (std::size_t pass_index = 0; pass_index < passes.size(); ++pass_index) {
    const PassRecord& pass = passes[pass_index];
    if (pass.id != pass_index) {
      result.error = CoreError::NonCanonicalInput;
      return result;
    }
    if (!checked_add(total_declarations, pass.declarations.size(), total_declarations) ||
        !checked_add(total_commands, pass.commands.size(), total_commands)) {
      result.error = CoreError::Overflow;
      return result;
    }
    if (total_declarations > limits.max_declarations ||
        total_commands > limits.max_commands) {
      result.error = CoreError::LimitExceeded;
      return result;
    }

    PassId previous_dependency{};
    bool have_dependency{};
    for (PassId dependency : pass.dependencies) {
      if (dependency >= passes.size()) {
        result.error = CoreError::UnknownPass;
        return result;
      }
      if (dependency == pass.id) {
        result.error = CoreError::Cycle;
        return result;
      }
      if (have_dependency && dependency <= previous_dependency) {
        result.error = CoreError::NonCanonicalInput;
        return result;
      }
      previous_dependency = dependency;
      have_dependency = true;
      if (!add_edge(dependency, pass.id)) {
        result.error = CoreError::LimitExceeded;
        return result;
      }
    }

    ResourceId previous_resource{};
    bool have_resource{};
    std::vector<bool> declaration_used(pass.declarations.size());
    for (std::size_t declaration_index = 0;
         declaration_index < pass.declarations.size(); ++declaration_index) {
      const DeclaredAccess& declaration = pass.declarations[declaration_index];
      if (declaration.resource >= resources.size()) {
        result.error = CoreError::UnknownResource;
        return result;
      }
      if (resources[declaration.resource].kind == ResourceKind::ImmutableRecords &&
          declaration.mode != AccessMode::Read) {
        result.error = CoreError::UndeclaredAccess;
        return result;
      }
      if (have_resource && declaration.resource <= previous_resource) {
        result.error = CoreError::NonCanonicalInput;
        return result;
      }
      previous_resource = declaration.resource;
      have_resource = true;
      declaration_owner[declaration.resource] = pass.id;
      declaration_mode[declaration.resource] = declaration.mode;
      declaration_position[declaration.resource] = declaration_index;
    }

    for (const ResourceCommand& command : pass.commands) {
      if (command.resource >= resources.size()) {
        result.error = CoreError::UnknownResource;
        return result;
      }
      if (!declaration_owner[command.resource].has_value() ||
          *declaration_owner[command.resource] != pass.id ||
          !mode_permits(declaration_mode[command.resource], command.kind)) {
        result.error = CoreError::UndeclaredAccess;
        return result;
      }
      declaration_used[declaration_position[command.resource]] = true;
    }
    if (std::find(declaration_used.begin(), declaration_used.end(), false) !=
        declaration_used.end()) {
      result.error = CoreError::UndeclaredAccess;
      return result;
    }
  }

  std::vector<PassId> ready{};
  ready.reserve(passes.size());
  for (PassId pass = 0; pass < passes.size(); ++pass) {
    if (indegree[pass] == 0) {
      ready.push_back(pass);
    }
  }
  std::size_t ready_cursor{};
  result.graph.schedule.reserve(passes.size());
  while (ready_cursor < ready.size()) {
    const PassId pass = ready[ready_cursor++];
    result.graph.schedule.push_back(pass);
    for (PassId successor : outgoing[pass]) {
      if (--indegree[successor] == 0) {
        ready.push_back(successor);
      }
    }
  }
  if (result.graph.schedule.size() != passes.size()) {
    result.error = CoreError::Cycle;
    result.graph = {};
    return result;
  }

  // Serialize shared-resource consumers in the already valid explicit-DAG
  // order. Building these chains in source declaration order would introduce
  // false cycles when a lower id legitimately depends on a higher id.
  std::vector<std::optional<PassId>> previous_resource_user(resources.size());
  for (PassId pass_id : result.graph.schedule) {
    for (const DeclaredAccess& declaration : passes[pass_id].declarations) {
      if (previous_resource_user[declaration.resource].has_value() &&
          *previous_resource_user[declaration.resource] != pass_id) {
        if (total_edges == limits.max_edges) {
          result.error = CoreError::LimitExceeded;
          result.graph = {};
          return result;
        }
        ++total_edges;
      }
      previous_resource_user[declaration.resource] = pass_id;
    }
  }

  struct RuntimeResource final {
    bool initialized{};
    bool released{};
    bool seen{};
    bool written{};
    PassId first{};
    PassId last{};
    std::optional<PassId> released_by{};
    std::optional<PassId> previous_pass{};
    AccessMode previous_access{AccessMode::Read};
  };
  std::vector<RuntimeResource> runtime(resources.size());
  for (std::size_t index = 0; index < resources.size(); ++index) {
    runtime[index].initialized = resources[index].external_input;
  }

  for (PassId pass_id : result.graph.schedule) {
    const PassRecord& pass = passes[pass_id];
    for (const ResourceCommand& command : pass.commands) {
      RuntimeResource& state = runtime[command.resource];
      const ResourceRecord& resource = resources[command.resource];
      if (state.released) {
        result.error = CoreError::UseAfterRelease;
        result.graph = {};
        return result;
      }
      if (command.kind == CommandKind::Read && !state.initialized) {
        result.error = CoreError::ReadBeforeWrite;
        result.graph = {};
        return result;
      }
      const AccessMode access = command_access(command.kind);
      if (state.previous_pass.has_value() && *state.previous_pass != pass_id &&
          (writes(state.previous_access) || writes(access))) {
        if (result.graph.barriers.size() == limits.max_barriers) {
          result.error = CoreError::LimitExceeded;
          result.graph = {};
          return result;
        }
        result.graph.barriers.push_back(
            ResourceBarrier{command.resource, pass_id, state.previous_access, access});
      }
      if (!state.seen) {
        state.first = pass_id;
        state.seen = true;
      }
      state.last = pass_id;
      state.previous_pass = pass_id;
      state.previous_access = access;
      if (command.kind == CommandKind::Write) {
        state.initialized = true;
        state.written = true;
      } else if (command.kind == CommandKind::Release) {
        if (!state.initialized || resource.external_output) {
          result.error = state.initialized ? CoreError::InvalidArgument
                                           : CoreError::ReadBeforeWrite;
          result.graph = {};
          return result;
        }
        state.released = true;
        state.released_by = pass_id;
      }
    }
  }

  result.graph.lifetimes.reserve(resources.size());
  for (std::size_t index = 0; index < resources.size(); ++index) {
    const ResourceRecord& resource = resources[index];
    const RuntimeResource& state = runtime[index];
    if (!state.seen) {
      result.error = CoreError::InvalidArgument;
      result.graph = {};
      return result;
    }
    if (resource.transient && !state.released) {
      result.error = CoreError::MissingRelease;
      result.graph = {};
      return result;
    }
    if (resource.external_output && !state.written) {
      result.error = CoreError::MissingOutputWrite;
      result.graph = {};
      return result;
    }
    result.graph.lifetimes.push_back(
        ResourceLifetime{resource.id, state.first, state.last, state.released_by});
  }
  result.graph.declared_resource_bytes = total_bytes;
  return result;
}

RenderResult CpuReferenceRenderer::render(const FrameInput& frame,
                                          const ImageTarget& target,
                                          CancellationView cancellation) {
  RenderResult result{};
  std::size_t row_bytes{};
  std::size_t pixel_count{};
  std::size_t scratch_bytes{};
  result.error = validate_frame_shape(frame, limits_, row_bytes, pixel_count, scratch_bytes);
  if (result.error != CoreError::None) {
    return result;
  }
  if (target.width != frame.header.width || target.height != frame.header.height ||
      target.rgba == nullptr || target.row_stride < row_bytes) {
    result.error = CoreError::InvalidArgument;
    return result;
  }
  std::size_t target_span{};
  std::size_t preceding_rows{};
  if (!checked_multiply(static_cast<std::size_t>(target.height - 1), target.row_stride,
                        preceding_rows) ||
      !checked_add(preceding_rows, row_bytes, target_span)) {
    result.error = CoreError::Overflow;
    return result;
  }
  if (target.byte_length < target_span) {
    result.error = CoreError::Overflow;
    return result;
  }
  std::uintptr_t target_end{};
  if (!checked_add(reinterpret_cast<std::uintptr_t>(target.rgba), target_span,
                   target_end)) {
    result.error = CoreError::Overflow;
    return result;
  }
  std::size_t record_bytes{};
  if (!checked_multiply(frame.records.size(), sizeof(DrawRecord), record_bytes)) {
    result.error = CoreError::Overflow;
    return result;
  }
  if (record_bytes != 0) {
    std::uintptr_t record_end{};
    if (!checked_add(reinterpret_cast<std::uintptr_t>(frame.records.data()),
                     record_bytes, record_end)) {
      result.error = CoreError::Overflow;
      return result;
    }
  }
  if (ranges_overlap(target.rgba, target_span, frame.records.data(), record_bytes)) {
    result.error = CoreError::OutputOverlap;
    return result;
  }
  if (cancellation.cancelled()) {
    result.error = CoreError::Cancelled;
    return result;
  }

  try {
    scratch_.resize(scratch_bytes);
  } catch (const std::bad_alloc&) {
    result.error = CoreError::LimitExceeded;
    return result;
  } catch (const std::length_error&) {
    result.error = CoreError::LimitExceeded;
    return result;
  }
  result.stats.submitted_records = frame.records.size();
  result.stats.scratch_bytes = scratch_bytes;

  for (std::size_t pixel = 0; pixel < pixel_count; ++pixel) {
    const std::size_t offset = pixel * 4;
    scratch_[offset] = frame.header.clear.r;
    scratch_[offset + 1] = frame.header.clear.g;
    scratch_[offset + 2] = frame.header.clear.b;
    scratch_[offset + 3] = frame.header.clear.a;
  }

  std::size_t fragments{};
  const std::int64_t width = frame.header.width;
  const std::int64_t height = frame.header.height;
  for (const DrawRecord& record : frame.records) {
    if (cancellation.cancelled()) {
      result.error = CoreError::Cancelled;
      result.stats = {};
      return result;
    }
    if (record.kind != PrimitiveKind::SolidRectangle || record.x0 >= record.x1 ||
        record.y0 >= record.y1) {
      result.error = CoreError::InvalidArgument;
      result.stats = {};
      return result;
    }
    const std::int64_t x0 = std::max<std::int64_t>(0, record.x0);
    const std::int64_t y0 = std::max<std::int64_t>(0, record.y0);
    const std::int64_t x1 = std::min<std::int64_t>(width, record.x1);
    const std::int64_t y1 = std::min<std::int64_t>(height, record.y1);
    if (x0 >= x1 || y0 >= y1) {
      ++result.stats.culled_records;
      continue;
    }
    ++result.stats.visible_records;
    std::size_t area{};
    if (!checked_multiply(static_cast<std::size_t>(x1 - x0),
                          static_cast<std::size_t>(y1 - y0), area) ||
        !checked_add(fragments, area, fragments)) {
      result.error = CoreError::Overflow;
      result.stats = {};
      return result;
    }
    if (fragments > limits_.max_fragments) {
      result.error = CoreError::LimitExceeded;
      result.stats = {};
      return result;
    }
    for (std::int64_t y = y0; y < y1; ++y) {
      if (cancellation.cancelled()) {
        result.error = CoreError::Cancelled;
        result.stats = {};
        return result;
      }
      for (std::int64_t x = x0; x < x1; ++x) {
        const std::size_t offset =
            (static_cast<std::size_t>(y) * frame.header.width +
             static_cast<std::size_t>(x)) * 4;
        scratch_[offset] = record.color.r;
        scratch_[offset + 1] = record.color.g;
        scratch_[offset + 2] = record.color.b;
        scratch_[offset + 3] = record.color.a;
      }
    }
  }
  result.stats.shaded_fragments = fragments;
  result.stats.rgba_hash = fnv1a64(scratch_);

  if (cancellation.cancelled()) {
    result.error = CoreError::Cancelled;
    result.stats = {};
    return result;
  }
  for (std::size_t row = 0; row < frame.header.height; ++row) {
    std::memcpy(target.rgba + row * target.row_stride,
                scratch_.data() + row * row_bytes, row_bytes);
  }
  return result;
}

TripleFrameQueue::TripleFrameQueue(FrameQueueConfig config) : config_(config) {}

CoreError TripleFrameQueue::submit(const FrameInput& frame) {
  if (config_.width == 0 || config_.height == 0 || config_.max_records == 0 ||
      config_.max_frame_bytes == 0 || frame.header.stream_id != config_.stream_id) {
    return CoreError::InvalidArgument;
  }
  if (frame.header.epoch != config_.epoch) {
    return CoreError::StaleFrame;
  }
  if (frame.header.width != config_.width || frame.header.height != config_.height) {
    return CoreError::InvalidArgument;
  }
  if (frame.records.size() > config_.max_records) {
    return CoreError::LimitExceeded;
  }
  std::size_t frame_bytes{};
  if (!checked_multiply(frame.records.size(), sizeof(DrawRecord), frame_bytes)) {
    return CoreError::Overflow;
  }
  if (frame_bytes > config_.max_frame_bytes) {
    return CoreError::LimitExceeded;
  }
  if (!canonical_draw_order(frame.records)) {
    return CoreError::NonCanonicalInput;
  }
  if (has_submitted_frame_ && frame.header.frame_id <= last_submitted_frame_) {
    return CoreError::StaleFrame;
  }
  const auto free_slot = std::find_if(slots_.begin(), slots_.end(), [](const Slot& slot) {
    return slot.state == SlotState::Free;
  });
  if (free_slot == slots_.end()) {
    return CoreError::Backpressure;
  }

  std::vector<DrawRecord> copied{};
  try {
    copied.assign(frame.records.begin(), frame.records.end());
  } catch (const std::bad_alloc&) {
    return CoreError::LimitExceeded;
  } catch (const std::length_error&) {
    return CoreError::LimitExceeded;
  }
  free_slot->header = frame.header;
  free_slot->records = std::move(copied);
  free_slot->state = SlotState::Ready;
  last_submitted_frame_ = frame.header.frame_id;
  has_submitted_frame_ = true;
  return CoreError::None;
}

AcquireResult TripleFrameQueue::acquire_oldest() noexcept {
  std::optional<std::size_t> oldest{};
  for (std::size_t index = 0; index < slots_.size(); ++index) {
    if (slots_[index].state != SlotState::Ready) {
      continue;
    }
    if (!oldest.has_value() ||
        slots_[index].header.frame_id < slots_[*oldest].header.frame_id) {
      oldest = index;
    }
  }
  if (!oldest.has_value()) {
    return AcquireResult{CoreError::QueueEmpty, {}};
  }
  Slot& slot = slots_[*oldest];
  slot.state = SlotState::Acquired;
  return AcquireResult{
      CoreError::None,
      FrameLease{static_cast<std::uint8_t>(*oldest), slot.generation,
                 slot.header.epoch, slot.header.frame_id}};
}

bool TripleFrameQueue::lease_matches(const FrameLease& lease) const noexcept {
  if (lease.slot >= slots_.size()) {
    return false;
  }
  const Slot& slot = slots_[lease.slot];
  return slot.state == SlotState::Acquired && slot.generation == lease.generation &&
         slot.header.epoch == lease.epoch && slot.header.frame_id == lease.frame_id;
}

ViewResult TripleFrameQueue::view(const FrameLease& lease) const noexcept {
  if (!lease_matches(lease)) {
    return ViewResult{CoreError::StaleLease, {}};
  }
  const Slot& slot = slots_[lease.slot];
  return ViewResult{CoreError::None, QueuedFrameView{slot.header, slot.records}};
}

CoreError TripleFrameQueue::release(const FrameLease& lease) noexcept {
  if (!lease_matches(lease)) {
    return CoreError::StaleLease;
  }
  return invalidate_slot(slots_[lease.slot]);
}

CoreError TripleFrameQueue::invalidate_slot(Slot& slot) noexcept {
  if (slot.generation == std::numeric_limits<std::uint64_t>::max()) {
    return CoreError::Overflow;
  }
  slot.state = SlotState::Free;
  ++slot.generation;
  slot.records.clear();
  return CoreError::None;
}

CoreError TripleFrameQueue::complete(const FrameLease& lease) noexcept {
  return release(lease);
}

CoreError TripleFrameQueue::cancel(const FrameLease& lease) noexcept {
  return release(lease);
}

CoreError TripleFrameQueue::cancel_pending(std::uint64_t epoch,
                                           std::uint64_t frame_id) noexcept {
  for (Slot& slot : slots_) {
    if (slot.state == SlotState::Ready && slot.header.epoch == epoch &&
        slot.header.frame_id == frame_id) {
      return invalidate_slot(slot);
    }
  }
  return CoreError::StaleFrame;
}

CoreError TripleFrameQueue::resize(std::uint64_t new_epoch,
                                   std::uint32_t width,
                                   std::uint32_t height) noexcept {
  if (new_epoch <= config_.epoch) {
    return CoreError::StaleFrame;
  }
  if (width == 0 || height == 0) {
    return CoreError::InvalidArgument;
  }
  for (const Slot& slot : slots_) {
    if (slot.generation == std::numeric_limits<std::uint64_t>::max()) {
      return CoreError::Overflow;
    }
  }
  for (Slot& slot : slots_) {
    const CoreError invalidated = invalidate_slot(slot);
    if (invalidated != CoreError::None) {
      return invalidated;
    }
  }
  config_.epoch = new_epoch;
  config_.width = width;
  config_.height = height;
  last_submitted_frame_ = 0;
  has_submitted_frame_ = false;
  return CoreError::None;
}

std::size_t TripleFrameQueue::occupied() const noexcept {
  return static_cast<std::size_t>(std::count_if(
      slots_.begin(), slots_.end(),
      [](const Slot& slot) { return slot.state != SlotState::Free; }));
}

}  // namespace latticewake::render::core
