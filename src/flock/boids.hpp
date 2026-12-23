#pragma once
#include "navigation.hpp"
namespace flock {
struct Target {int id=-1,length=0;P head{0,0},goal{0,0};};
std::optional<Target> attack_target(Navigation const&);
int flock_score(Navigation const&,State const&,std::optional<Target> const&);
std::optional<std::vector<D>> attack_moves(Navigation const&,Target const&);
}
