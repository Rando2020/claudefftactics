#pragma once

// Shared canvas and mouse coordinates. All pages are accessible even at narrow aspect ratios.
namespace SFLabPicker
{
enum Action { NoHit=-1, Previous=-2, Next=-3, Browse=-4, Replay=-5, BackPage=-6, ForwardPage=-7, Style=-8, Rank1=-10 };
constexpr int Columns=4, Rows=12, PageSize=Rows*Columns;
struct Box
{
	float x,y,w,h;
	bool Has(float px,float py) const {return px>=x && py>=y && px<x+w && py<y+h;}
};
struct Layout
{
	float width,height,scale;
	Layout(float w,float h):width(w),height(h),scale(w/1480.f<h/1080.f?w/1480.f:h/1080.f){}
	Box Rect(float x,float y,float w,float h) const {return {x*scale,y*scale,w*scale,h*scale};}
	Box Button(int action) const
	{
		float mid=width/(2*scale);
		switch(action)
		{
			case Style:return Rect(mid-165,28,330,53);
			case Previous:return Rect(mid-428,108,118,53);
			case Browse:return Rect(mid-302,108,204,53);
			case Next:return Rect(mid-90,108,105,53);
			case Replay:return Rect(mid+23,108,123,53);
			case BackPage:return Rect(mid-660,213,168,48);
			case ForwardPage:return Rect(mid+492,213,168,48);
			default:return Rect(mid+218+(Rank1-action)*72,108,64,53);
		}
	}
	Box Cell(int i) const {return Rect(width/(2*scale)-660+(i%Columns)*332,284+(i/Columns)*54,324,48);}
	int Hit(float x,float y,bool open,int page,int count,int ranks) const
	{
		if(scale<=0 || count<1) return NoHit;
		if(Button(Style).Has(x,y)) return Style;
		if(Rect(32,39,530,61).Has(x,y)) return Browse;
		for(int a=Previous;a>=Replay;--a) if(Button(a).Has(x,y)) return a;
		for(int i=0;i<3 && i<ranks;++i) if(Button(Rank1-i).Has(x,y)) return Rank1-i;
		if(!open) return NoHit;
		if(Button(BackPage).Has(x,y)) return BackPage;
		if(Button(ForwardPage).Has(x,y)) return ForwardPage;
		for(int i=0;i<PageSize && page*PageSize+i<count;++i)
			if(Cell(i).Has(x,y)) return page*PageSize+i;
		return NoHit;
	}
};
template<class State> void Select(State& lab,int index,int rank)
{
	lab.NextPick=index;
	lab.NextRank=rank>lab.Ranks[index]?lab.Ranks[index]:rank;
	lab.Queue=true;
	lab.Browsing=false;
}
}
