// The End: an island with ten pillars, crystals that heal the dragon, the dragon
// itself, its breath, endermen that mind being looked at, and the bow. Sizes, health
// and the flight of arrows are those of Mojang's bedrock-samples 1.26; how the dragon
// moves and what counts as a hit on its body are modelled on the Java game.
namespace {
constexpr double kPi=3.14159265358979;
double endTop(unsigned seed,int x,int z) {
    const double r=std::hypot(x,z),edge=88+double(seed%23)+5*std::sin(std::atan2(z,x)*5+seed);
    if (r>edge) return -1;
    return 61+2.5*std::sin(x*.06+seed%7)*std::cos(z*.07+seed%5)-std::max(0.,r-edge*.7)*.35;
}
}
void Game::buildEnd() {
    chunks.clear();populate=nullptr;entities.clear();updates.clear();fires.clear();levels.clear();spawners.clear();digging.reset();
    const unsigned seed=endSeed;
    generate=[seed](Chunk& c,int cx,int cz) {
        for (int x=0;x<16;++x) for (int z=0;z<16;++z) {
            const int wx=cx*16+x,wz=cz*16+z;const double top=endTop(seed,wx,wz);if (top<0) continue;
            const int thick=2+int((110-std::hypot(wx,wz))*.35);
            for (int y=int(top)-thick;y<=int(top);++y) cell(c,x,y,z)=id("end_stone");
        }
    };
    dimension=2;std::memcpy(dimensionBytes.data()+sdk::offsets::Dimension::mId,&dimension,sizeof(dimension));
    for (int x=98;x<=102;++x) for (int z=-2;z<=2;++z) {put({x,48,z},"obsidian");for (int y=49;y<=51;++y) put({x,y,z},"air");}
    // Pillars in a random order; the second and third smallest have cages.
    std::array<int,10> order{};for (int i=0;i<10;++i) order[std::size_t(i)]=i;
    std::mt19937 shuffle(seed*7919+1);for (int i=9;i>0;--i) std::swap(order[std::size_t(i)],order[shuffle()%unsigned(i+1)]);
    for (int n=0;n<10;++n) {
        const int i=order[std::size_t(n)],x=int(std::floor(42*std::cos(2*(-kPi+kPi/10*n)))),z=int(std::floor(42*std::sin(2*(-kPi+kPi/10*n)))),r=2+i/3,h=76+3*i;
        for (int dx=-r;dx<=r;++dx) for (int dz=-r;dz<=r;++dz) if (dx*dx+dz*dz<=r*r+1) fill({x+dx,40,z+dz},{x+dx,h-1,z+dz},"obsidian");
        if (i==1||i==2) for (int dx=-2;dx<=2;++dx) for (int dz=-2;dz<=2;++dz) for (int m=0;m<=3;++m)
            if (std::abs(dx)==2||std::abs(dz)==2||m==3) put({x+dx,h+m,z+dz},"iron_bars");
        put({x,h,z},"bedrock");put({x,h+1,z},"fire");
        auto& c=spawn(EnderCrystal,{x+.5,h+1.,z+.5},1);c.body.width=2;c.body.height=2;
    }
    endPortal={0,int(endTop(seed,0,0))+1,0};const int p=endPortal.y;
    for (int dx=-4;dx<=4;++dx) for (int dz=-4;dz<=4;++dz) {
        const double d=std::hypot(dx,dz);if (d>=3.5) continue;
        put({dx,p-1,dz},d<2.5?"bedrock":"end_stone");
        for (int y=p+1;y<p+12;++y) put({dx,y,dz},"air");
        put({dx,p,dz},d<2.5?"air":"bedrock");
    }
    for (int y=p;y<p+4;++y) put({0,y,0},"bedrock");
    for (const auto& [dx,dz]:{std::pair{1,0},{-1,0},{0,1},{0,-1}}) put({dx,p+2,dz},"torch");
    auto& d=spawn(EnderDragon,{0,90,0},200);d.body.width=dragonWidth;d.body.height=4;
    dragon={};
    for (int n=0;n<endermen;++n) {
        const double a=double(shuffle()%6283)/1000,r=12+double(shuffle()%60);const int x=int(r*std::cos(a)),z=int(r*std::sin(a));
        spawn(Enderman,{x+.5,endTop(seed,x,z)<0?-60:std::floor(endTop(seed,x,z))+1,z+.5},40).body.height=2.9;
    }
}
// Released after being drawn for `ticks`.
void Game::shootBow(int ticks) {
    double f=ticks/20.;f=std::min(1.,(f*f+f*2)/3);if (f<.1) return;
    for (auto& s:slots) if (s.item=="arrow"&&s.count>0) {
        if (!--s.count) s={};
        std::normal_distribution<double> off(0,.0075);
        const double pitch=player.facing.x*kPi/180,yaw=player.facing.y*kPi/180;
        const V v{-std::sin(yaw)*std::cos(pitch)+off(random),-std::sin(pitch)+off(random),std::cos(yaw)*std::cos(pitch)+off(random)};
        auto& a=spawn(PlayerArrow,{body.at.x,body.at.y+1.52,body.at.z},1);
        a.body.width=a.body.height=.25;a.body.speed={v.x*3*f,v.y*3*f,v.z*3*f};++arrowsShot;return;
    }
}
void Game::burst(const V& at,double power,const std::string& why) {
    const double d=std::hypot(body.at.x-at.x,body.at.y-at.y,body.at.z-at.z)/(2*power);
    if (d<1) {const double i=1-d;hurt((i*i+i)/2*7*2*power+1,why);}
}
void Game::stepArrow(Entity& a) {
    auto& b=a.body;
    if (a.age>300||b.grounded) {if (a.age>100) a.health=0;return;}
    for (int part=0;part<12&&a.health>0;++part) {
        b.at.x+=b.speed.x/12;b.at.y+=b.speed.y/12;b.at.z+=b.speed.z/12;
        for (auto& e:entities) {
            if (e->health<=0||(e->type!=EnderCrystal&&e->type!=EnderDragon&&e->type!=Enderman)) continue;
            const auto box=boxOf(e->body);
            if (b.at.x<box.x0||b.at.x>box.x1||b.at.y<box.y0||b.at.y>box.y1||b.at.z<box.z0||b.at.z>box.z1) continue;
            if (e->type==Enderman) {e->angry=true;e->body.at.x+=double(random()%16)-8;e->body.at.z+=double(random()%16)-8;e->body.at.y+=3;continue;}
            a.health=0;
            if (e->type==EnderCrystal) {
                e->health=0;++crystalsShot;burst(e->body.at,6,"crystal");
                for (auto& d:entities) if (d->type==EnderDragon&&dragon.healer==e.get()) d->health-=10;
            } else if (!dragon.sitting()) {e->health-=9/4.+1;++arrowsLanded;}
            break;
        }
        if (a.health>0&&!collision(at(cellOf(b.at))).empty()) {b.grounded=true;b.speed={};break;}
    }
    b.speed={b.speed.x*.99,b.speed.y*.99-arrowFall,b.speed.z*.99};
}
// Breath that lies on the ground. Armor does not help against it.
void Game::stepCloud(Entity& c) {
    const double wide=c.body.width/2;
    if (c.age>c.fuse) {c.health=0;return;}
    if (c.age>10&&std::hypot(body.at.x-c.body.at.x,body.at.z-c.body.at.z)<wide&&std::abs(body.at.y-c.body.at.y)<1.5&&c.cooldown==0) {hurt(breath,"breath");c.cooldown=20;}
}
void Game::stepDragon(Entity& e) {
    auto& d=dragon;auto& b=e.body;const V me=body.at;const int p=endPortal.y;
    const auto crystals=int(std::count_if(entities.begin(),entities.end(),[](auto& c){return c->type==EnderCrystal&&c->health>0;}));
    if (d.phase!=Dragon::Dying&&e.health<=0) {e.health=1;d.phase=Dragon::Dying;d.clock=0;if (verbose) std::cout<<"  "<<tick/20.<<"s the dragon is dying\n";}
    ++d.clock;
    const auto fly=[&](V to,double speed) {
        const double dx=to.x-b.at.x,dy=to.y-b.at.y,dz=to.z-b.at.z,n=std::max(.01,std::hypot(dx,dy,dz));
        const double turn=.12;b.speed={b.speed.x+(dx/n*speed-b.speed.x)*turn,b.speed.y+(dy/n*speed-b.speed.y)*turn,b.speed.z+(dz/n*speed-b.speed.z)*turn};
        b.at={b.at.x+b.speed.x,b.at.y+b.speed.y,b.at.z+b.speed.z};
        return n;
    };
    const double flat=std::hypot(me.x-b.at.x,me.z-b.at.z);
    const auto enter=[&](Dragon::Phase phase) {
        d.phase=phase;d.clock=0;
        if (verbose) std::cout<<"  "<<tick/20.<<"s dragon phase "<<int(phase)<<", health "<<e.health<<", "<<crystals<<" crystals\n";
    };
    // Crystals heal it from 32 blocks away.
    d.healer=nullptr;double least=32+b.width/2;
    for (auto& c:entities) if (c->type==EnderCrystal&&c->health>0)
        if (const double r=std::hypot(c->body.at.x-b.at.x,c->body.at.y-b.at.y,c->body.at.z-b.at.z);r<least) {least=r;d.healer=c.get();}
    if (d.healer&&tick%10==0&&d.phase!=Dragon::Dying) e.health=std::min(200.,e.health+1);
    switch (d.phase) {
    case Dragon::Circling: {
        const double r=crystals?60:40,a=d.angle;
        if (fly({r*std::cos(a),d.height,r*std::sin(a)},.9)<8||d.clock>200) {
            d.clock=0;d.angle+=(random()%8?1:-1)*kPi/6;d.height=73+double(random()%20);
            if (random()%unsigned(crystals+3)==0) {enter(Dragon::Approach);break;}
            if (random()%unsigned(crystals+2)==0&&flat<90) enter(Dragon::Strafe);
        }
        break;
    }
    case Dragon::Strafe:
        fly({me.x+20*std::cos(d.angle),me.y+18,me.z+20*std::sin(d.angle)},.9);
        if (d.clock>20&&flat<50&&clear({b.at.x,b.at.y-1,b.at.z},{me.x,me.y+1,me.z})) {
            const double dx=me.x-b.at.x,dy=me.y+.5-b.at.y,dz=me.z-b.at.z,n=std::hypot(dx,dy,dz);
            auto& ball=spawn(DragonFireball,{b.at.x,b.at.y-1,b.at.z},1);ball.body.width=ball.body.height=.31;ball.body.speed={dx/n*1.3,dy/n*1.3,dz/n*1.3};
            ++fireballs;enter(Dragon::Circling);
        } else if (d.clock>160) enter(Dragon::Circling);
        break;
    case Dragon::Charge:
        if (fly(d.target,1.5)<4||d.clock>80) enter(Dragon::Circling);
        break;
    case Dragon::Approach:
        if (fly({.5,double(p+4),.5},std::hypot(b.at.x,b.at.z)<12?.35:.9)<1||d.clock>400) {b.at={.5,double(p+4),.5};b.speed={};d.taken=e.health;d.breaths=0;d.alone=0;++landings;enter(Dragon::Scanning);}
        break;
    case Dragon::Scanning:
        d.alone=flat<20?0:d.alone+1;
        if (flat<20) d.facing=std::atan2(me.z-b.at.z,me.x-b.at.x);
        if (flat<20&&d.clock>=65) enter(Dragon::Flaming);
        else if (d.alone>=100) {d.target=me;enter(flat<150?Dragon::Charge:Dragon::Circling);}
        break;
    case Dragon::Flaming:
        if (d.clock==10) {
            auto& c=spawn(BreathCloud,{.5+9*std::cos(d.facing),double(p),.5+9*std::sin(d.facing)},1);c.body.width=10;c.body.height=.5;c.fuse=200;
            while (c.body.at.y>p-6&&collision(at(cellOf({c.body.at.x,c.body.at.y-1,c.body.at.z}))).empty()) --c.body.at.y;
        }
        if (d.clock>=200) enter(++d.breaths>=4?Dragon::Circling:Dragon::Scanning);
        break;
    case Dragon::Dying:
        fly({0,double(p+12),0},.5);
        if (d.clock>=200) {
            e.health=0;d.phase=Dragon::Dead;++dragonsKilled;
            for (int dx=-3;dx<=3;++dx) for (int dz=-3;dz<=3;++dz) if ((dx||dz)&&std::hypot(dx,dz)<2.5) put({dx,p,dz},"end_portal");
            put({0,p+4,0},"dragon_egg");
        }
        break;
    case Dragon::Dead:break;
    }
    if (d.sitting()) {
        if (d.taken-e.health>50) enter(Dragon::Circling); // Too many blows: it takes off.
        const V head{b.at.x+6.5*std::cos(d.facing),b.at.y,b.at.z+6.5*std::sin(d.facing)};
        if (std::hypot(me.x-head.x,me.z-head.z)<1.8&&me.y+1.8>head.y-1&&me.y<head.y+3&&!e.cooldown) {e.cooldown=20;hurt(10,"mob attack");}
        else if (wings&&flat<8&&tick%50==0&&flat>.1) {body.speed.x+=(me.x-b.at.x)/flat*wings;body.speed.y=std::max(body.speed.y,.2);body.speed.z+=(me.z-b.at.z)/flat*wings;}
    } else if (d.phase!=Dragon::Dying&&!e.cooldown&&flat<5&&std::abs(me.y+1-b.at.y-2)<4) {
        e.cooldown=20;++rammed;
        if (hurt(d.phase==Dragon::Charge?10:5,"mob attack")) body.speed={(me.x-b.at.x)/std::max(flat,.1)*1.2,.7,(me.z-b.at.z)/std::max(flat,.1)*1.2};
    }
}
void Game::stepEnd() {
    if (dimension!=2) return;
    std::vector<Entity*> now;for (auto& e:entities) now.push_back(e.get());
    for (auto* e:now) {
        if (e->type!=EnderDragon&&e->type!=PlayerArrow&&e->type!=BreathCloud&&e->type!=DragonFireball&&e->type!=Enderman) continue;
        if (e->type==Enderman) { // Looked in the face for a quarter of a second.
            const V eye{body.at.x,body.at.y+1.62,body.at.z};const double pitch=player.facing.x*kPi/180,yaw=player.facing.y*kPi/180;
            const double dx=e->body.at.x-eye.x,dy=e->body.at.y+2.55-eye.y,dz=e->body.at.z-eye.z,n=std::max(.1,std::hypot(dx,dy,dz));
            const double dot=(-std::sin(yaw)*std::cos(pitch)*dx-std::sin(pitch)*dy+std::cos(yaw)*std::cos(pitch)*dz)/n;
            e->fuse=n<64&&dot>1-.025/n&&clear(eye,{e->body.at.x,e->body.at.y+2.55,e->body.at.z})?e->fuse+1:0;
            if (e->fuse>=5&&!e->angry) {e->angry=true;++stared;if (verbose) std::cout<<"  "<<tick/20.<<"s an enderman "<<n<<" blocks away was looked at\n";}
            if (e->body.at.y<30) e->health=0;
            continue;
        }
        ++e->age;if (e->cooldown>0) --e->cooldown;
        if (e->type==PlayerArrow) stepArrow(*e);
        else if (e->type==BreathCloud) stepCloud(*e);
        else if (e->type==EnderDragon) stepDragon(*e);
        else {
            auto& b=e->body;
            for (int part=0;part<4&&e->health>0;++part) {
                b.at={b.at.x+b.speed.x/4,b.at.y+b.speed.y/4,b.at.z+b.speed.z/4};
                if (e->age>200||!collision(at(cellOf(b.at))).empty()||std::hypot(b.at.x-body.at.x,b.at.y-body.at.y-.9,b.at.z-body.at.z)<1) {
                    e->health=0;auto& c=spawn(BreathCloud,{b.at.x,std::floor(b.at.y)+1,b.at.z},1);c.body.width=12;c.body.height=.5;c.fuse=120;
                }
            }
        }
        e->location={float(e->body.at.x),float(e->body.at.y),float(e->body.at.z)};
    }
    if (touches(body,[](auto& n){return n=="end_portal";})) { // The credits, and home.
        won=true;chunks.clear();entities.clear();digging.reset();
        generate=[](Chunk& c,int,int) {for (int x=0;x<16;++x) for (int z=0;z<16;++z) for (int y=50;y<64;++y) cell(c,x,y,z)=id(y<63?"stone":"grass_block");};
        dimension=0;std::memcpy(dimensionBytes.data()+sdk::offsets::Dimension::mId,&dimension,sizeof(dimension));
        place(.5,64,.5);screen=Screen::Other;loading=40;
    }
    if (body.at.y<0) hurt(4,"void");
}
