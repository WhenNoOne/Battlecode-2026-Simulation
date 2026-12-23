#pragma once
#include "navigation.hpp"
namespace flock {
void update_farm(Navigation const&,Memory&);
int farm_score(Navigation const&,State const&);
}
