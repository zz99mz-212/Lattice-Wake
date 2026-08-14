#include "content/runtime/d5_receipt_loader.hpp"

namespace latticewake::content::runtime {
namespace {

[[nodiscard]] D5ReceiptLoadStatus map_parent(overlay_v2::AdmissionStatus status) noexcept {
  switch (status) {
    case overlay_v2::AdmissionStatus::ParentGenerationMismatch: return D5ReceiptLoadStatus::ParentGenerationMismatch;
    case overlay_v2::AdmissionStatus::ParentDigestMismatch: return D5ReceiptLoadStatus::ParentDigestMismatch;
    case overlay_v2::AdmissionStatus::ParentSizeMismatch: return D5ReceiptLoadStatus::ParentSizeMismatch;
    case overlay_v2::AdmissionStatus::ParentBytesMismatch: return D5ReceiptLoadStatus::ParentBytesMismatch;
    default: return D5ReceiptLoadStatus::AdmissionRejected;
  }
}

[[nodiscard]] bool receipt_shape_valid(const D5OverlayReceipt& receipt) noexcept {
  return receipt.receipt_generation == 2U && receipt.content_generation != 0U &&
      receipt.overlay_size != 0U && receipt.overlay_size <= overlay_v2::kMaximumCanonicalBytes &&
      receipt.canonical.size == receipt.overlay_size && receipt.overlay_digest != 0U &&
      receipt.parent.pin.content_generation != 0U && receipt.parent.pin.catalog_digest != 0U &&
      receipt.parent.pin.canonical_size != 0U &&
      receipt.parent.canonical.size == receipt.parent.pin.canonical_size &&
      receipt.parent.canonical.size <= catalog::kMaximumCanonicalBytes;
}

}  // namespace

D5ReceiptLoadResult cook_d5_overlay_receipt(overlay_v2::CookedOverlay& cooked,
                                             const catalog::Catalog& admitted_d4_parent,
                                             D5OverlayReceipt& receipt) noexcept {
  receipt = {};
  catalog::CanonicalBytes parent{};
  if (catalog::encode_canonical(admitted_d4_parent, parent) != catalog::AdmissionStatus::Valid) {
    return {.status = D5ReceiptLoadStatus::ParentBytesMismatch,
            .admission_status = overlay_v2::AdmissionStatus::ParentBytesMismatch};
  }
  cooked.header.parent = {.content_generation = admitted_d4_parent.header.content_generation,
                          .catalog_digest = catalog::canonical_digest(parent),
                          .canonical_size = static_cast<std::uint32_t>(parent.size)};
  overlay_v2::D4ParentEvidence evidence{.pin = cooked.header.parent, .canonical = parent};
  overlay_v2::Overlay admitted{};
  const auto admitted_status = overlay_v2::admit(cooked, admitted_d4_parent, evidence, admitted);
  if (admitted_status != overlay_v2::AdmissionStatus::Valid) {
    return {.status = map_parent(admitted_status), .admission_status = admitted_status};
  }
  overlay_v2::CanonicalBytes canonical{};
  const auto encoded = overlay_v2::encode_canonical(cooked, canonical);
  if (encoded != overlay_v2::AdmissionStatus::Valid) {
    return {.status = D5ReceiptLoadStatus::CanonicalRejected, .admission_status = encoded};
  }
  receipt = {.receipt_generation = 2U,
             .content_generation = cooked.header.content_generation,
             .overlay_size = static_cast<std::uint32_t>(canonical.size),
             .overlay_digest = overlay_v2::canonical_digest(canonical),
             .parent = evidence,
             .canonical = canonical};
  return {.status = D5ReceiptLoadStatus::Valid, .admission_status = overlay_v2::AdmissionStatus::Valid};
}

D5ReceiptLoadResult load_d5_overlay_receipt(const D5OverlayReceipt& receipt,
                                             const catalog::Catalog& admitted_d4_parent,
                                             overlay_v2::Overlay& admitted) noexcept {
  admitted = {};
  if (!receipt_shape_valid(receipt)) return {.status = D5ReceiptLoadStatus::ReceiptMalformed};
  if (overlay_v2::canonical_digest(receipt.canonical) != receipt.overlay_digest) {
    return {.status = D5ReceiptLoadStatus::OverlayDigestMismatch};
  }
  overlay_v2::CookedOverlay cooked{};
  const auto decoded = overlay_v2::decode_canonical(
      std::span<const std::byte>(receipt.canonical.bytes).first(receipt.canonical.size), cooked);
  if (decoded != overlay_v2::AdmissionStatus::Valid) {
    return {.status = D5ReceiptLoadStatus::CanonicalRejected, .admission_status = decoded};
  }
  if (cooked.header.content_generation != receipt.content_generation ||
      cooked.header.parent != receipt.parent.pin) return {.status = D5ReceiptLoadStatus::ReceiptMalformed};
  overlay_v2::CanonicalBytes recomputed{};
  const auto encoded = overlay_v2::encode_canonical(cooked, recomputed);
  if (encoded != overlay_v2::AdmissionStatus::Valid || !overlay_v2::full_byte_equal(recomputed, receipt.canonical)) {
    return {.status = D5ReceiptLoadStatus::CanonicalRejected, .admission_status = encoded};
  }
  const auto admitted_status = overlay_v2::admit(cooked, admitted_d4_parent, receipt.parent, admitted);
  if (admitted_status != overlay_v2::AdmissionStatus::Valid) {
    admitted = {};
    return {.status = map_parent(admitted_status), .admission_status = admitted_status};
  }
  return {.status = D5ReceiptLoadStatus::Valid, .admission_status = overlay_v2::AdmissionStatus::Valid};
}

}  // namespace latticewake::content::runtime
