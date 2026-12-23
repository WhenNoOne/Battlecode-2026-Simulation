#include "boids.hpp"
#include <algorithm>
namespace flock {
std::optional<Target> attack_target(Navigation const& n) {
    if(queen(n.ct.get_id()) || n.ct.get_unit_count()<=1 || n.ct.get_length()>8) return {};
    std::optional<Target> best;int best_value=-10000;
    for(auto const& tile:n.ct.get_tiles()) {
        auto enemy=tile.get_dragon();if(!enemy || !enemy->is_head() || enemy->get_team()==n.ct.get_team()) continue;
        int lower=0;for(auto const& t:n.ct.get_tiles()) if(t.get_dragon() && t.get_dragon()->get_id()==enemy->get_id()) ++lower;
        int length=n.memory.known_length(n.ct,enemy->get_id()).value_or(lower);
        if(length<=n.ct.get_length()) continue; // A lower bound is sufficient proof.
        int dist=n.distance(n.ct.get_position(),tile.position);if(dist>7) continue;
        int value=(queen(enemy->get_id())?1000:0)+(length-n.ct.get_length())*3-dist*2;
        if(value<=best_value) continue;
        Target target{enemy->get_id(),length,tile.position,tile.position};int leader=n.ct.get_id();
        for(auto const& t:n.ct.get_tiles()) if(auto p=t.get_dragon())
            if(p->is_head() && p->get_team()==n.ct.get_team() && !queen(p->get_id()) && n.distance(t.position,tile.position)<=5) leader=std::min(leader,p->get_id());
        if(n.ct.get_id()!=leader) {
            auto flank=(n.ct.get_id()%2)?enemy->get_dir().get_left():enemy->get_dir().get_right();
            auto cross=n.memory.crossing(tile.position,flank);
            auto dest=cross.destination?n.ct.get_tile(*cross.destination):nullptr;
            if(!cross.blocked && dest && !dest->get_dragon()) target.goal=dest->position;
        }
        best=target;best_value=value;
    }
    return best;
}
int flock_score(Navigation const& n,State const& s,std::optional<Target> const& target) {
    if(queen(n.ct.get_id())) return 0;
    auto head=s.body.front();int score=0,allies=0;
    for(auto const& tile:n.ct.get_tiles()) {
        auto p=tile.get_dragon();if(!p || p->get_team()!=n.ct.get_team() || p->get_id()==n.ct.get_id()) continue;
        int dist=n.distance(head,tile.position);
        if(queen(p->get_id())) {score-=std::max(0,4-dist)*(p->is_head()?18:8);continue;}
        if(!p->is_head() || dist>6) continue;
        ++allies;
        score-=dist<=1?50:dist==2?16:0; // Separation beats cohesion at close range.
        if(dist>=3 && dist<=5 && s.heading==p->get_dir()) score+=4;
        if(dist>=3 && allies<=3) score-=std::abs(dist-4)*2; // Bounded local cohesion.
    }
    if(target) {
        int d=n.distance(head,target->goal);
        score+=std::max(0,8-d)*4;
        for(auto direction:D::get_direction_list()) {
            auto cross=n.memory.crossing(target->head,direction);
            auto t=cross.destination?n.ct.get_tile(*cross.destination):nullptr;
            if(!cross.blocked && t && !t->get_dragon() && contains(s.body,t->position)) score+=10;
        }
    }
    return score;
}
std::optional<std::vector<D>> attack_moves(Navigation const& n,Target const& target) {
    struct Node {State state;std::vector<D> moves;};std::vector<Node> q{{n.initial(),{}}};
    int depth=std::min(6,(n.ct.get_length()+3)/4+std::min(1,n.ct.get_length()-2));
    for(std::size_t i=0;i<q.size() && i<96;++i) {
        auto node=q[i];if(int(node.moves.size())>=depth) continue;
        for(auto d:D::get_direction_list()) {
            auto next=node;if(!n.move(next.state,d,target.id)) continue;
            next.moves.push_back(d);
            if(next.state.body.front()==target.head) return next.moves;
            if(!n.obstruction(next.state) && q.size()<128) q.push_back(std::move(next));
        }
    }
    return {};
}
}
