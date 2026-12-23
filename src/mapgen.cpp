#include "bc/mapgen.hpp"

#include <algorithm>
#include <cmath>
#include <random>
#include <set>
#include <stdexcept>

namespace bc {

namespace {

// Per the official spec: SYMMETRY x mirrors top/bottom (flips the y axis),
// SYMMETRY y mirrors left/right (flips the x axis), SYMMETRY xy does both (180 deg).
Pos mirror_pos(Pos p, int width, int height, char sym) {
    switch (sym) {
        case 'x':  return Pos{p.x, height - 1 - p.y};
        case 'y':  return Pos{width - 1 - p.x, p.y};
        case 'b':  return Pos{width - 1 - p.x, height - 1 - p.y};
        default:   throw std::runtime_error("bad symmetry");
    }
}

Direction mirror_edge_dir(Direction d, char sym) {
    switch (sym) {
        case 'x':
            if (d == Direction::NORTH) return Direction::SOUTH;
            if (d == Direction::SOUTH) return Direction::NORTH;
            return d;
        case 'y':
            if (d == Direction::EAST) return Direction::WEST;
            if (d == Direction::WEST) return Direction::EAST;
            return d;
        case 'b':
            return opposite(d);
        default:
            throw std::runtime_error("bad symmetry");
    }
}

// canonical (kind,x,y) slot for the edge at (pos,d): kind 0 = horiz (north/south),
// kind 1 = vert (west/east). NORTH/WEST map directly; SOUTH/EAST map to the
// neighbouring cell's NORTH/WEST representation, so each physical edge has one slot.
GameState::EdgeCell canonical_slot(Pos p, Direction d, int width, int height) {
    switch (d) {
        case Direction::NORTH: return {0, p.x, p.y};
        case Direction::SOUTH: return {0, p.x, (p.y + 1) % height};
        case Direction::WEST:  return {1, p.x, p.y};
        default:                return {1, (p.x + 1) % width, p.y};
    }
}

void set_edge(GameState& gs, Pos p, Direction d, Edge e) {
    switch (d) {
        case Direction::NORTH: gs.horiz_edges[p.y][p.x] = e; break;
        case Direction::SOUTH: gs.horiz_edges[(p.y + 1) % gs.height][p.x] = e; break;
        case Direction::WEST:  gs.vert_edges[p.y][p.x] = e; break;
        default:                gs.vert_edges[p.y][(p.x + 1) % gs.width] = e; break;
    }
}

}  // namespace

GameState generate_symmetric_map(const MapGenOptions& opt) {
    if (opt.width < 10 || opt.width > 64 || opt.height < 10 || opt.height > 64)
        throw std::runtime_error("map dimensions must be in [10,64]");

    std::mt19937 rng(opt.seed ? opt.seed : std::random_device{}());
    char sym = opt.symmetry;
    if (sym == 0) {
        const char options[3] = {'x', 'y', 'b'};
        sym = options[std::uniform_int_distribution<int>(0, 2)(rng)];
    }

    GameState gs;
    gs.width = opt.width;
    gs.height = opt.height;
    gs.horiz_edges.assign(gs.height, std::vector<Edge>(gs.width));
    gs.vert_edges.assign(gs.height, std::vector<Edge>(gs.width));

    std::vector<Pos> all_positions;
    all_positions.reserve(gs.width * gs.height);
    for (int y = 0; y < gs.height; ++y)
        for (int x = 0; x < gs.width; ++x) all_positions.push_back({x, y});

    // --- starting dragons: one per team, straight, facing outward, mirror images.
    // Computed early so kelp/portal placement can avoid their tiles. ---
    int len = opt.dragon_length;
    int cx = gs.width / 4, cy = (sym == 'x') ? gs.height / 4 : gs.height / 2;
    Dragon d0;
    d0.id = 0;
    d0.team = Team::A;
    for (int i = 0; i < len; ++i) d0.segments.push_back(Pos{wrap(cx - i, gs.width), cy});

    Dragon d1;
    d1.id = 1;
    d1.team = Team::B;
    for (Pos s : d0.segments) d1.segments.push_back(mirror_pos(s, gs.width, gs.height, sym));

    std::set<Pos> forbidden;
    for (Pos s : d0.segments) forbidden.insert(s);
    for (Pos s : d1.segments) forbidden.insert(s);
    auto touches_forbidden = [&](Pos p, Direction d) {
        if (forbidden.count(p)) return true;
        Pos other = add_dir(p, d, gs.width, gs.height);
        return forbidden.count(other) != 0;
    };

    std::set<GameState::EdgeCell> assigned;
    std::uniform_int_distribution<int> pick_pos(0, static_cast<int>(all_positions.size()) - 1);
    std::uniform_int_distribution<int> pick_nw(0, 1);  // NORTH or WEST
    std::uniform_real_distribution<double> unit(0.0, 1.0);

    // --- kelp ---
    int kelp_budget = static_cast<int>(opt.kelp_density * 2 * gs.width * gs.height);
    int tries = 0, placed = 0;
    while (placed < kelp_budget && tries < kelp_budget * 20 + 50) {
        ++tries;
        Pos p = all_positions[pick_pos(rng)];
        Direction d = pick_nw(rng) ? Direction::WEST : Direction::NORTH;
        if (touches_forbidden(p, d)) continue;
        auto slot = canonical_slot(p, d, gs.width, gs.height);
        if (assigned.count(slot)) continue;
        Pos mp = mirror_pos(p, gs.width, gs.height, sym);
        Direction md = mirror_edge_dir(d, sym);
        if (touches_forbidden(mp, md)) continue;
        auto mslot = canonical_slot(mp, md, gs.width, gs.height);
        if (assigned.count(mslot)) continue;
        set_edge(gs, p, d, Edge{EdgeType::KELP, -1});
        assigned.insert(slot);
        if (!(mslot < slot) && !(slot < mslot)) {
            // same slot (self-mirrored edge) -- already placed once
        } else {
            set_edge(gs, mp, md, Edge{EdgeType::KELP, -1});
            assigned.insert(mslot);
        }
        ++placed;
    }

    // --- portals ---
    int next_portal_id = 0, portal_tries = 0, placed_portals = 0;
    while (placed_portals < opt.portal_pairs && portal_tries < opt.portal_pairs * 100 + 50) {
        ++portal_tries;
        Pos p = all_positions[pick_pos(rng)];
        Direction d = pick_nw(rng) ? Direction::WEST : Direction::NORTH;
        if (touches_forbidden(p, d)) continue;
        auto slot = canonical_slot(p, d, gs.width, gs.height);
        if (assigned.count(slot)) continue;
        Pos mp = mirror_pos(p, gs.width, gs.height, sym);
        Direction md = mirror_edge_dir(d, sym);
        if (touches_forbidden(mp, md)) continue;
        auto mslot = canonical_slot(mp, md, gs.width, gs.height);
        if (assigned.count(mslot)) continue;
        if (!(mslot < slot) && !(slot < mslot)) continue;  // skip self-mirrored slots

        int pid = next_portal_id++;
        set_edge(gs, p, d, Edge{EdgeType::PORTAL, pid});
        set_edge(gs, mp, md, Edge{EdgeType::PORTAL, pid});
        assigned.insert(slot);
        assigned.insert(mslot);
        gs.portal_partner[slot] = mslot;
        gs.portal_partner[mslot] = slot;
        ++placed_portals;
    }

    // --- pearl spawn groups (mirrored tiles share one group/countdown) ---
    gs.group_id.assign(gs.height, std::vector<int>(gs.width, -1));
    for (Pos p : all_positions) {
        if (gs.group_id[p.y][p.x] != -1) continue;
        Pos mp = mirror_pos(p, gs.width, gs.height, sym);
        GameState::Group g;  // starts as "never spawns" (max_gap 0, countdown -1)
        g.members.push_back(p);
        if (!(mp == p)) g.members.push_back(mp);
        int gid = static_cast<int>(gs.groups.size());
        for (Pos m : g.members) gs.group_id[m.y][m.x] = gid;
        gs.groups.push_back(g);
    }

    // --- choose which groups spawn pearls: clustered zones and/or scattered tiles ---
    auto is_spawner = [&](int gid) { return gs.groups[gid].max_gap > 0; };
    int spawning_tiles = 0;
    auto set_gaps = [&](int gid, int mn, int mx) {
        mn = std::max(1, mn);
        mx = std::max(mn, mx);
        GameState::Group& g = gs.groups[gid];
        if (g.max_gap == 0) spawning_tiles += static_cast<int>(g.members.size());
        g.min_gap = mn;
        g.max_gap = mx;
    };
    auto random_gaps = [&](int& mn, int& mx) {
        mn = std::uniform_int_distribution<int>(opt.min_gap_lo, opt.min_gap_hi)(rng);
        mx = std::uniform_int_distribution<int>(std::max(mn, opt.max_gap_lo), std::max(mn, opt.max_gap_hi))(rng);
        mn = std::max(1, static_cast<int>(mn * opt.gap_scale));
        mx = std::max(mn, static_cast<int>(mx * opt.gap_scale));
    };

    const int area = gs.width * gs.height;
    const int target_total = std::max(1, static_cast<int>(opt.pearl_density * area));
    double cluster_frac = opt.pearl_mode == 'c' ? 1.0 : opt.pearl_mode == 's' ? 0.0 : 0.6;
    const int cluster_target = static_cast<int>(target_total * cluster_frac);

    // clusters: blobs of nearby tiles sharing a similar spawn rate (a "rich" or "poor" patch)
    std::uniform_real_distribution<double> radius_d(1.5, 3.5);
    for (int attempts = 0; spawning_tiles < cluster_target && attempts < 5000; ++attempts) {
        Pos c = all_positions[pick_pos(rng)];
        double r = radius_d(rng);
        int bmn, bmx;
        random_gaps(bmn, bmx);
        int R = static_cast<int>(std::ceil(r));
        for (int dy = -R; dy <= R; ++dy)
            for (int dx = -R; dx <= R; ++dx) {
                if (dx * dx + dy * dy > r * r) continue;
                if (unit(rng) > 0.9) continue;  // ragged edges
                Pos t{wrap(c.x + dx, gs.width), wrap(c.y + dy, gs.height)};
                int gid = gs.group_id[t.y][t.x];
                if (is_spawner(gid)) continue;
                int jmn = bmn + std::uniform_int_distribution<int>(-3, 3)(rng);
                int jmx = bmx + std::uniform_int_distribution<int>(-6, 6)(rng);
                set_gaps(gid, jmn, jmx);
                if (spawning_tiles >= cluster_target) break;
            }
    }
    // scattered: independent single tiles with their own gaps
    for (int attempts = 0; spawning_tiles < target_total && attempts < 20000; ++attempts) {
        Pos t = all_positions[pick_pos(rng)];
        int g2 = gs.group_id[t.y][t.x];
        if (is_spawner(g2)) continue;
        int mn, mx;
        random_gaps(mn, mx);
        set_gaps(g2, mn, mx);
    }

    for (auto& g : gs.groups) {
        if (g.max_gap == 0) g.countdown = -1;
        else g.countdown = std::uniform_int_distribution<int>(g.min_gap, g.max_gap)(rng);
    }

    gs.dragons[0] = d0;
    gs.dragons[1] = d1;
    gs.next_id = 2;
    gs.rebuild_occupancy();
    gs.rng = rng;  // carry the seeded stream forward for in-game RNG (pearl redraws)
    return gs;
}

}  // namespace bc
