#pragma once

#include <array>
#include <cstddef>

#include "sim/actors/actor.hpp"

namespace latticewake::sim::actors {

// A deterministic source-local field encoding for focused replay/serialization
// evidence.  It is explicitly not the durable save or interop wire format.
constexpr std::uint32_t kActorCanonicalEncodingVersion = 1;
constexpr std::uint32_t kActorRosterCanonicalEncodingVersion = 1;
constexpr std::size_t kMaximumActorCanonicalBytes = 512;
constexpr std::size_t kMaximumActorRosterCanonicalBytes = 16U * 1024U;

struct ActorCanonicalBytes {
  std::array<std::byte, kMaximumActorCanonicalBytes> bytes{};
  std::size_t size = 0;
};

struct ActorRosterCanonicalBytes {
  std::array<std::byte, kMaximumActorRosterCanonicalBytes> bytes{};
  std::size_t size = 0;
};

[[nodiscard]] bool try_encode_actor_view(const ActorView& view,
                                         ActorCanonicalBytes& encoded) noexcept;
[[nodiscard]] bool try_encode_actor_roster(
    const ActorRoster& roster, ActorRosterCanonicalBytes& encoded) noexcept;

}  // namespace latticewake::sim::actors
