#include "coordination.hpp"
#include "queen.hpp"
#include <algorithm>
namespace flock {
std::optional<std::uint64_t> intent_packet(int sender,int round,int length,P destination,D direction) {
    if(sender<0 || sender>65535 || round<0 || round>=500 || length<2 || length>255 ||
       destination.x<0 || destination.x>255 || destination.y<0 || destination.y>255) return {};
    auto dirs=D::get_direction_list();int d=int(std::find(dirs.begin(),dirs.end(),direction)-dirs.begin());
    return (std::uint64_t{0xD1}<<56) | (std::uint64_t(round)<<47) | (std::uint64_t(sender)<<31) |
        (std::uint64_t(destination.x)<<23) | (std::uint64_t(destination.y)<<15) | (std::uint64_t(length)<<7) | (std::uint64_t(d)<<5);
}
void receive_intentions(unswbc::Controller const& ct,Memory& m) {
    m.intentions.clear();
    for(auto raw:ct.get_sonar_messages()) {
        if(raw>>56!=0xD1 || (raw&31)) continue;
        int round=int((raw>>47)&511),sender=int((raw>>31)&65535),length=int((raw>>7)&255);
        if(sender==ct.get_id() || length<2 || round!=m.round-(sender>ct.get_id()?1:0)) continue;
        P dest{int((raw>>23)&255),int((raw>>15)&255)};if(!dest.is_in_map()) continue;
        D direction=D::get_direction_list()[(raw>>5)&3];
        for(auto const& t:ct.get_tiles()) {
            auto p=t.get_dragon();if(!p || !p->is_head() || p->get_id()!=sender || p->get_team()!=ct.get_team() || direction==p->get_dir().get_opposite()) continue;
            auto cross=m.crossing(t.position,direction);if(cross.blocked || cross.destination!=dest) continue;
            auto exact=m.known_length(ct,sender);int visible=0;
            for(auto const& other:ct.get_tiles()) if(other.get_dragon() && other.get_dragon()->get_id()==sender) ++visible;
            if((exact && *exact!=length) || length<visible) continue;
            if(std::none_of(m.intentions.begin(),m.intentions.end(),[&](auto const& i){return i.id==sender;})) m.intentions.push_back({sender,length,dest});
        }
    }
}
void broadcast_intention(Navigation const& n,State const& after,unsigned reserved) {
    std::optional<std::uint64_t> packet;int best=-100000;
    for(auto d:D::get_direction_list()) {
        auto next=after;if(!n.step(next,d)) continue;
        int score=queen(n.ct.get_id())?patrol_score(n,next):-n.memory.visits(next.body.front())*3;
        score-=n.obstruction(next)*30;
        if(score>best) {best=score;packet=intent_packet(n.ct.get_id(),n.memory.round,after.length,next.body.front(),d);}
    }
    if(packet) {auto dirs=D::get_direction_list();for(int i=0;i<4;++i)
        if(!(reserved&(1u<<i))) unswbc::ct->send_sonar(dirs[i],*packet);}
}
}
