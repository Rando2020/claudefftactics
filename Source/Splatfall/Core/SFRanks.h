#pragma once
#include "SFCore.h"

namespace sf
{
// Only single-rank spells opt in. Established three-rank lines retain their authored data.
enum class Upgrade { Power, Reach, Delay, Cover, Iron, Broken, Sentinel, Eternal, Bastion,
	Burn, Slow, Bounce, Fire, Wall, Beacon, Protect, Shell, Hallow, Veil, Revive, Celestial, Haven };

struct RankPlan
{
	const char* id;
	int mpStep;
	int powerPercent;
	Upgrade extra;
};

inline void ExtendRanks(std::map<std::string, Ability>& book)
{
	static constexpr RankPlan plans[] = {
		{"bash", 2, 15, Upgrade::Delay},
		{"intercept", 2, 0, Upgrade::Cover},
		{"cleave", 2, 20, Upgrade::Power},
		{"iron", 2, 0, Upgrade::Iron},
		{"rush", 2, 15, Upgrade::Reach},
		{"breakarmor", 2, 15, Upgrade::Broken},
		{"sentinel", 2, 0, Upgrade::Sentinel},
		{"split", 2, 20, Upgrade::Reach},
		{"lionheart", 3, 20, Upgrade::Power},
		{"eternal", 3, 0, Upgrade::Eternal},
		{"heavenfall", 3, 25, Upgrade::Power},
		{"wrath", 3, 25, Upgrade::Power},
		{"trinity", 4, 30, Upgrade::Power},
		{"earthbreaker", 2, 20, Upgrade::Power},
		{"bastion", 2, 0, Upgrade::Bastion},
		{"prismatic", 3, 25, Upgrade::Power},
		{"anchorfall", 2, 15, Upgrade::Power},
		{"cinder", 2, 15, Upgrade::Reach},
		{"rime", 2, 15, Upgrade::Reach},
		{"fulgur", 3, 25, Upgrade::Power},
		{"flare", 3, 15, Upgrade::Burn},
		{"whiteout", 3, 15, Upgrade::Slow},
		{"staticarc", 3, 10, Upgrade::Bounce},
		{"firewall", 3, 15, Upgrade::Fire},
		{"detonate", 2, 25, Upgrade::Power},
		{"prison", 2, 15, Upgrade::Reach},
		{"icewall", 3, 0, Upgrade::Wall},
		{"beacon", 3, 0, Upgrade::Beacon},
		{"conduction", 3, 20, Upgrade::Power},
		{"thermal", 3, 30, Upgrade::Power},
		{"tempest", 4, 20, Upgrade::Slow},
		{"sunfall", 4, 30, Upgrade::Power},
		{"winterhold", 4, 25, Upgrade::Power},
		{"thundercrown", 4, 25, Upgrade::Power},
		{"stormdebt", 2, 20, Upgrade::Power},
		{"mend", 2, 25, Upgrade::Power},
		{"purify", 2, 20, Upgrade::Power},
		{"protect", 2, 0, Upgrade::Protect},
		{"shell", 2, 0, Upgrade::Shell},
		{"radiance", 3, 15, Upgrade::Power},
		{"hallow", 3, 0, Upgrade::Hallow},
		{"veil", 2, 0, Upgrade::Veil},
		{"rebirth", 4, 0, Upgrade::Revive},
		{"seraph", 4, 30, Upgrade::Power},
		{"celestial", 3, 0, Upgrade::Celestial},
		{"revelation", 4, 30, Upgrade::Power},
		{"daybreak", 4, 30, Upgrade::Power},
		{"judgment", 4, 25, Upgrade::Power},
		{"haven", 3, 0, Upgrade::Haven},
		{"sunthread", 2, 20, Upgrade::Power},
		{"hex", 2, 15, Upgrade::Slow},
	};
	for (const auto& plan : plans)
	{
		auto& a = book.at(plan.id);
		if (a.levels.size()!=1) continue;
		for (int step : {1,2})
		{
			auto l = a.levels.front();
			l.mp += plan.mpStep * step;
			l.power += plan.powerPercent * step / 100.f;
			const auto number = [](int n){ return std::to_string(n); };
			switch (plan.extra)
			{
			case Upgrade::Reach: l.range=a.range+step; l.desc+=" Range "+number(l.range)+"."; break;
			case Upgrade::Delay: l.desc="Push one tile. Delay "+number(30+10*step)+" CT or stun Charged foes."; break;
			case Upgrade::Cover: l.desc="Intercept "+number(1+step)+" direct hits for one ally."; break;
			case Upgrade::Iron: l.desc="Reduce damage and resist pushes for "+number(3+step)+" turns."; break;
			case Upgrade::Broken: l.desc="Crack armor for "+number(3+step)+" turns. Judgment exploits it."; break;
			case Upgrade::Sentinel: l.desc="Counter up to "+number(1+step)+" approaches before your next turn."; break;
			case Upgrade::Eternal: l.desc="Grant Protect, "+number(14+6*step)+" barrier and cover "+number(3+step)+" hits."; break;
			case Upgrade::Bastion: l.protect=4+step; l.desc="Protect nearby allies for "+number(l.protect)+" turns. Intercept "+number(3+step)+" hits."; break;
			case Upgrade::Burn: l.burn+=step; l.desc="Burn the ring around you for "+number(l.burn)+" turns. Spares the caster."; break;
			case Upgrade::Slow: l.slow+=step;
				l.desc = a.id=="hex" ? "Bind one target." : a.id=="tempest" ? "Ice a cross. Hits allies." : "Freeze a cross. Hits allies.";
				l.desc+=" Slow for "+number(l.slow)+" turns."; break;
			case Upgrade::Bounce: l.chain+=step; l.desc="Arc to up to "+number(l.chain+1)+" targets. Slow for one turn."; break;
			case Upgrade::Fire: l.desc+=" Ground damage +"+number(step)+"."; break;
			case Upgrade::Wall: l.desc="Block up to three empty tiles for "+number(6+2*step)+" unit turns."; break;
			case Upgrade::Beacon: l.desc="After two unit turns, strike the occupant for "+number(200+50*step)+"% magic power."; break;
			case Upgrade::Protect: l.desc="Reduce incoming damage for "+number(3+step)+" turns."; break;
			case Upgrade::Shell: l.desc="Halve magic damage for "+number(3+step)+" turns."; break;
			case Upgrade::Hallow: l.desc="Consecrate a cross. Regenerate "+number(5+2*step)+" HP for three turns."; break;
			case Upgrade::Veil: l.desc="Absorb up to "+number(14+6*step)+" damage."; break;
			case Upgrade::Revive: l.desc="Revive a fallen ally at "+number(40+20*step)+"% HP on an empty tile."; break;
			case Upgrade::Celestial: l.desc="Consecrate a dome. Grant Shell and "+number(14+6*step)+" barrier."; break;
			case Upgrade::Haven: l.protect=4+step; l.desc="Protect allies for "+number(l.protect)+" turns and consecrate the ground."; break;
			case Upgrade::Power: break;
			}
			if (plan.powerPercent) l.desc+=" Power "+number(int(l.power*100.f+.5f))+"%.";
			a.levels.push_back(l);
		}
	}
}
} // namespace sf
