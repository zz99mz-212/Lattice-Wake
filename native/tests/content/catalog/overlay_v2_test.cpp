#include "content/catalog/d4_fixture.hpp"
#include "content/catalog/overlay_v2.hpp"

#include <cstdlib>
#include <iostream>

namespace catalog = latticewake::content::catalog;
namespace overlay = latticewake::content::overlay_v2;

namespace {

void expect(bool value, const char* message) {
  if (!value) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

struct Parent final {
  catalog::Catalog admitted{};
  overlay::D4ParentEvidence evidence{};
};

Parent parent() {
  Parent result{};
  expect(catalog::admit(catalog::make_d4_fixture(), result.admitted) == catalog::AdmissionStatus::Valid,
         "D4 parent admits");
  expect(catalog::encode_canonical(result.admitted, result.evidence.canonical) == catalog::AdmissionStatus::Valid,
         "D4 parent canonicalizes");
  result.evidence.pin = {.content_generation = result.admitted.header.content_generation,
                         .catalog_digest = catalog::canonical_digest(result.evidence.canonical),
                         .canonical_size = static_cast<std::uint32_t>(result.evidence.canonical.size)};
  return result;
}

overlay::CookedOverlay fixture(const Parent& parent) {
  auto cooked = overlay::make_d5_fixture();
  cooked.header.parent = parent.evidence.pin;
  return cooked;
}

std::size_t index_of(const overlay::CookedOverlay& cooked, overlay::EntryCategory category) {
  for (std::size_t index = 0U; index < cooked.entry_count; ++index) if (cooked.entries[index].category == category) return index;
  std::abort();
}

}  // namespace

int main() {
  const auto d4 = parent();
  const auto cooked = fixture(d4);
  overlay::Overlay admitted{};
  expect(overlay::admit(cooked, d4.admitted, d4.evidence, admitted) == overlay::AdmissionStatus::Valid,
         "bounded D5 overlay admits against exact D4 bytes");
  expect(admitted.entry_count <= overlay::kMaximumEntries &&
         overlay::find(admitted, "echo.d5.resonance-hunter") != nullptr &&
         overlay::find(admitted, "echo.kindly-null-whisper") != nullptr &&
         overlay::find(admitted, "lore.kindly-null-false-witness") != nullptr &&
         overlay::find(admitted, "faction.gloam-concord") != nullptr &&
         overlay::find(admitted, "tell.null-witness") != nullptr,
         "original Echo and false-witness narrative identities are admitted and indexable");
  overlay::CanonicalBytes first{};
  overlay::CanonicalBytes second{};
  expect(overlay::encode_canonical(cooked, first) == overlay::AdmissionStatus::Valid &&
         overlay::encode_canonical(cooked, second) == overlay::AdmissionStatus::Valid &&
         overlay::full_byte_equal(first, second) && first.size <= overlay::kMaximumCanonicalBytes,
         "canonical LE overlay is deterministic and bounded");

  auto changed_parent = d4.evidence;
  changed_parent.canonical.bytes[0] ^= std::byte{1U};
  expect(overlay::admit(cooked, d4.admitted, changed_parent, admitted) == overlay::AdmissionStatus::ParentDigestMismatch,
         "parent bytes tamper rejects before publication");
  changed_parent = d4.evidence;
  ++changed_parent.pin.content_generation;
  expect(overlay::admit(cooked, d4.admitted, changed_parent, admitted) == overlay::AdmissionStatus::ParentGenerationMismatch,
         "parent generation tamper rejects");
  changed_parent = d4.evidence;
  ++changed_parent.pin.canonical_size;
  expect(overlay::admit(cooked, d4.admitted, changed_parent, admitted) == overlay::AdmissionStatus::ParentSizeMismatch,
         "parent size tamper rejects");

  auto unknown = cooked;
  unknown.entries[0].category = overlay::EntryCategory::Unknown;
  expect(overlay::admit(unknown, d4.admitted, d4.evidence, admitted) == overlay::AdmissionStatus::UnknownCategory,
         "unknown category rejects");
  auto restricted = cooked;
  expect(overlay::set_text(restricted.entries[index_of(restricted, overlay::EntryCategory::Echo)].id,
                           "ghost.d5.restricted"), "restricted mutation writes");
  expect(overlay::admit(restricted, d4.admitted, d4.evidence, admitted) == overlay::AdmissionStatus::RestrictedIdentity,
         "legacy public identity rejects");
  auto unresolved = cooked;
  auto& unresolved_route = unresolved.entries[index_of(unresolved, overlay::EntryCategory::Route)];
  expect(overlay::set_text(unresolved_route.references[0].id, "tell.d5.absent"), "unresolved ref mutation writes");
  expect(overlay::admit(unresolved, d4.admitted, d4.evidence, admitted) == overlay::AdmissionStatus::MissingReference,
         "unresolved reference rejects");
  auto duplicate = cooked;
  const auto first_route = index_of(duplicate, overlay::EntryCategory::Route);
  const auto second_route = first_route + 1U;
  duplicate.entries[second_route].id = duplicate.entries[first_route].id;
  expect(overlay::admit(duplicate, d4.admitted, d4.evidence, admitted) == overlay::AdmissionStatus::DuplicateIdentity,
         "duplicate stable identity rejects");
  auto no_fallback = cooked;
  auto& route = no_fallback.entries[index_of(no_fallback, overlay::EntryCategory::Route)];
  route.reference_count = 1U;
  route.references[1] = {};
  expect(overlay::admit(no_fallback, d4.admitted, d4.evidence, admitted) == overlay::AdmissionStatus::InvalidRouteBinding,
         "route without deterministic fallback rejects");
  auto bad_aftermath = cooked;
  auto& aftermath = bad_aftermath.entries[index_of(bad_aftermath, overlay::EntryCategory::Aftermath)];
  aftermath.semantic = overlay::Semantic::DeclarativeOnly;
  expect(overlay::admit(bad_aftermath, d4.admitted, d4.evidence, admitted) == overlay::AdmissionStatus::InvalidAftermathBinding,
         "implicit or unbound aftermath rejects");
  return 0;
}
