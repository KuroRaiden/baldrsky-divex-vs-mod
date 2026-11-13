#include "online_chat.h"
#include <cassert>
#include <cstdio>

using namespace online;
static ControlPacket change(uint32_t version,bool value){ControlPacket p{Kind::Ready,{}};put32(p.bytes,version);put32(p.bytes,value?1:0);return p;}
static std::optional<ControlPacket> deliver(ReadyCheck& to,const ControlPacket& p){return to.receive(p.kind,p.bytes.data(),p.bytes.size());}
static std::optional<ControlPacket> deliver(ChatMailbox& to,const ControlPacket& p){return to.receive_lobby(p.kind,p.bytes.data(),p.bytes.size());}
static unsigned notices(const ChatMailbox& mailbox,const std::string& text){
 unsigned count=0;for(auto& line:mailbox.snapshot().lines)if(line.system&&line.text==text)count++;return count;
}
static void exchange(ChatMailbox& from,ChatMailbox& to,uint64_t now){
 auto packet=from.next_lobby_packet(now);if(!packet)return;auto reply=deliver(to,*packet);if(reply)deliver(from,*reply);
}
static void synchronize(ChatMailbox& a,ChatMailbox& b,uint64_t& now){
 for(unsigned i=0;i<64&&(!a.snapshot().selection.synchronized||!b.snapshot().selection.synchronized);i++){
  exchange(a,b,now);exchange(b,a,now);now+=250;
 }
 assert(a.snapshot().selection.synchronized&&b.snapshot().selection.synchronized);
}
static void cleared(const ChatMailbox& a,const ChatMailbox& b){
 for(auto* mailbox:{&a,&b}){auto s=mailbox->snapshot();assert(s.connected&&!s.ready.localReady&&!s.ready.peerReady&&!s.ready.starting&&!s.ready.started);}
}
static bool mark_ready(ChatMailbox& mailbox){
 return mailbox.set_ready(true,mailbox.snapshot().selection.versions);
}
struct ReadyPackets {ControlPacket host,guest;};
// Deliver both ready revisions and their ACKs without asking the host for
// another packet: its next packet would be the automatic Start proposal.
static ReadyPackets arm(ChatMailbox& a,ChatMailbox& b,uint64_t& now){
 assert(a.snapshot().selection.synchronized&&b.snapshot().selection.synchronized);
 assert(mark_ready(a));auto host=a.next_lobby_packet(now++);assert(host&&host->kind==Kind::Ready);
 auto reply=deliver(b,*host);assert(reply);deliver(a,*reply);
 assert(mark_ready(b));auto guest=b.next_lobby_packet(now++);assert(guest&&guest->kind==Kind::Ready);
 reply=deliver(a,*guest);assert(reply);deliver(b,*reply);
 for(auto* mailbox:{&a,&b}){auto s=mailbox->snapshot();assert(s.ready.localReady&&s.ready.peerReady&&!s.ready.pending&&!s.ready.started);}
 return {*host,*guest};
}
static void selection_regressions(){
 ChatMailbox a(0,"Kou"),b(1,"Masa");a.peer_name("Masa");b.peer_name("Kou");a.connected(true);b.connected(true);uint64_t now=0;
 assert(!mark_ready(a)&&!mark_ready(b));synchronize(a,b,now);cleared(a,b);
 auto oldReady=arm(a,b,now);
 auto hostVersion=a.snapshot().selection.versions[0];auto player=a.snapshot().selection.players[0];player.mecha=2;
 assert(a.choose(player));synchronize(a,b,now);cleared(a,b);
 assert(a.snapshot().selection.versions[0]>hostVersion&&a.snapshot().selection.players[0].mecha==2&&b.snapshot().selection.players[0].mecha==2);
 assert(!deliver(b,oldReady.host)&&!deliver(a,oldReady.guest));cleared(a,b);
 // Choosing the identical value is a no-op and must not clear a valid check.
 auto previouslyShownVersions=a.snapshot().selection.versions;
 assert(mark_ready(a));auto ready=a.next_lobby_packet(now++);assert(ready&&ready->kind==Kind::Ready);auto ack=deliver(b,*ready);assert(ack);deliver(a,*ack);
 assert(a.choose(a.snapshot().selection.players[0]));assert(a.snapshot().ready.localReady&&b.snapshot().ready.peerReady);
 player=b.snapshot().selection.players[1];player.mecha=3;auto guestVersion=b.snapshot().selection.versions[1];assert(b.choose(player));
 synchronize(a,b,now);cleared(a,b);assert(a.snapshot().selection.players[1].mecha==3&&a.snapshot().selection.versions[1]>guestVersion);
 // Ready must approve the versions shown when the player clicks. The next
 // arm call uses the current versions and checks that both peers accept them.
 assert(!a.set_ready(true,previouslyShownVersions));cleared(a,b);
 arm(a,b,now);player=b.snapshot().selection.players[1];player.resolved=true;player.equipment.fill(equipment_empty);player.equipment[0]=7;player.catalog.fill(0);player.catalog[0]=1;
 assert(b.choose(player));synchronize(a,b,now);cleared(a,b);
 assert(a.snapshot().selection.players[1].resolved&&a.snapshot().selection.players[1].equipment[0]==7&&a.snapshot().selection.players[1].catalog[0]==1);
 arm(a,b,now);auto shared=a.snapshot().selection.shared;shared.stage=2;shared.target=3;shared.music=4;shared.seed=0x12345678;
 assert(!b.shared_settings(shared)&&a.shared_settings(shared));synchronize(a,b,now);cleared(a,b);
 auto agreed=b.snapshot().selection.shared;assert(agreed.stage==2&&agreed.target==3&&agreed.music==4&&agreed.seed==0x12345678);
 // The guest changes before it sees Start. Its newer selection cancels the
 // in-flight host proposal; old Ready/Start cannot revive that setup.
 oldReady=arm(a,b,now);auto delayedStart=a.next_lobby_packet(now++);assert(delayedStart&&delayedStart->kind==Kind::Start&&a.snapshot().ready.starting);
 player=b.snapshot().selection.players[1];player.equipment[0]=8;assert(b.choose(player));assert(!deliver(b,*delayedStart));
 synchronize(a,b,now);cleared(a,b);assert(!deliver(a,oldReady.guest)&&!deliver(b,oldReady.host));
 arm(a,b,now);assert(!deliver(b,*delayedStart));assert(!b.snapshot().ready.started);
 auto freshStart=a.next_lobby_packet(now++);assert(freshStart&&freshStart->kind==Kind::Start);auto lostAck=deliver(b,*freshStart);assert(lostAck&&lostAck->kind==Kind::StartAck);
 // Even though StartAck was lost, both local UIs must freeze their choices.
 // A host still awaiting that ACK must not change a game the guest started.
 assert(a.snapshot().ready.starting&&b.snapshot().ready.started);
 auto frozenHostVersion=a.snapshot().selection.versions;auto frozenGuestVersion=b.snapshot().selection.versions;
 auto frozenHost=a.snapshot().selection.players[0];frozenHost.mecha=4;auto frozenGuest=b.snapshot().selection.players[1];frozenGuest.mecha=5;
 auto frozenShared=a.snapshot().selection.shared;frozenShared.stage=3;
 assert(!a.choose(frozenHost)&&!b.choose(frozenGuest)&&!a.shared_settings(frozenShared)&&!b.shared_settings(frozenShared));
 assert(a.snapshot().selection.versions==frozenHostVersion&&b.snapshot().selection.versions==frozenGuestVersion);
 assert(a.snapshot().selection.players[0].mecha==2&&b.snapshot().selection.players[1].mecha==3&&b.snapshot().selection.shared.stage==2);
 assert(!deliver(b,*delayedStart)&&!deliver(a,ControlPacket{Kind::StartAck,delayedStart->bytes}));assert(!a.snapshot().ready.started);
 now+=250;auto retry=a.next_lobby_packet(now);assert(retry&&retry->kind==Kind::Start&&retry->bytes==freshStart->bytes);auto startAck=deliver(b,*retry);assert(startAck);deliver(a,*startAck);
 assert(a.snapshot().ready.started&&b.snapshot().ready.started);
 assert(a.snapshot().selection.locked&&b.snapshot().selection.locked);
 assert(!a.choose(frozenHost)&&!b.choose(frozenGuest)&&!a.shared_settings(frozenShared));
 a.connected(false);b.connected(false);a.connected(true);b.connected(true);
 assert(!a.snapshot().ready.started&&!b.snapshot().ready.started&&!a.snapshot().ready.localReady&&!b.snapshot().ready.localReady);
}
int main(){
 ReadyCheck host(0),guest(1);assert(!host.set_ready(true)&&!host.next_packet(0));host.connected(true);guest.connected(true);
 assert(!host.snapshot().localReady&&!guest.snapshot().peerReady);
 assert(host.set_ready(true)&&!host.set_ready(false));auto first=host.next_packet(0);assert(first&&first->kind==Kind::Ready);
 assert(!host.next_packet(249));auto retry=host.next_packet(250);assert(retry&&retry->bytes==first->bytes);
 auto ack=deliver(guest,*retry);assert(ack&&guest.snapshot().peerReady);deliver(host,*ack);
 assert(!host.next_packet(500)&&!guest.next_packet(500)); // One checkbox never starts.
 assert(host.set_ready(false));auto unready=host.next_packet(501);ack=deliver(guest,*unready);deliver(host,*ack);
 assert(!guest.snapshot().peerReady&&!host.snapshot().pending);
 ack=deliver(guest,*first);assert(ack&&!guest.snapshot().peerReady); // Reordered old ready cannot restore it.
 auto malformed=change(3,true);malformed.bytes[4]=2;assert(!deliver(guest,malformed));
 auto gap=change(4,true);assert(!deliver(guest,gap));
 assert(host.set_ready(true));auto current=host.next_packet(502);ack=deliver(guest,*current);deliver(host,*ack);
 assert(guest.set_ready(true));auto guestReady=guest.next_packet(503);auto lostAck=deliver(host,*guestReady);
 assert(lostAck&&guest.snapshot().pending);auto start=host.next_packet(504);assert(start&&start->kind==Kind::Start);
 assert(host.snapshot().starting&&!host.snapshot().started&&!host.set_ready(false));
 // A guest may uncheck before a delayed host proposal arrives. Reject that
 // proposal; the host cancels it after receiving the newer ready revision.
 deliver(guest,*lostAck);assert(guest.set_ready(false));assert(!deliver(guest,*start));
 auto guestOff=guest.next_packet(505);ack=deliver(host,*guestOff);deliver(guest,*ack);
 assert(!host.snapshot().starting&&!host.next_packet(506));assert(!deliver(host,ControlPacket{Kind::StartAck,start->bytes}));
 assert(guest.set_ready(true));guestReady=guest.next_packet(507);lostAck=deliver(host,*guestReady);
 start=host.next_packet(508);assert(start&&start->kind==Kind::Start);
 // Start proves that the host received the latest ready change, even if its
 // separate ReadyAck was lost. Lose StartAck too, then recover through retry.
 auto startAck=deliver(guest,*start);assert(startAck&&guest.snapshot().started&&!guest.snapshot().pending);
 assert(!host.snapshot().started&&!guest.set_ready(false)&&!host.next_packet(757));
 retry=host.next_packet(758);assert(retry&&retry->bytes==start->bytes);startAck=deliver(guest,*retry);deliver(host,*startAck);
 assert(host.snapshot().started&&!host.next_packet(2000));
 host.connected(false);guest.connected(false);assert(!host.snapshot().localReady&&!guest.snapshot().started&&!deliver(guest,*start));
 host.connected(true);guest.connected(true);assert(!host.snapshot().localReady&&!host.snapshot().peerReady&&!host.next_packet(3000));
 // Only the host can propose a start, with exactly the two current revisions.
 ReadyCheck wrongRole(0);wrongRole.connected(true);assert(!deliver(wrongRole,*start));
 ReadyCheck bounded(1);bounded.connected(true);
 for(size_t size=0;size<8;size++)assert(!bounded.receive(Kind::Ready,first->bytes.data(),size));
 assert(!bounded.receive(Kind::Ready,nullptr,8));
 // Context is part of every ready/start control. Reusing the same context is
 // harmless; changing it clears readiness without disconnecting the lobby.
 ReadyCheck contextHost(0),contextGuest(1);contextHost.connected(true);contextGuest.connected(true);
 std::vector<uint8_t> context={1,2,3};contextHost.context(context);contextGuest.context(context);
 assert(contextHost.set_ready(true));auto previousContextReady=contextHost.next_packet(0);auto contextAck=deliver(contextGuest,*previousContextReady);assert(contextAck);deliver(contextHost,*contextAck);
 auto unchanged=contextHost.snapshot();contextHost.context(context);assert(contextHost.snapshot().localReady&&contextHost.snapshot().localVersion==unchanged.localVersion);
 assert(contextGuest.set_ready(true));auto contextGuestReady=contextGuest.next_packet(1);contextAck=deliver(contextHost,*contextGuestReady);deliver(contextGuest,*contextAck);
 auto previousContextStart=contextHost.next_packet(2);assert(previousContextStart&&previousContextStart->kind==Kind::Start);
 context={4,5,6};contextHost.context(context);contextGuest.context(context);
 assert(contextHost.snapshot().connected&&contextGuest.snapshot().connected&&!contextHost.snapshot().localReady&&!contextGuest.snapshot().peerReady);
 assert(!deliver(contextGuest,*previousContextReady)&&!deliver(contextGuest,*previousContextStart));
 ChatMailbox a(0,"Kou"),b(1,"Masa");a.peer_name("Masa");b.peer_name("Kou");a.connected(true);b.connected(true);uint64_t mailboxNow=0;synchronize(a,b,mailboxNow);
 assert(mark_ready(a));auto packet=a.next_lobby_packet(mailboxNow++);assert(packet&&packet->kind==Kind::Ready);auto response=b.receive_lobby(packet->kind,packet->bytes.data(),packet->bytes.size());
 assert(response);b.receive_lobby(packet->kind,packet->bytes.data(),packet->bytes.size());
 assert(notices(a,"Kou is ready.")==1&&notices(b,"Kou is ready.")==1);
 a.receive_lobby(response->kind,response->bytes.data(),response->bytes.size());
 assert(mark_ready(b));packet=b.next_lobby_packet(mailboxNow++);assert(packet&&packet->kind==Kind::Ready);response=a.receive_lobby(packet->kind,packet->bytes.data(),packet->bytes.size());
 packet=a.next_lobby_packet(mailboxNow++);assert(packet&&packet->kind==Kind::Start);response=b.receive_lobby(packet->kind,packet->bytes.data(),packet->bytes.size());
 b.receive_lobby(packet->kind,packet->bytes.data(),packet->bytes.size());a.receive_lobby(response->kind,response->bytes.data(),response->bytes.size());
 a.receive_lobby(response->kind,response->bytes.data(),response->bytes.size());
 for(auto mailbox:{&a,&b}){auto s=mailbox->snapshot();assert(s.ready.started);
  assert(notices(*mailbox,"Kou is ready.")==1&&notices(*mailbox,"Masa is ready.")==1);
  assert(notices(*mailbox,"Both players are ready. Starting the netplay test.")==1);
  // System notices and text have separate sequence spaces. A text ACK must
  // update its own line rather than the earlier notice with the same ID.
  assert(mailbox->send_text("after lobby"));auto text=mailbox->next_packet(1000);std::vector<uint8_t> textAck;put32(textAck,get32(text.data()));
  mailbox->acknowledge(textAck.data(),textAck.size());s=mailbox->snapshot();assert(!s.lines.back().system&&s.lines.back().delivery==ChatDelivery::Delivered);
  mailbox->connected(false);assert(!mailbox->snapshot().ready.localReady&&!mailbox->snapshot().ready.peerReady);
 }
 selection_regressions();
 puts("PASS: both-ready gate, selection-context invalidation, stale controls, lost start ACKs, frozen setup, disconnect reset and exactly-once chat notices.");
}
