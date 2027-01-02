#include "Game.hpp"
#include "Blocks.hpp"
#include "native_block.hpp"

#include <chrono>
#include <cmath>
#include <deque>
#include <iostream>
#include <stdexcept>
#include <time.h>

#include "bot/Bot.hpp"
#include "bot/InventoryProbe.hpp"
#include "bot/Settings.hpp"
#include "bot/SurvivalTasks.hpp"
#include "bot/World.hpp"
#include "core/AttackInput.hpp"
#include "core/Diagnostics.hpp"
#include "core/GameActions.hpp"
#include "core/Hunger.hpp"
#include "core/NativeSlots23.hpp"
#include "levibatone/sdk/input/MoveInput.hpp"
#include "levibatone/sdk/world/BlockSource.hpp"
#include "levibatone/sdk/world/NearbyActors.hpp"

using namespace levibatone;

namespace sim {

Game* game = nullptr;

namespace {

std::vector<std::unique_ptr<NativeBlock>> natives;
std::vector<std::vector<Box>> collisions, outlines;
std::unordered_map<std::string, std::uint16_t> ids;
sdk::BlockSource source;
int levelTag = 0;

int div16(int n) { return n >> 4; }
std::uint64_t chunkKey(int cx, int cz) { return std::uint64_t(std::uint32_t(cx)) << 32 | std::uint32_t(cz); }
std::array<int, 3> spot(BlockPos p) { return {p.x, p.y, p.z}; }
BlockPos cellOf(V v) { return {int(std::floor(v.x)), int(std::floor(v.y)), int(std::floor(v.z))}; }
Box boxOf(const Body& b) { return {b.at.x-b.width/2, b.at.y, b.at.z-b.width/2, b.at.x+b.width/2, b.at.y+b.height, b.at.z+b.width/2}; }
Box moved(Box b, V d) { return {b.x0+d.x, b.y0+d.y, b.z0+d.z, b.x1+d.x, b.y1+d.y, b.z1+d.z}; }
Box swept(Box b, V d) {
    return {b.x0+std::min(d.x,0.), b.y0+std::min(d.y,0.), b.z0+std::min(d.z,0.),
            b.x1+std::max(d.x,0.), b.y1+std::max(d.y,0.), b.z1+std::max(d.z,0.)};
}
bool overlap(const Box& a, const Box& b) {
    return a.x0<b.x1 && a.x1>b.x0 && a.y0<b.y1 && a.y1>b.y0 && a.z0<b.z1 && a.z1>b.z0;
}
// Distance along a unit ray at which it enters the box, and the face it meets.
std::optional<std::pair<double,int>> enter(const Box& b, V o, V d) {
    const double lo[]={b.x0,b.y0,b.z0}, hi[]={b.x1,b.y1,b.z1}, from[]={o.x,o.y,o.z}, dir[]={d.x,d.y,d.z};
    const int low[]={4,0,2}, high[]={5,1,3};
    double near=-1e9, far=1e9; int face=-1;
    for (int i=0;i<3;++i) {
        if (std::abs(dir[i])<1e-9) { if (from[i]<lo[i]||from[i]>hi[i]) return {}; continue; }
        double a=(lo[i]-from[i])/dir[i], c=(hi[i]-from[i])/dir[i];
        const bool positive=dir[i]>0; if (!positive) std::swap(a,c);
        if (a>near) { near=a; face=positive?low[i]:high[i]; }
        far=std::min(far,c);
    }
    if (near>far || far<0) return {};
    return std::pair{std::max(near,0.),face};
}
double cpuMs() { timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t); return t.tv_sec*1e3+t.tv_nsec/1e6; }

bool matchesType(int type, int filter) { return filter & 0xFF ? type == filter : (type & filter) == filter; }

sdk::ActorVec queryActors(void*, const Vec3* extent, int filter) {
    auto found = game->near(extent->x, filter);
    if (found.empty()) return {};
    auto* data = static_cast<sdk::DistanceSortedActor*>(::operator new(found.size() * sizeof(sdk::DistanceSortedActor)));
    for (std::size_t i = 0; i < found.size(); ++i) data[i] = {static_cast<sdk::Actor*>(found[i]), float(i), 0};
    return {data, data + found.size(), data + found.size()};
}
bool playerCheck(void* actor) { return static_cast<Entity*>(static_cast<sdk::Actor*>(actor))->type == PlayerType; }
void releaseActors(void* p) { ::operator delete(p); }
void turn(sdk::Actor* actor, const Vec2& delta) {
    // Pitch is inverted, as reported for the native function.
    actor->facing.x = std::clamp(actor->facing.x - delta.x, -90.f, 90.f);
    actor->facing.y = std::remainder(actor->facing.y + delta.y, 360.f);
}

} // namespace

const void* lookupBlock(const sdk::BlockSource*, const BlockPos& p) {
    if (!game) return nullptr;
    if (p.y < Game::Bottom || p.y >= Game::Top || !game->chunk(div16(p.x), div16(p.z), false))
        return game->absentAir ? natives[Game::id("air")]->block.data() : nullptr;
    return natives[game->raw(p)]->block.data();
}

std::uint16_t Game::id(const std::string& name) {
    auto [it, fresh] = ids.try_emplace(name, std::uint16_t(natives.size()));
    if (fresh) { // Behind a [ stands what the name alone does not tell.
        const auto plain = name.substr(0, name.find('['));
        natives.push_back(std::make_unique<NativeBlock>("minecraft:" + plain));
        collisions.push_back(collision(plain));
        outlines.push_back(outline(plain));
    }
    return it->second;
}

namespace {
const std::string& nameOf(std::uint16_t id) {
    static std::deque<std::string> plain; // References stay valid while it grows.
    while (plain.size() <= id) plain.push_back(natives[plain.size()]->name->substr(10));
    return plain[id];
}
}

Game::Game(unsigned seed) : random(seed) {
    game = this;
    id("air");
    player.place = reinterpret_cast<sdk::Dimension*>(dimensionBytes.data());
    player.world = reinterpret_cast<sdk::Level*>(&levelTag);
    player.label = "Tester";
    auto* pointer = &source;
    std::memcpy(dimensionBytes.data() + sdk::offsets::Dimension::mBlockSource, &pointer, sizeof(pointer));
    core::actions.applyTurnDelta = turn;
    generate = [](Chunk& c, int, int) {
        for (int x=0;x<16;++x) for (int z=0;z<16;++z) for (int y=Bottom;y<64;++y)
            cell(c,x,y,z) = id(y==Bottom ? "bedrock" : y<60 ? "stone" : y<63 ? "dirt" : "grass_block");
    };
    elsewhere = [](Chunk& c, int, int) {
        for (int x=0;x<16;++x) for (int z=0;z<16;++z) for (int y=Bottom;y<100;++y)
            if (y<64||y>90) cell(c,x,y,z) = id(y==Bottom||y==99 ? "bedrock" : "netherrack");
    };
    place(.5, 64, .5);
}
Game::~Game() { game = nullptr; }

// The way the liquid around a body runs: towards lower levels and over edges, down where it falls.
V Game::current(const Box& box) {
    V sum;
    for (int x=int(std::floor(box.x0));x<=int(std::floor(box.x1-1e-6));++x) for (int y=int(std::floor(box.y0));y<=int(std::floor(box.y1-1e-6));++y)
        for (int z=int(std::floor(box.z0));z<=int(std::floor(box.z1-1e-6));++z) {
            const BlockPos p{x,y,z}; const auto name=at(p); if (!isLiquid(name)) continue;
            const auto level=[&](BlockPos q){const auto it=levels.find(spot(q));return it==levels.end()?8:it->second;};
            const auto same=[&](BlockPos q){const auto n=at(q);return isWater(name)?isWater(n):isLava(n);};
            V way; const int own=level(p);
            for (const auto& d:{BlockPos{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}}) {
                const BlockPos q{x+d.x,y,z+d.z}; int fall=0;
                if (same(q)) fall=own-level(q);
                else if (free({q.x+.01,q.y+.01,q.z+.01,q.x+.99,q.y+.99,q.z+.99})&&same({q.x,q.y-1,q.z})) fall=own-level({q.x,q.y-1,q.z})+8;
                way.x+=d.x*fall;way.z+=d.z*fall;
            }
            if (same({x,y+1,z})&&levels.contains(spot({x,y+1,z}))) way.y-=6;
            if (const double n=std::hypot(way.x,way.y,way.z);n>0) {sum.x+=way.x/n;sum.y+=way.y/n;sum.z+=way.z/n;}
        }
    if (const double n=std::hypot(sum.x,sum.y,sum.z);n>0) sum={sum.x/n,sum.y/n,sum.z/n};
    return sum;
}

Game::Chunk* Game::chunk(int cx, int cz, bool force) {
    const BlockPos here = feet();
    if (!force && std::max(std::abs(cx-div16(here.x)), std::abs(cz-div16(here.z))) > loadedChunks) return nullptr;
    auto& c = chunks[chunkKey(cx,cz)];
    if (!c) {
        const double began=cpuMs();
        c = std::make_unique<Chunk>(); generate(*c,cx,cz);
        auto* made=c.get(); if (populate) populate(*this,cx,cz);
        generating+=cpuMs()-began;
        return made;
    }
    return c.get();
}
std::uint16_t Game::raw(BlockPos p, bool force) {
    if (p.y<Bottom || p.y>=Top) return 0;
    auto* c = chunk(div16(p.x),div16(p.z),force);
    return c ? cell(*c,p.x&15,p.y,p.z&15) : 0;
}
void Game::setRaw(BlockPos p, std::uint16_t value) {
    if (p.y<Bottom || p.y>=Top) return;
    cell(*chunk(div16(p.x),div16(p.z),true),p.x&15,p.y,p.z&15) = value;
}
std::string Game::at(BlockPos p) { return nameOf(raw(p,true)); }
void Game::put(BlockPos p, const std::string& name) {
    setRaw(p,id(name));levels.erase(spot(p));
    if (const auto below=at({p.x,p.y-1,p.z});name=="fire"&&below!="netherrack"&&below!="magma") fires.emplace(tick+300+int(random()%300),p);
}
void Game::fill(BlockPos a, BlockPos b, const std::string& name) {
    for (int x=std::min(a.x,b.x);x<=std::max(a.x,b.x);++x) for (int y=std::min(a.y,b.y);y<=std::max(a.y,b.y);++y)
        for (int z=std::min(a.z,b.z);z<=std::max(a.z,b.z);++z) put({x,y,z},name);
}
void Game::update(BlockPos p, int delay) {
    static constexpr int around[7][3]={{0,0,0},{0,1,0},{0,-1,0},{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}};
    for (auto& d:around) updates.emplace(tick+delay, BlockPos{p.x+d[0],p.y+d[1],p.z+d[2]});
}

void Game::place(double x, double y, double z, float yaw) {
    body = {}; body.at={x,y,z}; body.grounded=true;
    player.location={float(x),float(y+1.62),float(z)}; player.speed={}; player.facing={0,yaw};
}
BlockPos Game::feet() const { return cellOf({body.at.x,body.at.y+1e-4,body.at.z}); }
int Game::count(const std::string& item) const {
    int n=0; for (const auto& s:slots) if (s.item==item) n+=s.count; return n;
}
int Game::add(Stack stack) {
    const int limit=stackLimit(stack.item);
    for (int pass=0;pass<2;++pass) for (auto& s:slots) {
        if (!stack.count) return 0;
        if (pass==0 ? s.item!=stack.item || !s.count : s.count>0) continue;
        const int n=std::min(stack.count,limit-(s.count>0?s.count:0));
        if (n<=0) continue;
        s={stack.item,std::max(0,s.count)+n}; stack.count-=n;
    }
    return stack.count;
}
void Game::give(const std::string& item, int n, int slot) {
    if (slot>=0) slots.at(slot)={item,n}; else if (add({item,n})) throw std::runtime_error("inventory full: "+item);
}
Entity& Game::spawn(int type, V at, double hp) {
    auto e=std::make_unique<Entity>();
    e->type=type; e->health=hp; e->body.at=at; e->place=player.place; e->world=player.world;
    e->body.width=type==ItemType?.25:type==Cow||type==Pig||type==Sheep?.9:type==Chicken||type==Silverfish?.4:.6;
    e->body.height=type==ItemType?.25:type==Cow?1.4:type==Pig?.9:type==Sheep?1.3:type==Chicken?.7:type==Silverfish?.3:1.9;
    e->location={float(at.x),float(at.y),float(at.z)};
    entities.push_back(std::move(e)); return *entities.back();
}
Entity& Game::drop(V at, Stack stack) {
    auto& e=spawn(ItemType,at); e.stack=std::move(stack);
    std::uniform_real_distribution<double> d(-.1,.1); e.body.speed={d(random),.2,d(random)}; return e;
}
std::vector<Entity*> Game::near(double range, int filter) {
    std::vector<Entity*> found;
    const auto reach=boxOf(body); const Box area{reach.x0-range,reach.y0-range,reach.z0-range,reach.x1+range,reach.y1+range,reach.z1+range};
    for (auto& e:entities) if (e->health>0 && matchesType(e->type,filter) && overlap(area,boxOf(e->body))) found.push_back(e.get());
    const auto dist=[&](Entity* e){return std::hypot(e->body.at.x-body.at.x,e->body.at.y-body.at.y,e->body.at.z-body.at.z);};
    std::sort(found.begin(),found.end(),[&](Entity* a,Entity* b){return dist(a)<dist(b);});
    return found;
}

std::vector<Box> Game::solids(const Box& a) {
    std::vector<Box> out;
    for (int x=int(std::floor(a.x0));x<=int(std::floor(a.x1));++x) for (int z=int(std::floor(a.z0));z<=int(std::floor(a.z1));++z)
        for (int y=int(std::floor(a.y0))-1;y<=int(std::floor(a.y1));++y)
            for (const auto& b:collisions[raw({x,y,z},true)]) if (const auto m=moved(b,{double(x),double(y),double(z)}); overlap(a,m)) out.push_back(m);
    return out;
}
bool Game::free(const Box& box) { return solids(box).empty(); }

V Game::collide(const Box& start, V d) {
    const auto walls=solids(swept(start,d));
    Box b=start; constexpr double e=1e-7;
    const auto clip=[&](double want,auto lo,auto hi,auto apart) {
        for (const auto& w:walls) {
            if (apart(w)) continue;
            if (want>0 && w.*lo>=b.*hi-e) want=std::min(want,w.*lo-b.*hi);
            if (want<0 && w.*hi<=b.*lo+e) want=std::max(want,w.*hi-b.*lo);
        }
        return want;
    };
    const auto offX=[&](const Box& w){return w.x1<=b.x0+e||w.x0>=b.x1-e;};
    const auto offY=[&](const Box& w){return w.y1<=b.y0+e||w.y0>=b.y1-e;};
    const auto offZ=[&](const Box& w){return w.z1<=b.z0+e||w.z0>=b.z1-e;};
    V r; r.y=clip(d.y,&Box::y0,&Box::y1,[&](const Box& w){return offX(w)||offZ(w);}); b=moved(b,{0,r.y,0});
    const auto doX=[&]{r.x=clip(d.x,&Box::x0,&Box::x1,[&](const Box& w){return offY(w)||offZ(w);});b=moved(b,{r.x,0,0});};
    const auto doZ=[&]{r.z=clip(d.z,&Box::z0,&Box::z1,[&](const Box& w){return offY(w)||offX(w);});b=moved(b,{0,0,r.z});};
    if (std::abs(d.x)<std::abs(d.z)) {doZ();doX();} else {doX();doZ();}
    return r;
}

// Moves a body by its speed, stepping up low ledges like the game does.
void Game::slide(Body& b, double stepUp, bool careful) {
    V d=b.speed;
    if (careful && b.grounded && d.y<=0) { // Sneaking stops at an edge.
        const auto hangs=[&](double x,double z){return free(moved(boxOf(b),{x,-stepUp,z}));};
        while (d.x && hangs(d.x,0)) d.x=std::abs(d.x)<=.05?0:d.x-std::copysign(.05,d.x);
        while (d.z && hangs(0,d.z)) d.z=std::abs(d.z)<=.05?0:d.z-std::copysign(.05,d.z);
        while (d.x && d.z && hangs(d.x,d.z)) {
            d.x=std::abs(d.x)<=.05?0:d.x-std::copysign(.05,d.x); d.z=std::abs(d.z)<=.05?0:d.z-std::copysign(.05,d.z);
        }
    }
    const Box start=boxOf(b);
    V r=collide(start,d);
    const bool hitX=std::abs(r.x-d.x)>1e-7, hitZ=std::abs(r.z-d.z)>1e-7, landed=d.y<0&&r.y>d.y+1e-9;
    if (stepUp>0 && (b.grounded||landed) && (hitX||hitZ)) {
        const V up=collide(start,{0,stepUp,0});
        const V over=collide(moved(start,up),{d.x,0,d.z});
        const V down=collide(moved(moved(start,up),over),{0,-up.y+std::min(d.y,0.),0});
        if (std::hypot(over.x,over.z)>std::hypot(r.x,r.z)+1e-9) r={over.x,up.y+down.y,over.z};
    }
    b.at={b.at.x+r.x,b.at.y+r.y,b.at.z+r.z};
    b.bumped=std::abs(r.x-d.x)>1e-7||std::abs(r.z-d.z)>1e-7;
    if (std::abs(r.x-d.x)>1e-7) b.speed.x=0;
    if (std::abs(r.z-d.z)>1e-7) b.speed.z=0;
    b.grounded=d.y<=0 && !free(moved(boxOf(b),{0,-1e-3,0}));
    if (r.y<0) b.fallen-=r.y;
    if (b.grounded || r.y>d.y+1e-9 || r.y<d.y-1e-9) b.speed.y=0;
}
bool Game::touches(const Body& b, const std::function<bool(const std::string&)>& test) {
    Box a=boxOf(b); a={a.x0+.001,a.y0+.001,a.z0+.001,a.x1-.001,a.y1-.001,a.z1-.001};
    for (int x=int(std::floor(a.x0));x<=int(std::floor(a.x1));++x) for (int z=int(std::floor(a.z0));z<=int(std::floor(a.z1));++z)
        for (int y=int(std::floor(a.y0));y<=int(std::floor(a.y1));++y) {
            const auto& n=nameOf(raw({x,y,z},true));
            if (!test(n)) continue;
            // A liquid surface is a little lower than its cell.
            if (isLiquid(n) && !isLiquid(nameOf(raw({x,y+1,z},true))) && a.y0>y+.889) continue;
            return true;
        }
    return false;
}

// In Bedrock crouching raises a shield in either hand, after a quarter of a second.
bool Game::guarded(V from) {
    if (crouched<5||slots[selected].item!="shield") return false;
    const double yaw=player.rotation().y*3.14159265/180,dx=from.x-body.at.x,dz=from.z-body.at.z;
    return -std::sin(yaw)*dx+std::cos(yaw)*dz>0;
}
bool Game::hurt(double amount, const std::string& why) {
    // For half a second after a hit only a stronger one counts, by the difference.
    if (tick-hurtAt<10) {
        if (amount<=hurtBy) return false;
        amount-=std::exchange(hurtBy,amount);
    } else {hurtAt=tick;hurtBy=amount;}
    if (why=="mob attack"||why=="arrow"||why=="creeper"||why=="fireball") {
        double points=0;
        for (const auto& a:armor) if (a.count>0) {
            const std::string& n=a.item;const bool iron=n.starts_with("iron_"),diamond=n.starts_with("diamond_");
            points+=ends(n,{"_helmet"})?diamond?3:2:ends(n,{"_chestplate"})?diamond?8:iron?6:5:ends(n,{"_leggings"})?diamond?6:iron?5:3:diamond?3:iron?2:1;
        }
        amount*=1-.04*points;
    }
    health-=amount; damage.push_back(why);
    if (verbose) std::cout<<"  !! "<<amount<<" damage: "<<why<<" (health "<<health<<", at "<<body.at.x<<' '<<body.at.y<<' '<<body.at.z<<")\n";
    return true;
}

void Game::stepPlayer() {
    auto& input=sdk::testInput;
    const auto flag=[&](sdk::MoveInputFlag f){return sdk::testFlag(input.mRawInputState,f);};
    const bool open=screen==Screen::None;
    double side=open?input.mMove.x:0, ahead=open?input.mMove.y:0;
    const bool jump=open&&(thumb||flag(sdk::MoveInputFlag::JumpDown)), sneak=open&&flag(sdk::MoveInputFlag::SneakDown);
    const bool wantsSprint=flag(sdk::MoveInputFlag::SprintDown)&&ahead>.8&&!sneak&&hunger>6;
    input={}; // The game samples its own controls again before the next tick.
    if (sneak) {side*=.3;ahead*=.3;}
    crouched=sneak?crouched+1:0;
    side*=.98; ahead*=.98;
    if (const double n=std::hypot(side,ahead);n>1) {side/=n;ahead/=n;}
    const double yaw=player.facing.y*3.14159265358979/180;
    const V before=body.at;

    const bool water=touches(body,[](auto& n){return isWater(n);}), lava=touches(body,[](auto& n){return isLava(n);});
    const bool wet=water||lava, sprint=wantsSprint&&!wet&&!body.bumped;
    const auto& inside=nameOf(raw(feet(),true));
    const auto& below=nameOf(raw(cellOf({body.at.x,body.at.y-.5000001,body.at.z}),true));
    const bool ladder=climbable(inside);
    if (jump) {
        if (wet && (!body.grounded || !touches({{body.at.x,body.at.y+.4,body.at.z},{},.6,.1},[](auto& n){return !isLiquid(n);}))) body.speed.y+=.04;
        else if (body.grounded && !jumpDelay) {
            body.speed.y=.42; jumpDelay=10; ++jumps; exhaustion+=sprint?.2:.05;
            if (sprint) {body.speed.x-=std::sin(yaw)*.2;body.speed.z+=std::cos(yaw)*.2;}
        }
    } else jumpDelay=0;
    if (jumpDelay) --jumpDelay;

    const double slip=.6, accel=wet?.02:body.grounded?(sprint?.13:.1):(sprint?.026:.02);
    body.speed.x+=(side*std::cos(yaw)-ahead*std::sin(yaw))*accel;
    body.speed.z+=(ahead*std::cos(yaw)+side*std::sin(yaw))*accel;
    const double grip=body.grounded?slip*.91:.91;
    if (ladder) {
        body.speed.x=std::clamp(body.speed.x,-.15,.15);body.speed.z=std::clamp(body.speed.z,-.15,.15);
        body.speed.y=std::max(body.speed.y,sneak?0.:-.15);body.fallen=0;
    }
    if (touches(body,[](auto& n){return n=="web";})) {
        const V kept=body.speed;body.speed={kept.x*.25,kept.y*.05,kept.z*.25};slide(body,.5625,sneak);body.speed={};body.fallen=0;
    } else slide(body,wet&&!body.grounded?0:.5625,sneak);
    if (wet) {
        if (currents) if (const V push=current(boxOf(body)); push.x||push.z||push.y) { // It carries along whatever stands in it.
            const double force=water?.014:.0023;
            body.speed={body.speed.x+push.x*force,body.speed.y+push.y*force,body.speed.z+push.z*force};
        }
        const double drag=water?.8:.5;
        body.speed={body.speed.x*drag,body.speed.y*drag-(water?.005:.02),body.speed.z*drag};
        if (body.bumped) {
            const auto out=moved(boxOf(body),{body.speed.x,body.speed.y+.6,body.speed.z});
            Body probe=body;probe.at={body.at.x+body.speed.x,body.at.y+body.speed.y+.6,body.at.z+body.speed.z};
            if (free(out)&&!touches(probe,[](auto& n){return isLiquid(n);})) body.speed.y=.3;
        }
        body.fallen=0;
    } else {
        if (ladder&&(body.bumped||jump)) body.speed.y=.2;
        body.speed={body.speed.x*grip,(body.speed.y-.08)*.98,body.speed.z*grip};
        if (below=="soul_sand"&&body.grounded) {body.speed.x*=.4;body.speed.z*=.4;}
    }
    if (body.grounded) {
        if (body.fallen>3.2) hurt(std::ceil(body.fallen-3),"fell "+std::to_string(body.fallen)+" blocks");
        if (const BlockPos field=cellOf({body.at.x,body.at.y-.2,body.at.z}); body.fallen>.5&&at(field)=="farmland") {
            ++trampled; put(field,"dirt"); update({field.x,field.y+1,field.z});
        }
        body.fallen=0;
    }
    const double moved=std::hypot(body.at.x-before.x,body.at.z-before.z);
    travelled+=moved; if (sprint) exhaustion+=moved*.1;
    if (exhaustion>4) {exhaustion-=4;if (saturation>0) saturation=std::max(0.,saturation-1);else hunger=std::max(0,hunger-1);}
    if (hunger>=18&&health<20&&tick%80==0) {health=std::min(20.,health+1);exhaustion+=6;}
    if (lava) burning=100;
    if (water) burning=0;
    if (lava&&tick%10==0) hurt(4,"lava");
    else if (burning&&--burning%20==0) hurt(1,"burning");
    if (tick%10==0&&touches(body,[](auto& n){return n=="fire";})) hurt(1,"fire");
    if (tick%10==0&&(below=="magma"||!free(swept(boxOf(body),{.01,0,.01}))) && [&]{
        for (const auto& d:{BlockPos{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}}) if (at({feet().x+d.x,feet().y,feet().z+d.z})=="cactus") return true;
        return below=="magma"||below=="cactus";}()) hurt(1,below=="magma"?"magma":"cactus");
    const auto head=cellOf({body.at.x,body.at.y+1.62,body.at.z});
    if (isWater(nameOf(raw(head,true)))) {if (--air<=-20) {air=0;hurt(2,"drowning");}} else air=300;
    if (tick%10==0&&!collisions[raw(head,true)].empty()&&rock(nameOf(raw(head,true))).hardness>0&&collisions[raw(head,true)][0].y1>=1) hurt(1,"suffocating");
    player.location={float(body.at.x),float(body.at.y+1.62),float(body.at.z)};
    player.speed={float(body.speed.x),float(body.speed.y),float(body.speed.z)};
}

Game::Hit Game::look(double reach) {
    const V eye{body.at.x,body.at.y+1.62,body.at.z};
    const double pitch=player.facing.x*3.14159265358979/180,yaw=player.facing.y*3.14159265358979/180;
    const V dir{-std::sin(yaw)*std::cos(pitch),-std::sin(pitch),std::cos(yaw)*std::cos(pitch)};
    Hit best;
    const int r=int(std::ceil(reach));const auto c=cellOf(eye);
    if (!collision(at(c)).empty()&&collision(at(c))[0].y1>=1) return {c,dir.y>0?0:1,0,nullptr,true}; // Buried: nothing but that block.
    for (int x=c.x-r;x<=c.x+r;++x) for (int y=c.y-r;y<=c.y+r;++y) for (int z=c.z-r;z<=c.z+r;++z) {
        const auto value=raw({x,y,z},true); if (!value) continue;
        for (const auto& b:outlines[value])
            if (const auto t=enter(moved(b,{double(x),double(y),double(z)}),eye,dir);t&&t->first<=reach&&t->first<best.distance)
                best={{x,y,z},t->second,t->first,nullptr,true};
    }
    for (auto& e:entities) if (e->type!=ItemType&&e->type!=PlayerArrow&&e->type!=BreathCloud&&e->type!=DragonFireball&&e->health>0)
        if (const auto t=enter(boxOf(e->body),eye,dir);t&&t->first<=std::min(reach,slots[selected].item.ends_with("_spear")?4.5:3.)&&t->first<best.distance)
            best={{},-1,t->first,e.get(),false};
    return best;
}

void Game::wear(int uses) {
    auto& held=slots[selected];
    static const std::map<std::string,int> lasts{{"wooden",59},{"stone",131},{"iron",250},{"golden",32},{"diamond",1561},{"netherite",2031}};
    const auto cut=held.item.rfind('_');if (cut==std::string::npos) return;
    const auto kind=held.item.substr(cut+1);const auto it=lasts.find(held.item.substr(0,cut));
    if (it==lasts.end()||(kind!="pickaxe"&&kind!="axe"&&kind!="shovel"&&kind!="sword"&&kind!="hoe")) return;
    if ((held.worn+=uses)>=it->second) {if (verbose) std::cout<<"  !! "<<held.item<<" broke\n";held={};++toolsBroken;}
}
void Game::breakBlock(BlockPos p) {
    const auto name=at(p); const auto r=rock(name); const auto held=tool(slots[selected].item);
    put(p,"air"); update(p,2); ++mined; exhaustion+=.005;
    if (r.tier>0&&(held.kind!=r.tool||held.tier<r.tier)) return;
    for (auto& s:drops(name,int(random()%1000))) if (s.count>0) drop({p.x+.5,p.y+.4,p.z+.5},s);
    if (r.hardness>0) wear(1);
}
// The nearest liquid in sight, if nothing else is in front of it.
std::optional<BlockPos> Game::lookAtLiquid(double reach) {
    const V eye{body.at.x,body.at.y+1.62,body.at.z};
    const double pitch=player.facing.x*3.14159265358979/180,yaw=player.facing.y*3.14159265358979/180;
    const V dir{-std::sin(yaw)*std::cos(pitch),-std::sin(pitch),std::cos(yaw)*std::cos(pitch)};
    const int r=int(std::ceil(reach));const auto c=cellOf(eye);
    double nearest=std::min(reach,look(reach).distance);std::optional<BlockPos> best;
    for (int x=c.x-r;x<=c.x+r;++x) for (int y=c.y-r;y<=c.y+r;++y) for (int z=c.z-r;z<=c.z+r;++z)
        if (isLiquid(at({x,y,z}))) if (const auto t=enter({double(x),double(y),double(z),x+1.,y+.89,z+1.},eye,dir);t&&t->first<nearest) {nearest=t->first;best={x,y,z};}
    return best;
}
bool Game::useOn(const Hit& hit) {
    auto& held=slots[selected];
    if (held.count>0&&held.item=="bucket") if (const auto cell=lookAtLiquid(5)) {
        if (deadBucket||levels.contains(spot(*cell))) return true; // Flowing: nothing to take, but in the way all the same.
        const std::string full=isLava(at(*cell))?"lava_bucket":"water_bucket";
        put(*cell,"air");update(*cell,5);
        if (!--held.count) held={full,1}; else add({full,1});
        return true;
    }
    if (held.count>0&&held.item=="ender_eye"&&(!hit.block||at(hit.cell)!="end_portal_frame")) { // Thrown, unless it can be put in.
        if (!stronghold) return true;
        spawn(EyeOfEnder,{body.at.x,body.at.y+.9,body.at.z},1);++eyesThrown;
        if (!--held.count) held={};
        return true;
    }
    if (!hit.block) return false;
    if (opens(at(hit.cell))) {
        const auto n=at(hit.cell);
        screen=n=="crafting_table"?Screen::Table:n=="furnace"||n=="lit_furnace"?Screen::Furnace:Screen::Other;
        screenBlock=hit.cell;openedAt=tick;return true;
    }
    static constexpr int faces[6][3]={{0,-1,0},{0,1,0},{0,0,-1},{0,0,1},{-1,0,0},{1,0,0}};
    if (held.count>0&&held.item=="ender_eye"&&at(hit.cell)=="end_portal_frame"&&raw(hit.cell,true)==id("end_portal_frame")) {
        put(hit.cell,"end_portal_frame[eye]");openEnd(hit.cell);
        if (!--held.count) held={};
        return true;
    }
    if (held.item=="water_bucket"||held.item=="lava_bucket") { // Poured against that face, also into what flows there.
        const BlockPos to{hit.cell.x+faces[hit.face][0],hit.cell.y+faces[hit.face][1],hit.cell.z+faces[hit.face][2]};
        if (!replaceable(at(to))&&!isLiquid(at(to))) return false;
        levels.erase(spot(to));put(to,held.item=="water_bucket"?"flowing_water":"flowing_lava");update(to,5); // Called that until it is at rest.
        held={"bucket",1};return true;
    }
    if (held.count>0&&held.item=="flint_and_steel") {
        const BlockPos to{hit.cell.x+faces[hit.face][0],hit.cell.y+faces[hit.face][1],hit.cell.z+faces[hit.face][2]};
        if (!isAir(at(to))) return false;
        if (!light(to)) put(to,"fire");
        return true;
    }
    const auto block=held.count>0?placedBlock(held.item):std::string{};
    if (block.empty()) {if (verbose&&held.count>0) std::printf("  %gs %s in hand is nothing to place\n",tick*.05,held.item.c_str());return false;}
    BlockPos to=hit.cell;
    if (!replaceable(at(to))||isAir(at(to))) to={to.x+faces[hit.face][0],to.y+faces[hit.face][1],to.z+faces[hit.face][2]};
    const auto refuse=[&](const char* why){if (verbose) std::printf("  %gs %s not placed at %d %d %d from %g %g %g: %s\n",tick*.05,held.item.c_str(),to.x,to.y,to.z,body.at.x,body.at.y,body.at.z,why);return false;};
    if (!replaceable(at(to))) return refuse("not free");
    const auto support=at({to.x,to.y-1,to.z});
    if (isCrop(block)&&support!=(block=="nether_wart"?"soul_sand":"farmland")) return false;
    if (isFlat(block)&&!isCrop(block)&&collision(at(hit.cell)).empty()) return false;
    for (const auto& b:collision(block)) {
        const auto m=moved(b,{double(to.x),double(to.y),double(to.z)});
        if (overlap(m,boxOf(body))) return refuse("the player is in the way");
        for (auto& e:entities) if (e->type!=ItemType&&overlap(m,boxOf(e->body))) return refuse("somebody is in the way");
    }
    put(to,block);update(to,2);++placed;
    if (verbose) std::cout<<"  "<<tick/20.<<"s "<<block<<" placed at "<<to.x<<' '<<to.y<<' '<<to.z<<" from "<<body.at.x<<' '<<body.at.y<<' '<<body.at.z<<'\n';
    if (!--held.count) held={};
    return true;
}

// Fills the smallest obsidian frame around `p`, two wide and three high inside.
bool Game::light(BlockPos p) {
    for (const bool alongX:{true,false}) for (int left=0;left<2;++left) for (int low=0;low<3;++low) {
        const auto cell=[&](int x,int y){return BlockPos{p.x+(alongX?x-left:0),p.y+y-low,p.z+(alongX?0:x-left)};};
        bool whole=true;
        for (int x=-1;x<=2;++x) for (int y=-1;y<=3;++y) {
            const bool side=x<0||x>1, end=y<0||y>2;
            if (side&&end) continue; // Corners do not matter.
            whole&=side||end?at(cell(x,y))=="obsidian":isAir(at(cell(x,y)));
        }
        if (!whole) continue;
        for (int x=0;x<2;++x) for (int y=0;y<3;++y) put(cell(x,y),"portal");
        return true;
    }
    return false;
}
// The nearest open ground for a portal; without any, a platform in the air as the game makes it.
BlockPos Game::landing(int x,int z) {
    const auto free=[&](int dx,int y,int dz) {
        for (int i=-1;i<=2;++i) for (int k=-1;k<=1;++k) {
            if (collision(at({x+dx+i,y-1,z+dz+k})).empty()) return false;
            for (int h=0;h<4;++h) if (!isAir(at({x+dx+i,y+h,z+dz+k}))) return false;
        }
        return true;
    };
    for (int r=0;r<=24;++r) for (int dx=-r;dx<=r;++dx) for (int dz=-r;dz<=r;++dz)
        if (std::max(std::abs(dx),std::abs(dz))==r) for (int y=90;y>32;--y) if (free(dx,y,dz)) return {x+dx,y,z+dz};
    fill({x-1,69,z-1},{x+2,69,z+1},"obsidian");fill({x-1,70,z-1},{x+2,73,z+1},"air");
    return {x,70,z};
}
void Game::takeAlong(int to) {
    if (dimension<2) for (auto& e:entities) if (e->type==ItemType&&e->health>0) lying[std::size_t(dimension)].push_back(std::move(e));
    entities.clear();
    if (to<2) {entities=std::move(lying[std::size_t(to)]);lying[std::size_t(to)].clear();}
}
void Game::die() {
    ++deaths;down=100;health=0;screen=Screen::Other;screenBlock.reset();digging.reset();
    if (verbose) std::cout<<"  "<<tick/20.<<"s the player died in dimension "<<dimension<<": "<<(damage.empty()?std::string("?"):damage.back())<<'\n';
    std::uniform_real_distribution<double> aside(-.12,.12);
    const auto lose=[&](Stack& s){if (s.count>0) {auto& e=drop({body.at.x,body.at.y+.5,body.at.z},s);e.body.speed={aside(random),.2,aside(random)};}s={};};
    for (auto& s:slots) lose(s);
    for (auto& s:armor) lose(s);
}
// Someone has pressed the button.
void Game::respawn() {
    if (dimension==1) {
        std::swap(chunks,chunksElsewhere);std::swap(generate,elsewhere);takeAlong(0);portalElsewhere=arrival;
    } else if (dimension==2) {
        entities.clear();chunks=std::move(home.ground);generate=home.generate;populate=home.populate;spawners=home.spawners;takeAlong(0);
    }
    updates.clear();fires.clear();levels.clear();
    dimension=0;std::memcpy(dimensionBytes.data()+sdk::offsets::Dimension::mId,&dimension,sizeof(dimension));
    place(start->x,start->y,start->z);health=20;hunger=20;saturation=5;exhaustion=0;burning=0;air=300;
    screen=Screen::Other;loading=40;
}
// To the other dimension, into the portal that leads back.
void Game::travel() {
    const V left=body.at;
    std::swap(chunks,chunksElsewhere);std::swap(generate,elsewhere);
    takeAlong(1-dimension);updates.clear();fires.clear();levels.clear();digging.reset();
    dimension=1-dimension;
    std::memcpy(dimensionBytes.data()+sdk::offsets::Dimension::mId,&dimension,sizeof(dimension));
    if (portalElsewhere) place(portalElsewhere->x,portalElsewhere->y,portalElsewhere->z);
    else {
        const BlockPos to=landing(int(std::floor(left.x/8)),int(std::floor(left.z/8)));
        fill({to.x-1,to.y-1,to.z},{to.x+2,to.y+3,to.z},"obsidian");fill({to.x,to.y,to.z},{to.x+1,to.y+2,to.z},"portal");
        for (const int side:{-1,1}) fill({to.x-1,to.y,to.z+side},{to.x+2,to.y+2,to.z+side},"air");
        place(to.x+.5,to.y,to.z+.5);
    }
    portalElsewhere=left;arrival=body.at;inPortal=-1;screen=Screen::Other;loading=40;
    if (verbose) std::cout<<"  "<<tick/20.<<"s the portal leads to dimension "<<dimension<<'\n';
}

void Game::stepHands() {
    sent.push_back({left,std::exchange(leftEdge,false),use,std::exchange(useEdge,false)});
    Buttons now;
    if (int(sent.size())>inputLag) {now=sent.front();sent.pop_front();}
    if (deadButtons) now={};
    const bool left=now.left,pressed=now.leftEdge,use=now.use,used=now.useEdge;
    if (useDelay) --useDelay;
    if (breakDelay) --breakDelay;
    if (screen!=Screen::None) {digging.reset();progress=0;eating=0;return;}
    if (pressed||left) {
        const auto hit=look(5);
        // Monsters have to be closer than blocks. A spear reaches farther, but nothing right in front, and takes a second between two thrusts.
        const bool spear=slots[selected].item.ends_with("_spear");
        if (hit.entity&&pressed&&(spear?!dullSpear&&hit.distance>=2&&tick>=spearReady:hit.distance<=3)) {
            auto& e=*hit.entity;e.angry=true;++strikes;
            if (spear) {spearReady=int(tick)+(slots[selected].item=="stone_spear"?15:slots[selected].item=="wooden_spear"?13:19);++jabs;}
            if (e.age>=e.immune) {
                e.immune=e.age+10;const bool big=e.type==EnderDragon;const double blow=damageOf(slots[selected].item);e.health-=big?blow/4+1:blow;e.panic=60;exhaustion+=.1;wear(1);
                const double dx=e.body.at.x-body.at.x,dz=e.body.at.z-body.at.z,n=std::max(.01,std::hypot(dx,dz));
                if (!big) e.body.speed={dx/n*.4,.36,dz/n*.4};
            }
        }
        static constexpr int beside[6][3]={{0,-1,0},{0,1,0},{0,0,-1},{0,0,1},{-1,0,0},{1,0,0}};
        const auto& side=beside[std::max(hit.face,0)];
        if (const BlockPos p{hit.cell.x+side[0],hit.cell.y+side[1],hit.cell.z+side[2]};hit.block&&pressed&&at(p)=="fire") put(p,"air");
        else if (hit.block&&left) {
            if (!digging||*digging!=hit.cell) {digging=hit.cell;progress=0;levibatone::core::actions.v11NativeStarts.fetch_add(1);}
            const auto r=rock(at(hit.cell));const auto t=tool(slots[selected].item);
            if (!breakDelay&&r.hardness>=0) {
                double speed=t.kind==r.tool&&!r.tool.empty()?t.speed:1;
                if (isWater(at(cellOf({body.at.x,body.at.y+1.62,body.at.z})))) speed/=5;
                if (!body.grounded) speed/=5;
                const bool harvest=!r.tier||(t.kind==r.tool&&t.tier>=r.tier);
                progress+=r.hardness==0?1:speed/r.hardness/(harvest?30:100);
                if (progress>=1) {breakBlock(hit.cell);breakDelay=r.hardness?5:0;digging.reset();progress=0;}
            }
        } else {digging.reset();progress=0;}
    } else {digging.reset();progress=0;}
    const auto opens=[&]{ // A table is opened, whatever is in the hand.
        const auto hit=look(5);
        return hit.block&&!crouched&&any(at(hit.cell),{"crafting_table","furnace","lit_furnace","chest","barrel"});
    };
    if (use&&slots[selected].item=="bow"&&count("arrow")>0&&(drawn||!opens())) {++drawn;return;}
    if (drawn) {if (slots[selected].item=="bow") shootBow(drawn);drawn=0;}
    if (used||use) {
        const auto& food=slots[selected];
        const auto hit=look(5);
        if (used||(!useDelay&&!eating)) {useDelay=4;if (useOn(hit)) {eating=0;return;}}
        if (food.count>0&&nutrition(food.item)&&hunger<20) {
            if (++eating>=32) {
                hunger=std::min(20,hunger+nutrition(food.item));eating=0;
                saturation=std::min(double(hunger),saturation+nutrition(food.item)*(any(food.item,{"cooked_beef","cooked_porkchop","cooked_mutton"})?1.6:any(food.item,{"melon_slice","apple"})?.6:food.item=="rotten_flesh"?.2:1.2));
                if (food.item=="rotten_flesh") exhaustion+=3; // It makes hungry for half a minute.
                if (!--slots[selected].count) slots[selected]={};
            }
        } else eating=0;
    } else eating=0;
}

void Game::stepScreen() {
    if (const int k=std::exchange(keyEdge,0)) {
        if (k=='E') {if (screen==Screen::None) {screen=Screen::Inventory;openedAt=tick;} else screen=Screen::None;}
        else if (k==27) screen=Screen::None;
        else if (k>='1'&&k<='9'&&screen==Screen::None) selected=k-'1';
        else if (k=='Q'&&screen==Screen::None&&slots[selected].count>0) {
            const double yaw=player.facing.y*3.14159265358979/180;
            const int count=!control?1:stackDrop==2?slots[selected].count:stackDrop;
            if (!count) return;
            auto& e=drop({body.at.x,body.at.y+1.3,body.at.z},{slots[selected].item,count});
            const double pitch=player.facing.x*3.14159265358979/180;e.thrown=true;thrown+=count;lowestThrow=std::min(lowestThrow,double(body.at.y));highestThrow=std::max(highestThrow,double(body.at.y));
            e.age=-40;e.body.speed={-std::sin(yaw)*std::cos(pitch)*throwSpeed,.1-std::sin(pitch)*throwSpeed,std::cos(yaw)*std::cos(pitch)*throwSpeed};
            if (!(slots[selected].count-=count)) slots[selected]={};
        }
        if (screen==Screen::None) screenBlock.reset();
    }
    for (auto& [where,f]:furnaces) {
        if (f.burning) --f.burning;
        const auto result=f.input.count>0?smelted(f.input.item):std::string{};
        const bool room=!f.output.count||(f.output.item==result&&f.output.count<64);
        if (!f.burning&&!result.empty()&&room&&f.fuel.count>0) {f.burning=coalTicks;if (!--f.fuel.count) f.fuel={};}
        if (f.burning&&!result.empty()&&room) {
            if (++f.cooking>=200) {f.cooking=0;f.output={result,f.output.count+1};if (!--f.input.count) f.input={};}
        } else f.cooking=0;
        const BlockPos p{where[0],where[1],where[2]};
        const auto name=at(p);if ((name=="furnace"||name=="lit_furnace")&&(name=="lit_furnace")!=(f.burning>0)) put(p,f.burning?"lit_furnace":"furnace");
    }
}

void Game::stepWorld() {
    std::vector<BlockPos> due;
    while (!fires.empty()&&fires.begin()->first<=tick) {if (at(fires.begin()->second)=="fire") put(fires.begin()->second,"air");fires.erase(fires.begin());}
    while (!updates.empty()&&updates.begin()->first<=tick) {due.push_back(updates.begin()->second);updates.erase(updates.begin());}
    for (const auto& p:due) {
        const auto name=at(p);const BlockPos under{p.x,p.y-1,p.z},over{p.x,p.y+1,p.z};
        if (falls(name)&&replaceable(at(under))) {put(under,name);put(p,"air");update(p,2);update(under,8);continue;} // about 0.5 s a block
        if (isFlat(name)&&collision(at(under)).empty()&&!name.ends_with("torch")) {
            put(p,"air");for (auto& s:drops(name,int(random()%1000))) drop({p.x+.5,p.y+.3,p.z+.5},s);update(p,2);continue;
        }
        if (isLava(name)) { // Quenched by water above or beside it.
            bool cold=isWater(at(over));
            for (const auto& d:{BlockPos{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}}) cold|=isWater(at({p.x+d.x,p.y,p.z+d.z}));
            if (cold) {const bool source=!levels.contains(spot(p));levels.erase(spot(p));put(p,source?"obsidian":"cobblestone");update(p,2);continue;}
        }
        if (!levels.contains(spot(p))&&name.starts_with("flowing_")) {put(p,isLava(name)?"lava":"water");continue;}
        if (levels.contains(spot(p))&&isLiquid(name)) { // Without anything to feed it, it dries up.
            const bool hot=isLava(name);const auto same=[&](BlockPos q){return hot?isLava(at(q)):isWater(at(q));};
            int fed=same(over)?8:0;
            for (const auto& d:{BlockPos{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}}) {
                const BlockPos q{p.x+d.x,p.y,p.z+d.z};if (!same(q)||replaceable(at({q.x,q.y-1,q.z}))) continue;
                const auto it=levels.find(spot(q));fed=std::max(fed,(it==levels.end()?8:it->second)-(hot?3:1));
            }
            const std::string liquid=hot?"lava":"water";
            if (fed==levels[spot(p)]) { // At rest it is called like its source; only the state differs.
                if (name.starts_with("flowing_")) {put(p,liquid+"["+std::to_string(8-fed)+"]");levels[spot(p)]=fed;}
                continue;
            }
            if (fed>0) {put(p,"flowing_"+liquid);levels[spot(p)]=fed;} else {levels.erase(spot(p));put(p,"air");}
            update(p,hot?30:5);continue;
        }
        if (!isAir(name)&&!isFlat(name)) continue;
        // Liquids flow down first, then sideways with a falling level.
        for (const std::string liquid:{"water","lava"}) {
            const auto wet=[&](BlockPos q){const auto n=at(q);return n==liquid||n=="flowing_"+liquid;};
            const auto level=[&](BlockPos q){const auto it=levels.find(spot(q));return it==levels.end()?8:it->second;};
            int best=wet(over)?8:0;
            for (const auto& d:{BlockPos{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}}) {
                const BlockPos q{p.x+d.x,p.y,p.z+d.z};
                if (wet(q)&&!replaceable(at({q.x,q.y-1,q.z}))) best=std::max(best,level(q)-(liquid=="lava"?3:1));
            }
            if (best<=0) continue;
            put(p,"flowing_"+liquid);levels[spot(p)]=best;update(p,liquid=="lava"?30:5);break;
        }
    }
}

// Block by block along the line, as the game does it: nothing slips past a corner.
bool Game::clear(V from, V to) {
    BlockPos p=cellOf(from);const BlockPos end=cellOf(to);
    const double d[3]={to.x-from.x,to.y-from.y,to.z-from.z},o[3]={from.x,from.y,from.z};
    int* cell[3]={&p.x,&p.y,&p.z};double next[3],step[3];
    for (int i=0;i<3;++i) {
        step[i]=d[i]?std::abs(1/d[i]):1e9;
        next[i]=d[i]>0?(*cell[i]+1-o[i])*step[i]:d[i]<0?(o[i]-*cell[i])*step[i]:1e9;
    }
    for (int n=0;n<200;++n) {
        if (!collision(at(p)).empty()) return false;
        if (p==end) return true;
        const int i=next[0]<=next[1]&&next[0]<=next[2]?0:next[1]<=next[2]?1:2;
        if (next[i]>1) return true;
        *cell[i]+=d[i]>0?1:-1;next[i]+=step[i];
    }
    return false;
}
void Game::stepEntities() {
    std::vector<std::pair<V,Stack>> loot;
    for (std::size_t i=0;i<entities.size();++i) {
        auto& e=*entities[i];auto& b=e.body;
        if (e.type==EnderDragon||e.type==EnderCrystal||e.type==PlayerArrow||e.type==BreathCloud||e.type==DragonFireball) {e.location={float(b.at.x),float(b.at.y),float(b.at.z)};continue;}
        if (std::hypot(b.at.x-body.at.x,b.at.z-body.at.z)>54) continue; // Not simulated.
        if (e.type==ItemType&&std::hypot(e.body.at.x-body.at.x,e.body.at.z-body.at.z)>64) continue; // Not loaded.
        ++e.age;if (e.cooldown>0) --e.cooldown;if (e.panic>0) --e.panic;
        if (e.type==SmallFireball) {stepFireball(e);continue;}
        if (e.type==EyeOfEnder) {stepEye(e);continue;}
        const bool water=touches(b,[](auto& n){return isWater(n);});
        if (e.type==ItemType) {
            if (touches(b,[](auto& n){return isLava(n)||n=="fire";})||e.age>6000) {e.health=0;continue;}
            b.speed.y+=water?.02:-.04;if (water) b.speed.y=std::min(b.speed.y,.06);
            slide(b,0,false);
            const double f=b.grounded?.588:.98;b.speed={b.speed.x*f,b.speed.y*.98,b.speed.z*f};
            const auto me=boxOf(body);
            if (e.age>=10&&health>0&&overlap({me.x0-1,me.y0-.5,me.z0-1,me.x1+1,me.y1+.5,me.z1+1},boxOf(b))) {
                const int had=e.stack.count;e.stack.count=add(e.stack);if (!e.stack.count) e.health=0;
                if (e.thrown) { returned+=had-e.stack.count; if (std::getenv("SIM_BACK")) std::printf("BACK %.1f age %d item %.1f %.1f %.1f feet %.1f %.1f %.1f\n",tick*.05,e.age,e.body.at.x,e.body.at.y,e.body.at.z,body.at.x,body.at.y,body.at.z); }
            }
        } else {
            const double dx=body.at.x-b.at.x,dz=body.at.z-b.at.z,flat=std::hypot(dx,dz);
            const bool neutral=e.type==Enderman||e.type==ZombiePigman, hostile=(e.type&0x800)!=0&&(!neutral||e.angry);
            const double apart=std::hypot(flat,body.at.y-b.at.y);
            double speed=0;
            if (e.type==Skeleton&&apart<15&&clear({b.at.x,b.at.y+1.6,b.at.z},{body.at.x,body.at.y+1.2,body.at.z})) {
                // Shoots from a distance and backs off when approached.
                e.heading=flat<4?std::atan2(dx,-dz):std::atan2(-dx,dz);speed=flat<4||flat>10?.07:0;
                if (!e.cooldown) {e.cooldown=40;if (verbose) std::cout<<"  "<<tick/20.<<"s an archer at "<<b.at.x<<' '<<b.at.y<<' '<<b.at.z<<" shoots, player at "<<body.at.x<<' '<<body.at.y<<' '<<body.at.z<<'\n';
                    // The arrow flies to where the player is now: whoever crosses its way fast enough is gone when it gets there.
                    const double aside=std::abs(body.speed.x*dz-body.speed.z*dx)/std::max(flat,.1)*apart/1.6;
                    if (int(random()%10)<(aside>.7?1:7)&&!guarded(b.at)) hurt(3,"arrow");}
            } else if (e.type==Creeper&&(e.fuse>0||apart<3)) {
                const bool sees=clear({b.at.x,b.at.y+1.5,b.at.z},{body.at.x,body.at.y+1.5,body.at.z});
                e.fuse=std::max(0,e.fuse+(apart<7&&sees?1:-1));
                if (verbose&&e.fuse%6==1) std::cout<<"  "<<tick/20.<<"s a creeper at "<<b.at.x<<' '<<b.at.y<<' '<<b.at.z<<" hisses ("<<e.fuse<<", health "<<e.health<<"), player at "<<body.at.x<<' '<<body.at.y<<' '<<body.at.z<<'\n';
                if (e.fuse>30) {if (apart<7) hurt(std::ceil(24*(1-apart/7)),"creeper");e.health=0;continue;}
            } else if (hostile&&e.type!=Blaze&&flat<24&&flat>.6) {e.heading=std::atan2(-dx,dz);speed=.1;}
            else if (e.type==Blaze) {stepBlaze(e);speed=0;}
            else if (e.panic) {e.heading=std::atan2(dx,-dz);speed=.12;}
            else if (!hostile) {if (e.age%100==0) e.heading=double(random()%628)/100;speed=e.age%100<30?.05:0;}
            if (health>0&&overlap(boxOf(b),boxOf(body))) if (const double wide=std::max(std::abs(dx),std::abs(dz));wide>=.01) { // They push each other away.
                const double n=std::sqrt(wide),push=.05*std::min(1.,1/n)/n;
                b.speed.x-=dx*push;b.speed.z-=dz*push;body.speed.x+=dx*push;body.speed.z+=dz*push;
            }
            if (b.grounded||water) {b.speed.x+=-std::sin(e.heading)*speed*.5;b.speed.z+=std::cos(e.heading)*speed*.5;}
            if (b.bumped&&b.grounded&&speed>0) b.speed.y=.42;
            if (water&&e.type!=Zombie&&e.type!=Skeleton) b.speed.y=std::min(b.speed.y+.1,.1); // Those two sink.
            else if (water) b.speed.y=std::max(b.speed.y,-.1);
            slide(b,.5625,!hostile);
            const double f=b.grounded?.546:.91;b.speed={b.speed.x*f,(b.speed.y-.08)*.98,b.speed.z*f};
            if (hostile&&e.type!=Creeper&&e.type!=Skeleton&&e.type!=Blaze&&flat<1.3&&(e.type==Silverfish?body.at.y<b.at.y+.3&&body.at.y>b.at.y-1.8:std::abs(body.at.y-b.at.y)<2)&&!e.cooldown&&health>0&&
                clear({b.at.x,b.at.y+1.2,b.at.z},{body.at.x,body.at.y+1.2,body.at.z})) {
                e.cooldown=20;
                if (hurt(neutral||e.type==WitherSkeleton?7:e.type==Silverfish?1:3,"mob attack")) body.speed={-dx/std::max(flat,.1)*-.4,.36,-dz/std::max(flat,.1)*-.4};
            }
            if (e.health<=0) switch (e.type) {
                case Cow:loot.push_back({b.at,{"beef",1+int(random()%3)}});loot.push_back({b.at,{"leather",1}});break;
                case Pig:loot.push_back({b.at,{"porkchop",1+int(random()%3)}});break;
                case Sheep:loot.push_back({b.at,{"mutton",1+int(random()%2)}});loot.push_back({b.at,{"white_wool",1}});break;
                case Chicken:loot.push_back({b.at,{"chicken",1}});loot.push_back({b.at,{"feather",1}});break;
                case Zombie:loot.push_back({b.at,{"rotten_flesh",1}});break;
                case Spider:loot.push_back({b.at,{"string",2}});break;
                case Blaze:if (random()%2) loot.push_back({b.at,{"blaze_rod",1}});break;
                case Enderman:if (random()%2) loot.push_back({b.at,{"ender_pearl",1}});break;
                case WitherSkeleton:loot.push_back({b.at,{"bone",1}});break;
                case Skeleton:loot.push_back({b.at,{"bone",1}});loot.push_back({b.at,{"arrow",2}});break;
            }
        }
        e.location={float(b.at.x),float(b.at.y),float(b.at.z)};
    }
    std::erase_if(entities,[&](auto& e){return e->health<=0&&(e->type!=EnderDragon||dragon.phase==Dragon::Dead);});
    for (const auto& at:std::exchange(fallen,{})) drop(at,{"ender_eye",1});
    for (auto& [at,stack]:loot) drop({at.x,at.y+.3,at.z},stack);
}

// Hovers about level with the player, comes within 16 blocks, also for three
// seconds after losing sight of them, and throws three fireballs every eight seconds.
// Drifts at a block a second in the air and walks at a little over two, like the game's.
void Game::stepBlaze(Entity& e) {
    auto& b=e.body;
    const double dx=body.at.x-b.at.x,dy=body.at.y-b.at.y,dz=body.at.z-b.at.z,apart=std::hypot(dx,dy,dz);
    if (e.age%100==1) e.rise=.5+(double(random()%1000)-double(random()%1000))/1000*6.9;
    if (!b.grounded&&b.speed.y<0) b.speed.y*=.6;
    const bool sees=apart<40&&health>0&&clear({b.at.x,b.at.y+1.5,b.at.z},{body.at.x,body.at.y+1.5,body.at.z});
    if (sees) e.panic=60;
    const double pace=b.grounded?blazeWalk:blazeDrift;
    if (!sees&&!e.panic) {
        e.fuse=0;if (e.age%60==0) e.heading=double(random()%628)/100;
        if (e.age%180<60) {b.speed.x+=-std::sin(e.heading)*pace;b.speed.z+=std::cos(e.heading)*pace;}
        return;
    }
    if (body.at.y+1.62>b.at.y+1.53+e.rise) b.speed.y+=(.3-b.speed.y)*.3;
    if (apart<2||apart>16||!sees) {const double n=std::max(.1,std::hypot(dx,dz));b.speed.x+=dx/n*pace;b.speed.z+=dz/n*pace;}
    if (e.cooldown||!sees||apart>16) return;
    if (apart<2) {e.cooldown=20;if (!guarded(b.at)) hurt(6,"mob attack");return;}
    if (++e.fuse==1) {e.cooldown=60;return;}
    if (e.fuse>4) {e.fuse=0;e.cooldown=100;return;}
    e.cooldown=6;
    std::uniform_real_distribution<double> d(-1,1);const double wide=1.15*std::sqrt(std::sqrt(apart*apart))*.5;
    V to{dx+d(random)*wide,body.at.y+.9-(b.at.y+1.4),dz+d(random)*wide};const double n=std::hypot(to.x,to.y,to.z);
    auto& ball=spawn(SmallFireball,{b.at.x,b.at.y+1.4,b.at.z},1);
    ball.body.width=ball.body.height=.31;ball.body.speed={to.x/n*.8,to.y/n*.8,to.z/n*.8};
}
void Game::stepFireball(Entity& ball) {
    auto& b=ball.body;
    if (ball.age>200) ball.health=0;
    for (int part=0;part<4&&ball.health>0;++part) {
        const BlockPos before=cellOf(b.at);
        b.at.x+=b.speed.x/4;b.at.y+=b.speed.y/4;b.at.z+=b.speed.z/4;
        const auto me=boxOf(body);
        if (b.at.x>me.x0-.3&&b.at.x<me.x1+.3&&b.at.y>me.y0-.3&&b.at.y<me.y1+.3&&b.at.z>me.z0-.3&&b.at.z<me.z1+.3) {
            ball.health=0;
            if (guarded({b.at.x-b.speed.x*4,b.at.y,b.at.z-b.speed.z*4})) break;
            if (!hurt(5,"fireball")) break;
            burning=100;
            body.speed={b.speed.x*.5,.36,b.speed.z*.5};
        } else if (!collision(at(cellOf(b.at))).empty()) {
            ball.health=0;
            if (isAir(at(before))&&!collision(at({before.x,before.y-1,before.z})).empty()) put(before,"fire");
        }
    }
    ball.location={float(b.at.x),float(b.at.y),float(b.at.z)};
}
void Game::stepSpawners() {
    for (auto& s:spawners) {
        if (std::hypot(s.at.x+.5-body.at.x,s.at.y+.5-body.at.y-(spawnersSeeEyes?1.62:0),s.at.z+.5-body.at.z)>16||at(s.at)!="mob_spawner"||--s.delay>0) continue;
        s.delay=200+int(random()%600);
        int around=0;for (auto& e:entities) around+=e->type==s.type&&std::max({std::abs(e->body.at.x-s.at.x-.5),std::abs(e->body.at.y-s.at.y-.5),std::abs(e->body.at.z-s.at.z-.5)})<4.8;
        for (int i=0;i<4&&around<6;++i) {
            const BlockPos p{s.at.x+int(random()%9)-4,s.at.y+int(random()%3)-1,s.at.z+int(random()%9)-4};
            if (isAir(at(p))&&isAir(at({p.x,p.y+1,p.z}))) {spawn(s.type,{p.x+.5,double(p.y),p.z+.5},s.type==Blaze?20:8);++around;}
        }
    }
}
// Rises and flies towards the stronghold, comes to a stop and falls down again,
// or breaks, once in five times.
void Game::stepEye(Entity& e) {
    auto& b=e.body;
    const double dx=stronghold?stronghold->x+.5-b.at.x:0,dz=stronghold?stronghold->z+.5-b.at.z:0,far=std::hypot(dx,dz);
    const double pace=e.age<40?.3:std::max(0.,.3-(e.age-40)*.015);
    b.speed={far>.5?dx/far*pace:0,e.age<25?.25:0,far>.5?dz/far*pace:0};
    b.at.x+=b.speed.x;b.at.y+=b.speed.y;b.at.z+=b.speed.z;
    e.location={float(b.at.x),float(b.at.y),float(b.at.z)};
    if (e.age<80) return;
    e.health=0;
    if (random()%5) fallen.push_back(b.at);
}
void Game::openEnd(BlockPos frame) {
    for (int x=-2;x<=2;++x) for (int z=-2;z<=2;++z) {
        const BlockPos c{frame.x+x,frame.y,frame.z+z};bool whole=true;
        for (int i=-1;i<=1;++i) for (const auto& p:{BlockPos{c.x+i,c.y,c.z-2},BlockPos{c.x+i,c.y,c.z+2},BlockPos{c.x-2,c.y,c.z+i},BlockPos{c.x+2,c.y,c.z+i}})
            whole&=raw(p,true)==id("end_portal_frame[eye]");
        if (whole) fill({c.x-1,c.y,c.z-1},{c.x+1,c.y,c.z+1},"end_portal");
    }
}
void Game::enterEnd() {
    takeAlong(2);home={std::move(chunks),generate,populate,spawners};chunks.clear();
    dragon={};buildEnd();place(100.5,49,.5);screen=Screen::Other;loading=40;
}
#include "End.inl"
// The Nether: who appears depends on the ground, and spawners make blazes.
void Game::stepNether() {
    if (tick%200==0) std::erase_if(entities,[&](auto& e){
        return (e->type&0x800)&&e->type!=PlayerType&&std::hypot(e->body.at.x-body.at.x,e->body.at.y-body.at.y,e->body.at.z-body.at.z)>54;});
    stepSpawners();
    if (tick%20) return;
    int around=0;for (auto& e:entities) around+=(e->type&0x800)!=0&&e->type!=ItemType;
    for (int tries=0;tries<6&&around<10;++tries) {
        const double angle=double(random()%6283)/1000,away=24+double(random()%20);
        BlockPos p{int(std::floor(body.at.x+std::cos(angle)*away)),int(body.at.y)-16+int(random()%40),int(std::floor(body.at.z+std::sin(angle)*away))};
        for (int n=0;n<16&&collision(at({p.x,p.y-1,p.z})).empty();++n) --p.y;
        const auto floor=at({p.x,p.y-1,p.z});
        if (!isAir(at(p))||!isAir(at({p.x,p.y+1,p.z}))||collision(floor).empty()) continue;
        const int roll=int(random()%100);
        const int type=floor=="nether_brick"?roll<16?Blaze:roll<44?WitherSkeleton:roll<72?Skeleton:ZombiePigman:
                       floor=="warped_nylium"?Enderman:roll<4?Enderman:ZombiePigman;
        spawn(type,{p.x+.5,double(p.y),p.z+.5},type==Enderman?40:20);++around;
    }
}

// Monsters appear in the dark: on the surface at night, below ground at any time.
void Game::stepSpawns() {
    if (dimension==0) stepSpawners();
    if (!monsters||dimension==2) return; // The End comes with its own.
    if (dimension==1) {stepNether();return;}
    if (tick%200==0) std::erase_if(entities,[&](auto& e){
        if (!(e->type&0x800)||(e->type&0xFFFF)==PlayerType) return false;
        const double away=std::hypot(e->body.at.x-body.at.x,e->body.at.y-body.at.y,e->body.at.z-body.at.z);
        const bool burns=(e->type==Zombie||e->type==Skeleton)&&!night()&&openSky(cellOf(e->body.at));
        return away>54||burns;
    });
    if (tick%20) return;
    int around=0;for (auto& e:entities) around+=(e->type&0x800)!=0&&e->type!=ItemType;
    for (int tries=0;tries<6&&around<10;++tries) {
        const double angle=double(random()%6283)/1000,away=24+double(random()%20);
        const int x=int(std::floor(body.at.x+std::cos(angle)*away)),z=int(std::floor(body.at.z+std::sin(angle)*away));
        BlockPos p{x,int(body.at.y)-24+int(random()%48),z};
        for (int n=0;n<16&&collision(at({p.x,p.y-1,p.z})).empty();++n) --p.y;
        if (!isAir(at(p))||!isAir(at({p.x,p.y+1,p.z}))||collision(at({p.x,p.y-1,p.z})).empty()) continue;
        bool light=false; // Daylight reaches a few blocks into an opening.
        for (int i=0;i<9&&!light&&!night();++i) light=openSky({p.x+(i%3-1)*5,p.y,p.z+(i/3-1)*5});
        if (light) continue;
        const int roll=int(random()%100);
        const int type=roll<38?Zombie:roll<62?Skeleton:roll<82?Spider:roll<91?Creeper:Enderman;
        spawn(type,{x+.5,double(p.y),z+.5},type==Enderman?40:type==Spider?16:20);++around;
    }
}
bool Game::openSky(BlockPos p) {
    for (int y=p.y;y<std::min(Top,p.y+100);++y)
        if (const auto here=raw({p.x,y,p.z},true); !collisions[here].empty()&&!ends(nameOf(here),{"_leaves"})) return false;
    return true;
}

void Game::command(const std::string& text) {
    if (verbose) std::cout<<"  > "<<text<<'\n';
    bot::Bot::get().queueCommand(text);
}
int Game::darken() const {
    const double pi=std::acos(-1.),day=std::fmod(tick/24000.+.75,1.),eased=.5-std::cos(day*pi)/2,angle=day+(eased-day)/3;
    return int((1-std::clamp(std::cos(angle*2*pi)*2+.5,0.,1.))*11);
}
void Game::step() {
    ++tick; clockReads=0;
    const unsigned char after[]{0,0,dimension==1,dimension==1,dimension==0,darkKnown&&dimension==0?static_cast<unsigned char>(darken()):static_cast<unsigned char>(0)};
    std::memcpy(dimensionBytes.data()+sdk::offsets::Dimension::mId+4,after,sizeof(after));
    const double began=cpuMs()-generating;
    if (!hitch||tick%hitch) bot::Bot::get().onTick(&player);
    if (const double spent=cpuMs()-generating-began; spent>slowest) {
        slowest=spent;
        if (verbose&&spent>8) std::cout<<"  "<<tick/20.<<"s this tick took "<<spent<<" ms\n";
    }
    if (!start) start=body.at;
    if (down) {if (!--down) respawn();return;}
    stepScreen();stepHands();stepPlayer();stepSpawns();stepEntities();stepEnd();stepWorld();
    if (loading&&!--loading) screen=Screen::None;
    if (!touches(body,[](auto& n){return n=="portal";})) inPortal=0; // Out of it once, then it works again.
    else if (inPortal>=0&&++inPortal>=80) travel();
    if (dimension==0&&touches(body,[](auto& n){return n=="end_portal";})) enterEnd();
    if (health<=0&&respawns) die();
    else if (health<=0) throw std::runtime_error("the player died: "+(damage.empty()?std::string("?"):damage.back()));
}
bool Game::run(double limit, const std::function<bool()>& until) {
    const int end=tick+int(limit*20);
    while (tick<end) {step();if (until()) return true;}
    return false;
}
bool Game::said(const std::string& text, int since) const {
    return std::any_of(log.begin(),log.end(),[&](const Line& l){return l.tick>=since&&l.text.find(text)!=std::string::npos;});
}

} // namespace sim

// ---------------------------------------------------------------------------
// The boundaries the bot calls, answered by the simulated game.

using sim::game;
using sim::Screen;

#ifdef __GLIBCXX__
// Game time. Every reading costs 20 microseconds, which makes work limits given
// in milliseconds behave roughly as on a phone, and identically on every machine.
std::chrono::steady_clock::time_point std::chrono::steady_clock::now() noexcept {
    if (!game) return time_point(std::chrono::seconds(1000));
    return time_point(std::chrono::seconds(1000) + std::chrono::milliseconds(game->tick * 50LL) + std::chrono::microseconds(20 * ++game->clockReads));
}
#endif

namespace levibatone::sdk { BlockSourceGetBlockFn blockSourceGetBlock = sim::lookupBlock; }
namespace levibatone::sdk::detail { ActorDelete actorDelete() { return sim::releaseActors; } }
namespace levibatone::memory {
std::uintptr_t resolve(SignatureId id) {
    if (id == SignatureId::ActorFetchNearbyActorsSorted) return reinterpret_cast<std::uintptr_t>(sim::queryActors);
    if (id == SignatureId::ActorIsPlayer) return reinterpret_cast<std::uintptr_t>(sim::playerCheck);
    return 0;
}
}
namespace levibatone::core {
GameActions actions;
std::uintptr_t supportedMinecraftBase() { return 1; }
std::optional<int> hunger(sdk::Player*) { return game->hunger; }
std::string healthSource() { return "simulated"; }
std::optional<float> health(sdk::Player*) { return game->healthKnown ? std::optional<float>(float(game->health)) : std::nullopt; }
void diagnosticEvent(std::string_view, std::string_view message, std::uint64_t, std::uint64_t) noexcept {
    if (!game) return;
    game->log.push_back({game->tick, std::string(message)});
    if (!game->verbose) return;
    const auto p = game->feet();
    std::cout << "  " << game->tick/20. << "s (" << p.x << ' ' << p.y << ' ' << p.z << ") " << message << '\n';
}
}
namespace levibatone::core::attack {
bool gameplay() { return game->screen == Screen::None; }
bool uiReady() { return !gameplay(); }
bool prime() { if (!gameplay()) return false; game->left = false; return true; }
bool press() {
    if (!gameplay()) { game->left = false; return false; }
    if (!game->left) game->left = game->leftEdge = true;
    return true;
}
bool pressUse() {
    if (!gameplay()) { game->use = false; return false; }
    game->left = false;
    if (!game->use) game->use = game->useEdge = true;
    return true;
}
void releaseUse() { game->use = false; }
void release() { game->left = game->use = false; game->key = 0; }
bool keyDown(int code, bool inUi) {
    if (inUi ? !uiReady() : !gameplay()) return false;
    if (game->key != code) game->key = game->keyEdge = code;
    return true;
}
bool keyUp() { game->key = 0; game->control = false; return true; }
bool controlDown() { if (!gameplay()) return false; game->control = true; return true; }
bool keyWithControl(int code) { if (!gameplay() || !game->control) return false; game->key = game->keyEdge = code; return true; }
bool selectSlot(int slot) {
    if (slot < 1 || slot > 9 || !gameplay()) return false;
    game->left = false; game->slotKey = 2; game->keyEdge = '0' + slot; return true;
}
void tickSlot() { if (game->slotKey) --game->slotKey; }
void releaseSlot() { game->slotKey = 0; }
std::string uiStatus() { return "simulated"; }
bool uiPointer(int, int) { return uiReady(); }
bool uiPress() { return uiReady(); }
}
namespace levibatone::core::v23 {
namespace {
sim::Furnace* openFurnace() {
    if (game->screen != Screen::Furnace || !game->screenBlock) return nullptr;
    return &game->furnaces[{game->screenBlock->x, game->screenBlock->y, game->screenBlock->z}];
}
// Moves part of a stack between two slot ranges, as a quick move does.
bool moveInto(sim::Stack& from, int amount, int first, int last) {
    const auto item = from.item; const int limit = sim::stackLimit(item); int left = std::min(amount, from.count);
    const int before = left;
    for (int pass = 0; pass < 2 && left; ++pass) for (int i = first; i < last && left; ++i) {
        auto& s = game->slots[i];
        if (&s == &from || (pass == 0 ? s.count <= 0 || s.item != item : s.count > 0)) continue;
        const int n = std::min(left, limit - std::max(0, s.count));
        if (n > 0) { s = {item, std::max(0, s.count) + n}; left -= n; }
    }
    from.count -= before - left;
    if (from.count <= 0) from = {};
    return left < before;
}
sim::Stack* source(std::string_view collection, std::string_view item) {
    auto* furnace = openFurnace();
    const auto pick = [&](sim::Stack& s) { return s.count > 0 && (item == "*" || matches(item, s.item)) ? &s : nullptr; };
    if (collection == "hotbar_items") { for (int i = 0; i < 9; ++i) if (auto* s = pick(game->slots[i])) return s; }
    else if (collection == "inventory_items") { for (int i = 9; i < 36; ++i) if (auto* s = pick(game->slots[i])) return s; }
    else if (collection == "armor_items") { for (auto& a : game->armor) if (auto* s = pick(a)) return s; }
    else if (furnace && collection == "furnace_ingredient_items") return pick(furnace->input);
    else if (furnace && collection == "furnace_fuel_items") return pick(furnace->fuel);
    else if (furnace && collection == "furnace_output_items") return pick(furnace->output);
    return nullptr;
}
bool craft(const std::string& item) {
    auto known = bot::v12::recipes();
    for (const std::string kind : {"oak", "birch", "spruce", "jungle", "acacia", "dark_oak"})
        known[kind + "_planks"] = {4, "inventory", {{kind + "_log", 1}}};
    const auto it = known.find(item);
    if (it == known.end() || it->second.station == "furnace") return false;
    if (game->unknownRecipes.contains(item)) return false;
    const auto& recipe = it->second;
    if (recipe.station == "crafting_table" && game->screen != Screen::Table) return false;
    auto slots = game->slots;
    for (const auto& [what, n] : recipe.ingredients) {
        int need = n;
        for (auto& s : slots) if (need && s.count > 0 && matches(what, s.item)) {
            const int k = std::min(need, s.count); need -= k; s.count -= k; if (!s.count) s = {};
        }
        if (need) return false;
    }
    const auto before = std::exchange(game->slots, slots);
    if (game->add({item, recipe.output})) { game->slots = before; return false; }
    return true;
}
// Requests are answered on a later poll of the open screen.
bool waiting(std::string_view collection, std::string_view item) {
    auto& t = game->transfer;
    if (t.collection != collection || t.item != item) t = {std::string(collection), std::string(item), 0};
    if (!attack::uiReady() || game->tick - game->openedAt < 5) return true;
    return ++t.age < 3;
}
}
bool enable() { return true; }
void disable() {}
void watch(bool) { game->transfer = {}; }
std::string status() { return "simulated"; }
std::string outputStatus() { return "simulated"; }
bool furnaceReady() { return openFurnace() != nullptr; }
std::vector<std::string> worn() {
    std::vector<std::string> result;
    for (const auto& piece : game->armor) if (piece.count > 0) result.push_back(piece.item);
    return result;
}
Move inspect(std::string_view collection, std::string_view item, int& count) {
    if (waiting(collection, item)) return Move::Unavailable;
    game->transfer = {};
    auto* s = source(collection, item);
    count = s ? s->count : 0;
    return s ? Move::Sent : Move::NoMatch;
}
Move quickMove(std::string_view collection, std::string_view item, int amount) {
    if (waiting(collection, item)) return Move::Unavailable;
    game->transfer = {};
    if (collection == "recipe_book") return craft(std::string(item)) ? Move::Sent : Move::NoMatch;
    auto* s = source(collection, item);
    if (!s) return Move::NoMatch;
    auto* furnace = openFurnace();
    if (collection == "hotbar_items" || collection == "inventory_items") {
        if (furnace) {
            auto& to = !sim::smelted(s->item).empty() ? furnace->input : furnace->fuel;
            if (to.count && to.item != s->item) return Move::Rejected;
            const int n = std::min({amount, s->count, 64 - to.count});
            to = {s->item, to.count + n}; s->count -= n; if (!s->count) *s = {};
            return Move::Sent;
        }
        if (game->screen == Screen::Inventory && amount == 1 && bot::v13::armorItem(s->item)) {
            const auto kind = bot::v13::armorKind(s->item);
            for (auto& a : game->armor) if (a.count > 0 && bot::v13::armorKind(a.item) == kind) return Move::Rejected;
            for (auto& a : game->armor) if (a.count <= 0) { a = {s->item, 1}; if (!--s->count) *s = {}; return Move::Sent; }
        }
        return moveInto(*s, amount, collection == "hotbar_items" ? 9 : 0, collection == "hotbar_items" ? 36 : 9) ? Move::Sent : Move::Rejected;
    }
    return moveInto(*s, amount, 0, 36) ? Move::Sent : Move::Rejected;
}
}
namespace levibatone::bot::v13 {
bool snapshot(const void* player, Snapshot& out, std::string& error) {
    out = {};
    if (!player) { error = "no player"; return false; }
    out.size = 36; out.selectedSlot = game->selected;
    for (int i = 0; i < 36; ++i) if (const auto& s = game->slots[i]; s.count > 0) {
        out.slots[i] = {s.item, s.count}; out.stock[s.item] += s.count; if (i < 9) out.hotbar[i] = s.item;
    }
    return true;
}
}
