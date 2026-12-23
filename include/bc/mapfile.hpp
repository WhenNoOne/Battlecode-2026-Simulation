#pragma once
#include <string>

#include "bc/state.hpp"

namespace bc {

// The official UNSW Battlecode .map format (https://game.battlecode.au/docs/map-files):
//
//   MAP width height
//   MAP_NAME name              # optional
//   SYMMETRY x|y|xy            # optional
//   TILE_COUNT n
//   TILE x y minGap maxGap     # x n; tiles not listed never spawn pearls
//   EDGE_COUNT n
//   EDGE index kind portalId   # x n; kind 0=open 1=kelp(portalId -1) 2=portal(shared id, 2 edges)
//   DRAGON_COUNT n
//   DRAGON team segCount x y x y ...   # x n; team 0=A 1=B; head first
//
// Edge indexing: rows of horizontal edges (a tile row's north side) alternate
// with rows of vertical edges (its west side), each row width+1 long, index
// running to (2*height+1)*(width+1). See load_map_file()/save_map_file() for
// the exact row/column -> (x,y,direction) mapping.
GameState load_map_file(const std::string& path);
void save_map_file(const GameState& gs, const std::string& path, const std::string& map_name = "");

}  // namespace bc

