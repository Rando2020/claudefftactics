#pragma once
#include "SFCore.h"
#include <algorithm>

// Skill trees: what a character can do to the impact of a skill they own.
// Three branches of two steps. Steps are bought with JP, in order, and one branch is active at a time.
//
// To change a tree, edit the table for the words and ApplyTree for the numbers. The screen and the
// little board on it read both, so nothing else has to change.
namespace sf
{
struct TreeStep { const char *name, *text; };
struct SkillTree { const char* skill; TreeStep steps[3][2]; };
constexpr int TREE_JP[2] = {30, 50};

inline const std::vector<SkillTree>& SkillTrees()
{
	static const std::vector<SkillTree> all = {
		{"fireball", {
			{{"Forceful", "Everyone hit is thrown two tiles instead of one."}, {"Blast Wave", "The throw reaches three tiles."}},
			{{"Wildfire", "The fire spreads one tile past the blast."}, {"Slow Burn", "The ground burns for two more unit turns."}},
			{{"Twin Cast", "A second spark hits whoever is closest to the center for 40% more."}, {"Flashpoint", "The second spark adds 80% instead."}}}},
		{"frost", {
			{{"Ram", "Knocks foes back one tile along the lance."}, {"Ice Trail", "Freezes the ground behind them first, so they slide."}},
			{{"Skewer", "Goes through one more tile in the row."}, {"Shatter", "Slowed or rooted targets take 50% more damage."}},
			{{"Split Lance", "Also strikes the tiles on both sides of the target."}, {"Frostbite", "Slows everyone hit. One turn longer if it already did."}}}},
		{"chain", {
			{{"Long Arc", "Jumps one tile further."}, {"Many Arcs", "Reaches two more foes."}},
			{{"Steady Arc", "Loses far less strength with each jump."}, {"Build Up", "Each jump hits 10% harder instead."}},
			{{"Stagger", "The first foe's next turn comes later."}, {"Overload", "The first foe's next turn comes much later."}}}}};
	return all;
}

inline const SkillTree* FindTree(const std::string& skill)
{
	for (const SkillTree& tree : SkillTrees()) if (skill == tree.skill) return &tree;
	return nullptr;
}

inline TreeProgress TreeOf(const Unit& u, const std::string& skill)
{
	const auto it = u.job.trees.find(skill);
	return it == u.job.trees.end() ? TreeProgress{} : it->second;
}

// Puts the active branch on a resolved skill.
inline void ApplyTree(const Unit& u, Resolved& r)
{
	const TreeProgress grown = TreeOf(u, r.id);
	if (grown.live < 0 || grown.own[grown.live] <= 0) return;
	const int branch = grown.live;
	const bool full = grown.own[branch] >= 2;
	Twist& t = r.twist;
	if (r.id == "fireball")
	{
		if (branch == 0) t.push = full ? 3 : 2;
		if (branch == 1) { t.spread = true; t.fieldTurns = full ? 2 : 0; }
		if (branch == 2) t.center = full ? .8f : .4f;
	}
	else if (r.id == "frost")
	{
		if (branch == 0) { t.push = 1; t.trail = full; }
		if (branch == 1) { ++r.pierce; t.shatter = full ? .5f : 0.f; }
		if (branch == 2) { t.split = true; if (full) r.slow = r.slow ? r.slow + 1 : 2; }
	}
	else if (r.id == "chain")
	{
		if (branch == 0) { t.reach = 1; if (full) r.chain += 2; }
		if (branch == 1) t.fade = full ? 1.1f : .9f;
		if (branch == 2) t.stagger = full ? 40.f : 20.f;
	}
	else return;
	r.desc += std::string("  ") + FindTree(r.id)->steps[branch][full ? 1 : 0].name + ".";
}

// What the next step of a branch costs, or 0 when there is nothing left to buy.
inline int TreeCost(const Battle& b, const Unit& u, const std::string& skill, int branch)
{
	if (branch < 0 || branch > 2 || u.team != Team::Player || !FindTree(skill)) return 0;
	if (std::find(u.spells.begin(), u.spells.end(), skill) == u.spells.end() || b.SpellLv(u, skill) <= 0) return 0;
	const int own = TreeOf(u, skill).own[branch];
	return own < 2 ? TREE_JP[own] : 0;
}

// Buys the next step and switches to its branch.
inline bool GrowTree(const Battle& b, Unit& u, const std::string& skill, int branch)
{
	const int cost = TreeCost(b, u, skill, branch);
	if (!cost || u.job.jp < cost) return false;
	u.job.jp -= cost;
	TreeProgress& grown = u.job.trees[skill];
	++grown.own[branch];
	grown.live = branch;
	return true;
}

// Switches to a bought branch, or back to the plain skill when it is already active.
inline bool UseBranch(Unit& u, const std::string& skill, int branch)
{
	if (branch < 0 || branch > 2 || TreeOf(u, skill).own[branch] <= 0) return false;
	TreeProgress& grown = u.job.trees[skill];
	grown.live = grown.live == branch ? -1 : branch;
	return true;
}

// A 7x7 board around the target showing one real cast with that step active, on test foes without armor.
struct TreeCell { bool hit = false; Field ground = Field::None; int damage = 0; Step arrow{0,0}; };
struct TreeView { TreeCell cells[7][7]; }; // [row][column]

inline TreeView PreviewTree(const Unit& student, const std::string& skill, int branch, int step)
{
	constexpr int CX = 5, CZ = 5;
	TreeView view;
	Battle board{};
	for (int z = 0; z < D; ++z)
		for (int x = 0; x < W; ++x) { board.tiles[z][x].x = x; board.tiles[z][x].z = z; }
	auto place = [&board](Unit u, int x, int z) {
		u.id = static_cast<int>(board.units.size());
		u.x = x; u.z = z;
		u.st = Status{};
		u.alive = true;
		board.units.push_back(u);
	};
	Unit caster = student;
	caster.mp = caster.mpMax = 200;
	caster.hp = caster.hpMax;
	TreeProgress& grown = caster.job.trees[skill];
	grown.own[branch] = step + 1;
	grown.live = branch;
	place(caster, CX - 3, CZ);
	const Resolved shot = board.AbFor(board.units[0], skill);
	if (!shot.lv) return view;
	auto foe = [&](int x, int z) {
		Unit u;
		u.team = Team::Enemy;
		u.hp = u.hpMax = 999;
		u.jump = 3;
		if (Battle::InBounds(x, z) && !board.UnitAt(x, z)) place(u, x, z);
	};
	std::vector<Step> aim;
	if (skill == "chain") aim = {{CX,CZ}, {CX+2,CZ-1}, {CX+1,CZ+2}, {CX-2,CZ+3}, {CX-3,CZ+1}, {CX-1,CZ-3}};
	else if (skill == "fireball") aim = {{CX,CZ}, {CX+1,CZ}, {CX-1,CZ}, {CX,CZ+1}, {CX,CZ-1}};
	else aim = board.FieldFootprint(shot, board.units[0], CX, CZ);
	for (const Step& s : aim) foe(s.x, s.z);
	if (shot.twist.shatter > 0.f) for (Unit& u : board.units) if (u.team == Team::Enemy) u.st.slow = 2;
	auto cell = [&view](int x, int z) -> TreeCell* {
		const int column = x - CX + 3, row = z - CZ + 3;
		return column >= 0 && row >= 0 && column < 7 && row < 7 ? &view.cells[row][column] : nullptr;
	};
	if (!shot.chain) for (const Step& s : board.AoeTiles(shot, CX, CZ)) if (TreeCell* c = cell(s.x, s.z)) c->hit = true;
	const std::vector<int> struck = board.Affected(shot, board.units[0], CX, CZ);
	for (size_t i = 0; i < struck.size(); ++i)
	{
		const Unit& u = board.units[struck[i]];
		if (TreeCell* c = cell(u.x, u.z))
		{
			c->hit = true;
			c->damage = board.CalcHit(shot, board.units[0], u, CX - 3, CZ, static_cast<int>(i)).amount;
		}
	}
	const ActionResult result = board.Perform(board.units[0], shot, CX, CZ);
	for (const Shove& s : result.shoves)
		if (!s.path.empty())
			if (TreeCell* c = cell(s.path.back().x, s.path.back().z))
				c->arrow = {(s.path.back().x > s.from.x) - (s.path.back().x < s.from.x), (s.path.back().z > s.from.z) - (s.path.back().z < s.from.z)};
	for (int row = 0; row < 7; ++row)
		for (int column = 0; column < 7; ++column) view.cells[row][column].ground = board.FieldAt(column + CX - 3, row + CZ - 3);
	return view;
}
}
