#pragma once
#include <cstdint>
#include <string>

namespace bc {

enum class Team : int { A = 0, B = 1 };

inline Team other_team(Team t) { return t == Team::A ? Team::B : Team::A; }

enum class Direction : int { NORTH = 0, EAST = 1, SOUTH = 2, WEST = 3 };

constexpr Direction ALL_DIRS[4] = {Direction::NORTH, Direction::EAST,
                                    Direction::SOUTH, Direction::WEST};

inline Direction opposite(Direction d) {
    switch (d) {
        case Direction::NORTH: return Direction::SOUTH;
        case Direction::SOUTH: return Direction::NORTH;
        case Direction::EAST:  return Direction::WEST;
        default:               return Direction::EAST;
    }
}

inline void delta(Direction d, int& dx, int& dy) {
    dx = 0;
    dy = 0;
    switch (d) {
        case Direction::NORTH: dy = -1; break;
        case Direction::SOUTH: dy = 1;  break;
        case Direction::EAST:  dx = 1;  break;
        case Direction::WEST:  dx = -1; break;
    }
}

inline char dir_char(Direction d) {
    switch (d) {
        case Direction::NORTH: return 'N';
        case Direction::EAST:  return 'E';
        case Direction::SOUTH: return 'S';
        default:                return 'W';
    }
}

enum class EdgeType : int { EMPTY = 0, KELP = 1, PORTAL = 2 };

enum class DeathReason : int {
    NONE = 0,
    HIT_WALL,          // moved into kelp
    HIT_SELF,          // moved into own body (incl. own tail)
    HIT_OTHER_BODY,    // moved into another dragon's non-head segment
    HEAD_TO_HEAD,      // moved into another dragon's head (both die)
    NO_VALID_ACTION    // bad sprint payment, illegal split, no output
};

inline const char* death_reason_str(DeathReason r) {
    switch (r) {
        case DeathReason::HIT_WALL: return "hit wall (kelp)";
        case DeathReason::HIT_SELF: return "hit self";
        case DeathReason::HIT_OTHER_BODY: return "hit other body";
        case DeathReason::HEAD_TO_HEAD: return "head to head";
        case DeathReason::NO_VALID_ACTION: return "no valid action";
        default: return "none";
    }
}

struct Pos {
    int x = 0, y = 0;
    bool operator==(const Pos& o) const { return x == o.x && y == o.y; }
    bool operator!=(const Pos& o) const { return !(*this == o); }
    bool operator<(const Pos& o) const { return x != o.x ? x < o.x : y < o.y; }
};

struct PosHash {
    size_t operator()(const Pos& p) const {
        return (static_cast<size_t>(static_cast<uint32_t>(p.x)) << 32) ^
               static_cast<uint32_t>(p.y);
    }
};

inline int wrap(int v, int size) {
    int r = v % size;
    return r < 0 ? r + size : r;
}

inline Pos add_dir(Pos p, Direction d, int width, int height) {
    int dx, dy;
    delta(d, dx, dy);
    return Pos{wrap(p.x + dx, width), wrap(p.y + dy, height)};
}

}  // namespace bc
