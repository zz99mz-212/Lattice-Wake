#include "persistence/atomic_store/atomic_store.hpp"
#include "persistence/artifact.hpp"
#include "sim/tick/simulation.hpp"

#if !defined(__linux__)
#error "The SAV-002 host test currently has Linux-only evidence"
#endif

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <array>
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <limits>
#include <span>
#include <string>
#include <vector>

namespace store = latticewake::persistence::atomic_store;

namespace {

int failures = 0;

void expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    ++failures;
  }
}

class FixtureVerifier final : public store::ArtifactVerifier {
 public:
  bool verify(std::span<const std::byte> bytes,
              store::VerifiedArtifact& result) noexcept override {
    if (bytes.size() < 16U || bytes[0] != std::byte{'T'} ||
        bytes[1] != std::byte{'S'} || bytes[2] != std::byte{'A'} ||
        bytes[3] != std::byte{'V'})
      return false;
    std::uint64_t value = 0;
    for (std::size_t index = 0; index < 8U; ++index)
      value |= static_cast<std::uint64_t>(
                   static_cast<std::uint8_t>(bytes[8U + index]))
               << (index * 8U);
    if (value == 0U) return false;
    result.identity = value;
    return true;
  }
};

class Cancel final : public store::Cancellation {
 public:
  bool requested() const noexcept override { return requested_; }
  bool requested_ = false;
};

class TemporaryDirectory final {
 public:
  TemporaryDirectory() {
    std::array<char, 64> pattern{};
    const char* source = "/tmp/latticewake-atomic-XXXXXX";
    std::memcpy(pattern.data(), source, std::strlen(source) + 1U);
    char* created = ::mkdtemp(pattern.data());
    if (created != nullptr) path = created;
  }
  ~TemporaryDirectory() {
    if (!path.empty()) std::filesystem::remove_all(path);
  }
  TemporaryDirectory(const TemporaryDirectory&) = delete;
  TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;
  std::string path;
};

[[nodiscard]] std::vector<std::byte> artifact(std::uint64_t identity,
                                              std::size_t size = 131071U) {
  std::vector<std::byte> bytes(size, std::byte{0x5a});
  bytes[0] = std::byte{'T'};
  bytes[1] = std::byte{'S'};
  bytes[2] = std::byte{'A'};
  bytes[3] = std::byte{'V'};
  for (std::size_t index = 0; index < 8U; ++index)
    bytes[8U + index] =
        static_cast<std::byte>((identity >> (index * 8U)) & 0xffU);
  return bytes;
}

struct OpenRoot final {
  explicit OpenRoot(const std::string& path) {
    status = store::open_linux_private_directory(path, handle);
  }
  ~OpenRoot() { store::close_linux_directory(handle); }
  store::FileStatus status = store::FileStatus::IoError;
  store::PlatformFileOps::Handle handle = store::PlatformFileOps::kInvalidHandle;
};

class FailingOps final : public store::PlatformFileOps {
 public:
  explicit FailingOps(
      std::size_t fail_mutation = std::numeric_limits<std::size_t>::max())
      : fail_mutation_(fail_mutation) {}

  [[nodiscard]] std::size_t mutation_count() const noexcept { return mutation_; }
  [[nodiscard]] bool fault_reached() const noexcept { return fault_reached_; }

  store::FileStatus acquire_lock(Handle root, Handle& lock) noexcept override {
    return inner_.acquire_lock(root, lock);
  }
  store::FileStatus open_read(Handle root, store::StoreEntry entry, Handle& file,
                              store::EntryMetadata& metadata) noexcept override {
    return inner_.open_read(root, entry, file, metadata);
  }
  store::FileStatus create_exclusive(Handle root, store::StoreEntry entry,
                                     Handle& file) noexcept override {
    if (fail()) return store::FileStatus::NoSpace;
    return inner_.create_exclusive(root, entry, file);
  }
  store::FileStatus metadata(Handle file,
                             store::EntryMetadata& result) noexcept override {
    return inner_.metadata(file, result);
  }
  store::FileStatus read(Handle file, std::span<std::byte> output,
                         std::size_t& transferred) noexcept override {
    return inner_.read(file, output, transferred);
  }
  store::FileStatus write(Handle file, std::span<const std::byte> input,
                          std::size_t& transferred) noexcept override {
    if (fail()) {
      transferred = 0;
      return store::FileStatus::NoSpace;
    }
    return inner_.write(file, input, transferred);
  }
  store::FileStatus sync_file(Handle file) noexcept override {
    if (fail()) return store::FileStatus::IoError;
    return inner_.sync_file(file);
  }
  store::FileStatus sync_directory(Handle root) noexcept override {
    if (fail()) return store::FileStatus::IoError;
    return inner_.sync_directory(root);
  }
  store::FileStatus replace(Handle root, store::StoreEntry source,
                            store::StoreEntry destination) noexcept override {
    if (fail()) return store::FileStatus::IoError;
    return inner_.replace(root, source, destination);
  }
  store::FileStatus remove(Handle root, store::StoreEntry entry) noexcept override {
    if (fail()) return store::FileStatus::IoError;
    return inner_.remove(root, entry);
  }
  void close(Handle& handle) noexcept override { inner_.close(handle); }

 private:
  bool fail() noexcept {
    const bool selected = mutation_ == fail_mutation_;
    ++mutation_;
    if (selected) fault_reached_ = true;
    return selected;
  }
  store::LinuxFileOps inner_{};
  std::size_t fail_mutation_ = 0;
  std::size_t mutation_ = 0;
  bool fault_reached_ = false;
};

class PartialWriteOps final : public store::PlatformFileOps {
 public:
  store::FileStatus acquire_lock(Handle root, Handle& lock) noexcept override {
    return inner_.acquire_lock(root, lock);
  }
  store::FileStatus open_read(Handle root, store::StoreEntry entry, Handle& file,
                              store::EntryMetadata& metadata) noexcept override {
    return inner_.open_read(root, entry, file, metadata);
  }
  store::FileStatus create_exclusive(Handle root, store::StoreEntry entry,
                                     Handle& file) noexcept override {
    return inner_.create_exclusive(root, entry, file);
  }
  store::FileStatus metadata(Handle file,
                             store::EntryMetadata& result) noexcept override {
    return inner_.metadata(file, result);
  }
  store::FileStatus read(Handle file, std::span<std::byte> output,
                         std::size_t& transferred) noexcept override {
    return inner_.read(file, output, transferred);
  }
  store::FileStatus write(Handle file, std::span<const std::byte> input,
                          std::size_t& transferred) noexcept override {
    ++write_calls;
    return inner_.write(file, input.first(std::min<std::size_t>(input.size(), 7U)),
                        transferred);
  }
  store::FileStatus sync_file(Handle file) noexcept override {
    return inner_.sync_file(file);
  }
  store::FileStatus sync_directory(Handle root) noexcept override {
    return inner_.sync_directory(root);
  }
  store::FileStatus replace(Handle root, store::StoreEntry source,
                            store::StoreEntry destination) noexcept override {
    return inner_.replace(root, source, destination);
  }
  store::FileStatus remove(Handle root, store::StoreEntry entry) noexcept override {
    return inner_.remove(root, entry);
  }
  void close(Handle& handle) noexcept override { inner_.close(handle); }

  std::size_t write_calls = 0;

 private:
  store::LinuxFileOps inner_{};
};

class ReadFailOps final : public store::PlatformFileOps {
 public:
  store::FileStatus acquire_lock(Handle root, Handle& lock) noexcept override {
    return inner_.acquire_lock(root, lock);
  }
  store::FileStatus open_read(Handle root, store::StoreEntry entry, Handle& file,
                              store::EntryMetadata& metadata) noexcept override {
    return inner_.open_read(root, entry, file, metadata);
  }
  store::FileStatus create_exclusive(Handle root, store::StoreEntry entry,
                                     Handle& file) noexcept override {
    return inner_.create_exclusive(root, entry, file);
  }
  store::FileStatus metadata(Handle file, store::EntryMetadata& result) noexcept override {
    return inner_.metadata(file, result);
  }
  store::FileStatus read(Handle, std::span<std::byte>, std::size_t& transferred) noexcept override {
    transferred = 0U;
    fault_reached = true;
    return store::FileStatus::IoError;
  }
  store::FileStatus write(Handle file, std::span<const std::byte> input,
                          std::size_t& transferred) noexcept override {
    return inner_.write(file, input, transferred);
  }
  store::FileStatus sync_file(Handle file) noexcept override { return inner_.sync_file(file); }
  store::FileStatus sync_directory(Handle root) noexcept override {
    return inner_.sync_directory(root);
  }
  store::FileStatus replace(Handle root, store::StoreEntry source,
                            store::StoreEntry destination) noexcept override {
    return inner_.replace(root, source, destination);
  }
  store::FileStatus remove(Handle root, store::StoreEntry entry) noexcept override {
    return inner_.remove(root, entry);
  }
  void close(Handle& handle) noexcept override { inner_.close(handle); }

  bool fault_reached = false;

 private:
  store::LinuxFileOps inner_{};
};

void write_host_file(const std::string& path, std::span<const std::byte> bytes) {
  const int fd = ::open(path.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC,
                        0600);
  expect(fd >= 0, "host fixture file opens exclusively");
  if (fd < 0) return;
  std::size_t offset = 0;
  while (offset < bytes.size()) {
    const ssize_t result = ::write(fd, bytes.data() + offset, bytes.size() - offset);
    expect(result > 0, "host fixture write makes progress");
    if (result <= 0) break;
    offset += static_cast<std::size_t>(result);
  }
  expect(::fsync(fd) == 0, "host fixture file syncs");
  expect(::close(fd) == 0, "host fixture file closes");
}

void test_load_current_verified_atomicity() {
  FixtureVerifier verifier;
  Cancel cancel;
  TemporaryDirectory directory;
  OpenRoot root(directory.path);
  store::LinuxFileOps files;
  store::AtomicStore atomic(files, verifier, &cancel);
  std::vector<std::byte> output = {std::byte{0xa5}};
  store::VerifiedArtifact receipt{.identity = 999U};
  expect(atomic.load_current(root.handle, output, receipt) == store::StoreStatus::Empty &&
             output == std::vector<std::byte>{std::byte{0xa5}} && receipt.identity == 999U,
         "empty current preserves load outputs");

  store::CommitReceipt committed{};
  const auto first = artifact(601U, 65537U);
  expect(atomic.persist(root.handle, first, committed) == store::StoreStatus::Ok &&
             atomic.load_current(root.handle, output, receipt) == store::StoreStatus::Ok &&
             output == first && receipt.identity == 601U,
         "first verified current load copies exact bytes and identity");
  const auto second = artifact(602U, 131071U);
  expect(atomic.persist(root.handle, second, committed) == store::StoreStatus::Ok &&
             atomic.load_current(root.handle, output, receipt) == store::StoreStatus::Ok &&
             output == second && receipt.identity == 602U,
         "replacement current load selects only the new durable authority");

  const std::string pending_path = directory.path + "/pending.lwrs";
  write_host_file(pending_path, artifact(603U, 32769U));
  const auto before_recovery_required = output;
  const auto receipt_before_recovery_required = receipt;
  expect(atomic.load_current(root.handle, output, receipt) ==
                 store::StoreStatus::RecoveryRequired &&
             output == before_recovery_required &&
             receipt.identity == receipt_before_recovery_required.identity,
         "unstable transaction state requires recovery before current publication");
  expect(::unlink(pending_path.c_str()) == 0,
         "recovery-required pending fixture removes");

  const auto retained = output;
  const auto retained_receipt = receipt;
  cancel.requested_ = true;
  expect(atomic.load_current(root.handle, output, receipt) == store::StoreStatus::Cancelled &&
             output == retained && receipt.identity == retained_receipt.identity,
         "cancelled verified load preserves caller outputs");
  cancel.requested_ = false;

  ReadFailOps failing;
  store::AtomicStore io_failed(failing, verifier);
  expect(io_failed.load_current(root.handle, output, receipt) == store::StoreStatus::IoFailure &&
             failing.fault_reached && output == retained &&
             receipt.identity == retained_receipt.identity,
         "injected current read I/O failure preserves caller outputs");
}

void test_load_current_hostile_and_bounded_inputs() {
  FixtureVerifier verifier;
  store::LinuxFileOps files;
  TemporaryDirectory directory;
  OpenRoot root(directory.path);
  store::AtomicStore atomic(files, verifier);
  std::vector<std::byte> output = {std::byte{0x3c}};
  store::VerifiedArtifact receipt{.identity = 77U};
  const std::string current = directory.path + "/current.lwrs";
  expect(::symlink("/etc/passwd", current.c_str()) == 0,
         "load symlink fixture creates");
  expect(atomic.load_current(root.handle, output, receipt) == store::StoreStatus::UnsafeEntry &&
             output == std::vector<std::byte>{std::byte{0x3c}} && receipt.identity == 77U,
         "load rejects symlink current without output mutation");
  expect(::unlink(current.c_str()) == 0, "load symlink fixture removes");

  const std::string outside = directory.path + "/outside";
  const int hard_source = ::open(outside.c_str(), O_CREAT | O_WRONLY | O_CLOEXEC, 0600);
  expect(hard_source >= 0, "load hard-link source creates");
  if (hard_source >= 0) expect(::close(hard_source) == 0, "load hard-link source closes");
  expect(::link(outside.c_str(), current.c_str()) == 0, "load hard-link fixture creates");
  expect(atomic.load_current(root.handle, output, receipt) == store::StoreStatus::UnsafeEntry &&
             output == std::vector<std::byte>{std::byte{0x3c}} && receipt.identity == 77U,
         "load rejects multiply-linked current without output mutation");
  expect(::unlink(current.c_str()) == 0, "load hard-link fixture removes");

  const int oversized = ::open(current.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
  expect(oversized >= 0, "oversized load fixture creates");
  if (oversized >= 0) {
    expect(::ftruncate(oversized, static_cast<off_t>(store::kMaximumStoredArtifactBytes + 1U)) == 0,
           "oversized load fixture reserves no caller artifact buffer");
    expect(::close(oversized) == 0, "oversized load fixture closes");
  }
  expect(atomic.load_current(root.handle, output, receipt) == store::StoreStatus::VerificationFailed &&
             output == std::vector<std::byte>{std::byte{0x3c}} && receipt.identity == 77U,
         "oversized current rejects before allocating output capacity");
  expect(::unlink(current.c_str()) == 0, "oversized load fixture removes");

  const std::array corrupt = {std::byte{'b'}, std::byte{'a'}, std::byte{'d'}};
  write_host_file(current, corrupt);
  expect(atomic.load_current(root.handle, output, receipt) == store::StoreStatus::VerificationFailed &&
             output == std::vector<std::byte>{std::byte{0x3c}} && receipt.identity == 77U,
         "malformed current rejects through the configured verifier atomically");
}

void test_commit_rotation_and_cancel() {
  TemporaryDirectory directory;
  expect(!directory.path.empty(), "mkdtemp creates isolated store root");
  OpenRoot root(directory.path);
  expect(root.status == store::FileStatus::Ok, "private root opens by handle");
  store::LinuxFileOps files;
  FixtureVerifier verifier;
  Cancel cancel;
  store::AtomicStore atomic(files, verifier, &cancel);
  store::StoreInventory inventory{};
  expect(atomic.inspect(root.handle, inventory) == store::StoreStatus::Empty,
         "new store classifies empty");

  const auto first = artifact(11U);
  store::CommitReceipt receipt{};
  expect(atomic.persist(root.handle, first, receipt) == store::StoreStatus::Ok &&
             receipt.transaction == 1U,
         "first save durably commits");
  expect(atomic.inspect(root.handle, inventory) == store::StoreStatus::Ok &&
             inventory.current.identity == 11U &&
             inventory.previous.state == store::ArtifactState::Missing,
         "first save is current without invented previous");

  const auto second = artifact(22U, 65537U);
  expect(atomic.persist(root.handle, second, receipt) == store::StoreStatus::Ok &&
             receipt.transaction == 2U,
         "replacement commits through new intent generation");
  expect(atomic.inspect(root.handle, inventory) == store::StoreStatus::Ok &&
             inventory.current.identity == 22U &&
             inventory.previous.identity == 11U,
         "replacement retains exactly one verified prior checkpoint");

  cancel.requested_ = true;
  expect(atomic.persist(root.handle, artifact(33U), receipt) ==
             store::StoreStatus::Cancelled,
         "pre-intent cancellation publishes nothing");
  cancel.requested_ = false;
  expect(atomic.inspect(root.handle, inventory) == store::StoreStatus::Ok &&
             inventory.current.identity == 22U &&
             inventory.previous.identity == 11U,
         "cancel preserves current and previous");
}

void test_fault_restart_matrix() {
  FixtureVerifier verifier;
  std::size_t mutation_sites = 0;
  {
    TemporaryDirectory directory;
    OpenRoot root(directory.path);
    store::LinuxFileOps baseline_files;
    store::AtomicStore baseline(baseline_files, verifier);
    store::CommitReceipt receipt{};
    expect(baseline.persist(root.handle, artifact(101U), receipt) ==
               store::StoreStatus::Ok,
           "mutation census baseline commits");
    FailingOps census;
    store::AtomicStore counted(census, verifier);
    expect(counted.persist(root.handle, artifact(202U), receipt) ==
               store::StoreStatus::Ok,
           "mutation census replacement commits");
    mutation_sites = census.mutation_count();
  }
  expect(mutation_sites > 0U, "fault matrix discovered real mutation sites");
  for (std::size_t fail = 0; fail < mutation_sites; ++fail) {
    TemporaryDirectory directory;
    OpenRoot root(directory.path);
    store::LinuxFileOps baseline_files;
    store::AtomicStore baseline(baseline_files, verifier);
    store::CommitReceipt receipt{};
    expect(baseline.persist(root.handle, artifact(101U), receipt) ==
               store::StoreStatus::Ok,
           "fault fixture commits known-good baseline");

    FailingOps injected(fail);
    store::AtomicStore attempted(injected, verifier);
    (void)attempted.persist(root.handle, artifact(202U), receipt);
    expect(injected.fault_reached(), "every enumerated fault index is exercised");

    // A new object represents cold process restart; recovery uses no retained
    // in-memory transaction state.
    store::RecoveryReceipt recovery{};
    const store::StoreStatus recovered = baseline.recover(root.handle, recovery);
    store::StoreInventory inventory{};
    const store::StoreStatus inspected = baseline.inspect(root.handle, inventory);
    expect((recovered == store::StoreStatus::Ok ||
            recovered == store::StoreStatus::Empty) &&
               inspected == store::StoreStatus::Ok &&
               (inventory.current.identity == 101U ||
                inventory.current.identity == 202U),
           "every injected mutation failure cold-recovers old or new artifact");
  }
}

void test_cleanup_faults_retry_to_stability() {
  FixtureVerifier verifier;
  for (bool corrupt_intent : {false, true}) {
    std::size_t recovery_sites = 0;
    {
      TemporaryDirectory directory;
      OpenRoot root(directory.path);
      store::LinuxFileOps files;
      store::AtomicStore atomic(files, verifier);
      store::CommitReceipt receipt{};
      expect(atomic.persist(root.handle, artifact(301U), receipt) ==
                 store::StoreStatus::Ok,
             "cleanup census baseline commits");
      if (corrupt_intent) {
        expect(::unlink((directory.path + "/intent.bin").c_str()) == 0,
               "valid intent removed for corrupt fixture");
        const std::array corrupt = {std::byte{0x7f}};
        write_host_file(directory.path + "/intent.bin", corrupt);
      } else {
        write_host_file(directory.path + "/pending.lwrs", artifact(302U));
      }
      FailingOps census;
      store::AtomicStore counted(census, verifier);
      store::RecoveryReceipt recovered{};
      expect(counted.recover(root.handle, recovered) == store::StoreStatus::Ok,
             "cleanup census recovery reaches stable state");
      recovery_sites = census.mutation_count();
    }
    expect(recovery_sites > 0U, "cleanup recovery exposes mutation sites");
    for (std::size_t fail = 0; fail < recovery_sites; ++fail) {
      TemporaryDirectory directory;
      OpenRoot root(directory.path);
      store::LinuxFileOps files;
      store::AtomicStore atomic(files, verifier);
      store::CommitReceipt receipt{};
      expect(atomic.persist(root.handle, artifact(301U), receipt) ==
                 store::StoreStatus::Ok,
             "cleanup fault baseline commits");
      if (corrupt_intent) {
        expect(::unlink((directory.path + "/intent.bin").c_str()) == 0,
               "cleanup fault valid intent removed");
        const std::array corrupt = {std::byte{0x7f}};
        write_host_file(directory.path + "/intent.bin", corrupt);
      } else {
        write_host_file(directory.path + "/pending.lwrs", artifact(302U));
      }
      FailingOps injected(fail);
      store::AtomicStore attempted(injected, verifier);
      store::RecoveryReceipt recovered{};
      expect(attempted.recover(root.handle, recovered) != store::StoreStatus::Ok,
             "remove or directory-sync fault is propagated");
      expect(injected.fault_reached(), "cleanup fault index reaches mutation");
      expect(atomic.recover(root.handle, recovered) == store::StoreStatus::Ok,
             "retry after cleanup fault converges");
      store::StoreInventory inventory{};
      expect(atomic.inspect(root.handle, inventory) == store::StoreStatus::Ok &&
                 inventory.current.identity == 301U && inventory.stable,
             "retry returns only after stable reinspection");
    }
  }
}

void test_partial_write_and_production_decoder() {
  FixtureVerifier fixture_verifier;
  TemporaryDirectory directory;
  OpenRoot root(directory.path);
  PartialWriteOps partial;
  store::AtomicStore atomic(partial, fixture_verifier);
  store::CommitReceipt receipt{};
  expect(atomic.persist(root.handle, artifact(401U), receipt) ==
             store::StoreStatus::Ok && partial.write_calls > 100U,
         "partial writes are retried until the complete artifact is durable");

  latticewake::sim::Simulation simulation(
      latticewake::sim::SimulationConfig{.session_id = 7U,
                                         .master_seed = 11U,
                                         .ruleset_generation = 1U,
                                         .content_compatibility_generation = 1U,
                                         .tick_pipeline_version =
                                             latticewake::sim::kTickPipelineVersion});
  latticewake::persistence::ResumableSave save{};
  expect(simulation.export_base_state(save.base_state),
         "production verifier fixture exports canonical state");
  std::vector<std::byte> encoded;
  expect(latticewake::persistence::encode_resumable_save(save, encoded) ==
             latticewake::persistence::ArtifactError::None,
         "production verifier fixture encodes LWRS");
  store::ResumableSaveArtifactVerifier production;
  store::VerifiedArtifact verified{};
  expect(production.verify(encoded, verified),
         "production adapter accepts decoder-verified LWRS");
  TemporaryDirectory production_directory;
  OpenRoot production_root(production_directory.path);
  store::LinuxFileOps production_files;
  store::AtomicStore production_store(production_files, production);
  store::CommitReceipt production_commit{};
  std::vector<std::byte> loaded = {std::byte{0xa5}};
  store::VerifiedArtifact loaded_receipt{.identity = 1U};
  expect(production_store.persist(production_root.handle, encoded, production_commit) ==
                 store::StoreStatus::Ok &&
             production_store.load_current(production_root.handle, loaded, loaded_receipt) ==
                 store::StoreStatus::Ok &&
             loaded == encoded && loaded_receipt.identity == verified.identity,
         "production decoder verifies and atomically loads current LWRS");
  encoded.back() ^= std::byte{1};
  expect(!production.verify(encoded, verified),
         "production adapter rejects checksum-corrupt LWRS");
}

void test_unsafe_entries_and_root_confinement() {
  FixtureVerifier verifier;
  store::LinuxFileOps files;

  TemporaryDirectory public_directory;
  expect(::chmod(public_directory.path.c_str(), 0755) == 0,
         "group-readable root fixture created");
  store::PlatformFileOps::Handle public_root =
      store::PlatformFileOps::kInvalidHandle;
  expect(store::open_linux_private_directory(public_directory.path, public_root) ==
             store::FileStatus::Insecure &&
             public_root == store::PlatformFileOps::kInvalidHandle,
         "a group-readable or world-readable final store directory rejects");
  expect(::chmod(public_directory.path.c_str(), 0700) == 0,
         "owner-only root fixture restored");
  expect(store::open_linux_private_directory(public_directory.path, public_root) ==
             store::FileStatus::Ok &&
             public_root != store::PlatformFileOps::kInvalidHandle,
         "an owner-only final store directory is admitted");
  store::close_linux_directory(public_root);

  TemporaryDirectory directory;
  OpenRoot root(directory.path);
  store::AtomicStore atomic(files, verifier);
  store::StoreInventory inventory{};

  store::PlatformFileOps::Handle rejected_root = store::PlatformFileOps::kInvalidHandle;
  expect(store::open_linux_private_directory(directory.path + "/../escape",
                                              rejected_root) ==
             store::FileStatus::Insecure,
         "root bootstrap rejects traversal");
  OpenRoot safe_root(directory.path);
  const std::string current = directory.path + "/current.lwrs";
  expect(::symlink("/etc/passwd", current.c_str()) == 0,
         "symlink hostile fixture created");
  expect(atomic.inspect(safe_root.handle, inventory) ==
             store::StoreStatus::UnsafeEntry,
         "symlink current rejects without following target");
  expect(::unlink(current.c_str()) == 0, "symlink fixture removed");

  const std::string outside = directory.path + "/outside";
  const int fd = ::open(outside.c_str(), O_CREAT | O_WRONLY | O_CLOEXEC, 0600);
  expect(fd >= 0, "hard-link fixture source created");
  if (fd >= 0) ::close(fd);
  expect(::link(outside.c_str(), current.c_str()) == 0,
         "hard-link hostile fixture created");
  expect(atomic.inspect(safe_root.handle, inventory) ==
             store::StoreStatus::UnsafeEntry,
         "multiply linked current rejects");
  expect(::unlink(current.c_str()) == 0, "hard-link leaf removed");

  expect(::mkfifo(current.c_str(), 0600) == 0, "FIFO hostile fixture created");
  expect(atomic.inspect(safe_root.handle, inventory) ==
             store::StoreStatus::UnsafeEntry,
         "FIFO current rejects without blocking");

  expect(::unlink(current.c_str()) == 0, "FIFO fixture removed");
  write_host_file(current, artifact(77U));
  expect(::chmod(current.c_str(), 0660) == 0,
         "over-permissive mode fixture created");
  expect(atomic.inspect(safe_root.handle, inventory) ==
             store::StoreStatus::UnsafeEntry,
         "group-accessible existing save rejects");
}

}  // namespace

int main() {
  test_load_current_verified_atomicity();
  test_load_current_hostile_and_bounded_inputs();
  test_commit_rotation_and_cancel();
  test_fault_restart_matrix();
  test_cleanup_faults_retry_to_stability();
  test_partial_write_and_production_decoder();
  test_unsafe_entries_and_root_confinement();
  if (failures == 0) std::cout << "atomic store Linux focused tests passed\n";
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
