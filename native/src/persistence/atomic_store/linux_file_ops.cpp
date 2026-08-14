#if defined(__linux__)

#include "persistence/atomic_store/platform_file_ops.hpp"

#include <cerrno>
#include <climits>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <string>

namespace latticewake::persistence::atomic_store {
namespace {

[[nodiscard]] int descriptor(PlatformFileOps::Handle handle) noexcept {
  return static_cast<int>(handle);
}

[[nodiscard]] FileStatus from_errno(int error) noexcept {
  switch (error) {
    case 0: return FileStatus::Ok;
    case ENOENT: return FileStatus::Missing;
    case EEXIST: return FileStatus::AlreadyExists;
    case EACCES:
    case EPERM:
    case EROFS: return FileStatus::PermissionDenied;
    case ENOSPC:
    case EDQUOT: return FileStatus::NoSpace;
    case EXDEV: return FileStatus::CrossDevice;
    case ELOOP: return FileStatus::Symlink;
    case ENOTDIR:
    case EISDIR:
    case ENXIO: return FileStatus::WrongType;
    case EINTR: return FileStatus::Interrupted;
    case EWOULDBLOCK:
#if EWOULDBLOCK != EAGAIN
    case EAGAIN:
#endif
      return FileStatus::Busy;
    default: return FileStatus::IoError;
  }
}

[[nodiscard]] FileStatus checked_metadata(int fd, int root_fd,
                                          EntryMetadata& result) noexcept {
  struct stat value {};
  struct stat root {};
  if (::fstat(fd, &value) != 0) return from_errno(errno);
  if (!S_ISREG(value.st_mode)) return FileStatus::WrongType;
  if (value.st_nlink != 1 || value.st_uid != ::geteuid() ||
      (value.st_mode & (S_IRWXG | S_IRWXO)) != 0)
    return FileStatus::Insecure;
  if (root_fd >= 0) {
    if (::fstat(root_fd, &root) != 0) return from_errno(errno);
    if (value.st_dev != root.st_dev) return FileStatus::CrossDevice;
  }
  result.size = static_cast<std::uint64_t>(value.st_size);
  result.device = static_cast<std::uint64_t>(value.st_dev);
  result.inode = static_cast<std::uint64_t>(value.st_ino);
  result.link_count = static_cast<std::uint32_t>(value.st_nlink);
  return FileStatus::Ok;
}

[[nodiscard]] bool valid_absolute_path(std::string_view path) noexcept {
  if (path.empty() || path.front() != '/' || path.size() > PATH_MAX ||
      path.find('\0') != std::string_view::npos)
    return false;
  std::size_t cursor = 1;
  while (cursor < path.size()) {
    while (cursor < path.size() && path[cursor] == '/') ++cursor;
    const std::size_t begin = cursor;
    while (cursor < path.size() && path[cursor] != '/') ++cursor;
    const std::string_view component = path.substr(begin, cursor - begin);
    if (component == "." || component == "..") return false;
  }
  return true;
}

}  // namespace

FileStatus LinuxFileOps::acquire_lock(Handle root, Handle& lock) noexcept {
  lock = kInvalidHandle;
  const int fd = ::openat(descriptor(root), entry_name(StoreEntry::Lock).data(),
                          O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK,
                          S_IRUSR | S_IWUSR);
  if (fd < 0) return from_errno(errno);
  EntryMetadata ignored{};
  const FileStatus checked = checked_metadata(fd, descriptor(root), ignored);
  if (checked != FileStatus::Ok) {
    ::close(fd);
    return checked;
  }
  if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
    const FileStatus result = from_errno(errno);
    ::close(fd);
    return result == FileStatus::IoError ? FileStatus::Busy : result;
  }
  lock = static_cast<Handle>(fd);
  return FileStatus::Ok;
}

FileStatus LinuxFileOps::open_read(Handle root, StoreEntry entry, Handle& file,
                                   EntryMetadata& result) noexcept {
  file = kInvalidHandle;
  const int fd = ::openat(descriptor(root), entry_name(entry).data(),
                          O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
  if (fd < 0) return from_errno(errno);
  const FileStatus checked = checked_metadata(fd, descriptor(root), result);
  if (checked != FileStatus::Ok) {
    ::close(fd);
    return checked;
  }
  file = static_cast<Handle>(fd);
  return FileStatus::Ok;
}

FileStatus LinuxFileOps::create_exclusive(Handle root, StoreEntry entry,
                                          Handle& file) noexcept {
  file = kInvalidHandle;
  const int fd = ::openat(descriptor(root), entry_name(entry).data(),
                          O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW |
                              O_NONBLOCK,
                          S_IRUSR | S_IWUSR);
  if (fd < 0) return from_errno(errno);
  EntryMetadata ignored{};
  const FileStatus checked = checked_metadata(fd, descriptor(root), ignored);
  if (checked != FileStatus::Ok) {
    ::close(fd);
    return checked;
  }
  file = static_cast<Handle>(fd);
  return FileStatus::Ok;
}

FileStatus LinuxFileOps::metadata(Handle file, EntryMetadata& result) noexcept {
  return checked_metadata(descriptor(file), -1, result);
}

FileStatus LinuxFileOps::read(Handle file, std::span<std::byte> output,
                              std::size_t& transferred) noexcept {
  transferred = 0;
  const ssize_t count = ::read(descriptor(file), output.data(), output.size());
  if (count < 0) return from_errno(errno);
  transferred = static_cast<std::size_t>(count);
  return FileStatus::Ok;
}

FileStatus LinuxFileOps::write(Handle file, std::span<const std::byte> input,
                               std::size_t& transferred) noexcept {
  transferred = 0;
  const ssize_t count = ::write(descriptor(file), input.data(), input.size());
  if (count < 0) return from_errno(errno);
  transferred = static_cast<std::size_t>(count);
  return count == 0 ? FileStatus::IoError : FileStatus::Ok;
}

FileStatus LinuxFileOps::sync_file(Handle file) noexcept {
  return ::fsync(descriptor(file)) == 0 ? FileStatus::Ok : from_errno(errno);
}

FileStatus LinuxFileOps::sync_directory(Handle root) noexcept {
  return ::fsync(descriptor(root)) == 0 ? FileStatus::Ok : from_errno(errno);
}

FileStatus LinuxFileOps::replace(Handle root, StoreEntry source,
                                 StoreEntry destination) noexcept {
  return ::renameat(descriptor(root), entry_name(source).data(), descriptor(root),
                    entry_name(destination).data()) == 0
             ? FileStatus::Ok
             : from_errno(errno);
}

FileStatus LinuxFileOps::remove(Handle root, StoreEntry entry) noexcept {
  return ::unlinkat(descriptor(root), entry_name(entry).data(), 0) == 0
             ? FileStatus::Ok
             : from_errno(errno);
}

void LinuxFileOps::close(Handle& handle) noexcept {
  if (handle != kInvalidHandle) {
    ::close(descriptor(handle));
    handle = kInvalidHandle;
  }
}

FileStatus open_linux_private_directory(std::string_view absolute_path,
                                        PlatformFileOps::Handle& root,
                                        bool create_final_if_missing) noexcept {
  root = PlatformFileOps::kInvalidHandle;
  if (!valid_absolute_path(absolute_path)) return FileStatus::Insecure;
  int current = ::open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
  if (current < 0) return from_errno(errno);
  try {
    std::size_t cursor = 1;
    while (cursor < absolute_path.size()) {
      while (cursor < absolute_path.size() && absolute_path[cursor] == '/') ++cursor;
      if (cursor == absolute_path.size()) break;
      const std::size_t begin = cursor;
      while (cursor < absolute_path.size() && absolute_path[cursor] != '/') ++cursor;
      const std::string component(absolute_path.substr(begin, cursor - begin));
      std::size_t tail = cursor;
      while (tail < absolute_path.size() && absolute_path[tail] == '/') ++tail;
      const bool final_component = tail == absolute_path.size();
      int next = ::openat(current, component.c_str(),
                          O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
      if (next < 0 && errno == ENOENT && create_final_if_missing &&
          final_component) {
        if (::mkdirat(current, component.c_str(), S_IRWXU) != 0 && errno != EEXIST) {
          const FileStatus failure = from_errno(errno);
          ::close(current);
          return failure;
        }
        next = ::openat(current, component.c_str(),
                        O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
      }
      if (next < 0) {
        const FileStatus failure = from_errno(errno);
        ::close(current);
        return failure;
      }
      ::close(current);
      current = next;
    }
  } catch (...) {
    ::close(current);
    return FileStatus::IoError;
  }
  struct stat value {};
  if (::fstat(current, &value) != 0) {
    const FileStatus failure = from_errno(errno);
    ::close(current);
    return failure;
  }
  if (!S_ISDIR(value.st_mode) || value.st_uid != ::geteuid() ||
      (value.st_mode & (S_IRWXG | S_IRWXO)) != 0) {
    ::close(current);
    return FileStatus::Insecure;
  }
  root = static_cast<PlatformFileOps::Handle>(current);
  return FileStatus::Ok;
}

void close_linux_directory(PlatformFileOps::Handle& root) noexcept {
  if (root != PlatformFileOps::kInvalidHandle) {
    ::close(descriptor(root));
    root = PlatformFileOps::kInvalidHandle;
  }
}

}  // namespace latticewake::persistence::atomic_store

#endif
