#pragma once
#include "memory.hpp"
namespace flock {
struct State {
    std::vector<P> body,fixed,eaten,extra_food;
    int length=0,steps=0,allowance=0;
    bool complete=false;
    D heading=D::NORTH;
};
class Navigation {
public:
    Navigation(unswbc::Controller const&,Memory const&);
    unswbc::Controller const& ct;
    Memory const& memory;
    std::vector<P> cells;
    std::vector<std::array<int,4>> edges;
    std::vector<std::vector<int>> distances;
    std::vector<int> food_distance;
    int index(P) const;
    int distance(P,P) const;
    State initial() const;
    bool step(State&,D,bool paid=false,int attack=-1) const;
    bool move(State&,D,int attack=-1) const;
    bool evaluate(std::vector<D> const&,State* =nullptr,int attack=-1) const;
    bool unknown_portal(State const&,D) const;
    int exits(State const&) const;
    // 0 known continuation, 1 unknown/budget, 2 proven local dead end.
    int continuation(State const&,int horizon=8) const;
    int head_risk(State const&) const;
    int obstruction(State const&) const;
    std::optional<State> child(int size) const;
    bool child_viable(int size) const;
    mutable int lookahead_budget=768;
};
bool contains(std::vector<P> const&,P);
}
