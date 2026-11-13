#pragma once
#include "online_probe.h"
#include "online_link_code.h"
#include <mutex>
#include <algorithm>

static std::future<online::ProbeProgress> online_task;
static std::atomic_bool online_cancel=false;
static std::mutex online_mutex;
static online::ProbeProgress online_progress;
static bool online_mode=true;
static std::shared_ptr<online::ChatMailbox> online_chat=std::make_shared<online::ChatMailbox>();
static char online_name[online::name_max_bytes+1]="Player";
static online::Digest online_equipment_digest={};
static bool online_room_active(){return online_mode&&(online_task.valid()||online_chat->snapshot().connected);}
static online::Digest online_catalog_digest(){
 online::Digest result={};if(equipment_catalog.empty())return result;std::vector<uint8_t> bytes;
 for(auto& entry:equipment_catalog){
  online::put32(bytes,entry.first);std::vector<std::pair<unsigned,unsigned>> moves;
  for(auto& move:entry.second.moves)moves.push_back({move.id,move.type});std::sort(moves.begin(),moves.end());
  online::put32(bytes,unsigned(moves.size()));for(auto move:moves){online::put32(bytes,move.first);online::put32(bytes,move.second);}
 }
 HCRYPTPROV provider=0;HCRYPTHASH hash=0;if(!CryptAcquireContextW(&provider,nullptr,nullptr,PROV_RSA_AES,CRYPT_VERIFYCONTEXT))return result;
 if(CryptCreateHash(provider,CALG_SHA_256,0,0,&hash)){
  DWORD size=32;if(!CryptHashData(hash,bytes.data(),DWORD(bytes.size()),0)||!CryptGetHashParam(hash,HP_HASHVAL,result.data(),&size,0))result={};CryptDestroyHash(hash);
 }CryptReleaseContext(provider,0);return result;
}
static online::PlayerSelection online_player_selection(unsigned mecha,const EquipmentSlots* explicitSlots=nullptr){
 online::PlayerSelection choice;choice.mecha=mecha;auto found=equipment_catalog.find(mecha);
 // Each online user reuses their own local 1P presets, independent of match role.
 auto slots=explicitSlots?*explicitSlots:equipment_profiles.get(0,mecha,equipment_catalog);
 if(found!=equipment_catalog.end()&&equipment_valid(found->second,slots)&&online_equipment_digest!=online::Digest{}){
  choice.resolved=true;choice.equipment=slots;choice.catalog=online_equipment_digest;
 }return choice;
}
static int online_choice_index(const std::vector<Choice>& choices,unsigned id){for(unsigned i=0;i<choices.size();i++)if(choices[i].id==id)return int(i);return 0;}
static std::string online_choice_label(const std::vector<Choice>& choices,unsigned id){for(auto& choice:choices)if(choice.id==id)return choice.label;return "Unknown selection ["+std::to_string(id)+"]";}
static void online_readonly_choice(const char* id,const std::string& label){
 ImGui::BeginDisabled();
 if(ImGui::BeginCombo(id,label.c_str()))ImGui::EndCombo();
 ImGui::EndDisabled();
}
static void online_mecha_combo(const char* id,int& selected,unsigned player,const online::ChatSnapshot& snapshot,bool active){
 if(active&&player!=snapshot.player){
  auto label=snapshot.selection.peerKnown?online_choice_label(mechas,snapshot.selection.players[player].mecha):"Waiting for the other player...";
  online_readonly_choice(id,label);
  return;
 }
 ImGui::BeginDisabled(active&&(snapshot.ready.starting||snapshot.ready.started));
 choice_combo(id,selected,mechas);
 ImGui::EndDisabled();
}
static bool online_equipment_draft=false;
static std::weak_ptr<online::ChatMailbox> equipment_draft_room;
static void online_open_equipment_editor(unsigned player,unsigned mecha,bool active){
 online_equipment_draft=active;
 equipment_draft_room=active?online_chat:nullptr;
 open_equipment_editor(active?0:player,mecha,player);
}
static bool online_equipment_editable(const online::ChatSnapshot& current){
 if(!online_equipment_draft)return !online_room_active();
 return equipment_draft_room.lock()==online_chat&&current.connected&&!current.ready.starting&&!current.ready.started
     &&equipment_editor_player==0&&equipment_editor_display_player==current.player
     &&equipment_editor_mecha==current.selection.players[current.player].mecha;
}
static bool online_equipment_commit(unsigned profile,unsigned mecha,const EquipmentSlots& slots){
 auto current=online_chat->snapshot();
 if(!online_equipment_editable(current))return false;
 if(!online_equipment_draft)return true;
 if(profile!=0||mecha!=current.selection.players[current.player].mecha)return false;
 auto choice=online_player_selection(mecha,&slots);
 return choice.resolved&&online_chat->choose(choice,true);
}
static int online_inspect_player=-1;
static void online_open_equipment_view(unsigned player){online_inspect_player=int(player);ImGui::OpenPopup("Opponent equipment");}
static void online_equipment_view(float scale){
 ImGui::SetNextWindowSize(ImVec2(540*scale,390*scale),ImGuiCond_Always);
 if(!ImGui::BeginPopupModal("Opponent equipment",nullptr,ImGuiWindowFlags_NoResize))return;
 auto snapshot=online_chat->snapshot();unsigned player=unsigned(online_inspect_player);if(player>1){ImGui::CloseCurrentPopup();ImGui::EndPopup();return;}
 const auto& choice=snapshot.selection.players[player];
 if(!snapshot.connected)ImGui::TextUnformatted("This lobby has ended.");
 else ImGui::Text("%uP - %s",player+1,online_choice_label(mechas,choice.mecha).c_str());
 if(snapshot.connected&&!snapshot.selection.peerKnown)ImGui::TextWrapped("Waiting for the other player's selection.");
 else if(snapshot.connected&&!choice.resolved)ImGui::TextWrapped("The other player is using the default equipment selection for this test.");
 else if(snapshot.connected&&ImGui::BeginTable("remote-loadout",3,ImGuiTableFlags_ScrollY|ImGuiTableFlags_RowBg,ImVec2(0,270*scale))){
  ImGui::TableSetupColumn("Button");ImGui::TableSetupColumn("Range");ImGui::TableSetupColumn("Move");ImGui::TableHeadersRow();const char* ranges[]={"Melee","Dash","Mid range","Long range"};
  auto found=choice.catalog==online_equipment_digest?equipment_catalog.find(choice.mecha):equipment_catalog.end();
  for(unsigned i=0;i<14;i++){
   ImGui::TableNextRow();ImGui::TableNextColumn();if(i<12)ImGui::Text("%c",'A'+i/4);else ImGui::Text("FC %u",i-11);
   ImGui::TableNextColumn();ImGui::TextUnformatted(i<12?ranges[i%4]:"Force Crash");ImGui::TableNextColumn();
   auto move=found==equipment_catalog.end()?nullptr:equipment_move(found->second,choice.equipment[i]);
   if(choice.equipment[i]==equipment_empty)ImGui::TextUnformatted("Empty");else if(move)ImGui::TextUnformatted(move->name.c_str());else ImGui::Text("Move %u",choice.equipment[i]);
  }ImGui::EndTable();
 }
 if(ImGui::Button("Close"))ImGui::CloseCurrentPopup();ImGui::EndPopup();
}
static bool online_name_loaded=false;
static std::string online_name_notice;
static void load_online_name(){
 if(online_name_loaded)return;online_name_loaded=true;
 std::ifstream input(directory+L"BaldrVS-player-name.txt",std::ios::binary);std::string name;
 if(online::read_player_name(input,name))strcpy_s(online_name,name.c_str());
}
static bool save_online_name(){
 std::string name=online::trim_name(online_name);
 if(!online::valid_player_name(name)){online_name_notice="Enter a name of 1 to 24 characters.";return false;}
 strcpy_s(online_name,name.c_str());
 std::ofstream file(directory+L"BaldrVS-player-name.txt.tmp",std::ios::binary);
 bool good=online::write_player_name(file,name);file.close();
 if(!good||!file||!MoveFileExW((directory+L"BaldrVS-player-name.txt.tmp").c_str(),(directory+L"BaldrVS-player-name.txt").c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
  online_name_notice="Your name can be used now, but could not be saved here.";return false;
 }
 online_name_notice.clear();return true;
}
static std::future<std::string> online_code_task;
static char online_link[97]={};
static void online_panel(float scale,unsigned p1,unsigned p2,unsigned map,unsigned target,unsigned song,bool localBusy){
 load_online_name();
 ImGui::SetCursorPos(ImVec2(42*scale,(std::max)(435*scale,ImGui::GetCursorPosY()+8*scale)));
 ImGui::SeparatorText("ONLINE VS - DEVELOPMENT");
 ImGui::BeginDisabled(online_task.valid()||online_code_task.valid());ImGui::Checkbox("Online setup",&online_mode);ImGui::EndDisabled();
 if(!online_mode)return;
 static const auto helperPath=directory+L"BaldrAutoPunch.dll";
 static const DWORD helperAttributes=GetFileAttributesW(helperPath.c_str());
 static const bool helperPresent=helperAttributes!=INVALID_FILE_ATTRIBUTES&&!(helperAttributes&FILE_ATTRIBUTE_DIRECTORY);
 static int port=14764;
 static bool punch=helperPresent;
 static char advertise[64]="";
 bool busy=online_task.valid()||online_code_task.valid();
 if(online_task.valid()&&online_task.wait_for(std::chrono::seconds(0))==std::future_status::ready){auto r=online_task.get();std::lock_guard<std::mutex> lock(online_mutex);online_progress=r;busy=online_code_task.valid();}
 auto begin=[&](unsigned role){
  if(localBusy)return;
  online::ProbeOptions options;options.role=role;options.port=unsigned(port);options.punch=punch;
  options.keepChat=true;
  options.punchPath=helperPath;
  if(!online::parse_link_code(online_link,options.peer,options.token)){std::lock_guard<std::mutex> lock(online_mutex);online_progress.message="Paste a valid BALDR1 link code.";return;}
  if(role==0){sockaddr_in address={};online::parse_address(options.peer,address);options.port=ntohs(address.sin_port);}
  options.playerName=online::trim_name(online_name);
  if(!online::valid_player_name(options.playerName)){
   std::lock_guard<std::mutex> lock(online_mutex);online_progress.message="Enter your player name before connecting.";return;
  }
  save_online_name();
  online_chat=std::make_shared<online::ChatMailbox>(role,options.playerName);auto chat=online_chat;
  online_equipment_digest=online_catalog_digest();auto catalog=std::make_shared<const EquipmentCatalog>(equipment_catalog);
  chat->selection_validator([catalog,digest=online_equipment_digest](const online::PlayerSelection& choice){
   if(!choice.resolved||choice.catalog!=digest)return true;
   auto found=catalog->find(choice.mecha);
   return found!=catalog->end()&&equipment_valid(found->second,choice.equipment);
  });
  chat->choose(online_player_selection(role?p2:p1));
  if(role==0){
   online::SharedSelection shared;shared.stage=map;shared.target=target;shared.music=song;
   HCRYPTPROV provider=0;if(CryptAcquireContextW(&provider,nullptr,nullptr,PROV_RSA_AES,CRYPT_VERIFYCONTEXT)){
    CryptGenRandom(provider,sizeof(shared.seed),(BYTE*)&shared.seed);CryptReleaseContext(provider,0);
   }chat->shared_settings(shared);
  }
  online_cancel=false;online_task=std::async(std::launch::async,[options,chat]{return online::run_probe(options,online_cancel,[](const online::ProbeProgress& p){std::lock_guard<std::mutex> lock(online_mutex);online_progress=p;},chat);});
 };
 if(online_code_task.valid()&&online_code_task.wait_for(std::chrono::seconds(0))==std::future_status::ready){
  auto code=online_code_task.get();busy=online_task.valid();
  if(code.empty()){std::lock_guard<std::mutex> lock(online_mutex);online_progress.message="Could not discover an Internet IPv4 address. Use an address override under Advanced.";}
  else {strcpy_s(online_link,code.c_str());if(!online_cancel)begin(0);}
 }
 busy=online_task.valid()||online_code_task.valid();
 ImGui::BeginDisabled(busy||localBusy);
 ImGui::TextUnformatted("PLAYER NAME");ImGui::SetNextItemWidth(280*scale);
 ImGui::InputText("##player-name",online_name,sizeof(online_name));
 if(ImGui::IsItemDeactivatedAfterEdit())save_online_name();
 if(!online_name_notice.empty())ImGui::TextWrapped("%s",online_name_notice.c_str());
 ImGui::TextUnformatted("LINK CODE");ImGui::SetNextItemWidth(560*scale);ImGui::InputText("##link",online_link,sizeof(online_link));
 if(ImGui::Button("Create link code / Host")){
  if(!punch&&!*advertise){
   std::lock_guard<std::mutex> lock(online_mutex);
   online_progress.message="Enter the host IPv4 address under Advanced for a direct connection.";
  }else if(port>0&&port<=65535){
   online::Token token={};HCRYPTPROV provider=0;
   if(CryptAcquireContextW(&provider,nullptr,nullptr,PROV_RSA_AES,CRYPT_VERIFYCONTEXT)){
    bool random=CryptGenRandom(provider,DWORD(token.size()),token.data())!=FALSE;CryptReleaseContext(provider,0);
    if(random){bool discover=punch&&!*advertise;std::string ip=advertise;unsigned localPort=unsigned(port);online_cancel=false;
     online_code_task=std::async(std::launch::async,[discover,ip,token,localPort]{auto host=discover?online::public_ipv4():ip;return online::make_link_code(host+":"+std::to_string(localPort),token);});
    }
   }
  }
 }
 ImGui::SameLine();if(ImGui::Button("Join with link code"))begin(1);
 ImGui::EndDisabled();
 ImGui::SameLine();if(ImGui::Button("Copy code"))ImGui::SetClipboardText(online_link);
 ImGui::SameLine();if(ImGui::Button("Disconnect"))online_cancel=true;
 ImGui::BeginDisabled(busy);
 bool punchActive=online::punch_active.load();
 if(punchActive)punch=true;
 ImGui::BeginDisabled(punchActive||!helperPresent);
 ImGui::Checkbox(punchActive?"AutoPunch active":"Use AutoPunch (Internet)",&punch);
 ImGui::EndDisabled();
 if(!helperPresent)ImGui::TextWrapped("To enable AutoPunch, place BaldrAutoPunch.dll beside this launcher and reopen it.");
 if(ImGui::CollapsingHeader("Advanced")){
  ImGui::SetNextItemWidth(180*scale);ImGui::InputInt("Local UDP port",&port);
  ImGui::SetNextItemWidth(210*scale);ImGui::InputText("Advertise IPv4 (blank = Internet auto)",advertise,sizeof(advertise));
  ImGui::TextWrapped("For two launchers on one PC, use a different local port when joining. Use your LAN address for LAN-only codes.");
 }
 ImGui::EndDisabled();
 online::ProbeProgress progress;{std::lock_guard<std::mutex> lock(online_mutex);progress=online_progress;}
 ImGui::PushTextWrapPos(620*scale);ImGui::TextUnformatted(online_code_task.valid()?"Creating your link code...":progress.message.c_str());
 if(online_task.valid())ImGui::Text("Frame %u | %.0f ms | %u rollbacks",progress.frame,progress.ping,progress.rollbacks);
 if(online_task.valid())ImGui::Text("You are P%u. The host chooses the stage, set, and music.",online_chat->snapshot().player+1);
 if(equipment_catalog.empty())ImGui::TextWrapped("To edit equipment, switch to local setup and load the equipment catalog before connecting.");
 ImGui::TextWrapped("Connection test only: native online combat is still in development. You can connect and chat without installing game files. Share the link code with the other player.");ImGui::PopTextWrapPos();
}
static void online_chat_panel(float scale,float left,float width,const std::shared_ptr<online::ChatMailbox>& previousRoom,
                             const std::array<uint32_t,2>& previousVersions,const std::shared_ptr<online::ChatMailbox>& displayedRoom,
                             const std::array<uint32_t,2>& displayedVersions){
 ImGui::SetNextWindowPos(ImVec2(left,0));ImGui::SetNextWindowSize(ImVec2(width,ImGui::GetIO().DisplaySize.y));
 ImGui::Begin("Player chat",nullptr,ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoCollapse|ImGuiWindowFlags_NoSavedSettings);
 auto snapshot=online_chat->snapshot();static char text[online::chat_max_bytes+1]={};
 static std::weak_ptr<online::ChatMailbox> room;static uint64_t seen=0;static std::string notice;static bool focus=false;
 if(room.lock()!=online_chat){room=online_chat;seen=0;text[0]=0;notice.clear();focus=false;}
 if(snapshot.connected)ImGui::TextWrapped("Connected to %s (P%u)",snapshot.peerName.c_str(),2-snapshot.player);
 else ImGui::TextUnformatted("Not connected");
 bool setupDisplayed=displayedRoom==online_chat&&displayedRoom==previousRoom
     &&displayedVersions==previousVersions&&displayedVersions==snapshot.selection.versions;
 bool ready=snapshot.ready.localReady;
 ImGui::BeginDisabled(!setupDisplayed||!snapshot.connected||!snapshot.selection.synchronized||snapshot.ready.pending||snapshot.ready.starting||snapshot.ready.started);
 if(ImGui::Checkbox("Ready (you)",&ready))online_chat->set_ready(ready,displayedVersions);
 ImGui::EndDisabled();
 bool peerReady=snapshot.ready.peerReady;ImGui::BeginDisabled();ImGui::Checkbox("Peer ready",&peerReady);ImGui::EndDisabled();
 if(snapshot.ready.started)ImGui::TextWrapped("Netplay test started.");
 else if(snapshot.ready.starting)ImGui::TextWrapped("Both ready. Confirming start...");
 else if(snapshot.connected&&!snapshot.selection.synchronized)ImGui::TextWrapped("Synchronizing mechas and match settings...");
 else if(snapshot.ready.pending)ImGui::TextWrapped("Sending ready status...");
 else ImGui::TextWrapped("Both players must check Ready to start the netplay test.");
 bool changed=snapshot.revision!=seen;seen=snapshot.revision;
 ImGui::BeginChild("##chat-history",ImVec2(0,ImGui::GetContentRegionAvail().y-100*scale),ImGuiChildFlags_Borders);
 bool nearBottom=ImGui::GetScrollY()>=ImGui::GetScrollMaxY()-10*scale;
 if(snapshot.lines.empty())ImGui::TextWrapped("Connect with a link code to chat with the other player.");
 for(auto& line:snapshot.lines){
  if(line.system){ImGui::PushTextWrapPos(0);ImGui::TextColored(ImVec4(.3f,.35f,.4f,1),"%s",line.text.c_str());ImGui::PopTextWrapPos();ImGui::Spacing();continue;}
  ImGui::PushID(int(line.id));ImGui::PushID(line.local?1:0);
  const char* delivery=line.delivery==online::ChatDelivery::Pending?" - sending...":line.delivery==online::ChatDelivery::Failed?" - not delivered":"";
  const std::string& name=line.local?snapshot.localName:snapshot.peerName;
  ImGui::PushTextWrapPos(0);ImGui::TextColored(line.local?ImVec4(.15f,.35f,.7f,1):ImVec4(.65f,.25f,.2f,1),"%s%s (P%u)%s",name.c_str(),line.local?" (you)":"",line.player+1,delivery);ImGui::PopTextWrapPos();
  ImGui::PushTextWrapPos(0);ImGui::TextUnformatted(line.text.c_str());ImGui::PopTextWrapPos();ImGui::Spacing();
  ImGui::PopID();ImGui::PopID();
 }
 if(changed&&nearBottom)ImGui::SetScrollHereY(1);ImGui::EndChild();
 ImGui::BeginDisabled(!snapshot.connected);
 ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x-65*scale);
 if(focus){ImGui::SetKeyboardFocusHere();focus=false;}
 bool send=ImGui::InputTextWithHint("##chat-input","Type a message...",text,sizeof(text),ImGuiInputTextFlags_EnterReturnsTrue);
 ImGui::SameLine();send=ImGui::Button("Send",ImVec2(58*scale,0))||send;
 if(send&&text[0]){
  if(online_chat->send_text(text)){text[0]=0;notice.clear();focus=true;}
  else notice="Message not queued. Check its length or wait for pending messages.";
 }
 ImGui::EndDisabled();ImGui::TextDisabled("Enter to send | %u/%u bytes",unsigned(strlen(text)),unsigned(online::chat_max_bytes));
 if(!notice.empty())ImGui::TextWrapped("%s",notice.c_str());
 ImGui::End();
}
