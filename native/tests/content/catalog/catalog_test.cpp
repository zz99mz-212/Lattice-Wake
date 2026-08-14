#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string_view>
#include <utility>

#include "content/catalog/catalog.hpp"
#include "content/catalog/d4_fixture.hpp"

namespace {

using namespace latticewake::content::catalog;

int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
  }
}

Catalog admitted_fixture() {
  Catalog catalog{};
  expect(admit(make_d4_fixture(), catalog) == AdmissionStatus::Valid,
         "source-local D4 cooked fixture admits");
  return catalog;
}

void remove_semantic(CookedCatalog& catalog, std::string_view id, Semantic semantic) {
  for (auto& entry : catalog.entries) {
    if (entry.id.view() == id) {
      entry.semantic = static_cast<Semantic>(static_cast<std::uint32_t>(entry.semantic) &
                                             ~static_cast<std::uint32_t>(semantic));
      return;
    }
  }
  expect(false, "fixture entry selected by test exists");
}

void replace_id(CookedCatalog& catalog, std::string_view old_id, std::string_view replacement) {
  for (auto& entry : catalog.entries) {
    if (entry.id.view() == old_id) {
      expect(set_text(entry.id, replacement), "test replacement fits fixed text");
      return;
    }
  }
  expect(false, "fixture entry selected by test exists");
}

void test_admission_lookup_and_vectors() {
  const auto catalog = admitted_fixture();
  static_assert(sizeof(Catalog) < 32U * 1024U);
  static_assert(sizeof(CookedCatalog) < 384U * 1024U);
  static_assert(sizeof(CanonicalBytes) < 128U * 1024U);
  expect(catalog.entry_count == 67U, "fixture maps every D4 catalog identity");
  const auto* pathfinder = find(catalog, EntryCategory::Champion, "champion.pathfinder");
  expect(pathfinder != nullptr && pathfinder->reference_count == 11U,
         "category and stable-ID lookup resolve through immutable indexes");
  expect(find(catalog, EntryCategory::Ability, "champion.pathfinder") == nullptr,
         "wrong category cannot resolve a stable identity");
  expect(find(catalog, "missing.identity") == nullptr, "unknown identity rejects");

  CanonicalBytes first{};
  CanonicalBytes second{};
  expect(encode_canonical(catalog, first) == AdmissionStatus::Valid &&
             encode_canonical(catalog, second) == AdmissionStatus::Valid,
         "canonical encoding succeeds");
  expect(full_byte_equal(first, second), "canonical encoding has full-byte equality");
  auto permuted = make_d4_fixture();
  for (std::size_t first_index = 0; first_index < permuted.entry_count / 2U; ++first_index) {
    std::swap(permuted.entries[first_index],
              permuted.entries[permuted.entry_count - first_index - 1U]);
  }
  for (std::size_t entry_index = 0; entry_index < permuted.entry_count; ++entry_index) {
    auto& entry = permuted.entries[entry_index];
    for (std::size_t first_reference = 0; first_reference < entry.reference_count / 2U;
         ++first_reference) {
      std::swap(entry.references[first_reference],
                entry.references[entry.reference_count - first_reference - 1U]);
    }
  }
  Catalog permuted_catalog{};
  CanonicalBytes permuted_bytes{};
  expect(admit(permuted, permuted_catalog) == AdmissionStatus::Valid &&
             encode_canonical(permuted_catalog, permuted_bytes) == AdmissionStatus::Valid &&
             full_byte_equal(first, permuted_bytes),
         "canonical output is invariant to cooked entry and reference input order");
  expect(first.size == 10109U, "D4 canonical vector is stable with identity references");
  expect(canonical_digest(first) == 7555807121937391451ULL,
         "D4 canonical vector has stable little-endian identity digest");
  second.bytes[second.size - 1U] ^= std::byte{1U};
  expect(!full_byte_equal(first, second), "digest-like identity never replaces full-byte equality");
}

void test_negative_controls() {
  Catalog admitted{};
  auto duplicate = make_d4_fixture();
  duplicate.entries[1].id = duplicate.entries[0].id;
  expect(admit(duplicate, admitted) == AdmissionStatus::DuplicateIdentity, "duplicate stable ID rejects");

  auto malformed = make_d4_fixture();
  malformed.entries[0].id.bytes[0] = 'X';
  expect(admit(malformed, admitted) == AdmissionStatus::MalformedText, "malformed stable ID rejects");

  auto repeated_separator = make_d4_fixture();
  replace_id(repeated_separator, "tell.route-pulse", "tell..route-pulse");
  expect(admit(repeated_separator, admitted) == AdmissionStatus::MalformedText,
         "repeated stable-ID separator rejects");

  auto trailing_separator = make_d4_fixture();
  replace_id(trailing_separator, "tell.route-pulse", "tell.route-pulse-");
  expect(admit(trailing_separator, admitted) == AdmissionStatus::MalformedText,
         "trailing stable-ID separator rejects");

  auto leading_separator = make_d4_fixture();
  replace_id(leading_separator, "tell.route-pulse", ".tell.route-pulse");
  expect(admit(leading_separator, admitted) == AdmissionStatus::MalformedText,
         "leading stable-ID separator rejects");

  auto unknown = make_d4_fixture();
  unknown.entries[0].category = EntryCategory::Unknown;
  expect(admit(unknown, admitted) == AdmissionStatus::UnknownCategory, "unknown category rejects");

  auto missing_reference = make_d4_fixture();
  (void)set_text(missing_reference.entries[2].references[0].id, "missing.identity");
  expect(admit(missing_reference, admitted) == AdmissionStatus::MissingReference, "missing typed reference rejects");

  auto category_mismatch = make_d4_fixture();
  category_mismatch.entries[2].references[0].expected_category = EntryCategory::Weather;
  expect(admit(category_mismatch, admitted) == AdmissionStatus::ReferenceCategoryMismatch, "typed reference mismatch rejects");

  auto duplicate_reference = make_d4_fixture();
  duplicate_reference.entries[12].references[1] = duplicate_reference.entries[12].references[0];
  expect(admit(duplicate_reference, admitted) == AdmissionStatus::DuplicateReference, "duplicate reference rejects");

  auto over_budget = make_d4_fixture();
  over_budget.header.budget.max_entries = 37U;
  expect(admit(over_budget, admitted) == AdmissionStatus::EntryBudgetExceeded, "entry budget rejects");

  auto dirty_entry = make_d4_fixture();
  --dirty_entry.entry_count;
  expect(admit(dirty_entry, admitted) == AdmissionStatus::DirtyUnusedEntry, "dirty unused entry rejects");

  auto dirty_reference = make_d4_fixture();
  (void)set_text(dirty_reference.entries[0].references[0].id, "origin.repository-original");
  dirty_reference.entries[0].references[0].expected_category = EntryCategory::Origin;
  expect(admit(dirty_reference, admitted) == AdmissionStatus::DirtyUnusedReference, "dirty unused reference rejects");

  auto executable = make_d4_fixture();
  executable.entries[0].semantic = Semantic::None;
  expect(admit(executable, admitted) == AdmissionStatus::MissingDeclarativeOnly, "non-declarative cooked entry rejects");

  auto slots = make_d4_fixture();
  remove_semantic(slots, "champion.pathfinder", Semantic::AllControlSlots);
  expect(admit(slots, admitted) == AdmissionStatus::MissingControlSlots, "missing Q/W/E/R/D/F declaration rejects");

  auto d4 = make_d4_fixture();
  remove_semantic(d4, "world.d4.lattice-garden", Semantic::D4AxesAndPlanes);
  expect(admit(d4, admitted) == AdmissionStatus::MissingD4Contract, "missing D4 axes and planes rejects");

  auto traversal = make_d4_fixture();
  remove_semantic(traversal, "traversal.d4.garden-x1-x4", Semantic::D4Traversal);
  expect(admit(traversal, admitted) == AdmissionStatus::MissingTraversalContract, "unpreviewable traversal rejects");

  auto inaccessible = make_d4_fixture();
  remove_semantic(inaccessible, "tell.route-pulse", Semantic::AccessibleTell);
  expect(admit(inaccessible, admitted) == AdmissionStatus::MissingAccessibilityContract,
         "schema-invalid tell.route-pulse cannot admit without accessibility contract");

  auto unbounded_ai = make_d4_fixture();
  remove_semantic(unbounded_ai, "ghost.trailseeker", Semantic::BoundedAiAndFallback);
  expect(admit(unbounded_ai, admitted) == AdmissionStatus::MissingAiContract, "unbounded AI contract rejects");

  auto unlinked_weather = make_d4_fixture();
  remove_semantic(unlinked_weather, "weather.glass-rain", Semantic::WeatherSeasonLinked);
  expect(admit(unlinked_weather, admitted) == AdmissionStatus::MissingWeatherContract, "weather without seasonal linkage rejects");

  auto noncausal_quest = make_d4_fixture();
  remove_semantic(noncausal_quest, "quest.route-song-restoration", Semantic::CausalQuest);
  expect(admit(noncausal_quest, admitted) == AdmissionStatus::MissingCausalQuest, "noncausal quest rejects");

  auto uncapped = make_d4_fixture();
  remove_semantic(uncapped, "anchor.garden-gate", Semantic::PerformanceCap);
  expect(admit(uncapped, admitted) == AdmissionStatus::MissingPerformanceCap, "uncapped active content rejects");

  auto invalid_parent = make_d4_fixture();
  invalid_parent.header.content_generation = 2U;
  expect(admit(invalid_parent, admitted) == AdmissionStatus::InvalidGenerationChain, "unlinked parent head rejects");

  auto foreign_catalog = make_d4_fixture();
  (void)set_text(foreign_catalog.header.catalog_id, "catalog.foreign");
  expect(admit(foreign_catalog, admitted) == AdmissionStatus::CatalogIdentityMismatch,
         "header catalog identity must match admitted catalog entry");

  auto dirty_schema = make_d4_fixture();
  dirty_schema.header.schema_id.bytes[dirty_schema.header.schema_id.size + 1U] = 'x';
  expect(admit(dirty_schema, admitted) == AdmissionStatus::InvalidSchema,
         "dirty unused schema bytes reject");
}

}  // namespace

int main() {
  test_admission_lookup_and_vectors();
  test_negative_controls();
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
