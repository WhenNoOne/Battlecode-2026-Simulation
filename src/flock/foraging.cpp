#include "foraging.hpp"
#include <algorithm>
namespace flock {
void update_farm(Navigation const& n,Memory& m) {
    if(queen(n.ct.get_id())) return;
    int nearby=0;
    for(auto const& tile:n.ct.get_tiles()) if(auto p=tile.get_dragon())
        if(p->is_head() && p->get_id()!=n.ct.get_id() && p->get_team()==n.ct.get_team() && n.distance(tile.position,n.ct.get_position())<=3) ++nearby;
    if(m.farm && (m.round>=m.farm_until || m.round-m.last_gain>=12 || nearby>=4)) {
        m.previous_farm=m.farm;m.farm.reset();m.farm_cooldown=m.round+16;
    }
    if(m.farm) {if(m.last_gain==m.round) m.farm_until=m.round+48;return;}
    int best=-1;std::optional<P> anchor;
    for(int i=0;i<int(n.cells.size());++i) {
        auto center=n.cells[i];
        if(m.previous_farm && m.round<m.farm_cooldown && wrapped_distance(center,*m.previous_farm)<=4) continue;
        if(n.distance(n.ct.get_position(),center)>5) continue;
        // Count connected local spawn cells, not nearby cells behind kelp or
        // remote cells linked by a portal. Short timers distinguish productive
        // patches from maps where every tile respawns only very slowly.
        std::vector<P> q{center};int count=0,soon=0,value=0;
        for(std::size_t j=0;j<q.size();++j) {
            auto tile=n.ct.get_tile(q[j]);int time=tile->get_pearl_time();
            if(time>=0) {++count;soon+=time<=24 || tile->has_pearl();value+=1+std::max(0,24-time)/4;}
            for(auto d:D::get_direction_list()) {
                auto cross=m.crossing(q[j],d);
                if(cross.blocked || cross.portal || !cross.destination || !n.ct.get_tile(*cross.destination) ||
                   wrapped_distance(center,*cross.destination)>3 || contains(q,*cross.destination)) continue;
                q.push_back(*cross.destination);
            }
        }
        int score=value*3-n.distance(n.ct.get_position(),center);
        if(count>=5 && soon>=2 && score>best) {best=score;anchor=center;}
    }
    if(anchor) {m.farm=anchor;m.farm_until=m.round+48;}
}
int farm_score(Navigation const& n,State const& s) {
    if(!n.memory.farm || n.memory.round>=n.memory.farm_until) return 0;
    int d=n.distance(s.body.front(),*n.memory.farm);
    if(d==99) return -std::min(12,wrapped_distance(s.body.front(),*n.memory.farm))*2;
    // Patrol around sources; occupying a spawning cell suppresses its spawn.
    int score=-std::max(0,d-2)*7;
    auto tile=n.ct.get_tile(s.body.front());
    if(tile && !tile->has_pearl() && tile->get_pearl_time()>=0 && tile->get_pearl_time()<=1) score-=5;
    return score;
}
}
