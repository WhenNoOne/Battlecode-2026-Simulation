#include <cstdlib>
#include <cstring>
#include <sstream>
#include <vector>

#include "bc/evolution.hpp"
#include "bc/policy.hpp"

using namespace bc;

namespace {

std::vector<int> parse_int_list(const std::string& s) {
    std::vector<int> out;
    std::stringstream ss(s);
    std::string tok;
    while (std::getline(ss, tok, ',')) out.push_back(std::atoi(tok.c_str()));
    return out;
}

void print_help() {
    std::printf(
        "battlecode-train: evolutionary training for the vision-based movement policy\n\n"
        "Population / selection:\n"
        "  --population N          genomes per generation (default 24)\n"
        "  --matches N              matches per genome, averaged (default 3)\n"
        "  --generations N          total generations to run (default 50)\n"
        "  --mutation-sigma F       mutation strength: stddev of noise added to weights (default 0.15)\n"
        "  --mutation-rate F        fraction of weights perturbed per mutation, 0..1 (default 1.0)\n"
        "  --elite N                top achievers kept in the breeding pool (default 3)\n"
        "  --random-low N           extra random low achievers added to the pool (default 1)\n"
        "  --self-play-frac F       fraction of each genome's matches played against itself\n"
        "                           rather than the fixed reference opponent, 0..1 (default 0.5)\n"
        "  --flock-frac F           fraction of each genome's matches played against the competition bot\n"
        "                           (src/flock/, the same bot bin/battlecode uses), 0..1 (default 0.25, 0 = off).\n"
        "                           It is a search bot and much slower than a network opponent.\n"
        "  --hidden L1,L2,...       hidden layer sizes (default 64,32)\n\n"
        "Reward shaping:\n"
        "  --reward-win F           default 200\n"
        "  --reward-loss F          default -100\n"
        "  --reward-death F         default -30 (applied per dragon death)\n"
        "  --reward-pearl F         default 5, multiplies net team length gained by the end\n"
        "  --reward-pearl-eaten F   default 40, per pearl eaten (counted as it happens)\n"
        "  --reward-explore F       default 0.5, per distinct tile the team's heads visit\n"
        "  --reward-revisit F       default -0.3, per round a head re-enters a tile it visited recently (anti-spinning)\n"
        "  --revisit-window N       default 25, how many rounds back counts as 'recently'\n"
        "  --reward-survive F       default 0.1, per round survived (keep small, see evolution.hpp)\n\n"
        "Map / match:\n"
        "  --map-file PATH          load a fixed map (see include/bc/mapfile.hpp for the format)\n"
        "                           instead of the built-in procedural generator\n"
        "  --width W --height H --symmetry x|y|xy   procedural-map options (used if no --map-file)\n"
        "  --max-rounds N           per-match round cap (default 100; the real game is 500). A match cut short by the cap is\n"
        "                           judged by the official tiebreaks (longer queen, longest dragon, total length)\n\n"
        "Misc:\n"
        "  --seed N                 base RNG seed (default 12345)\n"
        "  --no-shield              turn OFF the rule-based safety filter (default ON: never steps into\n"
        "                           visible kelp/dragons, never sprints beyond what it can afford/see)\n"
        "  --memory / --no-memory   give each dragon a memory of its own past (dead-reckoned location, visited\n"
        "                           tiles, pearls seen earlier, last enemy encounter) as extra network inputs\n"
        "                           (default ON; a resumed checkpoint keeps whatever it was trained with)\n"
        "  --threads N              worker threads for parallel matches (default: all cores)\n"
        "  --checkpoint PATH        resume/checkpoint file (default bc_checkpoint.txt)\n"
        "  --output PATH            final trained-matrix file (default bc_trained_matrix.txt)\n"
        "  --fresh                  ignore any existing checkpoint and start over\n");
}

}  // namespace

int main(int argc, char** argv) {
    EvoConfig cfg;
    bool fresh = false;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--population") cfg.population = std::atoi(next());
        else if (a == "--matches") cfg.matches_per_genome = std::atoi(next());
        else if (a == "--generations") cfg.generations = std::atoi(next());
        else if (a == "--mutation-sigma") cfg.mutation_sigma = std::atof(next());
        else if (a == "--mutation-rate") cfg.mutation_rate = std::atof(next());
        else if (a == "--elite") cfg.elite_count = std::atoi(next());
        else if (a == "--random-low") cfg.random_low_count = std::atoi(next());
        else if (a == "--self-play-frac") cfg.self_play_frac = std::atof(next());
        else if (a == "--flock-frac") cfg.flock_frac = std::atof(next());
        else if (a == "--hidden") cfg.hidden_layers = parse_int_list(next());
        else if (a == "--reward-win") cfg.reward.win = std::atof(next());
        else if (a == "--reward-loss") cfg.reward.loss = std::atof(next());
        else if (a == "--reward-death") cfg.reward.death = std::atof(next());
        else if (a == "--reward-pearl") cfg.reward.pearl_growth = std::atof(next());
        else if (a == "--reward-pearl-eaten") cfg.reward.pearl_eaten = std::atof(next());
        else if (a == "--reward-explore") cfg.reward.explore = std::atof(next());
        else if (a == "--reward-revisit") cfg.reward.revisit = std::atof(next());
        else if (a == "--revisit-window") cfg.reward.revisit_window = std::atoi(next());
        else if (a == "--reward-survive") cfg.reward.survive = std::atof(next());
        else if (a == "--map-file") cfg.map_file = next();
        else if (a == "--width") cfg.map_opts.width = std::atoi(next());
        else if (a == "--height") cfg.map_opts.height = std::atoi(next());
        else if (a == "--symmetry") { std::string s = next(); cfg.map_opts.symmetry = (s == "xy") ? 'b' : s[0]; }
        else if (a == "--max-rounds") cfg.max_rounds = std::atoi(next());
        else if (a == "--seed") cfg.seed = static_cast<unsigned>(std::atoi(next()));
        else if (a == "--no-shield") g_safety_shield = false;
        else if (a == "--no-memory") g_use_memory = false;
        else if (a == "--memory") g_use_memory = true;
        else if (a == "--threads") cfg.threads = std::atoi(next());
        else if (a == "--checkpoint") cfg.checkpoint_path = next();
        else if (a == "--output") cfg.output_path = next();
        else if (a == "--fresh") fresh = true;
        else if (a == "--help" || a == "-h") { print_help(); return 0; }
        else { std::fprintf(stderr, "unknown flag: %s (see --help)\n", a.c_str()); return 1; }
    }

    EvolutionTrainer trainer(cfg);
    try {
        if (fresh) {
            std::remove(cfg.checkpoint_path.c_str());
            std::printf("Starting fresh (ignoring any existing checkpoint).\n");
        } else {
            trainer.try_resume();
        }
        trainer.run();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    return 0;
}
