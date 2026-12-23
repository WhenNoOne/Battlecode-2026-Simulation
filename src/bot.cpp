#include "bc/bot.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <random>

namespace bc {

namespace {

bool step_is_safe(const Observation& obs, Direction d) {
    if (obs.kelp(0, 0, d)) return false;
    if (obs.portal(0, 0, d)) return true;  // can't see past a portal; conservatively allow it
    int dx, dy;
    delta(d, dx, dy);
    // Occupied-by-ANY-dragon-body at the destination is unsafe, including your
    // own body/tail and a sibling split-dragon's body (both are fatal collisions
    // in the real rules; the latter was a gap in the pre-Observation version of
    // this bot, which only checked the acting dragon's own segments).
    return !obs.occupied(dy, dx);
}

}  // namespace

Action heuristic_action_from_observation(const Observation& obs) {
    static thread_local std::mt19937 rng(std::random_device{}());

    std::optional<std::pair<int, int>> best_pearl;
    int best_dist = std::numeric_limits<int>::max();
    for (int dy = -Observation::RADIUS; dy <= Observation::RADIUS; ++dy) {
        for (int dx = -Observation::RADIUS; dx <= Observation::RADIUS; ++dx) {
            if (!obs.has_pearl(dy, dx)) continue;
            int dist = std::abs(dx) + std::abs(dy);
            if (dist < best_dist) {
                best_dist = dist;
                best_pearl = {dx, dy};
            }
        }
    }

    // Target: a pearl in view, else (memory) the nearest pearl seen earlier that is out of view now.
    bool have_target = best_pearl.has_value();
    int tx = have_target ? best_pearl->first : 0, ty = have_target ? best_pearl->second : 0;
    const MemoryView& mem = obs.mem;
    if (!have_target && mem.valid && mem.pearl_known) {
        have_target = true;
        tx = mem.pearl_dx;
        ty = mem.pearl_dy;
    }

    std::vector<Direction> dirs = {Direction::NORTH, Direction::EAST, Direction::SOUTH, Direction::WEST};
    std::shuffle(dirs.begin(), dirs.end(), rng);  // break ties / avoid deterministic loops

    Action a;
    a.type = ActionType::MOVE;

    if (have_target) {
        std::optional<Direction> best_dir;
        int best_score = std::numeric_limits<int>::min();
        for (Direction d : dirs) {
            if (!step_is_safe(obs, d)) continue;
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

    // No target (or it's unreachable this turn): with memory, explore; without, any safe step.
    std::optional<Direction> best_dir;
    float best_score = -std::numeric_limits<float>::infinity();
    for (Direction d : dirs) {
        if (!step_is_safe(obs, d)) continue;
        float score = 0.0f;
        if (mem.valid) {
            int dx, dy;
            delta(d, dx, dy);
            // prefer ground not walked on lately, and the direction with the most unseen map
            score += -3.0f * mem.visit[dy + MemoryView::R][dx + MemoryView::R];
            score += 2.0f * mem.unexplored[static_cast<int>(d)];
            // recent encounter: don't walk back toward where the enemy was last seen
            if (mem.enemy_known && mem.enemy_age <= 10 && dx * mem.enemy_dx + dy * mem.enemy_dy > 0) score -= 1.5f;
        }
        if (score > best_score) {  // dirs is shuffled, so ties resolve randomly
            best_score = score;
            best_dir = d;
        }
    }
    if (best_dir) {
        a.steps = {*best_dir};
        return a;
    }
    // Nothing safe found (boxed in) -- move north anyway; the engine will
    // handle the resulting death per the normal rules.
    a.steps = {Direction::NORTH};
    return a;
}

Action heuristic_bot_action(const GameState& gs, int dragon_id, MemoryBank* bank) {
    Observation obs = build_observation(gs, dragon_id);
    if (bank) bank->observe(dragon_id, obs);
    Action a = heuristic_action_from_observation(obs);
    if (bank) bank->commit(dragon_id, obs, a);
    return a;
}

}  // namespace bc
