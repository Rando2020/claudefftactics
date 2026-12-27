#include "../Source/Splatfall/Core/SFCore.h"
#include <cassert>
#include <iostream>
using namespace sf;

int main() {
    int hits=0, misses=0;
    for (int seed=1; seed<=128; ++seed) {
        auto b=Battle::Demo(seed);
        auto& a=b.units[0];
        auto& enemy=b.units[3];
        enemy.x=a.x+1; enemy.z=a.z; enemy.fx=-1; enemy.fz=0;
        auto r=b.Perform(a,b.AbFor(a,"attack"),enemy.x,enemy.z);
        assert(r.hits.size()==1);
        int gain=r.hits[0].miss ? 0 : 10;
        if (gain) ++hits; else ++misses;
        assert(r.expEarned==gain && r.jpEarned==gain);
        assert(a.job.exp==gain && a.job.jp==gain);
        auto xp=b.CollectXP();
        auto next=Battle::FromStage(Stages()[1],seed,&xp);
        assert(next.units[0].job.exp==gain && next.units[0].job.jp==gain);
        auto foe=b.Perform(enemy,b.AbFor(enemy,"attack"),a.x,a.z);
        assert(!foe.jpEarned && !foe.expEarned);
    }
    assert(hits && misses);
    auto b=Battle::Demo();
    auto& m=b.units[1];
    auto ground=b.Perform(m,b.AbFor(m,"fireball"),0,0);
    assert(ground.hits.empty() && !ground.jpEarned && !ground.expEarned);
    b.units[4].x=8; b.units[4].z=8; auto spell=b.AbFor(m,"fireball");
    auto area=b.Perform(m,spell,7,8);
    assert(area.hits.size()>=2 && area.expEarned==10 && area.jpEarned==10);
    assert(m.job.jp==10 && m.job.exp==10);
    auto& healer=b.units[2];
    m.hp-=5;
    auto heal=b.Perform(healer,b.AbFor(healer,"renewal"),m.x,m.z);
    assert(heal.jpEarned==10 && heal.expEarned==10);
    for (int i : {0,1,2,6,7}) {
        auto game=Battle::FromStage(Stages()[0],29);
        auto& hero=game.units[i];
        const int hp=hero.hpMax,mp=hero.mpMax,pa=hero.pa,ma=hero.ma;
        auto& victim=game.units[3];
        victim.hp=victim.hpMax=5000;
        victim.x=hero.x+1;victim.z=hero.z;
        auto attack=game.AbFor(hero,"attack");
        attack.hitMin=100;
        for(int action=1;action<=21;++action){
            const auto result=game.Perform(hero,attack,victim.x,victim.z);
            assert(result.expEarned==10 && result.leveled==(action%10==0));
            assert(hero.job.level==1+action/10 && hero.job.exp==action*10%100);
        }
        const bool physical=hero.cls=="knight" || hero.cls=="ranger";
        assert(hero.hpMax==hp+6 && hero.mpMax==mp+2);
        assert(hero.pa==pa+(physical?2:0) && hero.ma==ma+(physical?0:2));
        const auto carry=game.CollectXP();
        auto chapter=Battle::FromStage(Stages()[1],71,&carry);
        bool seen=false;
        for(auto& u:chapter.units) if(u.name==hero.name){
            seen=true;
            Battle::RefreshStats(u);
            assert(u.job.level==3 && u.job.exp==10 && u.hpMax==hero.hpMax && u.mpMax==hero.mpMax && u.pa==hero.pa && u.ma==hero.ma);
        }
        assert(seen);
    }
    std::cout<<"Five heroes passed two level-ups, rollover and stat carryover.\n";
    std::cout << hits << " strikes, " << misses << " misses. Carryover, enemy turns, empty ground, area and healing passed.\n";
}

