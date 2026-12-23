#pragma once
#include <array>
#include <functional>
#include <optional>
#include <vector>

#include "bc/state.hpp"

namespace bc {

enum class ActionType { SUICIDE, MOVE, SPLIT };

struct Action {
    ActionType type = ActionType::SUICIDE;
    std::vector<Direction> steps;              // for MOVE: 1+ steps
    int split_amount = 0;                      // for SPLIT: length given to the child
    std::array<bool, 4> sonar_set = {false, false, false, false};   // indexed by Direction
    std::array<uint64_t, 4> sonar_value = {0, 0, 0, 0};
};

// A Controller decides what a single dragon does on its turn. Implemented by
// the ncurses manual UI and, separately, by simple placeholder "auto" bots.
// The engine calls it once per living dragon per turn; state is provided
// read-only (a real bot would only see a filtered view, but for local single-
// process play/testing we pass the full state).
using ControllerFn = std::function<Action(const GameState&, int dragon_id)>;

// Per-turn record, useful for rendering/logging/replay.
struct TurnLog {
    int dragon_id;
    Team team;
    Action action;
    bool died = false;
    DeathReason reason = DeathReason::NONE;
    std::vector<Pos> pearls_dropped;
    std::vector<int> split_child_id;  // 0 or 1 entries
    float pentalty = 0.0;
    int pearls_eaten = 0;             // pearls eaten by this dragon this turn
};

struct RoundLog {
    int round_num;
    std::vector<TurnLog> turns;
    std::vector<Pos> pearls_spawned;
};

// Number of moves a dragon of the given length may make in one turn without
// paying a segment: ceil(length / 4). Every step beyond this costs one segment.
inline int free_moves(int length) { return (length + 3) / 4; }

// Dragons with these ids are the queens of team A / team B respectively.
constexpr int QUEEN_ID_A = 0;
constexpr int QUEEN_ID_B = 1;

// Runs pearl-tick + every living dragon's turn for one round, calling `get_action`
// for each. Mutates `gs` in place. Returns a log of what happened (for the UI).
RoundLog step_round(GameState& gs, const ControllerFn& get_action);

// Applies death bookkeeping (pearl drop, removal) -- exposed for engine-internal
// use and unit tests.
void kill_dragon(GameState& gs, int dragon_id, DeathReason reason, std::vector<Pos>* dropped = nullptr);

// Where a head lands after crossing the PORTAL edge on side `dir` of tile `from`.
Pos portal_destination(const GameState& gs, Pos from, Direction dir);

// Checks game-over conditions (elimination; at round 500: queen length, then longest dragon, then total length) and sets gs.over/winner.
void check_game_over(GameState& gs);

// Ends the game right now and picks the winner by the official round-500 tiebreaks: longer queen
// (dead queen = 0), then longest living dragon, then total length, else a draw. check_game_over()
// calls this at round 500; training also uses it when a match is cut short by --max-rounds, so a
// truncated match is still won or lost on who is actually ahead instead of counting as a draw.
void resolve_by_tiebreak(GameState& gs);

}  // namespace bc
