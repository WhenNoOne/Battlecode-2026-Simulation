#include "queen.hpp"
#include <algorithm>
namespace flock {
namespace {
int delta(int a,int b,int extent) {int d=a-b;if(d>extent/2)d-=extent;if(d<-extent/2)d+=extent;return d;}
}
int home_violation(Navigation const& n,State const& s) {
    if(!n.memory.spawn) return 0;
    int dx=delta(s.body.front().x,n.memory.spawn->x,unswbc::game->width);
    int dy=delta(s.body.front().y,n.memory.spawn->y,unswbc::game->height);
    return std::max(0,std::max(std::abs(dx),std::abs(dy))-3);
}
int patrol_score(Navigation const& n,State const& s) {
    if(!n.memory.spawn) return 0;

    auto head=s.body.front();
    if(n.obstruction(s)>0 || n.exits(s)==0 || n.head_risk(s)>0) return -100000;

    int dx=delta(head.x,n.memory.spawn->x,unswbc::game->width);
    int dy=delta(head.y,n.memory.spawn->y,unswbc::game->height);
    int radius=std::max(std::abs(dx),std::abs(dy));

    int score=0;
    for(auto const& tile:n.ct.get_tiles()) {
        auto p=tile.get_dragon();
        if(!p || p->get_team()==n.ct.get_team() || !p->is_head()) continue;
        int dist=n.distance(head,tile.position);
        if(dist<=3) score -= (4-dist)*2500;
    }

    int index=n.index(head);
    int nearest_food= index>=0 ? n.food_distance[index] : 99;
    score += std::max(0,12-nearest_food)*35;
    score += int(s.eaten.size())*60;

    if(radius>6) score -= (radius-6)*300;
    if(radius<2) score -= (2-radius)*40;
    score -= home_violation(n,s)*400;

    // Prefer a short, safe loop around the spawn only when there is nothing better.
    // The queen should actively seek food and pearls while staying away from danger.
    if(index>=0 && n.food_distance[index] < 12) score += 80;
    return score;
}
}
