#pragma once
#include <algorithm>
#include <cstdlib>
#include <unordered_map>
#include <vector>

#include "bc/observation.hpp"

namespace bc {

// Per-dragon memory. A dragon is never told its absolute position, so it keeps its own
// coordinate frame: the tile it first woke up on is (0,0), and every step it commits to is
// dead-reckoned into that frame (wrapping at the map size, which it knows). Within that frame
// it remembers:
//   * location        -- where it is, where it started, and when it last stood on each tile
//   * terrain         -- every tile it has ever seen (and that tile's kelp/portal edges)
//   * pearls          -- the tiles it saw a pearl on and hasn't seen empty since
//   * encounters      -- where/when it last saw an enemy, plus a decaying count of sightings
//
// It uses ONLY earlier Observations and the dragon's own earlier Actions -- never GameState --
// so it is exactly what a real dragon program could keep in its own variables between turns.
//
// Limits (deliberately honest, not hidden):
//   * Crossing a portal teleports the head to an unknown place. If a step visibly crosses a
//     portal edge, or later observations contradict the remembered terrain (kelp/portals never
//     move, so any mismatch proves the frame has drifted), the memory is wiped and a new frame
//     is started where the dragon stands. Frames are never merged.
//   * Steps beyond the 7x7 window can't be checked for portals; drift there is caught by the
//     terrain-mismatch test afterwards, not prevented.
//   * A split child is a new program instance and starts with an empty memory.
class DragonMemory {
  public:
    // exposed for tests / debugging
    int x = 0, y = 0;            // dead-reckoned position in this dragon's own frame
    bool just_reset = false;     // the most recent observe() started a fresh frame
    int resets = 0;              // how many times the frame has been (re)started

    // true if the last committed move crossed a portal: position is unknown until the next observe()
    bool frame_lost() const { return reset_pending_; }

    void observe(const Observation& obs) {
        if (obs.map_w <= 0 || obs.map_h <= 0) return;
        just_reset = false;
        if (!init_ || obs.map_w != W_ || obs.map_h != H_ || reset_pending_) reset(obs.map_w, obs.map_h);
        else if (terrain_conflict(obs)) reset(obs.map_w, obs.map_h);
        round_ = obs.round_num;

        constexpr int R = Observation::RADIUS;
        int best_enemy = 1 << 30, ex = 0, ey = 0;
        for (int dy = -R; dy <= R; ++dy)
            for (int dx = -R; dx <= R; ++dx) {
                int i = idx(x + dx, y + dy);
                seen_[i] = 1;
                terrain_[i] = pack(obs, dy, dx);
                pearl_seen_[i] = obs.has_pearl(dy, dx) ? round_ : -1;
                if (obs.enemy_body(dy, dx) || obs.enemy_head(dy, dx)) {
                    int dist = 2 * (std::abs(dx) + std::abs(dy)) + (obs.enemy_head(dy, dx) ? 0 : 1);
                    if (dist < best_enemy) { best_enemy = dist; ex = x + dx; ey = y + dy; }
                }
            }
        enemy_heat_ *= 0.9f;
        if (best_enemy < (1 << 30)) {
            enemy_x_ = wrap(ex, W_);
            enemy_y_ = wrap(ey, H_);
            enemy_round_ = round_;
            enemy_heat_ += 1.0f;
        }
        int here = idx(x, y);
        if (last_visit_[here] < 0) last_visit_[here] = round_;  // the tile we woke up on / landed on
    }

    // Records what the dragon decided to do this turn, advancing the dead-reckoned position and
    // marking every tile of a sprint as visited. `obs` is the same (world-orientation)
    // observation that observe() saw this turn.
    void commit(const Observation& obs, const Action& a) {
        if (!init_ || a.type != ActionType::MOVE) return;
        constexpr int R = Observation::RADIUS;
        int cx = 0, cy = 0;  // offset from where the head started this turn
        for (Direction d : a.steps) {
            bool in_window = std::abs(cx) <= R && std::abs(cy) <= R;
            if (in_window) {
                if (obs.kelp(cy, cx, d)) return;  // fatal step, nothing more to track
                if (obs.portal(cy, cx, d)) { reset_pending_ = true; return; }  // teleport: frame lost
            }
            int dx, dy;
            delta(d, dx, dy);
            cx += dx;
            cy += dy;
            x = wrap(x + dx, W_);
            y = wrap(y + dy, H_);
            int i = idx(x, y);
            stale_ = last_visit_[i] >= 0 ? stale_ + 1 : 0;
            last_visit_[i] = round_;
        }
    }

    MemoryView view(const Observation& obs) const {
        MemoryView v;
        if (!init_) return v;
        v.valid = true;
        constexpr int R = MemoryView::R;
        for (int dy = -R; dy <= R; ++dy)
            for (int dx = -R; dx <= R; ++dx) {
                int lv = last_visit_[idx(x + dx, y + dy)];
                if (lv < 0) continue;
                float recency = 1.0f - std::min(1.0f, (round_ - lv) / static_cast<float>(VISIT_HORIZON));
                v.visit[dy + R][dx + R] = 0.2f + 0.8f * recency;  // visited-ever floor, fresher = higher
            }

        // nearest remembered pearl that is NOT in the current window (those are visible anyway)
        int best = 1 << 30;
        for (int i = 0; i < W_ * H_; ++i) {
            if (pearl_seen_[i] < 0) continue;
            int dx = wdelta(i % W_, x, W_), dy = wdelta(i / W_, y, H_);
            if (std::abs(dx) <= R && std::abs(dy) <= R) continue;
            int dist = std::abs(dx) + std::abs(dy);
            if (dist < best) {
                best = dist;
                v.pearl_known = true;
                v.pearl_dx = dx;
                v.pearl_dy = dy;
                v.pearl_age = round_ - pearl_seen_[i];
            }
        }

        if (enemy_round_ >= 0) {
            v.enemy_known = true;
            v.enemy_dx = wdelta(enemy_x_, x, W_);
            v.enemy_dy = wdelta(enemy_y_, y, H_);
            v.enemy_age = round_ - enemy_round_;
        }
        v.enemy_heat = enemy_heat_;
        v.home_dx = wdelta(0, x, W_);
        v.home_dy = wdelta(0, y, H_);
        v.stale = stale_;

        // fraction of never-seen tiles in each direction's sector within UNEXPLORED_RADIUS
        int unseen[4] = {0, 0, 0, 0}, total[4] = {0, 0, 0, 0};
        constexpr int U = UNEXPLORED_RADIUS;
        for (int dy = -U; dy <= U; ++dy)
            for (int dx = -U; dx <= U; ++dx) {
                if (dx == 0 && dy == 0) continue;
                int sec = std::abs(dy) >= std::abs(dx) ? (dy < 0 ? 0 : 2) : (dx > 0 ? 1 : 3);
                ++total[sec];
                if (!seen_[idx(x + dx, y + dy)]) ++unseen[sec];
            }
        for (int d = 0; d < 4; ++d) v.unexplored[d] = total[d] ? static_cast<float>(unseen[d]) / total[d] : 0.0f;
        (void)obs;
        return v;
    }

  private:
    static constexpr int VISIT_HORIZON = 50;     // rounds until a visit stops counting as "recent"
    static constexpr int UNEXPLORED_RADIUS = 6;

    bool init_ = false, reset_pending_ = false;
    int W_ = 0, H_ = 0, round_ = 0;
    std::vector<int> last_visit_, pearl_seen_;   // -1 = never / not seen with a pearl
    std::vector<unsigned char> seen_, terrain_;  // terrain_: kelp bits 0-3, portal bits 4-7
    int enemy_x_ = 0, enemy_y_ = 0, enemy_round_ = -1;
    float enemy_heat_ = 0;
    int stale_ = 0;

    int idx(int px, int py) const { return wrap(py, H_) * W_ + wrap(px, W_); }

    // signed shortest wrapped distance from `from` to `to` on a ring of `size`
    static int wdelta(int to, int from, int size) {
        int d = wrap(to - from, size);
        return d > size / 2 ? d - size : d;
    }

    static unsigned char pack(const Observation& obs, int dy, int dx) {
        unsigned char b = 0;
        for (Direction d : ALL_DIRS) {
            if (obs.kelp(dy, dx, d)) b |= static_cast<unsigned char>(1u << static_cast<int>(d));
            if (obs.portal(dy, dx, d)) b |= static_cast<unsigned char>(16u << static_cast<int>(d));
        }
        return b;
    }

    // Terrain never changes, so a tile we've already recorded must look identical when seen
    // again. A difference means our dead-reckoned frame has drifted (e.g. an unseen portal).
    bool terrain_conflict(const Observation& obs) const {
        constexpr int R = Observation::RADIUS;
        for (int dy = -R; dy <= R; ++dy)
            for (int dx = -R; dx <= R; ++dx) {
                int i = idx(x + dx, y + dy);
                if (seen_[i] && terrain_[i] != pack(obs, dy, dx)) return true;
            }
        return false;
    }

    void reset(int w, int h) {
        W_ = w;
        H_ = h;
        last_visit_.assign(static_cast<size_t>(w) * h, -1);
        pearl_seen_.assign(static_cast<size_t>(w) * h, -1);
        seen_.assign(static_cast<size_t>(w) * h, 0);
        terrain_.assign(static_cast<size_t>(w) * h, 0);
        x = y = 0;
        enemy_round_ = -1;
        enemy_heat_ = 0;
        stale_ = 0;
        init_ = true;
        reset_pending_ = false;
        just_reset = true;
        ++resets;
    }
};

// One DragonMemory per dragon id, for the duration of ONE game. Create a fresh bank (or clear())
// for every new game; ids are unique across both teams, so one bank can serve a whole match.
class MemoryBank {
  public:
    void clear() { mem_.clear(); }

    // Updates this dragon's memory from `obs` and attaches the resulting MemoryView to it.
    void observe(int dragon_id, Observation& obs) {
        DragonMemory& m = mem_[dragon_id];
        m.observe(obs);
        obs.mem = m.view(obs);
    }

    // Tell the memory what the dragon actually did this turn (call after the decision).
    void commit(int dragon_id, const Observation& obs, const Action& a) { mem_[dragon_id].commit(obs, a); }

    const DragonMemory* find(int dragon_id) const {
        auto it = mem_.find(dragon_id);
        return it == mem_.end() ? nullptr : &it->second;
    }

  private:
    std::unordered_map<int, DragonMemory> mem_;
};

}  // namespace bc
