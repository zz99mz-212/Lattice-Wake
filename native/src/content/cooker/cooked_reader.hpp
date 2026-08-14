#pragma once

#include <cstdint>
#include <span>

#include "content/catalog/catalog.hpp"

// Bounded in-memory consumer for the cooker's LTC1 object. File I/O, JSON
// receipt parsing, and SHA-256 verification belong to the platform/package
// boundary. This reader owns no global state and never publishes a partially
// decoded catalog.
namespace latticewake::content::cooker {

enum class ReadStatus : std::uint8_t {
  Valid = 0,
  EmptyInput,
  InputTooLarge,
  Truncated,
  BadMagic,
  UnsupportedEncodingVersion,
  CountLimitExceeded,
  MalformedField,
  UnknownCategory,
  UnknownSemantic,
  TrailingData,
  AdmissionRejected,
  NonCanonicalEncoding,
  DigestMismatch,
};

struct ReadResult {
  ReadStatus status = ReadStatus::EmptyInput;
  catalog::AdmissionStatus admission_status = catalog::AdmissionStatus::InvalidHeader;
  std::uint64_t canonical_digest = 0;
};

// On every failure, cooked and admitted retain their caller-owned prior
// values. On success, both are atomically copied from fully validated local
// candidates. Complexity is O(N log N + R), inherited from catalog admission
// and canonical reference sorting, within fixed 96-entry/32-reference bounds.
[[nodiscard]] ReadResult read_ltc1(std::span<const std::byte> bytes,
                                   std::uint64_t expected_canonical_digest,
                                   catalog::CookedCatalog& cooked,
                                   catalog::Catalog& admitted) noexcept;

}  // namespace latticewake::content::cooker
