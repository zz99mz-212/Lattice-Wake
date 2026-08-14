#include "sim/actors/population/d4_population_admission_v2.hpp"

namespace latticewake::sim::actors::population {
namespace {
constexpr std::uint64_t kOffset = 14'695'981'039'346'656'037ULL;
constexpr std::uint64_t kPrime = 1'099'511'628'211ULL;
void byte(std::uint64_t &h, std::uint8_t v) noexcept { h ^= v; h *= kPrime; }
template <typename T> void mix(std::uint64_t &h, T v) noexcept { const auto n=static_cast<std::uint64_t>(v); for(std::size_t i=0;i<sizeof(n);++i) byte(h,static_cast<std::uint8_t>(n>>(8U*i))); }
template <typename T, std::size_t N> bool zero(const std::array<T,N>& v) noexcept { for(auto n:v) if(n!=T{}) return false; return true; }
bool heads(const D4MixedEncounterHeadsV1 &v) noexcept { return v.content_head&&v.law_head&&v.habitat_head&&v.faction_head&&v.doctrine_head; }
bool valid_role(D4MixedRoleV1 v) noexcept { return static_cast<unsigned>(v) <= static_cast<unsigned>(D4MixedRoleV1::BossComponentB); }
std::uint64_t digest_entry(const D4MixedPopulationEntryV1 &v) noexcept {
  std::uint64_t h=kOffset; mix(h,v.body.canonical_digest); mix(h,v.stable_identity); mix(h,v.boss_parent_identity); mix(h,v.readable_tell_mask); mix(h,v.roster_slot); mix(h,v.issuer_lane); mix(h,v.role); mix(h,v.doctrine_role); mix(h,v.sensory_profile); mix(h,v.counter_class); for(auto n:v.reserved)mix(h,n); return h;
}
std::uint64_t digest(const D4PopulationStartupPlanV2 &v) noexcept {
  std::uint64_t h=kOffset; mix(h,v.contract_version);mix(h,v.canonical_size);mix(h,v.heads.content_head);mix(h,v.heads.law_head);mix(h,v.heads.habitat_head);mix(h,v.heads.faction_head);mix(h,v.heads.doctrine_head);mix(h,v.encounter_identity);for(const auto &e:v.entries)mix(h,digest_entry(e));mix(h,v.entry_count);mix(h,v.mechanical_signature_count);mix(h,v.doctrine_role_count);mix(h,v.sensory_profile_count);mix(h,v.counter_class_count);for(auto n:v.reserved)mix(h,n);return h;
}
D4PopulationAdmissionStatusV2 validate_entry(const D4MixedPopulationEntryV1 &e, const D4MixedEncounterHeadsV1 &h, std::uint64_t encounter) noexcept {
  if (!valid_role(e.role) || e.stable_identity==0U || e.roster_slot>=kD4MixedEncounterCapacity || !zero(e.reserved)) return D4PopulationAdmissionStatusV2::InvalidRole;
  if (e.issuer_lane != e.roster_slot) return D4PopulationAdmissionStatusV2::ReboundLane;
  if (e.readable_tell_mask==0U) return D4PopulationAdmissionStatusV2::MissingTell;
  if (e.counter_class==0U) return D4PopulationAdmissionStatusV2::MissingCounter;
  if (actors::embodiment::validate_d4_embodiment_witness(e.body)!=actors::embodiment::D4EmbodimentAdmissionStatusV1::Ready || e.body.stable_identity!=e.stable_identity || e.body.heads.content_head!=h.content_head || e.body.heads.law_head!=h.law_head || e.body.heads.habitat_head!=h.habitat_head || e.body.heads.faction_head!=h.faction_head || e.body.heads.doctrine_head!=h.doctrine_head) return D4PopulationAdmissionStatusV2::InvalidBody;
  const bool boss=e.role==D4MixedRoleV1::BossComponentA||e.role==D4MixedRoleV1::BossComponentB;
  if ((boss && e.boss_parent_identity!=encounter) || (!boss && e.boss_parent_identity!=0U)) return D4PopulationAdmissionStatusV2::InvalidBoss;
  return D4PopulationAdmissionStatusV2::Ready;
}
D4PopulationAdmissionStatusV2 validate_core(const D4PopulationStartupPlanV2 &p, bool sealed) noexcept {
  if (p.contract_version!=kD4PopulationAdmissionV2ContractVersion || p.canonical_size!=sizeof(p) || (sealed&&p.canonical_digest!=digest(p))) return D4PopulationAdmissionStatusV2::NonCanonicalDigest;
  if (!heads(p.heads)||p.encounter_identity==0U||p.entry_count!=kD4MixedEncounterRoleCount||!zero(p.reserved)) return D4PopulationAdmissionStatusV2::InvalidCount;
  std::uint8_t mech=0, doctrine=0,sensory=0,counter=0;
  for(std::size_t i=0;i<p.entry_count;++i){const auto s=validate_entry(p.entries[i],p.heads,p.encounter_identity);if(s!=D4PopulationAdmissionStatusV2::Ready)return s; bool role=false,ms=false,ds=false,ss=false,cs=false;for(std::size_t j=0;j<i;++j){const auto&o=p.entries[j];if(o.stable_identity==p.entries[i].stable_identity)return D4PopulationAdmissionStatusV2::DuplicateIdentity;if(o.roster_slot==p.entries[i].roster_slot)return D4PopulationAdmissionStatusV2::DuplicateSlot;if(o.issuer_lane==p.entries[i].issuer_lane)return D4PopulationAdmissionStatusV2::ReboundLane;if(o.role==p.entries[i].role)role=true;if(o.body.mechanical_signature==p.entries[i].body.mechanical_signature)ms=true;if(o.doctrine_role==p.entries[i].doctrine_role)ds=true;if(o.sensory_profile==p.entries[i].sensory_profile)ss=true;if(o.counter_class==p.entries[i].counter_class)cs=true;}if(role)return D4PopulationAdmissionStatusV2::InvalidRole;if(!ms)++mech;if(!ds)++doctrine;if(!ss)++sensory;if(!cs)++counter;}
  for(std::size_t i=p.entry_count;i<p.entries.size();++i)if(digest_entry(p.entries[i])!=digest_entry(D4MixedPopulationEntryV1{}))return D4PopulationAdmissionStatusV2::InvalidCount;
  if(mech<3U||doctrine<3U||sensory<2U||counter<3U)return D4PopulationAdmissionStatusV2::InsufficientDiversity;
  if(sealed&&(p.mechanical_signature_count!=mech||p.doctrine_role_count!=doctrine||p.sensory_profile_count!=sensory||p.counter_class_count!=counter))return D4PopulationAdmissionStatusV2::NonCanonicalDigest;
  return D4PopulationAdmissionStatusV2::Ready;
}
} // namespace
D4PopulationAdmissionStatusV2 validate_d4_population_plan_v2(const D4PopulationStartupPlanV2 &p) noexcept{return validate_core(p,true);}
D4PopulationAdmissionStatusV2 admit_d4_population_v2(
    const D4PopulationAdmissionRequestV2 &r, D4PopulationStartupPlanV2 &output) noexcept {
  if (r.cancellation_requested > 1U) return D4PopulationAdmissionStatusV2::InvalidCancellation;
  if (r.cancellation_requested != 0U) return D4PopulationAdmissionStatusV2::Cancelled;
  if (!heads(r.heads) || r.encounter_identity == 0U || r.entry_count != kD4MixedEncounterRoleCount ||
      !zero(r.reserved)) return D4PopulationAdmissionStatusV2::InvalidCount;
  D4PopulationStartupPlanV2 p{};
  p.heads = r.heads; p.encounter_identity = r.encounter_identity; p.entries = r.entries; p.entry_count = r.entry_count;
  p.canonical_size = static_cast<std::uint32_t>(sizeof(p));
  auto status = validate_core(p, false);
  if (status != D4PopulationAdmissionStatusV2::Ready) return status;
  for (std::size_t i = 0; i < p.entry_count; ++i) {
    bool seen = false;
    for (std::size_t j = 0; j < i; ++j) if (p.entries[j].body.mechanical_signature == p.entries[i].body.mechanical_signature) seen = true;
    if (!seen) ++p.mechanical_signature_count;
    seen = false;
    for (std::size_t j = 0; j < i; ++j) if (p.entries[j].doctrine_role == p.entries[i].doctrine_role) seen = true;
    if (!seen) ++p.doctrine_role_count;
    seen = false;
    for (std::size_t j = 0; j < i; ++j) if (p.entries[j].sensory_profile == p.entries[i].sensory_profile) seen = true;
    if (!seen) ++p.sensory_profile_count;
    seen = false;
    for (std::size_t j = 0; j < i; ++j) if (p.entries[j].counter_class == p.entries[i].counter_class) seen = true;
    if (!seen) ++p.counter_class_count;
  }
  p.canonical_size = static_cast<std::uint32_t>(sizeof(p));
  p.canonical_digest = digest(p);
  status = validate_core(p, true);
  if (status != D4PopulationAdmissionStatusV2::Ready) return status;
  output = p;
  return status;
}
} // namespace latticewake::sim::actors::population
