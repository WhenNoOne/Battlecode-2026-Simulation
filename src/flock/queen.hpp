#pragma once
#include "navigation.hpp"
namespace flock {
int home_violation(Navigation const&,State const&);
int patrol_score(Navigation const&,State const&);
}
