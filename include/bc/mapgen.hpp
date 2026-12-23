#pragma once
#include <string>

#include "bc/state.hpp"

namespace bc {

struct MapGenOptions {
    int width = 24;
    int height = 24;
    char symmetry = 0;  // 'x', 'y', 'xy', or 0 to pick randomly
    double kelp_density = 0.06;
    int portal_pairs = 2;
    // Pearl spawning. Only a fraction of tiles ever spawn pearls (the rest have max_gap 0).
    double pearl_density = 0.12;   // fraction of tiles that can spawn
    char pearl_mode = 'm';         // 'c' clustered zones, 's' scattered tiles, 'm' mixed
    int min_gap_lo = 15, min_gap_hi = 40;
    int max_gap_lo = 40, max_gap_hi = 100;
    double gap_scale = 1.0;        // multiplies all gaps (>1 = slower pearls)
    int dragon_length = 4;
    unsigned seed = 0;  // 0 -> random device seed
};

GameState generate_symmetric_map(const MapGenOptions& opt);

}  // namespace bc
