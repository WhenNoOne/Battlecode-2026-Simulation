#include "bc/mapfile.hpp"

#include <fstream>
#include <map>
#include <random>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace bc {

namespace {

// row = index / (width+1), col = index % (width+1).
// Even row 2k (k in 0..height): the north edge of tile row (k % height).
// Odd row 2k+1 (k in 0..height-1): the west edge of tile row k.
// col is taken mod width either way (the last column of every row is the
// wraparound-redundant duplicate of column 0, per the spec's row length of
// width+1).
struct DecodedEdge {
    bool horiz;  // true = north edge of (x,y), false = west edge of (x,y)
    int x, y;
};

DecodedEdge decode_edge_index(int index, int width, int height) {
    int row = index / (width + 1);
    int col = index % (width + 1);
    int x = col % width;
    if (row % 2 == 0) {
        int k = row / 2;
        return {true, x, k % height};
    } else {
        int k = (row - 1) / 2;
        return {false, x, k};
    }
}

int encode_edge_index(bool horiz, int x, int y, int width) {
    int row = horiz ? 2 * y : 2 * y + 1;
    return row * (width + 1) + x;
}

}  // namespace

GameState load_map_file(const std::string& path) {
    std::ifstream f(path);
    if (!f) throw std::runtime_error("cannot open map file: " + path);

    GameState gs;
    int width = -1, height = -1;
    int tile_count = -1, edge_count = -1, dragon_count = -1;
    int tiles_seen = 0, edges_seen = 0, dragons_seen = 0;
    std::map<int, std::vector<int>> portal_edges;  // portal id -> edge indices sharing it

    std::string line;
    int lineno = 0;
    bool grids_ready = false;
    auto ensure_grids = [&] {
        if (grids_ready) return;
        if (width < 0 || height < 0) throw std::runtime_error(path + ": MAP must come first");
        gs.width = width;
        gs.height = height;
        gs.horiz_edges.assign(height, std::vector<Edge>(width));
        gs.vert_edges.assign(height, std::vector<Edge>(width));
        gs.group_id.assign(height, std::vector<int>(width, -1));
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) {
                GameState::Group g;
                g.members = {Pos{x, y}};  // never-spawns until a TILE line overrides it
                gs.group_id[y][x] = static_cast<int>(gs.groups.size());
                gs.groups.push_back(g);
            }
        grids_ready = true;
    };

    while (std::getline(f, line)) {
        ++lineno;
        std::istringstream ss(line);
        std::string kw;
        if (!(ss >> kw)) continue;

        if (kw == "MAP") {
            ss >> width >> height;
        } else if (kw == "MAP_NAME") {
            // cosmetic only; nothing to store in GameState
        } else if (kw == "SYMMETRY") {
            std::string s;
            ss >> s;  // informational: mirroring is already baked into the TILE/EDGE/DRAGON data
        } else if (kw == "TILE_COUNT") {
            ss >> tile_count;
        } else if (kw == "TILE") {
            ensure_grids();
            int x, y, mn, mx;
            ss >> x >> y >> mn >> mx;
            if (x < 0 || x >= width || y < 0 || y >= height)
                throw std::runtime_error(path + ": TILE out of bounds at line " + std::to_string(lineno));
            GameState::Group& g = gs.groups[gs.group_id[y][x]];
            g.min_gap = mn;
            g.max_gap = mx;
            ++tiles_seen;
        } else if (kw == "EDGE_COUNT") {
            ss >> edge_count;
        } else if (kw == "EDGE") {
            ensure_grids();
            int idx, kind, portal_id;
            ss >> idx >> kind >> portal_id;
            DecodedEdge de = decode_edge_index(idx, width, height);
            Edge e;
            if (kind == 0) e = Edge{EdgeType::EMPTY, -1};
            else if (kind == 1) e = Edge{EdgeType::KELP, -1};
            else if (kind == 2) e = Edge{EdgeType::PORTAL, portal_id};
            else throw std::runtime_error(path + ": bad EDGE kind at line " + std::to_string(lineno));
            if (de.horiz) gs.horiz_edges[de.y][de.x] = e;
            else gs.vert_edges[de.y][de.x] = e;
            if (kind == 2) portal_edges[portal_id].push_back(idx);
            ++edges_seen;
        } else if (kw == "DRAGON_COUNT") {
            ss >> dragon_count;
        } else if (kw == "DRAGON") {
            ensure_grids();
            int team, seg_count;
            ss >> team >> seg_count;
            if (seg_count < 2) throw std::runtime_error(path + ": dragon length < 2 at line " + std::to_string(lineno));
            Dragon d;
            d.id = dragons_seen;
            d.team = team == 0 ? Team::A : Team::B;
            for (int i = 0; i < seg_count; ++i) {
                int x, y;
                ss >> x >> y;
                if (x < 0 || x >= width || y < 0 || y >= height)
                    throw std::runtime_error(path + ": DRAGON segment out of bounds at line " + std::to_string(lineno));
                d.segments.push_back(Pos{x, y});
            }
            gs.dragons[d.id] = d;
            ++dragons_seen;
        } else {
            throw std::runtime_error(path + ": unknown directive '" + kw + "' at line " + std::to_string(lineno));
        }
    }

    ensure_grids();
    if (tile_count >= 0 && tiles_seen != tile_count)
        throw std::runtime_error(path + ": TILE_COUNT says " + std::to_string(tile_count) + " but found " +
                                  std::to_string(tiles_seen));
    if (edge_count >= 0 && edges_seen != edge_count)
        throw std::runtime_error(path + ": EDGE_COUNT says " + std::to_string(edge_count) + " but found " +
                                  std::to_string(edges_seen));
    if (dragon_count >= 0 && dragons_seen != dragon_count)
        throw std::runtime_error(path + ": DRAGON_COUNT says " + std::to_string(dragon_count) + " but found " +
                                  std::to_string(dragons_seen));
    if (dragons_seen < 2) throw std::runtime_error(path + ": need at least 2 DRAGON lines");

    for (auto& [id, idxs] : portal_edges)
        if (idxs.size() != 2)
            throw std::runtime_error(path + ": portal id " + std::to_string(id) + " must have exactly 2 edges");
    for (auto& [id, idxs] : portal_edges) {
        DecodedEdge a = decode_edge_index(idxs[0], width, height);
        DecodedEdge b = decode_edge_index(idxs[1], width, height);
        auto cell = [&](const DecodedEdge& d) -> GameState::EdgeCell {
            return d.horiz ? GameState::EdgeCell{0, d.x, d.y} : GameState::EdgeCell{1, d.x, d.y};
        };
        if (a.horiz != b.horiz)
            throw std::runtime_error(path + ": portal id " + std::to_string(id) + " has mismatched orientation");
        gs.portal_partner[cell(a)] = cell(b);
        gs.portal_partner[cell(b)] = cell(a);
    }

    gs.next_id = dragons_seen;
    gs.rebuild_occupancy();

    std::random_device rd;
    gs.rng.seed(rd());
    for (auto& g : gs.groups)
        g.countdown = (g.max_gap > 0) ? std::uniform_int_distribution<int>(g.min_gap, g.max_gap)(gs.rng) : -1;

    return gs;
}

void save_map_file(const GameState& gs, const std::string& path, const std::string& map_name) {
    std::ofstream f(path);
    if (!f) throw std::runtime_error("cannot write map file: " + path);

    f << "MAP " << gs.width << " " << gs.height << "\n";
    if (!map_name.empty()) f << "MAP_NAME " << map_name << "\n";

    int tile_count = 0;
    std::ostringstream tiles;
    for (int y = 0; y < gs.height; ++y)
        for (int x = 0; x < gs.width; ++x) {
            const GameState::Group& g = gs.groups[gs.group_id[y][x]];
            if (g.max_gap > 0) {
                tiles << "TILE " << x << " " << y << " " << g.min_gap << " " << g.max_gap << "\n";
                ++tile_count;
            }
        }
    f << "TILE_COUNT " << tile_count << "\n" << tiles.str();

    int edge_count = 0;
    std::ostringstream edges;
    for (int y = 0; y < gs.height; ++y)
        for (int x = 0; x < gs.width; ++x) {
            const Edge& n = gs.horiz_edges[y][x];
            if (n.type != EdgeType::EMPTY) {
                int idx = encode_edge_index(true, x, y, gs.width);
                int kind = n.type == EdgeType::KELP ? 1 : 2;
                edges << "EDGE " << idx << " " << kind << " " << n.portal_id << "\n";
                ++edge_count;
            }
            const Edge& w = gs.vert_edges[y][x];
            if (w.type != EdgeType::EMPTY) {
                int idx = encode_edge_index(false, x, y, gs.width);
                int kind = w.type == EdgeType::KELP ? 1 : 2;
                edges << "EDGE " << idx << " " << kind << " " << w.portal_id << "\n";
                ++edge_count;
            }
        }
    f << "EDGE_COUNT " << edge_count << "\n" << edges.str();

    f << "DRAGON_COUNT " << gs.dragons.size() << "\n";
    for (const auto& [id, d] : gs.dragons) {
        f << "DRAGON " << (d.team == Team::A ? 0 : 1) << " " << d.length();
        for (Pos p : d.segments) f << " " << p.x << " " << p.y;
        f << "\n";
    }
}

}  // namespace bc
