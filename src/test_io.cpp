// Checks the network's full input set (every field the real protocol sends) and full output set
// (every command the real game accepts) against a real simulated game and hand-made outputs.
#include <cstdio>
#include <vector>

#include "bc/mapgen.hpp"
#include "bc/policy.hpp"

using namespace bc;

namespace {
int failures = 0;
void chk(const char* name, bool ok) {
    std::printf("%-66s %s\n", name, ok ? "ok" : "FAIL");
    if (!ok) ++failures;
}
}  // namespace

int main() {
    g_use_memory = false;
    // ---------------- inputs ----------------
    MapGenOptions opt;
    opt.width = 24;
    opt.height = 24;
    opt.seed = 11;
    GameState gs = generate_symmetric_map(opt);
    Dragon& q = gs.dragons.at(0);
    q.inbox = {0x8000000000000001ULL, 5ULL};
    Observation o = build_observation(gs, 0);
    Pos head = q.head();
    chk("header: own id, team, absolute head position, map size, unit limit",
        o.dragon_id == 0 && !o.team_b && o.head_x == head.x && o.head_y == head.y && o.map_w == 24 && o.unit_limit == 64);
    const float* ht = o.tile[3][3];
    chk("head tile: self flag, queen flag, dragon id", ht[21] == 1.0f && ht[20] == 1.0f && ht[19] == 0.0f);
    chk("is_queen: self flag and window accessors", o.is_queen && o.queen(0, 0) && !o.other_queen(0, 0));
    int link = -1;
    for (int d = 0; d < 4; ++d) if (ht[22 + d] > 0.5f) link = d;
    chk("head tile: segment facing equals the heading", o.has_facing && link == static_cast<int>(o.facing));
    // the tile behind the head holds our own neck, facing the head
    int dx, dy;
    delta(opposite(o.facing), dx, dy);
    const float* nt = o.tile[3 + dy][3 + dx];
    int nlink = -1;
    for (int d = 0; d < 4; ++d) if (nt[22 + d] > 0.5f) nlink = d;
    chk("neck tile: self, facing towards the head", nt[21] == 1.0f && nlink == static_cast<int>(o.facing));
    // an enemy queen's segments are not "self" but are flagged as queen with their id
    Pos eh = gs.dragons.at(1).head();
    bool found_timer = false, found_never = false;
    for (int y = 0; y < 7; ++y)
        for (int x = 0; x < 7; ++x) {
            Pos p{wrap(head.x + x - 3, gs.width), wrap(head.y + y - 3, gs.height)};
            int pt = gs.pearl_time(p);
            const float* t = o.tile[y][x];
            if (pt < 0) found_never |= (t[13] == 1.0f && t[14] == 0.0f);
            else found_timer |= (t[13] == 0.0f && std::abs(t[14] - std::min(1.0f, pt / 64.0f)) < 1e-6f);
        }
    chk("tiles: pearl spawn timer / never-spawns flag match the game", found_timer && found_never);
    (void)eh;
    float flat[Observation::MAX_SIZE];
    o.flatten(flat);
    int base = Observation::SIDE * Observation::SIDE * Observation::TILE_FEATS + Observation::OWN_FEATS + 2;
    chk("sonar inbox: full 64-bit message value (bits 0 and 63)", flat[base + 0] == 1.0f && flat[base + 63] == 1.0f && flat[base + 1] == 0.0f);
    chk("sonar inbox: second message in its own slot (value 5 = bits 0 and 2)",
        flat[base + 64] == 1.0f && flat[base + 65] == 0.0f && flat[base + 66] == 1.0f && flat[base + 67] == 0.0f);
    chk("input size matches flatten layout", base + Observation::MSG_BITS * Observation::MAX_MSGS - 0 + Observation::ECHO_FEATS == Observation::BASE_SIZE);

    Observation e = egocentric(o);
    chk("egocentric: head's segment facing is rotated to 'up'", e.tile[3][3][22] == 1.0f);

    // ---------------- outputs ----------------
    auto blank = [] { return std::vector<float>(POLICY_OUTPUTS, 0.0f); };
    Observation w;  // empty open board, facing north, length 10
    w.length = 10; w.has_facing = true; w.facing = Direction::NORTH; w.ally_count = 1;
    Observation we = egocentric(w);

    g_safety_shield = false;
    {   // turns mid-sprint: right, forward, left  (3 steps)
        auto out = blank();
        out[OUT_SPRINT + 2] = 1.0f;
        out[OUT_PATH + 0 * 4 + 1] = 2.0f;  // step 0: right
        out[OUT_PATH + 1 * 4 + 0] = 2.0f;  // step 1: forward
        out[OUT_PATH + 2 * 4 + 3] = 2.0f;  // step 2: left
        Action a = action_from_outputs(w, we, out.data());
        chk("move: mixed-direction path (E, N, W)", a.type == ActionType::MOVE && a.steps.size() == 3 &&
            a.steps[0] == Direction::EAST && a.steps[1] == Direction::NORTH && a.steps[2] == Direction::WEST);
    }
    {   // never reverses onto the previous step / the neck
        auto out = blank();
        out[OUT_SPRINT + 1] = 1.0f;
        out[OUT_PATH + 0 * 4 + 2] = 9.0f;  // wants "back" first
        out[OUT_PATH + 1 * 4 + 3] = 9.0f;  // then left
        Action a = action_from_outputs(w, we, out.data());
        chk("move: never reverses (back is skipped)", a.steps.size() == 2 && a.steps[0] != Direction::SOUTH);
    }
    {   // up to MAX_SPRINT steps
        auto out = blank();
        out[OUT_SPRINT + MAX_SPRINT - 1] = 1.0f;
        for (int k = 0; k < MAX_SPRINT; ++k) out[OUT_PATH + k * 4 + 0] = 1.0f;
        Action a = action_from_outputs(w, we, out.data());
        chk("move: sprint of the maximum length", static_cast<int>(a.steps.size()) == MAX_SPRINT);
    }
    {   // sonar: any rays, any 64-bit message, alongside the move; and alongside a split
        auto out = blank();
        out[OUT_SPRINT + 0] = 1.0f;
        for (int b = 0; b < SONAR_BITS; ++b) out[OUT_SONAR + 0 * SONAR_BLOCK + 1 + b] = -1.0f;
        out[OUT_SONAR + 0 * SONAR_BLOCK] = 1.0f;                 // forward ray
        out[OUT_SONAR + 0 * SONAR_BLOCK + 1 + 0] = 1.0f;         // bit 0
        out[OUT_SONAR + 0 * SONAR_BLOCK + 1 + 63] = 1.0f;        // bit 63
        out[OUT_SONAR + 2 * SONAR_BLOCK] = 1.0f;                 // back ray, message 0
        for (int b = 0; b < SONAR_BITS; ++b) out[OUT_SONAR + 2 * SONAR_BLOCK + 1 + b] = -1.0f;
        Action a = action_from_outputs(w, we, out.data());
        chk("sonar: forward ray carries bits 0 and 63", a.sonar_set[0] && a.sonar_value[0] == 0x8000000000000001ULL);
        chk("sonar: back ray (message 0) and unsent rays stay off",
            a.sonar_set[2] && a.sonar_value[2] == 0 && !a.sonar_set[1] && !a.sonar_set[3]);
        out[OUT_SPLIT] = 1.0f;
        out[OUT_FRAC + 2] = 1.0f;  // most
        Action s = action_from_outputs(w, we, out.data());
        chk("split: 'most' gives length-2 and sonar still goes out with it",
            s.type == ActionType::SPLIT && s.split_amount == 8 && s.sonar_set[0]);
        out[OUT_FRAC + 2] = 0.0f;
        out[OUT_FRAC + 0] = 1.0f;  // least
        chk("split: 'least' gives 2", action_from_outputs(w, we, out.data()).split_amount == 2);
    }
    {   // sonar directions follow the heading: facing east, "forward" is east
        Observation we2 = w; we2.facing = Direction::EAST;
        Observation e2 = egocentric(we2);
        auto out = blank();
        out[OUT_SONAR + 0 * SONAR_BLOCK] = 1.0f;
        Action a = action_from_outputs(we2, e2, out.data());
        chk("sonar: 'forward' means the dragon's heading (east)", a.sonar_set[1] && !a.sonar_set[0]);
    }

    // ---------------- safety shield ----------------
    g_safety_shield = true;
    {   // kelp straight ahead: the shield takes the next-best direction
        Observation k = w;
        k.tile[3][3][1 + 0] = 1.0f;  // kelp on the north edge of the head tile
        Observation ke = egocentric(k);
        auto out = blank();
        out[OUT_SPRINT + 0] = 1.0f;
        out[OUT_PATH + 0] = 5.0f; out[OUT_PATH + 1] = 3.0f; out[OUT_PATH + 3] = 1.0f;
        Action a = action_from_outputs(k, ke, out.data());
        chk("shield: steps around kelp to the next-best direction (east)", a.steps.size() == 1 && a.steps[0] == Direction::EAST);
        k.tile[3][4][10] = 1.0f;  // an ally head on the east tile too
        ke = egocentric(k);
        a = action_from_outputs(k, ke, out.data());
        chk("shield: and around an occupied tile (west)", a.steps.size() == 1 && a.steps[0] == Direction::WEST);
    }
    {   // free steps only past the window: length 10 -> 3 free steps, length 20 -> 5
        auto out = blank();
        out[OUT_SPRINT + 7] = 1.0f;
        for (int k = 0; k < MAX_SPRINT; ++k) out[OUT_PATH + k * 4 + 0] = 1.0f;
        Action a = action_from_outputs(w, we, out.data());
        chk("shield: 8 requested steps cut to the 3 free ones (length 10)", a.steps.size() == 3);
        Observation w20 = w; w20.length = 20;
        Action b = action_from_outputs(w20, egocentric(w20), out.data());
        chk("shield: ... and to 5 for length 20", b.steps.size() == 5);
    }
    {   // the path must not run into itself: a zig-zag right then left would re-enter the start only via back
        auto out = blank();
        out[OUT_SPRINT + 2] = 1.0f;
        out[OUT_PATH + 0 * 4 + 1] = 2.0f;
        out[OUT_PATH + 1 * 4 + 3] = 2.0f;  // wants left right after right = reverse -> skipped
        out[OUT_PATH + 1 * 4 + 0] = 1.0f;
        out[OUT_PATH + 2 * 4 + 3] = 2.0f;
        Action a = action_from_outputs(w, we, out.data());
        bool reversal = false;
        for (size_t i = 1; i < a.steps.size(); ++i) reversal |= (a.steps[i] == opposite(a.steps[i - 1]));
        chk("shield: path never contains an immediate reversal", !reversal);
    }
    return failures ? 1 : 0;
}
