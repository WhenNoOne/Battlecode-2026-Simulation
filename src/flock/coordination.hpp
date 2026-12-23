#pragma once
#include "navigation.hpp"
namespace flock {
void receive_intentions(unswbc::Controller const&,Memory&);
std::optional<std::uint64_t> intent_packet(int sender,int round,int length,P destination,D direction);
void broadcast_intention(Navigation const&,State const&,unsigned reserved=0);
}
