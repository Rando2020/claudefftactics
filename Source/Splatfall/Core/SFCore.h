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

// Splat terrain: what a spell leaves painted on a tile, and what it does to whoever is there.
//  Fire: damage when walked through and at the start of a turn spent on it. Melts ice.
//  Ice:  stepping on it slides you until something stops you (free distance). Puts out fire.
//  Holy: the consecrating team heals and loses Burn at turn start. Fire and ice can't overwrite it.
enum class Field { None, Fire, Ice, Holy, Wet };

// How long each field lasts, in unit turns (7 units on the board = about one round).
constexpr int FIRE_TURNS = 8;
constexpr int FIREBALL_TURNS = 2;
constexpr int BOMB_FIRE_TURNS = 5;
constexpr int ICE_TURNS = 12;
constexpr int HOLY_TURNS = 12;
constexpr int WET_TURNS = 12;
constexpr int NUMB_MOVE = 2;  // Move lost to thunder for one turn

struct Tile
{
	int x = 0, z = 0, h = 0;
	bool water = false;
	bool bridge = false;
	bool blocked = false;
	bool grass = true;
	int rubble = 0;
	int wall = 0, beacon = 0, boltPower = 0, beaconRank = 0;
	bool stone = false; // the wall here is a Stone Pillar, not ice
	bool tree = false;
	bool crystal = false;
	Field field = Field::None;
	bool fireball = false;
	int freshCaster = -1; // skip only the casting unit's current EndTurn
	int fieldTurns = 0;            // unit turns left
	int fieldPower = 0;            // fire damage or holy heal
	Team fieldTeam = Team::Player; // holy: whose side it blesses
};

// One tile whose field changed during an action (the Unreal layer draws these as splats).
struct FieldChange
{
	int x = 0, z = 0;
	Field before = Field::None, after = Field::None;
};

struct Status
{
	int burn = 0, burnDmg = 0;   // turns left, damage per tick
	int prison = 0;
	int cover = 0; // remaining interceptions until the knight's next turn
	int coverRange = 0, wardTarget = -1;
	int shell = 0, barrier = 0, broken = 0, iron = 0, sentinel = 0, charged = 0;
	int slow = 0;                // turns left; halves speed
	int haste = 0;               // turns left; speed x1.5. Haste and Slow cancel each other
	int protect = 0;             // turns left; damage taken x0.6
	int regen = 0, regenAmt = 0; // turns left, heal per tick
	int numb = 0;                // thunder: NUMB_MOVE less Move through the unit's next turn
	int paralyzed = 0;           // thunder on wet ground: the next turn is lost
	int warded = 0;              // Rewind: nothing harmful can take hold
	int steady = 0;              // just came out of paralysis: can't be paralyzed again until after a free turn

	void Unbind() { slow = prison = numb = paralyzed = 0; } // everything that holds a unit back
	void Cleanse() { Unbind(); burn = burnDmg = broken = charged = 0; }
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
// How an upgrade branch changes a skill's impact (see SFTree.h). The defaults change nothing.
struct Twist
{
	int push = 0;          // tiles thrown; 0 keeps the skill's own push
	bool spread = false;   // the painted ground reaches one tile past the blast
	int fieldTurns = 0;    // extra unit turns the ground lasts
	float center = 0.f;    // extra damage to whoever is closest to the center
	bool trail = false;    // freezes the ground behind the target before the push
	bool split = false;    // also strikes both sides of the target
	float shatter = 0.f;   // extra damage to slowed or rooted targets
	int reach = 0;         // extra tiles per jump
	float fade = .75f;     // strength kept with each jump
	float stagger = 0.f;   // CT taken from the first foe
};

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
	int originX = 0, originZ = 0;
	std::string desc;
	Twist twist;
};

// ------------------------------------------------------------------ equipment
enum class Slot { Weapon, Head, Body, Accessory };
constexpr int SLOTS = 4;

struct Stats
{
	int hp = 0, mp = 0, pa = 0, ma = 0, def = 0, mdef = 0, spd = 0, move = 0, jump = 0;
};

struct Item
{
	std::string id, name;
	Slot slot = Slot::Weapon;
	std::string classes; // who can wear it, space separated; empty = anyone
	Stats add;
	bool fireproof = false; // burning ground doesn't hurt
	bool sureFooted = false; // ice doesn't make you slide
	std::string desc;
};

const std::map<std::string, Item>& Items();
const Item* FindItem(const std::string& id); // null for an empty slot

struct TreeProgress { int own[3] = {}; int live = -1; }; // steps bought per branch, and the active one

struct JobProgress
{
	int jp = 0;
 int level = 1, exp = 0;
 Stats growth;
	std::string primary, secondary, passive;
	std::string second; // a whole second class, used alongside the main one
	std::map<std::string, int> learned;
	std::map<std::string, TreeProgress> trees; // by skill
};

// Where a unit stood and how it was doing when its last turn began. hp 0: it has not had a turn yet.
struct Moment { int x = -1, z = -1, hp = 0; };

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
	int focus = 0; // encounter-only Valor, Grace or Arcana (0..3)
	Stats base;             // the unit without its equipment; the numbers above include it
	std::string gear[SLOTS]; // item ids, empty = nothing worn
	bool fireproof = false, sureFooted = false; // from equipment
	JobProgress job;
	Moment lastTurn;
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
	bool critical = false;
};

struct Step { int x, z; };

// A unit knocked back: where it stood, then every tile it crossed (a slide on ice included).
struct Shove
{
	int unit = -1;
	Step from{0, 0};
	std::vector<Step> path;
};

struct ActionResult
{
	std::vector<Hit> hits;
	std::vector<int> deaths;
	std::vector<int> burned, slowed; // units that picked up a status
	std::vector<int> numbed, paralyzed; // thunder: Move cut, or the next turn lost
	std::vector<FieldChange> fields;  // splat terrain painted, melted or put out
	int jpEarned = 0, expEarned = 0, mpReturned = 0;
 Stats gains;
 bool leveled = false;
	std::string combo;
	int intercepted = -1;
	std::vector<int> pushed;
	std::vector<Shove> shoves; // one per pushed unit
};

struct TickResult
{
	int burnDamage = 0, regenHeal = 0;
	int fireDamage = 0, holyHeal = 0; // from the field under the unit
	bool cleansed = false;            // holy ground removed Burn
	bool died = false;
};

struct MoveResult
{
	int counter = 0;
	int fireDamage = 0; // walking through fire burns once per move
	bool slid = false;  // crossed ice
	bool died = false;
};

// prev = key of the tile this was reached from (-1 for start). fire = fire tiles crossed on the way.
// entry >= 0: reached by sliding; entry is the key of the ice tile the slide started on.
struct ReachNode { int x, z, d, prev, fire = 0, entry = -1; };

struct AIPlan
{
	bool move = false;
	std::vector<Step> path;
	bool act = false;
	std::string abilityId;
	int tx = 0, tz = 0;
	float value = 0.f;
};

// ------------------------------------------------------------------ campaign
// One battle of the campaign: its map, who stands where, terrain already painted on it, and the story around it.
constexpr int LASTING = 999; // fieldTurns for terrain that's part of the map (a frozen lake, a consecrated altar)

struct StageUnit
{
	const char* name;
	const char* cls;
	Team team;
	int x, z;
	int bonus = 0; // tougher enemies: +6 HP, +1 PA/MA per point
};
struct StagePaint
{
	int x, z;
	Field field;
	int turns, power;
	Team team = Team::Enemy;
};
struct StoryLine
{
	const char* speaker; // a unit name (shows its portrait) or "" for narration
	const char* text;
};
struct Stage
{
	const char* id;
	const char* title;   // "Ember Ridge"
	const char* chapter; // "Chapter 1"
	const char* goal;    // one line shown before the fight
	const char* map[D];  // heights 0-9, 'w' water, 'b' timber crossing
	std::vector<std::pair<int, int>> trees, crystals;
	std::vector<StageUnit> units;
	std::vector<StagePaint> paint;
	std::vector<StoryLine> intro, outro;
	std::vector<std::string> loot; // items found after winning
};
const std::vector<Stage>& Stages();

// Job points and learned ranks the party carries from one battle to the next, by unit name.
using PartyXP = std::map<std::string, JobProgress>;
// What the party is wearing (unit name -> four item ids) and what's in the bag.
struct PartyGear
{
	std::map<std::string, std::vector<std::string>> worn;
	std::vector<std::string> bag;
};
class Battle;
struct TrainingRow
{
	std::string id, label, detail, state;
	bool enabled;
};
std::vector<TrainingRow> Training(const Battle& b, const Unit& u, int page);
bool Train(Battle& b, Unit& u, PartyGear& gear, int page, int row);
PartyGear StartingGear(); // the bag a new run begins with; worn is empty, so everyone keeps their class outfit

const std::map<std::string, Ability>& Abilities();
int FocusCost(const std::string& id);
bool Ultimate(const std::string& id);
bool Mastery(const std::string& id);
bool Battlefield(const std::string& id);
// A skill that belongs to two classes worn together. Planned ones have a name and an idea but no rules yet.
struct Pairing
{
	const char *id, *first, *second, *name, *idea;
	bool built;
	bool Open(const std::string& cls, const std::string& other) const { return (cls == first && other == second) || (cls == second && other == first); }
};
const std::vector<Pairing>& Pairings();
bool Resonance(const std::string& id);
constexpr int RESONANCE_JP = 40;
// Always on while worn. Learned through its own class, then worn on any class, one at a time.
struct Passive { const char *id, *cls, *name, *effect; };
const std::vector<Passive>& Passives();
const Passive* FindPassive(const std::string& id);
bool WearPassive(Unit& u, const std::string& id); // puts a learned one on, or takes it off
constexpr int PASSIVE_JP = 20, SPRING_MP = 3, QUICK_CT = 10;
bool Landshaping(const std::string& id); // the Landshaper's skills: they work the ground and spare allies
bool TimeMagic(const std::string& id);   // the Time Mage's spells: turn order and gravity
std::string SecondKit(const std::string& id); // the second class a skill belongs to, or empty
std::string ElementFX(const std::string& id);
// What a skill is for, so a long list can be filtered. A skill can carry several tags.
enum SkillTag { TagDamage = 1, TagHealing = 2, TagUtility = 4, TagFire = 8, TagFrost = 16, TagLightning = 32, TagTime = 64, TagResonance = 128 };
struct TagName { int tag; const char* name; };
const std::vector<TagName>& SkillTagNames(); // in the order the menus show them
int SkillTags(const std::string& id);

class Battle
{
public:
	Tile tiles[D][W];
	bool vegetated = true; // snow and chapel paving are not grass, even at low elevation
	std::vector<Unit> units;
	std::mt19937 rng;

	static Battle Demo(uint32_t seed = 1234);
	// A campaign battle. Party spell levels carry over through Xp when given.
	static Battle FromStage(const Stage& s, uint32_t seed, const PartyXP* xp = nullptr, const PartyGear* gear = nullptr);
	PartyXP CollectXP() const; // the player side's job points and learned ranks, to carry into the next battle

	// queries
	static bool InBounds(int x, int z) { return x >= 0 && z >= 0 && x < W && z < D; }
	const Tile* TileAt(int x, int z) const { return InBounds(x, z) ? &tiles[z][x] : nullptr; }
	Unit* UnitAt(int x, int z);
	const Unit* UnitAt(int x, int z) const;
	static int Key(int x, int z) { return z * W + x; }
	static int Manh(int ax, int az, int bx, int bz);

	// equipment
	static bool CanEquip(const Unit& u, const Item& it);
	static void RefreshStats(Unit& u); // base + equipment; keeps HP and MP within the new maximums
	// Puts an item on (empty id = take off) and returns what was in the slot. Refuses what the class can't wear.
	static bool Equip(Unit& u, int slot, const std::string& id, std::string* old = nullptr);
	void CollectGear(PartyGear& out) const;

	// movement
	std::map<int, ReachNode> Seen(const Unit& u) const;           // BFS tree incl. pass-through tiles
	// Tiles crossed after stepping onto ice at x,z while heading dx,dz. Empty when nothing slides.
	std::vector<Step> SlideFrom(const Unit& u, int x, int z, int dx, int dz) const;
	std::vector<Step> Reachable(const Unit& u) const;            // empty tiles the unit can stop on
	std::vector<Step> PathTo(const Unit& u, int x, int z) const; // steps excluding start; empty if unreachable
	MoveResult MoveUnit(Unit& u, const std::vector<Step>& path);
	static int EffMove(const Unit& u) { return u.st.numb > 0 ? std::max(std::min(u.move, 1), u.move - NUMB_MOVE) : u.move; }

	// element forces
	static bool PushesByFire(const Resolved& ab);                 // every fire hit shoves one tile
	static bool Pushes(const Resolved& ab);                       // fire, plus the knight's and Landshaper's shoves
	// Moves the listed units the way the ability shoves them; a shove onto ice carries on into a slide.
	// Fire blasts throw outward from the centre, everything else straight away from the caster.
	std::vector<Shove> Push(const Resolved& ab, const Unit& caster, int tx, int tz, const std::vector<int>& struck);
	bool Conducts(int x, int z) const { const Tile* t = TileAt(x, z); return t && t->field != Field::Ice && (t->water || t->field == Field::Wet); }
	bool WouldParalyze(const Unit& u) const { return !u.st.steady && Conducts(u.x, u.z); }
	// Thunder: less Move for a turn, or a lost turn when the unit stands on wet ground. True when paralyzed.
	bool Shock(Unit& u);

	// splat terrain
	Field FieldAt(int x, int z) const { const Tile* t = TileAt(x, z); return t ? t->field : Field::None; }
	bool IsShore(int x, int z) const;
	bool CanIgnite(int x, int z) const;
	bool CanHoldField(int x, int z) const { const Tile* t = TileAt(x, z); return t && !t->water && !t->blocked; }
	void Rain(int x, int z, int radius, int turns);
	bool CanPaint(int x, int z, Field f) const;
	std::vector<Step> FieldFootprint(const Resolved& ab, const Unit& caster, int tx, int tz) const;
	// Every tile a cast leaves painted. Freezing one tile of a puddle freezes all the wet ground joined to it.
	std::vector<Step> PaintFootprint(const Resolved& ab, const Unit& caster, int tx, int tz) const;
	// Wildshot: the last fire, ice or water the arrow flies over. None: it carries plain earth.
	Field ArrowCharge(const Unit& caster, int tx, int tz) const;
	std::vector<Step> ArrowBurst(int tx, int tz) const; // the tiles its landing changes
	// Tiles a Gale would set alight: each fire on its line spreads downwind, one tile per rank.
	std::vector<Step> FannedTiles(const Resolved& ab, const Unit& caster, int tx, int tz) const;
	Field PaintKind(const Resolved& ab) const;
	bool CanCastOnGround(const Resolved& ab, const Unit& caster, int tx, int tz) const;
	bool PaintsField(const Resolved& ab) const; // can target empty ground because it leaves terrain
	// Paints one tile, applying the interactions (fire melts ice, ice puts out fire, holy resists both).
	// Returns true and fills Out if the tile changed.
	bool Paint(int x, int z, Field f, int turns, int power, Team team, FieldChange* out = nullptr);
	std::vector<FieldChange> AgeFields(int endingUnit = -1); // one unit turn passes; returns fields that wore off

	// abilities
	int SpellLv(const Unit& u, const std::string& id) const;
	const Tile* BladeSource(const Unit& u) const;
	bool Concord(const Unit& u, const std::string& school) const;
	bool Linked(const Unit& u, const std::string& element) const;
	bool ReadyFocus(const Unit& u, const std::string& id) const;
	bool Prerequisite(const Unit& u, const std::string& id) const;
	int LearnCost(const Unit& u, const std::string& id) const;
	bool Learn(Unit& u, const std::string& id);
	Resolved AbFor(const Unit& u, const std::string& id, int rank = 0) const;
	std::vector<Step> RangeTiles(const Resolved& ab, int fromX, int fromZ) const;
	std::vector<Step> AoeTiles(const Resolved& ab, int tx, int tz) const;
	bool ReactsToFire(const Resolved& ab, const Unit& caster, const Unit& target) const;
	int ChainReach(int x, int z) const;
	std::vector<int> Affected(const Resolved& ab, const Unit& caster, int tx, int tz) const;
	bool ValidTarget(const Resolved& ab, const Unit& caster, int tx, int tz) const;
	std::string RelDir(int fromX, int fromZ, const Unit& t) const;
	Calc CalcHit(const Resolved& ab, const Unit& a, const Unit& t, int fromX, int fromZ, int idx) const;
	bool ShouldCutIn(const Resolved& ab, const Unit& caster, int tx, int tz) const;
	// Gravity. Draws every living unit within radius toward the tile, nearest first, except the team it spares.
	// A unit steps along its longer side, or the other one when that is blocked. It climbs one level at most and drops any height.
	// Ice has no step limit: with centerCatches the well stops the slide, otherwise it runs to the end of the ice.
	std::vector<Shove> PullToward(int cx, int cz, int radius, int steps, Team spare, bool centerCatches = true);
	std::vector<Hit> Resolve(const Resolved& ab, const Unit& caster, int tx, int tz);
	ActionResult Perform(Unit& caster, const Resolved& ab, int tx, int tz); // resolve + apply + xp

	// turns
	static int EffSpd(const Unit& u) { return u.st.slow > 0 ? std::max(1, (u.spd + 1) / 2) : u.st.haste > 0 ? (u.spd * 3 + 1) / 2 : u.spd; }
	// Slow only delays turns; it never touches movement. On a hasted unit it clears the Haste instead, and the reverse.
	// Returns true when anything changed. stack: a unit that is already slow stays slow one turn longer.
	static bool ApplySlow(Unit& u, int turns, bool stack = false);
	static bool ApplyHaste(Unit& u, int turns);
	int NextTurn();                                   // returns unit index of who acts next
	std::vector<int> PredictOrder(int activeIdx, int n) const;
	void BeginTurn(Unit& u);                          // mp regen
	TickResult TickStatus(Unit& u);                   // burn / regen / countdowns
	std::vector<Hit> EndTurn(Unit& u, bool moved, bool acted);
	void FaceToward(Unit& u, int x, int z);
	void FaceNearestFoe(Unit& u);
	bool Over(Team* winner = nullptr) const;

	// enemy brain (same scoring as the web demo)
	AIPlan PlanAI(int unitIdx);

	float Rand(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); }
};
} // namespace sf
