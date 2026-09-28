#pragma once
#include <SDL.h>

#include <array>
#include <deque>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "bc/engine.hpp"

namespace bc {

enum class ControlMode { MANUAL, AUTO };

// SDL2 front-end: renders the board + HUD, and runs the per-dragon manual
// input loop. All state that main() needs to consult (who is manual vs auto,
// quit flag, ...) is public.
class SdlUI {
  public:
    SdlUI(int win_w, int win_h);
    ~SdlUI();
    SdlUI(const SdlUI&) = delete;
    SdlUI& operator=(const SdlUI&) = delete;

    // ---- session state shared with main ----
    std::unordered_map<int, ControlMode> control_mode;
    ControlMode default_new_mode = ControlMode::AUTO;
    bool quit = false;
    bool restart_requested = false;
    bool show_vision = true;
    bool show_zones = false;  // tint tiles that can ever spawn pearls
    bool paused = false;
    int delay_ms = 120;  // pause between rounds while nobody is manual
    int focus_id = 0;
    std::string shot_path;  // testing: save a BMP at first idle moment, then quit

    void push_log(const std::string& line);

    // Blocks (pumping SDL events) until the user finishes this dragon's turn.
    // Returns nullopt if the user handed the dragon to the bot or quit; the
    // caller then falls back to the bot / checks `quit`.
    std::optional<Action> manual_turn(const GameState& gs, int id);

    // Called between rounds: draws, handles global keys, waits `delay_ms`
    // (or indefinitely while paused).
    void idle_frame(const GameState& gs);

    // Shows the final result; returns when the user quits or asks for a restart.
    void game_over_screen(const GameState& gs, const std::string& message);

    bool save_screenshot(const std::string& path);
    void draw_now(const GameState& gs);  // one-off draw (no turn context)

  private:
    enum class Btn {
        UP, LEFT, DOWN, RIGHT, UNDO, CONFIRM, SPLIT, SPLIT_PLUS, SPLIT_MINUS, SPLIT_OK,
        SPLIT_CANCEL, SONAR_N, SONAR_E, SONAR_S, SONAR_W, AUTO_THIS, AUTO_ALL, VISION,
        ZONES, PAUSE, SPEED_UP, SPEED_DOWN, NEXT_FOCUS, QUIT, RESTART
    };
    struct Button {
        SDL_Rect r;
        Btn id;
    };
    struct TurnCtx {
        int id = -1;
        int length = 0;
        std::vector<Direction> steps;
        std::array<bool, 4> sonar_set = {false, false, false, false};
        std::array<uint64_t, 4> sonar_val = {0, 0, 0, 0};
        bool split_mode = false;
        int split_amount = 2;
        bool split_typed = false;
        bool done = false;
        std::optional<Action> result;
    };

    SDL_Window* win_ = nullptr;
    SDL_Renderer* ren_ = nullptr;
    SDL_Texture* font_ = nullptr;
    std::vector<Button> buttons_;
    std::deque<std::string> log_;
    int mouse_x_ = -1, mouse_y_ = -1;
    int frames_ = 0;
    bool game_over_ = false;
    std::string overlay_msg_;

    // layout (recomputed every draw, used for hit-testing)
    int map_x_ = 10, map_y_ = 10, tile_ = 10;
    int map_w_tiles_ = 0, map_h_tiles_ = 0;

    // drawing
    void draw(const GameState& gs, const TurnCtx* ctx);
    void text(int x, int y, const std::string& s, int scale, SDL_Color c);
    void fill(int x, int y, int w, int h, SDL_Color c);
    void frame(int x, int y, int w, int h, SDL_Color c);
    void disc(int cx, int cy, int r, SDL_Color c);
    void button(int x, int y, int w, int h, const std::string& label, Btn id, bool toggled = false,
                bool enabled = true, int scale = 1);

    // input
    bool pump_events(const GameState& gs, TurnCtx* ctx);  // returns true if any event handled
    void handle_key(SDL_Keycode k, const GameState& gs, TurnCtx* ctx);
    void apply_btn(Btn b, const GameState& gs, TurnCtx* ctx);
    void ensure_focus(const GameState& gs);
};

}  // namespace bc
