#pragma once
#include <memory>

#include "bc/engine.hpp"

namespace bc {

// Runs the competition bot ("flock", v1.0B, sources unmodified in src/flock/) inside the simulator.
//
// Each call rebuilds exactly what the real judge would send that dragon this turn -- the same
// text protocol (ROUND/DIR/LENGTH/UNIT_COUNT/NUM_MSGS/ECHOES/vision tiles/DRAGON_BODIES/edge rows)
// -- and feeds it to the bot's own parser (unswbc::update) and turn logic (flock::execute_turn).
// The MOVE / SPLIT / SONAR lines the bot prints are then captured and turned into an Action.
// So the bot sees only its 7x7 window, absolute coordinates, its sonar inbox and echoes, and
// keeps its own per-dragon memory between turns, just as in a real match.
//
// One FlockBot serves every dragon of a game (each id gets its own persistent bot state).
// Call reset() when a new game starts. Not thread-safe (the bot code uses global pointers).
class FlockBot {
  public:
    FlockBot();
    ~FlockBot();
    FlockBot(const FlockBot&) = delete;
    FlockBot& operator=(const FlockBot&) = delete;

    void reset();
    Action act(const GameState& gs, int dragon_id);

    // Last error text if the bot threw (it then falls back to a single safe-ish step); empty if none.
    const std::string& last_error() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace bc
