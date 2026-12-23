#include "bc/flock_bot.hpp"

#include <cstdio>
#include <iostream>
#include <map>
#include <sstream>

#include "bc/bot.hpp"
#include "flock/strategy.hpp"

namespace bc {

namespace {

// Points the bot's (thread-local) input/output streams at in-memory buffers for one turn.
struct StreamSwap {
    std::istringstream in;
    std::ostringstream out;
    std::istream* old_in;
    std::ostream* old_out;
    explicit StreamSwap(const std::string& text) : in(text), old_in(unswbc::in_stream), old_out(unswbc::out_stream) {
        unswbc::in_stream = &in;
        unswbc::out_stream = &out;
    }
    ~StreamSwap() {
        unswbc::in_stream = old_in;
        unswbc::out_stream = old_out;
    }
};

char dir_letter(Direction d) {
    switch (d) {
        case Direction::NORTH: return 'N';
        case Direction::EAST: return 'E';
        case Direction::SOUTH: return 'S';
        default: return 'W';
    }
}

bool letter_dir(char c, Direction& out) {
    switch (c) {
        case 'N': out = Direction::NORTH; return true;
        case 'E': out = Direction::EAST; return true;
        case 'S': out = Direction::SOUTH; return true;
        case 'W': out = Direction::WEST; return true;
        default: return false;
    }
}

// Where one step in direction d from `from` lands (portals included), or false if kelp blocks it.
bool step_dest(const GameState& gs, Pos from, Direction d, Pos& dest) {
    const Edge& e = gs.get_edge(from, d);
    if (e.type == EdgeType::KELP) return false;
    dest = e.type == EdgeType::PORTAL ? portal_destination(gs, from, d) : add_dir(from, d, gs.width, gs.height);
    return true;
}

// Direction segment `i` of a dragon steps in to reach segment i-1 (i.e. "towards the head").
// For the head (i == 0) that is its heading, taken from the neck -> head link.
Direction link_dir(const GameState& gs, const Dragon& dr, size_t i) {
    size_t seg = i == 0 ? 1 : i;
    if (seg >= dr.segments.size()) return Direction::NORTH;
    for (Direction d : ALL_DIRS) {
        Pos dest;
        if (step_dest(gs, dr.segments[seg], d, dest) && dest == dr.segments[seg - 1]) return d;
    }
    return Direction::NORTH;
}

}  // namespace

struct FlockBot::Impl {
    struct PerDragon {
        std::unique_ptr<unswbc::Controller> ct;
        flock::Memory memory;
    };
    std::unique_ptr<unswbc::Game> game;
    std::map<int, PerDragon> dragons;
    std::string error;
    bool reported = false;

    std::string build_protocol(const GameState& gs, const Dragon& self) const {
        constexpr int R = 3, S = 7;
        std::ostringstream o;
        Pos head = self.head();
        o << "ROUND " << gs.round_num + 1 << "\n";  // the real game counts rounds from 1
        o << "DIR " << dir_letter(link_dir(gs, self, 0)) << "\n";
        o << "LENGTH " << self.length() << "\n";
        int units = 0;
        for (const auto& [id, d] : gs.dragons)
            if (d.alive && d.team == self.team) ++units;
        o << "UNIT_COUNT " << units << "\n";
        o << "NUM_MSGS " << self.inbox.size() << "\n";
        for (uint64_t m : self.inbox) o << m << "\n";
        const SonarEcho& e = self.echo;
        if (e.kelp || e.ally || e.ally_head || e.enemy || e.enemy_head)
            o << "ECHOES " << e.kelp << " " << e.ally << " " << e.ally_head << " " << e.enemy << " " << e.enemy_head << "\n";

        auto tile_pos = [&](int lx, int ly) { return Pos{wrap(head.x + lx - R, gs.width), wrap(head.y + ly - R, gs.height)}; };
        for (int ly = 0; ly < S; ++ly)
            for (int lx = 0; lx < S; ++lx) {
                Pos p = tile_pos(lx, ly);
                o << p.x << " " << p.y << " " << (gs.has_pearl(p) ? 1 : 0) << " " << gs.pearl_time(p) << "\n";
            }

        std::ostringstream parts;
        int nparts = 0;
        for (int ly = 0; ly < S; ++ly)
            for (int lx = 0; lx < S; ++lx) {
                Pos p = tile_pos(lx, ly);
                const Occupant* occ = gs.occupant_at(p);
                if (!occ) continue;
                const Dragon& od = gs.dragons.at(occ->dragon_id);
                parts << (od.team == Team::A ? 'A' : 'B') << " " << od.id << " " << p.x << " " << p.y << " "
                      << dir_letter(link_dir(gs, od, static_cast<size_t>(occ->segment_index))) << " "
                      << (occ->segment_index == 0 ? 1 : 0) << "\n";
                ++nparts;
            }
        o << "DRAGON_BODIES " << nparts << "\n" << parts.str();

        auto edge_str = [&](const Edge& ed) -> std::string {
            if (ed.type == EdgeType::KELP) return "w";
            if (ed.type == EdgeType::PORTAL) return std::to_string(ed.portal_id);
            return ".";
        };
        for (int y = 0; y <= S; ++y) {  // horizontal edges: row y is the north edge of tile row y (south edge for y == S)
            for (int x = 0; x < S; ++x) {
                const Edge& ed = y < S ? gs.get_edge(tile_pos(x, y), Direction::NORTH)
                                       : gs.get_edge(tile_pos(x, S - 1), Direction::SOUTH);
                o << edge_str(ed) << (x + 1 < S ? " " : "\n");
            }
        }
        for (int y = 0; y < S; ++y) {  // vertical edges: west edge of each tile, then the east edge of the last
            for (int x = 0; x <= S; ++x) {
                const Edge& ed = x < S ? gs.get_edge(tile_pos(x, y), Direction::WEST)
                                       : gs.get_edge(tile_pos(S - 1, y), Direction::EAST);
                o << edge_str(ed) << (x < S ? " " : "\n");
            }
        }
        return o.str();
    }
};

FlockBot::FlockBot() : impl_(std::make_unique<Impl>()) {}
FlockBot::~FlockBot() = default;

void FlockBot::reset() {
    impl_->dragons.clear();
    impl_->game.reset();
    impl_->error.clear();
    impl_->reported = false;
}

const std::string& FlockBot::last_error() const { return impl_->error; }

Action FlockBot::act(const GameState& gs, int dragon_id) {
    Impl& im = *impl_;
    if (!im.game || im.game->width != gs.width || im.game->height != gs.height) {
        im.dragons.clear();
        im.game = std::make_unique<unswbc::Game>(gs.width, gs.height, 64);
    }
    const Dragon& self = gs.dragons.at(dragon_id);
    auto it = im.dragons.find(dragon_id);
    if (it == im.dragons.end()) {
        Impl::PerDragon pd;
        pd.ct = std::make_unique<unswbc::Controller>(
            dragon_id, unswbc::Team(self.team == Team::A ? 'A' : 'B'), unswbc::Direction('N'), unswbc::Vision{}, 64);
        it = im.dragons.emplace(dragon_id, std::move(pd)).first;
    }
    Impl::PerDragon& pd = it->second;

    unswbc::game = im.game.get();
    unswbc::ct = pd.ct.get();
    std::string printed;
    try {
        StreamSwap io(im.build_protocol(gs, self));
        if (!unswbc::update(*pd.ct, *im.game)) throw std::runtime_error("bot parser reported end of game");
        flock::execute_turn(*pd.ct, *im.game, pd.memory);
        printed = io.out.str();
    } catch (const std::exception& ex) {
        im.error = ex.what();
        if (!im.reported) {
            std::fprintf(stderr, "flock bot error (dragon %d): %s -- falling back to the heuristic bot for that turn\n",
                         dragon_id, ex.what());
            im.reported = true;
        }
        return heuristic_bot_action(gs, dragon_id);
    }

    // The last MOVE/SPLIT line is the one the judge applies; SONAR lines accumulate.
    Action a;
    std::istringstream lines(printed);
    for (std::string line; std::getline(lines, line);) {
        std::istringstream ls(line);
        std::string cmd;
        ls >> cmd;
        if (cmd == "MOVE") {
            std::string steps;
            ls >> steps;
            Action m;
            m.sonar_set = a.sonar_set;
            m.sonar_value = a.sonar_value;
            m.type = ActionType::MOVE;
            for (char c : steps) {
                Direction d;
                if (letter_dir(c, d)) m.steps.push_back(d);
            }
            a = m;
        } else if (cmd == "SPLIT") {
            int n = 0;
            ls >> n;
            Action s;
            s.sonar_set = a.sonar_set;
            s.sonar_value = a.sonar_value;
            s.type = ActionType::SPLIT;
            s.split_amount = n;
            a = s;
        } else if (cmd == "SONAR") {
            std::string first;
            ls >> first;
            Direction d;
            if (first.size() == 1 && letter_dir(first[0], d)) {
                uint64_t v = 0;
                ls >> v;
                a.sonar_set[static_cast<int>(d)] = true;
                a.sonar_value[static_cast<int>(d)] = v;
            } else {
                uint64_t v = std::strtoull(first.c_str(), nullptr, 10);
                for (int i = 0; i < 4; ++i) { a.sonar_set[i] = true; a.sonar_value[i] = v; }
            }
        }
    }
    return a;
}

}  // namespace bc
