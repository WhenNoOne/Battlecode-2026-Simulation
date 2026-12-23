# Battlecode 2026 Simulation ("Deep Sea Dragons")

A from-scratch C++ implementation of the [UNSW Battlecode](https://game.battlecode.au/docs/overview)
ruleset, with a playable SDL2 interface, a rule-based bot and an evolutionary trainer for a
neural network policy.

## Features

- **Rules engine:** wrap-around symmetric maps, kelp and portals, sprinting, splitting, sonar,
  all death cases and the end-of-game tiebreaks.
- **Official map format:** load and save `.map` files.
- **Playable interface:** control dragons by hand, or hand any of them to a bot.
- **Bots:** a rule-based "flock" bot (queen/worker roles, flocking, farming, endgame behaviour)
  and a simpler heuristic bot.
- **Training:** a neural network evolved by mutation and selection, in plain C++ with no ML libraries.

## Build and test

Requires `g++` with C++20 and the SDL2 development files
(Ubuntu/Debian: `sudo apt install libsdl2-dev`, macOS: `brew install sdl2`).

```bash
make          # builds bin/battlecode (game) and bin/train (trainer)
make test     # builds and runs the engine, rules, memory, input/output and bot tests
```

## Play

```bash
./bin/battlecode                          # you control dragon #0
./bin/battlecode --auto                   # flock bot vs flock bot
./bin/battlecode --auto --bot heuristic   # use the simpler bot instead
./bin/battlecode --auto --policy-file bc_trained_matrix.txt --policy-team B   # trained network vs flock bot
```

Map options: `--width`, `--height`, `--seed`, `--symmetry x|y|xy`, `--len`, `--map-file`,
`--pearl-density`, `--pearl-mode c|s|m` (clustered, scattered, mixed) and `--gap-scale`.

| Key | Action |
|---|---|
| `W A S D` / arrows | Queue move steps (queue several to sprint) |
| `Backspace` | Undo the last queued step |
| `Enter` | Confirm the move |
| `P` | Split: choose the child's length, then `Enter` (`Esc` cancels) |
| `1 2 3 4` | Toggle sonar N/E/S/W |
| `M` / `O` | Hand one dragon / all dragons to the bot |
| `V` / `G` | Show the 7x7 vision window / pearl spawn zones |
| `Tab` or click | Change the focused dragon |
| `Space`, `+` / `-` | Pause / change playback speed |
| `R` / `Q` | New game (after game over) / quit |

## Train

```bash
./bin/train --population 40 --matches 4 --generations 200 --threads 8 \
            --checkpoint run1_checkpoint.txt --output run1_matrix.txt
```

Run `./bin/train --help` for all options.

Each generation, every network in the population plays matches that are scored on winning,
survival, pearls eaten and exploration. The best ones are kept and mutated to form the next
generation. Opponents are a mix of the network itself (self-play), the flock bot and the previous
generation's champion.

- **Partial observation:** the network sees only what a real dragon would: its 7x7 window, header
  information, sonar messages and echoes.
- **Memory** (on by default, `--no-memory` to disable): each dragon estimates its position and
  remembers visited tiles, pearls and enemy sightings.
- **Safety filter** (on by default, `--no-shield` to disable): blocks visibly fatal moves so
  training is not dominated by learning to avoid crashes.
- **Inputs and outputs:** 1553 inputs (1618 with memory) and 344 outputs covering movement,
  splitting and sonar.
- **Checkpoints:** the whole population is saved every generation, so training can be stopped and
  resumed. Progress is logged to `<checkpoint>.fitness_log.csv`.

## Limitations

- The judge's CPU budget is not simulated.
- There is no replay export or head-to-head evaluation tool for comparing trained networks.
- Only the first four sonar messages in an inbox are visible to the network.

## Code layout

```
include/bc/        headers: game state, engine, observation, memory, network, policy
src/               engine, map generation and loading, UI, trainer and tests
src/flock/         the rule-based flock bot
src/flock_adapter.cpp   connects the flock bot to the simulator
```
