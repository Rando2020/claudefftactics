#include "../Source/Splatfall/SFLabPicker.h"
#include "../Source/Splatfall/Core/SFCore.h"
#include <cassert>
#include <cstdio>
#include <vector>

int main()
{
    using namespace SFLabPicker;
    struct State {
        std::vector<int> Ranks;
        int NextRank=3, NextPick=0;
        bool Queue=false, Browsing=true;
    } lab;
    for (const auto& pair:sf::Abilities())
        if (!pair.second.levels.empty()) lab.Ranks.push_back(int(pair.second.levels.size()));
    const int count=int(lab.Ranks.size());
    assert(count>1);
    const int resolutions[][2]={{1280,720},{1600,900},{3840,2160},{1024,768}};
    for (auto& res:resolutions) {
        Layout grid{float(res[0]),float(res[1])};
        auto hit=[&](Box b,bool open=true,int page=0,int ranks=3) {
            assert(b.x>=0 && b.x+b.w<=grid.width && b.y>=0 && b.y+b.h<=grid.height);
            return grid.Hit(b.x+b.w/2,b.y+b.h/2,open,page,count,ranks);
        };
        for (int i=0;i<count;++i) {
            auto box=grid.Cell(i%PageSize);
            assert(hit(box,false)==NoHit);
            int index=hit(box,true,i/PageSize);
            assert(index==i);
            lab.Queue=false;
            lab.Browsing=true;
            Select(lab,index,3);
            assert(lab.NextPick==i && lab.NextRank==(lab.Ranks[i]<3?lab.Ranks[i]:3));
            assert(lab.Queue && !lab.Browsing);
        }
        assert(hit(grid.Button(Style),false)==Style);
        assert(hit(grid.Button(Style),true)==Style);
        for(int a=Previous;a>=ForwardPage;--a) assert(hit(grid.Button(a))==a);
        for(int r=0;r<3;++r) assert(hit(grid.Button(Rank1-r),false)==Rank1-r);
        assert(hit(grid.Button(Rank1-1),false,0,1)==NoHit);
        assert(hit(grid.Cell(count%PageSize),true,count/PageSize)==NoHit);
        assert(grid.Hit(0,0,true,0,count,3)==NoHit);
    }
    std::printf("%d skills at 4 resolutions passed\n",count);
}
