#pragma once
#include "Core/SFCore.h"
#include <algorithm>

// A reproducible cast, isolated from the campaign, its RNG and its save data.
// All cells are ordinary combat coordinates. The HUD projects the central 7x7.
namespace sflesson
{
struct Scene
{
	sf::Battle before{}, after{};
	sf::Resolved spell;
	sf::ActionResult result;
	int tx=5, tz=5, art=-1;
	bool valid=false;
	bool area[sf::D][sf::W]{};

	// Compound illustrations overlay a smaller accent on an existing atlas cell.
	struct Layers { int base, accent; };
	static Layers Artwork(int index)
	{
		switch (index)
		{
		case 75: return {35,25}; // Anchor Fall
		case 76: return {19,7};  // Storm Debt
		case 77: return {53,50}; // Sun Thread
		case 78: return {21,9};  // Downpour
		case 79: return {12,17}; // Flash Freeze
		case 80: return {38,21}; // Gale
		case 81: return {44,41}; // Rockfall
		case 82: return {48,44}; // Land's Wrath
		case 83: return {58,38}; // Haste
		case 84: return {9,62};  // Slow
		case 85: return {43,20}; // Gravity Well
		case 86: return {41,37}; // Stone Pillar
		case 87: return {38,14}; // Wildshot
		case 88: return {58,66}; // Rewind
		default: return {index,-1};
		}
	}

	static int Illustration(const std::string& id,int rank)
	{
		// Cell order on the three transparent 5x5 sheets.
		static const std::map<std::string,int> cells={
			{"fireball",0},{"frost",2},{"chain",5},{"cinder",8},{"rime",9},
			{"fulgur",10},{"flare",11},{"whiteout",12},{"staticarc",13},{"firewall",14},
			{"detonate",15},{"prison",16},{"icewall",17},{"beacon",18},{"conduction",19},
			{"thermal",20},{"tempest",21},{"sunfall",22},{"winterhold",23},{"thundercrown",24},
			{"shockwave",25},{"guard",28},{"runeblade",31},{"bash",34},{"intercept",35},
			{"cleave",36},{"iron",37},{"rush",38},{"breakarmor",39},{"sentinel",40},
			{"split",41},{"lionheart",42},{"leap",43},{"earthbreaker",44},{"bastion",45},
			{"prismatic",46},{"eternal",47},{"heavenfall",48},{"wrath",49},
			{"renewal",50},{"sunlance",53},{"sanctuary",56},{"mend",59},{"purify",60},
			{"protect",61},{"shell",62},{"radiance",63},{"hallow",64},{"veil",65},
			{"rebirth",66},{"seraph",67},{"celestial",68},{"revelation",69},{"daybreak",70},
			{"judgment",71},{"haven",72},{"trinity",73},
			{"anchorfall",75},{"stormdebt",76},{"sunthread",77},{"downpour",78},
			{"flashfreeze",79},{"gale",80},{"rockfall",81},{"landswrath",82},
			{"haste",83},{"slow",84},{"gravwell",85},{"stonepillar",86},
			{"wildshot",87},{"rewind",88}
		};
		const auto found=cells.find(id);
		if (found==cells.end()) return -1;
		if (id=="fireball") return rank==3 ? 1 : 0;
		const int cell=found->second;
		const bool distinct=(cell==2 || cell==5 || cell==25 || cell==28 || cell==31 || cell==50 || cell==53 || cell==56);
		return distinct ? cell+rank-1 : cell;
	}

	void Build(const std::string& role,const std::string& id,int rank)
	{
		art=Illustration(id,rank);
		for (int z=0;z<sf::D;++z) for (int x=0;x<sf::W;++x)
		{
			auto& tile=before.tiles[z][x];
			tile.x=x; tile.z=z;
		}
		auto place=[&](int x,int z,const std::string& cls)->sf::Unit& {
			auto& u=before.units.emplace_back();
			u.id=int(before.units.size())-1;
			u.x=x; u.z=z; u.cls=cls;
			u.team=cls=="foe" ? sf::Team::Enemy : sf::Team::Player;
			u.focus=3; u.hpMax=300; u.hp=180; u.mpMax=u.mp=100;
			u.ma=u.pa=12; u.jump=3;
			return u;
		};
		before.units.reserve(10);
		auto& caster=place(tx,tz,role);
		caster.spells={id};
		caster.job.learned[id]=rank;
		spell=before.AbFor(caster,id,rank);
		const bool aid=(spell.kind==sf::Kind::Heal || spell.kind==sf::Kind::Buff) && id!="slow";
		const std::string ally=role=="knight" ? "cleric" : "knight";
		const bool extended=id=="cinder" || id=="rime" || id=="prison" || id=="split" || id=="rush";
		const int reach=id=="flare" ? 0 : id=="fulgur" ? 5 : extended ? std::min(5,spell.range) :
			id=="leap" && rank==3 ? 4 : std::min(3,spell.range);
		tx=std::max(5,2+reach);
		caster.x=tx-reach;
		auto field=[&](int x,int z,sf::Field f){
			auto& tile=before.tiles[z][x]; tile.field=f; tile.fieldTurns=5;
		};
		if (id=="runeblade" || id=="prismatic")
			field(caster.x,tz+(rank==1 && id=="runeblade" ? 0 : 1),rank==2 ? sf::Field::Ice : sf::Field::Fire);
		if (id=="split" || id=="earthbreaker") field(tx-1,tz,sf::Field::Ice);
		if (id=="conduction")
		{
			for (int z=4;z<=6;++z) before.tiles[z][tx].water=true;
			place(6,6,"foe"); place(4,4,"knight");
		}
		else if (id=="frost" && rank==1) before.tiles[tz][tx].water=true;
		else if (reach && !spell.leap && id!="icewall" && id!="firewall" && id!="stonepillar")
		{
			auto& target=place(tx,tz,aid ? ally : "foe");
			if (id=="rebirth") { target.alive=false; target.hp=0; }
			if (id=="detonate" || id=="purify" || id=="daybreak") { target.st.burn=2; target.st.burnDmg=4; }
			if (id=="thermal") { target.st.prison=1; field(tx,tz,sf::Field::Ice); }
			if (id=="judgment" || id=="revelation" || id=="prismatic" || (id=="runeblade" && rank==3)) target.st.protect=2;
			if (id=="bash") target.st.charged=1;
			if (id=="wildshot") field(tx-1,tz,sf::Field::Fire);
			if (id=="rewind") { target.lastTurn={tx,tz+2,260}; target.st.slow=2; }
		}
		if (spell.chain)
		{
			const sf::Step jumps[]={{6,3},{8,4},{7,6},{6,8},{4,7}};
			for (int i=0;i<spell.chain && i<5;++i) place(jumps[i].x,jumps[i].z,"foe");
		}
		else if (spell.pierce)
		{
			for (int k=1;k<=spell.pierce;++k) place(tx+k,tz,"foe");
		}
		else if (spell.line && id!="rush") place(tx-2,tz,"foe");
		else if (id=="trinity")
		{
			place(6,6,ally); place(5,3,"mage"); place(4,7,"foe");
		}
		else if (id=="radiance") { place(4,4,ally); place(6,6,"foe"); }
		else if (id=="cleave") { place(tx,4,"foe"); place(tx,6,"foe"); }
		else if (spell.aoe || id=="guard")
		{
			const int offset=spell.aoe>=2 ? 2 : 1;
			place(tx,tz+offset,aid ? ally : "foe");
			if (spell.aoe>=2) place(tx+1,tz-1,aid ? "mage" : "foe");
			if (id=="seraph") place(2,4,"foe");
		}
		spell=before.AbFor(caster,id,rank);
		// Show a successful use, even for attacks that can miss.
		spell.hitMin=100;
		auto range=before.RangeTiles(spell,caster.x,caster.z);
		valid=before.ValidTarget(spell,caster,tx,tz) && std::any_of(range.begin(),range.end(),
			[&](sf::Step p){return p.x==tx && p.z==tz;});
		for (auto p:before.AoeTiles(spell,tx,tz)) area[p.z][p.x]=true;
		if (spell.line && id!="rush") for (int x=caster.x+1;x<tx;++x) area[tz][x]=true;
		if (spell.noSelf) area[caster.z][caster.x]=false;
		after=before;
		result=after.Perform(after.units.front(),spell,tx,tz);
		for (auto& hit:result.hits)
		{
			const auto& u=before.units[hit.unit];
			area[u.z][u.x]=true;
		}
		if (id=="beacon")
			for (int turn=0;turn<3;++turn)
				for (auto h:after.EndTurn(after.units.front(),false,false)) result.hits.push_back(h);
	}
};
}
