#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "content/catalog/catalog.hpp"
#include "content/catalog/d4_fixture.hpp"
#include "content/runtime/receipt_loader.hpp"

namespace {

using namespace latticewake::content;
constexpr std::uint64_t kFixtureDigest = 7555807121937391451ULL;
constexpr char kSha256[] = "481e622897c5a862a1a097f3b9f3666d2cdce5a238ec5f8f6233e3174dc40fa5";
int failures = 0;

void expect(bool condition, std::string_view message) {
  if (!condition) { std::cerr << "FAILED: " << message << '\n'; ++failures; }
}

std::vector<std::byte> fixture_bytes() {
  catalog::Catalog admitted{};
  expect(catalog::admit(catalog::make_d4_fixture(), admitted) == catalog::AdmissionStatus::Valid,
         "fixture admits");
  catalog::CanonicalBytes canonical{};
  expect(catalog::encode_canonical(admitted, canonical) == catalog::AdmissionStatus::Valid,
         "fixture encodes");
  return {canonical.bytes.begin(), canonical.bytes.begin() + canonical.size};
}

void write_bytes(const std::filesystem::path& file, std::span<const std::byte> bytes) {
  std::ofstream output(file, std::ios::binary | std::ios::trunc);
  output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

void write_text(const std::filesystem::path& file, std::string_view text) {
  std::ofstream output(file, std::ios::binary | std::ios::trunc);
  output.write(text.data(), static_cast<std::streamsize>(text.size()));
}

std::string receipt(std::string object = std::string("objects/") + kSha256 + ".ltc",
                    std::string_view sha = kSha256, std::uint64_t bytes = 10109U,
                    std::string_view fnv = "68db9e8b8671df5b") {
  return "{\"schema\":\"latticewake/content-cooker-receipt/v1\",\"content_generation\":1,\"cooked\":{"
         "\"format\":\"LTC1\",\"bytes\":" + std::to_string(bytes) + ",\"sha256\":\"" +
         std::string(sha) + "\",\"fnv1a64\":\"" + std::string(fnv) + "\"},\"object\":\"" +
         object + "\"}";
}

struct Sandbox {
  std::filesystem::path root;
  Sandbox() {
    std::array<char, 64> template_name{};
    std::strcpy(template_name.data(), "/tmp/latticewake-receipt-loader-XXXXXX");
    root = ::mkdtemp(template_name.data());
    std::filesystem::create_directory(root / "objects");
  }
  ~Sandbox() { std::error_code error; std::filesystem::remove_all(root, error); }
  void populate() {
    const auto bytes = fixture_bytes();
    write_bytes(root / "objects" / (std::string(kSha256) + ".ltc"), bytes);
    write_text(root / "catalog.receipt.json", receipt());
    ::chmod(root.c_str(), 0700);
    ::chmod((root / "objects").c_str(), 0700);
    ::chmod((root / "catalog.receipt.json").c_str(), 0600);
    ::chmod((root / "objects" / (std::string(kSha256) + ".ltc")).c_str(), 0600);
  }
};

void expect_unchanged(const std::filesystem::path& root, runtime::ReceiptLoadStatus status,
                      std::string_view message) {
  auto cooked = catalog::make_d4_fixture();
  (void)catalog::set_text(cooked.header.catalog_id, "catalog.sentinel");
  catalog::Catalog admitted{};
  expect(catalog::admit(catalog::make_d4_fixture(), admitted) == catalog::AdmissionStatus::Valid,
         "sentinel admission");
  const auto result = runtime::load_catalog_receipt(root.string(), cooked, admitted);
  expect(result.status == status, message);
  expect(cooked.header.catalog_id.view() == "catalog.sentinel", "failure preserves cooked output");
  expect(admitted.header.catalog_id.view() == "catalog.slice-d4.1", "failure preserves admitted output");
}

void test_success_and_exact_vector() {
  Sandbox sandbox{};
  sandbox.populate();
  catalog::CookedCatalog cooked{};
  catalog::Catalog admitted{};
  const auto result = runtime::load_catalog_receipt(sandbox.root.string(), cooked, admitted);
  expect(result.status == runtime::ReceiptLoadStatus::Valid, "receipt loader admits published object");
  expect(result.cooked.canonical_digest == kFixtureDigest && result.object_bytes == 10109U &&
             result.content_generation == 1U, "loader preserves exact 67-entry/247-reference receipt identity vector");
  expect(cooked.entry_count == 67U && admitted.entry_count == 67U,
         "loader only publishes fully admitted native catalog");
}

void test_receipt_and_object_rejections() {
  Sandbox sandbox{};
  sandbox.populate();
  write_text(sandbox.root / "catalog.receipt.json", receipt("objects/../escape.ltc"));
  expect_unchanged(sandbox.root, runtime::ReceiptLoadStatus::ReceiptFieldsInvalid, "path traversal receipt rejects");
  write_text(sandbox.root / "catalog.receipt.json", "{\"schema\":\"latticewake/content-cooker-receipt/v1\"}");
  expect_unchanged(sandbox.root, runtime::ReceiptLoadStatus::ReceiptMalformed, "truncated receipt rejects");
  write_text(sandbox.root / "catalog.receipt.json", receipt("objects/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.ltc"));
  expect_unchanged(sandbox.root, runtime::ReceiptLoadStatus::ReceiptFieldsInvalid, "object must match receipt SHA address");
  sandbox.populate();
  const auto object = sandbox.root / "objects" / (std::string(kSha256) + ".ltc");
  std::array<std::byte, 1> corrupt = {std::byte{1U}};
  write_bytes(object, corrupt);
  expect_unchanged(sandbox.root, runtime::ReceiptLoadStatus::ObjectSizeMismatch, "truncated object rejects before decode");
  sandbox.populate();
  auto bytes = fixture_bytes(); bytes.back() ^= std::byte{1U}; write_bytes(object, bytes);
  expect_unchanged(sandbox.root, runtime::ReceiptLoadStatus::ObjectSha256Mismatch, "corrupt object rejects SHA before LTC1");
  sandbox.populate();
  write_text(sandbox.root / "catalog.receipt.json", receipt(std::string("objects/") + kSha256 + ".ltc", kSha256, 10109U,
                                                            "0000000000000000"));
  expect_unchanged(sandbox.root, runtime::ReceiptLoadStatus::ObjectFNVInvalid, "wrong FNV identity rejects");
}

void test_hostile_types_and_permissions() {
  Sandbox sandbox{};
  sandbox.populate();
  const auto object = sandbox.root / "objects" / (std::string(kSha256) + ".ltc");
  const auto link = sandbox.root / "catalog.receipt.json.link";
  std::filesystem::rename(sandbox.root / "catalog.receipt.json", link);
  std::filesystem::create_symlink(link.filename(), sandbox.root / "catalog.receipt.json");
  expect_unchanged(sandbox.root, runtime::ReceiptLoadStatus::ReceiptOpenFailed, "receipt symlink rejects with no follow");
  std::filesystem::remove(sandbox.root / "catalog.receipt.json");
  std::filesystem::rename(link, sandbox.root / "catalog.receipt.json");
  std::filesystem::create_hard_link(object, sandbox.root / "objects" / "extra.ltc");
  expect_unchanged(sandbox.root, runtime::ReceiptLoadStatus::ObjectInsecure, "hard-linked object rejects");
  std::filesystem::remove(sandbox.root / "objects" / "extra.ltc");
  ::chmod(object.c_str(), 0660);
  expect_unchanged(sandbox.root, runtime::ReceiptLoadStatus::ObjectInsecure, "group writable object rejects");
  ::chmod(object.c_str(), 0600);
  std::filesystem::remove(object);
  expect(::mkfifo(object.c_str(), 0600) == 0, "FIFO setup succeeds");
  expect_unchanged(sandbox.root, runtime::ReceiptLoadStatus::ObjectInsecure, "FIFO rejects without blocking");
  expect_unchanged(std::filesystem::path("relative"), runtime::ReceiptLoadStatus::InvalidRootPath,
                   "relative package root rejects");
}

void test_toctou_never_publishes_partial_object() {
  Sandbox sandbox{};
  sandbox.populate();
  const auto object = sandbox.root / "objects" / (std::string(kSha256) + ".ltc");
  const auto good = fixture_bytes();
  auto corrupt = good;
  corrupt[100] ^= std::byte{1U};
  const pid_t writer = ::fork();
  expect(writer >= 0, "TOCTOU writer starts");
  if (writer == 0) {
    for (int index = 0; index < 1000; ++index) write_bytes(object, index % 2 == 0 ? good : corrupt);
    std::_Exit(EXIT_SUCCESS);
  }
  for (int index = 0; index < 100; ++index) {
    auto cooked = catalog::make_d4_fixture();
    (void)catalog::set_text(cooked.header.catalog_id, "catalog.sentinel");
    catalog::Catalog admitted{};
    (void)catalog::admit(catalog::make_d4_fixture(), admitted);
    const auto result = runtime::load_catalog_receipt(sandbox.root.string(), cooked, admitted);
    const bool accepted = result.status == runtime::ReceiptLoadStatus::Valid;
    const bool rejected = result.status == runtime::ReceiptLoadStatus::ObjectInsecure ||
                          result.status == runtime::ReceiptLoadStatus::ObjectReadFailed ||
                          result.status == runtime::ReceiptLoadStatus::ObjectChanged ||
                          result.status == runtime::ReceiptLoadStatus::ObjectSizeMismatch ||
                          result.status == runtime::ReceiptLoadStatus::ObjectSha256Mismatch;
    expect(accepted || rejected, "TOCTOU race admits only complete verified object or fails closed");
    if (accepted) expect(cooked.entry_count == 67U && admitted.entry_count == 67U, "TOCTOU success is complete vector");
    else expect(cooked.header.catalog_id.view() == "catalog.sentinel", "TOCTOU failure preserves output");
  }
  int status = 0;
  expect(::waitpid(writer, &status, 0) == writer && WIFEXITED(status) && WEXITSTATUS(status) == 0,
         "TOCTOU writer exits cleanly");
}

}  // namespace

int main() {
  test_success_and_exact_vector();
  test_receipt_and_object_rejections();
  test_hostile_types_and_permissions();
  test_toctou_never_publishes_partial_object();
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
