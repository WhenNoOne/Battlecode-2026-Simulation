#include "navigation.hpp"
#include <algorithm>
namespace flock {
bool contains(std::vector<P> const& v,P p) {return std::find(v.begin(),v.end(),p)!=v.end();}
Navigation::Navigation(unswbc::Controller const& c,Memory const& m):ct(c),memory(m) {
    for(auto const& t:ct.get_tiles()) cells.push_back(t.position);
    edges.resize(cells.size(),{-1,-1,-1,-1});
    auto dirs=D::get_direction_list();
    for(int i=0;i<int(cells.size());++i) for(int d=0;d<4;++d) {
        auto cross=m.crossing(cells[i],dirs[d]);
        if(!cross.blocked && cross.destination) edges[i][d]=index(*cross.destination);
    }
    // Terrain distances include portals and occupied endpoints for flocking;
    // actual movement always uses the body simulator below.
    for(int start=0;start<int(cells.size());++start) {
        std::vector<int> dist(cells.size(),99),q{start};dist[start]=0;
        for(std::size_t i=0;i<q.size();++i) for(int to:edges[q[i]])
            if(to>=0 && dist[to]==99) {dist[to]=dist[q[i]]+1;q.push_back(to);}
        distances.push_back(std::move(dist));
    }
    food_distance.assign(cells.size(),99);std::vector<int> q;
    for(int i=0;i<int(cells.size());++i) if(ct.get_tile(cells[i])->has_pearl()) {food_distance[i]=0;q.push_back(i);}
    for(std::size_t i=0;i<q.size();++i) for(int from=0;from<int(cells.size());++from) {
        if(food_distance[from]!=99 || (ct.get_tile(cells[from])->get_dragon() && cells[from]!=ct.get_position())) continue;
        for(int to:edges[from]) if(to==q[i]) {food_distance[from]=food_distance[to]+1;q.push_back(from);break;}
    }
}
int Navigation::index(P p) const {auto i=ct.vision.tiles_by_position.find(p);return i==ct.vision.tiles_by_position.end()?-1:int(i->second);}
int Navigation::distance(P a,P b) const {int i=index(a),j=index(b);return i<0 || j<0?99:distances[i][j];}
State Navigation::initial() const {
    State s;s.body=memory.own_body.empty()?std::vector<P>{ct.get_position()}:memory.own_body;
    s.length=ct.get_length();s.heading=ct.get_dir();s.complete=memory.body_complete;s.allowance=(s.length+3)/4;
    for(auto const& t:ct.get_tiles()) if(auto part=t.get_dragon())
        if(part->get_id()!=ct.get_id() || (!s.complete && !contains(s.body,t.position))) s.fixed.push_back(t.position);
    return s;
}
bool Navigation::step(State& s,D d,bool paid,int attack) const {
    if(s.body.empty() || d==s.heading.get_opposite() || (paid && s.length<=2)) return false;
    auto cross=memory.crossing(s.body.front(),d);
    auto tile=cross.destination?ct.get_tile(*cross.destination):nullptr;
    if(cross.blocked || !tile || contains(s.body,tile->position)) return false;
    if(contains(s.fixed,tile->position)) {
        auto part=tile->get_dragon();
        if(attack<0 || !part || !part->is_head() || part->get_team()==ct.get_team() || part->get_id()!=attack) return false;
        // Combat is terminal and evaluated only for this final step.
        s.body.insert(s.body.begin(),tile->position);s.heading=d;return true;
    }
    bool grows=(tile->has_pearl() || contains(s.extra_food,tile->position)) && !contains(s.eaten,tile->position);
    s.body.insert(s.body.begin(),tile->position);s.heading=d;
    if(grows) {++s.length;s.eaten.push_back(tile->position);} else if(s.complete) s.body.pop_back();
    if(paid) {--s.length;if(s.complete) s.body.pop_back();}
    if(!s.complete && int(s.body.size())>=s.length) {
        s.body.resize(s.length);s.complete=true;
        std::erase_if(s.fixed,[&](P p){auto t=ct.get_tile(p);return t && t->get_dragon() && t->get_dragon()->get_id()==ct.get_id();});
    }
    return true;
}
bool Navigation::move(State& s,D d,int attack) const {if(!step(s,d,s.steps>=s.allowance,attack)) return false;++s.steps;return true;}
bool Navigation::evaluate(std::vector<D> const& moves,State* out,int attack) const {
    if(moves.empty()) return false;
    auto s=initial();
    for(std::size_t i=0;i<moves.size();++i) if(!move(s,moves[i],i+1==moves.size()?attack:-1)) return false;
    if(out) *out=std::move(s);
    return true;
}
bool Navigation::unknown_portal(State const& s,D d) const {
    auto cross=memory.crossing(s.body.front(),d);
    return d!=s.heading.get_opposite() && cross.portal && !cross.blocked &&
        (!cross.destination || (!ct.get_tile(*cross.destination) && !contains(s.body,*cross.destination) && !contains(s.fixed,*cross.destination)));
}
int Navigation::exits(State const& s) const {int count=0;for(auto d:D::get_direction_list()) {auto next=s;count+=step(next,d);}return count;}
int Navigation::continuation(State const& start,int horizon) const {
    struct Node {State state;int depth;};std::vector<Node> q{{start,0}};
    bool uncertain=false;
    for(std::size_t i=0;i<q.size() && i<96;++i) {
        if(lookahead_budget--<=0) return 1;
        auto node=q[i];if(node.depth>=horizon) return 0;
        for(auto d:D::get_direction_list()) {
            auto next=node.state;
            if(step(next,d)) {if(q.size()<128) q.push_back({std::move(next),node.depth+1});else uncertain=true;}
            else {
                auto cross=memory.crossing(node.state.body.front(),d);
                if(d!=node.state.heading.get_opposite() && !cross.blocked && (!cross.destination ||
                   (!ct.get_tile(*cross.destination) && !contains(node.state.body,*cross.destination) && !contains(node.state.fixed,*cross.destination)))) uncertain=true;
            }
        }
    }
    return uncertain || q.size()>96?1:2;
}
int Navigation::head_risk(State const& s) const {
    int risk=0;
    for(auto const& tile:ct.get_tiles()) {
        auto p=tile.get_dragon();if(!p || !p->is_head() || p->get_team()==ct.get_team()) continue;
        int visible=0;for(auto const& t:ct.get_tiles()) if(t.get_dragon() && t.get_dragon()->get_id()==p->get_id()) ++visible;
        int length=memory.known_length(ct,p->get_id()).value_or(std::max(4,visible+2));
        int horizon=std::min(8,(length+3)/4+std::min(2,length-2));
        struct Reach {P p;D d;int depth;};std::vector<Reach> q{{tile.position,p->get_dir(),0}};
        std::vector<std::array<bool,4>> seen(cells.size(),{false,false,false,false});auto dirs=D::get_direction_list();
        for(std::size_t i=0;i<q.size();++i) {
            auto r=q[i];if(r.depth>=horizon) continue;
            for(int k=0;k<4;++k) {
                if(dirs[k]==r.d.get_opposite()) continue;
                auto cross=memory.crossing(r.p,dirs[k]);int to=cross.destination?index(*cross.destination):-1;
                if(cross.blocked || to<0 || seen[to][k]) continue;
                auto pos=cells[to];
                if(pos==s.body.front()) {risk=std::max(risk,r.depth==0?3:2);continue;}
                if(contains(s.body,pos) || contains(s.fixed,pos)) continue;
                seen[to][k]=true;q.push_back({pos,dirs[k],r.depth+1});
            }
        }
    }
    return risk;
}
int Navigation::obstruction(State const& s) const {
    if(queen(ct.get_id())) return 0;
    int result=0;
    for(auto const& intent:memory.intentions) if(queen(intent.id) || intent.length>ct.get_length() ||
        (intent.length==ct.get_length() && intent.id<ct.get_id())) result+=contains(s.body,intent.destination)?4:0;
    for(auto const& tile:ct.get_tiles()) {
        auto p=tile.get_dragon();if(!p || !p->is_head() || !queen(p->get_id()) || p->get_team()!=ct.get_team()) continue;
        int before=0,after=0;
        for(auto d:D::get_direction_list()) {
            if(d==p->get_dir().get_opposite()) continue;
            auto cross=memory.crossing(tile.position,d);auto t=cross.destination?ct.get_tile(*cross.destination):nullptr;
            if(cross.blocked || !t || (t->get_dragon() && t->get_dragon()->get_id()!=ct.get_id())) continue;
            ++before;if(!contains(s.body,t->position)) ++after;
        }
        if(before && !after) result+=16;
    }
    return result;
}
std::optional<State> Navigation::child(int size) const {
    auto parent=initial();if(!parent.complete || size<2 || parent.length-size<2) return {};
    State c;c.length=size;c.complete=true;c.allowance=(size+3)/4;
    c.body.assign(parent.body.rbegin(),parent.body.rbegin()+size);c.fixed=parent.fixed;
    c.fixed.insert(c.fixed.end(),parent.body.begin(),parent.body.end()-size);
    for(auto d:D::get_direction_list()) {auto cross=memory.crossing(c.body[0],d);if(!cross.blocked && cross.destination==c.body[1]) {c.heading=d.get_opposite();return c;}}
    return {};
}
bool Navigation::child_viable(int size) const {auto c=child(size);return c && exits(*c)>0 && continuation(*c,4)!=2;}
}
