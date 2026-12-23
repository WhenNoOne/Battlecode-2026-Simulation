// Checks that dragon memory (dead-reckoned location) stays locked to the real position, and that
// memory-enabled controllers run end to end. Engine-only, no window.
#include <cstdio>
#include <random>

#include "bc/bot.hpp"
#include "bc/mapgen.hpp"
#include "bc/policy.hpp"

using namespace bc;

namespace {

struct Tracker {
    long checks = 0, mismatches = 0, resets = 0;
    std::unordered_map<int, Pos> origin;
    // called from inside the controller, right after the dragon decided but BEFORE it moves
    void note_decision(const GameState& gs, int id, const MemoryBank& bank) {
        const DragonMemory* m = bank.find(id);
        if (m && m->just_reset) { origin[id] = gs.dragons.at(id).head(); ++resets; }
    }
    void check(const GameState& gs, const MemoryBank& bank) {
        for (auto& [id, d] : gs.dragons) {
            if (!d.alive) continue;
            const DragonMemory* m = bank.find(id);
            if (!m || m->frame_lost()) continue;
            Pos h = d.head();
            auto it = origin.find(id);
            if (it == origin.end()) continue;
            ++checks;
            if (m->x != wrap(h.x - it->second.x, gs.width) || m->y != wrap(h.y - it->second.y, gs.height)) ++mismatches;
        }
    }
};

}  // namespace

int main() {
    std::mt19937 rng(7);
    NetArch arch = default_arch({32, 16});
    std::vector<float> w0 = random_genome(arch, rng), w1 = random_genome(arch, rng);
    int failures = 0;

    for (int mode = 0; mode < 2; ++mode) {  // 0 = heuristic bots, 1 = random networks
        Tracker tr;
        long rounds_total = 0, pearls_total = 0;
        for (int g = 0; g < 30; ++g) {
            MapGenOptions opt;
            opt.width = 20 + (g % 3) * 4;
            opt.height = 20 + (g % 2) * 6;
            opt.seed = 500 + g;
            GameState gs = generate_symmetric_map(opt);
            MemoryBank bank;
            ControllerFn ctrl = [&](const GameState& s, int id) -> Action {
                Action act;
                if (mode == 0) {
                    act = heuristic_bot_action(s, id, &bank);
                } else {
                    const float* w = s.dragons.at(id).team == Team::A ? w0.data() : w1.data();
                    act = policy_action(arch, w, s, id, &bank);
                }
                tr.note_decision(s, id, bank);
                return act;
            };
            int rounds = 0;
            while (!gs.over && rounds < 300) {
                RoundLog log = step_round(gs, ctrl);
                ++rounds;
                for (auto& t : log.turns) pearls_total += t.pearls_eaten;
                // after the round every living dragon has already observed once; compare its
                // remembered position (as of its last commit) with where its head really is
                tr.check(gs, bank);
            }
            rounds_total += rounds;
        }
        std::printf("%-9s: %ld position checks, %ld mismatches, %ld frame (re)starts, %ld rounds, %ld pearls eaten\n",
                    mode == 0 ? "heuristic" : "network", tr.checks, tr.mismatches, tr.resets, rounds_total, pearls_total);
        // A mismatch is only possible after an undetected portal/sprint drift, which the
        // terrain check then repairs; it must stay rare.
        if (tr.mismatches * 50 > tr.checks) { std::printf("FAIL: memory position drifts too often\n"); ++failures; }
    }
    // egocentric rotation of memory must be a permutation: rotating 4 times returns the original.
    {
        Observation o;
        o.mem.valid = true;
        o.mem.pearl_known = true; o.mem.pearl_dx = 3; o.mem.pearl_dy = -2;
        o.mem.unexplored[0] = 0.1f; o.mem.unexplored[1] = 0.2f; o.mem.unexplored[2] = 0.3f; o.mem.unexplored[3] = 0.4f;
        o.mem.visit[0][6] = 0.9f;  // dy=-3, dx=+3
        o.has_facing = true; o.facing = Direction::EAST;  // facing east -> rotate 3 quarter-turns clockwise
        Observation e = egocentric(o);
        // pearl was 3 east / 2 north; when facing east "forward" is east, so it should be 3 ahead (dy=-3) and 2 to the left (dx=-2)
        bool ok = e.mem.pearl_dx == -2 && e.mem.pearl_dy == -3 && e.mem.unexplored[0] == 0.2f && e.mem.visit[0][0] == 0.9f;
        std::printf("egocentric memory rotation: %s (pearl %d,%d  fwd-unexplored %.1f  visit corner %.1f)\n",
                    ok ? "ok" : "FAIL", e.mem.pearl_dx, e.mem.pearl_dy, e.mem.unexplored[0], e.mem.visit[0][0]);
        if (!ok) ++failures;
    }
    return failures ? 1 : 0;
}
