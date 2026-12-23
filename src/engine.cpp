#include "bc/engine.hpp"

#include <algorithm>
#include <numeric>

namespace bc {

namespace {

GameState::EdgeCell edge_cell_for(Pos p, Direction d, int width, int height) {
    switch (d) {
        case Direction::NORTH: return {0, p.x, p.y};
        case Direction::SOUTH: return {0, p.x, (p.y + 1) % height};
        case Direction::WEST:  return {1, p.x, p.y};
        default:                return {1, (p.x + 1) % width, p.y};
    }
}

}  // namespace

Pos portal_destination(const GameState& gs, Pos from, Direction dir) {
    auto cell = edge_cell_for(from, dir, gs.width, gs.height);
    auto it = gs.portal_partner.find(cell);
    // Should always exist for a PORTAL edge; fall back to a normal step if not
    // (defensive only -- indicates a map-generation bug).
    if (it == gs.portal_partner.end()) return add_dir(from, dir, gs.width, gs.height);
    const auto& partner = it->second;
    if (partner.kind == 0) {  // horiz edge = north edge of tile (partner.x, partner.y)
        if (dir == Direction::SOUTH) return Pos{partner.x, partner.y};
        return Pos{partner.x, wrap(partner.y - 1, gs.height)};  // NORTH side
    } else {  // vert edge = west edge of tile (partner.x, partner.y)
        if (dir == Direction::EAST) return Pos{partner.x, partner.y};
        return Pos{wrap(partner.x - 1, gs.width), partner.y};  // WEST side
    }
}

namespace {

struct RayHit {
    bool is_kelp;
    int dragon_id;
    bool is_head;
};

std::optional<RayHit> cast_ray(const GameState& gs, Pos origin, Direction dir) {
    Pos cur = origin;
    int max_steps = gs.width + gs.height;
    for (int step = 0; step < max_steps; ++step) {
        const Edge& e = gs.get_edge(cur, dir);
        if (e.type == EdgeType::KELP) return RayHit{true, -1, false};
        Pos next = (e.type == EdgeType::PORTAL) ? portal_destination(gs, cur, dir)
                                                 : add_dir(cur, dir, gs.width, gs.height);
        const Occupant* occ = gs.occupant_at(next);
        if (occ) return RayHit{false, occ->dragon_id, occ->segment_index == 0};
        cur = next;
    }
    return std::nullopt;
}

}  // namespace

void kill_dragon(GameState& gs, int dragon_id, DeathReason reason, std::vector<Pos>* dropped) {
    auto it = gs.dragons.find(dragon_id);
    if (it == gs.dragons.end() || !it->second.alive) return;  // already dead / unknown
    Dragon& dr = it->second;
    dr.alive = false;
    dr.death_reason = reason;
    for (size_t i = 0; i < dr.segments.size(); i += 2) {
        Pos p = dr.segments[i];
        gs.pearls.insert(p);
        if (dropped) dropped->push_back(p);
    }
}

namespace {

// Performs a (possibly multi-step) move. Appends a synthetic TurnLog to
// `side_log` for any OTHER dragon killed in a head-to-head collision.
void apply_move(GameState& gs, int id, const std::vector<Direction>& steps, TurnLog& tlog,
                 std::vector<TurnLog>& side_log) {
    // Free moves are based on the length at the start of the turn.
    const int free_steps = free_moves(gs.dragons.at(id).length());
    if (static_cast<int>(steps.size()) > free_steps) tlog.pentalty = -20.0;
    for (size_t i = 0; i < steps.size(); ++i) {
        Dragon& dr = gs.dragons.at(id);  // re-fetch: deque may have reallocated
        if (static_cast<int>(i) >= free_steps && dr.length() <= 2) {  // can't afford to sprint
            kill_dragon(gs, id, DeathReason::NO_VALID_ACTION, &tlog.pearls_dropped);
            tlog.died = true;
            tlog.reason = DeathReason::NO_VALID_ACTION;
            tlog.pentalty = -50.0;
            return;
        }
        Direction d = steps[i];
        const Edge& e = gs.get_edge(dr.head(), d);
        if (e.type == EdgeType::KELP) {
            kill_dragon(gs, id, DeathReason::HIT_WALL, &tlog.pearls_dropped);
            tlog.died = true;
            tlog.reason = DeathReason::HIT_WALL;
            tlog.pentalty = -100.0;
            return;
        }
        Pos dest = (e.type == EdgeType::PORTAL) ? portal_destination(gs, dr.head(), d)
                                                 : add_dir(dr.head(), d, gs.width, gs.height);

        // Self-collision check first (includes own tail, before it advances).
        bool hit_self = std::find(dr.segments.begin(), dr.segments.end(), dest) != dr.segments.end();
        if (hit_self) {
            kill_dragon(gs, id, DeathReason::HIT_SELF, &tlog.pearls_dropped);
            tlog.died = true;
            tlog.reason = DeathReason::HIT_SELF;
            return;
        }

        // Other-dragon collision check.
        auto occ_it = gs.occupancy.find(dest);
        if (occ_it != gs.occupancy.end() && occ_it->second.dragon_id != id) {
            int other_id = occ_it->second.dragon_id;
            if (occ_it->second.segment_index == 0) {
                // Head-to-head: both die, other dragon's death sequence first.
                Dragon& other = gs.dragons.at(other_id);
                TurnLog other_log;
                other_log.dragon_id = other_id;
                other_log.team = other.team;
                other_log.action.type = ActionType::SUICIDE;  // marker: not really suicide, see reason
                other_log.died = true;
                other_log.reason = DeathReason::HEAD_TO_HEAD;
                kill_dragon(gs, other_id, DeathReason::HEAD_TO_HEAD, &other_log.pearls_dropped);
                side_log.push_back(other_log);

                kill_dragon(gs, id, DeathReason::HEAD_TO_HEAD, &tlog.pearls_dropped);
                tlog.died = true;
                tlog.reason = DeathReason::HEAD_TO_HEAD;
            } else {
                kill_dragon(gs, id, DeathReason::HIT_OTHER_BODY, &tlog.pearls_dropped);
                tlog.died = true;
                tlog.reason = DeathReason::HIT_OTHER_BODY;
            }
            return;
        }

        // Safe: perform the step.
        bool ate = gs.pearls.count(dest) != 0;
        if (ate) { gs.pearls.erase(dest); ++tlog.pearls_eaten; }
        dr.segments.push_front(dest);
        if (!ate) dr.segments.pop_back();
        if (static_cast<int>(i) >= free_steps && !dr.segments.empty()) dr.segments.pop_back();  // sprint cost
    }
}

// Returns the new child's id, or -1 if the split was illegal (parent dies).
int apply_split(GameState& gs, int id, int amount, TurnLog& tlog) {
    Dragon& dr = gs.dragons.at(id);
    int parent_len = dr.length();
    int team_living = 0;
    for (auto& [oid, od] : gs.dragons)
        if (od.alive && od.team == dr.team) ++team_living;

    bool valid = amount >= 2 && (parent_len - amount) >= 2 && team_living < 64;
    if (!valid) {
        kill_dragon(gs, id, DeathReason::NO_VALID_ACTION, &tlog.pearls_dropped);
        tlog.died = true;
        tlog.reason = DeathReason::NO_VALID_ACTION;
        return -1;
    }

    std::vector<Pos> rear(dr.segments.end() - amount, dr.segments.end());
    std::reverse(rear.begin(), rear.end());  // old tail becomes child's head
    dr.segments.resize(parent_len - amount);

    int new_id = gs.next_id++;
    Dragon child;
    child.id = new_id;
    child.parent_id = id;
    child.team = dr.team;
    child.segments.assign(rear.begin(), rear.end());
    gs.dragons[new_id] = child;
    return new_id;
}

void cast_all_sonar(GameState& gs, int id, const Action& action) {
    Dragon& dr = gs.dragons.at(id);
    auto facing_opt = dr.facing(gs.width, gs.height);
    SonarEcho echo{};
    bool any_sent = false;
    for (Direction d : ALL_DIRS) {
        if (!action.sonar_set[static_cast<int>(d)]) continue;
        any_sent = true;
        Pos origin;
        Direction travel = d;
        if (facing_opt && d == opposite(*facing_opt)) {
            origin = dr.tail();
            auto tf = dr.tail_facing(gs.width, gs.height);
            if (!tf) continue;
            travel = *tf;
        } else {
            origin = dr.head();
        }
        auto hit = cast_ray(gs, origin, travel);
        if (!hit) continue;  // lost: no echo count
        if (hit->is_kelp) {
            echo.kelp++;
            continue;
        }
        Dragon& target = gs.dragons.at(hit->dragon_id);
        target.inbox.push_back(action.sonar_value[static_cast<int>(d)]);
        if (target.team == dr.team) {
            echo.ally++;
            if (hit->is_head) echo.ally_head++;
        } else {
            echo.enemy++;
            if (hit->is_head) echo.enemy_head++;
        }
    }
    if (any_sent) dr.pending_echo = echo;
}

void pearl_tick(GameState& gs, std::vector<Pos>& spawned) {
    std::vector<int> order(gs.groups.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        Pos ra = *std::min_element(gs.groups[a].members.begin(), gs.groups[a].members.end(),
                                    [](Pos p, Pos q) { return p.y != q.y ? p.y < q.y : p.x < q.x; });
        Pos rb = *std::min_element(gs.groups[b].members.begin(), gs.groups[b].members.end(),
                                    [](Pos p, Pos q) { return p.y != q.y ? p.y < q.y : p.x < q.x; });
        return ra.y != rb.y ? ra.y < rb.y : ra.x < rb.x;
    });

    for (int gid : order) {
        GameState::Group& g = gs.groups[gid];
        if (g.max_gap == 0) continue;  // never spawns
        g.countdown -= 1;
        if (g.countdown <= 0) {
            for (Pos p : g.members) {
                bool blocked = gs.occupancy.count(p) != 0 || gs.pearls.count(p) != 0;
                if (!blocked) {
                    gs.pearls.insert(p);
                    spawned.push_back(p);
                }
            }
            std::uniform_int_distribution<int> cd(g.min_gap, g.max_gap);
            g.countdown = cd(gs.rng);
        }
    }
}

}  // namespace

void resolve_by_tiebreak(GameState& gs) {
    gs.over = true;
    int maxA = 0, maxB = 0, totA = 0, totB = 0;
    for (auto& [id, d] : gs.dragons) {
        if (!d.alive) continue;
        int L = d.length();
        if (d.team == Team::A) { maxA = std::max(maxA, L); totA += L; }
        else { maxB = std::max(maxB, L); totB += L; }
    }
    // Official order: longer queen (a dead queen has length 0, so it loses to a living one),
    // then the longest living dragon, then the greatest total length, then a draw.
    auto queen_len = [&](int qid) {
        auto it = gs.dragons.find(qid);
        return (it != gs.dragons.end() && it->second.alive) ? it->second.length() : 0;
    };
    int qA = queen_len(QUEEN_ID_A), qB = queen_len(QUEEN_ID_B);
    gs.winner.reset();
    if (qA != qB) gs.winner = (qA > qB) ? Team::A : Team::B;
    else if (maxA != maxB) gs.winner = (maxA > maxB) ? Team::A : Team::B;
    else if (totA != totB) gs.winner = (totA > totB) ? Team::A : Team::B;
}

void check_game_over(GameState& gs) {
    bool a_alive = false, b_alive = false;
    int maxA = 0, maxB = 0, totA = 0, totB = 0;
    for (auto& [id, d] : gs.dragons) {
        if (!d.alive) continue;
        int L = d.length();
        if (d.team == Team::A) {
            a_alive = true;
            maxA = std::max(maxA, L);
            totA += L;
        } else {
            b_alive = true;
            maxB = std::max(maxB, L);
            totB += L;
        }
    }
    if (!a_alive && !b_alive) {
        gs.over = true;
        gs.winner.reset();
        return;
    }
    if (!a_alive) {
        gs.over = true;
        gs.winner = Team::B;
        return;
    }
    if (!b_alive) {
        gs.over = true;
        gs.winner = Team::A;
        return;
    }
    if (gs.round_num >= 500) resolve_by_tiebreak(gs);
}

RoundLog step_round(GameState& gs, const ControllerFn& get_action) {
    RoundLog log;
    log.round_num = gs.round_num;

    pearl_tick(gs, log.pearls_spawned);

    std::vector<int> order = gs.living_ids_sorted();
    for (size_t i = 0; i < order.size(); ++i) {
        int id = order[i];
        auto it = gs.dragons.find(id);
        if (it == gs.dragons.end() || !it->second.alive) continue;  // died earlier this round
        Dragon& dr = it->second;

        if (dr.pending_echo) {
            dr.echo = *dr.pending_echo;
            dr.pending_echo.reset();
        }

        Action action = get_action(gs, id);
        dr.inbox.clear();

        TurnLog tlog;
        tlog.dragon_id = id;
        tlog.team = dr.team;
        tlog.action = action;
        std::vector<TurnLog> side_log;

        if (action.type == ActionType::MOVE && !action.steps.empty()) {
            apply_move(gs, id, action.steps, tlog, side_log);
        } else if (action.type == ActionType::SPLIT) {
            tlog.pentalty = -10.0;
            int new_id = apply_split(gs, id, action.split_amount, tlog);
            if (new_id >= 0) {
                order.push_back(new_id);
                tlog.split_child_id.push_back(new_id);
            }
        } else {
            kill_dragon(gs, id, DeathReason::NO_VALID_ACTION, &tlog.pearls_dropped);
            tlog.died = true;
            tlog.reason = DeathReason::NO_VALID_ACTION;
            tlog.pentalty = -50.0;
        }

        auto it2 = gs.dragons.find(id);
        if (it2 != gs.dragons.end() && it2->second.alive) {
            cast_all_sonar(gs, id, action);
        }

        gs.rebuild_occupancy();
        for (auto& sl : side_log) log.turns.push_back(sl);
        log.turns.push_back(tlog);
    }

    gs.round_num++;
    check_game_over(gs);
    return log;
}

}  // namespace bc
