#include "online_selection.h"
#include "equipment_profiles.h"
#include <cassert>
#include <cstdio>

using namespace online;
static PlayerSelection choice(unsigned mecha,unsigned move=equipment_empty){
 PlayerSelection value;value.mecha=mecha;
 if(move!=equipment_empty){value.resolved=true;value.catalog[0]=1;value.equipment[0]=move;}
 return value;
}
static std::optional<ControlPacket> deliver(SelectionSync& receiver,const ControlPacket& packet){return receiver.receive(packet.kind,packet.bytes.data(),packet.bytes.size());}
static ControlPacket acknowledgement(uint32_t version){ControlPacket packet{Kind::SelectionAck,{}};put32(packet.bytes,version);return packet;}
static void synchronize(SelectionSync& host,SelectionSync& guest,uint64_t time){
 auto a=host.next_packet(time),b=guest.next_packet(time);
 if(a){auto response=deliver(guest,*a);assert(response);deliver(host,*response);}
 if(b){auto response=deliver(host,*b);assert(response);deliver(guest,*response);}
 assert(host.snapshot().synchronized&&guest.snapshot().synchronized&&host.context()==guest.context());
}
int main(){
 PlayerSelection plain;assert(plain.valid()&&plain.bytes().size()==96);
 auto bad=plain;bad.mecha=10;assert(!bad.valid());bad.mecha=103;assert(!bad.valid());
 bad=plain;bad.equipment[0]=3;assert(!bad.valid());bad=plain;bad.catalog[0]=1;assert(!bad.valid());
 auto resolved=choice(2,499);assert(resolved.valid());bad=resolved;bad.catalog={};assert(!bad.valid());
 bad=resolved;bad.equipment[0]=500;assert(!bad.valid());bad.equipment[0]=equipment_default;assert(!bad.valid());
 bad=resolved;bad.equipment[1]=499;assert(!bad.valid());
 resolved.equipment.fill(equipment_empty);assert(resolved.valid());
 SharedSelection shared;assert(shared.valid()&&shared.bytes().size()==16);
 auto invalidShared=shared;invalidShared.stage=9;assert(!invalidShared.valid());invalidShared.stage=221;assert(!invalidShared.valid());
 invalidShared=shared;invalidShared.target=1;assert(!invalidShared.valid());invalidShared=shared;invalidShared.music=92;assert(!invalidShared.valid());
 SelectionSync host(0),guest(1);assert(host.snapshot().player==0&&guest.snapshot().player==1);
 assert(host.snapshot().players[0].mecha==0&&guest.snapshot().players[1].mecha==1);
 auto hostChoice=choice(3,20),guestChoice=choice(7,22);shared={5,3,2,12345};
 assert(host.choose(hostChoice)&&guest.choose(guestChoice)&&host.set_shared(shared));
 assert(!host.choose(hostChoice)&&!guest.set_shared(shared)&&!host.choose(bad)&&!host.set_shared(invalidShared));
 assert(!host.next_packet(0)&&!host.snapshot().pending&&!host.snapshot().synchronized);
 host.connected(true);guest.connected(true);
 assert(host.snapshot().pending&&!host.snapshot().peerKnown&&host.snapshot().versions[0]==1);
 assert(host.snapshot().players[0]==hostChoice&&host.snapshot().shared==shared&&guest.snapshot().players[1]==guestChoice);
 auto firstHost=host.next_packet(0),firstGuest=guest.next_packet(0);assert(firstHost&&firstGuest);
 assert(firstHost->kind==Kind::Selection&&firstHost->bytes.size()==116&&firstGuest->bytes.size()==100);
 assert(!host.next_packet(249));auto retry=host.next_packet(250);assert(retry&&retry->bytes==firstHost->bytes);
 auto response=deliver(guest,*retry);assert(response);auto peerResponse=deliver(host,*firstGuest);assert(peerResponse);
 deliver(host,*response);deliver(guest,*peerResponse);
 assert(host.snapshot().synchronized&&guest.snapshot().synchronized&&host.context()==guest.context()&&host.context().size()==216);
 assert(host.snapshot().players[1]==guestChoice&&guest.snapshot().players[0]==hostChoice&&guest.snapshot().shared==shared);
 auto revision=guest.revision();response=deliver(guest,*firstHost);assert(response&&guest.revision()==revision);
 auto conflict=*firstHost;conflict.bytes[4]=4;assert(!deliver(guest,conflict)&&guest.snapshot().players[0]==hostChoice);
 auto guestShared=*firstGuest;auto settings=shared.bytes();guestShared.bytes.insert(guestShared.bytes.end(),settings.begin(),settings.end());
 assert(!deliver(host,guestShared)&&host.snapshot().shared==shared); // Guest cannot write shared settings.
 auto truncatedHost=*firstHost;truncatedHost.bytes.resize(100);assert(!deliver(guest,truncatedHost));
 SelectionSync ackGuard(0),other(1);ackGuard.connected(true);other.connected(true);auto otherPacket=other.next_packet(0);deliver(ackGuard,*otherPacket);
 auto earlyAck=acknowledgement(1);deliver(ackGuard,earlyAck);assert(!ackGuard.snapshot().synchronized); // No ACK before actual send.
 auto guardPacket=ackGuard.next_packet(0);deliver(ackGuard,acknowledgement(2));assert(!ackGuard.snapshot().synchronized);
 deliver(ackGuard,earlyAck);assert(ackGuard.snapshot().synchronized);
 SelectionSync bounds(1);bounds.connected(true);
 for(size_t n=0;n<firstHost->bytes.size();n++)assert(!bounds.receive(Kind::Selection,firstHost->bytes.data(),n));
 auto malformed=*firstHost;malformed.bytes.push_back(0);assert(!deliver(bounds,malformed));
 malformed=*firstHost;malformed.bytes[0]=0;assert(!deliver(bounds,malformed));
 malformed=*firstHost;malformed.bytes[8]=2;assert(!deliver(bounds,malformed)); // Noncanonical bool.
 malformed=*firstHost;malformed.bytes[4]=10;assert(!deliver(bounds,malformed));
 assert(!bounds.receive(Kind::Selection,nullptr,116)&&!bounds.receive(Kind::Chat,firstHost->bytes.data(),116));
 assert(!bounds.receive(Kind::SelectionAck,firstHost->bytes.data(),3)&&!bounds.snapshot().peerKnown);
 // A new choice supersedes an unacknowledged one immediately. Reordering may
 // skip revisions, but never rolls a selection back or acknowledges conflicts.
 assert(host.choose(choice(8,30)));auto old=host.next_packet(300);auto oldContext=host.context();
 assert(host.choose(choice(12,31)));auto latest=host.next_packet(301);assert(latest&&get32(latest->bytes.data())==3);
 auto latestAck=deliver(guest,*latest);assert(latestAck&&guest.snapshot().players[0].mecha==12);
 deliver(host,acknowledgement(2));assert(!host.snapshot().synchronized);deliver(host,*latestAck);assert(host.snapshot().synchronized);
 assert(!deliver(guest,*old)&&guest.snapshot().players[0].mecha==12);
 assert(host.choose(choice(8,30)));assert(host.context()!=oldContext);synchronize(host,guest,302);
 // Both owners can edit at once; shared settings remain host-owned and every
 // byte and owner version contributes to the final canonical agreement.
 auto before=host.context();shared.stage=6;shared.seed=98765;assert(host.set_shared(shared)&&guest.choose(choice(15,45)));
 assert(!host.snapshot().synchronized&&!guest.snapshot().synchronized);synchronize(host,guest,303);assert(host.context()!=before);
 SelectionSync sameVersionDifferentValue(0);sameVersionDifferentValue.choose(choice(6,20));sameVersionDifferentValue.connected(true);
 assert(sameVersionDifferentValue.context()!=ackGuard.context());
 // Slot types and mecha membership need catalog validation beyond wire shape.
 EquipmentCatalog catalog;EquipmentMecha mecha;mecha.defaults.fill(equipment_empty);mecha.moves={{30,0,"Normal",""},{31,1,"FC",""}};catalog[2]=mecha;
 SelectionSync validated(1),sender(0);validated.validator([catalog](const PlayerSelection& selection){
  if(!selection.resolved)return true;auto found=catalog.find(selection.mecha);
  return found!=catalog.end()&&equipment_valid(found->second,selection.equipment);
 });
 validated.connected(true);sender.choose(choice(2,31));sender.connected(true);auto wrongType=sender.next_packet(0);
 assert(!deliver(validated,*wrongType)&&!validated.snapshot().peerKnown);
 assert(sender.choose(choice(2,30)));auto rightType=sender.next_packet(1);assert(deliver(validated,*rightType));
 assert(sender.choose(choice(2,32)));auto unknownMove=sender.next_packet(2);assert(!deliver(validated,*unknownMove));
 // Committed lobbies can still ACK exact retransmissions, but cannot accept
 // newer choices or let either side edit the frozen values.
 auto frozenHost=host.snapshot(),frozenGuest=guest.snapshot();host.freeze();guest.freeze();
 assert(host.snapshot().locked&&guest.snapshot().locked&&!host.choose(choice(16))&&!guest.choose(choice(17))&&!host.set_shared(SharedSelection{}));
 auto current=*latest;current.bytes.clear();put32(current.bytes,frozenHost.versions[0]);
 auto playerBytes=frozenHost.players[0].bytes();current.bytes.insert(current.bytes.end(),playerBytes.begin(),playerBytes.end());settings=frozenHost.shared.bytes();current.bytes.insert(current.bytes.end(),settings.begin(),settings.end());
 revision=guest.revision();assert(deliver(guest,current)&&guest.revision()==revision);
 current.bytes[0]++;assert(!deliver(guest,current)&&guest.snapshot().players==frozenGuest.players);
 host.connected(false);guest.connected(false);assert(!host.snapshot().connected&&!host.snapshot().locked&&!host.snapshot().pending&&!host.snapshot().peerKnown&&!host.next_packet(1000));
 assert(host.snapshot().players[0]==frozenHost.players[0]&&host.snapshot().shared==frozenHost.shared&&guest.snapshot().players[1]==frozenGuest.players[1]);
 assert(!deliver(guest,*firstHost));host.connected(true);guest.connected(true);
 assert(!host.snapshot().peerKnown&&!guest.snapshot().peerKnown&&host.snapshot().versions[0]==1&&host.snapshot().versions[1]==0);
 assert(!host.snapshot().synchronized&&!guest.snapshot().synchronized&&guest.snapshot().shared==SharedSelection{});
 synchronize(host,guest,1001);
 puts("PASS: selection bounds/ownership, independent choices, latest-snapshot retries/ACKs, stale/conflicting versions, exact context, catalog validation and freeze/reconnect.");
}
