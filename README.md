# Battlecode "Deep Sea Dragons" — C++ simulation

A from-scratch reimplementation of the UNSW Battlecode ruleset
(https://game.battlecode.au/docs/overview), built to be played manually
(WASD + split) for testing, with a per-dragon switch to hand control to a
placeholder bot. This is step 1 toward RL: get the rules engine exactly
right and playable, before anything learns to play it.

## Build

Requires g++ (C++17) and SDL2 development files
(Ubuntu/Debian: `sudo apt install libsdl2-dev`; macOS: `brew install sdl2`).
No other dependencies (the on-screen font is an embedded public-domain 8x8 bitmap font).

```
make            # builds bin/battlecode (the playable game)
make test       # builds + runs bin/test_headless (engine-only smoke test, no window)
```

## Play

```
./bin/battlecode [--width W] [--height H] [--seed N] [--symmetry x|y|xy] [--len START_LEN] [--auto]
                 [--pearl-density 0..1] [--pearl-mode c|s|m] [--gap-scale F]
```

Pearl options: only a fraction of tiles (`--pearl-density`, default 0.12) ever spawn pearls; the rest
never do (`max_gap` 0), matching the map-file format. `--pearl-mode` picks the layout: `c` clustered
patches (each patch has its own spawn rate), `s` scattered single tiles, `m` mixed (default).
`--gap-scale` multiplies all spawn gaps (2.0 = half as fast). Mirrored tiles share a zone/countdown,
so the layout is symmetric.

Opens an SDL window with the whole (wrap-around) map on the left and a control panel on the right.
You control **Dragon #0** (Team A); **Dragon #1** (Team B) starts on the placeholder bot.
`--auto` starts with every dragon on the bot.

### Controls (everything is also clickable)

| Key | Action |
|---|---|
| `W A S D` / arrows | Queue a move step. Queue several to sprint (each step after the first costs a segment). A green/red path preview shows where each step lands (red = fatal). |
| `Backspace` | Undo last queued step |
| `Enter` | Confirm the move |
| `P` | Split mode: type digits or `+`/`-`/Up/Down to pick the child's length, `Enter` to split, `Esc` to cancel |
| `1 2 3 4` | Toggle sonar N/E/S/W this turn |
| `M` | During your turn: hand this dragon to the bot. Between rounds: toggle the focused dragon manual/auto |
| `O` | Toggle ALL dragons (and new split children) between bots and manual |
| `V` | Toggle the 7x7 vision-window overlay for the focused dragon |
| `G` | Toggle the pearl-spawn-zone overlay (tints tiles that can ever spawn) |
| `Tab` / click a dragon | Change which dragon is focused (bot-only stretches) |
| `Space`, `+`/`-` | Pause / change speed while bots are playing |
| `R` / `Q` | New game (after game over) / quit |

A split child inherits its parent's control mode, so splitting a dragon you control gives you another
dragon you control (each manual dragon is prompted in ID order; a yellow corner marks manual heads).

Hover any tile to see its pearl-spawn countdown and gap range. Kelp is drawn as green
walls on tile edges; portals are magenta edges with a shared digit. Team A is cyan,
Team B is orange, heads are brighter with an eye showing facing.

## What's implemented (per the official spec)

- Map generation: random symmetric maps (vertical/horizontal/180°), wrap-around
  topology, kelp and portal edges, per-tile (mirrored) pearl-spawn countdowns.
- Turn/round order exactly as specified: pearl tick → dragons act in ascending
  ID order (split children appended and acting later the same round) →
  game-over check.
- Movement: single or multi-step ("sprint") moves, tail advance/pearl-eating,
  sprint segment cost, self-collision (checked against the pre-move body,
  including the not-yet-advanced tail), other-dragon collision, head-to-head
  mutual death, kelp = death, portal traversal (same-orientation partner edge,
  side-preserving).
- Splitting: parent/child length constraints, 64-dragons-per-team cap, child
  is the reversed rear segments, gets the next ID, acts later the same round.
- Sonar: 4 directional rays per turn, wraps, passes through portals, stops at
  kelp or the first dragon body (own included), own-body "total internal
  refraction" through the tail, `WIDTH+HEIGHT` range limit, next-turn delivery,
  echo counts (kelp/ally/ally_head/enemy/enemy_head).
- Death: all five causes, pearl-drop-on-death (every 2nd segment from the
  head, `ceil(len/2)` pearls).
- Scoring: elimination, simultaneous-elimination draw, and the round-500
  tiebreak (longest dragon, then total length, then draw).

## What's a placeholder (by design, per your request)

- `src/bot.cpp`'s `heuristic_bot_action` — a simple "walk toward the nearest
  visible pearl, avoid obvious death" bot. This is only there so "auto" mode
  has something to simulate. It's the seam where an RL policy will plug in
  later: swap out (or wrap) this function once training is in place.
- Vision is not yet enforced as an information boundary — since everything
  runs in one process for manual play/testing, controllers currently see the
  full `GameState`. When RL training starts, this matters a lot (agents must
  only see their 7x7 window + inbox + echoes), so the state→observation
  filtering will need to be added as its own step.
- No replay file format / spectator export yet.
- CPU-budget/timeout modeling (the real judge's WASM point system) is not
  simulated — irrelevant for a local RL environment.

## Code layout

```
include/bc/types.hpp    Direction/Team/EdgeType/DeathReason enums, Pos, wrap math
include/bc/state.hpp    Edge, Dragon, GameState (map, dragons, pearls, portals)
include/bc/mapgen.hpp   Symmetric random map generator
include/bc/engine.hpp   Action, Controller signature, step_round() — the rules
include/bc/bot.hpp      Placeholder heuristic auto-bot
include/bc/sdl_ui.hpp   SDL2 window, rendering, manual-input loop
include/bc/font8x8_basic.h  public-domain bitmap font

src/*.cpp               Implementations
src/test_headless.cpp   Engine-only smoke test (random bots, no window) — this
                         is also a good template for a future training loop,
                         since it shows how to drive step_round() headlessly.
```

## Next steps (not yet done)

1. Add an observation-filtering layer (7x7 vision + inbox + echoes only) so a
   policy can't cheat by seeing the full board.
2. Define a fixed-shape action encoding (the manual UI's `Action` struct is
   already the right target format).
3. Swap `heuristic_bot_action` for a policy call, and build the actual
   training loop (self-play, reward shaping around length/survival, etc.) —
   intentionally left out of this pass per your instructions.
