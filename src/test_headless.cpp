#include <iostream>
#include <random>

#include "bc/engine.hpp"
#include "bc/mapgen.hpp"

using namespace bc;

// A dumb random-legal-ish controller: tries a random direction; if that
// steps into kelp/occupied tile it just tries the others; falls back to
// whatever's left. Occasionally splits. This is ONLY for exercising the
// engine, not a real bot.
Action random_controller(const GameState& gs, int id, std::mt19937& rng) {
    const Dragon& dr = gs.dragons.at(id);
    std::vector<Direction> dirs = {Direction::NORTH, Direction::EAST, Direction::SOUTH, Direction::WEST};
    std::shuffle(dirs.begin(), dirs.end(), rng);

    std::uniform_real_distribution<double> unit(0.0, 1.0);
    if (dr.length() >= 6 && unit(rng) < 0.02) {
        Action a;
        a.type = ActionType::SPLIT;
        a.split_amount = dr.length() / 2;
        return a;
    }

    for (Direction d : dirs) {
        const Edge& e = gs.get_edge(dr.head(), d);
        if (e.type == EdgeType::KELP) continue;
        Pos dest = (e.type == EdgeType::PORTAL) ? dr.head() /*unused, just avoid self-check dup*/
                                                 : add_dir(dr.head(), d, gs.width, gs.height);
        bool self_hit = false;
        for (Pos s : dr.segments)
            if (e.type != EdgeType::PORTAL && s == dest) self_hit = true;
        if (self_hit) continue;
        Action a;
        a.type = ActionType::MOVE;
        a.steps = {d};
        return a;
    }
    // nothing safe found: move north anyway (will likely die, exercising death code)
    Action a;
    a.type = ActionType::MOVE;
    a.steps = {Direction::NORTH};
    return a;
}

int main() {
    std::mt19937 rng(42);
    int games = 20;
    int total_rounds = 0;
    for (int g = 0; g < games; ++g) {
        MapGenOptions opt;
        opt.width = 20;
        opt.height = 20;
        opt.seed = 1000 + g;
        GameState gs = generate_symmetric_map(opt);

        ControllerFn ctrl = [&](const GameState& state, int id) {
            return random_controller(state, id, rng);
        };

        int rounds = 0;
        while (!gs.over && rounds < 500) {
            step_round(gs, ctrl);
            ++rounds;
        }
        total_rounds += rounds;
        std::cout << "game " << g << ": ended after " << rounds << " rounds, over="
                  << gs.over << ", winner=";
        if (!gs.winner) std::cout << "draw/none";
        else std::cout << (*gs.winner == Team::A ? "A" : "B");
        std::cout << ", living A=";
        int la = 0, lb = 0;
        for (auto& [id, d] : gs.dragons) {
            if (!d.alive) continue;
            if (d.team == Team::A) ++la; else ++lb;
        }
        std::cout << la << " B=" << lb << "\n";
    }
    std::cout << "avg rounds: " << (double)total_rounds / games << "\n";
    return 0;
}
