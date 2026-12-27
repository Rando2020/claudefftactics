#include "../Source/Splatfall/SFLessonScene.h"
#include <cstdio>
int main()
{
	int checked=0,failed=0;
	std::map<int,std::string> illustrations;
	auto demo=sf::Battle::Demo();
	for (const auto& u:sf::Battle::FromStage(sf::Stages()[0],1).units) if (u.cls=="chrono") demo.units.push_back(u); // not in the demo party
	for (const auto& hero:demo.units) if (hero.team==sf::Team::Player)
	for (const auto& id:hero.spells)
	for (int rank=1;rank<=int(sf::Abilities().at(id).levels.size());++rank)
	{
		sflesson::Scene scene;
		scene.Build(hero.cls,id,rank);
		const auto& s=scene.spell;
		const auto& hits=scene.result.hits;
		auto check=[&](bool ok,const char* what){
			if (!ok) { printf("FAIL %s %s %d %s\n",hero.cls.c_str(),id.c_str(),rank,what); ++failed; }
		};
		check(scene.valid,"invalid aim");
		const auto art=sflesson::Scene::Artwork(scene.art);
		check(art.base>=0 && art.base<75 && art.accent>=-1 && art.accent<75,"missing art");
		check(scene.art<75 || (art.accent>=0 && art.base!=art.accent),"missing overlay");
		auto& owner=illustrations[art.base*76+art.accent+1];
		check(owner.empty() || owner==id,"another ability uses this picture");
		owner=id;
		check(scene.after.units.front().mp<100,"no cast");
		if (id=="frost" && rank==1) check(scene.after.tiles[5][5].field==sf::Field::Ice,"frozen water");
		if (id=="conduction") check(hits.size()==2 && scene.area[4][4] && scene.area[6][6],"both banks");
		if (id=="cleave") check(hits.size()==3 && scene.area[4][5] && scene.area[6][5],"sweep");
		if (id=="flare") check(!scene.area[5][5],"caster spared");
		if (id=="rush") check(scene.after.units.front().x==scene.tx-1,"charge ends beside original target");
		if (id=="split") check(scene.after.tiles[5][scene.tx-1].rubble>0,"rubble");
		if (id=="purify") check(!scene.after.units[1].st.burn,"cleanse");
		if (id=="trinity" || id=="radiance")
		{
			bool healed=false,harmed=false;
			for (auto& h:hits) {healed|=h.heal; harmed|=!h.heal;}
			check(healed && harmed,"mixed effect");
		}
		if (s.chain) check(int(hits.size())==1+s.chain,"chain length");
		if (s.pierce) check(int(hits.size())==1+s.pierce,"pierce length");
		if (s.leap) check(scene.after.units.front().x==scene.tx,"landing");
		if (id=="rebirth") check(scene.after.units[1].alive,"revive");
		if (id=="beacon") check(!hits.empty(),"delayed strike");
		if (id=="icewall" || id=="firewall") for (int z=4;z<=6;++z) check(scene.area[z][5],"wall");
		if (id=="rush" || id=="earthbreaker" || (id=="shockwave" && rank>1)) check(!scene.result.pushed.empty(),"push");
		for (const auto& u:scene.after.units) check(u.x>=2 && u.x<=8 && u.z>=2 && u.z<=8,"off board");
		++checked;
	}
	printf("%d previews, %d failures\n",checked,failed);
	return failed || checked<174;
}
