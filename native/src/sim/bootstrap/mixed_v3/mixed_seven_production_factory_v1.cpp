#include "sim/bootstrap/mixed_v3/mixed_seven_production_factory_v1.hpp"

#include <array>
#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <span>
#include <string_view>

#if defined(__linux__)
#include <fcntl.h>
#include <limits.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "actors/generation/embodiment/embodiment_generator_v2.hpp"
#include "content/mixed_v2/binding/mixed_seven_binding_v1.hpp"
#include "content/mixed_v2/mixed_seven_reader_v1.hpp"
#include "sim/bootstrap/mixed_v2/mixed_seven_bootstrap_assembler_v1.hpp"
#include "sim/integration/d4_vertical_slice.hpp"
#include "sim/tick/simulation.hpp"

namespace latticewake::sim::bootstrap::mixed_v3 {
namespace {

namespace mixed = ::latticewake::content::mixed_v2;
namespace binding = ::latticewake::content::mixed_v2::binding;
namespace assembly = ::latticewake::sim::bootstrap::mixed_v2;
namespace body = ::latticewake::sim::actors::embodiment;

constexpr std::size_t kMaximumPublicationReceiptBytes = 512U;
constexpr std::size_t kMaximumObjectBytes = mixed::kMaximumInputBytes;
constexpr std::uint64_t kFnvOffset = UINT64_C(14695981039346656037);
constexpr std::uint64_t kFnvPrime = UINT64_C(1099511628211);

struct Publication final {
  std::array<std::byte, kMaximumObjectBytes> bytes{};
  std::size_t size = 0U;
  mixed::DigestV1 expected_transport{};
};

[[nodiscard]] std::uint64_t identity(std::string_view tag, std::string_view text,
                                     const std::uint64_t ordinal = 0U) noexcept {
  std::uint64_t value = kFnvOffset;
  const auto add = [&value](const std::uint8_t byte) noexcept { value ^= byte; value *= kFnvPrime; };
  for (const char character : tag) add(static_cast<std::uint8_t>(character));
  add(0U);
  for (const char character : text) add(static_cast<std::uint8_t>(character));
  for (unsigned shift = 0U; shift < 64U; shift += 8U) add(static_cast<std::uint8_t>(ordinal >> shift));
  return value == 0U ? 1U : value;
}

[[nodiscard]] std::uint64_t identity(std::string_view tag, const mixed::DigestV1& value,
                                     const std::uint64_t ordinal = 0U) noexcept {
  std::uint64_t hash = kFnvOffset;
  const auto add = [&hash](const std::uint8_t byte) noexcept { hash ^= byte; hash *= kFnvPrime; };
  for (const char character : tag) add(static_cast<std::uint8_t>(character));
  add(0U);
  for (const auto byte : value.bytes) add(byte);
  for (unsigned shift = 0U; shift < 64U; shift += 8U) add(static_cast<std::uint8_t>(ordinal >> shift));
  return hash == 0U ? 1U : hash;
}

[[nodiscard]] bool cancelled(void* context) noexcept {
  return context != nullptr && *static_cast<const bool*>(context);
}

[[nodiscard]] body::SupportMediumV1 medium_for(const body::MorphologySuperfamilyV1 morphology) noexcept {
  switch (morphology) {
    case body::MorphologySuperfamilyV1::Crustacean:
    case body::MorphologySuperfamilyV1::MolluscanCephalopod:
    case body::MorphologySuperfamilyV1::AquaticAmphibious: return body::SupportMediumV1::SaltWater;
    case body::MorphologySuperfamilyV1::AerialAvian: return body::SupportMediumV1::Atmosphere;
    case body::MorphologySuperfamilyV1::Burrowing: return body::SupportMediumV1::Soil;
    case body::MorphologySuperfamilyV1::FieldFluidHybrid: return body::SupportMediumV1::FieldLattice;
    default: return body::SupportMediumV1::Solid;
  }
}

#if defined(__linux__)
[[nodiscard]] bool valid_root(const std::string_view path) noexcept {
  if (path.empty() || path.front() != '/' || path.size() > PATH_MAX || path.find('\0') != std::string_view::npos) return false;
  std::size_t cursor = 1U;
  while (cursor < path.size()) {
    while (cursor < path.size() && path[cursor] == '/') ++cursor;
    const std::size_t start = cursor;
    while (cursor < path.size() && path[cursor] != '/') ++cursor;
    const auto component = path.substr(start, cursor - start);
    if (component == "." || component == "..") return false;
  }
  return true;
}

[[nodiscard]] int open_root(const std::string_view path) noexcept {
  int current = ::open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
  if (current < 0) return -1;
  std::size_t cursor = 1U;
  while (cursor < path.size()) {
    while (cursor < path.size() && path[cursor] == '/') ++cursor;
    if (cursor == path.size()) break;
    const std::size_t start = cursor;
    while (cursor < path.size() && path[cursor] != '/') ++cursor;
    const auto component = path.substr(start, cursor - start);
    if (component.empty() || component.size() >= NAME_MAX) { ::close(current); return -1; }
    std::array<char, NAME_MAX + 1U> name{};
    std::memcpy(name.data(), component.data(), component.size());
    const int next = ::openat(current, name.data(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    ::close(current);
    if (next < 0) return -1;
    current = next;
  }
  return current;
}

[[nodiscard]] bool secure_directory(const int fd) noexcept {
  struct stat data {};
  return ::fstat(fd, &data) == 0 && S_ISDIR(data.st_mode) && (data.st_mode & (S_IWGRP | S_IWOTH)) == 0;
}

[[nodiscard]] bool secure_regular(const int fd, const std::size_t limit, struct stat& data) noexcept {
  return ::fstat(fd, &data) == 0 && S_ISREG(data.st_mode) && data.st_nlink == 1 && data.st_size > 0 &&
      static_cast<std::uint64_t>(data.st_size) <= limit && (data.st_mode & (S_IWGRP | S_IWOTH)) == 0;
}

[[nodiscard]] bool read_exact(const int fd, std::span<std::byte> output) noexcept {
  std::size_t cursor = 0U;
  while (cursor < output.size()) {
    const ssize_t read = ::read(fd, output.data() + cursor, output.size() - cursor);
    if (read <= 0) return false;
    cursor += static_cast<std::size_t>(read);
  }
  std::byte extra{};
  return ::read(fd, &extra, 1U) == 0;
}

[[nodiscard]] bool unchanged(const int fd, const struct stat& before) noexcept {
  struct stat after {};
  return ::fstat(fd, &after) == 0 && after.st_dev == before.st_dev && after.st_ino == before.st_ino &&
      after.st_size == before.st_size && after.st_nlink == before.st_nlink &&
      after.st_mtim.tv_sec == before.st_mtim.tv_sec && after.st_mtim.tv_nsec == before.st_mtim.tv_nsec &&
      after.st_ctim.tv_sec == before.st_ctim.tv_sec && after.st_ctim.tv_nsec == before.st_ctim.tv_nsec;
}
#endif

[[nodiscard]] bool hex_digest(const std::string_view text, mixed::DigestV1& result) noexcept {
  if (text.size() != result.bytes.size() * 2U) return false;
  for (std::size_t index = 0U; index < result.bytes.size(); ++index) {
    const auto decode = [](const char value) noexcept -> std::uint8_t {
      if (value >= '0' && value <= '9') return static_cast<std::uint8_t>(value - '0');
      if (value >= 'a' && value <= 'f') return static_cast<std::uint8_t>(value - 'a' + 10);
      return 0xffU;
    };
    const auto high = decode(text[index * 2U]);
    const auto low = decode(text[index * 2U + 1U]);
    if (high == 0xffU || low == 0xffU) return false;
    result.bytes[index] = static_cast<std::uint8_t>((high << 4U) | low);
  }
  return true;
}

[[nodiscard]] bool parse_publication(std::span<const std::byte> bytes, std::array<char, 65U>& object,
                                     std::size_t& object_size, std::size_t& expected_bytes,
                                     mixed::DigestV1& digest) noexcept {
  if (bytes.empty() || bytes.size() > kMaximumPublicationReceiptBytes) return false;
  std::array<char, kMaximumPublicationReceiptBytes + 1U> text{};
  for (std::size_t index = 0U; index < bytes.size(); ++index) text[index] = static_cast<char>(std::to_integer<std::uint8_t>(bytes[index]));
  const std::string_view input(text.data(), bytes.size());
  constexpr std::string_view prefix =
      "{\"schema\":\"latticewake/mixed-seven-publication/v1\",\"format_version\":1,\"profile\":\"d4-mixed-seven\",\"object\":\"objects/";
  constexpr std::string_view middle = ".msv2\",\"bytes\":";
  constexpr std::string_view suffix = ",\"sha256\":\"";
  if (!input.starts_with(prefix) || input.size() < prefix.size() + 64U + middle.size() + 1U + suffix.size() + 64U + 2U) return false;
  std::size_t cursor = prefix.size();
  const auto name = input.substr(cursor, 64U);
  mixed::DigestV1 filename_digest{};
  if (!hex_digest(name, filename_digest)) return false;
  cursor += name.size();
  if (input.substr(cursor, middle.size()) != middle) return false;
  cursor += middle.size();
  const std::size_t number_start = cursor;
  while (cursor < input.size() && input[cursor] >= '0' && input[cursor] <= '9') ++cursor;
  if (cursor == number_start || (cursor - number_start > 1U && input[number_start] == '0')) return false;
  std::uint64_t parsed_bytes = 0U;
  const auto [end, error] = std::from_chars(input.data() + number_start, input.data() + cursor, parsed_bytes);
  if (error != std::errc{} || end != input.data() + cursor || parsed_bytes == 0U || parsed_bytes > kMaximumObjectBytes) return false;
  if (input.substr(cursor, suffix.size()) != suffix) return false;
  cursor += suffix.size();
  const auto digest_text = input.substr(cursor, 64U);
  if (!hex_digest(digest_text, digest) || digest != filename_digest) return false;
  cursor += digest_text.size();
  if (cursor + 2U != input.size() || input[cursor] != '"' || input[cursor + 1U] != '}') return false;
  std::memcpy(object.data(), name.data(), name.size());
  object_size = name.size();
  expected_bytes = static_cast<std::size_t>(parsed_bytes);
  return true;
}

[[nodiscard]] arena_mixed_seven_bootstrap_status_v1 load_publication(const std::string_view root_path,
                                                                       Publication& output) noexcept {
#if !defined(__linux__)
  (void)root_path; (void)output;
  return ARENA_MIXED_SEVEN_BOOTSTRAP_CONTENT_ROOT_REJECTED_V1;
#else
  if (!valid_root(root_path)) return ARENA_MIXED_SEVEN_BOOTSTRAP_CONTENT_ROOT_REJECTED_V1;
  const int root = open_root(root_path);
  if (root < 0 || !secure_directory(root)) { if (root >= 0) ::close(root); return ARENA_MIXED_SEVEN_BOOTSTRAP_CONTENT_ROOT_REJECTED_V1; }
  const int receipt = ::openat(root, "mixed-seven.receipt.json", O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
  if (receipt < 0) { ::close(root); return ARENA_MIXED_SEVEN_BOOTSTRAP_PUBLICATION_REJECTED_V1; }
  struct stat receipt_stat {};
  if (!secure_regular(receipt, kMaximumPublicationReceiptBytes, receipt_stat)) { ::close(receipt); ::close(root); return ARENA_MIXED_SEVEN_BOOTSTRAP_PUBLICATION_REJECTED_V1; }
  std::array<std::byte, kMaximumPublicationReceiptBytes> receipt_bytes{};
  const std::size_t receipt_size = static_cast<std::size_t>(receipt_stat.st_size);
  if (!read_exact(receipt, std::span(receipt_bytes).first(receipt_size)) || !unchanged(receipt, receipt_stat)) { ::close(receipt); ::close(root); return ARENA_MIXED_SEVEN_BOOTSTRAP_PUBLICATION_REJECTED_V1; }
  ::close(receipt);
  std::array<char, 65U> object{};
  std::size_t object_size = 0U;
  std::size_t expected_bytes = 0U;
  mixed::DigestV1 digest{};
  if (!parse_publication(std::span(receipt_bytes).first(receipt_size), object, object_size, expected_bytes, digest)) { ::close(root); return ARENA_MIXED_SEVEN_BOOTSTRAP_PUBLICATION_REJECTED_V1; }
  const int objects = ::openat(root, "objects", O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
  ::close(root);
  if (objects < 0 || !secure_directory(objects)) { if (objects >= 0) ::close(objects); return ARENA_MIXED_SEVEN_BOOTSTRAP_CONTENT_TAMPERED_V1; }
  std::array<char, 71U> object_name{};
  std::memcpy(object_name.data(), object.data(), object_size);
  std::memcpy(object_name.data() + object_size, ".msv2", 5U);
  const int content = ::openat(objects, object_name.data(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
  ::close(objects);
  if (content < 0) return ARENA_MIXED_SEVEN_BOOTSTRAP_CONTENT_TAMPERED_V1;
  struct stat content_stat {};
  if (!secure_regular(content, kMaximumObjectBytes, content_stat) || static_cast<std::size_t>(content_stat.st_size) != expected_bytes) { ::close(content); return ARENA_MIXED_SEVEN_BOOTSTRAP_CONTENT_TAMPERED_V1; }
  Publication candidate{};
  candidate.size = expected_bytes;
  candidate.expected_transport = digest;
  if (!read_exact(content, std::span(candidate.bytes).first(candidate.size)) || !unchanged(content, content_stat)) { ::close(content); return ARENA_MIXED_SEVEN_BOOTSTRAP_CONTENT_TAMPERED_V1; }
  ::close(content);
  output = candidate;
  return ARENA_MIXED_SEVEN_BOOTSTRAP_READY_V1;
#endif
}

[[nodiscard]] bool assemble_request(const binding::MixedSevenBindingProposalV1& bound,
                                    const binding::MixedSevenBindingReceiptV1& binding_receipt,
                                    const mixed::BindingProposalV1& reader,
                                    std::span<const std::byte> scratch,
                                    const mixed::ReceiptV1& reader_receipt,
                                    const RequestV1& input,
                                    const integration::D4Environment& environment,
                                    assembly::MixedSevenBootstrapRequestV1& request) noexcept {
  if (!environment.ready || environment.schema.dimension != 4U || environment.schema.universe_id == 0U ||
      environment.schema.world_id == 0U || environment.schema.schema_digest == 0U ||
      environment.schema.reference_frame_id == 0U || environment.law_spec.law_head == 0U ||
      reader_receipt.transport_sha256 != binding_receipt.source_transport_sha256) return false;
  request.binding = &bound;
  request.binding_receipt = &binding_receipt;
  request.expected_source_transport_sha256 = reader_receipt.transport_sha256;
  request.heads.resident = {
      identity("mixed/configuration", reader_receipt.transport_sha256),
      identity("mixed/content", reader_receipt.transport_sha256),
      identity("mixed/faction", reader_receipt.transport_sha256),
      identity("mixed/doctrine", reader_receipt.transport_sha256),
      identity("mixed/embodiment", reader_receipt.transport_sha256),
      identity("mixed/status", reader_receipt.transport_sha256)};
  request.heads.d4_law_generation_head = environment.law_spec.law_head;
  request.heads.d4_habitat_head = identity("mixed/habitat", reader_receipt.transport_sha256, environment.schema.world_id);
  request.resident_context = {.expected_heads = request.heads.resident,
      .universe_id = environment.schema.universe_id, .world_id = environment.schema.world_id,
      .axis_schema_digest = environment.schema.schema_digest};
  request.deterministic_generation_seed = input.master_seed;
  request.boss_parent_identity = identity("mixed/boss-parent", reader_receipt.transport_sha256, input.session_id);
  request.work_ceiling = assembly::kMixedSevenBootstrapMaximumWorkUnitsV1;
  for (std::size_t lane = 0U; lane < request.initial_lanes.size(); ++lane) {
    const auto lane_identity = identity("mixed/lane", reader_receipt.transport_sha256, lane);
    request.initial_lanes[lane] = {.issuer_sequence = 0U,
        .issuer_sequence_head = identity("mixed/issuer", reader_receipt.transport_sha256, lane),
        .coordinate = {.coordinate_head = environment.seam.topology_head,
                       .reference_frame_id = environment.schema.reference_frame_id,
                       .axes = {static_cast<std::int64_t>(lane), 0, 0, 0}},
        .health_status = {.current_health = lane < 5U ? 100U : 200U,
                          .maximum_health = lane < 5U ? 100U : 200U,
                          .status_head = request.heads.resident.status_catalog_head}};
    (void)lane_identity;
  }
  for (std::size_t lane = 0U; lane < request.actors.size(); ++lane) {
    const auto& source = bound.lanes[lane];
    const auto actor_name = mixed::string_view(reader, scratch, source.content_identity.string_index);
    const auto faction_name = mixed::string_view(reader, scratch, source.faction_identity.string_index);
    const auto doctrine_name = mixed::string_view(reader, scratch, source.faction_doctrine_identity.string_index);
    if (actor_name.empty() || faction_name.empty() || doctrine_name.empty()) return false;
    auto& actor = request.actors[lane];
    actor.actor_identity = source.content_identity;
    actor.faction_identity = source.faction_identity;
    actor.faction_doctrine_identity = source.faction_doctrine_identity;
    actor.faction_binding_identity = identity("mixed/faction-binding", faction_name, lane);
    actor.doctrine_role = static_cast<std::uint8_t>(lane + 1U);
    actor.counter_class = static_cast<std::uint8_t>(lane + 1U);
    const auto morphology = static_cast<body::MorphologySuperfamilyV1>(lane);
    actor.generation.stable_identity = identity("mixed/stable", actor_name, input.session_id);
    actor.generation.explicit_seed = input.master_seed + lane;
    actor.generation.d4_habitat_head = request.heads.d4_habitat_head;
    actor.generation.catalog_generation_head = request.heads.resident.content_catalog_head;
    actor.generation.habitat = {.law_generation_head = environment.law_spec.law_head,
        .habitat_receipt_id = request.heads.d4_habitat_head,
        .material_receipt_id = identity("mixed/material", actor_name),
        .climate_receipt_id = identity("mixed/climate", actor_name)};
    actor.generation.morphology = morphology;
    actor.generation.support_medium = medium_for(morphology);
    actor.generation.culture_receipt_id = identity("mixed/culture", actor_name);
    actor.generation.faction = {.catalog_generation_head = request.heads.resident.content_catalog_head,
        .faction_identity = identity("mixed/faction", faction_name),
        .faction_receipt_id = identity("mixed/faction-doctrine", doctrine_name)};
    actor.generation.role_receipt_id = identity("mixed/role", actor_name);
    actor.generation.ethical_disposition_receipt_id = identity("mixed/ethics", doctrine_name);
  }
  for (std::size_t component = 0U; component < request.boss_components.size(); ++component) {
    const auto& source = bound.lanes[5U + component];
    const auto component_name = mixed::string_view(reader, scratch, source.content_identity.string_index);
    const auto faction_name = mixed::string_view(reader, scratch, source.faction_identity.string_index);
    if (component_name.empty() || faction_name.empty()) return false;
    request.boss_components[component] = {.component_identity = source.content_identity,
        .faction_identity = source.faction_identity, .faction_doctrine_identity = source.faction_doctrine_identity,
        .stable_identity = identity("mixed/boss-component", component_name, input.session_id),
        .faction_binding_identity = identity("mixed/boss-faction", faction_name, component),
        .parent_identity = request.boss_parent_identity,
        .phase_head = identity("mixed/boss-phase", reader_receipt.transport_sha256),
        .phase_generation = 1U, .active = 1U};
  }
  return request.deterministic_generation_seed != 0U;
}

[[nodiscard]] ResultV1 make_result(const arena_mixed_seven_bootstrap_status_v1 status,
                                    const RequestV1& request) noexcept {
  ResultV1 result{};
  result.status = status;
  result.handoff.struct_size = sizeof(result.handoff);
  result.handoff.abi_version = ARENA_MIXED_SEVEN_BOOTSTRAP_ABI_VERSION_V1;
  result.handoff.status = status;
  result.handoff.session_id = request.session_id;
  result.handoff.master_seed = request.master_seed;
  return result;
}

}  // namespace

ResultV1 create_and_publish_v1(const RequestV1& request, arena_simulation_handle* out_handle) noexcept {
  if (out_handle == nullptr || request.content_root.empty() || request.session_id == 0U || request.master_seed == 0U)
    return make_result(ARENA_MIXED_SEVEN_BOOTSTRAP_INVALID_REQUEST_V1, request);
  if (request.cancelled) return make_result(ARENA_MIXED_SEVEN_BOOTSTRAP_CANCELLED_V1, request);
  try {
    Publication publication{};
    const auto loaded = load_publication(request.content_root, publication);
    if (loaded != ARENA_MIXED_SEVEN_BOOTSTRAP_READY_V1) return make_result(loaded, request);
    std::array<std::byte, mixed::kMaximumStringBytes> scratch{};
    mixed::BindingProposalV1 reader{};
    mixed::ReceiptV1 reader_receipt{};
    const mixed::ReadOptionsV1 reader_options{.cancellation = cancelled, .cancellation_context = const_cast<bool*>(&request.cancelled)};
    const auto read = mixed::read_mixed_seven_v1(std::span(publication.bytes).first(publication.size), scratch,
                                                  reader, reader_receipt, reader_options);
    if (read.status == mixed::ReadStatusV1::Cancelled) return make_result(ARENA_MIXED_SEVEN_BOOTSTRAP_CANCELLED_V1, request);
    if (read.status != mixed::ReadStatusV1::Valid) return make_result(ARENA_MIXED_SEVEN_BOOTSTRAP_READER_REJECTED_V1, request);
    if (reader_receipt.transport_sha256 != publication.expected_transport) return make_result(ARENA_MIXED_SEVEN_BOOTSTRAP_CONTENT_TAMPERED_V1, request);
    binding::MixedSevenBindingProposalV1 bound{};
    binding::MixedSevenBindingReceiptV1 binding_receipt{};
    const binding::MixedSevenBindingOptionsV1 binding_options{.cancellation = cancelled, .cancellation_context = const_cast<bool*>(&request.cancelled)};
    const auto bind = binding::bind_mixed_seven_v1(reader, reader_receipt, scratch, bound, binding_receipt, binding_options);
    if (bind.status == binding::MixedSevenBindingStatusV1::Cancelled) return make_result(ARENA_MIXED_SEVEN_BOOTSTRAP_CANCELLED_V1, request);
    if (bind.status != binding::MixedSevenBindingStatusV1::Ready) return make_result(ARENA_MIXED_SEVEN_BOOTSTRAP_BINDING_REJECTED_V1, request);
    integration::D4Environment environment{sim::kRulesetGeneration};
    assembly::MixedSevenBootstrapRequestV1 assembly_request{};
    if (!assemble_request(bound, binding_receipt, reader, scratch, reader_receipt, request, environment, assembly_request))
      return make_result(ARENA_MIXED_SEVEN_BOOTSTRAP_ENVIRONMENT_REJECTED_V1, request);
    assembly::MixedSevenBootstrapProposalV1 proposal{};
    assembly::MixedSevenBootstrapReceiptV1 receipt{};
    const auto assembled = assembly::assemble_mixed_seven_bootstrap_v1(assembly_request, proposal, receipt);
    if (assembled.status == assembly::MixedSevenBootstrapStatusV1::Cancelled) return make_result(ARENA_MIXED_SEVEN_BOOTSTRAP_CANCELLED_V1, request);
    if (assembled.status != assembly::MixedSevenBootstrapStatusV1::Ready) return make_result(ARENA_MIXED_SEVEN_BOOTSTRAP_ASSEMBLY_REJECTED_V1, request);
    sim::Simulation live({.session_id = request.session_id, .master_seed = request.master_seed,
        .ruleset_generation = sim::kRulesetGeneration, .content_compatibility_generation = binding::kMixedSevenCatalogGenerationV1,
        .tick_pipeline_version = sim::kTickPipelineVersion, .resident_profile = sim::D4ResidentProfile::MixedSeven});
    if (live.import_mixed_seven_bootstrap(proposal, receipt, request.cancelled) != sim::MixedSevenBootstrapImportStatusV1::Imported)
      return make_result(request.cancelled ? ARENA_MIXED_SEVEN_BOOTSTRAP_CANCELLED_V1 : ARENA_MIXED_SEVEN_BOOTSTRAP_IMPORT_REJECTED_V1, request);
    const auto canonical_hash = live.canonical_hash();
    arena_simulation_handle staged = 0U;
    const arena_result published = interop::publish_bootstrapped_simulation_v6(std::move(live), &staged);
    if (published != ARENA_RESULT_OK) return make_result(published == ARENA_RESULT_ALLOCATION_FAILURE ?
        ARENA_MIXED_SEVEN_BOOTSTRAP_ALLOCATION_FAILURE_V1 : published == ARENA_RESULT_HANDLE_CAPACITY_EXHAUSTED ?
        ARENA_MIXED_SEVEN_BOOTSTRAP_HANDLE_CAPACITY_V1 : ARENA_MIXED_SEVEN_BOOTSTRAP_HANDLE_PUBLICATION_REJECTED_V1, request);
    ResultV1 result = make_result(ARENA_MIXED_SEVEN_BOOTSTRAP_READY_V1, request);
    result.handoff.content_generation = binding::kMixedSevenCatalogGenerationV1;
    result.handoff.universe_id = proposal.residents.state.universe_id;
    result.handoff.world_id = proposal.residents.state.world_id;
    result.handoff.axis_schema_digest = proposal.residents.state.axis_schema_digest;
    result.handoff.d4_law_head = proposal.heads.d4_law_generation_head;
    result.handoff.bootstrap_proposal_digest = receipt.proposal_digest;
    result.handoff.bootstrap_receipt_digest = receipt.receipt_digest;
    result.handoff.canonical_hash = canonical_hash;
    std::memcpy(result.handoff.msv2_transport_sha256, reader_receipt.transport_sha256.bytes.data(), reader_receipt.transport_sha256.bytes.size());
    *out_handle = staged;
    return result;
  } catch (const std::bad_alloc&) {
    return make_result(ARENA_MIXED_SEVEN_BOOTSTRAP_ALLOCATION_FAILURE_V1, request);
  } catch (...) {
    return make_result(ARENA_MIXED_SEVEN_BOOTSTRAP_HANDLE_PUBLICATION_REJECTED_V1, request);
  }
}

}  // namespace latticewake::sim::bootstrap::mixed_v3
