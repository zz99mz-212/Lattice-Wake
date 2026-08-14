#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string_view>

#include "content/binding/binding.hpp"
#include "content/catalog/d4_fixture.hpp"

namespace {

using namespace latticewake::content;
using namespace latticewake::content::binding;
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
         "D4 fixture admits before binding");
  return catalog;
}

CatalogReceipt receipt_for(const Catalog &catalog) {
  CatalogReceipt receipt{};
  expect(encode_canonical(catalog, receipt.canonical) == AdmissionStatus::Valid,
         "binding receipt canonicalizes admitted catalog");
  receipt.catalog_digest = canonical_digest(receipt.canonical);
  receipt.content_generation = catalog.header.content_generation;
  return receipt;
}

BindingResult bind_catalog(const Catalog &catalog) {
  return bind({.catalog = &catalog, .receipt = receipt_for(catalog)});
}

std::uint8_t index_of(const Catalog &catalog, std::string_view identity) {
  for (std::size_t index = 0; index < catalog.entry_count; ++index) {
    if (catalog.entries[index].id.view() == identity)
      return static_cast<std::uint8_t>(index);
  }
  expect(false, "test catalog identity exists");
  return 0xffU;
}

void replace_reference(Catalog &catalog, std::string_view source,
                       std::string_view prior, std::string_view replacement) {
  auto &entry = catalog.entries[index_of(catalog, source)];
  const auto prior_index = index_of(catalog, prior);
  const auto replacement_index = index_of(catalog, replacement);
  for (std::size_t index = 0; index < entry.reference_count; ++index) {
    if (entry.references[index] == prior_index) {
      entry.references[index] = replacement_index;
      return;
    }
  }
  expect(false, "test relationship exists");
}

bool optional_identity(std::string_view identity) {
  return identity == "champion.enemy.prism-herald" ||
         identity == "champion.enemy.choir-breaker" ||
         identity == "ability.prism-herald.route-shear" ||
         identity == "ability.choir-breaker.echo-lure" ||
         identity == "consumable.prism-court.salt" ||
         identity == "fallback.prism-herald" ||
         identity == "fallback.choir-breaker" ||
         identity == "tell.prism-herald.shear" ||
         identity == "tell.choir-breaker.lure";
}

CookedCatalog without_optional_pack() {
  auto cooked = make_d4_fixture();
  for (std::size_t entry = 0; entry < cooked.entry_count; ++entry) {
    auto &source = cooked.entries[entry];
    std::uint8_t retained = 0U;
    for (std::size_t reference = 0; reference < source.reference_count;
         ++reference) {
      if (!optional_identity(source.references[reference].id.view())) {
        source.references[retained++] = source.references[reference];
      }
    }
    source.reference_count = retained;
    for (std::size_t reference = retained; reference < source.references.size();
         ++reference) {
      source.references[reference] = {};
    }
  }
  std::uint8_t retained = 0U;
  for (std::size_t entry = 0; entry < cooked.entry_count; ++entry) {
    if (!optional_identity(cooked.entries[entry].id.view())) {
      cooked.entries[retained++] = cooked.entries[entry];
    }
  }
  cooked.entry_count = retained;
  for (std::size_t entry = retained; entry < cooked.entries.size(); ++entry)
    cooked.entries[entry] = {};
  return cooked;
}

void test_valid_binding_and_optional_removal() {
  const auto catalog = admitted_fixture();
  const auto result = bind_catalog(catalog);
  expect(result.status == BindStatus::Valid && result.d4.runtime_admissible,
         "complete D4 catalog produces immutable runtime-admissible binding "
         "image");
  expect(result.d4.catalog_digest != 0U && result.d4.content_generation == 1U &&
             result.d4.canonical_bytes == 10109U,
         "image pins exact catalog digest, generation, and canonical bytes");
  expect(result.d4.sealed_mechanics_spec_digest == kD4SealedMechanicsSpecDigest,
         "image pins the sealed D4 mechanics specification digest");
  expect(
      result.d4.capabilities[static_cast<std::size_t>(Feature::Player)]
              .available &&
          result.d4.capabilities[static_cast<std::size_t>(Feature::AbilityQ)]
              .available &&
          result.d4.capabilities[static_cast<std::size_t>(Feature::AbilityW)]
              .available &&
          result.d4.capabilities[static_cast<std::size_t>(Feature::ConsumableD)]
              .available &&
          result.d4
              .capabilities[static_cast<std::size_t>(Feature::EnemyChampions)]
              .available,
      "Pathfinder Q/W/D and complete optional Prism/Choir capability bind");
  expect(
      !result.d4.capabilities[static_cast<std::size_t>(Feature::AbilityE)]
              .available &&
          !result.d4.capabilities[static_cast<std::size_t>(Feature::AbilityR)]
               .available &&
          !result.d4
               .capabilities[static_cast<std::size_t>(Feature::ConsumableF)]
               .available,
      "reserved Pathfinder E/R/F slots never masquerade as authored actions");
  expect(result.d4.closure.required_relationship_count == 42U &&
             result.d4.closure.closure_entry_count > 0U,
         "image contains an auditable bounded relationship closure");

  Catalog base_only{};
  expect(admit(without_optional_pack(), base_only) == AdmissionStatus::Valid,
         "removing only Prism/Choir identities preserves an admitted base "
         "catalog");
  const auto removal = bind_catalog(base_only);
  expect(
      removal.status == BindStatus::Valid && removal.d4.runtime_admissible &&
          removal.d4.capabilities[static_cast<std::size_t>(Feature::Player)]
              .available &&
          removal.d4
              .capabilities[static_cast<std::size_t>(Feature::AlliedChampions)]
              .available &&
          removal.d4.capabilities[static_cast<std::size_t>(Feature::Ghosts)]
              .available &&
          removal.d4.capabilities[static_cast<std::size_t>(Feature::Bosses)]
              .available &&
          !removal.d4
               .capabilities[static_cast<std::size_t>(Feature::EnemyChampions)]
               .available,
      "optional-pack removal leaves the mandatory D4 base complete and the "
      "optional capability dormant");
}

void test_negative_controls() {
  const auto catalog = admitted_fixture();
  auto stale = receipt_for(catalog);
  ++stale.content_generation;
  expect(bind({.catalog = &catalog, .receipt = stale}).status ==
             BindStatus::StaleReceipt,
         "stale content generation receipt rejects");
  auto foreign = receipt_for(catalog);
  ++foreign.catalog_digest;
  expect(bind({.catalog = &catalog, .receipt = foreign}).status ==
             BindStatus::ForeignReceipt,
         "foreign digest receipt rejects");
  auto changed_bytes = receipt_for(catalog);
  changed_bytes.canonical.bytes[0] ^= std::byte{1U};
  expect(bind({.catalog = &catalog, .receipt = changed_bytes}).status ==
             BindStatus::CanonicalBytesMismatch,
         "digest equality never substitutes for exact canonical bytes");

  auto missing_fallback = catalog;
  replace_reference(missing_fallback, "ability.pathfinder.spectral-strike",
                    "fallback.pathfinder.spectral-strike",
                    "fallback.trailseeker");
  expect(bind_catalog(missing_fallback).status ==
             BindStatus::MissingDeterministicFallback,
         "mandatory deterministic fallback edge rejects when removed");
  auto missing_tell = catalog;
  replace_reference(missing_tell, "ability.pathfinder.route-pulse",
                    "tell.route-pulse", "tell.spectral-strike");
  expect(bind_catalog(missing_tell).status == BindStatus::MissingTypedReference,
         "mandatory readable tell edge rejects when removed");
  auto wrong_category = catalog;
  wrong_category
      .entries[index_of(wrong_category, "ability.pathfinder.route-pulse")]
      .category = EntryCategory::Consumable;
  expect(bind_catalog(wrong_category).status == BindStatus::WrongCategory,
         "stable identity with wrong category rejects");
  auto wrong_reference = catalog;
  replace_reference(wrong_reference, "champion.pathfinder",
                    "ability.pathfinder.route-pulse",
                    "ability.foldwarden.counterfold");
  expect(bind_catalog(wrong_reference).status ==
             BindStatus::MissingTypedReference,
         "wrong typed relationship rejects");
  auto inaccessible = catalog;
  auto &cue = inaccessible.entries[index_of(inaccessible, "tell.route-pulse")];
  cue.semantic = static_cast<Semantic>(
      static_cast<std::uint32_t>(cue.semantic) &
      ~static_cast<std::uint32_t>(Semantic::AccessibleTell));
  expect(bind_catalog(inaccessible).status == BindStatus::InaccessibleTell,
         "cue with no accessible disclosure rejects");

  auto partial = catalog;
  expect(
      set_text(
          partial.entries[index_of(partial, "champion.enemy.choir-breaker")].id,
          "champion.enemy.choir-breaker-x"),
      "partial optional identity remains fixed-text valid");
  expect(
      bind_catalog(partial).status == BindStatus::PartialOptionalCapability,
      "partially present optional Prism/Choir capability rejects atomically");
  auto d5 = catalog;
  d5.header.dimension = 5U;
  expect(bind_catalog(d5).status == BindStatus::D5CandidateCannotBeRuntime,
         "D5 candidate catalog cannot become the D4 runtime authority");

  auto duplicate = make_d4_fixture();
  duplicate.entries[1].id = duplicate.entries[0].id;
  Catalog rejected{};
  expect(admit(duplicate, rejected) == AdmissionStatus::DuplicateIdentity,
         "duplicate identity rejects at the catalog admission boundary before "
         "binding");
  auto duplicate_after_admission = catalog;
  duplicate_after_admission.entries[1].id =
      duplicate_after_admission.entries[0].id;
  expect(
      bind_catalog(duplicate_after_admission).status ==
          BindStatus::DuplicateIdentity,
      "binding also fail-closes a corrupted duplicate-identity catalog image");
}

} // namespace

int main() {
  static_assert(sizeof(BindingImage) <= 64U * 1024U);
  test_valid_binding_and_optional_removal();
  test_negative_controls();
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
