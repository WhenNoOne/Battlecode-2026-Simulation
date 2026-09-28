#include <SDL.h>

#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>

#include "bc/bot.hpp"
#include "bc/engine.hpp"
#include "bc/mapgen.hpp"
#include "bc/sdl_ui.hpp"

using namespace bc;

namespace {

// Testing aid: push synthetic key presses (w a s d p m o v q, digits, '\n' = Enter,
// '<' = Backspace, '_' = Tab, ' ' = Space).
void inject_keys(const std::string& keys) {
    for (char c : keys) {
        SDL_Keycode k = SDLK_UNKNOWN;
        if (c == '\n') k = SDLK_RETURN;
        else if (c == '<') k = SDLK_BACKSPACE;
        else if (c == '_') k = SDLK_TAB;
        else if (c == ' ') k = SDLK_SPACE;
        else k = static_cast<SDL_Keycode>(c);  // lowercase letters & digits equal their keycodes
        SDL_Event e;
        SDL_zero(e);
        e.type = SDL_KEYDOWN;
        e.key.state = SDL_PRESSED;
        e.key.keysym.sym = k;
        SDL_PushEvent(&e);
    }
}

std::string action_str(const Action& a) {
    std::ostringstream ss;
    if (a.type == ActionType::MOVE) {
        ss << "move ";
        for (auto d : a.steps) ss << dir_char(d);
    } else if (a.type == ActionType::SPLIT) {
        ss << "split " << a.split_amount;
    } else {
        ss << "(no action)";
    }
    for (int i = 0; i < 4; ++i)
        if (a.sonar_set[i]) ss << " sonar" << dir_char(static_cast<Direction>(i));
    return ss.str();
}

}  // namespace

int main(int argc, char** argv) {
    MapGenOptions opt;
    opt.width = 24;
    opt.height = 24;
    bool all_auto = false;
    int stop_after_rounds = -1;
    std::string keys, shot;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--width") opt.width = std::atoi(next());
        else if (a == "--height") opt.height = std::atoi(next());
        else if (a == "--seed") opt.seed = static_cast<unsigned>(std::atoi(next()));
        else if (a == "--symmetry") { std::string s = next(); opt.symmetry = (s == "xy") ? 'b' : s[0]; }
        else if (a == "--pearl-density") opt.pearl_density = std::atof(next());
        else if (a == "--pearl-mode") { std::string m = next(); opt.pearl_mode = m.empty() ? 'm' : m[0]; }
        else if (a == "--gap-scale") opt.gap_scale = std::atof(next());
        else if (a == "--len") opt.dragon_length = std::atoi(next());
        else if (a == "--auto") all_auto = true;
        else if (a == "--rounds") stop_after_rounds = std::atoi(next());
        else if (a == "--keys") keys = next();
        else if (a == "--shot") shot = next();
        else if (a == "--help" || a == "-h") {
            std::printf("usage: battlecode [--width W] [--height H] [--seed N] [--symmetry x|y|xy] [--len START_LEN] [--auto]\n"
                        "              [--pearl-density 0..1] [--pearl-mode c|s|m] [--gap-scale F]\n"
                        "  test aids: [--keys STR] [--rounds N] [--shot FILE.bmp]\n");
            return 0;
        }
    }

    SdlUI ui(1240, 820);
    ui.shot_path = shot;
    if (!keys.empty()) inject_keys(keys);

    bool first_game = true;
    while (!ui.quit) {
        if (!first_game && opt.seed) opt.seed += 1;
        first_game = false;
        GameState gs = generate_symmetric_map(opt);

        ui.control_mode.clear();
        ui.control_mode[0] = all_auto ? ControlMode::AUTO : ControlMode::MANUAL;
        ui.control_mode[1] = ControlMode::AUTO;
        ui.default_new_mode = ControlMode::AUTO;
        ui.focus_id = 0;
        ui.push_log("New game. You control dragon #0 (Team A).");

        ControllerFn ctrl = [&](const GameState& state, int id) -> Action {
            Action suicide;
            if (ui.quit) return suicide;
            if (!ui.control_mode.count(id)) {
                // A split child inherits its parent's control mode (so splitting a
                // dragon you control gives you another dragon you control).
                int parent = state.dragons.at(id).parent_id;
                auto pit = parent >= 0 ? ui.control_mode.find(parent) : ui.control_mode.end();
                ui.control_mode[id] = pit != ui.control_mode.end() ? pit->second : ui.default_new_mode;
            }
            if (ui.control_mode[id] == ControlMode::AUTO) return heuristic_bot_action(state, id);
            auto r = ui.manual_turn(state, id);
            if (ui.quit) return suicide;
            if (!r) return heuristic_bot_action(state, id);  // handed to the bot this turn
            return *r;
        };

        int rounds_run = 0;
        while (!gs.over && !ui.quit) {
            RoundLog log = step_round(gs, ctrl);
            ++rounds_run;
            if (ui.quit) break;
            std::string rn = "R" + std::to_string(log.round_num) + " ";
            for (const auto& t : log.turns) {
                std::string who = "#" + std::to_string(t.dragon_id) + "(" + (t.team == Team::A ? "A" : "B") + ") ";
                auto m = ui.control_mode.find(t.dragon_id);
                if (m != ui.control_mode.end() && m->second == ControlMode::MANUAL && t.action.type != ActionType::SUICIDE)
                    ui.push_log(rn + who + action_str(t.action));
                if (!t.split_child_id.empty())
                    ui.push_log(rn + who + "split -> new #" + std::to_string(t.split_child_id[0]));
                if (t.died)
                    ui.push_log(rn + who + "DIED: " + death_reason_str(t.reason) + " (+" +
                                std::to_string(t.pearls_dropped.size()) + " pearls)");
            }

            if (stop_after_rounds >= 0 && rounds_run >= stop_after_rounds) {
                ui.draw_now(gs);
                if (!shot.empty()) ui.save_screenshot(shot);
                return 0;
            }

            bool any_manual = false;
            for (auto& [id, d] : gs.dragons)
                if (d.alive && ui.control_mode.count(id) && ui.control_mode[id] == ControlMode::MANUAL)
                    any_manual = true;
            if (!any_manual) ui.idle_frame(gs);
        }
        if (ui.quit) break;

        std::string msg = gs.winner ? std::string("GAME OVER - TEAM ") + (*gs.winner == Team::A ? "A" : "B") + " WINS"
                                    : "GAME OVER - DRAW";
        ui.game_over_screen(gs, msg);
        if (!ui.restart_requested) break;
    }
    return 0;
}
