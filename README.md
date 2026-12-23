# Battlecode "Deep Sea Dragons" — C++ simulation

A from-scratch reimplementation of the UNSW Battlecode ruleset
(https://game.battlecode.au/docs/overview), built to be played manually
(WASD + split) for testing, with a per-dragon switch to hand control to a
placeholder bot. This is step 1 toward RL: get the rules engine exactly
right and playable, before anything learns to play it.

## Build

Requires g++ (C++20) and SDL2 development files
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
| `W A S D` / arrows | Queue a move step. Queue several to sprint (each dragon gets `ceil(length/4)` free steps per turn; every step beyond that costs a segment). A green/red path preview shows where each step lands (red = fatal). |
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
  free moves = ceil(length/4) per turn, extra steps cost a segment; self-collision (checked against the pre-move body,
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

## What's a placeholder / not implemented

**The trained policy itself never sends or interprets sonar** (per your instruction) -- it has no
sonar output, and no protocol for decoding a payload's meaning. What it *does* have, honestly: the
observation includes whether it received any sonar messages this turn (count only, not decoded
content) and its own echo counts from casting -- since a real dragon would perceive those regardless
of whether its own program chooses to use sonar, e.g. if a human player or a different bot sends sonar
at it in a manual/mixed game. For our own trained-vs-trained or trained-vs-heuristic matches these
stay at zero, since neither side ever casts.

**Sprinting and split amount are learned** -- the network picks a direction (relative to its facing: forward, right, left; the observation is rotated so every dragon sees itself facing up, and moving straight back is never chosen), independently picks 1-8
steps to sprint in that direction, and (if it decides to split) picks the child's length as the least (2),
the most (length-2) or something between (see "Split sizes" below). Simplification: a sprint is always a straight line in one direction (the
network can't change direction mid-sprint within a single turn).

## What's a placeholder (by design, per your request)

- `src/bot.cpp`'s `heuristic_action_from_observation` — a simple "walk toward the nearest
  visible pearl, avoid obvious death" bot. This is only there so "auto" mode
  has something to simulate before/alongside a trained policy (`--policy-file`).
- No replay file format / spectator export yet.
- CPU-budget/timeout modeling (the real judge's WASM point system) is not
  simulated — irrelevant for a local RL environment.

## Machine learning: evolutionary training (`bin/train`)

A separate executable, `bin/train`, trains a small neural-network policy for the movement/split
behaviour described above (no sonar -- see Limitations) using an evolutionary algorithm (mutation +
selection, not gradient descent, so no backprop/PyTorch dependency; everything is plain C++).

### The network

**Observation filtering is now structurally enforced, not just a convention.** `Observation` (in
`include/bc/observation.hpp`) is a plain value type holding only the 7x7 vision window, the dragon's
own length/facing, its sonar inbox count, and its own echo counts -- it holds no reference to
`GameState` and can't be used to look anything else up. `build_observation()` is the *only* function
in the codebase allowed to read the full board to construct one of these. `policy_action_from_observation()`
and `heuristic_action_from_observation()` take *only* an `Observation` -- not `GameState` -- so it's a
compile error, not just a bug you could introduce, for either the trained network or the placeholder
bot to see outside a dragon's own vision/inbox/echo. (`policy_action()`/`heuristic_bot_action()` remain
as thin `GameState`-taking convenience wrappers for call sites like the engine loop and the interactive
game, but they do nothing except call `build_observation()` then the pure function above.)

While rebuilding this, the per-tile vision features became direction-specific: each tile now reports
kelp/portal presence on each of its 4 edges separately (13 features/tile) rather than one aggregated
"kelp nearby" flag (7 features/tile). The old aggregated version couldn't distinguish "the edge I'd
actually cross is blocked" from "some other edge of that tile has kelp", which was a real gap in the
placeholder bot's safety-checking (and would have limited what the trained network could learn about
precise movement). Input is now 7x7x13 (637) + length + facing (5) + inbox (2) + echo (5) = **649**
floats. **This is a breaking change**: matrices/checkpoints trained before this pass have a 348-input
architecture and are no longer compatible -- `bin/train` will refuse to resume such a checkpoint (with
a clear error) rather than silently misinterpret its weights; start fresh with `--fresh`.

It's a plain feedforward net (default hidden layers 64,32; set with `--hidden`) ending in 11 outputs --
this is the **fixed action encoding**, unchanged from before and mapping directly onto the manual UI's
`Action` struct: 4 move-direction scores (forward, right, back, left relative to facing; back is never chosen), MAX_SPRINT (8) sprint-length scores (1..8 steps in that direction), 1
split-trigger score, and 3 split-size scores (least, between, most -- see "Split sizes") used only if it
splits. The whole network is one flat vector of weights -- that's the "matrix" that evolves and gets
saved to a file.

### The training loop

Each **generation**:
1. **Evaluate in parallel**: every genome in the population plays `--matches` games against the
   current *training opponent* (a fixed reference network -- last generation's winner), spread across
   `--threads` worker threads. A genome's fitness is its average reward across those matches.
2. **Reward** per match (all configurable): `--reward-win` (default 200) if it won, `--reward-loss`
   (-100) if it lost, `--reward-death` (-30) *per dragon of yours that died*, and `--reward-pearl` (5)
   times the net length your team gained (pearls eaten), clamped to zero so dying doesn't turn pearl
   reward negative on top of the death penalty.
3. **Select**: the top genome becomes next generation's training opponent. The breeding pool is the
   top `--elite` genomes plus `--random-low` randomly-chosen lower achievers. The next generation is
   built by copying a random pool member and mutating it (`--mutation-sigma` = noise strength,
   `--mutation-rate` = fraction of weights touched) -- one slot always carries the current best
   through unmutated as well, so a generation can never do worse than its predecessor's peak.

**Self-play**: `--self-play-frac` (default 0.5) controls what fraction of each genome's matches are
played against a copy of *its own current weights* rather than the fixed reference opponent. Playing
only against a fixed target risks learning moves that beat that one opponent specifically rather than
playing well in general; mixing in literal self-play (both sides using the same weights) pushes toward
strategies that hold up against similar opponents too, which matters since in the real game every
dragon on a team runs the same program.

Run `--generations` of that, then the final trained network is written to `--output`.

### Usage

```
make bin/train
./bin/train --population 40 --matches 4 --generations 200 \
            --width 24 --height 24 --threads 8 \
            --checkpoint run1_checkpoint.txt --output run1_matrix.txt
```

Run `./bin/train --help` for the full flag list (population/selection, reward shaping, map options,
misc). Maps are regenerated procedurally each generation by default (same seeds across genomes within
a generation, so every genome that generation is judged on identical maps); pass `--map-file path.map`
to train on one fixed map instead (see "Loading map files" below).

### Checkpointing and resuming

Every generation, the *entire* population plus the training opponent is written to `--checkpoint`
(default `bc_checkpoint.txt`) -- not just the best genome, so evolution can continue exactly as if it
had never stopped. This is written to a temp file and only `rename()`d into place once fully written,
so the checkpoint on disk is always either the previous complete generation or the new complete one --
**never a half-written file**, even if the process is killed with `kill -9` mid-generation (tested:
see below). Re-running the same command line automatically resumes from that file; pass `--fresh` to
discard it and start over.

The **final trained matrix** (`--output`, default `bc_trained_matrix.txt`) is a separate, much smaller
file containing just the single best network, written once, only when `--generations` is reached (or
immediately if you resume a checkpoint that already reached it). This is deliberately not the same
file as the checkpoint: the checkpoint can hold an in-progress generation's whole population, but
`--output` only ever holds a fully-evaluated champion, so you never pick up a network from a
generation that was cut short.

Both files are plain text (see a `# comment` header, `ARCH w1,w2,...`, then whitespace/newline
separated numbers) -- open either in a text editor to inspect it.

I tested the crash/resume guarantee directly: started a long run, `kill -9`'d it mid-generation,
confirmed `bc_checkpoint.txt` still held the last fully-completed generation with no partial file left
behind, then resumed and confirmed it continued forward (never backward) to completion.

### Watching/playing a trained network

Load any matrix produced by `bin/train` into the actual game to see it play:

```
./bin/battlecode --auto --policy-file bc_trained_matrix.txt --policy-team B
```

- `--policy-team B` (default) puts the trained network on Team B only, so you can play against it
  manually (drop `--auto` to keep control of Team A yourself) or watch it against the heuristic bot.
- `--policy-team A` puts it on Team A instead; `--policy-team both` watches it play itself.
- Without `--auto`, only dragons you `M`/`O` hand to "auto" use it; team A stays yours by default.
- The event log (bottom right) records every death and its cause (`hit self`, `hit wall`, `no valid
  action` for an illegal split, etc.) as it happens, and the pearl-count/length readouts update live --
  this is the most direct way to see *why* a trained network behaves the way it does, not just *that*
  it won or lost. Toggle `V` (vision window) to see exactly what it can see at any moment.

A network trained for only a few generations will look close to random and often dies immediately to
illegal splits or self-collisions (this is expected -- fitness needs many generations to climb; watch
`best_fitness` in the training output or the fitness log below to gauge how trained it actually is
before reading too much into a few watched games).

### Tracking training progress over generations

Every generation, `bin/train` appends a line to `<checkpoint>.fitness_log.csv` (e.g.
`bc_checkpoint.txt.fitness_log.csv`): `generation,best_fitness,avg_fitness`. This is the file to graph
if you want to see whether training is actually improving (best_fitness should trend upward and
plateau; avg_fitness is noisier since it includes fresh mutations every generation, some of which will
be bad). It's plain CSV, so any spreadsheet, `pandas`, or `gnuplot -e "set datafile separator ','; plot
'file.csv' using 1:2 with lines"` will plot it directly; paste it into a chat with charting enabled and
it'll happily plot it for you too.

### Training speed

Two real bottlenecks were found and fixed while building the observation refactor:

- **Redundant map generation** was the biggest one. `play_match()` used to generate a fresh map for
  every single (genome, match) pair -- so with a population of 40, the identical map (same seed) was
  independently rebuilt 40 times over for every match slot, and map generation involves rejection-
  sampling loops over the whole grid for kelp/portals/pearl zones. `evaluate_generation()` now builds
  each generation's `--matches` maps once up front and every genome reuses a cheap copy. Measured
  directly (24x24 map, population 40, matches 4): the redundant work this eliminates per generation
  dropped from ~9.8ms to ~0.25ms, a ~40x cut in that specific cost (a wall-clock win for the whole run
  depends on how long matches actually run -- see tuning below).
- **The neural net's scratch buffers were being zero-filled on every single forward pass** (millions of
  times over a training run) even though every element is fully overwritten before being read. Now
  they're only resized, not zeroed.
- The Makefile now builds with `-O3` instead of `-O2` by default.

Tuning knobs, roughly in order of impact:
- `--threads`: set to your actual core count; this is what parallelizes match evaluation.
- `--max-rounds`: matches run until someone wins/dies or this cap -- lowering it (e.g. 200-300 instead
  of 500) during early experimentation cuts cost roughly proportionally, since most of the per-match
  time is simulating rounds and running the network twice per round (once per dragon).
- `--matches`: fewer matches per genome is faster but noisier fitness (a genome can get a lucky/unlucky
  map or opponent draw); `--self-play-frac` doesn't change the match count, just what fraction face a
  fixed vs. mirrored opponent.
- `--width`/`--height`: smaller maps mean fewer tiles to simulate and observe each turn.
- Population and generations both cost roughly linearly; there's no shortcut there beyond the above.

### Loading map files

`--map-file path.map` loads the **real official UNSW Battlecode `.map` format**
(https://game.battlecode.au/docs/map-files): `MAP`/`MAP_NAME`/`SYMMETRY`/`TILE`/`EDGE`/`DRAGON`
directives, including the documented edge-indexing scheme (alternating rows of horizontal/vertical
edges, each `width+1` long). This replaces the earlier placeholder format entirely. `save_map_file()`
writes the same format back out, so a map you generated procedurally can be exported, inspected, or
opened in the official map editor. Verified against the exact example from the docs page (decoded
`EDGE 0 1 -1` and `EDGE 12 2 3` to the specific tile edges the spec implies, and round-tripped a
generated map's edges/tiles/dragons through save+load with an exact match).

## Code layout

```
include/bc/types.hpp    Direction/Team/EdgeType/DeathReason enums, Pos, wrap math
include/bc/state.hpp    Edge, Dragon, GameState (map, dragons, pearls, portals)
include/bc/mapgen.hpp   Symmetric random map generator
include/bc/engine.hpp   Action, Controller signature, step_round() — the rules
include/bc/bot.hpp      Placeholder heuristic auto-bot
include/bc/memory.hpp   Per-dragon memory (dead-reckoned location, visits, pearls, encounters)
include/bc/sdl_ui.hpp   SDL2 window, rendering, manual-input loop
include/bc/font8x8_basic.h  public-domain bitmap font

src/*.cpp               Implementations
src/test_memory.cpp     Checks dead-reckoned memory position against the real head (make test)
src/test_headless.cpp   Engine-only smoke test (random bots, no window) — this
                         is also a good template for a future training loop,
                         since it shows how to drive step_round() headlessly.
```

## Next steps (not yet done)

All three items originally listed here are now done -- see "Machine learning: evolutionary training"
above: the observation-filtering layer is `include/bc/observation.hpp` (structurally enforced, not just
convention), the fixed action encoding is the network's 11-output layer mapping directly onto `Action`,
and the training loop is `bin/train` (population-based evolution with self-play and configurable reward
shaping around winning/losing/dying/pearl growth).

Remaining open items:
- No replay file format / spectator export.
- The trained network isn't yet wired into a proper tournament/evaluation harness (head-to-head win
  rate between two saved matrices, say) beyond watching it play in `bin/battlecode`.
- Sonar remains entirely unused by the trained policy (see "What's a placeholder" above).


## Safety shield (default on)

`policy.hpp` wraps the network in a rule-based filter that uses only the dragon's own
observation: it never steps into visible kelp or an occupied tile, never sprints further
than it can afford (keeps length >= 3), and never sprints blind past the 7x7 window unless
the steps are free. Without it, evolution spends most of its time learning not to crash
(games of ~4 rounds). Train and play with the same setting: `--no-shield` on both
`bin/train` and `bin/battlecode` turns it off. The shield cannot prevent being trapped in a
dead end, portal landings it can't see, or head-on fights -- those remain the network's job.


## Dragon memory (default on)

Dragons can now remember their own past and use it to choose moves. `include/bc/memory.hpp` keeps one
`DragonMemory` per dragon id (inside a `MemoryBank` that lives for one game). It is built only from
earlier observations and the dragon's own earlier actions, never from `GameState`, so it is something a
real dragon program could keep in its own variables.

What is remembered:
- **Location**: a dragon is never told its absolute position, so it dead-reckons one. The tile it woke
  on is (0,0), each committed step (including every tile of a sprint) is added in, wrapping at the map
  size. From that it knows where it is, where it started, and when it last stood on every tile.
- **Terrain/pearls**: every tile it has seen, and which tiles it last saw a pearl on (cleared when it
  sees the tile empty).
- **Encounters**: where and when it last saw an enemy segment, plus a decaying count of recent sightings.

Both controllers use it:
- **Neural policy**: 65 extra inputs (7x7 own-visit recency map, nearest remembered out-of-view pearl as a
  vector + age, last enemy encounter as vector + age, recent-encounter heat, vector back to start,
  never-seen fraction in each of the 4 directions, and how long it has been re-treading old tiles). They
  are rotated egocentrically with the rest of the observation. (Sizes below in "Full real-game inputs and outputs".)
- **Heuristic bot**: heads for remembered pearls when none are in view, explores toward unseen /
  least-recently-visited ground, and avoids stepping back toward a fresh enemy sighting.
  In a 200-game test on 24x24 maps the memory bot ate about 19% more pearls than the memoryless bot.

Portals are the hard case: a step through one teleports the head somewhere the dragon can't see. If a
step visibly crosses a portal, or a later view contradicts remembered terrain (kelp and portals never
move, so a mismatch proves the frame has drifted), the memory is wiped and a new frame starts. Frames
are never merged. A split child is a new program instance and starts with an empty memory.

Flags:
- `bin/train --memory | --no-memory` (default `--memory`). A resumed checkpoint keeps whatever it was
  trained with. Old memoryless checkpoints (652 inputs) still load and still train memoryless.
- `bin/battlecode` detects from the loaded network's input size whether it uses memory. `--no-memory`
  there turns memory off for the heuristic bot only.
- In the interactive game, manual turns are fed to the memory too, so handing a dragon to a bot with
  `M` doesn't leave its remembered position stale.

`make test` now also runs `bin/test_memory`, which plays games with memory-enabled bots and networks and
checks the dead-reckoned position against each dragon's real head every round (0 mismatches over about
100k checks, including across portals).


## Competition bot ("flock" v1.0B) in playback

`bin/battlecode` now drives auto dragons with the real competition bot by default. Its sources are in
`src/flock/`, **unmodified**. `src/flock_adapter.cpp` (`include/bc/flock_bot.hpp`) runs it unchanged:
each turn it builds exactly what the judge would send that dragon (the text protocol: `ROUND`, `DIR`,
`LENGTH`, `UNIT_COUNT`, sonar inbox, `ECHOES`, the 7x7 tiles with absolute coordinates, `DRAGON_BODIES`,
and the edge rows), feeds it to the bot's own parser and `execute_turn`, then converts the `MOVE` /
`SPLIT` / `SONAR` lines it prints into an `Action`. The bot therefore sees only its own window, inbox and
echoes, and keeps its own memory per dragon id (queen/worker roles, farming, flocking, sonar intention
packets, endgame consolidation and donation). A new game resets all of it. Rounds are numbered from 1 as in the
real game.

```
./bin/battlecode --auto                        # flock vs flock
./bin/battlecode --auto --bot heuristic        # old placeholder bot instead
./bin/battlecode --auto --policy-file m.txt --policy-team B   # trained net (B) vs flock (A)
```

Without `--auto` you still control Dragon #0; `M` / `O` hand dragons to the bot as before. `--bot heuristic`
restores the previous behaviour. The trained network and `bin/train` are unaffected.

`make test` runs `bin/test_flock` (flock vs heuristic and flock vs flock headless; checks the bot never
throws or emits an invalid action and that it beats the heuristic bot). The whole project is now built
with `-std=c++20` because the bot uses C++20 features. If the bot ever throws, that turn falls back to
the heuristic bot and an error is printed to stderr.


## Training against the competition bot

`bin/train` can now play part of every genome's matches against the competition bot ("flock",
`src/flock/`, the same one `bin/battlecode` uses) instead of a network:

```
./bin/train --flock-frac 0.25 ...     # default 0.25; 0 turns it off
```

Match slots are assigned by index, so every genome faces the same mix each generation: first the
`--self-play-frac` slots, then the `--flock-frac` slots (always at least one if the fraction is above 0),
then the slots against last generation's champion. As with all matches, each is played once per side. The
per-generation line reports how all genomes did against it, e.g. `vs flock bot (all genomes): 0 won, 5 lost,
19 drawn of 24 games`. Rewards are the usual ones, so beating or outliving the bot is what raises fitness.

Notes:
- The bot is a real search bot, much slower than a network opponent. Keep `--flock-frac` modest and
  `--max-rounds` low while experimenting.
- A match that stops at `--max-rounds` before round 500 is judged by the official tiebreaks, not left as a
  draw (see below), so "drawn" in that line only means a true tie.
- To let several training threads run the bot at once, `src/flock/helper.hpp` has one small patch: its
  globals are `thread_local` and its stdin/stdout can be redirected (default behaviour is unchanged). The rest
  of the bot is untouched. Verified: identical results with `--threads 1` and `--threads 4`.
- Checkpoints are unaffected, so a resumed run can turn the flag on or off.


## How a game is won (matches the official rules)

Per https://game.battlecode.au/docs/structure : a game lasts at most 500 rounds. A team is eliminated when
all its dragons die; the other team wins at once, and if both are eliminated in the same round it is a
draw. Otherwise, after round 500: (1) the longer queen wins (the queen is dragon 0 / 1, and a dead queen has
length 0, so a team whose queen died loses to one whose queen lives), (2) then the longest living dragon,
(3) then the greatest total length, (4) else a draw. `make test` runs `bin/test_rules`, which checks each of
these cases.

Training fix: `--max-rounds` (default 100) used to stop matches with no winner, so win/loss rewards never
reflected who was ahead and most matches scored as draws. A match cut short by the cap is now resolved with
the same tiebreaks as round 500 (`resolve_by_tiebreak()` in the engine), so the win/loss reward goes to the
team with the longer queen (then longest dragon, then total length). The rewards for keeping the queen alive
and long therefore matter during training, as they do in the real game.


## Split sizes

When the trained network decides to split, it now picks one of three child sizes with its three split
outputs (same output layer, same inputs, so saved networks and checkpoints still load; only the meaning of
those three outputs changed, so a network trained under the old 1/3-1/2-2/3 meaning will split differently):
- **least**: the child gets 2 segments,
- **most**: the child gets length-2 (the parent keeps 2),
- **between**: a size that slides from 2 toward length-2 with how strongly the network prefers "most" over
  "least" (equal preference gives the middle), always within the legal range.


## Full real-game inputs and outputs

The network now sees every field the real judge sends a dragon, and can issue every command the real game
accepts. **This is a breaking change**: input and output layers are bigger, so earlier checkpoints and
matrices no longer load (`bin/train` and `bin/battlecode` refuse them with a clear message; retrain with
`--fresh`). Input size is **1553** (1618 with the dragon-memory block), output size **344**.

**Inputs** (`include/bc/observation.hpp`), per turn:
- 7x7 window, 26 features per tile: pearl; kelp and portal on each of the 4 edges; **portal ID** per edge;
  ally/enemy body/head; **pearl spawn countdown** and "never spawns"; **ID of the dragon segment on the tile**,
  whether it is a **queen**, whether it is **my own body**, and that segment's **facing** (the protocol's
  per-part direction, portals included).
- Header: own **id**, **team**, absolute **head position**, **map size**, **unit limit**, round, length,
  heading, living dragons on my team, whether the ECHOES line was sent.
- Sonar: the 5 echo counts, how many messages arrived, and the **actual 64-bit value of the first 4 messages**
  (as bits, in arrival order).
- Optional dragon-memory block as before (`--no-memory` removes it).

**Outputs** (`include/bc/policy.hpp`, `action_from_outputs`):
- **MOVE**: a path of up to 16 steps where every step has its own direction (turns allowed mid-sprint), plus a
  step-count choice. Directions are relative to the starting heading.
- **SPLIT**: trigger plus child size anywhere in 2..length-2 (least / between / most, see "Split sizes").
- **SONAR**: each of the 4 rays (relative to heading) has its own send flag and its own **full 64-bit message**.
  Sonar goes out in the same turn as a move or a split, as in the real game.
- Not outputs: LOG/DOT/LINE/INDICATOR (replay decoration only) and "no action" (that is just dying). Reversing
  onto the neck or the previous step is never chosen because it is always fatal.
- The safety shield now works per step: each step is the best-scoring direction that is safe in the window (not
  kelp, not an occupied tile, not this path's own body); the sprint is cut where nothing safe is left, and steps
  beyond the window are only taken while they are free.

Notes: messages beyond the first 4 in an inbox are counted but their values are not shown; the sim's
sonar delivers a message to the first dragon the ray hits, as the engine already did. `make test` runs
`bin/test_io`, which checks these inputs against a real game and decodes hand-made outputs (paths, sonar bits,
splits, shield cases).
