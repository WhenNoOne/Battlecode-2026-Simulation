#pragma once
#include <cmath>
#include <cstdint>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace bc {

// A plain MLP whose weights live in one flat vector<float> "genome". Kept as
// free functions over that flat buffer (rather than a class owning Matrix
// objects) so a population of genomes is just vector<vector<float>> -- cheap
// to copy, mutate, and serialize.
struct NetArch {
    std::vector<int> sizes;  // e.g. {input, hidden1, hidden2, output}

    size_t param_count() const {
        size_t n = 0;
        for (size_t i = 1; i < sizes.size(); ++i)
            n += static_cast<size_t>(sizes[i - 1]) * sizes[i] + sizes[i];  // weights + biases
        return n;
    }

    std::string to_string() const {
        std::string s;
        for (size_t i = 0; i < sizes.size(); ++i) {
            if (i) s += ",";
            s += std::to_string(sizes[i]);
        }
        return s;
    }
};

inline float activation(float x) { return std::tanh(x); }

// Runs the network on `input` (arch.sizes.front() floats), writes
// arch.sizes.back() floats to `output`. Hidden layers use tanh; the output
// layer is left as raw scores (caller does argmax / thresholding).
inline void forward(const NetArch& arch, const float* weights, const float* input, float* output) {
    static thread_local std::vector<float> bufA, bufB;
    size_t max_w = 0;
    for (int s : arch.sizes) max_w = std::max(max_w, static_cast<size_t>(s));
    bufA.resize(max_w);  // resize only -- every element gets fully overwritten below before
    bufB.resize(max_w);  // being read, so zero-filling here on every call (millions of times
                          // over a training run) was pure wasted work; this was a real hot spot.

    const float* cur = input;
    std::vector<float>* cur_buf = nullptr;  // input isn't owned by us
    std::vector<float>* next_buf = &bufA;
    const float* w = weights;

    for (size_t layer = 1; layer < arch.sizes.size(); ++layer) {
        int in_n = arch.sizes[layer - 1];
        int out_n = arch.sizes[layer];
        bool is_last = (layer + 1 == arch.sizes.size());
        for (int j = 0; j < out_n; ++j) {
            float acc = w[static_cast<size_t>(in_n) * out_n + j];  // bias (stored after the weight block)
            for (int i = 0; i < in_n; ++i) acc += cur[i] * w[static_cast<size_t>(i) * out_n + j];
            (*next_buf)[j] = is_last ? acc : activation(acc);
        }
        w += static_cast<size_t>(in_n) * out_n + out_n;
        cur = next_buf->data();
        cur_buf = next_buf;
        next_buf = (next_buf == &bufA) ? &bufB : &bufA;
    }
    int out_n = arch.sizes.back();
    for (int j = 0; j < out_n; ++j) output[j] = cur_buf ? (*cur_buf)[j] : input[j];
}

inline std::vector<float> random_genome(const NetArch& arch, std::mt19937& rng) {
    size_t n = arch.param_count();
    std::vector<float> g(n);
    // Roughly Xavier/Glorot-scaled init so early forward passes aren't saturated.
    size_t idx = 0;
    for (size_t layer = 1; layer < arch.sizes.size(); ++layer) {
        int in_n = arch.sizes[layer - 1], out_n = arch.sizes[layer];
        float scale = std::sqrt(2.0f / static_cast<float>(in_n + out_n));
        std::normal_distribution<float> d(0.0f, scale);
        for (int i = 0; i < in_n * out_n; ++i) g[idx++] = d(rng);
        for (int j = 0; j < out_n; ++j) g[idx++] = 0.0f;  // biases start at zero
    }
    return g;
}

inline void mutate(std::vector<float>& genome, double sigma, double rate, std::mt19937& rng) {
    std::normal_distribution<float> noise(0.0f, static_cast<float>(sigma));
    std::uniform_real_distribution<double> coin(0.0, 1.0);
    for (float& w : genome)
        if (coin(rng) < rate) w += noise(rng);
}

// ---- plain-text I/O: one file per genome, human-readable, easy to inspect ----

inline void save_genome_text(const std::string& path, const NetArch& arch, const std::vector<float>& g,
                              int generation, double fitness) {
    std::ofstream f(path);
    if (!f) throw std::runtime_error("cannot write " + path);
    f << "# battlecode-sim trained network\n";
    f << "ARCH " << arch.to_string() << "\n";
    f << "GENERATION " << generation << "\n";
    f << "FITNESS " << fitness << "\n";
    f << "WEIGHTS " << g.size() << "\n";
    f.precision(9);
    for (float w : g) f << w << "\n";
}

struct LoadedGenome {
    NetArch arch;
    std::vector<float> weights;
    int generation = 0;
    double fitness = 0.0;
};

inline LoadedGenome load_genome_text(const std::string& path) {
    std::ifstream f(path);
    if (!f) throw std::runtime_error("cannot read " + path);
    LoadedGenome out;
    std::string tok;
    while (f >> tok) {
        if (tok == "#") {
            std::string rest;
            std::getline(f, rest);
        } else if (tok == "ARCH") {
            std::string line;
            std::getline(f, line);
            out.arch.sizes.clear();
            size_t pos = 0;
            while (pos < line.size()) {
                while (pos < line.size() && (line[pos] == ',' || line[pos] == ' ')) ++pos;
                size_t start = pos;
                while (pos < line.size() && line[pos] != ',') ++pos;
                if (pos > start) out.arch.sizes.push_back(std::atoi(line.substr(start, pos - start).c_str()));
            }
        } else if (tok == "GENERATION") {
            f >> out.generation;
        } else if (tok == "FITNESS") {
            f >> out.fitness;
        } else if (tok == "WEIGHTS") {
            size_t n;
            f >> n;
            out.weights.resize(n);
            for (size_t i = 0; i < n; ++i) f >> out.weights[i];
        }
    }
    if (out.weights.size() != out.arch.param_count())
        throw std::runtime_error(path + ": weight count doesn't match ARCH");
    return out;
}

}  // namespace bc
