#include "endgame.hpp"
#include "queen.hpp"
#include <algorithm>
#include <tuple>

namespace flock {
namespace {
bool in_sight(P head,P tile) {
    int dx=std::abs(head.x-tile.x),dy=std::abs(head.y-tile.y);
    return std::min(dx,unswbc::game->width-dx)<=3 && std::min(dy,unswbc::game->height-dy)<=3;
}
unswbc::DragonPart const* allied_head(unswbc::Controller const& ct,int id) {
    for(auto const& t:ct.get_tiles()) if(auto p=t.get_dragon())
        if(p->is_head() && p->get_id()==id && p->get_team()==ct.get_team()) return p;
    return nullptr;
}
bool threatened(Navigation const& n,P a,P b) {
    for(auto const& t:n.ct.get_tiles()) if(auto p=t.get_dragon())
        if(p->is_head() && p->get_team()!=n.ct.get_team() &&
           (n.distance(t.position,a)<=6 || n.distance(t.position,b)<=6)) return true;
    return false;
}
std::optional<State> receiver_state(Navigation const& n,int id) {
    auto head=allied_head(n.ct,id);auto body=n.memory.visible_body(n.ct,id);
    if(!head || !body) return {};
    State s;s.body=*body;s.length=int(body->size());s.complete=true;
    s.heading=head->get_dir();s.allowance=(s.length+3)/4;
    for(auto const& t:n.ct.get_tiles()) if(t.get_dragon() && t.get_dragon()->get_id()!=id) s.fixed.push_back(t.position);
    return s;
}
int recipient(Navigation const& n,State const& after,D direction) {
    auto position=after.body.front();auto ray=direction;
    if(direction==after.heading.get_opposite()) {
        if(!after.complete || after.body.size()<2) return -1;
        position=after.body.back();bool found=false;
        for(auto d:D::get_direction_list()) {
            auto cross=n.memory.crossing(position,d);
            if(!cross.blocked && cross.destination==after.body[after.body.size()-2]) {ray=d.get_opposite();found=true;break;}
        }
        if(!found) return -1;
    }
    for(int i=0;i<unswbc::game->width+unswbc::game->height;++i) {
        auto cross=n.memory.crossing(position,ray);
        if(cross.blocked || !cross.destination) break;
        position=*cross.destination;
        if(contains(after.body,position)) return n.ct.get_id();
        auto t=n.ct.get_tile(position);if(!t) break;
        if(auto p=t->get_dragon()) if(p->get_id()!=n.ct.get_id()) return p->get_id();
    }
    return -1;
}
bool in_time(Navigation const& n) {
    return consolidating(n.memory) && n.memory.round<=donation_deadline && n.ct.get_unit_count()>population_reserve;
}
}
bool consolidating(Memory const& m) {return m.round>=consolidation_round;}
int body_signature(std::vector<P> const& body) {
    unsigned hash=unsigned(body.size());
    for(auto p:body) hash=(hash*131u+unsigned(p.x)*257u+unsigned(p.y))&32767u;
    return int(hash);
}
std::optional<std::uint64_t> grant_packet(int sender,int donor,int round,int signature) {
    if(sender<0 || sender>65535 || donor<2 || donor>65535 || sender==donor || round<0 || round>=500 || signature<0 || signature>32767) return {};
    return (std::uint64_t{0xD3}<<56)|(std::uint64_t(round)<<47)|(std::uint64_t(sender)<<31)|
        (std::uint64_t(donor)<<15)|std::uint64_t(signature);
}
std::optional<std::uint64_t> queen_packet(int sender,int round,QueenSighting const& q) {
    if(sender<0 || sender>65535 || round<0 || round>=500 || !queen(q.id) || q.seen<0 || q.seen>round ||
       round-q.seen>queen_sighting_lifetime || q.position.x<0 || q.position.x>255 || q.position.y<0 || q.position.y>255) return {};
    return (std::uint64_t{0xD2}<<56)|(std::uint64_t(round)<<47)|(std::uint64_t(sender)<<31)|
        (std::uint64_t(q.seen)<<17)|(std::uint64_t(q.id)<<16)|(std::uint64_t(q.position.y)<<8)|std::uint64_t(q.position.x);
}
void observe_endgame(unswbc::Controller const& ct,Memory& m) {
    m.grants.clear();
    for(auto raw:ct.get_sonar_messages()) {
        int kind=int(raw>>56),round=int((raw>>47)&511),sender=int((raw>>31)&65535);
        if((kind!=0xD2 && kind!=0xD3) || sender==ct.get_id() || round!=m.round-(sender>ct.get_id()?1:0) || !allied_head(ct,sender)) continue;
        if(kind==0xD3) {
            int donor=int((raw>>15)&65535);
            if(donor==ct.get_id()) m.grants.push_back({sender,donor,round,int(raw&32767)});
        } else {
            if((raw>>26)&31) continue;
            QueenSighting q{int((raw>>16)&1),int((raw>>17)&511),{int(raw&255),int((raw>>8)&255)}};
            if(!q.position.is_in_map() || q.seen>round || m.round-q.seen>queen_sighting_lifetime) continue;
            // An observed enemy queen cannot be relabelled as our queen.
            bool enemy=false;
            for(auto const& t:ct.get_tiles()) if(auto p=t.get_dragon())
                if(p->get_id()==q.id && p->get_team()!=ct.get_team()) enemy=true;
            if(!enemy && (!m.queen_sighting || q.seen>m.queen_sighting->seen)) m.queen_sighting=q;
        }
    }
    for(auto const& t:ct.get_tiles()) if(auto p=t.get_dragon())
        if(p->is_head() && queen(p->get_id()) && p->get_team()==ct.get_team()) m.queen_sighting=QueenSighting{p->get_id(),m.round,t.position};
    if(m.queen_sighting && m.round-m.queen_sighting->seen>queen_sighting_lifetime) m.queen_sighting.reset();
    m.rally.reset();
    if(consolidating(m) && !queen(ct.get_id()) && m.queen_sighting)
        m.rally=m.waypoint(ct.get_position(),m.queen_sighting->position);
}
Collector local_collector(Navigation const& n) {
    Collector best{n.ct.get_id(),n.ct.get_length(),n.ct.get_position()};
    if(queen(best.id)) return best;
    for(auto const& t:n.ct.get_tiles()) {
        auto p=t.get_dragon();if(!p || !p->is_head() || p->get_team()!=n.ct.get_team() || p->get_id()==n.ct.get_id()) continue;
        if(queen(p->get_id())) return {p->get_id(),n.memory.known_length(n.ct,p->get_id()).value_or(2),t.position};
        int visible=0;for(auto const& other:n.ct.get_tiles())
            if(other.get_dragon() && other.get_dragon()->get_id()==p->get_id()) ++visible;
        int length=n.memory.known_length(n.ct,p->get_id()).value_or(visible);
        if(std::pair(length,-p->get_id())>std::pair(best.length,-best.id)) best={p->get_id(),length,t.position};
    }
    return best;
}
int consolidation_score(Navigation const& n,State const& s) {
    if(!consolidating(n.memory) || queen(n.ct.get_id())) return 0;
    auto collector=local_collector(n);
    if(collector.id!=n.ct.get_id()) {
        int distance=n.distance(s.body.front(),collector.position);
        // Queue outside the collector's immediate escape corridor.
        return -std::min(12,std::abs(distance-3))*14;
    }
    if(n.memory.rally) {
        int distance=n.distance(s.body.front(),*n.memory.rally);
        if(distance==99) distance=wrapped_distance(s.body.front(),*n.memory.rally);
        return -std::min(12,distance)*18;
    }
    return 0;
}
std::optional<std::vector<std::vector<D>>> collection_plan(Navigation const& n,State receiver,std::vector<P> const& body,int receiver_id) {
    if(!receiver.complete || body.size()<2 || body.size()>6 || n.memory.round>donation_deadline) return {};
    std::vector<P> drops;
    for(auto p:body) std::erase(receiver.fixed,p);
    for(std::size_t i=0;i<body.size();i+=2) {
        if(!in_sight(receiver.body.front(),body[i])) return {};
        drops.push_back(body[i]);receiver.extra_food.push_back(body[i]);
    }
    receiver.steps=0;receiver.allowance=(receiver.length+3)/4;
    struct Node {State state;std::vector<std::vector<D>> turns;int rank;};
    std::vector<Node> queue{{receiver,{{}},0}};
    auto rank=[&](Node const& node) {
        int remaining=0,distance=99;
        for(auto p:drops) if(!contains(node.state.eaten,p)) {++remaining;distance=std::min(distance,n.distance(node.state.body.front(),p));}
        return remaining*20+(remaining?distance*3:0)+int(node.turns.size())*2+node.state.steps;
    };
    auto later=[](Node const& a,Node const& b){return a.rank>b.rank;};
    auto push=[&](Node node) {if(queue.size()>=256) return;node.rank=rank(node);queue.push_back(std::move(node));std::push_heap(queue.begin(),queue.end(),later);};
    for(int expanded=0;!queue.empty() && expanded<192;++expanded) {
        std::pop_heap(queue.begin(),queue.end(),later);auto node=std::move(queue.back());queue.pop_back();
        bool done=std::all_of(drops.begin(),drops.end(),[&](P p){return contains(node.state.eaten,p);});
        bool visible=std::all_of(drops.begin(),drops.end(),[&](P p){return contains(node.state.eaten,p) || in_sight(node.state.body.front(),p);});
        if(!node.turns.back().empty() && visible && n.exits(node.state)>0) {
            if(done && n.continuation(node.state,std::clamp(node.state.length+1,6,16))!=2) return node.turns;
            if(node.turns.size()<3 && n.memory.round+int(node.turns.size())+1<500) {
                auto next=node;next.state.steps=0;next.state.allowance=(next.state.length+3)/4;
                next.turns.push_back({});push(std::move(next));
            }
        }
        if(node.state.steps>=node.state.allowance) continue;
        for(auto d:D::get_direction_list()) {
            auto next=node;
            if(!n.move(next.state,d)) continue;
            if(queen(receiver_id) && queen(n.ct.get_id()) && home_violation(n,next.state)>0) continue;
            next.turns.back().push_back(d);push(std::move(next));
        }
    }
    return {};
}
std::optional<Action> choose_donation(Navigation const& n) {
    if(!in_time(n) || queen(n.ct.get_id()) || n.ct.get_length()>6 || !n.memory.body_complete || n.memory.collection) return {};
    auto collector=local_collector(n);
    if(collector.id==n.ct.get_id() || threatened(n,n.ct.get_position(),collector.position)) return {};
    for(auto const& grant:n.memory.grants) {
        if(grant.sender!=collector.id || grant.donor!=n.ct.get_id() ||
           grant.round!=n.memory.round-(grant.sender>n.ct.get_id()?1:0) ||
           grant.signature!=body_signature(n.memory.own_body)) continue;
        auto receiver=receiver_state(n,grant.sender);
        if(receiver) {
            if(!collection_plan(n,*receiver,n.memory.own_body,grant.sender)) continue;
        } else {
            // The receiver approved the route using its own complete body
            // history. An unseen tail must not prevent feeding a long scorer.
            // Keep every drop in its next observation, and never accept a
            // grant from a receiver whose head is no longer visible.
            auto head=allied_head(n.ct,grant.sender);if(!head) continue;
            bool visible=true;
            for(std::size_t i=0;i<n.memory.own_body.size();i+=2)
                visible=visible && in_sight(head->get_position(),n.memory.own_body[i]);
            if(!visible) continue;
        }
        auto backwards=n.ct.get_dir().get_opposite();auto cross=n.memory.crossing(n.ct.get_position(),backwards);
        if(!cross.blocked && cross.destination && contains(n.memory.own_body,*cross.destination)) {
            Action a{{backwards}};a.donation=true;return a;
        }
    }
    return {};
}
std::optional<Action> collect_donation(Navigation const& n) {
    if(!n.memory.collection) return {};
    auto const& plan=*n.memory.collection;
    if(plan.next_round!=n.memory.round || plan.turns.empty()) return {};
    for(auto const& t:n.ct.get_tiles()) if(t.get_dragon() && t.get_dragon()->get_id()==plan.donor) return {};
    for(auto p:plan.drops) {auto t=n.ct.get_tile(p);if(!t || !t->has_pearl()) return {};}
    State after;
    if(!n.evaluate(plan.turns.front(),&after) || n.head_risk(after)>0 || n.exits(after)==0 || n.obstruction(after)>0 ||
       (queen(n.ct.get_id()) && home_violation(n,after)>0)) return {};
    Action a{plan.turns.front()};a.collect=true;return a;
}
std::optional<Action> fragment_donor(Navigation const& n) {
    if(!in_time(n) || queen(n.ct.get_id()) || n.memory.round>=490 || n.ct.get_length()<=6 ||
       n.memory.round-n.memory.last_split_round<6 || n.ct.get_unit_count()>=n.ct.unit_limit-1 || n.memory.collection) return {};
    auto collector=local_collector(n);
    if(collector.id==n.ct.get_id() || n.distance(n.ct.get_position(),collector.position)>4 ||
       threatened(n,n.ct.get_position(),collector.position) || n.obstruction(n.initial()) || !n.ct.can_split(3) || !n.child_viable(3)) return {};
    auto parent=n.initial();parent.length-=3;
    parent.fixed.insert(parent.fixed.end(),parent.body.end()-3,parent.body.end());parent.body.resize(parent.length);
    if(n.exits(parent)==0) return {};
    return Action{{},3};
}
unsigned broadcast_endgame(Navigation const& n,State const& after,Memory& m) {
    unsigned reserved=0;auto dirs=D::get_direction_list();
    auto collector=local_collector(n);
    if(in_time(n) && collector.id==n.ct.get_id() && !m.collection && m.round>=m.donation_cooldown &&
       after.complete && !threatened(n,after.body.front(),after.body.front()) && !n.obstruction(after) &&
       (!queen(n.ct.get_id()) || home_violation(n,after)==0)) {
        std::vector<int> donors;
        for(auto const& t:n.ct.get_tiles()) if(auto p=t.get_dragon())
            if(p->is_head() && !queen(p->get_id()) && p->get_id()!=n.ct.get_id() && p->get_team()==n.ct.get_team()) donors.push_back(p->get_id());
        std::sort(donors.begin(),donors.end());int attempts=0;
        for(int id:donors) {
            if(m.round+(id<n.ct.get_id())>donation_deadline) continue;
            auto body=m.visible_body(n.ct,id);
            if(!body || body->size()>6 || (!queen(n.ct.get_id()) && std::pair(int(body->size()),-id)>=std::pair(after.length,-n.ct.get_id())) ||
               threatened(n,after.body.front(),body->front())) continue;
            int ray=-1;for(int i=0;i<4;++i) if(recipient(n,after,dirs[i])==id) {ray=i;break;}
            if(ray<0) continue;
            if(attempts++>=2) break;
            auto plan=collection_plan(n,after,*body,n.ct.get_id());if(!plan) continue;
            auto packet=grant_packet(n.ct.get_id(),id,m.round,body_signature(*body));if(!packet) continue;
            unswbc::ct->send_sonar(dirs[ray],*packet);reserved|=1u<<ray;
            std::vector<P> drops;for(std::size_t i=0;i<body->size();i+=2) drops.push_back((*body)[i]);
            m.collection=Collection{id,m.round,m.round+1,std::move(drops),std::move(*plan)};
            m.donation_cooldown=m.round+6;break;
        }
    }
    if(queen(n.ct.get_id())) m.queen_sighting=QueenSighting{n.ct.get_id(),m.round,after.body.front()};
    if(m.queen_sighting) if(auto packet=queen_packet(n.ct.get_id(),m.round,*m.queen_sighting)) {
        // Two rays carry sightings; leave at least one ray for movement intent.
        int sent=0,start=(m.round+n.ct.get_id())%4;
        for(int k=0;k<4 && sent<2;++k) {int i=(start+k)%4;if(reserved&(1u<<i)) continue;
            unswbc::ct->send_sonar(dirs[i],*packet);reserved|=1u<<i;++sent;}
    }
    return reserved;
}
void remember_endgame(Navigation const& n,Action const& a,Memory& m) {
    if(!m.collection || m.collection->issued==m.round) return;
    if(!a.collect) {m.collection.reset();return;}
    State after;
    if(!n.evaluate(a.moves,&after)) {m.collection.reset();return;}
    auto& plan=*m.collection;
    std::erase_if(plan.drops,[&](P p){return contains(after.eaten,p);});
    plan.turns.erase(plan.turns.begin());plan.next_round=m.round+1;
    if(plan.turns.empty() || plan.drops.empty()) m.collection.reset();
}
}
