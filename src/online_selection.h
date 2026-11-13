#pragma once
#include "online_ready.h"
#include <functional>

namespace online {
struct PlayerSelection {
 uint32_t mecha=0;bool resolved=false;
 EquipmentSlots equipment=[](){EquipmentSlots slots;slots.fill(equipment_empty);return slots;}();
 Digest catalog={};
 bool valid()const{
  if(!valid_mecha(mecha)||!equipment_unique(equipment))return false;
  if(!resolved){if(catalog!=Digest{})return false;for(auto id:equipment)if(id!=equipment_empty)return false;return true;}
  if(catalog==Digest{})return false;
  for(auto id:equipment)if(id!=equipment_empty&&id>=500)return false;
  return true;
 }
 std::vector<uint8_t> bytes()const{
  std::vector<uint8_t> out;put32(out,mecha);put32(out,resolved?1:0);
  for(auto id:equipment)put32(out,id);out.insert(out.end(),catalog.begin(),catalog.end());return out;
 }
 bool operator==(const PlayerSelection&)const=default;
};
struct SharedSelection {
 uint32_t stage=1,target=2,music=0xffffffffu,seed=0x42565331;
 bool valid()const{return stage<=220&&stage!=9&&valid_set_preset(target)&&valid_music(music);}
 std::vector<uint8_t> bytes()const{std::vector<uint8_t> out;for(auto value:{stage,target,music,seed})put32(out,value);return out;}
 bool operator==(const SharedSelection&)const=default;
};
struct SelectionSnapshot {
 bool connected=false,peerKnown=false,pending=false,synchronized=false,locked=false;
 unsigned player=0;std::array<PlayerSelection,2> players;SharedSelection shared;
 std::array<uint32_t,2> versions={};
};
// Called under the mailbox mutex. Each sender owns one full snapshot; only
// the host snapshot has shared settings. New versions may supersede packets
// whose ACK was lost, while one version can never name two different values.
class SelectionSync {
 static constexpr size_t playerBytes=4*(2+equipment_slots)+32,sharedBytes=16;
 unsigned role_;SelectionSnapshot state_;uint32_t acknowledged_=0,sentVersion_=0;
 uint64_t revision_=0,lastSent_=0;std::vector<uint8_t> peerPayload_;
 std::function<bool(const PlayerSelection&)> validator_;
 static std::optional<PlayerSelection> read_player(const uint8_t* bytes){
  PlayerSelection value;value.mecha=get32(bytes);uint32_t resolved=get32(bytes+4);if(resolved>1)return {};
  value.resolved=resolved!=0;for(unsigned i=0;i<equipment_slots;i++)value.equipment[i]=get32(bytes+8+4*i);
  memcpy(value.catalog.data(),bytes+8+4*equipment_slots,value.catalog.size());
  if(!value.valid())return {};return value;
 }
 bool incoming_valid(const PlayerSelection& player)const{
  // An optional catalog callback must not unwind the networking poll.
  try{return !validator_||validator_(player);}catch(...){return false;}
 }
 static ControlPacket ack(uint32_t version){ControlPacket packet{Kind::SelectionAck,{}};put32(packet.bytes,version);return packet;}
 void edited(){if(state_.connected)state_.versions[role_]++;sentVersion_=0;revision_++;}
public:
 explicit SelectionSync(unsigned role=0):role_(role){state_.player=role;state_.players[0].mecha=0;state_.players[1].mecha=1;}
 void validator(std::function<bool(const PlayerSelection&)> validate){validator_=std::move(validate);}
 SelectionSnapshot snapshot()const{
  auto result=state_;result.synchronized=result.connected&&result.peerKnown&&acknowledged_==result.versions[role_];
  result.pending=result.connected&&!result.synchronized;return result;
 }
 uint64_t revision()const{return revision_;}
 void connected(bool value){
  if(state_.connected==value)return;
  auto own=state_.players[role_];auto shared=state_.shared;state_={};state_.player=role_;state_.connected=value;
  state_.players[0].mecha=0;state_.players[1].mecha=1;state_.players[role_]=own;
  if(role_==0)state_.shared=shared;if(value)state_.versions[role_]=1;
  acknowledged_=sentVersion_=0;lastSent_=0;peerPayload_.clear();revision_++;
 }
 bool choose(const PlayerSelection& player){
  if(state_.locked||!player.valid()||player==state_.players[role_]||(state_.connected&&state_.versions[role_]==UINT32_MAX))return false;
  state_.players[role_]=player;edited();return true;
 }
 bool set_shared(const SharedSelection& shared){
  if(role_!=0||state_.locked||!shared.valid()||shared==state_.shared||(state_.connected&&state_.versions[role_]==UINT32_MAX))return false;
  state_.shared=shared;edited();return true;
 }
 void freeze(){if(!state_.locked){state_.locked=true;revision_++;}}
 std::vector<uint8_t> context()const{
  std::vector<uint8_t> out;put32(out,state_.versions[0]);put32(out,state_.versions[1]);
  for(auto& player:state_.players){auto bytes=player.bytes();out.insert(out.end(),bytes.begin(),bytes.end());}
  auto bytes=state_.shared.bytes();out.insert(out.end(),bytes.begin(),bytes.end());return out;
 }
 std::optional<ControlPacket> receive(Kind kind,const uint8_t* bytes,size_t size){
  if(!state_.connected||!bytes)return {};
  if(kind==Kind::SelectionAck){
   if(size==4&&sentVersion_&&get32(bytes)==state_.versions[role_]&&sentVersion_==state_.versions[role_]&&acknowledged_!=sentVersion_){acknowledged_=sentVersion_;revision_++;}
   return {};
  }
  unsigned remote=1-role_;size_t expected=4+playerBytes+(remote==0?sharedBytes:0);
  if(kind!=Kind::Selection||size!=expected)return {};uint32_t version=get32(bytes);
  if(!version||version<state_.versions[remote])return {};
  if(state_.peerKnown&&version==state_.versions[remote]){
   if(peerPayload_.size()!=size||memcmp(bytes,peerPayload_.data(),size))return {};
   return ack(version);
  }
  if(state_.locked)return {};
  auto player=read_player(bytes+4);if(!player||!incoming_valid(*player))return {};
  SharedSelection shared=state_.shared;
  if(remote==0){const uint8_t* settings=bytes+4+playerBytes;shared={get32(settings),get32(settings+4),get32(settings+8),get32(settings+12)};if(!shared.valid())return {};}
  state_.players[remote]=*player;if(remote==0)state_.shared=shared;
  state_.versions[remote]=version;state_.peerKnown=true;peerPayload_.assign(bytes,bytes+size);revision_++;return ack(version);
 }
 std::optional<ControlPacket> next_packet(uint64_t now){
  if(!state_.connected||acknowledged_==state_.versions[role_])return {};
  if(sentVersion_==state_.versions[role_]&&now-lastSent_<250)return {};
  ControlPacket packet{Kind::Selection,{}};put32(packet.bytes,state_.versions[role_]);
  auto bytes=state_.players[role_].bytes();packet.bytes.insert(packet.bytes.end(),bytes.begin(),bytes.end());
  if(role_==0){bytes=state_.shared.bytes();packet.bytes.insert(packet.bytes.end(),bytes.begin(),bytes.end());}
  sentVersion_=state_.versions[role_];lastSent_=now;return packet;
 }
};
}
