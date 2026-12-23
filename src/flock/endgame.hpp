#pragma once
#include "strategy.hpp"

namespace flock {
constexpr int consolidation_round=375;
constexpr int population_reserve=6;
constexpr int donation_deadline=496;
constexpr int queen_sighting_lifetime=60;
struct Collector {int id,length;P position;};
bool consolidating(Memory const&);
void observe_endgame(unswbc::Controller const&,Memory&);
Collector local_collector(Navigation const&);
int consolidation_score(Navigation const&,State const&);
std::optional<Action> choose_donation(Navigation const&);
std::optional<Action> collect_donation(Navigation const&);
std::optional<Action> fragment_donor(Navigation const&);
std::optional<std::vector<std::vector<D>>> collection_plan(
    Navigation const&,State,std::vector<P> const&,int receiver);
// Returns reserved sonar directions so ordinary intentions do not overwrite them.
unsigned broadcast_endgame(Navigation const&,State const&,Memory&);
void remember_endgame(Navigation const&,Action const&,Memory&);
int body_signature(std::vector<P> const&);
std::optional<std::uint64_t> grant_packet(int sender,int donor,int round,int signature);
std::optional<std::uint64_t> queen_packet(int sender,int round,QueenSighting const&);
}
