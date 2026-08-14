#pragma once

#include "content/catalog/overlay_v2.hpp"

#include <cstdint>

// A D5 receipt is a fixed-size in-memory transport.  Disk/network transport,
// signatures, and content-cooker composition remain separate authorities.
namespace latticewake::content::runtime {

struct D5OverlayReceipt final {
  std::uint16_t receipt_generation = 2U;
  std::uint32_t content_generation = 0U;
  std::uint32_t overlay_size = 0U;
  std::uint64_t overlay_digest = 0U;
  overlay_v2::D4ParentEvidence parent{};
  overlay_v2::CanonicalBytes canonical{};
};

enum class D5ReceiptLoadStatus : std::uint8_t {
  Valid = 0U,
  ReceiptMalformed,
  OverlaySizeMismatch,
  OverlayDigestMismatch,
  ParentGenerationMismatch,
  ParentDigestMismatch,
  ParentSizeMismatch,
  ParentBytesMismatch,
  CanonicalRejected,
  AdmissionRejected,
};

struct D5ReceiptLoadResult final {
  D5ReceiptLoadStatus status = D5ReceiptLoadStatus::ReceiptMalformed;
  overlay_v2::AdmissionStatus admission_status = overlay_v2::AdmissionStatus::InvalidHeader;
};

// Cooks a receipt only from an already-admitted D4 parent.  It is intended for
// an offline cooker/test seam, never a simulation tick or a JSON runtime path.
[[nodiscard]] D5ReceiptLoadResult cook_d5_overlay_receipt(
    overlay_v2::CookedOverlay& cooked, const catalog::Catalog& admitted_d4_parent,
    D5OverlayReceipt& receipt) noexcept;

// Validates every bounded receipt field, decodes canonical LE bytes, and
// re-admits against the supplied D4 authority.  `admitted` remains zeroed on
// every failed path.
[[nodiscard]] D5ReceiptLoadResult load_d5_overlay_receipt(
    const D5OverlayReceipt& receipt, const catalog::Catalog& admitted_d4_parent,
    overlay_v2::Overlay& admitted) noexcept;

}  // namespace latticewake::content::runtime
