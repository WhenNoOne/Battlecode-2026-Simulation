#pragma once
#include "bc/engine.hpp"
#include "bc/memory.hpp"
#include "bc/observation.hpp"

namespace bc {

// A simple heuristic bot: steps toward the nearest pearl within its 7x7 vision
// window if it can see one, avoiding kelp/dragon-body/self collisions; otherwise
// picks any safe direction. This exists purely so "auto" mode has something to
// simulate before/alongside a trained policy -- it is NOT meant to be strong play.
//
// heuristic_action_from_observation() takes ONLY an Observation (see
// observation.hpp) -- same enforcement as the trained policy, so this bot
// can't cheat either. heuristic_bot_action() is the GameState-taking
// convenience wrapper used by the engine/UI call sites.
Action heuristic_action_from_observation(const Observation& obs);
// With a MemoryBank the bot also uses what the dragon remembers (obs.mem): it heads for
// pearls it saw earlier and has since lost sight of, explores toward unseen / least-recently
// visited ground instead of wandering, and steers away from where it last met an enemy.
// Pass the same bank for every call within one game; nullptr = memoryless (old behaviour).
Action heuristic_bot_action(const GameState& gs, int dragon_id, MemoryBank* bank = nullptr);

}  // namespace bc
