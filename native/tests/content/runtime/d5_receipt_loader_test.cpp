#include "content/catalog/d4_fixture.hpp"
#include "content/runtime/d5_receipt_loader.hpp"

#include <cstdlib>
#include <iostream>

namespace catalog = latticewake::content::catalog;
namespace overlay = latticewake::content::overlay_v2;
namespace runtime = latticewake::content::runtime;

namespace {
void expect(bool value, const char* message) {
  if (!value) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

catalog::Catalog parent() {
  catalog::Catalog result{};
  expect(catalog::admit(catalog::make_d4_fixture(), result) == catalog::AdmissionStatus::Valid,
         "D4 parent admits");
  return result;
}
}  // namespace

int main() {
  const auto d4 = parent();
  auto cooked = overlay::make_d5_fixture();
  runtime::D5OverlayReceipt receipt{};
  expect(runtime::cook_d5_overlay_receipt(cooked, d4, receipt).status == runtime::D5ReceiptLoadStatus::Valid,
         "offline cooker binds exact admitted D4 evidence");
  overlay::Overlay admitted{};
  expect(runtime::load_d5_overlay_receipt(receipt, d4, admitted).status == runtime::D5ReceiptLoadStatus::Valid &&
         overlay::find(admitted, "boss.d5.resonance-warden") != nullptr,
         "runtime receipt loader publishes only valid original D5 overlay");

  auto digest_tamper = receipt;
  ++digest_tamper.overlay_digest;
  expect(runtime::load_d5_overlay_receipt(digest_tamper, d4, admitted).status == runtime::D5ReceiptLoadStatus::OverlayDigestMismatch &&
         admitted.entry_count == 0U, "overlay digest tamper rejects without publication");
  auto size_tamper = receipt;
  ++size_tamper.overlay_size;
  expect(runtime::load_d5_overlay_receipt(size_tamper, d4, admitted).status == runtime::D5ReceiptLoadStatus::ReceiptMalformed,
         "overlay size tamper rejects");
  auto generation_tamper = receipt;
  ++generation_tamper.parent.pin.content_generation;
  expect(runtime::load_d5_overlay_receipt(generation_tamper, d4, admitted).status == runtime::D5ReceiptLoadStatus::ReceiptMalformed,
         "parent generation receipt mismatch rejects");
  auto parent_digest_tamper = receipt;
  ++parent_digest_tamper.parent.pin.catalog_digest;
  expect(runtime::load_d5_overlay_receipt(parent_digest_tamper, d4, admitted).status == runtime::D5ReceiptLoadStatus::ReceiptMalformed,
         "parent digest receipt mismatch rejects");
  auto parent_bytes_tamper = receipt;
  parent_bytes_tamper.parent.canonical.bytes[0] ^= std::byte{1U};
  expect(runtime::load_d5_overlay_receipt(parent_bytes_tamper, d4, admitted).status == runtime::D5ReceiptLoadStatus::ParentDigestMismatch,
         "parent canonical bytes tamper rejects fail closed");
  auto canonical_tamper = receipt;
  canonical_tamper.canonical.bytes[0] = std::byte{0U};
  canonical_tamper.overlay_digest = overlay::canonical_digest(canonical_tamper.canonical);
  expect(runtime::load_d5_overlay_receipt(canonical_tamper, d4, admitted).status == runtime::D5ReceiptLoadStatus::CanonicalRejected,
         "malformed canonical payload rejects even with repaired digest");
  return 0;
}
