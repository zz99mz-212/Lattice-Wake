#include "render/core/render_graph_v2.hpp"

#include <algorithm>
#include <limits>
#include <optional>
#include <type_traits>

namespace latticewake::render::core {
namespace {

constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

template <typename T>
[[nodiscard]] bool checked_add(T left, T right, T& result) noexcept {
  static_assert(std::is_unsigned_v<T>);
  if (right > std::numeric_limits<T>::max() - left) return false;
  result = static_cast<T>(left + right);
  return true;
}

template <typename T>
void hash_integer(std::uint64_t& hash, T value) noexcept {
  using Raw = std::remove_cv_t<T>;
  using Unsigned = std::make_unsigned_t<Raw>;
  std::uint64_t bits =
      static_cast<std::uint64_t>(static_cast<Unsigned>(value));
  for (std::size_t byte = 0; byte < sizeof(Raw); ++byte) {
    hash ^= static_cast<std::uint8_t>(bits & UINT64_C(0xff));
    hash *= kFnvPrime;
    bits >>= 8U;
  }
}

[[nodiscard]] bool reads(std::uint32_t access) noexcept {
  return (access & (AccessTransferReadV2 | AccessShaderReadV2 |
                    AccessPresentReadV2)) != 0;
}

[[nodiscard]] bool writes(std::uint32_t access) noexcept {
  return (access &
          (AccessHostWriteV2 | AccessTransferWriteV2 | AccessShaderWriteV2)) !=
         0;
}

[[nodiscard]] bool valid_use(const GraphUseV2& use) noexcept {
  constexpr std::uint32_t kKnownStages =
      StageHostV2 | StageTransferV2 | StageComputeV2 | StageGraphicsV2 |
      StagePresentV2;
  constexpr std::uint32_t kKnownAccess =
      AccessHostWriteV2 | AccessTransferReadV2 | AccessTransferWriteV2 |
      AccessShaderReadV2 | AccessShaderWriteV2 | AccessPresentReadV2;
  if (use.stages == StageNoneV2 || use.access == AccessNoneV2 ||
      use.layout == ResourceLayoutV2::Undefined ||
      (use.stages & ~kKnownStages) != 0 || (use.access & ~kKnownAccess) != 0) {
    return false;
  }
  if ((use.access & AccessHostWriteV2) != 0 &&
      (use.stages & StageHostV2) == 0) {
    return false;
  }
  if ((use.access & (AccessTransferReadV2 | AccessTransferWriteV2)) != 0 &&
      (use.stages & StageTransferV2) == 0) {
    return false;
  }
  if ((use.access & (AccessShaderReadV2 | AccessShaderWriteV2)) != 0 &&
      (use.stages & (StageComputeV2 | StageGraphicsV2)) == 0) {
    return false;
  }
  switch (use.layout) {
    case ResourceLayoutV2::General:
      return (use.access & ~(AccessShaderReadV2 | AccessShaderWriteV2)) == 0;
    case ResourceLayoutV2::TransferSource:
      return use.access == AccessTransferReadV2;
    case ResourceLayoutV2::TransferDestination:
      return use.access == AccessTransferWriteV2;
    case ResourceLayoutV2::ShaderRead:
      return use.access == AccessShaderReadV2;
    case ResourceLayoutV2::Present:
      return use.access == AccessPresentReadV2 && use.stages == StagePresentV2;
    case ResourceLayoutV2::Undefined:
      return false;
  }
  return false;
}

[[nodiscard]] bool valid_queue(QueueClassV2 queue) noexcept {
  switch (queue) {
    case QueueClassV2::Graphics:
    case QueueClassV2::Compute:
    case QueueClassV2::Transfer:
      return true;
  }
  return false;
}

}  // namespace

GraphCompileResultV2 compile_render_graph_v2(
    std::span<const GraphResourceV2> resources,
    std::span<const GraphPassV2> passes, const GraphLimitsV2& limits) {
  GraphCompileResultV2 result{};
  if (resources.empty() || passes.empty()) {
    result.error = GraphErrorV2::InvalidArgument;
    return result;
  }
  if (resources.size() > limits.max_resources ||
      passes.size() > limits.max_passes) {
    result.error = GraphErrorV2::CapacityExceeded;
    return result;
  }

  for (std::size_t index = 0; index < resources.size(); ++index) {
    const GraphResourceV2& resource = resources[index];
    if (resource.id != index) {
      result.error = GraphErrorV2::NonCanonicalInput;
      return result;
    }
    if (resource.byte_size == 0 || resource.alignment == 0 ||
        (resource.alignment & (resource.alignment - 1U)) != 0 ||
        ((resource.external_input || resource.external_output) &&
         resource.transient)) {
      result.error = GraphErrorV2::InvalidArgument;
      return result;
    }
    if (!checked_add(result.graph.declared_bytes, resource.byte_size,
                     result.graph.declared_bytes)) {
      result.error = GraphErrorV2::Overflow;
      result.graph = {};
      return result;
    }
    if (result.graph.declared_bytes > limits.max_device_bytes) {
      result.error = GraphErrorV2::CapacityExceeded;
      result.graph = {};
      return result;
    }
  }

  std::vector<std::vector<GraphPassIdV2>> outgoing(passes.size());
  std::vector<std::size_t> indegree(passes.size());
  std::size_t edge_count{};
  std::size_t use_count{};
  for (std::size_t index = 0; index < passes.size(); ++index) {
    const GraphPassV2& pass = passes[index];
    if (pass.id != index || pass.uses.empty() || !valid_queue(pass.queue)) {
      result.error = GraphErrorV2::NonCanonicalInput;
      return result;
    }
    if (!checked_add(use_count, pass.uses.size(), use_count) ||
        use_count > limits.max_uses) {
      result.error = GraphErrorV2::CapacityExceeded;
      return result;
    }
    GraphPassIdV2 previous_dependency{};
    bool have_dependency{};
    for (GraphPassIdV2 dependency : pass.dependencies) {
      if (dependency >= passes.size()) {
        result.error = GraphErrorV2::UnknownPass;
        return result;
      }
      if (dependency == pass.id ||
          (have_dependency && dependency <= previous_dependency)) {
        result.error = dependency == pass.id ? GraphErrorV2::Cycle
                                             : GraphErrorV2::NonCanonicalInput;
        return result;
      }
      if (++edge_count > limits.max_edges) {
        result.error = GraphErrorV2::CapacityExceeded;
        return result;
      }
      outgoing[dependency].push_back(pass.id);
      ++indegree[pass.id];
      previous_dependency = dependency;
      have_dependency = true;
    }
    GraphResourceIdV2 previous_resource{};
    bool have_resource{};
    for (const GraphUseV2& use : pass.uses) {
      if (use.resource >= resources.size()) {
        result.error = GraphErrorV2::UnknownResource;
        return result;
      }
      if ((have_resource && use.resource <= previous_resource) ||
          !valid_use(use)) {
        result.error = GraphErrorV2::NonCanonicalInput;
        return result;
      }
      previous_resource = use.resource;
      have_resource = true;
    }
  }

  std::vector<GraphPassIdV2> ready{};
  for (GraphPassIdV2 pass = 0; pass < passes.size(); ++pass) {
    if (indegree[pass] == 0) ready.push_back(pass);
  }
  std::size_t cursor{};
  while (cursor < ready.size()) {
    const GraphPassIdV2 pass = ready[cursor++];
    result.graph.schedule.push_back(pass);
    for (GraphPassIdV2 successor : outgoing[pass]) {
      if (--indegree[successor] == 0) ready.push_back(successor);
    }
  }
  if (result.graph.schedule.size() != passes.size()) {
    result.error = GraphErrorV2::Cycle;
    result.graph = {};
    return result;
  }

  struct Runtime final {
    bool initialized{};
    bool written{};
    bool seen{};
    std::size_t first{};
    std::size_t last{};
    std::optional<GraphPassIdV2> previous_pass{};
    QueueClassV2 queue{QueueClassV2::Graphics};
    std::uint32_t stages{};
    std::uint32_t access{};
    ResourceLayoutV2 layout{ResourceLayoutV2::Undefined};
  };
  std::vector<Runtime> runtime(resources.size());
  for (std::size_t index = 0; index < resources.size(); ++index) {
    runtime[index].initialized = resources[index].external_input;
  }

  for (std::size_t schedule_index = 0;
       schedule_index < result.graph.schedule.size(); ++schedule_index) {
    const GraphPassV2& pass = passes[result.graph.schedule[schedule_index]];
    for (const GraphUseV2& use : pass.uses) {
      Runtime& state = runtime[use.resource];
      if (reads(use.access) && !state.initialized) {
        result.error = GraphErrorV2::ReadBeforeWrite;
        result.graph = {};
        return result;
      }
      if (state.previous_pass.has_value() &&
          (writes(state.access) || writes(use.access) ||
           state.layout != use.layout || state.queue != pass.queue)) {
        if (result.graph.barriers.size() == limits.max_barriers) {
          result.error = GraphErrorV2::CapacityExceeded;
          result.graph = {};
          return result;
        }
        result.graph.barriers.push_back(
            {use.resource,
             *state.previous_pass,
             pass.id,
             state.queue,
             pass.queue,
             state.stages,
             use.stages,
             state.access,
             use.access,
             state.layout,
             use.layout,
             state.queue != pass.queue});
      }
      if (!state.seen) state.first = schedule_index;
      state.seen = true;
      state.last = schedule_index;
      if (writes(use.access)) {
        state.initialized = true;
        state.written = true;
      }
      state.previous_pass = pass.id;
      state.queue = pass.queue;
      state.stages = use.stages;
      state.access = use.access;
      state.layout = use.layout;
    }
  }

  for (std::size_t resource_index = 0; resource_index < resources.size();
       ++resource_index) {
    if (resources[resource_index].external_output &&
        !runtime[resource_index].written) {
      result.error = GraphErrorV2::MissingOutputWrite;
      result.graph = {};
      return result;
    }
  }

  struct AliasSlot final {
    std::size_t last{};
    std::size_t size{};
    std::size_t alignment{};
  };
  std::vector<AliasSlot> alias_slots{};
  for (std::size_t resource_index = 0; resource_index < resources.size();
       ++resource_index) {
    const GraphResourceV2& resource = resources[resource_index];
    const Runtime& state = runtime[resource_index];
    if (!state.seen) continue;
    ResourceLifetimeV2 lifetime{resource.id, state.first, state.last,
                               UINT32_MAX};
    if (resource.transient) {
      for (std::size_t slot = 0; slot < alias_slots.size(); ++slot) {
        AliasSlot& candidate = alias_slots[slot];
        if (candidate.last < state.first && candidate.size >= resource.byte_size &&
            candidate.alignment >= resource.alignment) {
          lifetime.alias_slot = static_cast<std::uint32_t>(slot);
          candidate.last = state.last;
          break;
        }
      }
      if (lifetime.alias_slot == UINT32_MAX) {
        lifetime.alias_slot = static_cast<std::uint32_t>(alias_slots.size());
        alias_slots.push_back(
            {state.last, resource.byte_size, resource.alignment});
      }
    }
    result.graph.lifetimes.push_back(lifetime);
  }
  for (const AliasSlot& slot : alias_slots) {
    if (!checked_add(result.graph.transient_peak_bytes, slot.size,
                     result.graph.transient_peak_bytes)) {
      result.error = GraphErrorV2::Overflow;
      result.graph = {};
      return result;
    }
  }

  std::uint64_t hash = kFnvOffset;
  for (GraphPassIdV2 pass : result.graph.schedule) hash_integer(hash, pass);
  for (const ResourceLifetimeV2& lifetime : result.graph.lifetimes) {
    hash_integer(hash, lifetime.resource);
    hash_integer(hash, lifetime.first_schedule_index);
    hash_integer(hash, lifetime.last_schedule_index);
    hash_integer(hash, lifetime.alias_slot);
  }
  for (const BarrierPlanV2& barrier : result.graph.barriers) {
    hash_integer(hash, barrier.resource);
    hash_integer(hash, barrier.before_pass);
    hash_integer(hash, barrier.after_pass);
    hash_integer(hash, static_cast<std::uint8_t>(barrier.source_queue));
    hash_integer(hash, static_cast<std::uint8_t>(barrier.destination_queue));
    hash_integer(hash, barrier.source_stages);
    hash_integer(hash, barrier.destination_stages);
    hash_integer(hash, barrier.source_access);
    hash_integer(hash, barrier.destination_access);
    hash_integer(hash, static_cast<std::uint8_t>(barrier.old_layout));
    hash_integer(hash, static_cast<std::uint8_t>(barrier.new_layout));
    hash_integer(hash,
                 static_cast<std::uint8_t>(barrier.queue_ownership_transfer));
  }
  result.graph.plan_hash = hash;
  return result;
}

}  // namespace latticewake::render::core
