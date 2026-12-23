#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>

#include "bc/engine.hpp"

namespace bc {

// When true, the network's input also includes the MemoryView features (see below), so its
// input layer is MEM_FEATS wider. Must match how a network was trained; bin/battlecode and
// bin/train auto-detect it from a saved network's input size.
inline bool g_use_memory = true;

// What a dragon REMEMBERS from its own past turns (see memory.hpp, which fills this in). It is
// derived purely from earlier observations and the dragon's own earlier actions -- never from
// GameState -- so the "policy only knows what a real dragon could know" guarantee still holds.
// Everything is in WORLD orientation here; egocentric() (policy.hpp) rotates it with the rest.
struct MemoryView {
    static constexpr int R = 3, SIDE = 2 * R + 1;
    bool valid = false;
    float visit[SIDE][SIDE] = {};  // [dy+R][dx+R]: recency of this dragon's own visits (0 never .. 1 just now)
    bool pearl_known = false;      // a pearl seen earlier, now outside the window (may be stale/eaten)
    int pearl_dx = 0, pearl_dy = 0, pearl_age = 0;
    bool enemy_known = false;      // last enemy segment this dragon saw (an "encounter")
    int enemy_dx = 0, enemy_dy = 0, enemy_age = 0;
    float enemy_heat = 0;          // decaying count of recent encounters
    int home_dx = 0, home_dy = 0;  // vector from head back to where this dragon woke up (dead-reckoned)
    float unexplored[4] = {};      // fraction of tiles within 6 never seen, in the N,E,S,W sectors
    int stale = 0;                 // consecutive steps onto already-visited tiles
};

// Observation is a pure value type -- it holds no reference to GameState and
// cannot be used to look anything else up on the board. This is the actual
// enforcement mechanism: policy_action_from_observation() and
// heuristic_action_from_observation() take ONLY this struct (not GameState),
// so it is a compile error for decision logic to reach outside what a real
// dragon would legitimately know: its 7x7 vision window, its own length and
// facing, its sonar inbox, and its own echo counts. build_observation() is
// the single function allowed to read GameState to construct one of these --
// every controller must go through it (see policy.hpp / bot.hpp).
struct Observation {
    static constexpr int RADIUS = 3;
    static constexpr int SIDE = 2 * RADIUS + 1;  // 7

    // Per-tile features, in this fixed order:
    //   [0]        pearl present
    //   [1..4]     kelp on this tile's N,E,S,W edge (direction-specific, not aggregated --
    //              needed to know precisely which step would be fatal, not just "kelp nearby")
    //   [5..8]     portal on this tile's N,E,S,W edge
    //   [9..12]    ally-body, ally-head, enemy-body, enemy-head present on this tile
    //   [13]       pearl never spawns here (the protocol's pearlIn == -1)
    //   [14]       pearl spawn countdown (pearlIn / 64, clipped; 0 if it never spawns)
    //   [15..18]   portal ID on the N,E,S,W edge ((id+1)/32 clipped; 0 = no portal)
    //   [19]       ID of the dragon segment on this tile (id / 512, clipped; 0 if empty)
    //   [20]       that segment belongs to a queen (id 0 or 1)
    //   [21]       that segment is MY OWN body (ally-body/head above also include other allies)
    //   [22..25]   direction that segment steps in to reach the segment ahead of it (the protocol's
    //              per-part facing; for a head, its heading), one-hot N,E,S,W
    // Together with the globals below this is every field the real judge sends a dragon each turn.
    static constexpr int TILE_FEATS = 26;
    float tile[SIDE][SIDE][TILE_FEATS] = {};  // indexed [dy+RADIUS][dx+RADIUS][feature]

    int length = 0;               // own length -- legitimate self-knowledge, not board info
    bool is_queen = false;        // own id is 0 or 1 (the official API exposes get_id(); ids 0/1 are the queens)
    int round_num = 0;            // official API exposes get_round_num() / "ROUND n" in the header
    int ally_count = 0;           // official header's UNIT_COUNT: living dragons on own team (incl. self)
    bool has_facing = false;
    Direction facing = Direction::NORTH;

    // Header fields the real protocol sends (ID, TEAM, MAP, UNIT_LIMIT) and the absolute head position.
    int dragon_id = 0;
    bool team_b = false;
    int head_x = 0, head_y = 0;
    int unit_limit = 64;
    bool echo_present = false;    // the ECHOES line is only sent after a sonar cast
    static constexpr int MAX_MSGS = 4;     // sonar messages fed to the network, in the order received
    std::array<uint64_t, MAX_MSGS> msgs{}; // their full 64-bit values (inbox_count says how many arrived)

    int inbox_count = 0;          // sonar messages received this turn (0 unless something sends; see README)
    SonarEcho echo{};             // echo counts from this dragon's own last sonar cast
    int map_w = 0, map_h = 0;     // map dimensions (needed to dead-reckon location with wrap-around)
    MemoryView mem;               // filled by MemoryBank::observe(); empty (valid=false) otherwise

    static constexpr int OWN_FEATS = 1 /*length_norm*/ + 4 /*facing one-hot*/ + 1 /*is_queen*/ +
                                     1 /*round/500*/ + 1 /*ally_count/64*/ + 1 /*id/512*/ + 1 /*team*/ +
                                     2 /*head x,y / map size*/ + 2 /*map w,h / 64*/ + 1 /*unit_limit/64*/ +
                                     1 /*echo present*/;
    static constexpr int MSG_BITS = 64;
    static constexpr int INBOX_FEATS = 2 + MAX_MSGS * MSG_BITS;  // present, count_norm, then each message's bits
    static constexpr int ECHO_FEATS = 5;
    static constexpr int BASE_SIZE = SIDE * SIDE * TILE_FEATS + OWN_FEATS + INBOX_FEATS + ECHO_FEATS;
    static constexpr int MEM_FEATS = MemoryView::SIDE * MemoryView::SIDE + 4 /*pearl*/ + 4 /*enemy*/ +
                                     1 /*heat*/ + 2 /*home*/ + 4 /*unexplored*/ + 1 /*stale*/;
    static constexpr int MAX_SIZE = BASE_SIZE + MEM_FEATS;
    static int input_size() { return BASE_SIZE + (g_use_memory ? MEM_FEATS : 0); }

    // Convenience readers, all window-relative (dy,dx in [-RADIUS,RADIUS]).
    bool has_pearl(int dy, int dx) const { return tile[dy + RADIUS][dx + RADIUS][0] > 0.5f; }
    bool kelp(int dy, int dx, Direction d) const { return tile[dy + RADIUS][dx + RADIUS][1 + static_cast<int>(d)] > 0.5f; }
    bool portal(int dy, int dx, Direction d) const { return tile[dy + RADIUS][dx + RADIUS][5 + static_cast<int>(d)] > 0.5f; }
    bool ally_body(int dy, int dx) const { return tile[dy + RADIUS][dx + RADIUS][9] > 0.5f; }
    bool ally_head(int dy, int dx) const { return tile[dy + RADIUS][dx + RADIUS][10] > 0.5f; }
    bool enemy_body(int dy, int dx) const { return tile[dy + RADIUS][dx + RADIUS][11] > 0.5f; }
    bool enemy_head(int dy, int dx) const { return tile[dy + RADIUS][dx + RADIUS][12] > 0.5f; }
    // The segment on this tile belongs to a queen (any team). `is_queen` above is the dragon itself.
    bool queen(int dy, int dx) const { return tile[dy + RADIUS][dx + RADIUS][20] > 0.5f; }
    // The segment on this tile is a queen's and is not mine (i.e. the other queen as seen by me).
    bool other_queen(int dy, int dx) const { return queen(dy, dx) && tile[dy + RADIUS][dx + RADIUS][21] < 0.5f; }
    bool occupied(int dy, int dx) const {
        return ally_body(dy, dx) || ally_head(dy, dx) || enemy_body(dy, dx) || enemy_head(dy, dx);
    }

    void flatten(float* out) const {
        std::memcpy(out, tile, sizeof(tile));
        int idx = SIDE * SIDE * TILE_FEATS;
        out[idx++] = std::min(1.0f, length / 64.0f);
        for (Direction d : ALL_DIRS) out[idx++] = (has_facing && facing == d) ? 1.0f : 0.0f;
        out[idx++] = is_queen ? 1.0f : 0.0f;
        out[idx++] = std::min(1.0f, round_num / 500.0f);
        out[idx++] = std::min(1.0f, ally_count / 64.0f);
        out[idx++] = std::min(1.0f, dragon_id / 512.0f);
        out[idx++] = team_b ? 1.0f : 0.0f;
        out[idx++] = map_w > 0 ? head_x / static_cast<float>(map_w) : 0.0f;
        out[idx++] = map_h > 0 ? head_y / static_cast<float>(map_h) : 0.0f;
        out[idx++] = std::min(1.0f, map_w / 64.0f);
        out[idx++] = std::min(1.0f, map_h / 64.0f);
        out[idx++] = std::min(1.0f, unit_limit / 64.0f);
        out[idx++] = echo_present ? 1.0f : 0.0f;
        out[idx++] = inbox_count > 0 ? 1.0f : 0.0f;
        out[idx++] = std::min(1.0f, inbox_count / 4.0f);
        for (int m = 0; m < MAX_MSGS; ++m)
            for (int b = 0; b < MSG_BITS; ++b)
                out[idx++] = (m < inbox_count && ((msgs[m] >> b) & 1u)) ? 1.0f : 0.0f;
        out[idx++] = std::min(1.0f, echo.kelp / 8.0f);
        out[idx++] = std::min(1.0f, echo.ally / 8.0f);
        out[idx++] = std::min(1.0f, echo.ally_head / 8.0f);
        out[idx++] = std::min(1.0f, echo.enemy / 8.0f);
        out[idx++] = std::min(1.0f, echo.enemy_head / 8.0f);
        if (!g_use_memory) return;
        auto clamp1 = [](float v) { return std::max(-1.0f, std::min(1.0f, v)); };
        float hw = std::max(1.0f, map_w / 2.0f), hh = std::max(1.0f, map_h / 2.0f);
        for (int y = 0; y < MemoryView::SIDE; ++y)
            for (int x = 0; x < MemoryView::SIDE; ++x) out[idx++] = mem.visit[y][x];
        out[idx++] = mem.pearl_known ? 1.0f : 0.0f;
        out[idx++] = mem.pearl_known ? clamp1(mem.pearl_dx / hw) : 0.0f;
        out[idx++] = mem.pearl_known ? clamp1(mem.pearl_dy / hh) : 0.0f;
        out[idx++] = mem.pearl_known ? std::min(1.0f, mem.pearl_age / 100.0f) : 0.0f;
        out[idx++] = mem.enemy_known ? 1.0f : 0.0f;
        out[idx++] = mem.enemy_known ? clamp1(mem.enemy_dx / hw) : 0.0f;
        out[idx++] = mem.enemy_known ? clamp1(mem.enemy_dy / hh) : 0.0f;
        out[idx++] = mem.enemy_known ? std::min(1.0f, mem.enemy_age / 100.0f) : 0.0f;
        out[idx++] = std::min(1.0f, mem.enemy_heat / 3.0f);
        out[idx++] = clamp1(mem.home_dx / hw);
        out[idx++] = clamp1(mem.home_dy / hh);
        for (int d = 0; d < 4; ++d) out[idx++] = mem.unexplored[d];
        out[idx++] = std::min(1.0f, mem.stale / 20.0f);
    }
};

// Direction segment `i` of a dragon steps in to reach segment i-1 (towards the head), portals included --
// the protocol's per-part facing. For the head (i == 0) it is the heading (the neck -> head link).
inline Direction segment_link_dir(const GameState& gs, const Dragon& dr, size_t i) {
    size_t seg = i == 0 ? 1 : i;
    if (seg >= dr.segments.size()) return Direction::NORTH;
    for (Direction d : ALL_DIRS) {
        const Edge& e = gs.get_edge(dr.segments[seg], d);
        if (e.type == EdgeType::KELP) continue;
        Pos dest = e.type == EdgeType::PORTAL ? portal_destination(gs, dr.segments[seg], d)
                                              : add_dir(dr.segments[seg], d, gs.width, gs.height);
        if (dest == dr.segments[seg - 1]) return d;
    }
    return Direction::NORTH;
}

// THE enforcement boundary: the only function in the codebase that should
// read a dragon's surroundings from the full GameState for decision-making
// purposes. Everything downstream takes only the Observation it returns.
inline Observation build_observation(const GameState& gs, int dragon_id) {
    const Dragon& self = gs.dragons.at(dragon_id);
    Observation obs;
    Pos head = self.head();
    for (int dy = -Observation::RADIUS; dy <= Observation::RADIUS; ++dy) {
        for (int dx = -Observation::RADIUS; dx <= Observation::RADIUS; ++dx) {
            Pos p{wrap(head.x + dx, gs.width), wrap(head.y + dy, gs.height)};
            float* t = obs.tile[dy + Observation::RADIUS][dx + Observation::RADIUS];
            t[0] = gs.has_pearl(p) ? 1.0f : 0.0f;
            for (Direction d : ALL_DIRS) {
                const Edge& e = gs.get_edge(p, d);
                t[1 + static_cast<int>(d)] = e.type == EdgeType::KELP ? 1.0f : 0.0f;
                t[5 + static_cast<int>(d)] = e.type == EdgeType::PORTAL ? 1.0f : 0.0f;
                if (e.type == EdgeType::PORTAL)
                    t[15 + static_cast<int>(d)] = std::min(1.0f, (e.portal_id + 1) / 32.0f);
            }
            int pt = gs.pearl_time(p);
            t[13] = pt < 0 ? 1.0f : 0.0f;
            t[14] = pt < 0 ? 0.0f : std::min(1.0f, pt / 64.0f);
            if (const Occupant* occ = gs.occupant_at(p)) {
                const Dragon& od = gs.dragons.at(occ->dragon_id);
                bool is_head = occ->segment_index == 0;
                bool ally = od.team == self.team;
                if (ally && is_head) t[10] = 1.0f;
                else if (ally) t[9] = 1.0f;
                else if (is_head) t[12] = 1.0f;
                else t[11] = 1.0f;
                t[19] = std::min(1.0f, occ->dragon_id / 512.0f);
                t[20] = (occ->dragon_id == QUEEN_ID_A || occ->dragon_id == QUEEN_ID_B) ? 1.0f : 0.0f;
                t[21] = occ->dragon_id == dragon_id ? 1.0f : 0.0f;
                t[22 + static_cast<int>(segment_link_dir(gs, od, static_cast<size_t>(occ->segment_index)))] = 1.0f;
            }
        }
    }
    obs.length = self.length();
    obs.is_queen = (dragon_id == QUEEN_ID_A || dragon_id == QUEEN_ID_B);
    obs.round_num = gs.round_num;
    for (const auto& [oid, od] : gs.dragons)
        if (od.alive && od.team == self.team) ++obs.ally_count;
    auto f = self.facing(gs.width, gs.height);
    obs.has_facing = f.has_value();
    if (f) obs.facing = *f;
    obs.inbox_count = static_cast<int>(self.inbox.size());
    for (int m = 0; m < Observation::MAX_MSGS && m < obs.inbox_count; ++m) obs.msgs[m] = self.inbox[m];
    obs.dragon_id = dragon_id;
    obs.team_b = self.team == Team::B;
    obs.head_x = head.x;
    obs.head_y = head.y;
    obs.echo_present = self.echo.kelp || self.echo.ally || self.echo.ally_head || self.echo.enemy || self.echo.enemy_head;
    obs.echo = self.echo;
    obs.map_w = gs.width;
    obs.map_h = gs.height;
    return obs;
}

}  // namespace bc
