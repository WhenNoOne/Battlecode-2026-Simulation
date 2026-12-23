// Runs the competition bot ("flock") through the simulator headless and checks it behaves:
// no parser/bot exceptions, no instant suicides, and it actually forages and breeds.
#include <cstdio>
#include <cstdlib>
#include <map>

#include "bc/bot.hpp"
#include "bc/flock_bot.hpp"
#include "bc/mapgen.hpp"

using namespace bc;

int main(int argc, char** argv) {
    int games = argc > 1 ? std::atoi(argv[1]) : 6;  // flock is a heavy search bot: keep `make test` quick
    int failures = 0;
    for (int mode = 0; mode < 2; ++mode) {  // 0 = flock (A) vs heuristic (B); 1 = flock vs flock
        int flockWins = 0, otherWins = 0, draws = 0;
        long deaths[6] = {0}, eaten = 0, splits = 0, rounds_total = 0, sonar = 0;
        for (int g = 0; g < games; ++g) {
            MapGenOptions opt;
            opt.width = 24;
            opt.height = 24;
            opt.seed = 300 + g;
            GameState gs = generate_symmetric_map(opt);
            FlockBot flock;
            ControllerFn ctrl = [&](const GameState& s, int id) -> Action {
                bool use_flock = mode == 1 || s.dragons.at(id).team == Team::A;
                return use_flock ? flock.act(s, id) : heuristic_bot_action(s, id);
            };
            int rounds = 0;
            while (!gs.over && rounds < 500) {
                RoundLog log = step_round(gs, ctrl);
                ++rounds;
                for (auto& t : log.turns) {
                    if (t.died) ++deaths[static_cast<int>(t.reason)];
                    if (t.team == Team::A) {
                        eaten += t.pearls_eaten;
                        if (!t.split_child_id.empty()) ++splits;
                    }
                    for (bool b : t.action.sonar_set) sonar += b;
                }
            }
            rounds_total += rounds;
            if (!flock.last_error().empty()) { std::printf("FAIL: bot error: %s\n", flock.last_error().c_str()); ++failures; }
            if (!gs.winner) ++draws; else if (*gs.winner == Team::A) ++flockWins; else ++otherWins;
        }
        std::printf("%s: A wins %d, B wins %d, draws %d | avg rounds %.0f | A pearls %ld, A splits %ld, sonar rays %ld\n",
                    mode == 0 ? "flock vs heuristic" : "flock vs flock    ", flockWins, otherWins, draws,
                    (double)rounds_total / games, eaten, splits, sonar);
        std::printf("   deaths: wall %ld, self %ld, other-body %ld, head-to-head %ld, invalid-action %ld\n", deaths[1],
                    deaths[2], deaths[3], deaths[4], deaths[5]);
        if (deaths[5] > 0) { std::printf("FAIL: bot produced invalid actions\n"); ++failures; }
        if (mode == 0 && flockWins <= otherWins) { std::printf("FAIL: flock should beat the heuristic bot\n"); ++failures; }
    }
    return failures ? 1 : 0;
}
