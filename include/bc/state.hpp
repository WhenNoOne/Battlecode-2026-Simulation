#pragma once
#include <deque>
#include <map>
#include <optional>
#include <random>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "bc/types.hpp"

namespace bc {

struct Edge {
    EdgeType type = EdgeType::EMPTY;
    int portal_id = -1;  // valid when type == PORTAL
};

struct SonarEcho {
    int kelp = 0;
    int ally = 0;
    int ally_head = 0;
    int enemy = 0;
    int enemy_head = 0;
};

struct Dragon {
    int id = -1;
    int parent_id = -1;  // dragon this one was split from (-1 for starting dragons)
    Team team = Team::A;
    std::deque<Pos> segments;  // front = head, back = tail
    bool alive = true;
    DeathReason death_reason = DeathReason::NONE;

    std::vector<uint64_t> inbox;               // delivered at start of this dragon's turn
    std::optional<SonarEcho> pending_echo;      // computed after casting, shown next turn
    SonarEcho echo;                             // what's currently visible to the controller

    int length() const { return static_cast<int>(segments.size()); }
    Pos head() const { return segments.front(); }
    Pos tail() const { return segments.back(); }

    // direction from first body segment to head; requires length >= 2
    std::optional<Direction> facing(int width, int height) const {
        if (segments.size() < 2) return std::nullopt;
        return dir_from_delta(segments[0], segments[1], width, height);
    }

    // direction the tail points away from the body (2nd-to-last -> last)
    std::optional<Direction> tail_facing(int width, int height) const {
        if (segments.size() < 2) return std::nullopt;
        size_t n = segments.size();
        return dir_from_delta(segments[n - 1], segments[n - 2], width, height);
    }

  private:
    static std::optional<Direction> dir_from_delta(Pos a, Pos b, int width, int height) {
        int dx = a.x - b.x, dy = a.y - b.y;
        if (dx > width / 2) dx -= width; else if (dx < -width / 2) dx += width;
        if (dy > height / 2) dy -= height; else if (dy < -height / 2) dy += height;
        for (Direction d : ALL_DIRS) {
            int ddx, ddy;
            delta(d, ddx, ddy);
            if (ddx == dx && ddy == dy) return d;
        }
        return std::nullopt;
    }
};

// One occupant record for fast collision lookup.
struct Occupant {
    int dragon_id;
    int segment_index;  // 0 == head
};

struct GameState {
    int width = 0, height = 0;

    // horiz_edges[y][x] = the NORTH edge of tile (x,y) (== south edge of (x,y-1))
    // vert_edges[y][x]  = the WEST edge of tile (x,y)  (== east edge of (x-1,y))
    std::vector<std::vector<Edge>> horiz_edges;
    std::vector<std::vector<Edge>> vert_edges;

    // pearl-spawn groups: mirrored tiles under map symmetry share one countdown
    std::vector<std::vector<int>> group_id;  // [y][x] -> group index
    struct Group {
        std::vector<Pos> members;
        int min_gap = 0, max_gap = 0;
        int countdown = -1;  // -1 == never spawns (max_gap == 0)
    };
    std::vector<Group> groups;

    std::unordered_set<Pos, PosHash> pearls;

    // Portal registry: cell key -> partner cell key, where a cell is
    // (kind, x, y) with kind 0 = horiz_edges[y][x], kind 1 = vert_edges[y][x].
    struct EdgeCell {
        int kind, x, y;
        bool operator<(const EdgeCell& o) const {
            if (kind != o.kind) return kind < o.kind;
            if (x != o.x) return x < o.x;
            return y < o.y;
        }
    };
    std::map<EdgeCell, EdgeCell> portal_partner;

    std::map<int, Dragon> dragons;  // key == dragon id, sorted ascending
    int next_id = 0;
    int round_num = 0;
    bool over = false;
    std::optional<Team> winner;  // nullopt if draw or not yet over

    std::unordered_map<Pos, Occupant, PosHash> occupancy;

    // persistent RNG stream, seeded once at map generation, used thereafter for
    // pearl-countdown redraws so the whole game is reproducible from one seed.
    std::mt19937 rng;

    void rebuild_occupancy() {
        occupancy.clear();
        for (auto& [id, d] : dragons) {
            if (!d.alive) continue;
            for (size_t i = 0; i < d.segments.size(); ++i)
                occupancy[d.segments[i]] = Occupant{id, static_cast<int>(i)};
        }
    }

    std::vector<int> living_ids_sorted() const {
        std::vector<int> out;
        for (auto& [id, d] : dragons)
            if (d.alive) out.push_back(id);
        return out;  // std::map keeps ids ascending already
    }

    const Edge& get_edge(Pos p, Direction d) const {
        switch (d) {
            case Direction::NORTH: return horiz_edges[p.y][p.x];
            case Direction::SOUTH: return horiz_edges[(p.y + 1) % height][p.x];
            case Direction::WEST:  return vert_edges[p.y][p.x];
            default:                return vert_edges[p.y][(p.x + 1) % width];
        }
    }

    int pearl_time(Pos p) const {
        int gid = group_id[p.y][p.x];
        const Group& g = groups[gid];
        if (g.max_gap == 0) return -1;
        return g.countdown;
    }

    bool has_pearl(Pos p) const { return pearls.count(p) != 0; }

    const Occupant* occupant_at(Pos p) const {
        auto it = occupancy.find(p);
        return it == occupancy.end() ? nullptr : &it->second;
    }
};

}  // namespace bc
