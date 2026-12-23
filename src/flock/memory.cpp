#include "memory.hpp"
#include <algorithm>
#include <cstdlib>

// Portal/body reconciliation adapted from v7.2A; policy is independent.
namespace flock {
namespace {
int slot(unswbc::Direction d) {
    auto list = unswbc::Direction::get_direction_list();
    return static_cast<int>(std::find(list.begin(), list.end(), d) - list.begin());
}
}

int wrapped_distance(unswbc::Position a, unswbc::Position b) {
    int dx = std::abs(a.x - b.x), dy = std::abs(a.y - b.y);
    return std::min(dx, unswbc::game->width - dx) + std::min(dy, unswbc::game->height - dy);
}

void Memory::observe(unswbc::Controller const& ct, int current_round) {
    reconcile_portal_step(ct,current_round);
    round=current_round;
    if(!spawn) spawn=ct.get_position();
    if(ct.get_length()>observed_length) last_gain=round;
    observed_length=ct.get_length();
    ++visit_counts[ct.get_position()];
    for (auto const& tile : ct.get_tiles()) {
        terrain.insert_or_assign(tile.position, tile.edges);
        for (auto d : unswbc::Direction::get_direction_list()) {
            auto const& edge = tile.get_edge(d);
            if (!edge.is_portal()) continue;
            auto anchor = tile.position;
            auto facing = d;
            if (d == unswbc::Direction::NORTH || d == unswbc::Direction::WEST) {
                anchor = anchor.add_dir(d);
                facing = d.get_opposite();
            }
            auto& pair = portals[edge.get_portal_id()];
            if (std::none_of(pair.begin(), pair.end(), [&](auto const& p) {
                    return p.anchor == anchor && p.direction == facing;
                })) pair.push_back({anchor, facing});
        }
    }
    if (auto body = visible_body(ct, ct.get_id()); body && static_cast<int>(body->size()) == ct.get_length()) {
        own_body = *body;
        body_complete = true;
    } else {
        bool valid = !own_body.empty() && own_body.front() == ct.get_position()
            && static_cast<int>(own_body.size()) <= ct.get_length()
            && (!body_complete || static_cast<int>(own_body.size()) == ct.get_length());
        for (auto const& tile : ct.get_tiles()) {
            bool const predicted = std::find(own_body.begin(), own_body.end(), tile.position) != own_body.end();
            bool const observed = tile.get_dragon() && tile.get_dragon()->get_id() == ct.get_id();
            if ((predicted && !observed) || (body_complete && predicted != observed)) valid = false;
        }
        if (!valid) { own_body = {ct.get_position()}; body_complete = false; }
    }

}

Crossing Memory::crossing(unswbc::Position from, unswbc::Direction d) const {
    auto tile = terrain.find(from);
    if (tile == terrain.end()) return {};
    auto const& edge = tile->second[slot(d)];
    if (!edge.is_passable()) return {true, false, {}};
    if (!edge.is_portal()) return {false, false, from.add_dir(d)};
    auto pair = portals.find(edge.get_portal_id());
    if (pair == portals.end() || pair->second.size() != 2) return {false, true, {}};
    auto anchor = from;
    auto facing = d;
    if (d == unswbc::Direction::NORTH || d == unswbc::Direction::WEST) {
        anchor = from.add_dir(d); facing = d.get_opposite();
    }
    for (auto const& endpoint : pair->second) {
        if (endpoint.direction != facing) return {false, true, {}};
        if (endpoint.anchor == anchor) continue;
        return {false, true, d == facing ? endpoint.anchor.add_dir(facing) : endpoint.anchor};
    }
    return {false, true, {}};
}

std::optional<std::vector<unswbc::Position>> Memory::visible_body(
    unswbc::Controller const& ct, int id) const {
    std::vector<unswbc::Position> body;
    int visible_count = 0;
    for (auto const& tile : ct.get_tiles()) {
        auto part = tile.get_dragon();
        if (!part || part->get_id() != id) continue;
        ++visible_count;
        if (part->is_head()) body.push_back(tile.position);
    }
    if (body.size() != 1) return std::nullopt;
    // Follow the actual directed links, including portals. A fully visible
    // own chain is provable from our authoritative length even when an
    // intermediate segment touches the edge of the 7x7 window.
    while (static_cast<int>(body.size()) < visible_count) {
        std::optional<unswbc::Position> predecessor;
        for (auto const& tile : ct.get_tiles()) {
            auto part=tile.get_dragon();
            if (!part || part->get_id()!=id || part->is_head() ||
                std::find(body.begin(),body.end(),tile.position)!=body.end()) continue;
            auto link=crossing(tile.position,part->get_dir());
            if (!link.blocked && link.destination==body.back()) {
                if (predecessor) return std::nullopt;
                predecessor=tile.position;
            }
        }
        if (!predecessor) return std::nullopt;
        body.push_back(*predecessor);
    }
    if (body.size()<2) return std::nullopt;
    if (id==ct.get_id()) {
        if (static_cast<int>(body.size())!=ct.get_length()) return std::nullopt;
    } else {
        // An unseen continuation behind an opponent's apparent tail means
        // its visible segment count is only a lower bound.
        for (auto d:unswbc::Direction::get_direction_list()) {
            auto link=crossing(body.back(),d);
            if (!link.blocked && (!link.destination || !ct.get_tile(*link.destination))) return std::nullopt;
        }
    }
    return body;
}

std::optional<int> Memory::known_length(unswbc::Controller const& ct, int id) const {
    if (id == ct.get_id()) return ct.get_length();
    auto body = visible_body(ct, id);
    return body ? std::optional<int>(static_cast<int>(body->size())) : std::nullopt;
}
int Memory::visits(unswbc::Position p) const {
    auto found = visit_counts.find(p);
    return found == visit_counts.end() ? 0 : found->second;
}
bool Memory::portal_recently_attempted(int id) const {
    auto found = portal_attempt_rounds.find(id);
    return found != portal_attempt_rounds.end() && round - found->second < 8;
}
void Memory::record_portal_attempt(int id) {
    if(id>=0) portal_attempt_rounds[id]=round;
}
void Memory::remember_body(std::vector<unswbc::Position> body, bool complete) {
    pending_portal.reset();
    own_body = std::move(body); body_complete = complete;
}
void Memory::remember_portal_step(unswbc::Controller const& ct, unswbc::Direction direction) {
    if (own_body.empty() || own_body.front() != ct.get_position()) {
        own_body = {ct.get_position()}; body_complete = false;
    }
    pending_portal = PendingPortal{ct.get_length(), round, direction};
}

bool Memory::reconcile_portal_step(unswbc::Controller const& ct, int current_round) {
    if (!pending_portal) return false;
    auto pending = *pending_portal;
    
    pending_portal.reset();
    if (current_round != pending.round + 1 || ct.get_dir() != pending.direction ||
        (ct.get_length() != pending.length && ct.get_length() != pending.length + 1)) {
        own_body = {ct.get_position()}; body_complete = false;
        return true;
    }
    // Length after an ordinary move tells us whether the unseen exit had a
    // pearl. Prepend the observed head, then truncate only the actual tail.
    own_body.insert(own_body.begin(), ct.get_position());
    if (static_cast<int>(own_body.size()) >= ct.get_length()) {
        own_body.resize(ct.get_length()); body_complete = true;
    } else body_complete = false;
    return true;
}
void Memory::record_split(int child_size, int previous_length) {
    pending_portal.reset();
    int const retained = previous_length - child_size;
    observed_length = retained;
    last_split_round = round;
    // A previously partial head prefix can become the complete parent after
    // its unknown rear segments are split off. Do not throw that history away.
    if (static_cast<int>(own_body.size()) >= retained) {
        own_body.resize(retained);
        body_complete = true;
    } else body_complete = false;
}
} // namespace flock

namespace flock {
P Memory::waypoint(P from,P goal) const {
    struct Node {P p;int parent,depth;};
    std::vector<Node> queue{{from,-1,0}};
    std::unordered_map<P,int,unswbc::PositionHash> seen{{from,0}};
    int best=0,best_distance=wrapped_distance(from,goal);
    for(std::size_t i=0;i<queue.size() && i<1024;++i) {
        if(queue[i].p==goal) {best=int(i);break;}
        for(auto d:D::get_direction_list()) {
            auto cross=crossing(queue[i].p,d);
            if(cross.blocked || !cross.destination || seen.count(*cross.destination) || queue.size()>=1024) continue;
            int index=int(queue.size());seen[*cross.destination]=index;
            queue.push_back({*cross.destination,int(i),queue[i].depth+1});
            int distance=wrapped_distance(*cross.destination,goal);
            if(distance<best_distance) {best_distance=distance;best=index;}
        }
    }
    // A short waypoint lets the local body simulator choose the actual route.
    while(queue[best].depth>2) best=queue[best].parent;
    return queue[best].p;
}
}
