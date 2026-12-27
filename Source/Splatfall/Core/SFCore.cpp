// Splatfall tactics rules. A straight port of the web demo's rules so both builds play the same.
#include "SFCore.h"
#include "SFTree.h"
#include "SFRanks.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace sf
{

namespace
{
const char* MAP[D] = {
	"112222100001",
	"112332100011",
	"11233210w011",
	"0012221ww001",
	"00011100w000",
	"00000000ww00",
	"000ww0000w00",
	"00ww00000100",
	"0ww000001210",
	"000000012321",
	"000000123321",
	"000001223210",
};
const int TREES[][2] = {{0, 6}, {1, 10}, {10, 2}, {5, 8}, {6, 4}};
const int CRYSTAL[2] = {11, 4};

struct ClassDef
{
	const char* label;
	int hp, mp, pa, ma, def, mdef, spd, move, jump;
	float scale;
	std::vector<std::string> spells;
};

const std::map<std::string, ClassDef>& Classes()
{
	static const std::map<std::string, ClassDef> C = {
		{"ranger", {"Ranger", 32, 26, 10, 4, 4, 4, 8, 4, 4, 1.f, {"pinshot", "windpiercer", "arrowrain", "hawkeye"}}},
		{"knight", {"Knight", 46, 24, 13, 3, 7, 3, 8, 4, 3, 1.f, {"shockwave", "guard", "runeblade", "anchorfall", "bash", "intercept", "cleave", "iron", "rush", "breakarmor", "sentinel", "split", "lionheart", "eternal", "heavenfall", "wrath", "trinity", "leap", "earthbreaker", "bastion", "prismatic"}}},
		{"mage", {"Arcanist", 28, 48, 5, 15, 3, 8, 7, 3, 2, 1.f, {"fireball", "frost", "chain", "stormdebt", "cinder", "rime", "fulgur", "flare", "whiteout", "staticarc",
			"firewall", "detonate", "prison", "icewall", "beacon", "conduction", "thermal", "tempest", "sunfall", "winterhold", "thundercrown"}}},
		{"cleric", {"Cleric", 34, 40, 7, 12, 4, 8, 6, 4, 2, 1.f, {"renewal", "sunlance", "sanctuary", "sunthread", "mend", "purify", "protect", "shell", "radiance", "hallow", "veil", "rebirth", "seraph", "celestial", "revelation", "trinity", "daybreak", "judgment", "haven"}}},
		{"shaper", {"Landshaper", 34, 40, 7, 13, 5, 6, 7, 4, 3, 1.f, {"downpour", "gale", "stonepillar", "rockfall", "landswrath"}}},
		{"chrono", {"Time Mage", 32, 42, 5, 13, 4, 7, 7, 3, 3, 1.f, {"haste", "slow", "gravwell"}}},
		{"goblin", {"Goblin", 34, 12, 11, 0, 4, 2, 9, 4, 3, .86f, {"bomb"}}},
		{"brute", {"Ogre Brute", 56, 12, 16, 0, 8, 2, 5, 3, 2, 1.22f, {"slam"}}},
		{"hexer", {"Hexer", 34, 50, 5, 13, 3, 7, 7, 3, 2, 1.f, {"voidbolt", "hex"}}},
	};
	return C;
}

Ability Make(const char* id, const char* name, Kind kind, int range, int minRange, int aoe, std::vector<AbilityLevel> levels)
{
	Ability a;
	a.id = id;
	a.name = name;
	a.kind = kind;
	a.range = range;
	a.minRange = minRange;
	a.aoe = aoe;
	a.levels = std::move(levels);
	return a;
}

AbilityLevel Lv(int mp, float power, const char* desc)
{
	AbilityLevel l;
	l.mp = mp;
	l.power = power;
	l.desc = desc;
	return l;
}

bool Archery(const std::string& id)
{
	return id=="pinshot" || id=="windpiercer" || id=="arrowrain" || id=="hawkeye";
}

int Sign(int v) { return (v > 0) - (v < 0); }
int RoundI(float v) { return static_cast<int>(std::floor(v + 0.5f)); } // matches JS Math.round for our ranges
} // namespace

const std::map<std::string, Ability>& Abilities()
{
	static const std::map<std::string, Ability> A = [] {
		std::map<std::string, Ability> m;
		{
			Ability a = Make("attack", "Attack", Kind::Phys, 1, 1, 0, {Lv(0, 1.f, "Weapon strike. Side and back hits are stronger.")});
			a.vert = 2;
			m["attack"] = a;
			m["pinshot"] = Make("pinshot", "Pinning Shot", Kind::Phys, 5, 1, 0,
				{Lv(6, .85f, "Pin a foe in place for one turn. They can still act."),
				 Lv(8, 1.05f, "Pin a foe for one turn with a stronger shot."),
				 Lv(10, 1.25f, "Pin a foe for one turn with a heavy arrow.")});
			m["windpiercer"] = Make("windpiercer", "Windpiercer", Kind::Phys, 6, 1, 0, {
				Lv(5, .80f, "Shoot through foes in a straight line. Spares allies."),
				Lv(7, 1.f, "Stronger line shot through foes. Spares allies."),
				Lv(9, 1.2f, "Heavy line shot through foes. Spares allies.")});
			m["windpiercer"].line = true;
			m["arrowrain"] = Make("arrowrain", "Arrow Rain", Kind::Phys, 5, 2, 1, {
				Lv(7, .70f, "Rain arrows on foes in a five-tile cross."),
				Lv(9, .90f, "A stronger volley over the same five-tile cross."),
				Lv(12, 1.10f, "Heavy arrows strike foes in a five-tile cross.")});
			m["hawkeye"] = Make("hawkeye", "Hawk's Eye", Kind::Phys, 6, 2, 0, {
				Lv(6, 1.f, "Never misses. Break armor for 2 turns."),
				Lv(8, 1.2f, "Never misses. Break armor for 3 turns."),
				Lv(11, 1.45f, "Never misses. Break armor for 4 turns.")});
			m["hawkeye"].hitMin = 100;
		}
		{
			AbilityLevel l1 = Lv(10, 1.3f, "3x3 blast. Grass burns for two unit turns."); l1.aoe = 1;
			AbilityLevel l2 = Lv(14, 1.5f, "3x3 blast. Burns targets and grass for two turns."); l2.aoe = 1; l2.burn = 2;
			AbilityLevel l3 = Lv(20, 1.7f, "3x3 inferno. Units burn for three turns, grass for two."); l3.aoe = 1; l3.burn = 3;
			m["fireball"] = Make("fireball", "Fireball", Kind::Mag, 5, 1, 1, {l1, l2, l3});
		}
		{
			AbilityLevel l1 = Lv(7, 1.6f, "Freeze a tile for 12 turns. Extinguishes fire and bridges water.");
			AbilityLevel l2 = Lv(10, 1.75f, "Freeze two tiles in line. Extinguishes fire and bridges water."); l2.pierce = 1;
			AbilityLevel l3 = Lv(14, 1.9f, "Freeze three tiles in line and Slow targets for two turns."); l3.pierce = 2; l3.slow = 2;
			m["frost"] = Make("frost", "Frost Lance", Kind::Mag, 6, 1, 0, {l1, l2, l3});
		}
		{
			AbilityLevel l1 = Lv(12, 1.15f, "Up to 3 targets. Jumps 3 tiles, or 5 from ice or a bridge."); l1.chain = 2;
			AbilityLevel l2 = Lv(15, 1.25f, "Up to 4 targets. Jumps 3 tiles, or 5 from ice or a bridge."); l2.chain = 3;
			AbilityLevel l3 = Lv(19, 1.35f, "Up to 5 targets. Jumps 3 tiles, or 5 from ice or a bridge."); l3.chain = 4;
			m["chain"] = Make("chain", "Chain Lightning", Kind::Mag, 5, 1, 0, {l1, l2, l3});
		}
		{
			// Landshaper: every skill changes the ground or draws on it. None of them hurt allies.
			AbilityLevel l1 = Lv(6, .6f, "Soak a cross for 12 turns. Puts out fire. Wet ground freezes and conducts."); l1.aoe = 1;
			AbilityLevel l2 = Lv(9, .75f, "Soak a wide area for 12 turns. Puts out fire."); l2.aoe = 2;
			AbilityLevel l3 = Lv(12, .95f, "Soak a wide area and Slow foes caught in it for a turn."); l3.aoe = 2; l3.slow = 1;
			m["downpour"] = Make("downpour", "Downpour", Kind::Mag, 5, 0, 1, {l1, l2, l3});
			l1 = Lv(7, 1.f, "Freeze a tile. A puddle freezes from end to end."); l1.aoe = 0;
			l2 = Lv(10, 1.1f, "Freeze a cross and every puddle it touches."); l2.aoe = 1;
			l3 = Lv(13, 1.3f, "Freeze a cross and every puddle it touches. Slows foes for two turns."); l3.aoe = 1; l3.slow = 2;
			m["flashfreeze"] = Make("flashfreeze", "Flash Freeze", Kind::Mag, 5, 1, 0, {l1, l2, l3});
			m["gale"] = Make("gale", "Gale", Kind::Mag, 4, 1, 0, {
				Lv(6, .7f, "Blow a line of foes back one tile, and spread fire on the line one tile downwind."),
				Lv(9, .85f, "Blow a line of foes back two tiles, and spread fire on the line two tiles downwind."),
				Lv(12, 1.f, "Blow a line of foes back three tiles, and spread fire on the line three tiles downwind.")});
			m["gale"].line = true;
			m["stonepillar"] = Make("stonepillar", "Stone Pillar", Kind::Mag, 4, 1, 0, {
				Lv(6, 0.f, "Raise a rock on an empty tile for six unit turns. It blocks the way and stops slides."),
				Lv(8, 0.f, "Raise a rock on an empty tile for eight unit turns. It blocks the way and stops slides."),
				Lv(10, 0.f, "Raise a rock on an empty tile for ten unit turns. It blocks the way and stops slides.")});
			l1 = Lv(9, 1.05f, "Rubble over a cross. It costs double to cross and breaks ice."); l1.aoe = 1;
			l2 = Lv(12, 1.25f, "Heavier rocks. Rubble costs double to cross and breaks ice."); l2.aoe = 1;
			l3 = Lv(16, 1.35f, "Rubble over a wide area. Breaks ice."); l3.aoe = 2;
			m["rockfall"] = Make("rockfall", "Rockfall", Kind::Mag, 4, 1, 1, {l1, l2, l3});
			m["landswrath"] = Make("landswrath", "Land's Wrath", Kind::Mag, 5, 1, 0, {
				Lv(8, 1.2f, "Turn a foe's ground on them. Fire burns, ice roots, water slows, rubble breaks armor."),
				Lv(11, 1.4f, "A stronger strike from a foe's ground. Fire burns, ice roots, water slows, rubble breaks armor."),
				Lv(14, 1.65f, "The land's full strength. Fire burns, ice roots, water slows, rubble breaks armor.")});
		}
		{
			// Time Mage: haste and slow move turns, gravity moves bodies.
			m["haste"] = Make("haste", "Haste", Kind::Buff, 4, 0, 0, {
				Lv(8, 1.f, "Speed up an ally's clock for 3 of their turns. Clears Slow."),
				Lv(10, 1.f, "Speed up an ally's clock for 4 of their turns. Clears Slow."),
				Lv(16, 1.f, "Speed up a cross of allies for 3 of their turns. Clears Slow.")});
			m["haste"].levels[2].aoe = 1;
			AbilityLevel s1 = Lv(7, 1.f, "A foe's turns come half as often, twice. One turn longer if already slow."); s1.slow = 2;
			AbilityLevel s2 = Lv(10, 1.f, "Slow a cross of foes for 2 turns. One turn longer if already slow."); s2.slow = 2; s2.aoe = 1;
			AbilityLevel s3 = Lv(13, 1.f, "Slow a cross of foes for 3 turns. One turn longer if already slow."); s3.slow = 3; s3.aoe = 1;
			m["slow"] = Make("slow", "Slow", Kind::Buff, 5, 1, 0, {s1, s2, s3});
			AbilityLevel g1 = Lv(8, .5f, "Suck foes within 2 tiles one step in. Ice carries them to the center."); g1.aoe = 2;
			AbilityLevel g2 = Lv(11, .7f, "Suck foes within 2 tiles two steps in. Ice carries them to the center."); g2.aoe = 2;
			AbilityLevel g3 = Lv(15, .8f, "Suck foes within 3 tiles two steps in. Ice carries them to the center."); g3.aoe = 3;
			m["gravwell"] = Make("gravwell", "Gravity Well", Kind::Mag, 5, 1, 2, {g1, g2, g3});
		}
		{
			AbilityLevel sun = Lv(26, 2.25f, "Wide solar blast. Burns for three turns and ignites grass. Hits allies.");
			sun.burn = 3;
			m["sunfall"] = Make("sunfall", "Sunfall", Kind::Mag, 6, 1, 2, {sun});
			m["winterhold"] = Make("winterhold", "Winterhold", Kind::Mag, 5, 1, 2,
				{Lv(24, 1.45f, "Ice a wide area. Root all caught for one turn, allies included.")});
			AbilityLevel thunder = Lv(25, 1.85f, "Strike up to six on one side. No damage loss on bounces.");
			thunder.chain = 5;
			m["thundercrown"] = Make("thundercrown", "Thundercrown", Kind::Mag, 6, 1, 0, {thunder});
		}
		{
			m["firewall"] = Make("firewall", "Fire Wall", Kind::Mag, 5, 1, 0,
				{Lv(12, .75f, "Ignite up to three grass tiles across your line of aim.")});
			m["detonate"] = Make("detonate", "Detonate", Kind::Mag, 5, 1, 0,
				{Lv(8, 1.2f, "Consume Burn to deal its remaining damage now.")});
			m["prison"] = Make("prison", "Glacial Prison", Kind::Mag, 4, 1, 0,
				{Lv(11, .65f, "Freeze movement for one turn. Actions remain available.")});
			m["icewall"] = Make("icewall", "Ice Wall", Kind::Mag, 4, 1, 0,
				{Lv(14, 0.f, "Block up to three empty tiles for six unit turns.")});
			m["beacon"] = Make("beacon", "Storm Beacon", Kind::Mag, 6, 1, 0,
				{Lv(12, 0.f, "Mark a tile. Lightning strikes after two more unit turns.")});
			m["conduction"] = Make("conduction", "Conduction", Kind::Mag, 5, 1, 0,
				{Lv(15, 1.05f, "Target water or wet ground. Shock connected banks, including allies.")});
			m["thermal"] = Make("thermal", "Thermal Shock", Kind::Mag, 5, 1, 0,
				{Lv(13, 2.6f, "Shatter Glacial Prison or ice under a target.")});
			AbilityLevel storm = Lv(22, 1.35f, "Lightning and frost. Slow and ice a cross. Hits allies.");
			storm.slow = 2;
			m["tempest"] = Make("tempest", "Tempest", Kind::Mag, 5, 1, 1, {storm});
		}
		{
			AbilityLevel nova = Lv(12, 1.25f, "Close blast. Burns adjacent units, sparing the caster.");
			nova.burn = 1;
			m["flare"] = Make("flare", "Flare Ring", Kind::Mag, 1, 0, 1, {nova});
			m["flare"].noSelf = true;
			AbilityLevel snow = Lv(15, .75f, "Slows a cross for one turn. Can hit allies.");
			snow.slow = 1;
			m["whiteout"] = Make("whiteout", "Whiteout", Kind::Mag, 4, 1, 1, {snow});
			AbilityLevel arc = Lv(11, .95f, "One bounce. Slows both targets for one turn.");
			arc.chain = 1;
			arc.slow = 1;
			m["staticarc"] = Make("staticarc", "Static Arc", Kind::Mag, 5, 1, 0, {arc});
			AbilityLevel ember = Lv(6, 1.05f, "Single target. Burns for three turns without splash.");
			ember.burn = 3;
			m["cinder"] = Make("cinder", "Cinder Mark", Kind::Mag, 4, 1, 0, {ember});
			AbilityLevel ice = Lv(9, .85f, "Short range. Halves speed for two turns.");
			ice.slow = 2;
			m["rime"] = Make("rime", "Rime Bind", Kind::Mag, 3, 1, 0, {ice});
			m["fulgur"] = Make("fulgur", "Sky Pierce", Kind::Mag, 7, 2, 0,
				{Lv(13, 1.85f, "Long-range lightning strike. No bounces.")});
		}
		{
			AbilityLevel l1 = Lv(8, 1.6f, "Heal a cross. Quench fire under allies."); l1.aoe = 1;
			AbilityLevel l2 = Lv(11, 2.f, "Stronger cross heal. Quench fire under allies."); l2.aoe = 1;
			AbilityLevel l3 = Lv(15, 2.1f, "Wide heal with Regen. Quench fire under allies."); l3.aoe = 2; l3.regen = 2;
			AbilityLevel dawn = Lv(22,2.4f,"Heal allies, cleanse Burn, Slow and Prison, and grant Regen.");
			dawn.regen = 3;
			m["daybreak"] = Make("daybreak","Daybreak",Kind::Heal,5,0,2,{dawn});
			m["judgment"] = Make("judgment","Judgment",Kind::Mag,5,1,2,
				{Lv(24,2.15f,"Pillars of light strike only foes and strip Protect.")});
			AbilityLevel ward = Lv(21,1.f,"Protect allies for four turns and consecrate the ground.");
			ward.protect = 4;
			m["haven"] = Make("haven","Haven",Kind::Buff,4,0,2,{ward});
			m["renewal"] = Make("renewal", "Renewal", Kind::Heal, 4, 0, 1, {l1, l2, l3});
		}
		{
			AbilityLevel l1 = Lv(9, 1.5f, "Strike one target. Consecrate fire underfoot."); l1.aoe = 0;
			AbilityLevel l2 = Lv(12, 1.55f, "Strike a cross. Consecrate fire beneath hits."); l2.aoe = 1;
			AbilityLevel l3 = Lv(16, 1.8f, "Pillar storm. Consecrate fire beneath hits."); l3.aoe = 1; l3.pillars = true;
			m["sunlance"] = Make("sunlance", "Sunlance", Kind::Mag, 4, 1, 0, {l1, l2, l3});
		}
		{
			AbilityLevel l1 = Lv(7, 1.f, "Shield dome: Protect cuts damage taken by 40%."); l1.aoe = 0; l1.protect = 2;
			AbilityLevel l2 = Lv(10, 1.f, "Protect everyone in a cross."); l2.aoe = 1; l2.protect = 2;
			AbilityLevel l3 = Lv(13, 1.f, "Longer-lasting Protect in a cross."); l3.aoe = 1; l3.protect = 3;
			m["sanctuary"] = Make("sanctuary", "Sanctuary", Kind::Buff, 3, 0, 0, {l1, l2, l3});
		}
		{
			AbilityLevel l3 = Lv(10, 1.25f, "Push foes one tile and Slow all struck."); l3.slow = 1;
			Ability a = Make("shockwave", "Shockwave", Kind::Phys, 4, 1, 0,
				{Lv(6, .95f, "Sword blast tears a trench in a straight line. Hits all in its path."), Lv(8, 1.1f, "Stronger blast. Push foes one tile."), l3});
			a.line = true;
			a.hitMin = 95;
			m["shockwave"] = a;
		}
		{
			AbilityLevel first = Lv(4,1.f,"Protect yourself. Intercept one direct hit for an adjacent ally."); first.protect=2;
			AbilityLevel second = Lv(6,1.f,"Protect adjacent allies too. Intercept one direct hit."); second.protect=2; second.aoe=1;
			AbilityLevel third = Lv(8,1.f,"Protect and intercept twice within two tiles."); third.protect=3; third.aoe=2;
			m["guard"] = Make("guard","Shield Oath",Kind::Buff,0,0,0,{first,second,third});
			AbilityLevel blade2 = Lv(7,1.35f,"Draw fire or ice from your tile or an adjacent tile."); blade2.range=2;
			AbilityLevel blade3 = Lv(9,1.55f,"Empowered strike. Draw fire or ice and break Protect."); blade3.range=2;
			m["runeblade"] = Make("runeblade","Rune Edge",Kind::Phys,1,1,0,
				{Lv(5,1.15f,"Infuse a sword strike from fire or ice underfoot."),blade2,blade3});
			m["runeblade"].hitMin=100;
			AbilityLevel quake = Lv(16,1.8f,"Sunder a line of foes. Push one tile and Slow."); quake.slow=2;
			auto earth = Make("earthbreaker","Earthbreaker",Kind::Phys,6,1,0,{quake});
			earth.line=true; earth.hitMin=100;
			m["earthbreaker"]=earth;
			AbilityLevel citadel = Lv(15,1.f,"Protect allies within three tiles. Intercept three direct hits."); citadel.protect=4;
			m["bastion"]=Make("bastion","Eternal Bastion",Kind::Buff,0,0,3,{citadel});
			m["prismatic"]=Make("prismatic","Prismatic Execution",Kind::Phys,3,1,1,
				{Lv(18,2.f,"Infuse a cross of foes. Shatter Protect and spare allies.")});
			m["prismatic"].hitMin=100;
		}
		{
			AbilityLevel l3 = Lv(11, 1.35f, "Longer reach, harder landing."); l3.range = 4;
			Ability a = Make("leap", "Skybreaker", Kind::Phys, 3, 2, 1,
				{Lv(7, 1.05f, "Leap to an empty tile and crater it, hitting all adjacent."), Lv(9, 1.2f, "Harder landing."), l3});
			a.leap = true;
			a.noSelf = true;
			a.hitMin = 90;
			m["leap"] = a;
		}
		m["voidbolt"] = Make("voidbolt", "Void Bolt", Kind::Mag, 5, 1, 0,
			{Lv(8, 1.4f, "Collapsing shadow orb."), Lv(10, 1.55f, "Collapsing shadow orb."), Lv(12, 1.7f, "Collapsing shadow orb.")});
		{
			AbilityLevel l = Lv(9, .7f, "Shadow chains bind and Slow."); l.slow = 2;
			m["hex"] = Make("hex", "Hex Chains", Kind::Mag, 4, 1, 0, {l});
		}
		{
			Ability a = Make("slam", "Ground Slam", Kind::Phys, 0, 0, 1, {Lv(5, 1.1f, "Smashes everyone adjacent.")});
			a.noSelf = true;
			a.hitMin = 90;
			m["slam"] = a;
		}
		{
			AbilityLevel l = Lv(6, .95f, "Thrown flask that leaves its target burning."); l.burn = 2;
			m["bomb"] = Make("bomb", "Firebomb", Kind::Thrown, 4, 2, 0, {l});
		}
		m["bash"] = Make("bash", "Shield Bash", Kind::Phys, 1, 1, 0, {Lv(4, 1.f, "Push one tile and delay the target. Charged targets are stunned.")});
		m["intercept"] = Make("intercept", "Intercept", Kind::Buff, 3, 1, 0, {Lv(3, 1.f, "Cover one ally against the next direct hit.")});
		m["cleave"] = Make("cleave", "Crescent Cleave", Kind::Phys, 1, 1, 1, {Lv(5, 1.1f, "Sweep three tiles across the front.")});
		m["iron"] = Make("iron", "Iron Resolve", Kind::Buff, 0, 0, 0, {Lv(4, 1.f, "Reduce damage and stand firm against pushes.")});
		m["rush"] = Make("rush", "Vanguard Rush", Kind::Phys, 4, 1, 0, {Lv(6, 1.3f, "Charge down a clear lane and push the foe.")});
		m["breakarmor"] = Make("breakarmor", "Armor Break", Kind::Phys, 1, 1, 0, {Lv(5, .9f, "Crack armor for three turns. Judgment exploits it.")});
		m["sentinel"] = Make("sentinel", "Sentinel", Kind::Buff, 0, 0, 0, {Lv(5, 1.f, "Strike the first foe to move within reach.")});
		m["split"] = Make("split", "Earthsplitter", Kind::Phys, 4, 1, 0, {Lv(7, 1.25f, "Fracture a line. Rubble costs extra movement. Shatter ice.")});
		m["lionheart"] = Make("lionheart", "Lionheart", Kind::Phys, 2, 1, 0, {Lv(5, 1.45f, "Spend all Valor for a stronger strike. Needs 1.")});
		m["mend"] = Make("mend", "Mend", Kind::Heal, 4, 0, 0, {Lv(3, 1.05f, "Restore HP to one ally.")});
		m["purify"] = Make("purify", "Purify", Kind::Heal, 4, 0, 0, {Lv(4, .45f, "Clear burn, prison, slow, charge and armor break.")});
		m["protect"] = Make("protect", "Protect", Kind::Buff, 4, 0, 0, {Lv(4, 1.f, "Reduce incoming damage for three turns.")});
		m["shell"] = Make("shell", "Shell", Kind::Buff, 4, 0, 0, {Lv(4, 1.f, "Halve incoming magic for three turns.")});
		m["radiance"] = Make("radiance", "Radiance", Kind::Mag, 0, 0, 2, {Lv(8, 1.1f, "Heal nearby allies and sear enemies.")});
		m["hallow"] = Make("hallow", "Hallowed Ground", Kind::Buff, 4, 0, 1, {Lv(7, 1.f, "Consecrate a cross and grant regeneration.")});
		m["veil"] = Make("veil", "Divine Veil", Kind::Buff, 4, 0, 0, {Lv(6, 1.f, "Absorb the next 14 damage.")});
		m["rebirth"] = Make("rebirth", "Rebirth", Kind::Heal, 4, 1, 0, {Lv(12, 1.f, "Revive a fallen ally on an unoccupied tile at 40% HP.")});
		m["eternal"] = Make("eternal", "Aegis Eternal", Kind::Buff, 0, 0, 3, {Lv(12, 1.f, "Shield the party nearby and cover three hits.")});
		m["heavenfall"] = Make("heavenfall", "Heavenfall", Kind::Phys, 5, 1, 2, {Lv(13, 2.15f, "Leap into a golden shockwave. Spares allies.")});
		m["wrath"] = Make("wrath", "Sovereign's Wrath", Kind::Phys, 3, 1, 1, {Lv(14, 2.55f, "Roar through a cross, sundering armor.")});
		m["seraph"] = Make("seraph", "Seraph's Embrace", Kind::Heal, 0, 0, 24, {Lv(14, 2.4f, "Heal, cleanse and protect all living allies.")});
		m["celestial"] = Make("celestial", "Celestial Sanctuary", Kind::Buff, 0, 0, 3, {Lv(13, 1.f, "Consecrate a dome and bestow Shell and Veil.")});
		m["revelation"] = Make("revelation", "Final Revelation", Kind::Mag, 5, 1, 2, {Lv(16, 2.65f, "Holy pillars strike only enemies and strip protection.")});
		m["trinity"] = Make("trinity", "Trinity Ascension", Kind::Mag, 5, 1, 3, {Lv(10, 3.4f, "Spend all three full party meters. Strike foes and heal allies.")});
		m["heavenfall"].leap = true;
		m["split"].line = true;
		m["rush"].line = true;
		for (auto id : {"bash","rush","cleave","split","breakarmor","wrath","heavenfall","lionheart"}) m[id].hitMin = 100;
		m["anchorfall"]=Make("anchorfall","Anchor Fall",Kind::Phys,2,1,0,{Lv(6,1.25f,"Strike and steal 20 CT. Gain 6 barrier against Broken foes.")});
		m["stormdebt"]=Make("stormdebt","Storm Debt",Kind::Mag,4,1,0,{Lv(7,1.45f,"Drain a Charged foe for 5 MP and inflict Slow for two turns.")});
		m["sunthread"]=Make("sunthread","Sun Thread",Kind::Heal,4,0,0,{Lv(6,1.15f,"Heal and ward 4 HP, or 8 by consuming Burn or ground fire.")});
		// Resonance, first versions: one rank each until they get their own upgrades.
		m["wildshot"]=Make("wildshot","Wildshot",Kind::Phys,6,2,0,{Lv(8,1.1f,"Takes on the last fire, ice or water it flies over, and changes the ground where it lands.")});
		m["wildshot"].hitMin=90;
		m["rewind"]=Make("rewind","Rewind",Kind::Heal,4,1,0,{Lv(12,1.f,"Put an ally back where their last turn began, with the HP they had. Clears and blocks bad statuses.")});
		m["rewind"].noSelf=true;
		ExtendRanks(m);
		return m;
	}();
	return A;
}

// ------------------------------------------------------------------ equipment
const std::map<std::string, Item>& Items()
{
	static const std::map<std::string, Item> M = [] {
		std::map<std::string, Item> m;
		//                                                                                   hp mp pa ma df md sp mv jp
		auto add = [&m](const char* id, const char* name, Slot slot, const char* cls, Stats st, const char* desc) -> Item& {
			Item it;
			it.id = id; it.name = name; it.slot = slot; it.classes = cls; it.add = st; it.desc = desc;
			return m[id] = it;
		};
		// what everyone sets out in
		add("ash_bow", "Ash Longbow", Slot::Weapon, "ranger", {0, 0, 3, 0, 0, 0, 0, 0, 0}, "Rowan carved a hawk into each tip.");
		add("squire_sword", "Squire's Longsword", Slot::Weapon, "knight",                    {0, 0, 3, 0, 0, 0, 0, 0, 0}, "Plain steel, well kept.");
		add("visored_helm", "Visored Helm", Slot::Head, "knight",                            {4, 0, 0, 0, 2, 0, 0, 0, 0}, "The plume was Seren's idea.");
		add("lion_tabard", "Lion Tabard", Slot::Body, "knight",                              {8, 0, 0, 0, 3, 1, 0, 0, 0}, "Plate under the colours of the Hollow.");
		add("squire_belt", "Squire's Belt", Slot::Accessory, "",                             {3, 0, 0, 0, 0, 0, 0, 0, 0}, "Sturdy. Holds everything up.");
		add("oak_staff", "Oak Staff", Slot::Weapon, "mage hexer chrono",                            {0, 4, 0, 3, 0, 0, 0, 0, 0}, "A river stone set in old oak.");
		add("star_hat", "Starfall Hat", Slot::Head, "mage hexer chrono",                            {0, 6, 0, 1, 0, 1, 0, 0, 0}, "Wide enough to keep the ash off.");
		add("star_robe", "Starfall Robe", Slot::Body, "mage hexer chrono",                          {4, 6, 0, 0, 1, 3, 0, 0, 0}, "Stitched with the summer constellations.");
		add("focus_ring", "Focus Ring", Slot::Accessory, "",                                 {0, 4, 0, 0, 0, 0, 0, 0, 0}, "Warm to the touch after a cast.");
		add("sun_mace", "Sun Mace", Slot::Weapon, "cleric",                                  {0, 0, 2, 2, 0, 0, 0, 0, 0}, "Blessed at the chapel, before it sank.");
		add("pilgrim_veil", "Pilgrim's Veil", Slot::Head, "cleric",                          {2, 4, 0, 0, 0, 2, 0, 0, 0}, "White linen and a blue stone.");
		add("sun_vestments", "Sun Vestments", Slot::Body, "cleric",                          {6, 2, 0, 0, 2, 2, 0, 0, 0}, "Heavier than they look.");
		add("prayer_bell", "Prayer Bell", Slot::Accessory, "",                               {0, 4, 0, 0, 0, 1, 0, 0, 0}, "Rings once at dawn on its own.");
		// what the enemy carries
		add("rusty_dagger", "Rusty Dagger", Slot::Weapon, "goblin",                          {0, 0, 3, 0, 0, 0, 0, 0, 0}, "Mostly rust.");
		add("raider_cap", "Raider's Cap", Slot::Head, "goblin ranger",                              {3, 0, 0, 0, 1, 0, 0, 0, 0}, "The feather is stolen too.");
		add("raider_leathers", "Raider's Leathers", Slot::Body, "goblin ranger",                    {5, 0, 0, 0, 1, 0, 0, 0, 0}, "Pockets full of flasks.");
		add("red_scarf", "Red Scarf", Slot::Accessory, "goblin",                             {0, 0, 0, 0, 0, 0, 1, 0, 0}, "Goes faster.");
		add("spiked_club", "Spiked Club", Slot::Weapon, "brute",                             {0, 0, 5, 0, 0, 0, 0, 0, 0}, "A tree, more or less.");
		add("horned_helm", "Horned Helm", Slot::Head, "brute",                               {6, 0, 0, 0, 2, 0, 0, 0, 0}, "The horns are his.");
		add("fur_harness", "Fur Harness", Slot::Body, "brute",                               {10, 0, 0, 0, 3, 0, 0, 0, 0}, "Spiked where it counts.");
		add("war_belt", "War Belt", Slot::Accessory, "brute",                                {4, 0, 1, 0, 0, 0, 0, 0, 0}, "Won, not made.");
		add("void_staff", "Void Staff", Slot::Weapon, "hexer",                               {0, 6, 0, 3, 0, 0, 0, 0, 0}, "The light in it looks back.");
		add("rune_hood", "Rune Hood", Slot::Head, "hexer",                                   {0, 6, 0, 1, 0, 2, 0, 0, 0}, "The letters move when unwatched.");
		add("hex_shroud", "Hex Shroud", Slot::Body, "hexer",                                 {6, 4, 0, 0, 1, 2, 0, 0, 0}, "Cold in any weather.");
		add("rose_brooch", "Rose Brooch", Slot::Accessory, "hexer",                          {0, 4, 0, 1, 0, 0, 0, 0, 0}, "Someone gave it to him once.");
		// found along the way: each chapter's finds answer the next chapter's ground
		add("swift_feather", "Swift Feather", Slot::Accessory, "",                           {0, 0, 0, 0, 0, 0, 2, 0, 0}, "Turns come round sooner.");
		add("cinder_boots", "Cinder Boots", Slot::Accessory, "",                             {0, 0, 0, 0, 1, 0, 0, 0, 0}, "Walk through fire unharmed.").fireproof = true;
		add("frost_greaves", "Frostspike Greaves", Slot::Accessory, "",                      {0, 0, 0, 0, 1, 0, 0, 0, 1}, "Spiked soles. Ice can't move you.").sureFooted = true;
		add("lionheart", "Lionheart", Slot::Weapon, "knight",                                {4, 0, 5, 0, 0, 0, 0, 0, 0}, "It remembers every hand that held it.");
		add("tidecaller", "Tidecaller", Slot::Weapon, "mage chrono",                                {0, 8, 0, 5, 0, 1, 0, 0, 0}, "Thawed out of the Mere, still dripping.");
		add("dawnbringer", "Dawnbringer", Slot::Weapon, "cleric",                            {4, 4, 3, 4, 0, 0, 0, 0, 0}, "Holy ground answers it.");
		add("mirror_mail", "Mirror Mail", Slot::Body, "knight cleric",                       {12, 0, 0, 0, 4, 4, 0, 0, 0}, "Hexes slide off it.");
		return m;
	}();
	return M;
}

const Item* FindItem(const std::string& id)
{
	const auto it = Items().find(id);
	return it == Items().end() ? nullptr : &it->second;
}

PartyGear StartingGear()
{
	PartyGear g;
	g.bag = {"cinder_boots", "swift_feather"};
	return g;
}

namespace
{
const std::map<std::string, std::vector<std::string>>& Outfits()
{
	static const std::map<std::string, std::vector<std::string>> M = {
		{"ranger", {"ash_bow", "raider_cap", "raider_leathers", "squire_belt"}},
		{"knight", {"squire_sword", "visored_helm", "lion_tabard", "squire_belt"}},
		{"mage", {"oak_staff", "star_hat", "star_robe", "focus_ring"}},
		{"cleric", {"sun_mace", "pilgrim_veil", "sun_vestments", "prayer_bell"}},
		{"chrono", {"oak_staff", "star_hat", "star_robe", "focus_ring"}},
		{"goblin", {"rusty_dagger", "raider_cap", "raider_leathers", "red_scarf"}},
		{"brute", {"spiked_club", "horned_helm", "fur_harness", "war_belt"}},
		{"hexer", {"void_staff", "rune_hood", "hex_shroud", "rose_brooch"}},
	};
	return M;
}

void AddStats(Stats& a, const Stats& b, int sign)
{
	a.hp += sign * b.hp; a.mp += sign * b.mp; a.pa += sign * b.pa; a.ma += sign * b.ma; a.def += sign * b.def;
	a.mdef += sign * b.mdef; a.spd += sign * b.spd; a.move += sign * b.move; a.jump += sign * b.jump;
}
} // namespace

bool Battle::CanEquip(const Unit& u, const Item& it)
{
	return it.classes.empty() || (" " + it.classes + " ").find(" " + u.cls + " ") != std::string::npos;
}

void Battle::RefreshStats(Unit& u)
{
	Stats t = u.base;
 AddStats(t,u.job.growth,1);
	if (u.job.passive=="steadfast") t.def+=2;
	if (u.job.passive=="deepwell") { t.mp+=8; t.ma+=1; }
	if (u.job.passive=="dawnstep") { t.move++; t.mdef++; }
	if (u.job.passive=="landstride") t.move++;
	u.fireproof=u.job.passive=="landstride"; u.sureFooted=u.job.passive=="steadfast";
	for (const std::string& id : u.gear)
		if (const Item* it = FindItem(id))
		{
			AddStats(t, it->add, 1);
			u.fireproof |= it->fireproof;
			u.sureFooted |= it->sureFooted;
		}
	u.hpMax = t.hp; u.mpMax = t.mp;
	u.pa = t.pa; u.ma = t.ma; u.def = t.def; u.mdef = t.mdef;
	u.spd = t.spd; u.move = t.move; u.jump = t.jump;
	u.hp = std::min(u.hp, u.hpMax);
	u.mp = std::min(u.mp, u.mpMax);
}

bool Battle::Equip(Unit& u, int slot, const std::string& id, std::string* old)
{
	if (slot < 0 || slot >= SLOTS) return false;
	if (!id.empty())
	{
		const Item* it = FindItem(id);
		if (!it || static_cast<int>(it->slot) != slot || !CanEquip(u, *it)) return false;
	}
	if (old) *old = u.gear[slot];
	u.gear[slot] = id;
	RefreshStats(u);
	return true;
}

void Battle::CollectGear(PartyGear& out) const
{
	for (const Unit& u : units)
		if (u.team == Team::Player) out.worn[u.name] = std::vector<std::string>(u.gear, u.gear + SLOTS);
}

// ------------------------------------------------------------------ setup
namespace
{
struct RosterEntry
{
	const char* name;
	const char* cls;
	Team team;
	int x, z, bonus;
};

// The second class's everyday skills. Its field arts and finishers stay with the main job.
void AddSecond(Unit& u)
{
	const auto second = Classes().find(u.job.second);
	if (second == Classes().end() || second->first == u.cls) return;
	for (const Pairing& pair : Pairings())
		if (pair.built && pair.Open(u.cls,u.job.second)) u.spells.push_back(pair.id);
	for (const auto& id : second->second.spells)
		if (!Ultimate(id) && !Battlefield(id) && !FocusCost(id) && std::find(u.spells.begin(),u.spells.end(),id) == u.spells.end())
			u.spells.push_back(id);
}

Battle BuildBattle(uint32_t seed, const char* const* rows, const std::vector<std::pair<int, int>>& trees, const std::vector<std::pair<int, int>>& crystals,
	const std::vector<RosterEntry>& roster)
{
	Battle b;
	b.rng.seed(seed);
	for (int z = 0; z < D; ++z)
		for (int x = 0; x < W; ++x)
		{
			Tile& t = b.tiles[z][x];
			t.x = x;
			t.z = z;
			const char c = rows[z][x];
			t.water = (c == 'w');
			t.bridge = (c == 'b');
			t.h = (t.water || t.bridge) ? 0 : (c - '0');
			t.blocked = t.water;
			t.grass = !t.water && t.h <= 1;
		}
	for (const auto& tr : trees)
	{
		b.tiles[tr.second][tr.first].blocked = true;
		b.tiles[tr.second][tr.first].tree = true;
	}
	for (const auto& cr : crystals)
	{
		b.tiles[cr.second][cr.first].blocked = true;
		b.tiles[cr.second][cr.first].crystal = true;
	}
	int id = 0;
	for (const RosterEntry& r : roster)
	{
		const ClassDef& c = Classes().at(r.cls);
		Unit u;
		u.id = id++;
		u.name = r.name;
		u.cls = r.cls;
		u.label = c.label;
		u.team = r.team;
		u.x = r.x;
		u.z = r.z;
		// the class table lists a unit in its usual outfit, so its bare stats are the table minus that outfit
		u.base.hp = c.hp + 6 * r.bonus;
		u.base.mp = c.mp;
		u.base.pa = c.pa + (c.pa > 0 ? r.bonus : 0);
		u.base.ma = c.ma + (c.ma > 0 ? r.bonus : 0);
		u.base.def = c.def; u.base.mdef = c.mdef;
		u.base.spd = c.spd; u.base.move = c.move; u.base.jump = c.jump;
		const std::vector<std::string>& outfit = Outfits().at(r.cls);
		for (int s = 0; s < SLOTS; ++s)
		{
			u.gear[s] = outfit[static_cast<size_t>(s)];
			if (const Item* it = FindItem(u.gear[s])) AddStats(u.base, it->add, -1);
		}
		Battle::RefreshStats(u);
		u.hp = u.hpMax;
		u.mp = u.mpMax;
		u.scale = c.scale;
		u.spells = c.spells;
		u.ct = static_cast<float>(c.spd * 3);
		u.fx = 0;
		u.fz = r.team == Team::Player ? 1 : -1;
		if (u.cls == "hexer") u.job.learned["voidbolt"] = 2;
		if (u.name == "Vael") for (const char* skill : {"downpour", "flashfreeze"}) u.spells.push_back(skill);
		// Rowan sets out as a Landshaper too: Rowan works the ground, Seren pays it off. Anyone can take it over before a battle.
		if (r.team == Team::Player && u.name == "Rowan") { u.job.second = "shaper"; AddSecond(u); }
		b.units.push_back(u);
	}
	return b;
}
} // namespace

namespace
{
void ApplyJob(Unit& u)
{
	const auto& c=Classes().at(u.cls);
	u.label=c.label;
	u.base={c.hp,c.mp,c.pa,c.ma,c.def,c.mdef,c.spd,c.move,c.jump};
	for (const auto& slot:Outfits().at(u.cls))
		if (auto it=FindItem(slot)) AddStats(u.base,it->add,-1);
	u.spells=c.spells;
	AddSecond(u);
	if (!u.job.secondary.empty()) u.spells.push_back(u.job.secondary);
	Battle::RefreshStats(u);
	u.hp=u.hpMax; u.mp=u.mpMax; u.ct=u.spd*3.f;
}
}
Battle Battle::Demo(uint32_t seed)
{
	std::vector<std::pair<int, int>> trees;
	for (const auto& tr : TREES) trees.push_back({tr[0], tr[1]});
	return BuildBattle(seed, MAP, trees, {{CRYSTAL[0], CRYSTAL[1]}},
		{
			{"Aldric", "knight", Team::Player, 4, 4, 0}, {"Seren", "mage", Team::Player, 3, 2, 0}, {"Lys", "cleric", Team::Player, 2, 3, 0},
			{"Snik", "goblin", Team::Enemy, 7, 8, 0}, {"Grub", "goblin", Team::Enemy, 9, 7, 0}, {"Morg", "brute", Team::Enemy, 8, 10, 0},
			{"Vael", "hexer", Team::Enemy, 10, 9, 0},
		});
}

Battle Battle::FromStage(const Stage& s, uint32_t seed, const PartyXP* xp, const PartyGear* gear)
{
	std::vector<RosterEntry> roster;
	// The chapters were tuned for a party of four. Each extra member gives every enemy one bonus point, so
	// taking a member out of the roster also takes the boost away.
	int party = 0;
	for (const StageUnit& u : s.units) party += u.team == Team::Player;
	const int boost = std::max(0, party - 4);
	for (const StageUnit& u : s.units) roster.push_back({u.name, u.cls, u.team, u.x, u.z, u.bonus + (u.team == Team::Enemy ? boost : 0)});
	Battle b = BuildBattle(seed, s.map, s.trees, s.crystals, roster);
	// Enemy casters do not use the party's JP shop. Stage bonuses advance Hex Chains.
	for (auto& unit : b.units)
		if (unit.team==Team::Enemy && unit.cls=="hexer")
			unit.job.learned["hex"]=std::string(s.id)=="sunken_chapel" ? 3 : std::string(s.id)=="frozen_mere" ? 2 : 1;
	b.vegetated = std::string(s.id) != "frozen_mere" && std::string(s.id) != "sunken_chapel";
	for (const StagePaint& p : s.paint)
	{
		if (std::string(s.id) == "frozen_mere" && p.field == Field::Ice && InBounds(p.x, p.z))
			b.tiles[p.z][p.x].water = true;
		b.Paint(p.x, p.z, p.field, p.turns, p.power, p.team);
	}
	if (xp)
		for (Unit& u : b.units)
		{
			if (u.team != Team::Player) continue;
			auto it = xp->find(u.name);
			if (it != xp->end())
				{
				u.job = it->second;
				if (!u.job.primary.empty()) u.cls=u.job.primary;
				{
					for (auto& slot:u.gear)
						if (auto item=FindItem(slot); item && !CanEquip(u,*item)) slot.clear();
					ApplyJob(u);
				}
			}
		}
	if (gear)
		for (Unit& u : b.units)
		{
			const auto it = u.team == Team::Player ? gear->worn.find(u.name) : gear->worn.end();
			if (it == gear->worn.end()) continue;
			for (int k = 0; k < SLOTS && k < static_cast<int>(it->second.size()); ++k) Equip(u, k, it->second[static_cast<size_t>(k)]);
			u.hp = u.hpMax;
			u.mp = u.mpMax;
		}
	return b;
}

PartyXP Battle::CollectXP() const
{
	PartyXP out;
	for (const Unit& u : units)
		if (u.team == Team::Player) out[u.name] = u.job;
	return out;
}

// ------------------------------------------------------------------ the three battles of the vertical slice
const std::vector<Stage>& Stages()
{
	static const std::vector<Stage> S = [] {
	std::vector<Stage> V = {
		{
			"ember_ridge", "Ember Ridge", "Chapter 1", "Defeat the raiders. Wet ground conducts lightning. Freeze it to slide or use fire to dry it.",
			{
				"000111000000",
				"001221100000",
				"001222100000",
				"0001110wbwww",
				"0000001000ww",
				"00000112211w",
				"0000112332ww",
				"000011233210",
				"000001122100",
				"010000011100",
				"121000000110",
				"232100001221",
			},
			{{0, 4}, {10, 2}, {3, 8}, {7, 10}, {11, 8}},
			{},
			{
				{"Aldric", "knight", Team::Player, 3, 2}, {"Seren", "mage", Team::Player, 1, 1}, {"Lys", "cleric", Team::Player, 2, 0},
				{"Snik", "goblin", Team::Enemy, 8, 7}, {"Grub", "goblin", Team::Enemy, 10, 8}, {"Morg", "brute", Team::Enemy, 9, 10},
				{"Rowan", "ranger", Team::Player, 4, 1}, {"Orin", "chrono", Team::Player, 2, 1},
			},
			{
				{2,6,Field::Wet,12,0}, {1,6,Field::Wet,12,0}, {3,6,Field::Wet,12,0},
				{2,5,Field::Wet,12,0}, {2,7,Field::Wet,12,0},
				{4, 4, Field::Fire, 14, 4}, {5, 4, Field::Fire, 14, 4}, {6, 4, Field::Fire, 14, 4},
				{3, 5, Field::Fire, 14, 4}, {4, 5, Field::Fire, 14, 4}, {5, 5, Field::Fire, 14, 4},
			},
			{
				{"", "Where spells land, the ground remembers. Fire keeps burning. Frost stays frozen."},
				{"Aldric", "Raiders torched the Hollow last night. Their tracks lead up Ember Ridge."},
				{"Rowan", "Three sets of tracks. Give me a clear shot and I can pin one by the bridge."},
				{"Seren", "I can freeze the stream if they hold the bridge. Watch your footing."},
				{"Lys", "Then we go around it, or we make it burn for us."},
			},
			{
				{"Morg", "Morg... falls back... Vael waits at the Mere..."},
				{"Aldric", "Vael. So someone is giving them orders."},
			},
			{"lionheart", "frost_greaves"},
		},
		{
			"frozen_mere", "Frozen Mere", "Chapter 2", "Defeat Vael's band. Ice slides you until something stops you. Fire melts it.",
			{
				"221100000112",
				"321000000123",
				"210000000012",
				"210000000012",
				"100000000001",
				"100000000001",
				"100000000001",
				"210000000012",
				"210000000012",
				"321000000123",
				"221100001122",
				"222211112222",
			},
			{{0, 0}, {11, 11}, {0, 10}},
			{{4, 3}, {7, 6}, {5, 8}, {8, 2}},
			{
				{"Aldric", "knight", Team::Player, 1, 5}, {"Seren", "mage", Team::Player, 0, 3}, {"Lys", "cleric", Team::Player, 1, 7},
				{"Vael", "hexer", Team::Enemy, 11, 5}, {"Snik", "goblin", Team::Enemy, 10, 3, 1}, {"Grub", "goblin", Team::Enemy, 10, 8, 1},
				{"Rowan", "ranger", Team::Player, 1, 4}, {"Orin", "chrono", Team::Player, 0, 5},
			},
			{}, // the ice sheet is added below
			{
				{"Seren", "The Mere froze solid overnight. That isn't winter."},
				{"Vael", "Come, then. Every step on my ice is a step you don't choose."},
				{"Lys", "The crystals in the ice will stop a slide. Use them."},
			},
			{
				{"Vael", "The chapel will finish what the ice could not."},
				{"Aldric", "The Sunken Chapel. Then we end it there."},
			},
			{"tidecaller", "dawnbringer", "mirror_mail"},
		},
		{
			"sunken_chapel", "Sunken Chapel", "Chapter 3", "Defeat Vael. Lys's Sanctuary can claim the altar's holy ground for your side.",
			{
				"110000000011",
				"100000000001",
				"000000000000",
				"001100001100",
				"001100001100",
				"000000000000",
				"000011110000",
				"000122221000",
				"001223322100",
				"001233332100",
				"001222222100",
				"111111111111",
			},
			{{0, 5}, {11, 5}},
			{{3, 3}, {8, 3}, {2, 9}, {9, 9}},
			{
				{"Aldric", "knight", Team::Player, 5, 1}, {"Seren", "mage", Team::Player, 4, 0}, {"Lys", "cleric", Team::Player, 7, 1},
				{"Vael", "hexer", Team::Enemy, 5, 9, 1}, {"Morg", "brute", Team::Enemy, 6, 8},
				{"Snik", "goblin", Team::Enemy, 3, 7}, {"Grub", "goblin", Team::Enemy, 8, 7},
				{"Rowan", "ranger", Team::Player, 6, 0}, {"Orin", "chrono", Team::Player, 5, 0},
			},
			{
				{5, 8, Field::Holy, LASTING, 4}, {6, 8, Field::Holy, LASTING, 4},
				{4, 9, Field::Holy, LASTING, 4}, {5, 9, Field::Holy, LASTING, 4}, {6, 9, Field::Holy, LASTING, 4}, {7, 9, Field::Holy, LASTING, 4},
			},
			{
				{"Lys", "The altar is consecrated, but for them. Every turn they stand on it, they heal."},
				{"Vael", "Holy ground answers to whoever claims it first."},
				{"Lys", "Then I'll claim it back."},
			},
			{
				{"Vael", "You... painted over it..."},
				{"Seren", "The ground remembers. Now it remembers us."},
				{"Aldric", "Back to the Hollow. They'll want to hear it's over."},
			},
			{},
		},
	};
	// the frozen lake: every low tile between the shores is ice that never thaws (fire can still melt it)
	Stage& Mere = V[1];
	for (int z = 0; z < D; ++z)
		for (int x = 2; x <= 9; ++x)
		{
			const bool bRock = std::find(Mere.crystals.begin(), Mere.crystals.end(), std::make_pair(x, z)) != Mere.crystals.end()
				|| std::find(Mere.trees.begin(), Mere.trees.end(), std::make_pair(x, z)) != Mere.trees.end();
			if (Mere.map[z][x] == '0' && !bRock) Mere.paint.push_back({x, z, Field::Ice, LASTING, 0});
		}
	return V;
	}();
	return S;
}

Unit* Battle::UnitAt(int x, int z)
{
	for (Unit& u : units) if (u.alive && u.x == x && u.z == z) return &u;
	return nullptr;
}
const Unit* Battle::UnitAt(int x, int z) const
{
	for (const Unit& u : units) if (u.alive && u.x == x && u.z == z) return &u;
	return nullptr;
}
int Battle::Manh(int ax, int az, int bx, int bz) { return std::abs(ax - bx) + std::abs(az - bz); }

// ------------------------------------------------------------------ movement
std::vector<Step> Battle::SlideFrom(const Unit& u, int x, int z, int dx, int dz) const
{
	std::vector<Step> out;
	if (u.sureFooted || !InBounds(x, z) || (!dx && !dz)) return out;
	while (tiles[z][x].field == Field::Ice)
	{
		const Tile* q = TileAt(x + dx, z + dz);
		if (!q || q->blocked) break;
		// the slider's own start tile is free to cross
		if (const Unit* o = UnitAt(x + dx, z + dz); o && o->id != u.id) break;
		const int drop = tiles[z][x].h - q->h;
		if (drop < 0 || drop > u.jump) break;
		x += dx;
		z += dz;
		out.push_back({x, z});
	}
	return out;
}

std::map<int, ReachNode> Battle::Seen(const Unit& u) const
{
	static const int DIRS[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
	std::map<int, ReachNode> seen;
	seen[Key(u.x, u.z)] = {u.x, u.z, 0, -1, 0, -1};
	if (u.st.prison || u.st.paralyzed) return seen;
	const int reach = EffMove(u);
	std::vector<int> queue{Key(u.x, u.z)};
	for (size_t qi = 0; qi < queue.size(); ++qi)
	{
		const ReachNode cur = seen[queue[qi]];
		if (cur.d >= reach) continue;
		for (const auto& dir : DIRS)
		{
			const int nx = cur.x + dir[0], nz = cur.z + dir[1];
			const Tile* t = TileAt(nx, nz);
			if (!t || t->blocked) continue;
			if (std::abs(t->h - tiles[cur.z][cur.x].h) > u.jump) continue;
			const Unit* o = UnitAt(nx, nz);
			if (o && o->team != u.team) continue;

			// stepping onto empty ice: slide on in the same direction, free of Move, until the ice ends
			// or the next tile is blocked, occupied, higher, or a drop deeper than the unit's Jump
			int ex = nx, ez = nz, entry = -1;
			int fire = cur.fire + (t->field == Field::Fire && !u.fireproof ? 1 : 0);
			if (t->field == Field::Ice && !o && !u.sureFooted)
			{
				const std::vector<Step> slide = SlideFrom(u, nx, nz, dir[0], dir[1]);
				for (const Step& s : slide)
					if (tiles[s.z][s.x].field == Field::Fire && !u.fireproof) ++fire;
				if (!slide.empty()) { entry = Key(nx, nz); ex = slide.back().x; ez = slide.back().z; }
			}

			const int k = Key(ex, ez);
			const int distance = cur.d + (t->rubble ? 2 : 1);
			if (distance > reach) continue;
			const ReachNode next{ex, ez, distance, Key(cur.x, cur.z), fire, entry};
			auto it = seen.find(k);
			if (it == seen.end() || next.d < it->second.d) { seen[k] = next; queue.push_back(k); }
			// same distance but through less fire: take the safer route (BFS layers keep this consistent)
			else if (it->second.prev >= 0 && it->second.d == next.d && next.fire < it->second.fire) it->second = next;
		}
	}
	return seen;
}

std::vector<Step> Battle::Reachable(const Unit& u) const
{
	std::vector<Step> out;
	for (const auto& kv : Seen(u))
		if (kv.second.d > 0 && !UnitAt(kv.second.x, kv.second.z)) out.push_back({kv.second.x, kv.second.z});
	return out;
}

std::vector<Step> Battle::PathTo(const Unit& u, int x, int z) const
{
	const std::map<int, ReachNode> seen = Seen(u);
	auto it = seen.find(Key(x, z));
	std::vector<Step> path;
	if (it == seen.end() || UnitAt(x, z)) return path;
	int k = it->first;
	while (k >= 0)
	{
		const ReachNode& n = seen.at(k);
		if (n.prev < 0) break;
		std::vector<Step> seg;
		if (n.entry >= 0)
		{
			// a slide: every tile from the first ice tile to where it stopped
			const int ex = n.entry % W, ez = n.entry / W;
			const int dx = Sign(n.x - ex), dz = Sign(n.z - ez);
			for (int sx = ex, sz = ez;; sx += dx, sz += dz)
			{
				seg.push_back({sx, sz});
				if (sx == n.x && sz == n.z) break;
			}
		}
		else seg.push_back({n.x, n.z});
		path.insert(path.begin(), seg.begin(), seg.end());
		k = n.prev;
	}
	return path;
}

MoveResult Battle::MoveUnit(Unit& u, const std::vector<Step>& path)
{
	MoveResult r;
	if (u.st.prison || u.st.paralyzed) return r;
	int firePower = 0;
	for (const Step& s : path)
	{
		if (tiles[s.z][s.x].wall) break;
		for (Unit& watcher : units)
			if (watcher.alive && watcher.team!=u.team && watcher.st.sentinel &&
				Manh(watcher.x,watcher.z,u.x,u.z)>1 && Manh(watcher.x,watcher.z,s.x,s.z)==1)
			{
				--watcher.st.sentinel;
				r.counter+=std::max(1,watcher.pa-u.def/2);
				watcher.focus=std::min(3,watcher.focus+1);
			}
		FaceToward(u, s.x, s.z);
		u.x = s.x;
		u.z = s.z;
		const Tile& t = tiles[s.z][s.x];
		if (t.field == Field::Fire && firePower == 0 && !u.fireproof) firePower = t.fieldPower; // burns once per move
		if (t.field == Field::Ice && !u.sureFooted) r.slid = true;
	}
	if (r.counter && u.alive)
	{
		u.hp=std::max(0,u.hp-r.counter);
		if (!u.hp) { u.alive=false; r.died=true; }
	}
	if (firePower > 0 && u.alive)
	{
		r.fireDamage = u.st.protect > 0 ? std::max(1, RoundI(firePower * .6f)) : firePower;
		u.hp = std::max(0, u.hp - r.fireDamage);
		if (u.hp <= 0) { u.alive = false; r.died = true; }
	}
	return r;
}

// ------------------------------------------------------------------ element forces
bool Battle::PushesByFire(const Resolved& ab)
{
	return ab.id == "bomb" || ElementFX(ab.id) == "fireball";
}

bool Battle::Pushes(const Resolved& ab)
{
	return PushesByFire(ab) || (ab.id == "frost" && ab.twist.push) || ab.id == "bash" || ab.id == "rush" || ab.id == "gale" || ab.id == "earthbreaker" ||
		(ab.id == "shockwave" && ab.lv >= 2);
}

std::vector<Shove> Battle::Push(const Resolved& ab, const Unit& caster, int tx, int tz, const std::vector<int>& struck)
{
	std::vector<Shove> out;
	if (!Pushes(ab)) return out;
	const bool fire = PushesByFire(ab);
	const bool blast = fire && ab.aoe > 0;
	std::vector<int> order;
	for (int id : struck)
	{
		const Unit& u = units[id];
		if (!u.alive || u.id == caster.id || u.st.iron || u.st.prison) continue;
		if (!fire && u.team == caster.team) continue;
		order.push_back(id);
	}
	// The farthest goes first so a row can shift without overlapping.
	const int fromX = blast ? tx : caster.x, fromZ = blast ? tz : caster.z;
	std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
		return Manh(units[a].x, units[a].z, fromX, fromZ) > Manh(units[b].x, units[b].z, fromX, fromZ);
	});
	for (int id : order)
	{
		Unit& u = units[id];
		std::vector<Step> ways; // directions to try, best first
		if (ab.id == "frost") // straight along the lance, even at a target off to the side
		{
			const int vx = tx - caster.x, vz = tz - caster.z;
			ways.push_back(std::abs(vx) >= std::abs(vz) ? Step{Sign(vx), 0} : Step{0, Sign(vz)});
		}
		else if (!fire) ways.push_back({Sign(tx - caster.x), Sign(tz - caster.z)});
		else
		{
			int vx = u.x - fromX, vz = u.z - fromZ;
			if (!vx && !vz) { vx = u.x - caster.x; vz = u.z - caster.z; } // the middle of the blast
			const Step alongX{Sign(vx), 0}, alongZ{0, Sign(vz)};
			if (std::abs(vx) != std::abs(vz)) ways.push_back(std::abs(vx) > std::abs(vz) ? alongX : alongZ);
			else if (std::abs(tx - caster.x) >= std::abs(tz - caster.z)) ways = {alongX, alongZ};
			else ways = {alongZ, alongX};
		}
		Shove shove;
		shove.unit = u.id;
		shove.from = {u.x, u.z};
		for (const Step& way : ways)
		{
			if (!way.x && !way.z) continue;
			for (int step = ab.id == "gale" ? ab.lv : std::max(1, ab.twist.push); step > 0; --step)
			{
				const int x = u.x + way.x, z = u.z + way.z;
				const Tile* dest = TileAt(x, z);
				if (!dest || dest->blocked || UnitAt(x, z) || std::abs(dest->h - tiles[u.z][u.x].h) > 1) break;
				u.x = x; u.z = z;
				shove.path.push_back({x, z});
				const std::vector<Step> slide = SlideFrom(u, x, z, way.x, way.z);
				if (slide.empty()) continue;
				shove.path.insert(shove.path.end(), slide.begin(), slide.end());
				u.x = slide.back().x; u.z = slide.back().z;
				break; // the ice decides where it ends
			}
			if (!shove.path.empty()) break;
		}
		if (!shove.path.empty()) out.push_back(shove);
	}
	return out;
}

bool Battle::Shock(Unit& u)
{
	if (u.st.warded) return false;
	if (WouldParalyze(u)) { u.st.paralyzed = 1; u.st.numb = 0; return true; }
	if (!u.st.paralyzed) u.st.numb = 1;
	return false;
}

// ------------------------------------------------------------------ splat terrain
bool Battle::PaintsField(const Resolved& ab) const
{
	if (ab.id=="protect" || ab.id=="shell" || ab.id=="veil") return false;
	if (Battlefield(ab.id)) return ab.id == "firewall" || ab.id == "tempest";
	const auto element = ElementFX(ab.id);
	return ab.id == "downpour" || ab.id == "flashfreeze" || element == "fireball" || ab.id == "bomb" || element == "frost" || element == "sanctuary";
}

bool Battle::IsShore(int x, int z) const
{
	const Tile* t = TileAt(x, z);
	if (!t || t->h > 1 || t->water || t->bridge) return false;
	for (int d : {-1, 1})
	{
		const Tile* a = TileAt(x + d, z);
		const Tile* b = TileAt(x, z + d);
		if ((a && a->water) || (b && b->water)) return true;
	}
	return false;
}

bool Battle::CanIgnite(int x, int z) const
{
	const Tile* t = TileAt(x, z);
	return vegetated && t && t->grass && !t->tree && !t->crystal && !t->blocked && !t->water && !t->bridge && t->h <= 1 && !IsShore(x, z);
}

void Battle::Rain(int x, int z, int radius, int turns)
{
	if (turns <= 0 || !InBounds(x,z)) return;
	for (int j=0; j<D; ++j)
		for (int i=0; i<W; ++i)
			if (Manh(i,j,x,z)<=radius)
				Paint(i,j,Field::Wet,turns,0,Team::Player);
}

bool Battle::CanPaint(int x, int z, Field f) const
{
	const Tile* t = TileAt(x, z);
	if (!t || t->tree || t->crystal) return false;
	if (f == Field::Wet) return !t->blocked && !t->water && !t->bridge && t->field != Field::Holy && t->field != Field::Ice;
	if (t->water)
		return f == Field::Ice || ((f == Field::Fire || f == Field::None) && t->field == Field::Ice);
	if (t->blocked || (t->field == Field::Holy && f != Field::Holy)) return false;
	return f != Field::Fire || t->field == Field::Wet || t->field == Field::Ice || CanIgnite(x, z);
}

std::vector<Step> Battle::FieldFootprint(const Resolved& ab, const Unit& caster, int tx, int tz) const
{
	if (!InBounds(tx, tz) || !PaintsField(ab)) return {};
	if (ab.id != "frost")
	{
		auto area = AoeTiles(ab, tx, tz);
		if (ab.id == "flare")
			area.erase(std::remove_if(area.begin(), area.end(), [&](const Step& s) {
				return s.x == caster.x && s.z == caster.z;
			}), area.end());
		if (ab.twist.spread)
			for (int z = tz - 2; z <= tz + 2; ++z)
				for (int x = tx - 2; x <= tx + 2; ++x)
					if (InBounds(x, z) && std::max(std::abs(x - tx), std::abs(z - tz)) == 2 && Manh(x, z, tx, tz) <= 3) area.push_back({x, z});
		return area;
	}
	const int vx = tx - caster.x, vz = tz - caster.z;
	const int dx = std::abs(vx) >= std::abs(vz) ? Sign(vx) : 0;
	const int dz = dx ? 0 : Sign(vz);
	std::vector<Step> cells;
	const int hitX = tx, hitZ = tz;
	for (int k = 0; k <= ab.pierce && InBounds(tx, tz); ++k, tx += dx, tz += dz)
	{
		cells.push_back({tx, tz});
		if (!dx && !dz) break;
	}
	// The side tiles come last, so the straight flight stays first in the list.
	if (ab.twist.split)
		for (int side : {-1, 1})
			if (InBounds(hitX + side * dz, hitZ + side * dx)) cells.push_back({hitX + side * dz, hitZ + side * dx});
	return cells;
}

Field Battle::PaintKind(const Resolved& ab) const
{
	if (!PaintsField(ab)) return Field::None;
	if (ab.id == "downpour") return Field::Wet;
	const std::string element = ElementFX(ab.id);
	if (ab.id == "tempest" || ab.id == "flashfreeze" || element == "frost") return Field::Ice;
	return element == "sanctuary" ? Field::Holy : Field::Fire;
}

std::vector<Step> Battle::PaintFootprint(const Resolved& ab, const Unit& caster, int tx, int tz) const
{
	std::vector<Step> cells = FieldFootprint(ab, caster, tx, tz);
	if (PaintKind(ab) != Field::Ice) return cells;
	bool marked[D][W] = {};
	for (const Step& s : cells) marked[s.z][s.x] = true;
	for (size_t i = 0; i < cells.size(); ++i)
	{
		const Step s = cells[i];
		if (FieldAt(s.x, s.z) != Field::Wet) continue;
		for (Step d : {Step{1,0}, Step{-1,0}, Step{0,1}, Step{0,-1}})
		{
			const int x = s.x + d.x, z = s.z + d.z;
			if (FieldAt(x, z) != Field::Wet || marked[z][x]) continue;
			marked[z][x] = true;
			cells.push_back({x, z});
		}
	}
	return cells;
}

Field Battle::ArrowCharge(const Unit& caster, int tx, int tz) const
{
	const int dx = tx - caster.x, dz = tz - caster.z, n = std::max(std::abs(dx),std::abs(dz));
	Field charge = Field::None;
	for (int k = 1; k <= n; ++k)
	{
		const Tile* t = TileAt(caster.x + RoundI(static_cast<float>(dx * k) / n), caster.z + RoundI(static_cast<float>(dz * k) / n));
		if (!t) continue;
		if (t->field == Field::Fire || t->field == Field::Ice || t->field == Field::Wet) charge = t->field;
		else if (t->water) charge = Field::Wet;
	}
	return charge;
}

std::vector<Step> Battle::ArrowBurst(int tx, int tz) const
{
	std::vector<Step> cells;
	for (Step d : {Step{0,0}, Step{1,0}, Step{-1,0}, Step{0,1}, Step{0,-1}})
		if (InBounds(tx + d.x,tz + d.z)) cells.push_back({tx + d.x,tz + d.z});
	return cells;
}

std::vector<Step> Battle::FannedTiles(const Resolved& ab, const Unit& caster, int tx, int tz) const
{
	std::vector<Step> cells;
	if (ab.id != "gale" || (tx != caster.x && tz != caster.z)) return cells;
	const int dx = Sign(tx - caster.x), dz = Sign(tz - caster.z);
	const int n = Manh(caster.x, caster.z, tx, tz);
	for (int k = 1; k <= n; ++k)
	{
		if (FieldAt(caster.x + dx * k, caster.z + dz * k) != Field::Fire) continue;
		// Another fire ends this one's run and carries on with its own.
		for (int step = 1; step <= ab.lv; ++step)
		{
			const int x = caster.x + dx * (k + step), z = caster.z + dz * (k + step);
			if (!CanIgnite(x, z) || FieldAt(x, z) != Field::None) break;
			cells.push_back({x, z});
		}
	}
	return cells;
}

bool Battle::CanCastOnGround(const Resolved& ab, const Unit& caster, int tx, int tz) const
{
	if (ab.id == "rockfall")
	{
		for (const Step& s : AoeTiles(ab, tx, tz)) if (CanHoldField(s.x, s.z)) return true;
		return false;
	}
	if (ab.id == "gale") return !FannedTiles(ab, caster, tx, tz).empty();
	if (!PaintsField(ab)) return false;
	const Field f = PaintKind(ab);
	for (const Step& s : FieldFootprint(ab, caster, tx, tz))
		if (CanPaint(s.x, s.z, f)) return true;
	return false;
}

bool Battle::Paint(int x, int z, Field f, int turns, int power, Team team, FieldChange* out)
{
	if (!CanPaint(x, z, f)) return false;
	Tile& t = tiles[z][x];
	const Field before = t.field;
	if (before == Field::Holy && f != Field::Holy) return false; // consecrated ground can't burn or freeze
	Field after = f;
	if (f==Field::Wet && before==Field::Wet) turns=std::max(turns,t.fieldTurns);
	if (f==Field::Fire && before==Field::Wet) after=Field::None;
	if ((f == Field::Fire && before == Field::Ice) || (f == Field::Ice && before == Field::Fire)) after = Field::None; // melt / put out
	// A unit on a thawing crossing keeps its footing through its next move.
	if (t.water && after == Field::None && UnitAt(x, z))
	{
		if (t.fieldTurns == 1) return false;
		t.fieldTurns = 1;
		if (out) *out = FieldChange{x, z, before, before};
		return true;
	}
	if (before == after && (t.fieldTurns == LASTING || (t.water && before == Field::Ice)))
		turns = std::max(turns, t.fieldTurns);
	if (t.water) t.blocked = after != Field::Ice;
	t.field = after;
	t.fireball = false;
	t.freshCaster = -1;
	t.fieldTurns = after == Field::None ? 0 : turns;
	t.fieldPower = after == Field::None ? 0 : power;
	t.fieldTeam = team;
	if (out) *out = FieldChange{x, z, before, after};
	return true;
}

std::vector<FieldChange> Battle::AgeFields(int endingUnit)
{
	std::vector<FieldChange> gone;
	for (int z = 0; z < D; ++z)
		for (int x = 0; x < W; ++x)
		{
			Tile& t = tiles[z][x];
			if (t.field == Field::None || t.fieldTurns == LASTING) continue;
			const bool fresh = endingUnit >= 0 && t.freshCaster == endingUnit;
			t.freshCaster = -1;
			if (fresh || --t.fieldTurns > 0) continue;
			t.fireball = false;
			if (t.water && UnitAt(x, z)) { t.fieldTurns = 1; continue; }
			if (t.water) t.blocked = true;
			gone.push_back(FieldChange{x, z, t.field, Field::None});
			t.field = Field::None;
			t.fieldTurns = t.fieldPower = 0;
		}
	return gone;
}

// ------------------------------------------------------------------ abilities
int FocusCost(const std::string& id)
{
	if (id=="lionheart") return 1;
	return (id=="eternal" || id=="heavenfall" || id=="wrath" || id=="seraph" || id=="celestial" || id=="revelation" || id=="trinity") ? 3 : 0;
}

bool Battle::ReadyFocus(const Unit& u, const std::string& id) const
{
	if (u.focus < FocusCost(id)) return false;
	if (id!="trinity") return true;
	for (auto role : {"mage","cleric","knight"})
		if (std::none_of(units.begin(),units.end(),[&](const Unit& o) {
			return o.alive && o.team==u.team && o.cls==role && o.focus>=3;
		})) return false;
	return true;
}

bool Ultimate(const std::string& id)
{
	if (FocusCost(id)==3) return true;
	return id == "earthbreaker" || id == "bastion" || id == "prismatic" || id == "daybreak" || id == "judgment" || id == "haven" || id == "sunfall" || id == "winterhold" || id == "thundercrown";
}

bool Mastery(const std::string& id)
{
	return id == "bulwark" || id == "aegis" || id == "onslaught" || id == "grace" || id == "vigil" || id == "refuge" || id == "steam" || id == "sleet" || id == "plasma";
}

bool Battlefield(const std::string& id)
{
	return id == "firewall" || id == "detonate" || id == "prison" || id == "icewall" ||
		id == "beacon" || id == "conduction" || id == "thermal" || id == "tempest";
}

const std::vector<Pairing>& Pairings()
{
	static const std::vector<Pairing> pairs = {
		{"wildshot","ranger","shaper","Wildshot","An arrow that takes on the ground it flies over and changes the ground where it lands.",true},
		{"rewind","cleric","chrono","Rewind","Put an ally back where their last turn began, and shield them from bad statuses.",true},
		{"graymagic","mage","cleric","Gray Magic","Shadow magic that harms and heals at once, with strange, chaotic statuses.",false},
		{"meteor","mage","chrono","Meteor","A falling rock that throws everyone apart.",false}};
	return pairs;
}

bool Resonance(const std::string& id)
{
	return id == "wildshot" || id == "rewind";
}

const std::vector<Passive>& Passives()
{
	static const std::vector<Passive> all = {
		{"steadfast","knight","Steadfast","+2 DEF and sure footing on ice"},
		{"deepwell","mage","Deep Well","+8 MP and +1 magic"},
		{"manaspring","mage","Mana Spring","Restore 3 MP at the end of every turn"},
		{"dawnstep","cleric","Dawn Step","+1 movement and +1 magic defense"},
		{"longsight","ranger","Long Sight","+1 range on every skill that already reaches 3 tiles or more"},
		{"landstride","shaper","Land Stride","+1 movement and burning ground does no harm"},
		{"quickening","chrono","Quickening","Skip your move or your action and your next turn comes sooner"}};
	return all;
}

const Passive* FindPassive(const std::string& id)
{
	for (const Passive& p : Passives()) if (id == p.id) return &p;
	return nullptr;
}

bool WearPassive(Unit& u, const std::string& id)
{
	if (!FindPassive(id) || !u.job.learned.count(id)) return false;
	u.job.passive = u.job.passive == id ? "" : id;
	ApplyJob(u);
	return true;
}

bool Landshaping(const std::string& id)
{
	return id == "downpour" || id == "flashfreeze" || id == "gale" || id == "stonepillar" || id == "rockfall" || id == "landswrath";
}

bool TimeMagic(const std::string& id)
{
	return id == "haste" || id == "slow" || id == "gravwell";
}

std::string SecondKit(const std::string& id)
{
	return Landshaping(id) ? "shaper" : TimeMagic(id) ? "chrono" : "";
}

std::string ElementFX(const std::string& id)
{
	if (id=="anchorfall") return "shockwave";
	if (id=="stormdebt") return "voidbolt";
	if (id=="sunthread") return "renewal";
	if (id=="bash") return "shockwave";
	if (id=="intercept") return "guard";
	if (id=="cleave") return "runeblade";
	if (id=="iron") return "guard";
	if (id=="rush") return "shockwave";
	if (id=="breakarmor") return "runeblade";
	if (id=="sentinel") return "guard";
	if (id=="split") return "shockwave";
	if (id=="lionheart") return "runeblade";
	if (id=="mend") return "renewal";
	if (id=="purify") return "renewal";
	if (id=="protect") return "sanctuary";
	if (id=="shell") return "sanctuary";
	if (id=="radiance") return "sunlance";
	if (id=="hallow") return "sanctuary";
	if (id=="veil") return "sanctuary";
	if (id=="rebirth") return "renewal";
	if (id=="eternal") return "guard";
	if (id=="heavenfall") return "shockwave";
	if (id=="wrath") return "runeblade";
	if (id=="seraph") return "renewal";
	if (id=="celestial") return "sanctuary";
	if (id=="revelation") return "sunlance";
	if (id=="trinity") return "sunlance";
	if (id == "earthbreaker") return "shockwave";
	if (id == "bastion") return "guard";
	if (id == "prismatic") return "runeblade";
	if (id == "daybreak") return "renewal";
	if (id == "judgment") return "sunlance";
	if (id == "haven") return "sanctuary";
	if (id == "sunfall") return "fireball";
	if (id == "winterhold") return "frost";
	if (id == "thundercrown") return "chain";
	if (id == "firewall" || id == "detonate" || id == "thermal") return "fireball";
	if (id == "prison" || id == "icewall") return "frost";
	if (id == "beacon" || id == "conduction" || id == "tempest") return "chain";
	if (id == "cinder" || id == "flare") return "fireball";
	if (id == "rime" || id == "whiteout") return "frost";
	if (id == "fulgur" || id == "staticarc") return "chain";
	return id;
}

const std::vector<TagName>& SkillTagNames()
{
	static const std::vector<TagName> names = {{TagDamage,"Damage"}, {TagHealing,"Healing"}, {TagUtility,"Utility"},
		{TagFire,"Fire"}, {TagFrost,"Frost"}, {TagLightning,"Lightning"}, {TagTime,"Time"}, {TagResonance,"Resonance"}};
	return names;
}
int SkillTags(const std::string& id)
{
	const auto found = Abilities().find(id);
	if (found == Abilities().end()) return 0;
	const Ability& ab = found->second;
	const bool strikes = ab.kind != Kind::Heal && ab.kind != Kind::Buff && ab.levels[0].power > 0.f;
	int tags = strikes ? TagDamage : ab.kind == Kind::Heal ? TagHealing : TagUtility;
	if (id == "radiance" || id == "hallow" || id == "trinity") tags |= TagHealing;
	// These hurt or heal as well, but you mostly cast them to control the field.
	for (const char* control : {"firewall","prison","rime","whiteout","staticarc","pinshot","gale","downpour","flashfreeze","gravwell","hex","purify","wildshot","rewind"})
		if (id == control) tags |= TagUtility;
	const std::string element = ElementFX(id);
	if (element == "fireball" || id == "bomb") tags |= TagFire;
	if (element == "frost" || id == "flashfreeze" || id == "tempest") tags |= TagFrost;
	if (element == "chain") tags |= TagLightning;
	if (TimeMagic(id) || id == "rewind") tags |= TagTime;
	if (Resonance(id)) tags |= TagResonance;
	return tags;
}

int Battle::SpellLv(const Unit& u, const std::string& id) const
{
	auto it = u.job.learned.find(id);
	if (it != u.job.learned.end()) return it->second;
	return !Mastery(id) && !Resonance(id) && ElementFX(id) == id ? 1 : 0;
}

// Both schools must be learned and both casters must still be on the board.
const Tile* Battle::BladeSource(const Unit& u) const
{
	// Prefer the occupied tile, then adjacent cells in fixed board order.
	const Tile* found = nullptr;
	for (int z=u.z-1; z<=u.z+1; ++z)
		for (int x=u.x-1; x<=u.x+1; ++x)
		{
			const Tile* t = TileAt(x,z);
			if (!t || Manh(x,z,u.x,u.z)>1 || t->fieldTeam!=u.team || t->fieldTurns<=0 || t->fieldTurns>=LASTING ||
				(t->field!=Field::Fire && t->field!=Field::Ice) || t->water) continue;
			if (x==u.x && z==u.z) return t;
			if (!found) found = t;
		}
	return found;
}

bool Battle::Concord(const Unit& u, const std::string& school) const
{
	if (u.alive && u.cls=="knight")
	{
		const char* base = school=="fireball" || school=="frost" ? "runeblade" :
			school=="chain" ? "shockwave" : school=="sanctuary" ? "guard" : nullptr;
		if (!base || SpellLv(u,base)<2) return false;
		for (const auto& ally : units)
			if (ally.team==u.team && ally.alive && ally.cls==(school=="sanctuary" ? "cleric" : "mage") &&
				SpellLv(ally,school)>=2) return true;
		return false;
	}
	if (!u.alive || u.cls != "cleric" || SpellLv(u,school) < 2) return false;
	const char* partner = school == "renewal" ? "frost" : school == "sunlance" ? "fireball" :
		school == "sanctuary" ? "chain" : nullptr;
	if (!partner) return false;
	for (const auto& ally : units)
		if (ally.team == u.team && ally.cls == "mage" && ally.alive && SpellLv(ally,partner) >= 2) return true;
	return false;
}

bool Battle::Linked(const Unit& u, const std::string& element) const
{
	return ((element=="shockwave" || element=="guard") && SpellLv(u,"bulwark")) ||
		((element=="guard" || element=="runeblade") && SpellLv(u,"aegis")) ||
		((element=="runeblade" || element=="shockwave") && SpellLv(u,"onslaught")) ||
		((element == "renewal" || element == "sunlance") && SpellLv(u,"grace")) ||
		((element == "sunlance" || element == "sanctuary") && SpellLv(u,"vigil")) ||
		((element == "sanctuary" || element == "renewal") && SpellLv(u,"refuge")) ||
		((element == "fireball" || element == "frost") && SpellLv(u,"steam")) ||
		((element == "frost" || element == "chain") && SpellLv(u,"sleet")) ||
		((element == "chain" || element == "fireball") && SpellLv(u,"plasma"));
}

bool Battle::Prerequisite(const Unit& u, const std::string& id) const
{
	if (id=="bulwark") return SpellLv(u,"shockwave")>=2 && SpellLv(u,"guard")>=2;
	if (id=="aegis") return SpellLv(u,"guard")>=2 && SpellLv(u,"runeblade")>=2;
	if (id=="onslaught") return SpellLv(u,"runeblade")>=2 && SpellLv(u,"shockwave")>=2;
	if (id == "grace") return SpellLv(u,"renewal") >= 2 && SpellLv(u,"sunlance") >= 2;
	if (id == "vigil") return SpellLv(u,"sunlance") >= 2 && SpellLv(u,"sanctuary") >= 2;
	if (id == "refuge") return SpellLv(u,"sanctuary") >= 2 && SpellLv(u,"renewal") >= 2;
	if (id == "steam") return SpellLv(u,"fireball") >= 2 && SpellLv(u,"frost") >= 2;
	if (id == "sleet") return SpellLv(u,"frost") >= 2 && SpellLv(u,"chain") >= 2;
	if (id == "plasma") return SpellLv(u,"chain") >= 2 && SpellLv(u,"fireball") >= 2;
	if (id=="trinity") return SpellLv(u,u.cls=="knight" ? "prismatic" : "judgment")>0;
	if (!Ultimate(id)) return true;
	const auto element = ElementFX(id);
	return SpellLv(u,element) >= 3 || (SpellLv(u,element) >= 2 && Linked(u,element));
}

std::vector<TrainingRow> Training(const Battle& b,const Unit& u,int page)
{
	std::vector<TrainingRow> rows;
	if (u.team!=Team::Player) return rows;
	struct School { const char *key,*name,*links[3]; };
	const School schools[]={
		{"knight","Knight",{"bulwark","aegis","onslaught"}},
		{"mage","Black Mage",{"steam","sleet","plasma"}},
		{"cleric","White Mage",{"grace","vigil","refuge"}},
		{"ranger","Ranger",{nullptr,nullptr,nullptr}},
		{"shaper","Landshaper",{nullptr,nullptr,nullptr}},
		{"chrono","Time Mage",{nullptr,nullptr,nullptr}}};
	if (page==3 || page==4) rows.push_back({"","Unequip","Leave this slot open.","",true});
	for (const auto& school:schools)
	{
		const auto& c=Classes().at(school.key);
		const std::string key=school.key;
		const bool extra=key=="shaper"; // no character art yet, so this is only taken as a second class
		const bool seconds=extra || key=="chrono"; // a Time Mage can be either
		const bool current=u.cls==key || (extra && u.job.second==key);
		if (page==3 && seconds && u.cls!=key) rows.push_back({school.key,std::string(school.name)+"   second class",
			key=="chrono" ? "Adds Haste, Slow and Gravity Well. Select again to take it off." :
			"Adds Downpour, Gale, Stone Pillar, Rockfall and Land's Wrath. Select again to take it off.",u.job.second==key?"Active":"Equip",true});
		if (page==1 && !extra) rows.push_back({school.key,school.name,
			"Standard kit   HP "+std::to_string(c.hp)+"   MP "+std::to_string(c.mp)+"   Attack "+std::to_string(c.pa)+"   Magic "+std::to_string(c.ma),
			current?"Active":"Change",!current});
		for (const Passive& p : Passives())
		{
			if (key!=p.cls) continue;
			const bool known=u.job.learned.count(p.id)>0;
			const int cost=b.LearnCost(u,p.id);
			if ((page==2 && cost) || (page==4 && known))
				rows.push_back({p.id,p.name,p.effect,known?(u.job.passive==p.id?"Active":"Equip"):std::to_string(cost)+" JP   Passive",known || u.job.jp>=cost});
		}
		if (page==2 && current)
		{
			auto ids=c.spells;
			if (school.links[0]) ids.insert(ids.end(),school.links,school.links+3);
			for (const auto& id:ids)
			{
				int cost=b.LearnCost(u,id), rank=b.SpellLv(u,id);
				const bool link=Mastery(id), ready=b.Prerequisite(u,id);
				std::string name=id, detail="Master both linked skills at rank II. Refund 2 MP per linked cast.";
				if (!link)
				{
					const auto& a=Abilities().at(id);
					name=a.name;
					if (a.levels.size()>1) name+="   "+std::to_string(rank+(cost?1:0));
					const auto& level=a.levels.at(cost?rank:rank-1);
					detail=std::to_string(level.mp)+" MP   "+level.desc;
				}
				else
				{
					name[0]=char(name[0]-'a'+'A');
					int pair=id==school.links[0]?0:id==school.links[1]?1:2;
					detail=Abilities().at(c.spells[pair]).name+" II + "+Abilities().at(c.spells[(pair+1)%3]).name+" II. Refund 2 MP per linked cast.";
				}
				if (!ready && !link) detail=id=="trinity"?"Requires Prismatic Execution or Judgment for this job.":"Requires "+Abilities().at(ElementFX(id)).name+" III or II with a link.";
				rows.push_back({id,name,detail,!cost?"Learned":!ready?"Locked":std::to_string(cost)+" JP",cost>0 && ready && u.job.jp>=cost});
			}
		}
		if (page==3 && !current)
			for (const auto& id:c.spells)
			{
				const auto& a=Abilities().at(id);
				if (!u.job.learned.count(id) || Ultimate(id) || Battlefield(id) || FocusCost(id)) continue;
				rows.push_back({id,a.name,std::string(school.name)+"   "+a.levels.at(b.SpellLv(u,id)-1).desc,u.job.secondary==id?"Active":"Equip",true});
			}
	}
	return rows;
}

bool Train(Battle& b,Unit& u,PartyGear& gear,int page,int row)
{
	const auto rows=Training(b,u,page);
	if (row<0 || row>=int(rows.size()) || !rows[row].enabled) return false;
	const auto& id=rows[row].id;
	if (page==1)
	{
		u.cls=u.job.primary=id;
		if (u.job.second==id) u.job.second.clear();
		const auto& list=Classes().at(id).spells;
		if (std::find(list.begin(),list.end(),u.job.secondary)!=list.end()) u.job.secondary.clear();
		for (auto& slot:u.gear)
			if (auto item=FindItem(slot); item && !Battle::CanEquip(u,*item)) { gear.bag.push_back(slot); slot.clear(); }
	}
	else if (page==2)
		return b.Learn(u,id);
	else if (page==3 && Classes().count(id))
	{
		u.job.second=u.job.second==id ? "" : id;
		const auto& list=Classes().at(id).spells;
		if (std::find(list.begin(),list.end(),u.job.secondary)!=list.end()) u.job.secondary.clear();
	}
	else if (page==3) u.job.secondary=id;
	else if (page==4) u.job.passive=id;
	ApplyJob(u);
	return true;
}

int Battle::LearnCost(const Unit& u, const std::string& id) const
{
	if (const Passive* p = FindPassive(id))
		return u.team == Team::Player && (u.cls == p->cls || u.job.second == p->cls) && !u.job.learned.count(id) ? PASSIVE_JP : 0;
	if (Mastery(id))
	{
		const bool knight = id=="bulwark" || id=="aegis" || id=="onslaught";
		const bool white = id == "grace" || id == "vigil" || id == "refuge";
		return u.team == Team::Player && u.cls == (knight ? "knight" : white ? "cleric" : "mage") && !SpellLv(u,id) ? 10 : 0;
	}
	if (u.team != Team::Player || std::find(u.spells.begin(), u.spells.end(), id) == u.spells.end()) return 0;
	const int known = SpellLv(u, id);
	if (known >= static_cast<int>(Abilities().at(id).levels.size())) return 0;
	if (known > 0) return known == 1 ? 30 : 50;
	if (Resonance(id)) return RESONANCE_JP;
	if (FocusCost(id)==3) return 40;
	if (Ultimate(id)) return 30;
	if (Battlefield(id)) return id == "tempest" || id == "thermal" ? 40 : 20;
	return 20;
}

bool Battle::Learn(Unit& u, const std::string& id)
{
	const int cost = LearnCost(u, id);
	if (!cost || u.job.jp < cost || !Prerequisite(u,id)) return false;
	const int next = FindPassive(id) ? 1 : SpellLv(u, id) + 1;
	u.job.jp -= cost;
	u.job.learned[id] = next;
	return true;
}

Resolved Battle::AbFor(const Unit& u, const std::string& id, int rank) const
{
	const Ability& a = Abilities().at(id);
	Resolved r;
	r.originX = u.x;
	r.originZ = u.z;
	r.base = &a;
	r.id = a.id;
	r.name = a.name;
	r.kind = a.kind;
	r.range = a.range;
	r.minRange = a.minRange;
	r.aoe = a.aoe;
	r.vert = a.vert;
	r.hitMin = a.hitMin;
	r.line = a.line;
	r.leap = a.leap;
	r.noSelf = a.noSelf;
	const int nLevels = static_cast<int>(a.levels.size());
	const int top = std::min(SpellLv(u, id), nLevels);
	r.maxLv = top;
	int lv = rank > 0 ? std::min(rank, top) : top;
	if (!lv) { r.lv = 0; return r; }
	while (!rank && lv > 1 && u.mp < a.levels[lv - 1].mp) --lv; // cast at the highest level we can afford
	r.lv = lv;
	const AbilityLevel& L = a.levels[lv - 1];
	r.mp = L.mp;
	r.power = L.power;
	if (id=="lionheart") r.power += .45f*u.focus;
	if (L.aoe >= 0) r.aoe = L.aoe;
	if (L.range >= 0) r.range = L.range;
	r.burn = L.burn; r.slow = L.slow; r.protect = L.protect; r.regen = L.regen;
	r.pierce = L.pierce; r.chain = L.chain; r.pillars = L.pillars;
	r.desc = L.desc;
	// Keep the shared melee attack unchanged for every other job.
	if (id == "attack" && u.cls == "ranger")
	{
		r.name = "Bow Shot";
		r.range = 5;
		r.vert = 4;
		r.desc = "Shoot one target up to five tiles away.";
	}
	if (id=="runeblade" || id=="prismatic")
	{
		const Tile* t = BladeSource(u);
		if (t && (id=="prismatic" || lv>=2 || (t->x==u.x && t->z==u.z)))
		{
			const bool fire = t->field==Field::Fire;
			const bool linked = Concord(u,fire ? "fireball" : "frost");
			r.power += linked ? .65f : .35f;
			if (fire) r.burn = linked ? 3 : 2;
			else r.slow = linked ? 3 : 2;
			r.desc += fire ? "  Fire infused." : "  Ice infused.";
		}
	}
	ApplyTree(u, r);
	if (u.job.passive == "longsight" && r.range >= 3 && !r.leap) ++r.range;
	return r;
}

std::vector<Step> Battle::RangeTiles(const Resolved& ab, int fromX, int fromZ) const
{
	std::vector<Step> out;
	const int fh = tiles[fromZ][fromX].h;
	for (int z = 0; z < D; ++z)
	{
		for (int x = 0; x < W; ++x)
		{
			const int d = Manh(x, z, fromX, fromZ);
			if (d < ab.minRange || d > ab.range) continue;
			const Tile& t = tiles[z][x];
			if (ab.vert >= 0 && std::abs(t.h - fh) > ab.vert) continue;
			if (ab.line && x != fromX && z != fromZ) continue;
			if (ab.leap && (t.blocked || UnitAt(x, z))) continue;
			out.push_back({x, z});
		}
	}
	return out;
}

std::vector<Step> Battle::AoeTiles(const Resolved& ab, int tx, int tz) const
{
	std::vector<Step> out;
	if (!InBounds(tx, tz)) return out;
	if (ab.id=="windpiercer")
	{
		const int dx=Sign(tx-ab.originX), dz=Sign(tz-ab.originZ);
		if (dx && dz) return out;
		for (int k=1; k<=Manh(tx,tz,ab.originX,ab.originZ) && k<=ab.range; ++k)
			out.push_back({ab.originX+k*dx,ab.originZ+k*dz});
		return out;
	}
	if (ab.id=="cleave")
	{
		const int dx=tx-ab.originX, dz=tz-ab.originZ;
		for (int n=-1;n<=1;++n)
			if (InBounds(tx+n*dz,tz-n*dx)) out.push_back({tx+n*dz,tz-n*dx});
		return out;
	}
	if (ab.id == "firewall" || ab.id == "icewall")
	{
		const bool vertical = std::abs(tx - ab.originX) >= std::abs(tz - ab.originZ);
		for (int k = -1; k <= 1; ++k)
		{
			const int x = tx + (vertical ? 0 : k), z = tz + (vertical ? k : 0);
			if (!CanHoldField(x,z)) continue;
			const Tile& t = tiles[z][x];
			if (ab.id == "icewall" ? (UnitAt(x,z) || t.beacon || t.field != Field::None)
				: (!CanIgnite(x,z) || t.field == Field::Holy)) continue;
			out.push_back({x,z});
		}
		return out;
	}
	if (ab.id == "conduction")
	{
		auto conducts = [](const Tile& t) { return t.water || t.field == Field::Wet; };
		if (!InBounds(tx,tz) || !conducts(tiles[tz][tx])) return out;
		// Wet ground extends the connected area. Dry banks take a hit but stop propagation.
		bool marked[D][W] = {};
		marked[tz][tx] = true;
		out.push_back({tx,tz});
		for (size_t i = 0; i < out.size(); ++i)
		{
			const Step s = out[i];
			if (!conducts(tiles[s.z][s.x])) continue;
			for (Step d : {Step{1,0}, Step{-1,0}, Step{0,1}, Step{0,-1}})
			{
				const int x = s.x + d.x, z = s.z + d.z;
				if (!InBounds(x,z) || marked[z][x]) continue;
				marked[z][x] = true;
				if (tiles[z][x].water || !tiles[z][x].blocked) out.push_back({x,z});
			}
		}
		return out;
	}
	if (ab.id == "fireball")
	{
		for (int z = tz - 1; z <= tz + 1; ++z)
			for (int x = tx - 1; x <= tx + 1; ++x)
				if (InBounds(x, z)) out.push_back({x, z});
		return out;
	}
	if (ab.aoe <= 0) { out.push_back({tx, tz}); return out; }
	for (int z = 0; z < D; ++z)
		for (int x = 0; x < W; ++x)
			if (Manh(x, z, tx, tz) <= ab.aoe) out.push_back({x, z});
	return out;
}

bool Battle::ReactsToFire(const Resolved& ab, const Unit& caster, const Unit& target) const
{
	if (FieldAt(target.x,target.z) != Field::Fire) return false;
	return ab.id == "sunlance" || (caster.team == target.team && (ab.id == "renewal" || ab.id == "sunthread"));
}

int Battle::ChainReach(int x, int z) const
{
	const Tile* t = TileAt(x,z);
	return t && (t->bridge || t->field == Field::Ice) ? 5 : 3;
}

std::vector<int> Battle::Affected(const Resolved& ab, const Unit& caster, int tx, int tz) const
{
	std::vector<int> list;
	if (ab.id == "icewall" || ab.id == "beacon" || ab.id == "stonepillar") return list;
	const Unit* primary = UnitAt(tx, tz);
	if (ab.id=="rebirth")
	{
		if (!primary && InBounds(tx,tz) && !tiles[tz][tx].blocked)
			for (const Unit& fallen : units)
				if (!fallen.alive && fallen.team==caster.team && fallen.x==tx && fallen.z==tz) return {fallen.id};
		return {};
	}
	if (ab.id=="rush")
	{
		if (!primary || primary->team==caster.team || caster.st.prison || (tx!=caster.x && tz!=caster.z)) return {};
		const int dx=Sign(tx-caster.x), dz=Sign(tz-caster.z);
		for(int x=caster.x+dx,z=caster.z+dz;x!=tx || z!=tz;x+=dx,z+=dz)
			if (tiles[z][x].blocked || UnitAt(x,z) || std::abs(tiles[z][x].h-tiles[z-dz][x-dx].h)>caster.jump) return {};
		return {primary->id};
	}
	if (ab.id == "detonate" && (!primary || !primary->st.burn)) return list;
	if (ab.id == "thermal" && (!primary || (!primary->st.prison && tiles[tz][tx].field != Field::Ice))) return list;
	auto has = [&list](int id) { return std::find(list.begin(), list.end(), id) != list.end(); };
	if (ab.chain > 0)
	{
		if (!primary) return list;
		list.push_back(primary->id);
		for (int i = 0; i < ab.chain; ++i)
		{
			const Unit& last = units[list.back()];
			const int reach = ab.id == "chain" ? ChainReach(last.x, last.z) + ab.twist.reach : 3;
			const Unit* best = nullptr;
			int bestD = 1 << 20;
			for (const Unit& o : units)
			{
				if (!o.alive || o.team != primary->team || has(o.id)) continue;
				const int d = Manh(o.x, o.z, last.x, last.z);
				if (d <= reach && d < bestD) { bestD = d; best = &o; }
			}
			if (!best) break;
			list.push_back(best->id);
		}
	}
	else if (ab.line && ab.id!="windpiercer")
	{
		const int dx = Sign(tx - caster.x), dz = Sign(tz - caster.z);
		const int n = Manh(caster.x, caster.z, tx, tz);
		for (int k = 1; k <= n; ++k)
			if (const Unit* o = UnitAt(caster.x + dx * k, caster.z + dz * k)) list.push_back(o->id);
	}
	else if (ab.id == "frost")
	{
		if (!primary && !CanCastOnGround(ab,caster,tx,tz)) return list;
		for (const Step& cell : FieldFootprint(ab,caster,tx,tz))
			if (const Unit* o = UnitAt(cell.x,cell.z)) list.push_back(o->id);
	}
	else if (ab.pierce > 0)
	{
		if (primary) list.push_back(primary->id);
		else if (!CanCastOnGround(ab, caster, tx, tz)) return list;
		const int vx = tx - caster.x, vz = tz - caster.z;
		const int dx = std::abs(vx) >= std::abs(vz) ? Sign(vx) : 0;
		const int dz = dx ? 0 : Sign(vz);
		for (int k = 1; k <= ab.pierce; ++k)
		{
			const Unit* o = UnitAt(tx + dx * k, tz + dz * k);
			if (o && o->id != caster.id) list.push_back(o->id);
		}
	}
	else
	{
		for (const Step& s : AoeTiles(ab, tx, tz))
			if (const Unit* o = UnitAt(s.x, s.z)) list.push_back(o->id);
		// The second spark falls on whoever is closest to the middle, so they lead the list.
		if (ab.twist.center > 0.f)
			std::stable_sort(list.begin(), list.end(), [&](int a, int b) {
				return Manh(units[a].x, units[a].z, tx, tz) < Manh(units[b].x, units[b].z, tx, tz); });
	}
	if (ab.id=="guard" || ab.id=="bastion" || ab.id=="runeblade" || ab.id=="prismatic" || ab.id=="earthbreaker")
	{
		const bool defend = ab.kind==Kind::Buff;
		list.erase(std::remove_if(list.begin(),list.end(),[&](int i) {
			return (units[i].team==caster.team)!=defend;
		}),list.end());
	}
	if (ab.id == "daybreak" || ab.id == "haven" || ab.id == "judgment")
		list.erase(std::remove_if(list.begin(),list.end(),[&](int i) {
			return (units[i].team == caster.team) == (ab.id == "judgment");
		}),list.end());
	if ((ab.id=="sunthread" || ab.id=="anchorfall" || ab.id=="stormdebt" || caster.cls=="knight" || caster.cls=="cleric") && ElementFX(ab.id)!=ab.id &&
		ab.id!="radiance" && ab.id!="trinity" && !Ultimate(ab.id))
	{
		const bool aid=ab.kind==Kind::Heal || ab.kind==Kind::Buff;
		list.erase(std::remove_if(list.begin(),list.end(),[&](int i){return (units[i].team==caster.team)!=aid;}),list.end());
	}
	if (FocusCost(ab.id)==3 && ab.id!="trinity")
		list.erase(std::remove_if(list.begin(),list.end(),[&](int i){
			return (units[i].team==caster.team)!=(ab.kind==Kind::Heal || ab.kind==Kind::Buff);
		}),list.end());
	if (Landshaping(ab.id) || Archery(ab.id) || ab.id=="wildshot")
		list.erase(std::remove_if(list.begin(),list.end(),[&](int i){return units[i].team==caster.team;}),list.end());
	if (ab.id=="rewind")
		list.erase(std::remove_if(list.begin(),list.end(),[&](int i){return units[i].team!=caster.team;}),list.end());
	if (TimeMagic(ab.id))
		list.erase(std::remove_if(list.begin(),list.end(),[&](int i){return (units[i].team==caster.team)!=(ab.id=="haste");}),list.end());
	// Redirect only direct attacks. Area effects and chains keep their original footprint.
	if (list.size()==1 && primary && primary->team!=caster.team && ab.kind!=Kind::Buff && ab.kind!=Kind::Heal &&
		!ab.aoe && !ab.chain && !ab.line && !ab.pierce && !ab.leap && !Battlefield(ab.id))
		for (const Unit& guard : units)
			if (guard.alive && guard.st.cover>0 && (guard.st.wardTarget<0 || guard.st.wardTarget==primary->id) && guard.team==primary->team && guard.id!=primary->id &&
				Manh(guard.x,guard.z,primary->x,primary->z)<=guard.st.coverRange)
			{
				list[0]=guard.id;
				break;
			}
	if ((ab.id=="fireball" || ab.id=="frost") && FieldAt(tx,tz)==Field::Holy && tiles[tz][tx].fieldTeam==caster.team)
		list.erase(std::remove_if(list.begin(),list.end(),[&](int i){return units[i].team==caster.team;}),list.end());
	if (ab.noSelf) list.erase(std::remove(list.begin(), list.end(), caster.id), list.end());
	return list;
}

bool Battle::ValidTarget(const Resolved& ab, const Unit& caster, int tx, int tz) const
{
	if (!ab.lv || !InBounds(tx,tz) || !ReadyFocus(caster,ab.id)) return false;
	if (Archery(ab.id) || Resonance(ab.id) || (ElementFX(ab.id)!=ab.id && (ab.id=="sunthread" || ab.id=="anchorfall" || ab.id=="stormdebt" || caster.cls=="knight" || caster.cls=="cleric")))
	{
		const int distance=Manh(tx,tz,caster.x,caster.z);
		if (distance<ab.minRange || distance>ab.range || (ab.line && tx!=caster.x && tz!=caster.z)) return false;
	}
	if ((ab.id=="guard" || ab.id=="bastion") && (tx!=caster.x || tz!=caster.z)) return false;
	if (ab.id == "wildshot")
	{
		// It can be shot at a foe or into the ground, never at an ally.
		if (const Unit* there = UnitAt(tx,tz)) return there->team != caster.team;
		return CanHoldField(tx,tz) || (tiles[tz][tx].water && ArrowCharge(caster,tx,tz) == Field::Ice);
	}
	if (ab.id == "beacon") return CanHoldField(tx,tz) && !tiles[tz][tx].beacon;
	if (ab.id == "stonepillar")
		return CanHoldField(tx,tz) && !UnitAt(tx,tz) && !tiles[tz][tx].beacon && FieldAt(tx,tz) != Field::Holy;
	if (ab.id == "icewall" || ab.id == "firewall")
	{
		for (const Step& s : AoeTiles(ab,tx,tz)) if (s.x == tx && s.z == tz) return true;
		return false;
	}
	if (ab.leap && caster.st.prison) return false;
	if (ab.leap)
	{
		const Tile* t = TileAt(tx, tz);
		return t && !t->blocked && !UnitAt(tx, tz);
	}
	if ((ab.id=="fireball" || ab.id=="frost") && FieldAt(tx,tz)==Field::Holy && tiles[tz][tx].fieldTeam==caster.team) return true;
	if (CanCastOnGround(ab, caster, tx, tz)) return true; // paint bare ground
	return !Affected(ab, caster, tx, tz).empty();
}

std::string Battle::RelDir(int fromX, int fromZ, const Unit& t) const
{
	const int vx = fromX - t.x, vz = fromZ - t.z;
	const int along = vx * t.fx + vz * t.fz;
	const int perp = std::abs(vx * t.fz - vz * t.fx);
	if (along > perp) return "front";
	if (-along > perp) return "back";
	return "side";
}

Calc Battle::CalcHit(const Resolved& ab, const Unit& a, const Unit& t, int fromX, int fromZ, int idx) const
{
	Calc r;
	if (ab.kind == Kind::Buff) { r.buff = true; return r; }
	if (ab.id=="rewind") { r.heal=true; r.amount=std::max(0,t.lastTurn.hp-t.hp); return r; }
	if (ab.id=="rebirth") { r.heal=true; r.amount=std::max(1,t.hpMax*(ab.lv+1)/5); return r; }
	if (ab.kind == Kind::Heal || ((ab.id=="radiance" || ab.id=="trinity") && t.team==a.team)) { r.heal = true; r.amount = RoundI(a.ma * ab.power); return r; }
	if (ab.kind == Kind::Mag)
	{
		float amt = a.ma * ab.power - t.mdef * .5f;
		if ((ab.id == "sunlance" || ab.id == "judgment") && t.team != a.team && t.st.burn && Concord(a,"sunlance"))
			amt *= 1.3f;
		if (ab.id == "landswrath")
			if (const Tile* ground = TileAt(t.x,t.z); ground && (ground->rubble || ground->field == Field::Fire || ground->field == Field::Ice || ground->field == Field::Wet))
				amt += a.ma * .3f;
		if (ab.id == "detonate") amt += t.st.burn * t.st.burnDmg;
		if (ab.chain > 0 && ab.id != "thundercrown") amt *= std::pow(ab.twist.fade, static_cast<float>(idx));
		if (idx == 0) amt *= 1.f + ab.twist.center;
		if (t.st.slow || t.st.prison) amt *= 1.f + ab.twist.shatter;
		r.amount = std::max(1, RoundI(amt));
	}
	else if (ab.kind == Kind::Thrown)
	{
		r.amount = std::max(1, RoundI(a.pa * ab.power - t.def * .4f));
		r.hit = 90;
	}
	else
	{
		const int hd = tiles[fromZ][fromX].h - tiles[t.z][t.x].h;
		r.dir = RelDir(fromX, fromZ, t);
		const float dirMult = r.dir == "back" ? 1.35f : r.dir == "side" ? 1.15f : 1.f;
		const int baseHit = r.dir == "back" ? 100 : r.dir == "side" ? 90 : 80;
		const float amt = (a.pa * 1.25f - t.def * .6f) * ab.power * (1.f + std::max(-2, std::min(3, hd)) * .08f) * dirMult;
		r.amount = std::max(1, RoundI(amt));
		r.hit = std::max(ab.hitMin, baseHit);
	}
	if (ab.kind==Kind::Mag && t.st.shell) r.amount=std::max(1,r.amount/2);
	if (t.st.iron) r.amount=std::max(1,r.amount*2/3);
	if (t.st.broken && ab.kind==Kind::Phys) r.amount+=std::max(1,t.def/2);
	if (t.st.broken && ab.id=="judgment") r.amount+=r.amount/2;
	if ((ab.id=="split" || ab.id=="earthbreaker") && FieldAt(t.x,t.z)==Field::Ice) r.amount+=8;
	if (t.st.protect > 0) r.amount = std::max(1, RoundI(r.amount * .6f));
	return r;
}

bool Battle::ShouldCutIn(const Resolved& ab, const Unit& caster, int tx, int tz) const
{
	if (Ultimate(ab.id)) return true;
	// Preview the same rolls without consuming the live generator or applying the action.
	Battle preview = *this;
	Unit& actor = preview.units[caster.id];
	preview.FaceToward(actor, tx, tz);
	const auto hits = preview.Resolve(ab, actor, tx, tz);
	return hits.size() == 1 && hits.front().critical;
}

bool Battle::ApplySlow(Unit& u, int turns, bool stack)
{
	if (u.st.warded) return false;
	if (u.st.haste > 0) { u.st.haste = 0; return true; }
	const int was = u.st.slow;
	u.st.slow = std::max(was, stack && was > 0 ? std::max(turns, std::min(4, was + 1)) : turns);
	return u.st.slow != was;
}

bool Battle::ApplyHaste(Unit& u, int turns)
{
	if (u.st.slow > 0) { u.st.slow = 0; return true; }
	const int was = u.st.haste;
	u.st.haste = std::max(was, turns);
	return u.st.haste != was;
}

std::vector<Shove> Battle::PullToward(int cx, int cz, int radius, int steps, Team spare, bool centerCatches)
{
	std::vector<Shove> out;
	std::vector<int> order;
	for (const Unit& u : units)
		if (u.alive && u.team != spare && !u.st.iron && !u.st.prison && Manh(u.x,u.z,cx,cz) <= radius) order.push_back(u.id);
	std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
		return Manh(units[a].x,units[a].z,cx,cz) < Manh(units[b].x,units[b].z,cx,cz);
	});
	for (int id : order)
	{
		Unit& u = units[id];
		Shove shove;
		shove.unit = id;
		shove.from = {u.x, u.z};
		for (int left = steps; left > 0;)
		{
			const int vx = cx - u.x, vz = cz - u.z;
			Step ways[2] = {{Sign(vx), 0}, {0, Sign(vz)}};
			if (std::abs(vz) > std::abs(vx)) std::swap(ways[0], ways[1]);
			Step go{0, 0};
			for (const Step& way : ways)
			{
				if (!way.x && !way.z) continue;
				const Tile* dest = TileAt(u.x + way.x, u.z + way.z);
				if (!dest || dest->blocked || UnitAt(dest->x, dest->z) || dest->h - tiles[u.z][u.x].h > 1) continue;
				go = way;
				break;
			}
			if (!go.x && !go.z) break; // at the center, or held by what stands in the way
			u.x += go.x;
			u.z += go.z;
			shove.path.push_back({u.x, u.z});
			if (tiles[u.z][u.x].field != Field::Ice || u.sureFooted) { --left; continue; }
			if (centerCatches) continue; // the well keeps pulling until the center or an obstacle
			const auto slide = SlideFrom(u, u.x, u.z, go.x, go.z);
			shove.path.insert(shove.path.end(), slide.begin(), slide.end());
			if (!slide.empty()) { u.x = slide.back().x; u.z = slide.back().z; }
			break;
		}
		if (!shove.path.empty()) out.push_back(shove);
	}
	return out;
}

std::vector<Hit> Battle::Resolve(const Resolved& ab, const Unit& caster, int tx, int tz)
{
	std::vector<Hit> hits;
	const std::vector<int> aff = Affected(ab, caster, tx, tz);
	for (size_t i = 0; i < aff.size(); ++i)
	{
		const Calc c = CalcHit(ab, caster, units[aff[i]], caster.x, caster.z, static_cast<int>(i));
		Hit h;
		h.unit = aff[i];
		h.heal = c.heal;
		h.buff = c.buff;
		h.dir = c.dir;
		h.miss = Rand(0.f, 100.f) >= static_cast<float>(c.hit);
		const float roll = c.buff ? 1.f : Rand(.92f, 1.08f);
		h.amount = c.buff ? 0 : std::max(1, RoundI(c.amount * roll));
		// Label the top 5% of existing damage rolls. No bonus damage or extra RNG.
		h.critical = aff.size() == 1 && !h.miss && !c.buff && !c.heal &&
			units[h.unit].team != caster.team && roll >= 1.072f;
		if (ab.id=="rebirth" || ab.id=="rewind") h.amount=c.amount;
		hits.push_back(h);
	}
	return hits;
}

ActionResult Battle::Perform(Unit& caster, const Resolved& ab, int tx, int tz)
{
	ActionResult res;
	if (!ab.lv || ab.lv > SpellLv(caster, ab.id) || ab.mp > caster.mp) return res;
	if (!caster.alive || caster.st.paralyzed || !ReadyFocus(caster,ab.id)) return res;
	if ((Archery(ab.id) || ElementFX(ab.id)!=ab.id || Battlefield(ab.id) || Ultimate(ab.id) || TimeMagic(ab.id) || Resonance(ab.id) || ab.id=="guard" || ab.id=="stonepillar" || ab.leap) && !ValidTarget(ab,caster,tx,tz)) return res;
	FaceToward(caster, tx, tz);
	res.hits = Resolve(ab, caster, tx, tz);
	const bool paints = CanCastOnGround(ab, caster, tx, tz);
	const bool arrow = ab.id == "wildshot";
	const Field charge = arrow ? ArrowCharge(caster,tx,tz) : Field::None; // read before anything changes the ground
	if (ab.id == "icewall")
	{
		for (const Step& s : AoeTiles(ab,tx,tz))
		{
			Tile& t = tiles[s.z][s.x];
			t.blocked = true;
			t.wall = 7 + 2*(ab.lv-1); // includes caster's remaining turn
		}
	}
	else if (ab.id == "stonepillar")
	{
		// The rock smothers whatever lay on the tile.
		FieldChange change;
		if (FieldAt(tx,tz) != Field::None && Paint(tx,tz,Field::None,0,0,caster.team,&change)) res.fields.push_back(change);
		Tile& t = tiles[tz][tx];
		t.blocked = t.stone = true;
		t.wall = 7 + 2*(ab.lv-1); // includes caster's remaining turn
	}
	else if (ab.id == "beacon")
	{
		Tile& t = tiles[tz][tx];
		t.beacon = 3;
		t.beaconRank = ab.lv;
		t.boltPower = caster.ma * (3+ab.lv) / 2;
	}
	else if (res.hits.empty() && !ab.leap && !paints && !arrow &&
		!((ab.id=="fireball" || ab.id=="frost") && FieldAt(tx,tz)==Field::Holy && tiles[tz][tx].fieldTeam==caster.team)) return res;
	caster.mp -= ab.mp;
	const auto& id=ab.id;
	bool earned=false;
	if (id=="trinity")
	{
		for (Unit& ally : units) if (ally.team==caster.team) ally.focus=0;
		res.combo="trinity";
	}
	else if (FocusCost(id)) caster.focus=0;
	if (id=="rush") { caster.x=tx-Sign(tx-caster.x); caster.z=tz-Sign(tz-caster.z); }
	if (id=="intercept" || id=="eternal")
	{
		caster.st.cover=(id=="eternal"?3:1)+ab.lv-1;
		caster.st.coverRange=3;
		caster.st.wardTarget=id=="intercept"?res.hits.front().unit:-1;
	}
	const bool holy=FieldAt(tx,tz)==Field::Holy && tiles[tz][tx].fieldTeam==caster.team;
	if (ab.leap && holy)
	{
		res.combo="impact";
		for (Unit& ally : units)
			if (ally.alive && ally.team==caster.team && Manh(tx,tz,ally.x,ally.z)<=2)
				ally.hp=std::min(ally.hpMax,ally.hp+10);
	}
	if ((id=="fireball" || id=="frost") && holy)
	{
		res.combo=id=="fireball"?"sacred":"cathedral";
		for (Unit& ally : units)
			if (ally.alive && ally.team==caster.team && (id=="fireball"
				? std::max(std::abs(tx-ally.x),std::abs(tz-ally.z))<=1
				: Manh(tx,tz,ally.x,ally.z)<=1))
			{
				if (id=="fireball") { ally.st.burn=ally.st.burnDmg=0; ally.st.Unbind(); }
				else ally.st.barrier=std::max(ally.st.barrier,12);
			}
		res.hits.erase(std::remove_if(res.hits.begin(),res.hits.end(),[&](const Hit& h){
			return units[h.unit].team==caster.team;
		}),res.hits.end());
	}
	if (ab.id=="guard" || ab.id=="bastion")
	{
		caster.st.wardTarget=-1;
		caster.st.cover = ab.id=="bastion" ? 2+ab.lv : ab.lv==3 ? 2 : 1;
		caster.st.coverRange = std::max(1,ab.aoe);
	}
	const Unit* intended = UnitAt(tx,tz);
	if (intended && res.hits.size()==1 && res.hits.front().unit!=intended->id &&
		!ab.aoe && !ab.chain && !ab.line && !ab.pierce && !ab.leap && !Battlefield(ab.id))
	{
		Unit& guard = units[res.hits.front().unit];
		if (guard.st.cover>0 && !res.hits.front().miss) { --guard.st.cover; guard.focus=std::min(3,guard.focus+1); res.intercepted=intended->id; }
	}
	if ((ab.id=="runeblade" || ab.id=="prismatic") && (ab.burn || ab.slow))
		if (const Tile* t = BladeSource(caster))
		{
			FieldChange change;
			if (Paint(t->x,t->z,Field::None,0,0,caster.team,&change)) res.fields.push_back(change);
		}
	if (ab.leap) { caster.x = tx; caster.z = tz; }
	for (Hit& h : res.hits)
	{
		Unit& u = units[h.unit];
		if (h.miss) continue;
		const bool fireReaction = ReactsToFire(ab,caster,u);
		if (fireReaction)
		{
			FieldChange change;
			const bool bless = id == "sunlance";
			if (Paint(u.x,u.z,bless ? Field::Holy : Field::None,bless ? HOLY_TURNS : 0,
				bless ? std::max(3,RoundI(caster.ma*.35f)) : 0,caster.team,&change))
			{
				if (bless) tiles[u.z][u.x].freshCaster = caster.id;
				res.fields.push_back(change);
			}
		}
		if (h.buff)
		{
			if (id=="iron") u.st.iron=std::max(u.st.iron,2+ab.lv);
			if (id=="sentinel") u.st.sentinel=ab.lv;
			if (id=="protect" || id=="eternal") u.st.protect=std::max(u.st.protect,id=="protect"?2+ab.lv:3);
			if (id=="shell" || id=="celestial") u.st.shell=std::max(u.st.shell,id=="shell"?2+ab.lv:3);
			if (id=="veil" || id=="celestial" || id=="eternal") u.st.barrier=std::max(u.st.barrier,14+6*(ab.lv-1));
			if (id=="hallow") { u.st.regen=3; u.st.regenAmt=5+2*(ab.lv-1); }
			if (id=="haste") ApplyHaste(u,ab.lv==2 ? 4 : 3);
			if (id=="slow")
			{
				if (ApplySlow(u,ab.slow,true)) res.slowed.push_back(u.id);
				earned=true;
				continue;
			}
			if (u.team==caster.team) earned=true;
			u.st.protect = std::max(u.st.protect,ab.protect);
			if ((ab.id=="guard" || ab.id=="bastion") && Concord(caster,"sanctuary"))
			{
				u.st.protect = std::max(u.st.protect,ab.protect+1);
				u.st.regen = std::max(u.st.regen,2);
				u.st.regenAmt = std::max(u.st.regenAmt,4);
			}
			if (u.team == caster.team && (ab.id == "sanctuary" || ab.id == "haven") && Concord(caster,"sanctuary"))
				u.mp = std::min(u.mpMax,u.mp + 3);
			continue;
		}
		if (h.heal)
		{
			if (id=="rebirth") { u.alive=true; u.ct=0; u.st=Status{}; }
			if (u.team==caster.team && (u.hp<u.hpMax || u.st.burn || u.st.prison || u.st.slow || u.st.numb || u.st.paralyzed || u.st.broken)) earned=true;
			if (id=="rewind")
			{
				earned = true;
				u.st.Cleanse();
				u.st.warded = 2;
				const Moment then = u.lastTurn;
				const Tile* spot = then.hp > 0 ? TileAt(then.x,then.z) : nullptr;
				// Someone or something may be standing there by now. Then only the HP goes back.
				if (spot && !spot->blocked && !UnitAt(then.x,then.z))
				{
					res.shoves.push_back({u.id,{u.x,u.z},{{then.x,then.z}}});
					u.x = then.x;
					u.z = then.z;
				}
			}
			if (id=="sunthread")
			{
				u.st.barrier=std::max(u.st.barrier,(u.st.burn || fireReaction) ? 8 : 4);
				u.st.burn=u.st.burnDmg=0;
			}
			if (id=="seraph") u.st.protect=3;
			if (id=="purify" || id=="seraph") { u.st.broken=u.st.charged=u.st.burn=u.st.burnDmg=0; u.st.Unbind(); }
			if (ab.id == "daybreak") { u.st.burn = u.st.burnDmg = 0; u.st.Unbind(); }
			if (ab.id == "renewal" && u.team == caster.team && Concord(caster,"renewal"))
				u.st.Unbind();
			u.hp = std::min(u.hpMax, u.hp + h.amount);
			if (ab.regen > 0) { u.st.regen = ab.regen; u.st.regenAmt = RoundI(caster.ma * .5f); }
			continue;
		}
		if (id=="anchorfall")
		{
			const float stolen=std::min(20.f,std::max(0.f,u.ct));
			u.ct-=stolen;
			caster.ct+=stolen;
			if (u.st.broken) caster.st.barrier=std::max(6,caster.st.barrier);
		}
		if (ab.twist.stagger > 0.f && &h == &res.hits.front()) u.ct = std::max(0.f, u.ct - ab.twist.stagger);
		if (id=="stormdebt" && u.st.charged)
		{
			u.st.charged=0;
			ApplySlow(u,2);
			res.mpReturned=std::min(5,caster.mpMax-caster.mp);
			caster.mp+=res.mpReturned;
		}
		if (id=="hawkeye") u.st.broken=std::max(u.st.broken,1+ab.lv);
		if (id=="breakarmor" || id=="wrath") u.st.broken=std::max(u.st.broken,id=="breakarmor"?2+ab.lv:3);
		if (id=="judgment" && u.st.broken) res.combo="execution";
		if (ElementFX(id)=="chain") u.st.charged=2;
		if (id=="bash")
		{
			u.ct=std::max(0.f,u.ct-30.f-10.f*(ab.lv-1));
			if (u.st.charged) { u.st.charged=0; u.ct=0; u.st.prison=1; res.combo="thunderclap"; }
		}
		if (u.team!=caster.team && caster.cls!="cleric") earned=true;
		if (u.cls=="knight" && (u.st.protect || u.st.barrier || u.st.iron)) u.focus=std::min(3,u.focus+1);
		if (ab.id=="revelation" || ab.id == "judgment" || ab.id=="prismatic" || (ab.id=="runeblade" && ab.lv==3)) u.st.protect = 0;
		if (ab.id == "pinshot" || ab.id == "prison" || ab.id == "winterhold") u.st.prison = 1;
		if (ab.id == "landswrath")
		{
			const Tile& ground = tiles[u.z][u.x];
			if (ground.rubble) u.st.broken = std::max(u.st.broken,2);
			if (ground.field == Field::Ice) u.st.prison = 1;
			if (ground.field == Field::Wet) { ApplySlow(u,2); res.slowed.push_back(u.id); }
			if (ground.field == Field::Fire)
			{
				u.st.burn = std::max(u.st.burn,2);
				u.st.burnDmg = std::max(u.st.burnDmg,std::max(2,RoundI(caster.ma * .3f)));
				res.burned.push_back(u.id);
			}
		}
		if (ab.id == "detonate") u.st.burn = u.st.burnDmg = 0;
		if (ab.id == "thermal")
		{
			u.st.prison = 0;
			FieldChange change;
			if (tiles[u.z][u.x].field == Field::Ice && Paint(u.x,u.z,Field::Fire,1,0,caster.team,&change))
				res.fields.push_back(change);
		}
		const int absorbed=std::min(h.amount,u.st.barrier);
		u.st.barrier-=absorbed;
		h.amount-=absorbed;
		u.hp = std::max(0, u.hp - h.amount);
		if (u.hp <= 0 && u.alive)
		{
			u.alive = false;
			res.deaths.push_back(u.id);
			continue;
		}
		if (ab.burn > 0)
		{
			u.st.burn = ab.burn;
			u.st.burnDmg = std::max(2, RoundI(std::max(caster.ma, caster.pa) * .3f));
			res.burned.push_back(u.id);
		}
		if (ab.slow > 0 && (u.st.slow <= 0 || ((ab.id=="runeblade" || ab.id=="prismatic") && ab.slow>u.st.slow)))
		{
			ApplySlow(u,ab.slow);
			res.slowed.push_back(u.id);
		}
		if (arrow)
		{
			if (charge == Field::Fire)
			{
				u.st.burn = std::max(u.st.burn,2);
				u.st.burnDmg = std::max(u.st.burnDmg,std::max(2,RoundI(std::max(caster.ma,caster.pa) * .3f)));
				res.burned.push_back(u.id);
			}
			else if (charge == Field::Ice) { ApplySlow(u,2); res.slowed.push_back(u.id); }
			else if (charge == Field::None) u.st.broken = std::max(u.st.broken,2);
		}
		if (ElementFX(id)=="chain") (Shock(u) ? res.paralyzed : res.numbed).push_back(u.id);
	}
	if (id=="gravwell")
	{
		res.shoves = PullToward(tx,tz,ab.aoe,ab.lv>=2 ? 2 : 1,caster.team);
		for (const Shove& shove : res.shoves) res.pushed.push_back(shove.unit);
	}
	if (arrow)
	{
		if (charge == Field::Fire || charge == Field::Wet)
		{
			// The blast or the wave throws the target one tile, the way every fire hit does.
			Resolved gust = ab;
			gust.id = "bomb";
			std::vector<int> struck;
			for (const Hit& h : res.hits) if (!h.miss && units[h.unit].alive) struck.push_back(h.unit);
			res.shoves = Push(gust,caster,tx,tz,struck);
			for (const Shove& s : res.shoves) res.pushed.push_back(s.unit);
		}
		for (const Step& s : ArrowBurst(tx,tz))
		{
			if (charge == Field::None) { if (CanHoldField(s.x,s.z)) tiles[s.z][s.x].rubble = 8; continue; }
			FieldChange change;
			const int turns = charge == Field::Fire ? FIRE_TURNS : charge == Field::Ice ? ICE_TURNS : WET_TURNS;
			if (Paint(s.x,s.z,charge,turns,charge == Field::Fire ? std::max(2,RoundI(caster.pa * .25f)) : 0,caster.team,&change)) res.fields.push_back(change);
		}
	}
	if (id=="split" || id=="earthbreaker" || id=="shockwave")
	{
		const int dx=Sign(tx-caster.x), dz=Sign(tz-caster.z);
		for (int k=Manh(tx,tz,caster.x,caster.z);k>0;--k)
		{
			const int x=caster.x+k*dx,z=caster.z+k*dz;
			if (!InBounds(x,z)) continue;
			Tile& tile=tiles[z][x];
			FieldChange change;
			if (id=="split" && !tile.blocked && !tile.water) tile.rubble=8;
			if (id!="shockwave" && tile.field==Field::Ice && Paint(x,z,Field::None,0,0,caster.team,&change))
			{ res.fields.push_back(change); res.combo="shatter"; }
			if (id=="shockwave" && tile.field==Field::Fire && CanIgnite(x+dx,z+dz) && FieldAt(x+dx,z+dz)==Field::None &&
				Paint(x+dx,z+dz,Field::Fire,FIRE_TURNS,tile.fieldPower,caster.team,&change))
			{ res.fields.push_back(change); res.combo="firestorm"; }
		}
	}
	if (Pushes(ab))
	{
		std::vector<int> struck;
		for (const Hit& h : res.hits)
		{
			Unit& u = units[h.unit];
			if (h.miss || !u.alive) continue;
			struck.push_back(u.id);
			if (!PushesByFire(ab) && id!="gale" && id!="frost" && u.team!=caster.team && !u.st.iron && Concord(caster,"chain")) ApplySlow(u,2);
		}
		if (ab.twist.trail)
		{
			// Ice first, so whoever is knocked back slides on it.
			const int vx = tx - caster.x, vz = tz - caster.z;
			const Step way = std::abs(vx) >= std::abs(vz) ? Step{Sign(vx), 0} : Step{0, Sign(vz)};
			for (int k = 1; k <= ab.pierce + 2; ++k)
			{
				FieldChange change;
				if (Paint(tx + way.x * k, tz + way.z * k, Field::Ice, ICE_TURNS, 0, caster.team, &change)) res.fields.push_back(change);
			}
		}
		res.shoves = Push(ab, caster, tx, tz, struck);
		for (const Shove& s : res.shoves) res.pushed.push_back(s.unit);
	}
	if (paints)
	{
		const std::vector<Step> frozen = PaintFootprint(ab, caster, tx, tz); // measured before any of it freezes
		auto paint = [&](int x, int z, Field f, int turns, int power) {
			FieldChange c;
			if (!Paint(x, z, f, turns, power, caster.team, &c)) return;
			if (ab.id == "frost" && c.after == Field::Ice && tiles[z][x].fieldTurns == ICE_TURNS)
				tiles[z][x].freshCaster = caster.id;
			if (ab.id == "fireball" && c.after == Field::Fire)
			{
				tiles[z][x].fireball = true;
				tiles[z][x].freshCaster = caster.id;
			}
			res.fields.push_back(c);
		};
		if (ab.id == "gale")
		{
			const int dx = Sign(tx - caster.x), dz = Sign(tz - caster.z);
			for (const Step& s : FannedTiles(ab, caster, tx, tz))
			{
				// The tile upwind is the fire itself or one it has just lit.
				const Tile source = tiles[s.z - dz][s.x - dx];
				paint(s.x, s.z, Field::Fire, std::clamp(source.fieldTurns, FIREBALL_TURNS, FIRE_TURNS), source.fieldPower);
				if (FieldAt(s.x, s.z) != Field::Fire) continue;
				tiles[s.z][s.x].fireball = source.fireball;
				tiles[s.z][s.x].freshCaster = caster.id;
			}
		}
		else if (ab.id == "rockfall")
		{
			for (const Step& s : AoeTiles(ab, tx, tz))
			{
				if (FieldAt(s.x, s.z) == Field::Ice) paint(s.x, s.z, Field::None, 0, 0);
				if (CanHoldField(s.x, s.z)) tiles[s.z][s.x].rubble = 8;
			}
		}
		else if (ab.id == "downpour")
			for (const Step& s : AoeTiles(ab, tx, tz)) paint(s.x, s.z, Field::Wet, WET_TURNS, 0);
		else if (ab.id == "sunfall")
		{
			for (const Step& s : FieldFootprint(ab, caster, tx, tz)) paint(s.x,s.z,Field::Fire,FIRE_TURNS,std::max(2,RoundI(caster.ma*.35f)));
		}
		else if (ab.id == "tempest" || ab.id == "winterhold" || ab.id == "flashfreeze")
			for (const Step& s : frozen) paint(s.x, s.z, Field::Ice, ICE_TURNS, 0);
		else if (ElementFX(ab.id) == "fireball")
			for (const Step& s : FieldFootprint(ab, caster, tx, tz)) paint(s.x, s.z, Field::Fire, ab.id == "fireball" ? FIREBALL_TURNS + ab.twist.fieldTurns : FIRE_TURNS, std::max(2, RoundI(caster.ma * .25f)) + (ab.id=="firewall" ? ab.lv-1 : 0));
		else if (ab.id == "bomb")
			paint(tx, tz, Field::Fire, BOMB_FIRE_TURNS, std::max(2, RoundI(caster.pa * .25f)));
		else if (id=="hallow" || id=="celestial" || ab.id == "sanctuary" || ab.id == "haven")
			for (const Step& s : AoeTiles(ab, tx, tz)) paint(s.x, s.z, Field::Holy, HOLY_TURNS, std::max(3, RoundI(caster.ma * .35f)));
		else if (ElementFX(ab.id) == "frost")
		{
			for (const Step& s : frozen) paint(s.x, s.z, Field::Ice, ICE_TURNS, 0);
		}
	}
	if (ab.leap) FaceNearestFoe(caster);
	// A landed action awards one share of experience and JP regardless of target count.
	const bool connected = std::any_of(res.hits.begin(), res.hits.end(), [](const Hit& hit) { return !hit.miss; });
	const bool placedTerrain = id == "icewall" || id == "beacon" || id == "stonepillar" || arrow ||
		((Battlefield(id) || ElementFX(id) != id) && !res.fields.empty());
	if (caster.team == Team::Player && (connected || placedTerrain))
	{
		res.jpEarned = 10;
		caster.job.jp += res.jpEarned;
	}
	if (caster.team == Team::Player && connected)
	{
		auto& job = caster.job;
		res.expEarned = 10;
		job.exp += res.expEarned;
		if (job.exp >= 100)
		{
			job.exp -= 100;
			++job.level;
			res.leveled = true;
			res.gains.hp = 3;
			res.gains.mp = 1;
			if (caster.cls=="mage" || caster.cls=="cleric" || caster.cls=="hexer" || caster.cls=="chrono") res.gains.ma = 1;
			else res.gains.pa = 1;
			AddStats(job.growth,res.gains,1);
			RefreshStats(caster);
			if (caster.alive) caster.hp = std::min(caster.hpMax,caster.hp+res.gains.hp);
			caster.mp = std::min(caster.mpMax,caster.mp+res.gains.mp);
		}
	}
	if (caster.team == Team::Player && ab.id != "attack")
	{
		if (!FocusCost(id) && (earned || caster.cls=="mage")) caster.focus=std::min(3,caster.focus+1);
		
		if ((caster.cls == "mage" || caster.cls == "cleric" || caster.cls=="knight") && Linked(caster,ElementFX(ab.id)))
		{
			res.mpReturned = std::max(0,std::min({2, ab.mp, caster.mpMax - caster.mp}));
			caster.mp += res.mpReturned;
		}
	}
	// Nothing harmful sticks to a warded unit, whatever the skill tried.
	for (Unit& u : units)
	{
		if (!u.st.warded) continue;
		u.st.Cleanse();
		for (std::vector<int>* list : {&res.burned,&res.slowed,&res.numbed,&res.paralyzed})
			list->erase(std::remove(list->begin(),list->end(),u.id),list->end());
	}
	return res;
}

// ------------------------------------------------------------------ turns
int Battle::NextTurn()
{
	for (int guard = 0; guard < 100000; ++guard)
	{
		int best = -1;
		for (const Unit& u : units)
		{
			if (!u.alive || u.ct < 100.f) continue;
			if (best < 0 || u.ct > units[best].ct || (u.ct == units[best].ct && u.id < units[best].id)) best = u.id;
		}
		if (best >= 0) return best;
		for (Unit& u : units) if (u.alive) u.ct += static_cast<float>(EffSpd(u));
	}
	return -1;
}

std::vector<int> Battle::PredictOrder(int activeIdx, int n) const
{
	std::vector<float> ct(units.size());
	std::vector<Unit> clocks = units; // Slow and Haste run down as each turn comes up, so look ahead on a copy
	for (size_t i = 0; i < units.size(); ++i) ct[i] = units[i].ct;
	std::vector<int> out;
	if (activeIdx >= 0 && units[activeIdx].alive) { out.push_back(activeIdx); ct[activeIdx] -= 100.f; }
	for (int guard = 0; guard < 10000 && static_cast<int>(out.size()) < n; ++guard)
	{
		int best = -1;
		for (size_t i = 0; i < units.size(); ++i)
		{
			if (!units[i].alive || ct[i] < 100.f) continue;
			if (best < 0 || ct[i] > ct[best]) best = static_cast<int>(i);
		}
		if (best >= 0)
		{
			out.push_back(best);
			ct[best] -= 100.f;
			for (int* timer : {&clocks[best].st.slow,&clocks[best].st.haste}) if (*timer > 0) --*timer;
			continue;
		}
		for (size_t i = 0; i < units.size(); ++i) if (units[i].alive) ct[i] += static_cast<float>(EffSpd(clocks[i]));
	}
	return out;
}

void Battle::BeginTurn(Unit& u) { u.lastTurn={u.x,u.z,u.hp}; u.st.cover=0; u.st.wardTarget=-1; u.st.sentinel=0; u.mp = std::min(u.mpMax, u.mp + 3); }

TickResult Battle::TickStatus(Unit& u)
{
	TickResult r;
	const Tile& ground = tiles[u.z][u.x];
	if (ground.field == Field::Holy && ground.fieldTeam == u.team && u.alive)
	{
		if (u.st.burn > 0) { u.st.burn = 0; u.st.burnDmg = 0; r.cleansed = true; } // before it can tick
		r.holyHeal = std::min(ground.fieldPower, u.hpMax - u.hp);
		u.hp += r.holyHeal;
	}
	if (u.st.burn > 0)
	{
		r.burnDamage = u.st.burnDmg;
		u.hp = std::max(0, u.hp - u.st.burnDmg);
		if (--u.st.burn <= 0) u.st.burnDmg = 0;
	}
	if (u.st.regen > 0 && u.hp > 0)
	{
		r.regenHeal = std::min(u.st.regenAmt, u.hpMax - u.hp);
		u.hp += r.regenHeal;
		--u.st.regen;
	}
	if (ground.field == Field::Fire && u.hp > 0 && !u.fireproof)
	{
		r.fireDamage = u.st.protect > 0 ? std::max(1, RoundI(ground.fieldPower * .6f)) : ground.fieldPower;
		u.hp = std::max(0, u.hp - r.fireDamage);
	}
	for (int* timer : {&u.st.shell,&u.st.broken,&u.st.iron,&u.st.charged,&u.st.warded}) if (*timer>0) --*timer;
	if (u.st.slow > 0) --u.st.slow;
	if (u.st.haste > 0) --u.st.haste;
	if (u.st.protect > 0) --u.st.protect;
	if (u.hp <= 0 && u.alive) { u.alive = false; r.died = true; }
	return r;
}

std::vector<Hit> Battle::EndTurn(Unit& u, bool moved, bool acted)
{
	if (u.alive) FaceNearestFoe(u);
	u.ct -= (moved && acted) ? 100.f : (moved || acted) ? 80.f : 60.f;
	u.ct = std::min(u.ct, 60.f);
	if (u.job.passive == "quickening" && !(moved && acted)) u.ct += QUICK_CT;
	if (u.job.passive == "manaspring" && u.alive) u.mp = std::min(u.mpMax, u.mp + SPRING_MP);
	AgeFields(u.id);
	if (u.st.prison) --u.st.prison;
	if (u.st.numb) --u.st.numb;
	if (u.st.steady) --u.st.steady;
	if (u.st.paralyzed) { --u.st.paralyzed; u.st.steady = 1; } // one free turn before it can happen again
	std::vector<Hit> bolts;
	for (int z = 0; z < D; ++z)
		for (int x = 0; x < W; ++x)
		{
			Tile& t = tiles[z][x];
			if (t.rubble) --t.rubble;
			if (t.wall && !--t.wall) t.blocked = t.stone = false;
			if (!t.beacon || --t.beacon) continue;
			if (Unit* victim = UnitAt(x,z))
			{
				Hit h;
				h.unit = victim->id;
				h.amount = std::max(1,t.boltPower - victim->mdef / 2);
				if (victim->st.protect) h.amount = std::max(1,RoundI(h.amount * .6f));
				victim->hp = std::max(0,victim->hp - h.amount);
				victim->alive = victim->hp > 0;
				if (victim->alive) Shock(*victim);
				bolts.push_back(h);
			}
			t.boltPower = 0;
			t.beaconRank = 0;
		}
	return bolts;
}

void Battle::FaceToward(Unit& u, int x, int z)
{
	const int dx = x - u.x, dz = z - u.z;
	if (!dx && !dz) return;
	if (std::abs(dx) >= std::abs(dz)) { u.fx = Sign(dx); u.fz = 0; }
	else { u.fx = 0; u.fz = Sign(dz); }
}

void Battle::FaceNearestFoe(Unit& u)
{
	const Unit* best = nullptr;
	int bestD = 1 << 20;
	for (const Unit& o : units)
	{
		if (!o.alive || o.team == u.team) continue;
		const int d = Manh(o.x, o.z, u.x, u.z);
		if (d < bestD) { bestD = d; best = &o; }
	}
	if (best) FaceToward(u, best->x, best->z);
}

bool Battle::Over(Team* winner) const
{
	bool p = false, e = false;
	for (const Unit& u : units)
	{
		if (!u.alive) continue;
		if (u.team == Team::Player) p = true; else e = true;
	}
	if (p && e) return false;
	if (winner) *winner = p ? Team::Player : Team::Enemy;
	return true;
}

// ------------------------------------------------------------------ AI
AIPlan Battle::PlanAI(int unitIdx)
{
	Unit& u = units[unitIdx];
	AIPlan plan;
	if (u.st.paralyzed) return plan;
	struct Spot { int x, z, d, fire; };
	std::vector<Spot> spots{{u.x, u.z, 0, 0}};
	const std::map<int, ReachNode> seen = Seen(u);
	for (const auto& kv : seen)
		if (kv.second.d > 0 && !UnitAt(kv.second.x, kv.second.z)) spots.push_back({kv.second.x, kv.second.z, kv.second.d, kv.second.fire});
	// splat terrain: standing in fire hurts every turn, walking through it hurts once, holy ground heals
	auto groundValue = [this, &u](const Spot& s) {
		const Tile& t = tiles[s.z][s.x];
		float v = 0.f;
		if (t.field == Field::Fire && !u.fireproof) v -= t.fieldPower * 1.5f + 2.f;
		if (t.field == Field::Holy && t.fieldTeam == u.team) v += 2.f + std::min(t.fieldPower, u.hpMax - u.hp) * .5f;
		if (s.fire > 0 && t.field != Field::Fire) v -= 3.f;
		return v;
	};

	// what a tile is worth to whoever stands on it, for judging where a shove leaves them
	auto footing = [this](const Unit& o, int x, int z) {
		const Tile& t = tiles[z][x];
		if (t.field == Field::Fire && !o.fireproof) return -1.f * static_cast<float>(t.fieldPower);
		if (t.field == Field::Holy && t.fieldTeam == o.team) return static_cast<float>(std::min(t.fieldPower, o.hpMax - o.hp));
		return 0.f;
	};

	std::vector<Resolved> options{AbFor(u, "attack")};
	for (const std::string& id : u.spells)
	{
		Resolved r = AbFor(u, id);
		if (r.lv && u.mp >= r.mp && ReadyFocus(u,id)) options.push_back(r);
	}

	const int ox = u.x, oz = u.z;
	bool found = false;
	Spot bestSpot{};
	float bestV = -std::numeric_limits<float>::max();
	std::string bestAb;
	int bestTx = 0, bestTz = 0;
	for (const Spot& s : spots)
	{
		u.x = s.x; // evaluate from this spot
		u.z = s.z;
		float posPen = groundValue(s);
		if (u.cls == "hexer")
			for (const Unit& o : units)
				if (o.alive && o.team != u.team && Manh(o.x, o.z, s.x, s.z) <= 1) posPen -= 5.f;
		for (Resolved& ab : options)
		{
			ab.originX=u.x; ab.originZ=u.z;
			// A blade draws from the destination. Avoid buying defense while out of reach.
			if (ab.id=="runeblade" || ab.id=="prismatic") ab=AbFor(u,ab.id,ab.lv);
			if (ab.id=="guard" || ab.id=="bastion")
			{
				bool threatened=false;
				for (const Unit& ally : units)
					if (ally.alive && ally.team==u.team && ally.id!=u.id &&
						Manh(u.x,u.z,ally.x,ally.z)<=std::max(1,ab.aoe))
						for (const Unit& foe : units)
							if (foe.alive && foe.team!=u.team && !foe.st.paralyzed && Manh(ally.x,ally.z,foe.x,foe.z)<=EffMove(foe)+1)
								threatened=true;
				if (!threatened) continue;
			}
			for (const Step& t : RangeTiles(ab, s.x, s.z))
			{
				if (ab.leap && !ValidTarget(ab,u,t.x,t.z)) continue;
				const std::vector<int> aff = Affected(ab, u, t.x, t.z);
				// Water and ice are worth laying near a foe: rain sets up a freeze, and a frozen puddle is a slide.
				float land = 0.f;
				if (ab.id == "downpour" || ab.id == "flashfreeze")
				{
					bool near = false;
					for (const Unit& foe : units) near |= foe.alive && foe.team != u.team && Manh(foe.x,foe.z,t.x,t.z) <= 2;
					const bool rain = ab.id == "downpour";
					int changed = 0;
					if (near)
						for (const Step& c : PaintFootprint(ab,u,t.x,t.z))
						{
							const Field now = FieldAt(c.x,c.z);
							changed += rain ? now != Field::Wet && CanPaint(c.x,c.z,Field::Wet) : now == Field::Wet;
						}
					if (rain) land = std::min(4.f,changed * .6f);
					else if (changed >= 3) land = std::min(10.f,changed * 1.6f);
				}
				if (ab.id == "gale")
					for (const Step& c : FannedTiles(ab,u,t.x,t.z))
						if (const Unit* over = UnitAt(c.x,c.z))
							if (!over->fireproof) land += over->team == u.team ? -6.f : 4.f;
				if (aff.empty() && land <= 0.f) continue;
				float v = land;
				const bool pushes = Pushes(ab), thunder = ElementFX(ab.id) == "chain";
				std::vector<int> standing; // who is still up to be shoved
				for (size_t i = 0; i < aff.size(); ++i)
				{
					const Unit& xu = units[aff[i]];
					const Calc r = CalcHit(ab, u, xu, s.x, s.z, static_cast<int>(i));
					const float same = xu.team == u.team ? 1.f : -1.f;
					if (pushes && r.amount < xu.hp) standing.push_back(xu.id);
					if (thunder && xu.id != u.id && r.amount < xu.hp && !xu.st.paralyzed)
						v -= same * (WouldParalyze(xu) ? 14.f : xu.st.numb ? 0.f : 4.f);
					if (ab.id=="rebirth") v+=60.f;
					else if (TimeMagic(ab.id) && r.buff)
					{
						// Time is worth what its owner does with a turn: buy turns for strong allies, take them from strong foes.
						const float worth = std::max(xu.pa,xu.ma) * .9f;
						if (ab.id=="haste") v += xu.st.haste > 0 ? 0.f : xu.id == u.id ? worth * .5f : worth;
						else v += xu.st.slow > 0 ? 3.f : worth;
					}
					else if (r.buff) v += same * (xu.st.protect > 0 ? 1.f : 9.f);
					else if (r.heal) v += same * static_cast<float>(std::min(r.amount, xu.hpMax - xu.hp));
					else if (xu.team != u.team)
						v += r.amount * r.hit / 100.f + (r.amount >= xu.hp ? 25.f : 0.f) + (ab.burn > 0 && xu.st.burn <= 0 ? 5.f : 0.f) +
							 (ab.slow > 0 && xu.st.slow <= 0 ? 8.f : 0.f);
					else v -= r.amount * 1.6f;
				}
				if (!standing.empty())
				{
					const std::vector<Shove> shoves = Push(ab, u, t.x, t.z, standing);
					for (const Shove& shove : shoves)
					{
						const Unit& moved = units[shove.unit];
						const float change = footing(moved, moved.x, moved.z) - footing(moved, shove.from.x, shove.from.z);
						v += moved.team == u.team ? change : -change;
					}
					for (const Shove& shove : shoves) { units[shove.unit].x = shove.from.x; units[shove.unit].z = shove.from.z; }
				}
				// At rank I use the free strike unless there is an infusion to spend.
				if (ab.id=="runeblade" && ab.lv==1 && !ab.burn && !ab.slow) continue;
				if (ab.id=="gravwell") v += 3.f * static_cast<float>(aff.size() - 1); // a cluster is a target
				v += posPen - s.d * .05f;
				if (!found || v > bestV) { found = true; bestV = v; bestSpot = s; bestAb = ab.id; bestTx = t.x; bestTz = t.z; }
			}
		}
	}
	u.x = ox;
	u.z = oz;

	if (found && bestV > 1.f)
	{
		plan.value = bestV;
		if (bestSpot.x != u.x || bestSpot.z != u.z) { plan.move = true; plan.path = PathTo(u, bestSpot.x, bestSpot.z); }
		plan.act = true;
		plan.abilityId = bestAb;
		plan.tx = bestTx;
		plan.tz = bestTz;
		return plan;
	}
	// nothing worth doing: close in (the Hexer keeps about four tiles away)
	float bestScore = std::numeric_limits<float>::max();
	const Spot* go = nullptr;
	for (const Spot& s : spots)
	{
		int dmin = 1 << 20;
		for (const Unit& f : units) if (f.alive && f.team != u.team) dmin = std::min(dmin, Manh(f.x, f.z, s.x, s.z));
		const float score = (u.cls == "hexer" ? std::abs(dmin - 4) : dmin) + s.d * .01f - groundValue(s) * .5f;
		if (score < bestScore) { bestScore = score; go = &s; }
	}
	if (go && (go->x != u.x || go->z != u.z)) { plan.move = true; plan.path = PathTo(u, go->x, go->z); }
	return plan;
}
} // namespace sf
