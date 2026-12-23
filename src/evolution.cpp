#include "bc/evolution.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <fstream>
#include <numeric>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <unordered_set>

#include "bc/engine.hpp"
#include "bc/flock_bot.hpp"
#include "bc/mapfile.hpp"
#include "bc/policy.hpp"

namespace bc {

EvolutionTrainer::EvolutionTrainer(EvoConfig cfg) : cfg_(std::move(cfg)), master_rng_(cfg_.seed) {
    arch_ = default_arch(cfg_.hidden_layers);
}

void EvolutionTrainer::init_population() {
    population_.clear();
    population_.reserve(cfg_.population);
    for (int i = 0; i < cfg_.population; ++i) population_.push_back(Genome{random_genome(arch_, master_rng_), 0.0});
    training_opponent_ = Genome{random_genome(arch_, master_rng_), 0.0};
    generation_ = 0;
}

// One game with the candidate playing `side`. Reward is computed from the candidate's team's point of view.
static double play_one_side(const NetArch& arch, const EvoConfig& cfg, const Genome& candidate, const Genome& opponent,
                            const GameState& template_map, unsigned match_seed, Team side, bool vs_flock,
                            int* outcome) {
    GameState gs = template_map;  // cheap copy of a map already built once this generation
    gs.rng.seed(match_seed * 2654435761u + 1);

    // dragon 0 (Team A) / dragon 1 (Team B) by construction of both
    // generate_symmetric_map() and load_map_file().
    MemoryBank bank;  // per-dragon memories for this one game (ids are unique across both teams)
    FlockBot flock;   // only used when the opponent is the competition bot
    ControllerFn ctrl = [&](const GameState& state, int id) -> Action {
        const Dragon& d = state.dragons.at(id);
        if (vs_flock && d.team != side) return flock.act(state, id);
        const Genome& g = (d.team == side) ? candidate : opponent;
        return policy_action(arch, g.weights.data(), state, id, &bank);
    };

    auto team_length = [&](Team t) {
        int total = 0;
        for (auto& [id, d] : gs.dragons)
            if (d.alive && d.team == t) total += d.length();
        return total;
    };
    int initial_len = team_length(side);

    double reward = 0.0;
    int rounds = 0;
    std::unordered_set<Pos, PosHash> visited;  // distinct tiles any head of `side` has occupied
    std::unordered_map<long long, int> last_seen;  // (dragon id, tile) -> last round that dragon's head was there
    auto tile_key = [&](int id, Pos p) { return static_cast<long long>(id) * 4096 + p.y * 64 + p.x; };
    auto note_visits = [&](int round) {
        for (auto& [id, d] : gs.dragons) {
            if (!d.alive || d.team != side) continue;
            visited.insert(d.head());
            long long key = tile_key(id, d.head());
            auto it = last_seen.find(key);
            if (round > 0 && it != last_seen.end() && round - it->second <= cfg.reward.revisit_window)
                reward += cfg.reward.revisit;  // circling back over its own recent path
            last_seen[key] = round;
        }
    };
    note_visits(0);
    visited.clear();  // the starting tiles don't count as exploring
    while (!gs.over && rounds < cfg.max_rounds) {
        RoundLog log = step_round(gs, ctrl);
        ++rounds;
        reward += cfg.reward.survive;
        for (const auto& t : log.turns) {
            if (t.died && t.team == side) reward += cfg.reward.death;
            if (t.team == side && t.pentalty != 0.0) reward += t.pentalty;
            if (t.team == side) reward += cfg.reward.pearl_eaten * t.pearls_eaten;
        }
        note_visits(rounds);
    }
    // Cut short by --max-rounds: judge it as the real game would at its end (queen length, then
    // longest dragon, then total length) so win/loss rewards reflect who is actually ahead.
    if (!gs.over) resolve_by_tiebreak(gs);
    reward += cfg.reward.explore * static_cast<double>(visited.size());

    int growth = std::max(0, team_length(side) - initial_len);
    reward += cfg.reward.pearl_growth * growth;
    if (gs.winner) reward += (*gs.winner == side) ? cfg.reward.win : cfg.reward.loss;
    if (outcome) *outcome = !gs.winner ? 0 : (*gs.winner == side ? 1 : -1);
    return reward;
}

// Each match is played twice on the same map, once as Team A and once as Team B
// (teams swapped), and the two rewards are averaged. Without this, a genome could
// "win" by being safe as Team A but suiciding when it plays Team B (see README).
double EvolutionTrainer::play_match(const Genome& candidate, const Genome& opponent, const GameState& template_map,
                                     unsigned match_seed, bool opponent_is_flock, int* wins, int* losses) const {
    int oa = 0, ob = 0;
    double a = play_one_side(arch_, cfg_, candidate, opponent, template_map, match_seed, Team::A, opponent_is_flock, &oa);
    double b = play_one_side(arch_, cfg_, candidate, opponent, template_map, match_seed, Team::B, opponent_is_flock, &ob);
    if (wins) *wins = (oa > 0) + (ob > 0);
    if (losses) *losses = (oa < 0) + (ob < 0);
    return 0.5 * (a + b);
}

void EvolutionTrainer::evaluate_generation() {
    int pop = static_cast<int>(population_.size());
    int matches = cfg_.matches_per_genome;
    int total_jobs = pop * matches;
    unsigned nthreads = cfg_.threads > 0 ? static_cast<unsigned>(cfg_.threads)
                                         : std::max(1u, std::thread::hardware_concurrency());
    nthreads = std::min<unsigned>(nthreads, static_cast<unsigned>(std::max(1, total_jobs)));

    std::vector<std::vector<double>> partial(nthreads, std::vector<double>(pop, 0.0));
    std::atomic<int> next_job{0};

    // Same match index -> same map seed across every genome this generation,
    // so all candidates this generation are judged on the same set of maps.
    unsigned gen_seed_base = cfg_.seed + static_cast<unsigned>(generation_) * 1000003u;

    // Build each generation's `matches` maps ONCE up front instead of once per
    // (genome, match) pair. This was the single biggest cost in training: with
    // a population of 40, the old code regenerated the identical map (same
    // seed) 40 times over for every match slot. Map generation involves
    // rejection-sampling loops over the whole grid for kelp/portals/pearl
    // zones, so this was pure wasted work multiplied by population size.
    std::vector<GameState> templates(matches);
    for (int mi = 0; mi < matches; ++mi) {
        unsigned match_seed = gen_seed_base + static_cast<unsigned>(mi) * 97u + 1u;
        if (!cfg_.map_file.empty()) {
            templates[mi] = load_map_file(cfg_.map_file);
        } else {
            MapGenOptions opt = cfg_.map_opts;
            opt.seed = match_seed;
            templates[mi] = generate_symmetric_map(opt);
        }
    }

    int self_play_matches = static_cast<int>(std::lround(matches * cfg_.self_play_frac));
    self_play_matches = std::max(0, std::min(matches, self_play_matches));

    // Match slots are assigned by index so every genome faces the same mix: first the self-play
    // slots, then the competition-bot slots, then the reference-network slots.
    int flock_matches = 0;
    if (cfg_.flock_frac > 0.0) {
        flock_matches = static_cast<int>(std::lround(matches * cfg_.flock_frac));
        flock_matches = std::max(1, flock_matches);  // a nonzero fraction always gets at least one slot
        flock_matches = std::min(flock_matches, matches - self_play_matches);
    }
    std::atomic<int> f_wins{0}, f_losses{0}, f_games{0};

    auto worker = [&](unsigned tid) {
        int job;
        while ((job = next_job.fetch_add(1)) < total_jobs) {
            int gi = job / matches;
            int mi = job % matches;
            unsigned match_seed = gen_seed_base + static_cast<unsigned>(mi) * 97u + 1u;
            // The first `self_play_matches` of each genome's matches are literal
            // self-play (against a copy of its own current weights); the rest
            // are against the fixed reference opponent (last generation's
            // champion), so every genome is judged on both fronts each generation.
            bool vs_flock = mi >= self_play_matches && mi < self_play_matches + flock_matches;
            const Genome& opp = (mi < self_play_matches) ? population_[gi] : training_opponent_;
            int w = 0, l = 0;
            double r = play_match(population_[gi], opp, templates[mi], match_seed, vs_flock, &w, &l);
            if (vs_flock) { f_wins += w; f_losses += l; f_games += 2; }
            partial[tid][gi] += r;
        }
    };

    std::vector<std::thread> pool;
    for (unsigned t = 0; t < nthreads; ++t) pool.emplace_back(worker, t);
    for (auto& th : pool) th.join();

    flock_wins_ = f_wins;
    flock_losses_ = f_losses;
    flock_games_ = f_games;
    for (int gi = 0; gi < pop; ++gi) {
        double sum = 0.0;
        for (unsigned t = 0; t < nthreads; ++t) sum += partial[t][gi];
        population_[gi].fitness = sum / matches;  // average per-match reward
    }
}

Genome EvolutionTrainer::select_and_breed() {
    std::sort(population_.begin(), population_.end(),
              [](const Genome& a, const Genome& b) { return a.fitness > b.fitness; });
    Genome best = population_.front();

    int elite_n = std::min<int>(cfg_.elite_count, static_cast<int>(population_.size()));
    int low_n = std::min<int>(cfg_.random_low_count, static_cast<int>(population_.size()) - elite_n);
    std::vector<Genome*> pool;
    for (int i = 0; i < elite_n; ++i) pool.push_back(&population_[i]);
    if (low_n > 0) {
        std::vector<int> rest(population_.size() - elite_n);
        std::iota(rest.begin(), rest.end(), elite_n);
        std::shuffle(rest.begin(), rest.end(), master_rng_);
        for (int i = 0; i < low_n; ++i) pool.push_back(&population_[rest[i]]);
    }

    std::vector<Genome> next;
    next.reserve(population_.size());
    next.push_back(best);  // elitism: never lose the best found so far (in addition to your spec)
    std::uniform_int_distribution<int> pick(0, static_cast<int>(pool.size()) - 1);
    while (static_cast<int>(next.size()) < cfg_.population) {
        Genome child = *pool[pick(master_rng_)];
        mutate(child.weights, cfg_.mutation_sigma, cfg_.mutation_rate, master_rng_);
        child.fitness = 0.0;
        next.push_back(std::move(child));
    }

    population_ = std::move(next);
    training_opponent_ = best;
    ++generation_;
    return best;
}

void EvolutionTrainer::save_checkpoint() const {
    std::string tmp = cfg_.checkpoint_path + ".tmp";
    {
        std::ofstream f(tmp);
        if (!f) throw std::runtime_error("cannot write checkpoint: " + tmp);
        f << "GENERATION " << generation_ << "\n";
        f << "ARCH " << arch_.to_string() << "\n";
        f.precision(9);
        f << "TRAINING_OPPONENT " << training_opponent_.fitness << " " << training_opponent_.weights.size() << "\n";
        for (float w : training_opponent_.weights) f << w << "\n";
        f << "POPULATION " << population_.size() << "\n";
        for (const Genome& g : population_) {
            f << "GENOME " << g.fitness << " " << g.weights.size() << "\n";
            for (float w : g.weights) f << w << "\n";
        }
    }
    // Rename only happens after the file above is fully written and closed, so
    // the checkpoint on disk is always either the previous complete one or this
    // new complete one -- never a partially-written file.
    if (std::rename(tmp.c_str(), cfg_.checkpoint_path.c_str()) != 0)
        throw std::runtime_error("cannot finalize checkpoint (rename failed): " + cfg_.checkpoint_path);
}

bool EvolutionTrainer::load_checkpoint() {
    std::ifstream f(cfg_.checkpoint_path);
    if (!f) return false;
    std::string tok;
    f >> tok >> generation_;  // GENERATION <n>
    f >> tok;                 // ARCH
    std::string arch_line;
    std::getline(f, arch_line);
    // arch_ was already built from cfg_.hidden_layers; sanity-check it matches.
    NetArch loaded_arch;
    {
        size_t pos = 0;
        while (pos < arch_line.size()) {
            while (pos < arch_line.size() && (arch_line[pos] == ',' || arch_line[pos] == ' ')) ++pos;
            size_t start = pos;
            while (pos < arch_line.size() && arch_line[pos] != ',') ++pos;
            if (pos > start) loaded_arch.sizes.push_back(std::atoi(arch_line.substr(start, pos - start).c_str()));
        }
    }
    if (loaded_arch.sizes != arch_.sizes) {
        std::fprintf(stderr,
                     "warning: checkpoint architecture (%s) differs from configured architecture (%s); "
                     "using the checkpoint's so weights load correctly.\n",
                     loaded_arch.to_string().c_str(), arch_.to_string().c_str());
        arch_ = loaded_arch;
    }
    if (!loaded_arch.sizes.empty()) {
        int in = loaded_arch.sizes.front();
        if (in != Observation::BASE_SIZE && in != Observation::BASE_SIZE + Observation::MEM_FEATS) {
            throw std::runtime_error(
                "checkpoint's input layer size (" + std::to_string(in) +
                ") matches neither the memoryless (" + std::to_string(Observation::BASE_SIZE) +
                ") nor the memory-enabled (" + std::to_string(Observation::BASE_SIZE + Observation::MEM_FEATS) +
                ") observation encoding. It was trained under a different observation layout and its weights "
                "would be silently misinterpreted if loaded. Re-run with --fresh to start a new run under the "
                "current encoding.");
        }
        bool ckpt_mem = in != Observation::BASE_SIZE;
        if (ckpt_mem != g_use_memory) {
            std::fprintf(stderr, "note: checkpoint was trained %s memory; continuing %s memory to match it.\n",
                         ckpt_mem ? "with" : "without", ckpt_mem ? "with" : "without");
            g_use_memory = ckpt_mem;
        }
    }

    size_t n;
    f >> tok >> training_opponent_.fitness >> n;  // TRAINING_OPPONENT <fitness> <n>
    training_opponent_.weights.resize(n);
    for (size_t i = 0; i < n; ++i) f >> training_opponent_.weights[i];

    size_t pop_n;
    f >> tok >> pop_n;  // POPULATION <n>
    population_.clear();
    population_.reserve(pop_n);
    for (size_t g = 0; g < pop_n; ++g) {
        double fit;
        size_t wn;
        f >> tok >> fit >> wn;  // GENOME <fitness> <n>
        Genome genome;
        genome.fitness = fit;
        genome.weights.resize(wn);
        for (size_t i = 0; i < wn; ++i) f >> genome.weights[i];
        population_.push_back(std::move(genome));
    }
    if (!f) throw std::runtime_error("checkpoint file is truncated/corrupt: " + cfg_.checkpoint_path);
    return true;
}

bool EvolutionTrainer::try_resume() {
    if (load_checkpoint()) {
        std::printf("Resumed from checkpoint '%s' at generation %d.\n", cfg_.checkpoint_path.c_str(), generation_);
        std::fflush(stdout);
        return true;
    }
    return false;
}

void EvolutionTrainer::save_final_matrix(const Genome& best) const {
    save_genome_text(cfg_.output_path, arch_, best.weights, generation_, best.fitness);
}

std::string EvoConfig_log_path(const EvoConfig& cfg) { return cfg.checkpoint_path + ".fitness_log.csv"; }

void EvolutionTrainer::run() {
    bool fresh_log = population_.empty();
    if (population_.empty()) {
        init_population();
        save_checkpoint();  // establishes a valid resume point even before generation 0 finishes
    }
    std::string log_path = EvoConfig_log_path(cfg_);
    if (fresh_log) {
        std::ofstream lf(log_path);
        lf << "generation,best_fitness,avg_fitness\n";
    }

    Genome best = training_opponent_;
    if (generation_ >= cfg_.generations) {
        std::printf("Checkpoint already at generation %d (target %d); nothing to train, rewriting final matrix.\n",
                    generation_, cfg_.generations);
        std::fflush(stdout);
    }
    while (generation_ < cfg_.generations) {
        evaluate_generation();
        double best_fit = std::max_element(population_.begin(), population_.end(),
                                            [](const Genome& a, const Genome& b) { return a.fitness < b.fitness; })
                               ->fitness;
        double avg_fit = 0.0;
        for (auto& g : population_) avg_fit += g.fitness;
        avg_fit /= population_.size();
        std::printf("generation %d/%d: best fitness %.2f, avg %.2f", generation_ + 1, cfg_.generations, best_fit,
                    avg_fit);
        if (flock_games_ > 0)
            std::printf(" | vs flock bot (all genomes): %d won, %d lost, %d drawn of %d games", flock_wins_,
                        flock_losses_, flock_games_ - flock_wins_ - flock_losses_, flock_games_);
        std::printf("\n");
        std::fflush(stdout);
        {
            std::ofstream lf(log_path, std::ios::app);
            lf << (generation_ + 1) << "," << best_fit << "," << avg_fit << "\n";
        }

        best = select_and_breed();  // advances generation_, sets training_opponent_, rebuilds population_
        //save_checkpoint();          // safe boundary: population_ un-evaluated, everything else consistent
    }

    save_checkpoint();
    save_final_matrix(best);
    std::printf("Training complete. Final matrix written to '%s' (generation %d, fitness %.2f).\n",
                cfg_.output_path.c_str(), generation_, best.fitness);
    std::fflush(stdout);
}

}  // namespace bc
