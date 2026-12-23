#pragma once
#include "helper.hpp"

namespace flock {
using P=unswbc::Position;
using D=unswbc::Direction;
inline bool queen(int id) {return id==0 || id==1;}
int wrapped_distance(P,P);
struct Crossing {bool blocked=false,portal=false;std::optional<P> destination;};
struct Intent {int id,length;P destination;};
struct QueenSighting {int id,seen;P position;};
struct DonationGrant {int sender,donor,round,signature;};
struct Collection {
    int donor,issued,next_round;
    std::vector<P> drops;
    std::vector<std::vector<D>> turns;
};
class Memory {
public:
    void observe(unswbc::Controller const&,int);
    Crossing crossing(P,D) const;
    std::optional<std::vector<P>> visible_body(unswbc::Controller const&,int) const;
    std::optional<int> known_length(unswbc::Controller const&,int) const;
    int visits(P) const;
    bool portal_recently_attempted(int) const;
    void record_portal_attempt(int);
    void remember_body(std::vector<P>,bool);
    void remember_portal_step(unswbc::Controller const&,D);
    bool reconcile_portal_step(unswbc::Controller const&,int);
    void record_split(int,int);
    P waypoint(P from,P goal) const;
    int round=0,observed_length=0,last_gain=0,last_split_round=-1000;
    std::optional<P> spawn,farm,previous_farm;
    int farm_until=-1,farm_cooldown=-1;
    std::vector<P> own_body;
    bool body_complete=false;
    std::vector<Intent> intentions;
    std::optional<QueenSighting> queen_sighting;
    std::optional<P> rally;
    std::vector<DonationGrant> grants;
    std::optional<Collection> collection;
    int donation_cooldown=-1;
private:
    struct Portal {P anchor;D direction;};
    struct PendingPortal {int length,round;D direction;};
    std::optional<PendingPortal> pending_portal;
    std::unordered_map<P,std::array<unswbc::Edge,4>,unswbc::PositionHash> terrain;
    std::unordered_map<int,std::vector<Portal>> portals;
    std::unordered_map<P,int,unswbc::PositionHash> visit_counts;
    std::unordered_map<int,int> portal_attempt_rounds;
};
}
