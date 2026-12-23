// Win/loss/draw rules, checked against https://game.battlecode.au/docs/structure :
// elimination ends the game at once (both eliminated in the same round = draw); otherwise after round
// 500: longer queen (dead queen = 0), then longest living dragon, then total length, then a draw.
#include <cstdio>

#include "bc/engine.hpp"
#include "bc/policy.hpp"

using namespace bc;

namespace {

struct Spec { int id; Team team; int len; bool alive = true; };

GameState make(std::initializer_list<Spec> dragons, int round) {
    GameState gs;
    gs.width = gs.height = 40;
    gs.round_num = round;
    int row = 0;
    for (const Spec& s : dragons) {
        Dragon d;
        d.id = s.id;
        d.team = s.team;
        d.alive = s.alive;
        for (int i = 0; i < s.len; ++i) d.segments.push_back(Pos{i, row});
        ++row;
        gs.dragons[s.id] = d;
    }
    return gs;
}

int failures = 0;
void expect(const char* name, GameState gs, bool over, int winner /* 0=A 1=B -1=draw/none */) {
    check_game_over(gs);
    int got = gs.winner ? static_cast<int>(*gs.winner) : -1;
    bool ok = gs.over == over && (!over || got == winner);
    std::printf("%-58s %s\n", name, ok ? "ok" : "FAIL");
    if (!ok) ++failures;
}

}  // namespace

int main() {
    const Team A = Team::A, B = Team::B;
    expect("B has no dragons left -> A wins immediately", make({{0, A, 5}, {1, B, 9, false}}, 40), true, 0);
    expect("both teams eliminated the same round -> draw", make({{0, A, 5, false}, {1, B, 5, false}}, 40), true, -1);
    expect("both alive before round 500 -> game continues", make({{0, A, 5}, {1, B, 9}}, 499), false, -1);
    expect("round 500: longer queen wins even if other dragons are bigger",
           make({{0, A, 6}, {1, B, 5}, {2, B, 30}}, 500), true, 0);
    expect("round 500: dead queen loses to a living queen",
           make({{0, A, 3, false}, {2, A, 40}, {1, B, 3}}, 500), true, 1);
    expect("round 500: queens tied -> longest living dragon",
           make({{0, A, 5}, {1, B, 5}, {2, B, 12}, {3, A, 9}}, 500), true, 1);
    expect("round 500: queens + longest tied -> greatest total length",
           make({{0, A, 5}, {1, B, 5}, {2, A, 7}, {3, A, 2}, {4, B, 7}}, 500), true, 0);
    expect("round 500: everything tied -> draw", make({{0, A, 5}, {1, B, 5}}, 500), true, -1);
    expect("round 500: both queens dead (0 vs 0) -> longest dragon",
           make({{0, A, 4, false}, {1, B, 4, false}, {2, A, 6}, {3, B, 8}}, 500), true, 1);

    // training cut-off path: same tiebreaks on demand, before round 500
    GameState gs = make({{0, A, 4}, {1, B, 7}, {2, A, 30}}, 100);
    resolve_by_tiebreak(gs);
    bool ok = gs.over && gs.winner && *gs.winner == B;
    std::printf("%-58s %s\n", "cut-off at round 100: longer queen (B) wins", ok ? "ok" : "FAIL");
    if (!ok) ++failures;

    // split sizes: least = 2, most = length-2, between = something in [2, length-2], never illegal
    auto chk = [&](const char* name, bool ok) { std::printf("%-58s %s\n", name, ok ? "ok" : "FAIL"); if (!ok) ++failures; };
    chk("split: 'least' wins -> child 2", split_amount_from_scores(20, 1, 0, 0) == 2);
    chk("split: 'most' wins -> child length-2", split_amount_from_scores(20, 0, 0, 1) == 18);
    chk("split: 'between' with equal least/most -> middle (10)", split_amount_from_scores(20, -1, 1, -1) == 10);
    chk("split: 'between' leaning most -> larger than middle", split_amount_from_scores(20, -2, 1, 0) > 10);
    chk("split: 'between' leaning least -> smaller than middle", split_amount_from_scores(20, 0, 1, -2) < 10);
    bool legal = true;
    for (int L = 4; L <= 64; ++L)
        for (float a : {-3.f, 0.f, 3.f}) for (float b : {-3.f, 0.f, 3.f}) for (float c : {-3.f, 0.f, 3.f}) {
            int n = split_amount_from_scores(L, a, b, c);
            if (n < 2 || L - n < 2) legal = false;
        }
    chk("split: always legal (child >= 2 and parent keeps >= 2)", legal);
    return failures ? 1 : 0;
}
