#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace latticewake::persistence::atomic_store {

// Store orchestration never accepts caller-selected leaf paths.  Keeping the
// complete namespace here makes traversal and alternate-stream syntax
// unrepresentable after a private directory has been opened.
enum class StoreEntry : std::uint8_t {
  Lock,
  Current,
  Previous,
  Pending,
  Intent,
  IntentPending,
};

[[nodiscard]] constexpr std::string_view entry_name(StoreEntry entry) noexcept {
  switch (entry) {
    case StoreEntry::Lock: return "store.lock";
    case StoreEntry::Current: return "current.lwrs";
    case StoreEntry::Previous: return "previous.lwrs";
    case StoreEntry::Pending: return "pending.lwrs";
    case StoreEntry::Intent: return "intent.bin";
    case StoreEntry::IntentPending: return "intent.pending";
  }
  return {};
}

enum class FileStatus : std::uint8_t {
  Ok,
  Missing,
  AlreadyExists,
  Busy,
  PermissionDenied,
  NoSpace,
  CrossDevice,
  Symlink,
  WrongType,
  Insecure,
  Interrupted,
  Unsupported,
  IoError,
};

struct EntryMetadata {
  std::uint64_t size = 0;
  std::uint64_t device = 0;
  std::uint64_t inode = 0;
  std::uint32_t link_count = 0;
};

class PlatformFileOps {
 public:
  using Handle = std::intptr_t;
  static constexpr Handle kInvalidHandle = static_cast<Handle>(-1);

  virtual ~PlatformFileOps() = default;

  // root is an already-opened, private, same-volume directory handle.
  virtual FileStatus acquire_lock(Handle root, Handle& lock) noexcept = 0;
  virtual FileStatus open_read(Handle root, StoreEntry entry, Handle& file,
                               EntryMetadata& metadata) noexcept = 0;
  virtual FileStatus create_exclusive(Handle root, StoreEntry entry,
                                      Handle& file) noexcept = 0;
  virtual FileStatus metadata(Handle file, EntryMetadata& result) noexcept = 0;
  virtual FileStatus read(Handle file, std::span<std::byte> output,
                          std::size_t& transferred) noexcept = 0;
  virtual FileStatus write(Handle file, std::span<const std::byte> input,
                           std::size_t& transferred) noexcept = 0;
  virtual FileStatus sync_file(Handle file) noexcept = 0;
  virtual FileStatus sync_directory(Handle root) noexcept = 0;
  virtual FileStatus replace(Handle root, StoreEntry source,
                             StoreEntry destination) noexcept = 0;
  virtual FileStatus remove(Handle root, StoreEntry entry) noexcept = 0;
  virtual void close(Handle& handle) noexcept = 0;
};

#if defined(__linux__)

class LinuxFileOps final : public PlatformFileOps {
 public:
  FileStatus acquire_lock(Handle root, Handle& lock) noexcept override;
  FileStatus open_read(Handle root, StoreEntry entry, Handle& file,
                       EntryMetadata& metadata) noexcept override;
  FileStatus create_exclusive(Handle root, StoreEntry entry,
                              Handle& file) noexcept override;
  FileStatus metadata(Handle file, EntryMetadata& result) noexcept override;
  FileStatus read(Handle file, std::span<std::byte> output,
                  std::size_t& transferred) noexcept override;
  FileStatus write(Handle file, std::span<const std::byte> input,
                   std::size_t& transferred) noexcept override;
  FileStatus sync_file(Handle file) noexcept override;
  FileStatus sync_directory(Handle root) noexcept override;
  FileStatus replace(Handle root, StoreEntry source,
                     StoreEntry destination) noexcept override;
  FileStatus remove(Handle root, StoreEntry entry) noexcept override;
  void close(Handle& handle) noexcept override;
};

// Bootstrap helper for the Linux host implementation.  It accepts only an
// absolute, lexically traversal-free path and rejects a symlink/reparse-like
// final component.  Production callers should derive this path from the
// platform's per-user data root, not from game content or network input.
[[nodiscard]] FileStatus open_linux_private_directory(
    std::string_view absolute_path, PlatformFileOps::Handle& root,
    bool create_final_if_missing = false) noexcept;

void close_linux_directory(PlatformFileOps::Handle& root) noexcept;

#endif

}  // namespace latticewake::persistence::atomic_store
