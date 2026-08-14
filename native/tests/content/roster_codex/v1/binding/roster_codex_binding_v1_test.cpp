#include "content/roster_codex/v1/binding/roster_codex_binding_v1.hpp"

#include <array>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <vector>

namespace {
namespace reader = latticewake::content::roster_codex::v1;
namespace binding = reader::binding;
[[noreturn]] void fail(const char* x) { std::cerr << "FAIL: " << x << '\n'; std::exit(1); }
void expect(bool ok, const char* x) { if (!ok) fail(x); }
std::vector<std::byte> read_bytes(const std::filesystem::path& file) { std::ifstream in(file, std::ios::binary); expect(static_cast<bool>(in), "fixture opens"); std::vector<char> chars((std::istreambuf_iterator<char>(in)), {}); std::vector<std::byte> bytes(chars.size()); for (std::size_t i=0;i<chars.size();++i) bytes[i]=static_cast<std::byte>(static_cast<unsigned char>(chars[i])); return bytes; }
std::vector<std::byte> fixture(const std::filesystem::path& file) { const std::string cmd="node --input-type=module -e \"import fs from 'node:fs';import {cookPaths} from './tools/content/roster-codex-v1-cooker.mjs';fs.writeFileSync(process.argv[1],cookPaths());\" "+file.string(); expect(std::system(cmd.c_str())==0,"Node cooker succeeds"); return read_bytes(file); }
struct Source { reader::ProposalV1 proposal{}; reader::ReceiptV1 receipt{}; std::array<std::byte,reader::kMaximumScratchBytes> scratch{}; };
Source source(const std::vector<std::byte>& bytes) { Source s{}; expect(reader::read_roster_codex_v1(bytes,s.scratch,s.proposal,s.receipt).status==reader::ReadStatusV1::Valid,"reader source validates"); return s; }
std::string_view text(const Source& s, reader::StringSpanV1 x) { return reader::string_view(s.proposal,s.scratch,x); }
reader::StringSpanV1 find_string(const Source& s,std::string_view wanted) { for(std::size_t i=0;i<s.proposal.string_count;++i) if(text(s,s.proposal.strings[i])==wanted)return s.proposal.strings[i]; fail("string exists"); }
reader::RecordV1& record(Source& s,reader::RecordCategoryV1 c,std::string_view id) { for(std::size_t i=0;i<s.proposal.record_count;++i) if(s.proposal.records[i].category==c&&text(s,s.proposal.records[i].identity)==id)return s.proposal.records[i]; fail("record exists"); }
reader::FieldV1& field(Source& s,reader::RecordV1& r,std::string_view key) { for(std::size_t i=0;i<r.field_count;++i){auto& f=s.proposal.fields[r.first_field+i];if(text(s,f.key)==key)return f;} fail("field exists"); }
reader::RecordV1& training_record(Source& s,std::string_view kind,std::string_view id) { for(std::size_t i=0;i<s.proposal.record_count;++i){auto& r=s.proposal.records[i];if(r.category==reader::RecordCategoryV1::TrainingContract&&text(s,field(s,r,"actor_kind").value)==kind&&text(s,field(s,r,"entity_id").value)==id)return r;} fail("training record exists"); }
bool cancelled(void*) noexcept { return true; }
binding::BindingStatusV1 bind(const Source& s,binding::ProposalV1& out,binding::ReceiptV1& receipt,binding::OptionsV1 options={}) { return binding::bind_roster_codex_v1(s.proposal,s.receipt,s.scratch,out,receipt,options).status; }
void atomic_reject(const Source& s,binding::BindingStatusV1 expected,const char* message) { binding::ProposalV1 out{}; binding::ReceiptV1 receipt{}; out.champions[0].id.span.size=123U;receipt.work_units=456U;const auto before=out;const auto before_receipt=receipt;expect(bind(s,out,receipt)==expected,message);expect(std::memcmp(&out,&before,sizeof(out))==0&&std::memcmp(&receipt,&before_receipt,sizeof(receipt))==0,"failure atomic"); }
}  // namespace
int main() {
  const auto file=std::filesystem::temp_directory_path()/"latticewake-roster-codex-binding-v1.lwrc";
  const auto bytes=fixture(file); auto s=source(bytes); binding::ProposalV1 out{};binding::ReceiptV1 receipt{};
  expect(bind(s,out,receipt)==binding::BindingStatusV1::Ready,"valid reader proposal binds");
  expect(!out.runtime_authority&&!receipt.runtime_authority&&out.champions[0].abilities[0].slot.span.size>0U&&out.champions[0].consumable_d.span.size>0U&&out.champions[0].consumable_f.span.size>0U&&out.champions[0].abilities[0].name.span.size>0U&&out.echoes[0].habitat.span.size>0U&&out.factions[0].doctrine.span.size>0U&&out.bosses[0].component_count>=3U&&out.progression[8].axis_count==12U&&out.training[33].fallback_policy.span.size>0U&&out.tell_count==26U,"typed authoring selection preserves actors progression training tells and non-authority");
  auto stale=s; stale.receipt.payload_sha256.bytes[0]^=1U; atomic_reject(stale,binding::BindingStatusV1::StaleReceipt,"forged/stale receipt rejects");
  auto alias=s; record(alias,reader::RecordCategoryV1::Champion,"bulwark").identity=find_string(alias,"pathfinder"); atomic_reject(alias,binding::BindingStatusV1::CountMismatch,"champion alias rejects");
  auto lost=s; lost.proposal.record_count=static_cast<std::uint16_t>(lost.proposal.record_count-1U); atomic_reject(lost,binding::BindingStatusV1::CountMismatch,"record loss rejects");
  auto role=s; field(role,record(role,reader::RecordCategoryV1::Champion,"pathfinder"),"role").value=find_string(role,"seam_denial"); atomic_reject(role,binding::BindingStatusV1::InvalidCrossReference,"champion role laundering rejects");
  auto dimension=s; field(dimension,record(dimension,reader::RecordCategoryV1::Dimension,"4"),"new_axis").value=find_string(dimension,"x5"); atomic_reject(dimension,binding::BindingStatusV1::InvalidCrossReference,"dimension axis mismatch rejects");
  auto lore=s; field(lore,record(lore,reader::RecordCategoryV1::Lore,"lore_route_scar"),"truth_status").value=find_string(lore,"unverified"); atomic_reject(lore,binding::BindingStatusV1::InvalidCrossReference,"lore truth mismatch rejects");
  auto training=s; field(training,training_record(training,"boss","furnace_pilgrim"),"fallback_policy").value=find_string(training,"fallback.echo.mire_threader.v1"); atomic_reject(training,binding::BindingStatusV1::InvalidCrossReference,"training identity mismatch rejects");
  auto boss=s; for(std::size_t i=0;i<boss.proposal.record_count;++i)if(boss.proposal.records[i].category==reader::RecordCategoryV1::BossComponent){boss.proposal.records[i].owner=0U;break;} atomic_reject(boss,binding::BindingStatusV1::InvalidCrossReference,"boss component parent rejects");
  auto ordering=s; for(std::size_t i=0;i<ordering.proposal.record_count;++i)if(ordering.proposal.records[i].category==reader::RecordCategoryV1::Ability){field(ordering,ordering.proposal.records[i],"slot").value=find_string(ordering,"R");break;} atomic_reject(ordering,binding::BindingStatusV1::InvalidOrder,"ability ordering rejects");
  auto ability_loss=s; for(std::size_t i=0;i<ability_loss.proposal.record_count;++i)if(ability_loss.proposal.records[i].category==reader::RecordCategoryV1::Ability){field(ability_loss,ability_loss.proposal.records[i],"name").value={};break;} atomic_reject(ability_loss,binding::BindingStatusV1::MissingField,"empty ability name rejects");
  binding::ProposalV1 cancelled_output{};const auto before=cancelled_output;const binding::OptionsV1 options{.cancellation=cancelled};expect(bind(s,cancelled_output,receipt,options)==binding::BindingStatusV1::Cancelled&&std::memcmp(&cancelled_output,&before,sizeof(before))==0,"cancellation atomic");
  std::error_code ignored{};std::filesystem::remove(file,ignored);std::cout<<"roster_codex_binding_v1_test passed\n";
}
