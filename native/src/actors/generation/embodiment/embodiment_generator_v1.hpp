#pragma once

#include "sim/actors/embodiment/embodiment_v1.hpp"

namespace latticewake::actors::generation::embodiment {

// The caller owns seed selection and cancellation. This generator never
// advances random state, mutates simulation state, allocates, or performs I/O.
struct GenerationRequestV1 final {
  std::uint64_t stable_identity = 0;
  std::uint64_t explicit_seed = 0;
  sim::actors::embodiment::LawHabitatReceiptV1 receipts{};
  std::uint64_t culture_receipt_id = 0;
  std::uint64_t faction_receipt_id = 0;
  std::uint64_t role_receipt_id = 0;
  std::uint64_t ethical_disposition_receipt_id = 0;
  std::uint8_t cancellation_requested = 0;
  std::array<std::uint8_t, 7> reserved{};
};

struct GenerationResultV1 final {
  sim::actors::embodiment::EmbodimentManifestV1 manifest{};
  sim::actors::embodiment::EmbodimentAdmissionReceiptV1 admission{};
};

[[nodiscard]] sim::actors::embodiment::EmbodimentStatus generate_embodiment(
    const GenerationRequestV1 &request, GenerationResultV1 &output) noexcept;

} // namespace latticewake::actors::generation::embodiment
