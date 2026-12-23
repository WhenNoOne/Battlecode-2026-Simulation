#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include "bc/neuralnet.hpp"
#include "bc/memory.hpp"
#include "bc/observation.hpp"

namespace bc {

// OUTPUT LAYOUT -- every command the real game accepts from a dragon in one turn:
//   MOVE  a sequence of steps, each step in ANY direction (turns allowed mid-sprint), any length up to
//         MAX_SPRINT:  OUT_PATH   MAX_SPRINT x 4 scores, step k's direction (fwd,right,back,left relative to
//                                 the heading at the start of the turn)
//                      OUT_SPRINT MAX_SPRINT scores for how many steps to take (1..MAX_SPRINT)
//   SPLIT any child size 2..length-2:
//                      OUT_SPLIT  1 trigger (>0 => split instead of moving)
//                      OUT_FRAC   3 scores: least (2), between, most (length-2)  -> see split_amount_from_scores
//   SONAR any of the 4 rays, each with its own 64-bit message, on top of whichever of MOVE/SPLIT is chosen:
//                      OUT_SONAR  4 blocks (fwd,right,back,left) of [send, bit0..bit63]; send > 0 casts the
//                                 ray and each bit > 0 sets that bit of the message
// (LOG / DOT / LINE / INDICATOR lines only decorate the replay and change nothing in the game, so they are
//  not outputs; "no action" is just a way to die, so it is not an output either.)
// NOTE: changing any of these sizes changes the output layer, so older saved genomes won't load.
constexpr int MAX_SPRINT = 16;
constexpr int OUT_PATH = 0;
constexpr int OUT_SPRINT = OUT_PATH + MAX_SPRINT * 4;
constexpr int OUT_SPLIT = OUT_SPRINT + MAX_SPRINT;
constexpr int OUT_FRAC = OUT_SPLIT + 1;
constexpr int SONAR_BITS = 64;
constexpr int SONAR_BLOCK = 1 + SONAR_BITS;
constexpr int OUT_SONAR = OUT_FRAC + 3;
constexpr int POLICY_OUTPUTS = OUT_SONAR + 4 * SONAR_BLOCK;

// Child size for a split of a dragon of `length` (>= 4), from the three split scores.
//   least    -> 2
//   most     -> length - 2
//   between  -> a blend that slides from 2 toward length-2 as the network prefers `most` over `least`
//               (sigmoid of their score difference), so every size in between is reachable. Always
//               within the legal range [2, length-2].
inline int split_amount_from_scores(int length, float s_least, float s_between, float s_most) {
    int lo = 2, hi = std::max(2, length - 2);
    if (s_least >= s_between && s_least >= s_most) return lo;
    if (s_most >= s_between && s_most >= s_least) return hi;
    float t = 1.0f / (1.0f + std::exp(-(s_most - s_least)));  // 0..1, 0.5 when least == most
    int amount = lo + static_cast<int>(std::lround(t * (hi - lo)));
    return std::max(lo, std::min(hi, amount));
}

inline NetArch default_arch(std::vector<int> hidden = {64, 32}) {
    NetArch a;
    a.sizes.push_back(Observation::input_size());
    for (int h : hidden) a.sizes.push_back(h);
    a.sizes.push_back(POLICY_OUTPUTS);
    return a;
}

// Rotates the observation so the dragon always "faces up" (NORTH). Without this the
// network sees the world in absolute N/E/S/W, so a dragon that starts facing West
// (the mirrored team on 'y' / 'xy' maps) looks like a completely different problem
// from one facing East, and evolution ends up favouring whichever side it meets
// more usefully. After this transform every dragon, on every team and map, sees the
// same kind of picture: ahead is up, and direction outputs 0..3 mean
// FORWARD / RIGHT / BACK / LEFT relative to the head.
inline Observation egocentric(const Observation& in) {
    int f = in.has_facing ? static_cast<int>(in.facing) : 0;
    int k = (4 - f) % 4;  // clockwise quarter-turns that bring `facing` to NORTH
    Observation out = in;
    out.facing = Direction::NORTH;
    out.has_facing = in.has_facing;
    constexpr int R = Observation::RADIUS;
    for (int dy = -R; dy <= R; ++dy)
        for (int dx = -R; dx <= R; ++dx) {
            int rx = dx, ry = dy;
            for (int q = 0; q < k; ++q) { int nx = -ry, ny = rx; rx = nx; ry = ny; }  // 90 deg clockwise
            const float* src = in.tile[dy + R][dx + R];
            float* dst = out.tile[ry + R][rx + R];
            dst[0] = src[0];
            for (int d = 0; d < 4; ++d) {
                int nd = (d + k) % 4;
                dst[1 + nd] = src[1 + d];    // kelp on that edge
                dst[5 + nd] = src[5 + d];    // portal on that edge
                dst[15 + nd] = src[15 + d];  // portal id on that edge
                dst[22 + nd] = src[22 + d];  // segment facing
            }
            for (int j = 9; j <= 14; ++j) dst[j] = src[j];   // occupancy flags, pearl timer
            for (int j = 19; j <= 21; ++j) dst[j] = src[j];  // dragon id, queen, self
            out.mem.visit[ry + R][rx + R] = in.mem.visit[dy + R][dx + R];
        }
    // memory vectors / sector fractions rotate the same way as the tiles
    auto rot = [k](int& vx, int& vy) {
        for (int q = 0; q < k; ++q) { int nx = -vy, ny = vx; vx = nx; vy = ny; }
    };
    rot(out.mem.pearl_dx, out.mem.pearl_dy);
    rot(out.mem.enemy_dx, out.mem.enemy_dy);
    rot(out.mem.home_dx, out.mem.home_dy);
    for (int d = 0; d < 4; ++d) out.mem.unexplored[(d + k) % 4] = in.mem.unexplored[d];
    return out;
}

// Safety shield: a rule-based filter on top of the network, using ONLY what the dragon
// can see (the egocentric observation), so it is legal in a real match too. It removes
// the "free" deaths -- stepping into kelp or an occupied tile, sprinting further than
// it can afford, or sprinting blind past the 7x7 window into something it can't see --
// so evolution can spend its effort on pearls and fighting instead of on learning not
// to crash. Disable with --no-shield on bin/train to let the network learn everything.
inline bool g_safety_shield = true;

// Turns the network's raw outputs into an Action (split out from the forward pass so it can be tested
// directly). `world_obs` is the observation in world orientation, `ego` the egocentric copy the network saw.
// Direction outputs are RELATIVE to the heading at the start of the turn (0 fwd, 1 right, 2 back, 3 left).
// Reversing onto the neck / the previous step is always fatal, so it is never chosen. With the safety
// shield on, each step is the best-scoring direction that is safe in the visible window (not kelp, not a
// tile any dragon or this very path occupies); the sprint is cut where nothing safe is left, never goes
// below length 3 in cost, and steps past the 7x7 window are only taken while they are free.
inline Action action_from_outputs(const Observation& world_obs, const Observation& ego, const float* out) {
    constexpr int R = Observation::RADIUS;
    static constexpr int dxs[4] = {0, 1, 0, -1}, dys[4] = {-1, 0, 1, 0};
    int facing_abs = world_obs.has_facing ? static_cast<int>(world_obs.facing) : 0;

    Action a;
    // ---- sonar: independent of move/split ----
    for (int j = 0; j < 4; ++j) {
        const float* blk = out + OUT_SONAR + j * SONAR_BLOCK;
        if (blk[0] <= 0.0f) continue;
        int dir = (j + facing_abs) % 4;
        uint64_t v = 0;
        for (int b = 0; b < SONAR_BITS; ++b)
            if (blk[1 + b] > 0.0f) v |= (uint64_t{1} << b);
        a.sonar_set[dir] = true;
        a.sonar_value[dir] = v;
    }

    bool split_ok = world_obs.length >= 4 && (!g_safety_shield || world_obs.ally_count < 64);
    if (out[OUT_SPLIT] > 0.0f && split_ok) {
        a.type = ActionType::SPLIT;
        a.split_amount = split_amount_from_scores(world_obs.length, out[OUT_FRAC], out[OUT_FRAC + 1], out[OUT_FRAC + 2]);
        return a;
    }

    int want = 0;
    for (int i = 1; i < MAX_SPRINT; ++i)
        if (out[OUT_SPRINT + i] > out[OUT_SPRINT + want]) want = i;
    ++want;  // 1..MAX_SPRINT

    int path[MAX_SPRINT];
    int n = 0, verified = 0;
    bool cut = false;          // path stopped because nothing safe was left (or a portal hid the landing)
    bool blind = false;        // head has left the visible window: later steps can't be checked
    int x = 0, y = 0;          // head offset in the egocentric window
    int px[MAX_SPRINT + 1] = {0}, py[MAX_SPRINT + 1] = {0};
    int prev = world_obs.has_facing ? 0 : -1;  // previous step's direction (ego frame; initial heading is "up")
    for (int k = 0; k < want; ++k) {
        int ranked[4], nr = 0;
        for (int d = 0; d < 4; ++d)
            if (prev < 0 || d != (prev + 2) % 4) ranked[nr++] = d;
        for (int i = 1; i < nr; ++i)
            for (int j = i; j > 0 && out[OUT_PATH + k * 4 + ranked[j]] > out[OUT_PATH + k * 4 + ranked[j - 1]]; --j)
                std::swap(ranked[j], ranked[j - 1]);
        int chosen = ranked[0];
        bool portal_step = false, in_window = false;
        if (g_safety_shield && !blind) {
            chosen = -1;
            const float* here = ego.tile[R + y][R + x];
            for (int i = 0; i < nr; ++i) {
                int d = ranked[i];
                if (here[1 + d] > 0.5f) continue;                       // kelp on this edge
                if (here[5 + d] > 0.5f) { chosen = d; portal_step = true; break; }  // landing unseen
                int nx = x + dxs[d], ny = y + dys[d];
                if (std::abs(nx) > R || std::abs(ny) > R) { chosen = d; break; }     // leaves the window: unseen
                const float* t = ego.tile[R + ny][R + nx];
                if (t[9] > 0.5f || t[10] > 0.5f || t[11] > 0.5f || t[12] > 0.5f) continue;  // someone is there
                bool on_path = false;
                for (int q = 0; q <= n; ++q) on_path |= (px[q] == nx && py[q] == ny);
                if (on_path) continue;                                  // would hit our own new body
                chosen = d;
                in_window = true;
                break;
            }
            if (chosen < 0) {
                cut = true;
                if (n == 0) chosen = ranked[0];  // boxed in: nothing safe, keep the top choice
                else break;
            }
        }
        path[n++] = chosen;
        prev = chosen;
        if (portal_step) { ++verified; cut = true; break; }  // can't see past a portal
        x += dxs[chosen];
        y += dys[chosen];
        px[n] = x;
        py[n] = y;
        if (in_window) ++verified;
        if (std::abs(x) > R || std::abs(y) > R) blind = true;
        if (cut) break;
    }

    int steps = std::max(1, n);
    if (g_safety_shield) {
        int L = world_obs.length, free = free_moves(L);
        int afford = free + std::max(0, L - 3);  // never sprint down below length 3
        int limit = cut ? verified : std::max(verified, free);
        steps = std::max(1, std::min({steps, limit, afford}));
    }
    a.type = ActionType::MOVE;
    for (int k = 0; k < steps; ++k) a.steps.push_back(static_cast<Direction>((path[k] + facing_abs) % 4));
    return a;
}

// One forward pass -> one Action. Takes ONLY an Observation, not GameState -- see observation.hpp for why
// that's the actual enforcement of "the policy can't see the full board", not just a convention.
// The observation is first made egocentric (see above).
inline Action policy_action_from_observation(const NetArch& arch, const float* weights, const Observation& world_obs) {
    Observation obs = egocentric(world_obs);
    float flat[Observation::MAX_SIZE];
    obs.flatten(flat);
    float out[POLICY_OUTPUTS];
    forward(arch, weights, flat, out);
    return action_from_outputs(world_obs, obs, out);
}

// Convenience wrapper for call sites that have a GameState handy (the engine,
// the interactive game). Internally it does nothing but call
// build_observation() then the pure function above -- it does NOT give the
// decision logic any extra access.
// If `bank` is given (and g_use_memory is on) the dragon's memory is updated from this turn's
// observation before deciding and told what was chosen afterwards. The bank must live for the
// whole game and be shared by every call for that game (one DragonMemory per dragon id).
inline Action policy_action(const NetArch& arch, const float* weights, const GameState& gs, int dragon_id,
                            MemoryBank* bank = nullptr) {
    Observation obs = build_observation(gs, dragon_id);
    bool mem = bank && g_use_memory;
    if (mem) bank->observe(dragon_id, obs);
    Action a = policy_action_from_observation(arch, weights, obs);
    if (mem) bank->commit(dragon_id, obs, a);
    return a;
}

}  // namespace bc

