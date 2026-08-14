#include "persistence/atomic_store/d6_atomic_store_v1.hpp"

#include "content/catalog/d4_fixture.hpp"
#include "sim/progression/d6/v1/product_trust/d6_product_trust_composition_v1.hpp"
#include "sim/tick/simulation.hpp"
#include "universe/progression/d5_fixture.hpp"
#include "universe/progression/production/v1/d5_to_d6_production_v1.hpp"
#include "universe/worldgen/world_generator.hpp"

#if !defined(__linux__)
#error "D6 AtomicStore v1 currently has Linux-only host evidence"
#endif

#include <fcntl.h>
#include <unistd.h>

#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace store = latticewake::persistence::atomic_store;
namespace {
namespace catalog = latticewake::content::catalog;
namespace migration = latticewake::persistence::migrations::high_dimensions;
namespace d6_persistence = latticewake::persistence::d6::v1;
namespace progression = latticewake::sim::progression;
namespace sim = latticewake::sim;
namespace trust = latticewake::sim::progression::d6::v1::product_trust;
namespace universe_progression = latticewake::universe::progression;
namespace production = latticewake::universe::progression::production::v1;
namespace worldgen = latticewake::universe::worldgen;
int failures = 0;
void expect(bool condition, const char *message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    ++failures;
  }
}

sim::D4ContentSetup content_setup(const catalog::Catalog &value) {
  catalog::CanonicalBytes bytes{};
  expect(catalog::encode_canonical(value, bytes) ==
             catalog::AdmissionStatus::Valid,
         "product catalog canonicalizes");
  return {.contract_version = sim::kD4ContentSetupContractVersion,
          .catalog_digest = catalog::canonical_digest(bytes),
          .content_generation = value.header.content_generation,
          .canonical_bytes = static_cast<std::uint32_t>(bytes.size),
          .active_controls = {{{.control = sim::D4ContentControl::Q,
                                .action = sim::ActionKind::TargetedQStrike,
                                .content_entry = 1U},
                               {.control = sim::D4ContentControl::W,
                                .action = sim::ActionKind::RoutePulse,
                                .content_entry = 1U},
                               {.control = sim::D4ContentControl::D,
                                .action = sim::ActionKind::CausalBandage,
                                .content_entry = 1U}}}};
}

struct World final {
  worldgen::WorldCandidate candidate{};
  worldgen::WorldAdmission admission{};
};
World make_world(const catalog::Catalog &value) {
  const auto policy = universe_progression::make_d5_live_product_fixture();
  const auto product = universe_progression::d5_live_product_contract();
  World result{};
  const worldgen::WorldGenerationRequest request{
      .schema = policy.successor_schema,
      .world_seed = product.world_seed,
      .budget = {.maximum_nodes = static_cast<std::uint16_t>(
                     worldgen::kMaximumCandidateNodes),
                 .maximum_edges = static_cast<std::uint16_t>(
                     worldgen::kMaximumCandidateEdges),
                 .maximum_placements =
                     static_cast<std::uint8_t>(worldgen::kMaximumPlacements),
                 .maximum_work_units = 10000U}};
  const worldgen::ProgressionProof proof{.d5_policy = &policy};
  expect(worldgen::generate_world_candidate(request, value, proof,
                                            result.candidate) ==
                 worldgen::WorldgenStatus::Valid &&
             worldgen::admit_world_candidate(result.candidate, value, proof,
                                             result.admission) ==
                 worldgen::WorldgenStatus::Valid,
         "product D5 world admits");
  return result;
}

sim::Command command(std::uint64_t tick, std::uint64_t sequence,
                     sim::ActionKind kind, std::uint32_t actor = 0U) {
  return {.session_id = 9001U,
          .target_tick = tick,
          .issuer_id = actor,
          .issuer_sequence = sequence,
          .kind = kind,
          .actor_id = actor,
          .ruleset_generation = 1U,
          .content_compatibility_generation = 1U,
          .tick_pipeline_version = sim::kTickPipelineVersion};
}

void complete_d4(sim::Simulation &simulation) {
  auto state = std::make_unique<sim::checkpoint::CanonicalBaseState>();
  const auto make_command = [&](std::uint64_t tick, std::uint64_t sequence,
                                sim::ActionKind kind,
                                std::uint32_t actor = 0U) {
    auto value = command(tick, sequence, kind, actor);
    value.session_id = simulation.session_id();
    return value;
  };
  auto value = make_command(1U, 1U, sim::ActionKind::MovePositiveAxis0);
  expect(simulation.advance_one_tick(std::span(&value, 1U)).committed,
         "product D4 reaches seam");
  value = make_command(2U, 2U, sim::ActionKind::MovePositiveAxis0);
  expect(sim::integration::write_transition_payload(
             simulation.preview_d4_transition(), value) &&
             simulation.advance_one_tick(std::span(&value, 1U)).committed &&
             simulation.advance_one_tick({}).committed,
         "product D4 settles forward seam");
  value = make_command(4U, 3U, sim::ActionKind::MovePositiveAxis0);
  expect(sim::integration::write_transition_payload(
             simulation.preview_d4_transition(), value) &&
             simulation.advance_one_tick(std::span(&value, 1U)).committed &&
             simulation.advance_one_tick({}).committed,
         "product D4 settles return seam");
  value = make_command(6U, 4U, sim::ActionKind::MoveNegativeAxis0);
  expect(simulation.advance_one_tick(std::span(&value, 1U)).committed &&
             simulation.export_base_state(*state),
         "product D4 restores ingress");
  const auto objective = [&](std::uint64_t tick, std::uint32_t actor,
                             std::uint64_t sequence, sim::ActionKind action) {
    auto result = make_command(tick, sequence, action, actor);
    sim::encode_action_payload(
        result, sim::ObjectivePayload{
                    .objective_id = state->d4.encounter.objective_id,
                    .objective_head = state->d4.encounter.objective_head});
    return result;
  };
  value = objective(7U, 1U, 1U, sim::ActionKind::TelegraphBossStrike);
  expect(simulation.advance_one_tick(std::span(&value, 1U)).committed &&
             simulation.export_base_state(*state),
         "product D4 telegraph commits");
  value = objective(8U, 0U, 5U, sim::ActionKind::GuardObjective);
  expect(simulation.advance_one_tick(std::span(&value, 1U)).committed &&
             simulation.export_base_state(*state),
         "product D4 guard commits");
  value = objective(9U, 1U, 2U, sim::ActionKind::CommitBossStrike);
  expect(simulation.advance_one_tick(std::span(&value, 1U)).committed,
         "product D4 completion commits");
}

bool complete_d5(sim::Simulation &simulation) {
  auto consequence = simulation.campaign_snapshot();
  if (simulation.confront_d5_deception(consequence.campaign_hash,
                                       consequence.d5_evidence_chain_head) !=
      progression::D5DeceptionStatus::Confronted)
    return false;
  consequence = simulation.campaign_snapshot();
  if (simulation.choose_d5_aftermath(progression::D5AftermathChoice::SealWake,
                                     consequence.campaign_hash,
                                     consequence.d5_consequence_head) !=
      progression::D5ConsequenceStatus::Selected)
    return false;
  const auto route = simulation.d5_route_previews()[1U];
  if (!route.ready ||
      simulation
              .submit_d5_intent({.kind = progression::D5IntentKind::SelectRoute,
                                 .route_id = route.route_id,
                                 .authority_head = route.authority_head})
              .status != progression::D5IntentStatus::Committed)
    return false;
  const auto policy = universe_progression::make_d5_live_product_fixture();
  auto snapshot = simulation.campaign_snapshot().d5;
  if (simulation
          .submit_d5_intent(
              {.kind = progression::D5IntentKind::TraverseOrdinaryEdge,
               .route_id = route.route_id,
               .transition_id = policy.routes[1U].steps[0U].transition_id,
               .authority_head = snapshot.canonical_head})
          .status != progression::D5IntentStatus::Committed)
    return false;
  const auto seam = simulation.preview_d5_seam(route.route_id);
  snapshot = simulation.campaign_snapshot().d5;
  if (!seam.ready ||
      simulation
              .submit_d5_intent({.kind = progression::D5IntentKind::CommitSeam,
                                 .route_id = route.route_id,
                                 .transition_id = seam.plan.seam_id,
                                 .authority_head = snapshot.canonical_head,
                                 .target_tick = snapshot.tick})
              .status != progression::D5IntentStatus::Committed)
    return false;
  snapshot = simulation.campaign_snapshot().d5;
  return simulation
             .submit_d5_intent(
                 {.kind = progression::D5IntentKind::SettleTransit,
                  .route_id = route.route_id,
                  .authority_head = snapshot.canonical_head,
                  .target_tick = seam.plan.arrival_tick})
             .status == progression::D5IntentStatus::Committed;
}

bool forge_coherent_sav004(const d6_persistence::D6PersistencePackageV1 &source,
                           d6_persistence::D6PersistencePackageV1 &output) {
  migration::SessionDocument document{};
  if (migration::decode_document(source.migration.original_bytes, document) !=
          migration::MigrationError::None ||
      document.records.empty() ||
      document.records.front().resource_quantity ==
          std::numeric_limits<std::uint64_t>::max())
    return false;
  ++document.records.front().resource_quantity;
  std::vector<std::byte> bytes;
  if (migration::encode_document(document, bytes) !=
      migration::MigrationError::None)
    return false;
  production::D6ProductionPolicyV1 policy{};
  if (production::build_d6_production_policy_v1({}, policy) !=
          production::D6ProductionStatusV1::Valid ||
      production::admit_d6_production_policy_v1(policy) !=
          production::D6ProductionStatusV1::Valid)
    return false;
  migration::MigrationResult altered{};
  if (migration::migrate_one_dimension(bytes,
                                       {.expected_source = document.contract,
                                        .policy = &policy.policy,
                                        .admission = &policy.admission},
                                       altered) !=
      migration::MigrationError::None)
    return false;
  output = source;
  output.migration = std::move(altered);
  output.state.migration = output.migration.receipt;
  return true;
}

class FixtureVerifier final : public store::ArtifactVerifier {
public:
  bool verify(std::span<const std::byte> bytes,
              store::VerifiedArtifact &output) noexcept override {
    if (bytes.size() < 16U || bytes[0] != std::byte{'T'} ||
        bytes[1] != std::byte{'6'} || bytes[2] != std::byte{'S'} ||
        bytes[3] != std::byte{'V'})
      return false;
    std::uint64_t identity = 0U;
    for (std::size_t index = 0U; index < 8U; ++index)
      identity |= static_cast<std::uint64_t>(
                      static_cast<std::uint8_t>(bytes[8U + index]))
                  << (index * 8U);
    if (identity == 0U)
      return false;
    output.identity = identity;
    return true;
  }
};
class Cancel final : public store::Cancellation {
public:
  bool requested() const noexcept override { return value; }
  bool value = false;
};
class TemporaryDirectory final {
public:
  TemporaryDirectory() {
    std::array<char, 64U> pattern{};
    constexpr char source[] = "/tmp/latticewake-d6-store-XXXXXX";
    std::memcpy(pattern.data(), source, sizeof(source));
    if (char *made = ::mkdtemp(pattern.data()); made != nullptr)
      path = made;
  }
  ~TemporaryDirectory() {
    if (!path.empty())
      std::filesystem::remove_all(path);
  }
  std::string path{};
};
struct OpenRoot final {
  explicit OpenRoot(const std::string &path) {
    status = store::open_linux_private_directory(path, handle);
  }
  ~OpenRoot() { store::close_linux_directory(handle); }
  store::FileStatus status = store::FileStatus::IoError;
  store::PlatformFileOps::Handle handle =
      store::PlatformFileOps::kInvalidHandle;
};

std::vector<std::byte> artifact(std::uint64_t identity, std::size_t size) {
  std::vector<std::byte> bytes(size, std::byte{0x5a});
  bytes[0] = std::byte{'T'};
  bytes[1] = std::byte{'6'};
  bytes[2] = std::byte{'S'};
  bytes[3] = std::byte{'V'};
  for (std::size_t index = 0U; index < 8U; ++index)
    bytes[8U + index] =
        static_cast<std::byte>((identity >> (index * 8U)) & 0xffU);
  return bytes;
}

class FailingOps final : public store::PlatformFileOps {
public:
  explicit FailingOps(
      std::size_t selected = std::numeric_limits<std::size_t>::max())
      : selected_(selected) {}
  store::FileStatus acquire_lock(Handle r, Handle &h) noexcept override {
    return inner_.acquire_lock(r, h);
  }
  store::FileStatus open_read(Handle r, store::StoreEntry e, Handle &h,
                              store::EntryMetadata &m) noexcept override {
    return inner_.open_read(r, e, h, m);
  }
  store::FileStatus create_exclusive(Handle r, store::StoreEntry e,
                                     Handle &h) noexcept override {
    return fail() ? store::FileStatus::NoSpace
                  : inner_.create_exclusive(r, e, h);
  }
  store::FileStatus metadata(Handle h,
                             store::EntryMetadata &m) noexcept override {
    return inner_.metadata(h, m);
  }
  store::FileStatus read(Handle h, std::span<std::byte> b,
                         std::size_t &n) noexcept override {
    return inner_.read(h, b, n);
  }
  store::FileStatus write(Handle h, std::span<const std::byte> b,
                          std::size_t &n) noexcept override {
    if (fail()) {
      n = 0U;
      return store::FileStatus::NoSpace;
    }
    return inner_.write(h, b, n);
  }
  store::FileStatus sync_file(Handle h) noexcept override {
    return fail() ? store::FileStatus::IoError : inner_.sync_file(h);
  }
  store::FileStatus sync_directory(Handle r) noexcept override {
    return fail() ? store::FileStatus::IoError : inner_.sync_directory(r);
  }
  store::FileStatus replace(Handle r, store::StoreEntry a,
                            store::StoreEntry b) noexcept override {
    return fail() ? store::FileStatus::IoError : inner_.replace(r, a, b);
  }
  store::FileStatus remove(Handle r, store::StoreEntry e) noexcept override {
    return fail() ? store::FileStatus::IoError : inner_.remove(r, e);
  }
  void close(Handle &h) noexcept override { inner_.close(h); }
  std::size_t count() const noexcept { return count_; }
  bool reached() const noexcept { return reached_; }

private:
  bool fail() noexcept {
    const bool hit = count_++ == selected_;
    reached_ |= hit;
    return hit;
  }
  store::LinuxFileOps inner_{};
  std::size_t selected_;
  std::size_t count_ = 0U;
  bool reached_ = false;
};

void test_large_rotation_cancel_and_hostile() {
  TemporaryDirectory directory;
  OpenRoot root(directory.path);
  store::LinuxFileOps files;
  FixtureVerifier verifier;
  Cancel cancel;
  store::D6AtomicStoreV1 atomic(files, verifier, &cancel);
  store::CommitReceipt commit{};
  const auto first = artifact(11U, 9U * 1024U * 1024U);
  expect(atomic.persist(root.handle, first, commit) == store::StoreStatus::Ok,
         "D6 store admits a verified artifact beyond the LWRS ceiling");
  const auto second = artifact(22U, 9U * 1024U * 1024U + 1U);
  expect(atomic.persist(root.handle, second, commit) == store::StoreStatus::Ok,
         "D6 store rotates a second large generation");
  std::vector<std::byte> loaded{std::byte{0xa5}};
  store::VerifiedArtifact identity{.identity = 99U};
  expect(atomic.load_current(root.handle, loaded, identity) ==
                 store::StoreStatus::Ok &&
             loaded == second && identity.identity == 22U,
         "D6 store returns exact verified current bytes and identity");
  store::StoreInventory inventory{};
  expect(atomic.inspect(root.handle, inventory) == store::StoreStatus::Ok &&
             inventory.current.identity == 22U &&
             inventory.previous.identity == 11U,
         "D6 store retains exactly one prior verified generation");
  cancel.value = true;
  const auto before = loaded;
  expect(atomic.persist(root.handle, artifact(33U, 65537U), commit) ==
                 store::StoreStatus::Cancelled &&
             atomic.load_current(root.handle, loaded, identity) ==
                 store::StoreStatus::Cancelled &&
             loaded == before,
         "precommit cancellation preserves current bytes and load output");
  cancel.value = false;
  const std::string current = directory.path + "/current.lwrs";
  expect(::unlink(current.c_str()) == 0 &&
             ::symlink("/etc/passwd", current.c_str()) == 0,
         "hostile current symlink fixture replaces current leaf");
  expect(atomic.load_current(root.handle, loaded, identity) ==
                 store::StoreStatus::UnsafeEntry &&
             loaded == before,
         "D6 load rejects symlink without output mutation");
}

void test_fault_restart_matrix() {
  FixtureVerifier verifier;
  std::size_t sites = 0U;
  {
    TemporaryDirectory directory;
    OpenRoot root(directory.path);
    store::LinuxFileOps files;
    store::D6AtomicStoreV1 baseline(files, verifier);
    store::CommitReceipt receipt{};
    expect(baseline.persist(root.handle, artifact(101U, 131071U), receipt) ==
               store::StoreStatus::Ok,
           "fault census baseline commits");
    FailingOps counted;
    store::D6AtomicStoreV1 candidate(counted, verifier);
    expect(candidate.persist(root.handle, artifact(202U, 262143U), receipt) ==
               store::StoreStatus::Ok,
           "fault census replacement commits");
    sites = counted.count();
  }
  expect(sites > 0U, "fault census finds mutation sites");
  for (std::size_t index = 0U; index < sites; ++index) {
    TemporaryDirectory directory;
    OpenRoot root(directory.path);
    store::LinuxFileOps files;
    store::D6AtomicStoreV1 baseline(files, verifier);
    store::CommitReceipt receipt{};
    expect(baseline.persist(root.handle, artifact(101U, 131071U), receipt) ==
               store::StoreStatus::Ok,
           "fault fixture baseline commits");
    FailingOps injected(index);
    store::D6AtomicStoreV1 attempt(injected, verifier);
    (void)attempt.persist(root.handle, artifact(202U, 262143U), receipt);
    expect(injected.reached(), "enumerated mutation fault is reached");
    store::RecoveryReceipt recovery{};
    const auto status = baseline.recover(root.handle, recovery);
    store::StoreInventory inventory{};
    expect(
        (status == store::StoreStatus::Ok ||
         status == store::StoreStatus::Empty) &&
            baseline.inspect(root.handle, inventory) ==
                store::StoreStatus::Ok &&
            (inventory.current.identity == 101U ||
             inventory.current.identity == 202U),
        "cold recovery after each mutation fault selects old or verified new");
  }
}

void test_real_verifier_rejects_transport_only_evidence() {
  store::D6WireArtifactVerifierV1 verifier;
  store::VerifiedArtifact output{.identity = 77U};
  std::vector<std::byte> malformed(1024U, std::byte{0});
  expect(
      !verifier.verify(malformed, output) && output.identity == 77U,
      "product verifier rejects malformed transport without output mutation");

  catalog::Catalog content{};
  expect(catalog::admit(catalog::make_d4_fixture(), content) ==
             catalog::AdmissionStatus::Valid,
         "product content admits");
  const World world = make_world(content);
  sim::Simulation simulation({.session_id = 9001U,
                              .master_seed = 9002U,
                              .ruleset_generation = 1U,
                              .content_compatibility_generation = 1U,
                              .content_setup = content_setup(content)});
  complete_d4(simulation);
  const auto projection =
      universe_progression::make_d5_live_product_fixture().projection;
  expect(
      simulation.cut_over_to_d5(
          {.expected_d4_canonical_hash = simulation.canonical_hash(),
           .world_candidate = &world.candidate,
           .world_admission = &world.admission,
           .projection = {.schema_id = projection.schema_id,
                          .hidden_axis_mask = projection.hidden_axis_mask,
                          .route_preview_capacity =
                              projection.required_route_previews,
                          .disclosure_flags = projection.disclosure_flags}}) ==
              progression::D4ToD5CutoverStatus::CutOver &&
          complete_d5(simulation),
      "product fixture reaches completed D5");
  trust::D6ProductTrustCutoverReceiptV1 cutover{};
  expect(trust::cut_over_to_d6_product_trust_v1(simulation, {}, cutover) ==
             trust::D6ProductTrustCutoverStatusV1::CutOver,
         "product fixture reaches D6 through no-caller-trust composition");
  d6_persistence::D6PersistencePackageV1 package{};
  std::vector<std::byte> encoded;
  expect(
      d6_persistence::export_d6_persistence_package_v1(simulation, package) ==
              d6_persistence::D6PersistenceStatusV1::Encoded &&
          d6_persistence::encode_d6_persistence_package_v1(package, encoded) ==
              d6_persistence::D6PersistenceStatusV1::Encoded &&
          verifier.verify(encoded, output) &&
          output.identity == simulation.d6_campaign_snapshot().canonical_hash,
      "store verifier cold-admits and exactly reexports genuine product LWD6");

  d6_persistence::D6PersistencePackageV1 forged{};
  std::vector<std::byte> forged_bytes;
  const auto retained = output;
  expect(forge_coherent_sav004(package, forged) &&
             d6_persistence::encode_d6_persistence_package_v1(forged,
                                                              forged_bytes) ==
                 d6_persistence::D6PersistenceStatusV1::Encoded &&
             d6_persistence::decode_d6_persistence_package_v1(forged_bytes,
                                                              forged) ==
                 d6_persistence::D6PersistenceStatusV1::Decoded &&
             !verifier.verify(forged_bytes, output) &&
             output.identity == retained.identity,
         "coherently re-signed SAV-004 forgery fails product admission "
         "atomically");
}
} // namespace

int main() {
  test_large_rotation_cancel_and_hostile();
  test_fault_restart_matrix();
  test_real_verifier_rejects_transport_only_evidence();
  if (failures == 0)
    std::cout << "D6 AtomicStore v1 focused tests passed\n";
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
