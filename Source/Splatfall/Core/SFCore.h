// Splatfall tactics rules, engine-neutral C++17.
// No Unreal types here, so the rules compile and unit-test outside the engine
// (see Tests/). The Unreal layer (ASFBattleManager) drives this and presents it.
#pragma once

#include <algorithm>
#include <cstdint>
#include <map>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace sf
{
constexpr int W = 12;
constexpr int D = 12;

enum class Team { Player, Enemy };
enum class Kind { Phys, Mag, Heal, Buff, Thrown };

struct Tile
{
	int x = 0, z = 0, h = 0;
	bool water = false;
	bool blocked = false;
	bool tree = false;
	bool crystal = false;
};

struct Status
{
	int burn = 0, burnDmg = 0;   // turns left, damage per tick
	int slow = 0;                // turns left; halves speed
	int protect = 0;             // turns left; damage taken x0.6
	int regen = 0, regenAmt = 0; // turns left, heal per tick
};

// One level of an ability. Fields left at -1 inherit the ability's base value.
struct AbilityLevel
{
	int mp = 0;
	float power = 1.f;
	int aoe = -1, range = -1;
	int burn = 0, slow = 0, protect = 0, regen = 0, pierce = 0, chain = 0;
	bool pillars = false;
	std::string desc;
};

struct Ability
{
	std::string id, name;
	Kind kind = Kind::Phys;
	int range = 1, minRange = 1, aoe = 0;
	int vert = -1;          // max height difference to target (melee), -1 = any
	bool line = false;      // straight line, hits everything up to the target tile
	bool leap = false;      // caster lands on the (empty) target tile
	bool noSelf = false;    // never affects the caster
	int hitMin = 0;
	std::vector<AbilityLevel> levels; // 1..3 entries
};

// An ability resolved for a caster at a concrete level.
struct Resolved
{
	const Ability* base = nullptr;
	std::string id, name;
	Kind kind = Kind::Phys;
	int range = 1, minRange = 1, aoe = 0, vert = -1, hitMin = 0;
	bool line = false, leap = false, noSelf = false, pillars = false;
	int mp = 0;
	float power = 1.f;
	int burn = 0, slow = 0, protect = 0, regen = 0, pierce = 0, chain = 0;
	int lv = 1, maxLv = 1;
	std::string desc;
};

struct Unit
{
	int id = 0;
	std::string name, cls, label;
	Team team = Team::Player;
	int x = 0, z = 0;
	int hp = 0, hpMax = 0, mp = 0, mpMax = 0;
	int pa = 0, ma = 0, def = 0, mdef = 0, spd = 0, move = 0, jump = 0;
	float scale = 1.f;
	std::vector<std::string> spells;
	float ct = 0.f;
	bool alive = true;
	int fx = 0, fz = 1; // facing (cardinal)
	Status st;
	std::map<std::string, int> xp;
};

struct Calc
{
	int amount = 0;
	int hit = 100;
	bool heal = false, buff = false;
	std::string dir; // front / side / back for physical hits
};

struct Hit
{
	int unit = -1;
	int amount = 0;
	bool heal = false, buff = false, miss = false;
	std::string dir;
};

struct ActionResult
{
	std::vector<Hit> hits;
	std::vector<int> deaths;
	std::vector<int> burned, slowed; // units that picked up a status
	bool leveledUp = false;
	int newLevel = 1;
};

struct TickResult
{
	int burnDamage = 0, regenHeal = 0;
	bool died = false;
};

struct Step { int x, z; };

struct ReachNode { int x, z, d, prev; }; // prev = index key of previous tile, -1 for start

struct AIPlan
{
	bool move = false;
	std::vector<Step> path;
	bool act = false;
	std::string abilityId;
	int tx = 0, tz = 0;
	float value = 0.f;
};

const std::map<std::string, Ability>& Abilities();
extern const int LV_AT[3];

class Battle
{
public:
	Tile tiles[D][W];
	std::vector<Unit> units;
	std::mt19937 rng;

	static Battle Demo(uint32_t seed = 1234);

	// queries
	static bool InBounds(int x, int z) { return x >= 0 && z >= 0 && x < W && z < D; }
	const Tile* TileAt(int x, int z) const { return InBounds(x, z) ? &tiles[z][x] : nullptr; }
	Unit* UnitAt(int x, int z);
	const Unit* UnitAt(int x, int z) const;
	static int Key(int x, int z) { return z * W + x; }
	static int Manh(int ax, int az, int bx, int bz);

	// movement
	std::map<int, ReachNode> Seen(const Unit& u) const;           // BFS tree incl. pass-through tiles
	std::vector<Step> Reachable(const Unit& u) const;            // empty tiles the unit can stop on
	std::vector<Step> PathTo(const Unit& u, int x, int z) const; // steps excluding start; empty if unreachable
	void MoveUnit(Unit& u, const std::vector<Step>& path);

	// abilities
	int SpellLv(const Unit& u, const std::string& id) const;
	Resolved AbFor(const Unit& u, const std::string& id) const;
	std::vector<Step> RangeTiles(const Resolved& ab, int fromX, int fromZ) const;
	std::vector<Step> AoeTiles(const Resolved& ab, int tx, int tz) const;
	std::vector<int> Affected(const Resolved& ab, const Unit& caster, int tx, int tz) const;
	bool ValidTarget(const Resolved& ab, const Unit& caster, int tx, int tz) const;
	std::string RelDir(int fromX, int fromZ, const Unit& t) const;
	Calc CalcHit(const Resolved& ab, const Unit& a, const Unit& t, int fromX, int fromZ, int idx) const;
	std::vector<Hit> Resolve(const Resolved& ab, const Unit& caster, int tx, int tz);
	ActionResult Perform(Unit& caster, const Resolved& ab, int tx, int tz); // resolve + apply + xp

	// turns
	static int EffSpd(const Unit& u) { return u.st.slow > 0 ? std::max(1, (u.spd + 1) / 2) : u.spd; }
	int NextTurn();                                   // returns unit index of who acts next
	std::vector<int> PredictOrder(int activeIdx, int n) const;
	void BeginTurn(Unit& u);                          // mp regen
	TickResult TickStatus(Unit& u);                   // burn / regen / countdowns
	void EndTurn(Unit& u, bool moved, bool acted);
	void FaceToward(Unit& u, int x, int z);
	void FaceNearestFoe(Unit& u);
	bool Over(Team* winner = nullptr) const;

	// enemy brain (same scoring as the web demo)
	AIPlan PlanAI(int unitIdx);

	float Rand(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); }
};
} // namespace sf
