#include "strategy.hpp"
#include "boids.hpp"
#include "foraging.hpp"
#include "queen.hpp"
#include "coordination.hpp"
#include "endgame.hpp"
#include <algorithm>
#include <tuple>
namespace flock {
namespace {
struct Candidate {State state;std::vector<D> moves;int trap=0,risk=0,block=0,home=0,score=0,paid=0,visits=0;};
auto key(Candidate const& c,bool royal=false) {return std::tuple(-c.block,-c.trap,-c.risk,-c.home,royal?0:-c.visits,c.score,-c.paid);}
std::optional<Candidate> movement(Navigation const& n,std::optional<Target> const& target) {
    bool royal=queen(n.ct.get_id());auto start=n.initial();
    std::vector<Candidate> wave{{start,{}}},candidates;
    int expanded=0,depth=std::min(8,start.allowance+1);
    for(int turn=1;turn<=depth && !wave.empty() && expanded<320;++turn) {
        std::vector<Candidate> next_wave;
        for(auto const& node:wave) for(auto d:std::array<D,3>{node.state.heading,node.state.heading.get_left(),node.state.heading.get_right()}) {
            if(++expanded>320) break;
            auto next=node;if(!n.move(next.state,d)) continue;
            next.moves.push_back(d);auto head=next.state.body.front();
            next.paid=std::max(0,turn-start.allowance);next.block=n.obstruction(next.state);
            next.trap=n.exits(next.state)==0?2:0;
            next.home=royal?home_violation(n,next.state):0;
            next.visits=n.memory.visits(head);
            if(royal) next.score=patrol_score(n,next.state)-turn-next.paid*30;
            else {
                int index=n.index(head),dist=index<0?99:n.food_distance[index];
                next.score=int(next.state.eaten.size())*65-std::min(12,dist)*5-next.paid*24-turn;
                next.score+=flock_score(n,next.state,target);
                next.score+=consolidating(n.memory)?consolidation_score(n,next.state):farm_score(n,next.state);
                next.score-=std::min(20,next.visits)*3;
            }
            // Worker-only exploration preference: avoid repeating the same local frontier.
            if(!royal) next.score += std::max(0,3-next.visits)*18;
            candidates.push_back(next);next_wave.push_back(std::move(next));
        }
        std::stable_sort(next_wave.begin(),next_wave.end(),[&](auto const& a,auto const& b){return key(a,royal)>key(b,royal);});
        if(next_wave.size()>12) next_wave.erase(next_wave.begin()+12,next_wave.end());
        wave=std::move(next_wave);
    }
    std::stable_sort(candidates.begin(),candidates.end(),[&](auto const& a,auto const& b){return key(a,royal)>key(b,royal);});
    std::array<std::array<int,4>,2> seen{};std::optional<Candidate> free,paid;
    auto all=D::get_direction_list();
    for(auto c:candidates) {
        int first=int(std::find(all.begin(),all.end(),c.moves.front())-all.begin());
        if(seen[c.paid>0][first]++>=2) continue;
        c.trap=std::max(c.trap,n.continuation(c.state,std::clamp(c.state.length+1,6,16))==2?2:0);
        if(royal || n.ct.get_length()>8 || consolidating(n.memory)) c.risk=n.head_risk(c.state);
        auto& best=c.paid?paid:free;if(!best || key(c,royal)>key(*best,royal)) best=std::move(c);
    }
    // Paid motion is an escape, never routine pearl harvesting or flocking.
    if(paid && (!free || paid->trap<free->trap || paid->risk<free->risk || paid->block<free->block))
        if(!free || key(*paid,royal)>key(*free,royal)) return paid;
    return free;
}
}
Action choose_action(Navigation const& n) {
    bool royal=queen(n.ct.get_id());auto initial=n.initial();
    if(auto collect=collect_donation(n)) return *collect;
    if(auto donation=choose_donation(n)) return *donation;
    if(auto fragment=fragment_donor(n)) return *fragment;
    auto target=consolidating(n.memory)?std::optional<Target>{}:attack_target(n);auto best=movement(n,target);
    std::optional<D> portal;
    for(auto d:D::get_direction_list()) if(n.unknown_portal(initial,d)) {portal=d;break;}
    if(!best && !portal && n.ct.can_split(2)) return {{},royal?2:n.ct.get_length()-2};
    if(!royal && best && best->block>0) return {best->moves};
    if(royal) {
        if(n.ct.get_unit_count()==1 && n.ct.can_split(2) && n.child_viable(2) && n.head_risk(initial)==0) return {{},2};
    } else {
        if(target && queen(target->id)) if(auto attack=attack_moves(n,*target)) return {*attack,0,target->id};
        int neighbours=0;
        for(auto const& t:n.ct.get_tiles()) if(auto p=t.get_dragon())
            if(p->is_head() && p->get_id()!=n.ct.get_id() && p->get_team()==n.ct.get_team() && n.distance(t.position,n.ct.get_position())<=3) ++neighbours;
        int retained=n.memory.farm?4:2;
        bool recovery=n.ct.get_unit_count()<=3 || (consolidating(n.memory) && n.ct.get_unit_count()<=population_reserve);
        if(recovery) retained=2;
        if((!consolidating(n.memory) || recovery) && n.ct.get_length()>=retained+2 && n.ct.can_split(2) &&
           (n.ct.get_unit_count()<=3 || (n.ct.get_unit_count()<n.ct.unit_limit-1 && neighbours<4)) &&
           !n.obstruction(initial) && n.child_viable(2)) {
            auto parent=initial;parent.length-=2;parent.body.resize(parent.length);
            parent.fixed.insert(parent.fixed.end(),initial.body.end()-2,initial.body.end());
            if(n.exits(parent)>0) return {{},2};
        }
        if(target) if(auto attack=attack_moves(n,*target)) return {*attack,0,target->id};
    }
    bool pearls=std::any_of(n.ct.get_tiles().begin(),n.ct.get_tiles().end(),[](auto const& t){return t.has_pearl();});
    if(portal && (!best || best->trap==2 || (!royal && !target && !n.memory.farm && !pearls &&
       !n.memory.portal_recently_attempted(n.ct.get_tile(n.ct.get_position())->get_edge(*portal).get_portal_id())))) return {{*portal},0,-1,true};
    if(best) return {best->moves};
    // No action can survive: avoid taking a friendly head with us.
    for(auto d:D::get_direction_list()) {
        auto cross=n.memory.crossing(n.ct.get_position(),d);auto t=cross.destination?n.ct.get_tile(*cross.destination):nullptr;
        if(cross.blocked || (t && t->get_dragon() && t->get_dragon()->get_id()==n.ct.get_id())) return {{d}};
    }
    return {{n.ct.get_dir()}};
}
void remember_action(Navigation const& n,Action const& a,Memory& m) {
    remember_endgame(n,a,m);
    if(a.split) {m.record_split(a.split,n.ct.get_length());return;}
    if(a.unknown) {
        auto tile=n.ct.get_tile(n.ct.get_position());m.record_portal_attempt(tile->get_edge(a.moves.front()).get_portal_id());
        m.remember_portal_step(n.ct,a.moves.front());return;
    }
    State after;
    if(a.attack<0 && !a.donation && n.evaluate(a.moves,&after)) m.remember_body(std::move(after.body),after.complete);
    else m.remember_body({},false);
}
void execute_turn(unswbc::Controller& ct,unswbc::Game const& game,Memory& m) {
    m.observe(ct,game.get_round_num());receive_intentions(ct,m);observe_endgame(ct,m);
    Navigation n(ct,m);update_farm(n,m);
    auto action=choose_action(n);
    if(action.split) ct.do_split(action.split);
    else {
        ct.make_moves(action.moves);
        State after;
        if(action.attack<0 && !action.donation && !action.unknown && n.evaluate(action.moves,&after))
            broadcast_intention(n,after,broadcast_endgame(n,after,m));
    }
    if(action.attack>=0) ct.output_log("SWARM_ATTACK ",action.attack);
    if(action.split) ct.output_log("BREED ",action.split);
    if(action.donation) ct.output_log("DONATE ",ct.get_unit_count());
    if(action.collect) ct.output_log("COLLECT");
    remember_action(n,action,m);
}
}
