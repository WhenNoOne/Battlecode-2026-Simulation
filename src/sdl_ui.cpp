#include "bc/sdl_ui.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

#include "bc/font8x8_basic.h"  // public-domain 8x8 bitmap font (defines font8x8_basic)

namespace bc {

namespace {

const SDL_Color C_BG{12, 18, 32, 255};
const SDL_Color C_TILE_A{20, 30, 50, 255};
const SDL_Color C_TILE_B{24, 36, 60, 255};
const SDL_Color C_PEARL{255, 214, 90, 255};
const SDL_Color C_KELP{60, 200, 90, 255};
const SDL_Color C_PORTAL{200, 90, 240, 255};
const SDL_Color C_TEXT{215, 225, 240, 255};
const SDL_Color C_DIM{120, 135, 160, 255};
const SDL_Color C_WARN{255, 110, 110, 255};
const SDL_Color C_GOOD{120, 230, 150, 255};
const SDL_Color C_TEAM_A{60, 190, 230, 255};
const SDL_Color C_TEAM_B{240, 115, 90, 255};

SDL_Color brighten(SDL_Color c, int d) {
    auto cl = [](int v) { return static_cast<Uint8>(std::min(255, std::max(0, v))); };
    return SDL_Color{cl(c.r + d), cl(c.g + d), cl(c.b + d), c.a};
}

int wrapi(int v, int n) { return ((v % n) + n) % n; }

}  // namespace

// ---------------------------------------------------------------- lifecycle

SdlUI::SdlUI(int win_w, int win_h) {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        std::exit(1);
    }
    win_ = SDL_CreateWindow("Battlecode: Deep Sea Dragons (sim)", SDL_WINDOWPOS_CENTERED,
                             SDL_WINDOWPOS_CENTERED, win_w, win_h, SDL_WINDOW_RESIZABLE);
    if (!win_) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        std::exit(1);
    }
    ren_ = SDL_CreateRenderer(win_, -1, SDL_RENDERER_ACCELERATED);
    if (!ren_) ren_ = SDL_CreateRenderer(win_, -1, SDL_RENDERER_SOFTWARE);
    if (!ren_) {
        std::fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
        std::exit(1);
    }
    SDL_SetRenderDrawBlendMode(ren_, SDL_BLENDMODE_BLEND);

    // Font atlas: 128 glyphs x 8 px wide, 8 px tall, white on transparent.
    SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormat(0, 128 * 8, 8, 32, SDL_PIXELFORMAT_RGBA32);
    Uint32* px = static_cast<Uint32*>(surf->pixels);
    int pitch = surf->pitch / 4;
    for (int c = 0; c < 128; ++c)
        for (int r = 0; r < 8; ++r) {
            unsigned char row = static_cast<unsigned char>(font8x8_basic[c][r]);
            for (int b = 0; b < 8; ++b) {
                bool on = (row >> b) & 1;  // LSB = leftmost pixel
                px[r * pitch + c * 8 + b] = on ? SDL_MapRGBA(surf->format, 255, 255, 255, 255)
                                               : SDL_MapRGBA(surf->format, 0, 0, 0, 0);
            }
        }
    font_ = SDL_CreateTextureFromSurface(ren_, surf);
    SDL_SetTextureBlendMode(font_, SDL_BLENDMODE_BLEND);
    SDL_FreeSurface(surf);
}

SdlUI::~SdlUI() {
    if (font_) SDL_DestroyTexture(font_);
    if (ren_) SDL_DestroyRenderer(ren_);
    if (win_) SDL_DestroyWindow(win_);
    SDL_Quit();
}

void SdlUI::push_log(const std::string& line) {
    log_.push_back(line);
    while (log_.size() > 200) log_.pop_front();
}

// ------------------------------------------------------------ draw helpers

void SdlUI::text(int x, int y, const std::string& s, int scale, SDL_Color c) {
    SDL_SetTextureColorMod(font_, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(font_, c.a);
    int cx = x;
    for (char ch : s) {
        unsigned char u = static_cast<unsigned char>(ch);
        if (u >= 128) u = '?';
        SDL_Rect src{u * 8, 0, 8, 8};
        SDL_Rect dst{cx, y, 8 * scale, 8 * scale};
        SDL_RenderCopy(ren_, font_, &src, &dst);
        cx += 8 * scale;
    }
}

void SdlUI::fill(int x, int y, int w, int h, SDL_Color c) {
    SDL_SetRenderDrawColor(ren_, c.r, c.g, c.b, c.a);
    SDL_Rect r{x, y, w, h};
    SDL_RenderFillRect(ren_, &r);
}

void SdlUI::frame(int x, int y, int w, int h, SDL_Color c) {
    SDL_SetRenderDrawColor(ren_, c.r, c.g, c.b, c.a);
    SDL_Rect r{x, y, w, h};
    SDL_RenderDrawRect(ren_, &r);
}

void SdlUI::disc(int cx, int cy, int r, SDL_Color c) {
    SDL_SetRenderDrawColor(ren_, c.r, c.g, c.b, c.a);
    for (int dy = -r; dy <= r; ++dy) {
        int dx = static_cast<int>(std::sqrt(static_cast<double>(r * r - dy * dy)));
        SDL_RenderDrawLine(ren_, cx - dx, cy + dy, cx + dx, cy + dy);
    }
}

void SdlUI::button(int x, int y, int w, int h, const std::string& label, Btn id, bool toggled,
                   bool enabled, int scale) {
    bool hover = mouse_x_ >= x && mouse_x_ < x + w && mouse_y_ >= y && mouse_y_ < y + h;
    SDL_Color bg = toggled ? SDL_Color{55, 105, 175, 255} : SDL_Color{38, 48, 72, 255};
    if (hover && enabled) bg = brighten(bg, 25);
    if (!enabled) bg = SDL_Color{28, 32, 44, 255};
    fill(x, y, w, h, bg);
    frame(x, y, w, h, enabled ? SDL_Color{110, 130, 170, 255} : SDL_Color{60, 68, 88, 255});
    int tw = static_cast<int>(label.size()) * 8 * scale;
    text(x + (w - tw) / 2, y + (h - 8 * scale) / 2, label, scale, enabled ? C_TEXT : C_DIM);
    if (enabled) buttons_.push_back({SDL_Rect{x, y, w, h}, id});
}

// ------------------------------------------------------------------- draw

void SdlUI::draw(const GameState& gs, const TurnCtx* ctx) {
    buttons_.clear();
    int W, H;
    SDL_GetRendererOutputSize(ren_, &W, &H);
    SDL_SetRenderDrawColor(ren_, C_BG.r, C_BG.g, C_BG.b, 255);
    SDL_RenderClear(ren_);

    map_w_tiles_ = gs.width;
    map_h_tiles_ = gs.height;
    int panel_min = 380;
    int side = std::min(H - 20, W - panel_min - 30);
    tile_ = std::max(3, side / std::max(gs.width, gs.height));
    int mw = tile_ * gs.width, mh = tile_ * gs.height;
    map_x_ = 10;
    map_y_ = 10;
    const int T = tile_;

    auto tile_px = [&](Pos p) { return SDL_Point{map_x_ + p.x * T, map_y_ + p.y * T}; };

    // tiles
    for (int y = 0; y < gs.height; ++y)
        for (int x = 0; x < gs.width; ++x)
            fill(map_x_ + x * T, map_y_ + y * T, T, T, ((x + y) & 1) ? C_TILE_A : C_TILE_B);

    // pearl-spawn zones (tiles with max_gap > 0)
    if (show_zones) {
        for (int y = 0; y < gs.height; ++y)
            for (int x = 0; x < gs.width; ++x) {
                const GameState::Group& g = gs.groups[gs.group_id[y][x]];
                if (g.max_gap > 0) fill(map_x_ + x * T, map_y_ + y * T, T, T, SDL_Color{255, 200, 60, 38});
            }
    }

    // vision overlay for the focused dragon
    const Dragon* focus = nullptr;
    auto fit = gs.dragons.find(ctx ? ctx->id : focus_id);
    if (fit != gs.dragons.end() && fit->second.alive) focus = &fit->second;
    if (show_vision && focus) {
        Pos h = focus->head();
        for (int dy = -3; dy <= 3; ++dy)
            for (int dx = -3; dx <= 3; ++dx) {
                SDL_Point p = tile_px(Pos{wrapi(h.x + dx, gs.width), wrapi(h.y + dy, gs.height)});
                fill(p.x, p.y, T, T, SDL_Color{255, 255, 255, 22});
            }
    }

    // pearls
    for (const Pos& p : gs.pearls) {
        SDL_Point q = tile_px(p);
        disc(q.x + T / 2, q.y + T / 2, std::max(2, T * 3 / 10), C_PEARL);
    }

    // dragons
    for (const auto& [id, d] : gs.dragons) {
        if (!d.alive) continue;
        SDL_Color base = d.team == Team::A ? C_TEAM_A : C_TEAM_B;
        int inset = std::max(1, T / 8);
        bool is_focus = focus && focus->id == id;
        for (size_t i = 0; i < d.segments.size(); ++i) {
            Pos s = d.segments[i];
            SDL_Point q = tile_px(s);
            SDL_Color col = (i == 0) ? brighten(base, 45) : base;
            if (i > 0) col = brighten(base, -static_cast<int>(std::min<size_t>(i, 6)) * 6);
            fill(q.x + inset, q.y + inset, T - 2 * inset, T - 2 * inset, col);
            if (i + 1 < d.segments.size()) {  // connector to next segment when visually adjacent
                Pos n = d.segments[i + 1];
                if (std::abs(n.x - s.x) + std::abs(n.y - s.y) == 1) {
                    int x0 = std::min(s.x, n.x), y0 = std::min(s.y, n.y);
                    int x1 = std::max(s.x, n.x), y1 = std::max(s.y, n.y);
                    fill(map_x_ + x0 * T + inset, map_y_ + y0 * T + inset,
                         (x1 - x0 + 1) * T - 2 * inset, (y1 - y0 + 1) * T - 2 * inset, col);
                }
            }
            if (is_focus) frame(q.x, q.y, T, T, SDL_Color{255, 255, 255, 200});
        }
        // head: outline + eye toward facing
        SDL_Point hq = tile_px(d.head());
        frame(hq.x + inset, hq.y + inset, T - 2 * inset, T - 2 * inset, SDL_Color{255, 255, 255, 255});
        auto f = d.facing(gs.width, gs.height);
        if (f && T >= 8) {
            int dx, dy;
            delta(*f, dx, dy);
            int ex = hq.x + T / 2 + dx * (T / 4) - 1, ey = hq.y + T / 2 + dy * (T / 4) - 1;
            fill(ex, ey, std::max(2, T / 6), std::max(2, T / 6), SDL_Color{10, 10, 20, 255});
        }
        if (T >= 14) text(hq.x + 2, hq.y + 2, std::to_string(id), 1, SDL_Color{10, 10, 20, 255});
        auto mm = control_mode.find(id);
        if (mm != control_mode.end() && mm->second == ControlMode::MANUAL) {
            int ms = std::max(3, T / 4);
            fill(hq.x + T - ms - 1, hq.y + 1, ms, ms, SDL_Color{255, 235, 60, 255});  // yellow = manual
        }
    }

    // edges: kelp + portals (draw north/west edge of every tile, plus wrap-around borders)
    int th = std::max(2, T / 5);
    auto draw_h_edge = [&](int ex, int ey, const Edge& e) {  // horizontal edge at tile-col ex, row-line ey
        if (e.type == EdgeType::EMPTY) return;
        SDL_Color c = e.type == EdgeType::KELP ? C_KELP : C_PORTAL;
        fill(map_x_ + ex * T, map_y_ + ey * T - th / 2, T, th, c);
        if (e.type == EdgeType::PORTAL && T >= 10)
            text(map_x_ + ex * T + T / 2 - 4, map_y_ + ey * T - 4, std::to_string(e.portal_id % 10), 1,
                 SDL_Color{255, 255, 255, 255});
    };
    auto draw_v_edge = [&](int ex, int ey, const Edge& e) {
        if (e.type == EdgeType::EMPTY) return;
        SDL_Color c = e.type == EdgeType::KELP ? C_KELP : C_PORTAL;
        fill(map_x_ + ex * T - th / 2, map_y_ + ey * T, th, T, c);
        if (e.type == EdgeType::PORTAL && T >= 10)
            text(map_x_ + ex * T - 4, map_y_ + ey * T + T / 2 - 4, std::to_string(e.portal_id % 10), 1,
                 SDL_Color{255, 255, 255, 255});
    };
    for (int y = 0; y < gs.height; ++y)
        for (int x = 0; x < gs.width; ++x) {
            draw_h_edge(x, y, gs.horiz_edges[y][x]);
            draw_v_edge(x, y, gs.vert_edges[y][x]);
        }
    for (int x = 0; x < gs.width; ++x) draw_h_edge(x, gs.height, gs.horiz_edges[0][x]);
    for (int y = 0; y < gs.height; ++y) draw_v_edge(gs.width, y, gs.vert_edges[y][0]);

    // queued-move path preview
    int preview_cost = 0;
    if (ctx && !ctx->split_mode && focus) {
        Pos cur = focus->head();
        std::vector<Pos> body(focus->segments.begin(), focus->segments.end());
        for (size_t k = 0; k < ctx->steps.size(); ++k) {
            Direction d = ctx->steps[k];
            const Edge& e = gs.get_edge(cur, d);
            SDL_Point cp = tile_px(cur);
            if (e.type == EdgeType::KELP) {
                int ddx, ddy;
                delta(d, ddx, ddy);
                int ex = cp.x + T / 2 + ddx * T / 2, ey = cp.y + T / 2 + ddy * T / 2;
                fill(ex - 3, ey - 3, 7, 7, C_WARN);
                break;
            }
            Pos dest = e.type == EdgeType::PORTAL ? portal_destination(gs, cur, d)
                                                  : add_dir(cur, d, gs.width, gs.height);
            SDL_Point dp = tile_px(dest);
            bool bad = std::find(body.begin(), body.end(), dest) != body.end();
            const Occupant* occ = gs.occupant_at(dest);
            if (occ && occ->dragon_id != focus->id) bad = true;
            fill(dp.x, dp.y, T, T, bad ? SDL_Color{255, 80, 80, 110} : SDL_Color{120, 255, 160, 90});
            if (T >= 10) text(dp.x + T / 2 - 4, dp.y + T / 2 - 4, std::to_string(k + 1), 1, SDL_Color{255, 255, 255, 255});
            if (bad) break;
            if (gs.has_pearl(dest)) {
                // eating: tail stays; nothing to model for the preview beyond marking
            }
            cur = dest;
        }
        preview_cost = std::max(0, static_cast<int>(ctx->steps.size()) - free_moves(focus->length()));
    }

    // map border
    frame(map_x_ - 1, map_y_ - 1, mw + 2, mh + 2, SDL_Color{90, 105, 140, 255});

    // hovered tile
    int hover_tx = -1, hover_ty = -1;
    if (mouse_x_ >= map_x_ && mouse_y_ >= map_y_ && mouse_x_ < map_x_ + mw && mouse_y_ < map_y_ + mh) {
        hover_tx = (mouse_x_ - map_x_) / T;
        hover_ty = (mouse_y_ - map_y_) / T;
        frame(map_x_ + hover_tx * T, map_y_ + hover_ty * T, T, T, SDL_Color{255, 255, 120, 255});
    }

    // ---------------- side panel ----------------
    int px = map_x_ + mw + 20;
    int pw = W - px - 10;
    int py = 10;
    auto line = [&](const std::string& s, SDL_Color c = C_TEXT) {
        text(px, py, s, 1, c);
        py += 12;
    };

    text(px, py, "ROUND " + std::to_string(gs.round_num), 2, C_TEXT);
    py += 22;
    {
        int la = 0, lb = 0, ta = 0, tb = 0;
        for (auto& [id, d] : gs.dragons) {
            if (!d.alive) continue;
            if (d.team == Team::A) { ++la; ta += d.length(); } else { ++lb; tb += d.length(); }
        }
        line("Team A: " + std::to_string(la) + " dragons, total len " + std::to_string(ta), C_TEAM_A);
        line("Team B: " + std::to_string(lb) + " dragons, total len " + std::to_string(tb), C_TEAM_B);
    }
    py += 6;

    if (ctx) {
        text(px, py, "YOUR TURN: dragon #" + std::to_string(ctx->id), 1, SDL_Color{255, 235, 60, 255});
        py += 14;
    }
    if (focus) {
        auto mit = control_mode.find(focus->id);
        bool manual = mit != control_mode.end() && mit->second == ControlMode::MANUAL;
        std::ostringstream ss;
        ss << "Dragon #" << focus->id << " (Team " << (focus->team == Team::A ? 'A' : 'B') << ")  len "
           << focus->length() << "  " << (manual ? "[MANUAL]" : "[auto]");
        line(ss.str(), focus->team == Team::A ? C_TEAM_A : C_TEAM_B);
        auto f = focus->facing(gs.width, gs.height);
        ss.str("");
        ss << "head (" << focus->head().x << "," << focus->head().y << ")  facing "
           << (f ? dir_char(*f) : '?');
        line(ss.str());
        ss.str("");
        ss << "Inbox: ";
        if (focus->inbox.empty()) ss << "(none)";
        for (auto v : focus->inbox) ss << v << " ";
        line(ss.str());
        ss.str("");
        ss << "Echo: kelp " << focus->echo.kelp << "  ally " << focus->echo.ally << " (head "
           << focus->echo.ally_head << ")  enemy " << focus->echo.enemy << " (head "
           << focus->echo.enemy_head << ")";
        line(ss.str());
    } else {
        line("(no living dragon to focus)", C_DIM);
    }
    py += 6;

    if (hover_tx >= 0) {
        Pos hp{hover_tx, hover_ty};
        int t = gs.pearl_time(hp);
        std::ostringstream ss;
        ss << "Tile (" << hp.x << "," << hp.y << ")  pearl: "
           << (gs.has_pearl(hp) ? "present" : (t < 0 ? "never spawns" : "in " + std::to_string(t) + " rounds"));
        line(ss.str(), C_DIM);
        const GameState::Group& g = gs.groups[gs.group_id[hp.y][hp.x]];
        if (g.max_gap > 0) {
            ss.str("");
            ss << "  gap range " << g.min_gap << ".." << g.max_gap;
            line(ss.str(), C_DIM);
        }
    } else {
        line("(hover a tile for pearl timing)", C_DIM);
    }
    py += 8;

    // ---------------- buttons ----------------
    if (ctx) {
        std::ostringstream ss;
        if (ctx->split_mode) {
            line("SPLIT: child gets the rear segments", C_GOOD);
            line("child len = amount, parent keeps len-amount", C_DIM);
            py += 4;
            button(px, py, 44, 44, "-", Btn::SPLIT_MINUS, false, true, 3);
            text(px + 60, py + 12, std::to_string(ctx->split_amount), 3, C_TEXT);
            button(px + 140, py, 44, 44, "+", Btn::SPLIT_PLUS, false, true, 3);
            py += 54;
            button(px, py, 150, 34, "SPLIT! [Enter]", Btn::SPLIT_OK, true);
            button(px + 160, py, 120, 34, "Cancel [Esc]", Btn::SPLIT_CANCEL);
            py += 44;
            line("type digits, or Up/Down / +/- to adjust", C_DIM);
        } else {
            ss << "Queued: ";
            if (ctx->steps.empty()) ss << "(none)";
            for (auto d : ctx->steps) ss << dir_char(d);
            line(ss.str(), C_GOOD);
            ss.str("");
            ss << "Free moves: " << free_moves(ctx->length) << "  Sprint cost: " << preview_cost << " segment" << (preview_cost == 1 ? "" : "s");
            line(ss.str(), preview_cost >= ctx->length - 1 && preview_cost > 0 ? C_WARN : C_DIM);
            py += 4;
            int bx = px, by = py, bs = 46;
            button(bx + bs + 4, by, bs, bs, "W", Btn::UP, false, true, 2);
            button(bx, by + bs + 4, bs, bs, "A", Btn::LEFT, false, true, 2);
            button(bx + bs + 4, by + bs + 4, bs, bs, "<-", Btn::UNDO, false, true, 2);
            button(bx + 2 * (bs + 4), by + bs + 4, bs, bs, "D", Btn::RIGHT, false, true, 2);
            button(bx + bs + 4, by + 2 * (bs + 4), bs, bs, "S", Btn::DOWN, false, true, 2);
            int cx = bx + 3 * (bs + 4) + 16;
            button(cx, by, std::max(120, pw - (cx - px)), 50, "CONFIRM [Enter]", Btn::CONFIRM,
                   !ctx->steps.empty(), !ctx->steps.empty(), 1);
            button(cx, by + 58, std::max(120, pw - (cx - px)), 34, "Split [P]", Btn::SPLIT, false,
                   ctx->length >= 4);
            text(cx, by + 100, "Sonar (this turn):", 1, C_DIM);
            const char* names[4] = {"N[1]", "E[2]", "S[3]", "W[4]"};
            Btn sb[4] = {Btn::SONAR_N, Btn::SONAR_E, Btn::SONAR_S, Btn::SONAR_W};
            for (int i = 0; i < 4; ++i)
                button(cx + i * 56, by + 114, 52, 30, names[i], sb[i], ctx->sonar_set[i]);
            py = by + 3 * (bs + 4) + 8;
        }
    } else {
        button(px, py, 150, 32, "Toggle focus [M]", Btn::AUTO_THIS);
        button(px + 158, py, 150, 32, "Toggle ALL [O]", Btn::AUTO_ALL);
        py += 40;
        button(px, py, 100, 32, paused ? "Resume [Sp]" : "Pause [Sp]", Btn::PAUSE, paused);
        button(px + 108, py, 48, 32, "-", Btn::SPEED_DOWN);
        button(px + 160, py, 48, 32, "+", Btn::SPEED_UP);
        text(px + 216, py + 12, "speed " + std::to_string(delay_ms) + "ms", 1, C_DIM);
        py += 40;
        button(px, py, 150, 32, "Next dragon [Tab]", Btn::NEXT_FOCUS);
        py += 40;
    }
    {
        button(px, py, 150, 28, show_vision ? "Vision: ON [V]" : "Vision: off [V]", Btn::VISION, show_vision);
        button(px + 158, py, 150, 28, show_zones ? "Zones: ON [G]" : "Zones: off [G]", Btn::ZONES, show_zones);
        py += 34;
        if (ctx) {
            button(px, py, 150, 28, "Hand to bot [M]", Btn::AUTO_THIS);
            button(px + 158, py, 150, 28, "ALL to bots [O]", Btn::AUTO_ALL);
        }
        py += 34;
    }

    // ---------------- log ----------------
    text(px, py, "Event log", 1, C_DIM);
    py += 12;
    int max_lines = std::max(0, (H - py - 10) / 12);
    int start = std::max(0, static_cast<int>(log_.size()) - max_lines);
    for (int i = start; i < static_cast<int>(log_.size()); ++i) {
        std::string s = log_[i];
        size_t maxc = static_cast<size_t>(std::max(10, pw / 8));
        if (s.size() > maxc) s = s.substr(0, maxc);
        text(px, py, s, 1, C_TEXT);
        py += 12;
    }

    if (game_over_) {
        fill(0, H / 2 - 60, W, 120, SDL_Color{0, 0, 0, 200});
        int tw = static_cast<int>(overlay_msg_.size()) * 16;
        text((W - tw) / 2, H / 2 - 30, overlay_msg_, 2, SDL_Color{255, 240, 150, 255});
        std::string hint = "[R] new game    [Q] quit";
        text((W - static_cast<int>(hint.size()) * 8) / 2, H / 2 + 12, hint, 1, C_TEXT);
    }

    SDL_RenderPresent(ren_);
    ++frames_;
}

void SdlUI::draw_now(const GameState& gs) { draw(gs, nullptr); }

// ------------------------------------------------------------------ input

void SdlUI::ensure_focus(const GameState& gs) {
    auto it = gs.dragons.find(focus_id);
    if (it != gs.dragons.end() && it->second.alive) return;
    for (auto& [id, d] : gs.dragons)
        if (d.alive) {
            focus_id = id;
            return;
        }
}

void SdlUI::apply_btn(Btn b, const GameState& gs, TurnCtx* ctx) {
    auto in_split = [&] { return ctx && ctx->split_mode; };
    switch (b) {
        case Btn::UP: case Btn::LEFT: case Btn::DOWN: case Btn::RIGHT:
            if (ctx && !ctx->split_mode && ctx->steps.size() < 32) {
                Direction d = b == Btn::UP ? Direction::NORTH : b == Btn::RIGHT ? Direction::EAST
                            : b == Btn::DOWN ? Direction::SOUTH : Direction::WEST;
                ctx->steps.push_back(d);
            }
            break;
        case Btn::UNDO:
            if (ctx && !ctx->split_mode && !ctx->steps.empty()) ctx->steps.pop_back();
            break;
        case Btn::CONFIRM:
            if (ctx && !ctx->split_mode && !ctx->steps.empty()) {
                Action a;
                a.type = ActionType::MOVE;
                a.steps = ctx->steps;
                a.sonar_set = ctx->sonar_set;
                a.sonar_value = ctx->sonar_val;
                ctx->result = a;
                ctx->done = true;
            }
            break;
        case Btn::SPLIT:
            if (ctx && !ctx->split_mode && ctx->length >= 4) {
                ctx->split_mode = true;
                ctx->split_typed = false;
                ctx->split_amount = std::max(2, std::min(ctx->length - 2, ctx->length / 2));
            }
            break;
        case Btn::SPLIT_PLUS:
            if (in_split()) ctx->split_amount = std::min(ctx->length - 2, ctx->split_amount + 1);
            break;
        case Btn::SPLIT_MINUS:
            if (in_split()) ctx->split_amount = std::max(2, ctx->split_amount - 1);
            break;
        case Btn::SPLIT_OK:
            if (in_split()) {
                Action a;
                a.type = ActionType::SPLIT;
                a.split_amount = ctx->split_amount;
                a.sonar_set = ctx->sonar_set;
                a.sonar_value = ctx->sonar_val;
                ctx->result = a;
                ctx->done = true;
            }
            break;
        case Btn::SPLIT_CANCEL:
            if (in_split()) ctx->split_mode = false;
            break;
        case Btn::SONAR_N: case Btn::SONAR_E: case Btn::SONAR_S: case Btn::SONAR_W:
            if (ctx && !ctx->split_mode) {
                int i = b == Btn::SONAR_N ? 0 : b == Btn::SONAR_E ? 1 : b == Btn::SONAR_S ? 2 : 3;
                ctx->sonar_set[i] = !ctx->sonar_set[i];
                ctx->sonar_val[i] = static_cast<uint64_t>(gs.round_num + 1);
            }
            break;
        case Btn::AUTO_THIS:
            if (ctx) {
                control_mode[ctx->id] = ControlMode::AUTO;
                ctx->result.reset();
                ctx->done = true;
            } else {
                ensure_focus(gs);
                auto& m = control_mode[focus_id];
                m = (m == ControlMode::AUTO) ? ControlMode::MANUAL : ControlMode::AUTO;
                push_log("Dragon #" + std::to_string(focus_id) + " -> " +
                         (m == ControlMode::MANUAL ? "MANUAL" : "auto"));
            }
            break;
        case Btn::AUTO_ALL: {
            bool any_manual = default_new_mode == ControlMode::MANUAL;
            for (auto& [id, d] : gs.dragons)
                if (d.alive && control_mode.count(id) && control_mode[id] == ControlMode::MANUAL)
                    any_manual = true;
            ControlMode target = any_manual ? ControlMode::AUTO : ControlMode::MANUAL;
            for (auto& [id, d] : gs.dragons)
                if (d.alive) control_mode[id] = target;
            default_new_mode = target;
            push_log(std::string("ALL dragons -> ") + (target == ControlMode::MANUAL ? "MANUAL" : "auto"));
            if (ctx && target == ControlMode::AUTO) {
                ctx->result.reset();
                ctx->done = true;
            }
            break;
        }
        case Btn::VISION: show_vision = !show_vision; break;
        case Btn::ZONES: show_zones = !show_zones; break;
        case Btn::PAUSE: paused = !paused; break;
        case Btn::SPEED_UP: delay_ms = std::max(0, delay_ms - (delay_ms > 100 ? 40 : 10)); break;
        case Btn::SPEED_DOWN: delay_ms = std::min(1500, delay_ms + (delay_ms >= 100 ? 40 : 10)); break;
        case Btn::NEXT_FOCUS: {
            if (ctx) break;
            std::vector<int> ids = gs.living_ids_sorted();
            if (ids.empty()) break;
            auto it = std::upper_bound(ids.begin(), ids.end(), focus_id);
            focus_id = it == ids.end() ? ids.front() : *it;
            break;
        }
        case Btn::QUIT:
            quit = true;
            if (ctx) ctx->done = true;
            break;
        case Btn::RESTART:
            if (game_over_) restart_requested = true;
            break;
    }
}

void SdlUI::handle_key(SDL_Keycode k, const GameState& gs, TurnCtx* ctx) {
    bool split = ctx && ctx->split_mode;
    if (split) {
        if (k >= SDLK_0 && k <= SDLK_9) {
            int dgt = static_cast<int>(k - SDLK_0);
            ctx->split_amount = ctx->split_typed ? std::min(999, ctx->split_amount * 10 + dgt) : dgt;
            ctx->split_typed = true;
            ctx->split_amount = std::max(2, std::min(ctx->length - 2, ctx->split_amount));
            return;
        }
        switch (k) {
            case SDLK_UP: case SDLK_PLUS: case SDLK_EQUALS: case SDLK_KP_PLUS:
                apply_btn(Btn::SPLIT_PLUS, gs, ctx); return;
            case SDLK_DOWN: case SDLK_MINUS: case SDLK_KP_MINUS:
                apply_btn(Btn::SPLIT_MINUS, gs, ctx); return;
            case SDLK_RETURN: case SDLK_KP_ENTER: apply_btn(Btn::SPLIT_OK, gs, ctx); return;
            case SDLK_ESCAPE: apply_btn(Btn::SPLIT_CANCEL, gs, ctx); return;
            case SDLK_BACKSPACE:
                ctx->split_amount = std::max(2, ctx->split_amount / 10);
                return;
            default: break;
        }
    }
    switch (k) {
        case SDLK_w: case SDLK_UP: apply_btn(Btn::UP, gs, ctx); break;
        case SDLK_a: case SDLK_LEFT: apply_btn(Btn::LEFT, gs, ctx); break;
        case SDLK_s: case SDLK_DOWN: apply_btn(Btn::DOWN, gs, ctx); break;
        case SDLK_d: case SDLK_RIGHT: apply_btn(Btn::RIGHT, gs, ctx); break;
        case SDLK_BACKSPACE: apply_btn(Btn::UNDO, gs, ctx); break;
        case SDLK_RETURN: case SDLK_KP_ENTER: apply_btn(Btn::CONFIRM, gs, ctx); break;
        case SDLK_p: apply_btn(Btn::SPLIT, gs, ctx); break;
        case SDLK_1: apply_btn(Btn::SONAR_N, gs, ctx); break;
        case SDLK_2: apply_btn(Btn::SONAR_E, gs, ctx); break;
        case SDLK_3: apply_btn(Btn::SONAR_S, gs, ctx); break;
        case SDLK_4: apply_btn(Btn::SONAR_W, gs, ctx); break;
        case SDLK_m: apply_btn(Btn::AUTO_THIS, gs, ctx); break;
        case SDLK_o: apply_btn(Btn::AUTO_ALL, gs, ctx); break;
        case SDLK_v: apply_btn(Btn::VISION, gs, ctx); break;
        case SDLK_g: apply_btn(Btn::ZONES, gs, ctx); break;
        case SDLK_TAB: apply_btn(Btn::NEXT_FOCUS, gs, ctx); break;
        case SDLK_SPACE: apply_btn(Btn::PAUSE, gs, ctx); break;
        case SDLK_PLUS: case SDLK_EQUALS: case SDLK_KP_PLUS: apply_btn(Btn::SPEED_UP, gs, ctx); break;
        case SDLK_MINUS: case SDLK_KP_MINUS: apply_btn(Btn::SPEED_DOWN, gs, ctx); break;
        case SDLK_r: apply_btn(Btn::RESTART, gs, ctx); break;
        case SDLK_q: apply_btn(Btn::QUIT, gs, ctx); break;
        default: break;
    }
}

bool SdlUI::pump_events(const GameState& gs, TurnCtx* ctx) {
    bool any = false;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        any = true;
        switch (e.type) {
            case SDL_QUIT:
                quit = true;
                if (ctx) ctx->done = true;
                break;
            case SDL_KEYDOWN:
                if (!e.key.repeat || (ctx && ctx->split_mode)) handle_key(e.key.keysym.sym, gs, ctx);
                else if (e.key.repeat && e.key.keysym.sym == SDLK_BACKSPACE) handle_key(e.key.keysym.sym, gs, ctx);
                break;
            case SDL_MOUSEMOTION:
                mouse_x_ = e.motion.x;
                mouse_y_ = e.motion.y;
                break;
            case SDL_MOUSEBUTTONDOWN:
                if (e.button.button == SDL_BUTTON_LEFT) {
                    mouse_x_ = e.button.x;
                    mouse_y_ = e.button.y;
                    bool hit = false;
                    for (const Button& b : buttons_) {
                        if (mouse_x_ >= b.r.x && mouse_x_ < b.r.x + b.r.w && mouse_y_ >= b.r.y &&
                            mouse_y_ < b.r.y + b.r.h) {
                            apply_btn(b.id, gs, ctx);
                            hit = true;
                            break;
                        }
                    }
                    if (!hit && !ctx) {  // click a dragon on the map to focus it
                        int mx = mouse_x_ - map_x_, my = mouse_y_ - map_y_;
                        if (mx >= 0 && my >= 0 && mx / tile_ < map_w_tiles_ && my / tile_ < map_h_tiles_) {
                            const Occupant* occ = gs.occupant_at(Pos{mx / tile_, my / tile_});
                            if (occ) focus_id = occ->dragon_id;
                        }
                    }
                }
                break;
            default: break;
        }
        if (quit || (ctx && ctx->done)) break;
    }
    return any;
}

bool SdlUI::save_screenshot(const std::string& path) {
    int W, H;
    SDL_GetRendererOutputSize(ren_, &W, &H);
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, W, H, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!s) return false;
    SDL_RenderReadPixels(ren_, nullptr, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch);
    bool ok = SDL_SaveBMP(s, path.c_str()) == 0;
    SDL_FreeSurface(s);
    return ok;
}

// -------------------------------------------------------------- main loops

std::optional<Action> SdlUI::manual_turn(const GameState& gs, int id) {
    TurnCtx ctx;
    ctx.id = id;
    ctx.length = gs.dragons.at(id).length();
    focus_id = id;
    bool prev_events = true;
    while (!ctx.done && !quit) {
        bool had = pump_events(gs, &ctx);
        if (ctx.done || quit) break;
        draw(gs, &ctx);
        if (!shot_path.empty() && !had && !prev_events && frames_ >= 3) {
            save_screenshot(shot_path);  // screenshot the frame we just presented (with queued preview)
            shot_path.clear();
            quit = true;
            break;
        }
        prev_events = had;
        SDL_Delay(8);
    }
    if (quit) return std::nullopt;
    return ctx.result;
}

void SdlUI::idle_frame(const GameState& gs) {
    ensure_focus(gs);
    Uint32 until = SDL_GetTicks() + static_cast<Uint32>(delay_ms);
    do {
        pump_events(gs, nullptr);
        ensure_focus(gs);
        draw(gs, nullptr);
        if (quit) return;
        SDL_Delay(8);
    } while (paused || SDL_GetTicks() < until);
}

void SdlUI::game_over_screen(const GameState& gs, const std::string& message) {
    game_over_ = true;
    overlay_msg_ = message;
    restart_requested = false;
    bool prev = true;
    while (!quit && !restart_requested) {
        bool had = pump_events(gs, nullptr);
        draw(gs, nullptr);
        if (!shot_path.empty() && !had && !prev && frames_ >= 3) {
            save_screenshot(shot_path);
            shot_path.clear();
            quit = true;
            break;
        }
        prev = had;
        SDL_Delay(16);
    }
    game_over_ = false;
}

}  // namespace bc
