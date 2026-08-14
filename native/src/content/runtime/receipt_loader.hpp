#pragma once

#include <cstdint>
#include <string_view>

#include "content/catalog/catalog.hpp"
#include "content/cooker/cooked_reader.hpp"

// Platform/package boundary for a cooked catalog publication.  The authored
// JSON and cooker receipt are authorities; this loader only verifies an
// immutable published object before handing it to the bounded LTC1 consumer.
namespace latticewake::content::runtime {

enum class ReceiptLoadStatus : std::uint8_t {
  Valid = 0,
  UnsupportedPlatform,
  InvalidRootPath,
  RootOpenFailed,
  RootInsecure,
  ReceiptOpenFailed,
  ReceiptInsecure,
  ReceiptTooLarge,
  ReceiptReadFailed,
  ReceiptChanged,
  ReceiptMalformed,
  ReceiptFieldsInvalid,
  ObjectOpenFailed,
  ObjectInsecure,
  ObjectTooLarge,
  ObjectSizeMismatch,
  ObjectReadFailed,
  ObjectChanged,
  ObjectSha256Mismatch,
  ObjectFNVInvalid,
  CookedRejected,
};

struct ReceiptLoadResult {
  ReceiptLoadStatus status = ReceiptLoadStatus::InvalidRootPath;
  cooker::ReadResult cooked{};
  std::uint32_t content_generation = 0;
  std::uint64_t object_bytes = 0;
};

// Linux-first, read-only loading of <content_root>/catalog.receipt.json and
// its content-addressed object.  The root must be an absolute, traversal-free
// path.  All path components are opened by descriptor with O_NOFOLLOW; the
// receipt and object must be non-writable, single-link regular files.  Caller
// outputs retain their prior values unless every receipt, integrity, and LTC1
// validation succeeds.
[[nodiscard]] ReceiptLoadResult load_catalog_receipt(
    std::string_view content_root, catalog::CookedCatalog& cooked,
    catalog::Catalog& admitted) noexcept;

}  // namespace latticewake::content::runtime
