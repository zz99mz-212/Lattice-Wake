#include "content/runtime/receipt_loader.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

#if defined(__linux__)
#include <cerrno>
#include <climits>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace latticewake::content::runtime {
namespace {

constexpr std::size_t kMaximumReceiptBytes = 64U * 1024U;
constexpr std::size_t kSha256Bytes = 32U;
constexpr std::uint64_t kFnvOffset = 14695981039346656037ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

struct ReceiptFields {
  std::uint32_t generation = 0;
  std::uint64_t bytes = 0;
  std::uint64_t fnv = 0;
  std::array<std::uint8_t, kSha256Bytes> sha256{};
  std::array<char, 80> object{};
  std::size_t object_size = 0;
};

[[nodiscard]] constexpr bool ascii_hex(char value) noexcept {
  return (value >= '0' && value <= '9') || (value >= 'a' && value <= 'f');
}

[[nodiscard]] bool parse_hex64(std::span<const char> text, std::uint64_t& value) noexcept {
  if (text.size() != 16U) return false;
  value = 0;
  for (const char character : text) {
    std::uint8_t digit = 0;
    if (character >= '0' && character <= '9') digit = static_cast<std::uint8_t>(character - '0');
    else if (character >= 'a' && character <= 'f') digit = static_cast<std::uint8_t>(character - 'a' + 10);
    else return false;
    value = (value << 4U) | digit;
  }
  return true;
}

[[nodiscard]] bool parse_sha256(std::span<const char> text,
                                std::array<std::uint8_t, kSha256Bytes>& value) noexcept {
  if (text.size() != kSha256Bytes * 2U) return false;
  for (std::size_t index = 0; index < kSha256Bytes; ++index) {
    const char high = text[index * 2U];
    const char low = text[index * 2U + 1U];
    if (!ascii_hex(high) || !ascii_hex(low)) return false;
    const auto digit = [](char character) constexpr -> std::uint8_t {
      return character <= '9' ? static_cast<std::uint8_t>(character - '0')
                              : static_cast<std::uint8_t>(character - 'a' + 10);
    };
    value[index] = static_cast<std::uint8_t>((digit(high) << 4U) | digit(low));
  }
  return true;
}

class Json {
 public:
  explicit Json(std::span<const char> bytes) noexcept : bytes_(bytes) {}

  [[nodiscard]] bool root(ReceiptFields& fields) noexcept {
    skip_space();
    if (!consume('{')) return false;
    bool schema = false;
    bool generation = false;
    bool object = false;
    bool cooked = false;
    bool first = true;
    while (!consume('}')) {
      if (!first && !consume(',')) return false;
      first = false;
      std::span<const char> key{};
      if (!string(key) || !consume(':')) return false;
      if (equal(key, "schema")) {
        std::span<const char> value{};
        if (schema || !string(value) || !equal(value, "latticewake/content-cooker-receipt/v1")) return false;
        schema = true;
      } else if (equal(key, "content_generation")) {
        if (generation || !integer(fields.generation) || fields.generation == 0U) return false;
        generation = true;
      } else if (equal(key, "object")) {
        std::span<const char> value{};
        if (object || !string(value) || value.size() >= fields.object.size()) return false;
        std::memcpy(fields.object.data(), value.data(), value.size());
        fields.object_size = value.size();
        object = true;
      } else if (equal(key, "cooked")) {
        if (cooked || !cooked_fields(fields)) return false;
        cooked = true;
      } else if (!skip_value(0U)) {
        return false;
      }
    }
    skip_space();
    return cursor_ == bytes_.size() && schema && generation && object && cooked;
  }

 private:
  [[nodiscard]] static bool equal(std::span<const char> left, const char* right) noexcept {
    const std::size_t size = std::strlen(right);
    return left.size() == size && std::memcmp(left.data(), right, size) == 0;
  }

  void skip_space() noexcept {
    while (cursor_ < bytes_.size() && (bytes_[cursor_] == ' ' || bytes_[cursor_] == '\n' ||
                                       bytes_[cursor_] == '\r' || bytes_[cursor_] == '\t')) ++cursor_;
  }

  [[nodiscard]] bool consume(char expected) noexcept {
    skip_space();
    if (cursor_ == bytes_.size() || bytes_[cursor_] != expected) return false;
    ++cursor_;
    return true;
  }

  [[nodiscard]] bool string(std::span<const char>& value) noexcept {
    skip_space();
    if (cursor_ == bytes_.size() || bytes_[cursor_++] != '"') return false;
    const std::size_t start = cursor_;
    while (cursor_ < bytes_.size() && bytes_[cursor_] != '"') {
      const unsigned char character = static_cast<unsigned char>(bytes_[cursor_]);
      if (character < 0x20U || character == '\\') return false;
      ++cursor_;
    }
    if (cursor_ == bytes_.size()) return false;
    value = bytes_.subspan(start, cursor_ - start);
    ++cursor_;
    return true;
  }

  [[nodiscard]] bool integer(std::uint32_t& value) noexcept {
    skip_space();
    if (cursor_ == bytes_.size() || bytes_[cursor_] < '0' || bytes_[cursor_] > '9') return false;
    std::uint64_t candidate = 0;
    const std::size_t start = cursor_;
    while (cursor_ < bytes_.size() && bytes_[cursor_] >= '0' && bytes_[cursor_] <= '9') {
      candidate = candidate * 10U + static_cast<std::uint64_t>(bytes_[cursor_] - '0');
      if (candidate > UINT32_MAX) return false;
      ++cursor_;
    }
    if (cursor_ - start > 1U && bytes_[start] == '0') return false;
    value = static_cast<std::uint32_t>(candidate);
    return true;
  }

  [[nodiscard]] bool cooked_fields(ReceiptFields& fields) noexcept {
    if (!consume('{')) return false;
    bool bytes = false;
    bool sha256 = false;
    bool fnv = false;
    bool first = true;
    while (!consume('}')) {
      if (!first && !consume(',')) return false;
      first = false;
      std::span<const char> key{};
      if (!string(key) || !consume(':')) return false;
      if (equal(key, "bytes")) {
        std::uint32_t number = 0;
        if (bytes || !integer(number) || number == 0U) return false;
        fields.bytes = number;
        bytes = true;
      } else if (equal(key, "sha256")) {
        std::span<const char> value{};
        if (sha256 || !string(value) || !parse_sha256(value, fields.sha256)) return false;
        sha256 = true;
      } else if (equal(key, "fnv1a64")) {
        std::span<const char> value{};
        if (fnv || !string(value) || !parse_hex64(value, fields.fnv)) return false;
        fnv = true;
      } else if (!skip_value(1U)) {
        return false;
      }
    }
    return bytes && sha256 && fnv;
  }

  [[nodiscard]] bool literal(const char* text) noexcept {
    const std::size_t size = std::strlen(text);
    if (bytes_.size() - cursor_ < size || std::memcmp(bytes_.data() + cursor_, text, size) != 0) return false;
    cursor_ += size;
    return true;
  }

  [[nodiscard]] bool skip_number() noexcept {
    skip_space();
    const std::size_t start = cursor_;
    if (cursor_ < bytes_.size() && bytes_[cursor_] == '-') ++cursor_;
    if (cursor_ == bytes_.size() || bytes_[cursor_] < '0' || bytes_[cursor_] > '9') return false;
    while (cursor_ < bytes_.size() && bytes_[cursor_] >= '0' && bytes_[cursor_] <= '9') ++cursor_;
    if (cursor_ < bytes_.size() && bytes_[cursor_] == '.') {
      ++cursor_;
      if (cursor_ == bytes_.size() || bytes_[cursor_] < '0' || bytes_[cursor_] > '9') return false;
      while (cursor_ < bytes_.size() && bytes_[cursor_] >= '0' && bytes_[cursor_] <= '9') ++cursor_;
    }
    if (cursor_ < bytes_.size() && (bytes_[cursor_] == 'e' || bytes_[cursor_] == 'E')) {
      ++cursor_;
      if (cursor_ < bytes_.size() && (bytes_[cursor_] == '+' || bytes_[cursor_] == '-')) ++cursor_;
      if (cursor_ == bytes_.size() || bytes_[cursor_] < '0' || bytes_[cursor_] > '9') return false;
      while (cursor_ < bytes_.size() && bytes_[cursor_] >= '0' && bytes_[cursor_] <= '9') ++cursor_;
    }
    return cursor_ > start;
  }

  [[nodiscard]] bool skip_value(std::uint8_t depth) noexcept {
    if (depth > 32U) return false;
    skip_space();
    if (cursor_ == bytes_.size()) return false;
    if (bytes_[cursor_] == '"') { std::span<const char> ignored{}; return string(ignored); }
    if (bytes_[cursor_] == '{') {
      ++cursor_;
      bool first = true;
      while (!consume('}')) {
        if (!first && !consume(',')) return false;
        first = false;
        std::span<const char> key{};
        if (!string(key) || !consume(':') || !skip_value(static_cast<std::uint8_t>(depth + 1U))) return false;
      }
      return true;
    }
    if (bytes_[cursor_] == '[') {
      ++cursor_;
      bool first = true;
      while (!consume(']')) {
        if (!first && !consume(',')) return false;
        first = false;
        if (!skip_value(static_cast<std::uint8_t>(depth + 1U))) return false;
      }
      return true;
    }
    return literal("true") || literal("false") || literal("null") || skip_number();
  }

  std::span<const char> bytes_;
  std::size_t cursor_ = 0;
};

// Original bounded SHA-256 implementation following FIPS PUB 180-4 §6.2.2.
[[nodiscard]] constexpr std::uint32_t rotate_right(std::uint32_t value, std::uint32_t count) noexcept {
  return (value >> count) | (value << (32U - count));
}

void sha_block(const std::uint8_t* block, std::array<std::uint32_t, 8>& hash) noexcept {
  static constexpr std::array<std::uint32_t, 64> k = {
    0x428a2f98U,0x71374491U,0xb5c0fbcfU,0xe9b5dba5U,0x3956c25bU,0x59f111f1U,0x923f82a4U,0xab1c5ed5U,
    0xd807aa98U,0x12835b01U,0x243185beU,0x550c7dc3U,0x72be5d74U,0x80deb1feU,0x9bdc06a7U,0xc19bf174U,
    0xe49b69c1U,0xefbe4786U,0x0fc19dc6U,0x240ca1ccU,0x2de92c6fU,0x4a7484aaU,0x5cb0a9dcU,0x76f988daU,
    0x983e5152U,0xa831c66dU,0xb00327c8U,0xbf597fc7U,0xc6e00bf3U,0xd5a79147U,0x06ca6351U,0x14292967U,
    0x27b70a85U,0x2e1b2138U,0x4d2c6dfcU,0x53380d13U,0x650a7354U,0x766a0abbU,0x81c2c92eU,0x92722c85U,
    0xa2bfe8a1U,0xa81a664bU,0xc24b8b70U,0xc76c51a3U,0xd192e819U,0xd6990624U,0xf40e3585U,0x106aa070U,
    0x19a4c116U,0x1e376c08U,0x2748774cU,0x34b0bcb5U,0x391c0cb3U,0x4ed8aa4aU,0x5b9cca4fU,0x682e6ff3U,
    0x748f82eeU,0x78a5636fU,0x84c87814U,0x8cc70208U,0x90befffaU,0xa4506cebU,0xbef9a3f7U,0xc67178f2U};
  std::array<std::uint32_t, 64> words{};
  for (std::size_t index = 0; index < 16U; ++index) {
    words[index] = (static_cast<std::uint32_t>(block[index * 4U]) << 24U) |
                   (static_cast<std::uint32_t>(block[index * 4U + 1U]) << 16U) |
                   (static_cast<std::uint32_t>(block[index * 4U + 2U]) << 8U) | block[index * 4U + 3U];
  }
  for (std::size_t index = 16U; index < words.size(); ++index) {
    const auto s0 = rotate_right(words[index - 15U], 7U) ^ rotate_right(words[index - 15U], 18U) ^ (words[index - 15U] >> 3U);
    const auto s1 = rotate_right(words[index - 2U], 17U) ^ rotate_right(words[index - 2U], 19U) ^ (words[index - 2U] >> 10U);
    words[index] = words[index - 16U] + s0 + words[index - 7U] + s1;
  }
  auto a = hash[0]; auto b = hash[1]; auto c = hash[2]; auto d = hash[3];
  auto e = hash[4]; auto f = hash[5]; auto g = hash[6]; auto h = hash[7];
  for (std::size_t index = 0; index < words.size(); ++index) {
    const auto s1 = rotate_right(e, 6U) ^ rotate_right(e, 11U) ^ rotate_right(e, 25U);
    const auto choice = (e & f) ^ (~e & g);
    const auto temp1 = h + s1 + choice + k[index] + words[index];
    const auto s0 = rotate_right(a, 2U) ^ rotate_right(a, 13U) ^ rotate_right(a, 22U);
    const auto majority = (a & b) ^ (a & c) ^ (b & c);
    const auto temp2 = s0 + majority;
    h = g; g = f; f = e; e = d + temp1; d = c; c = b; b = a; a = temp1 + temp2;
  }
  hash[0] += a; hash[1] += b; hash[2] += c; hash[3] += d;
  hash[4] += e; hash[5] += f; hash[6] += g; hash[7] += h;
}

[[nodiscard]] std::array<std::uint8_t, kSha256Bytes> sha256(std::span<const std::byte> bytes) noexcept {
  std::array<std::uint32_t, 8> hash = {0x6a09e667U,0xbb67ae85U,0x3c6ef372U,0xa54ff53aU,
                                       0x510e527fU,0x9b05688cU,0x1f83d9abU,0x5be0cd19U};
  std::size_t cursor = 0;
  while (bytes.size() - cursor >= 64U) {
    std::array<std::uint8_t, 64> block{};
    for (std::size_t index = 0; index < block.size(); ++index) block[index] = std::to_integer<std::uint8_t>(bytes[cursor + index]);
    sha_block(block.data(), hash);
    cursor += block.size();
  }
  std::array<std::uint8_t, 128> last{};
  const std::size_t remaining = bytes.size() - cursor;
  for (std::size_t index = 0; index < remaining; ++index) last[index] = std::to_integer<std::uint8_t>(bytes[cursor + index]);
  last[remaining] = 0x80U;
  const std::size_t blocks = remaining + 1U + 8U <= 64U ? 1U : 2U;
  const std::uint64_t bit_size = static_cast<std::uint64_t>(bytes.size()) * 8U;
  const std::size_t length_offset = blocks * 64U - 8U;
  for (std::size_t index = 0; index < 8U; ++index) {
    last[length_offset + index] = static_cast<std::uint8_t>(bit_size >> ((7U - index) * 8U));
  }
  sha_block(last.data(), hash);
  if (blocks == 2U) sha_block(last.data() + 64U, hash);
  std::array<std::uint8_t, kSha256Bytes> output{};
  for (std::size_t index = 0; index < hash.size(); ++index) {
    output[index * 4U] = static_cast<std::uint8_t>(hash[index] >> 24U);
    output[index * 4U + 1U] = static_cast<std::uint8_t>(hash[index] >> 16U);
    output[index * 4U + 2U] = static_cast<std::uint8_t>(hash[index] >> 8U);
    output[index * 4U + 3U] = static_cast<std::uint8_t>(hash[index]);
  }
  return output;
}

[[nodiscard]] std::uint64_t fnv1a64(std::span<const std::byte> bytes) noexcept {
  std::uint64_t value = kFnvOffset;
  for (const std::byte byte : bytes) { value ^= std::to_integer<std::uint8_t>(byte); value *= kFnvPrime; }
  return value;
}

#if defined(__linux__)
[[nodiscard]] bool valid_root(std::string_view path) noexcept {
  if (path.empty() || path.front() != '/' || path.size() > PATH_MAX || path.find('\0') != std::string_view::npos) return false;
  std::size_t cursor = 1;
  while (cursor < path.size()) {
    while (cursor < path.size() && path[cursor] == '/') ++cursor;
    const std::size_t begin = cursor;
    while (cursor < path.size() && path[cursor] != '/') ++cursor;
    const auto component = path.substr(begin, cursor - begin);
    if (component == "." || component == "..") return false;
  }
  return true;
}

[[nodiscard]] int open_root(std::string_view path) noexcept {
  int current = ::open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
  if (current < 0) return -1;
  std::size_t cursor = 1;
  while (cursor < path.size()) {
    while (cursor < path.size() && path[cursor] == '/') ++cursor;
    if (cursor == path.size()) break;
    const std::size_t begin = cursor;
    while (cursor < path.size() && path[cursor] != '/') ++cursor;
    const auto component = path.substr(begin, cursor - begin);
    if (component.size() >= NAME_MAX) { ::close(current); return -1; }
    std::array<char, NAME_MAX + 1U> name{};
    std::memcpy(name.data(), component.data(), component.size());
    const int next = ::openat(current, name.data(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    ::close(current);
    if (next < 0) return -1;
    current = next;
  }
  return current;
}

[[nodiscard]] bool secure_directory(int fd) noexcept {
  struct stat data {};
  return ::fstat(fd, &data) == 0 && S_ISDIR(data.st_mode) && (data.st_mode & (S_IWGRP | S_IWOTH)) == 0;
}

[[nodiscard]] bool secure_regular(int fd, std::uint64_t maximum, struct stat& data) noexcept {
  return ::fstat(fd, &data) == 0 && S_ISREG(data.st_mode) && data.st_nlink == 1 &&
         data.st_size > 0 && static_cast<std::uint64_t>(data.st_size) <= maximum &&
         (data.st_mode & (S_IWGRP | S_IWOTH)) == 0;
}

[[nodiscard]] bool read_exact(int fd, std::span<std::byte> output) noexcept {
  std::size_t cursor = 0;
  while (cursor < output.size()) {
    const ssize_t count = ::read(fd, output.data() + cursor, output.size() - cursor);
    if (count <= 0) return false;
    cursor += static_cast<std::size_t>(count);
  }
  std::byte extra{};
  return ::read(fd, &extra, 1U) == 0;
}

[[nodiscard]] bool unchanged(int fd, const struct stat& before) noexcept {
  struct stat after {};
  return ::fstat(fd, &after) == 0 && after.st_dev == before.st_dev && after.st_ino == before.st_ino &&
         after.st_size == before.st_size && after.st_nlink == before.st_nlink &&
         after.st_mtim.tv_sec == before.st_mtim.tv_sec && after.st_mtim.tv_nsec == before.st_mtim.tv_nsec &&
         after.st_ctim.tv_sec == before.st_ctim.tv_sec && after.st_ctim.tv_nsec == before.st_ctim.tv_nsec;
}
#endif

}  // namespace

ReceiptLoadResult load_catalog_receipt(std::string_view content_root, catalog::CookedCatalog& cooked,
                                       catalog::Catalog& admitted) noexcept {
#if !defined(__linux__)
  (void)content_root; (void)cooked; (void)admitted;
  return {.status = ReceiptLoadStatus::UnsupportedPlatform};
#else
  if (!valid_root(content_root)) return {.status = ReceiptLoadStatus::InvalidRootPath};
  const int root = open_root(content_root);
  if (root < 0) return {.status = ReceiptLoadStatus::RootOpenFailed};
  if (!secure_directory(root)) { ::close(root); return {.status = ReceiptLoadStatus::RootInsecure}; }
  const int receipt = ::openat(root, "catalog.receipt.json", O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
  if (receipt < 0) { ::close(root); return {.status = ReceiptLoadStatus::ReceiptOpenFailed}; }
  struct stat receipt_stat {};
  if (::fstat(receipt, &receipt_stat) == 0 && S_ISREG(receipt_stat.st_mode) &&
      receipt_stat.st_size > static_cast<off_t>(kMaximumReceiptBytes)) {
    ::close(receipt); ::close(root); return {.status = ReceiptLoadStatus::ReceiptTooLarge};
  }
  if (!secure_regular(receipt, kMaximumReceiptBytes, receipt_stat)) { ::close(receipt); ::close(root); return {.status = ReceiptLoadStatus::ReceiptInsecure}; }
  std::array<std::byte, kMaximumReceiptBytes> receipt_bytes{};
  const auto receipt_size = static_cast<std::size_t>(receipt_stat.st_size);
  if (!read_exact(receipt, std::span(receipt_bytes).first(receipt_size))) { ::close(receipt); ::close(root); return {.status = ReceiptLoadStatus::ReceiptReadFailed}; }
  if (!unchanged(receipt, receipt_stat)) { ::close(receipt); ::close(root); return {.status = ReceiptLoadStatus::ReceiptChanged}; }
  ::close(receipt);
  ReceiptFields fields{};
  const auto receipt_chars = std::span(reinterpret_cast<const char*>(receipt_bytes.data()), receipt_size);
  if (!Json(receipt_chars).root(fields)) { ::close(root); return {.status = ReceiptLoadStatus::ReceiptMalformed}; }
  if (fields.bytes > catalog::kMaximumCanonicalBytes || fields.object_size != 76U ||
      std::memcmp(fields.object.data(), "objects/", 8U) != 0 || std::memcmp(fields.object.data() + 72U, ".ltc", 4U) != 0 ||
      !std::all_of(fields.object.begin() + 8, fields.object.begin() + 72, ascii_hex)) {
    ::close(root); return {.status = ReceiptLoadStatus::ReceiptFieldsInvalid};
  }
  std::array<char, 65> object_hash{};
  std::memcpy(object_hash.data(), fields.object.data() + 8, 64U);
  std::array<char, 65> expected_name{};
  constexpr char kHex[] = "0123456789abcdef";
  for (std::size_t index = 0; index < fields.sha256.size(); ++index) { expected_name[index * 2U] = kHex[fields.sha256[index] >> 4U]; expected_name[index * 2U + 1U] = kHex[fields.sha256[index] & 0x0fU]; }
  if (object_hash != expected_name) { ::close(root); return {.status = ReceiptLoadStatus::ReceiptFieldsInvalid}; }
  std::array<char, 69> object_name{};
  std::memcpy(object_name.data(), object_hash.data(), 64U);
  std::memcpy(object_name.data() + 64U, ".ltc", 4U);
  const int objects = ::openat(root, "objects", O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
  if (objects < 0 || !secure_directory(objects)) { if (objects >= 0) ::close(objects); ::close(root); return {.status = ReceiptLoadStatus::ObjectOpenFailed}; }
  const int object = ::openat(objects, object_name.data(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
  ::close(objects);
  if (object < 0) { ::close(root); return {.status = ReceiptLoadStatus::ObjectOpenFailed}; }
  struct stat object_stat {};
  if (::fstat(object, &object_stat) == 0 && S_ISREG(object_stat.st_mode) &&
      object_stat.st_size > static_cast<off_t>(catalog::kMaximumCanonicalBytes)) {
    ::close(object); ::close(root); return {.status = ReceiptLoadStatus::ObjectTooLarge};
  }
  if (!secure_regular(object, catalog::kMaximumCanonicalBytes, object_stat)) { ::close(object); ::close(root); return {.status = ReceiptLoadStatus::ObjectInsecure}; }
  if (static_cast<std::uint64_t>(object_stat.st_size) != fields.bytes) { ::close(object); ::close(root); return {.status = ReceiptLoadStatus::ObjectSizeMismatch}; }
  std::array<std::byte, catalog::kMaximumCanonicalBytes> object_bytes{};
  const auto object_size = static_cast<std::size_t>(object_stat.st_size);
  if (!read_exact(object, std::span(object_bytes).first(object_size))) { ::close(object); ::close(root); return {.status = ReceiptLoadStatus::ObjectReadFailed}; }
  if (!unchanged(object, object_stat)) { ::close(object); ::close(root); return {.status = ReceiptLoadStatus::ObjectChanged}; }
  ::close(object); ::close(root);
  const auto input = std::span(object_bytes).first(object_size);
  if (sha256(input) != fields.sha256) return {.status = ReceiptLoadStatus::ObjectSha256Mismatch};
  if (fnv1a64(input) != fields.fnv) return {.status = ReceiptLoadStatus::ObjectFNVInvalid};
  catalog::CookedCatalog candidate_cooked{};
  catalog::Catalog candidate_admitted{};
  const auto result = cooker::read_ltc1(input, fields.fnv, candidate_cooked, candidate_admitted);
  if (result.status != cooker::ReadStatus::Valid) return {.status = ReceiptLoadStatus::CookedRejected, .cooked = result};
  cooked = candidate_cooked;
  admitted = candidate_admitted;
  return {.status = ReceiptLoadStatus::Valid, .cooked = result, .content_generation = fields.generation, .object_bytes = fields.bytes};
#endif
}

}  // namespace latticewake::content::runtime
