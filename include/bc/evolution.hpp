#pragma once
#include <atomic>
#include <random>
#include <string>
#include <vector>

#include "bc/mapgen.hpp"
#include "bc/neuralnet.hpp"

namespace bc {

struct RewardConfig {
    double win = 200.0;           // major +: won the match
    double loss = -100.0;         // moderate -: lost the match
    double death = -30.0;         // minor -: any of your dragons died (per death)
    double pearl_growth = 5.0;    // minor +: per unit of net length gained (pearls eaten), clamped >= 0
    double pearl_eaten = 40.0;    // +: per pearl eaten, counted as it happens (not just net growth at the end)
    double explore = 0.5;         // +: per distinct tile the team's heads visit during the match
                                  //    (stops "spin on the spot" from being a good strategy)
    double revisit = -0.3;        // per round a head lands on a tile that SAME dragon's head was on within the
                                  // last `revisit_window` rounds. Makes circling/spinning on the spot a net
                                  // loss (a 2x2 loop pays this every single round) while still allowing
                                  // short doubling-back. Set 0 to disable.
    int revisit_window = 25;
    double survive = 0.1;         // +: per round the match lasts. Keep this SMALL: at 5/round the
                                  //    best strategy was to stay alive for 500 rounds (=2500 points).
};

struct EvoConfig {
    // network
    std::vector<int> hidden_layers = {64, 32};

    // population / selection (all user-settable per the request)
    int population = 24;
    int matches_per_genome = 3;
    int generations = 50;
    double mutation_sigma = 0.15;   // "how much it mutates"
    double mutation_rate = 1.0;     // fraction of weights perturbed per mutation
    int elite_count = 3;            // top N kept as the breeding pool's elite
    int random_low_count = 1;       // + this many random low achievers into the pool
    double self_play_frac = 0.5;    // fraction of each genome's matches played against ITSELF
                                     // (a fresh copy of its own current weights) rather than the
                                     // fixed reference opponent -- literal self-play, in addition
                                     // to evolving against last generation's champion.

    double flock_frac = 0.25;       // fraction of each genome's matches played against the competition bot
                                     // ("flock", src/flock/) instead of a network. 0 disables. Slower than
                                     // network opponents (the bot runs a real search), so keep it modest.

    // match/game settings
    int max_rounds = 100;
    MapGenOptions map_opts;   // used unless map_file is set
    std::string map_file;     // optional: load a fixed map instead of generating

    // misc
    unsigned seed = 12345;
    int threads = 0;  // 0 = std::thread::hardware_concurrency()
    RewardConfig reward;
    std::string checkpoint_path = "bc_checkpoint.txt";
    std::string output_path = "bc_trained_matrix.txt";
};

struct Genome {
    std::vector<float> weights;
    double fitness = 0.0;
};

// Runs (or resumes) a full evolutionary training session. See src/evolution.cpp
// for the generation loop, and README.md for the checkpoint/resume guarantee.
class EvolutionTrainer {
  public:
    explicit EvolutionTrainer(EvoConfig cfg);

    // Loads cfg.checkpoint_path if present. Returns true if resumed.
    bool try_resume();

    // Runs until cfg.generations total generations have been evaluated (i.e.
    // continues from wherever try_resume() left off), printing per-generation
    // progress, checkpointing after every generation, and writing the final
    // trained matrix to cfg.output_path when done.
    void run();

    int generation() const { return generation_; }
    const NetArch& arch() const { return arch_; }

  private:
    EvoConfig cfg_;
    NetArch arch_;
    std::vector<Genome> population_;
    Genome training_opponent_;
    int generation_ = 0;
    std::mt19937 master_rng_;

    void init_population();
    void evaluate_generation();  // fills population_[i].fitness, multi-threaded
    // opponent_is_flock: ignore `opponent` and play the competition bot instead. If `outcome` is given it
    // is filled with the candidate's result summed over both sides: +1 per win, -1 per loss, 0 per draw.
    double play_match(const Genome& candidate, const Genome& opponent, const GameState& template_map,
                       unsigned match_seed, bool opponent_is_flock = false, int* wins = nullptr,
                       int* losses = nullptr) const;
    int flock_wins_ = 0, flock_losses_ = 0, flock_games_ = 0;  // this generation, vs the competition bot
    Genome select_and_breed();   // returns this generation's best (before replacing population_)
    void save_checkpoint() const;
    bool load_checkpoint();
    void save_final_matrix(const Genome& best) const;
};

}  // namespace bc
