#pragma once
#include "navigation.hpp"
namespace flock {
struct Action {
    std::vector<D> moves;
    int split=0,attack=-1;
    bool unknown=false;
    bool donation=false,collect=false;
};
Action choose_action(Navigation const&);
void remember_action(Navigation const&,Action const&,Memory&);
void execute_turn(unswbc::Controller&,unswbc::Game const&,Memory&);
}
