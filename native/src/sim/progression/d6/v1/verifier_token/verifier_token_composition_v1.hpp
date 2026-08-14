#pragma once

#include <cstdint>

#include "sim/progression/d6/v1/verifier_token/verifier_token_registry_v1.hpp"

namespace latticewake::sim::progression::d6::v1::verifier_token {

// PRIVATE NATIVE COMPOSITION SEAM -- not an interop or consumer header.
// Only the owning native composition target may include this file. It is not
// cryptographic authentication; in-process native code remains trusted.
using VerifierV1 = high_dimensions::HighDimensionAttestationVerifier;
using TrustedLiveTickProviderV1 = bool (*)(std::uint64_t& out_current_tick,
                                           void* context) noexcept;

enum class VerifierTokenUseModeV1 : std::uint8_t {
  OneShot = 1U,
  Lease = 2U,
};

// `expires_at_tick` is inclusive. The provider must sample the canonical
// live session tick atomically enough for its owning simulation. A provider
// failure or backwards sample fails closed. Once an expiry sample is observed,
// its token is retired immediately and cannot become usable again.
struct VerifierTokenRegistrationV1 final {
  std::uint32_t version = kVerifierTokenContractVersionV1;
  VerifierTokenIdentityV1 identity{};
  std::uint64_t expires_at_tick = 0U;
  VerifierTokenUseModeV1 use_mode = VerifierTokenUseModeV1::OneShot;
  std::uint32_t lease_uses = 1U;
  std::uint8_t reserved_must_be_zero[3]{};
  VerifierV1 verifier = nullptr;
  void* verifier_context = nullptr;
  TrustedLiveTickProviderV1 trusted_live_tick_provider = nullptr;
  void* trusted_live_tick_context = nullptr;
};

class D6SessionCompositionRootV1;
class VerifierTokenCompositionTestAccessV1;

// Composition owner only. There is intentionally no public mint method. The
// eventual D6 native session-composition root is its production friend; the
// narrow test access type is a test-only friend used to exercise the boundary.
// This seam will be linked only by the native session composition target when
// integrated.
class VerifierTokenCompositionOwnerV1 final {
 private:
  friend class D6SessionCompositionRootV1;
  friend class VerifierTokenCompositionTestAccessV1;

  [[nodiscard]] static VerifierTokenStatusV1 register_native_composition_v1(
      const VerifierTokenRegistrationV1& request,
      VerifierTokenHandleV1& out_handle) noexcept;

};

// Private-composition lifecycle owner. This class is intentionally absent
// from the consumer header. It is noncopyable and owns at most one borrowed
// verifier/provider registration; callers must explicitly close it after
// callback work has quiesced. Its destructor is a best-effort final release,
// not permission to destroy borrowed contexts while a callback is in flight.
class D6SessionCompositionRootV1 final {
 public:
  D6SessionCompositionRootV1() noexcept = default;
  ~D6SessionCompositionRootV1() noexcept;
  D6SessionCompositionRootV1(const D6SessionCompositionRootV1&) = delete;
  D6SessionCompositionRootV1& operator=(
      const D6SessionCompositionRootV1&) = delete;

  [[nodiscard]] VerifierTokenStatusV1 activate_v1(
      const VerifierTokenRegistrationV1& request,
      VerifierTokenHandleV1& out_handle) noexcept;
  [[nodiscard]] VerifierTokenStatusV1 close_v1() noexcept;
  [[nodiscard]] VerifierTokenHandleV1 active_handle_v1() const noexcept {
    return active_handle_;
  }

 private:
  VerifierTokenHandleV1 active_handle_ = 0U;
};

}  // namespace latticewake::sim::progression::d6::v1::verifier_token
