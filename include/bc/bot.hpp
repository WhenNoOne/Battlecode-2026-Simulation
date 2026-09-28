#pragma once
#include "bc/engine.hpp"

namespace bc {

// A simple heuristic bot: steps toward the nearest pearl within its 7x7 vision
// window if it can see one, avoiding kelp/dragon-body/self collisions; otherwise
// picks any safe direction. This exists purely so "auto" mode has something to
// simulate before the RL policy replaces it -- it is NOT meant to be strong play.
Action heuristic_bot_action(const GameState& gs, int dragon_id);

}  // namespace bc
