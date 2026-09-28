#include "bc/bot.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <random>

namespace bc {

namespace {

int wrapped_delta(int d, int size) {
    if (d > size / 2) d -= size;
    if (d < -size / 2) d += size;
    return d;
}

bool step_is_safe(const GameState& gs, const Dragon& dr, Direction d) {
    const Edge& e = gs.get_edge(dr.head(), d);
    if (e.type == EdgeType::KELP) return false;
    Pos dest;
    if (e.type == EdgeType::PORTAL) {
        // Conservative: the heuristic bot doesn't try to reason about what's on
        // the far side of a portal (no vision through them), so treat portal
        // steps as merely "not obviously fatal" -- allowed, but not preferred.
        return true;
    }
    dest = add_dir(dr.head(), d, gs.width, gs.height);
    for (Pos s : dr.segments)
        if (s == dest) return false;  // own body incl. tail
    const Occupant* occ = gs.occupant_at(dest);
    if (occ && occ->dragon_id != dr.id) return false;  // any other dragon segment (incl. head)
    return true;
}

}  // namespace

Action heuristic_bot_action(const GameState& gs, int dragon_id) {
    static thread_local std::mt19937 rng(std::random_device{}());
    const Dragon& dr = gs.dragons.at(dragon_id);
    Pos head = dr.head();

    // Find nearest visible pearl within the 7x7 (Chebyshev <= 3) vision window.
    std::optional<Pos> best_pearl;
    int best_dist = std::numeric_limits<int>::max();
    for (int dy = -3; dy <= 3; ++dy) {
        for (int dx = -3; dx <= 3; ++dx) {
            Pos p{wrap(head.x + dx, gs.width), wrap(head.y + dy, gs.height)};
            if (!gs.has_pearl(p)) continue;
            int dist = std::abs(dx) + std::abs(dy);
            if (dist < best_dist) {
                best_dist = dist;
                best_pearl = p;
            }
        }
    }

    std::vector<Direction> dirs = {Direction::NORTH, Direction::EAST, Direction::SOUTH, Direction::WEST};
    std::shuffle(dirs.begin(), dirs.end(), rng);  // break ties / avoid deterministic loops

    Action a;
    a.type = ActionType::MOVE;

    if (best_pearl) {
        int tx = wrapped_delta(best_pearl->x - head.x, gs.width);
        int ty = wrapped_delta(best_pearl->y - head.y, gs.height);
        std::optional<Direction> best_dir;
        int best_score = std::numeric_limits<int>::min();
        for (Direction d : dirs) {
            if (!step_is_safe(gs, dr, d)) continue;
            int dx, dy;
            delta(d, dx, dy);
            int score = dx * (tx > 0 ? 1 : (tx < 0 ? -1 : 0)) + dy * (ty > 0 ? 1 : (ty < 0 ? -1 : 0));
            if (score > best_score) {
                best_score = score;
                best_dir = d;
            }
        }
        if (best_dir) {
            a.steps = {*best_dir};
            return a;
        }
    }

    for (Direction d : dirs) {
        if (step_is_safe(gs, dr, d)) {
            a.steps = {d};
            return a;
        }
    }
    // Nothing safe found (boxed in) -- move north anyway; the engine will
    // handle the resulting death per the normal rules.
    a.steps = {Direction::NORTH};
    return a;
}

}  // namespace bc
