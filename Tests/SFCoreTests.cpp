// Standalone tests for the Splatfall rules. Build: see Tests/README.md (g++ or MSVC, no Unreal needed).
#include "../Source/Splatfall/Core/SFCore.h"

#include <cstdio>
#include <set>

static int g_fail = 0, g_pass = 0;
#define EXPECT(cond, msg)                                                       \
	do {                                                                        \
		if (cond) ++g_pass;                                                     \
		else { ++g_fail; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, msg); } \
	} while (0)

using namespace sf;

static Unit& U(Battle& b, const char* name)
{
	for (Unit& u : b.units) if (u.name == name) return u;
	return b.units[0];
}
static void Put(Unit& u, int x, int z) { u.x = x; u.z = z; }

static void TestMap()
{
	Battle b = Battle::Demo();
	EXPECT(b.tiles[2][8].water && b.tiles[2][8].blocked, "water tile is blocked");
	EXPECT(b.tiles[6][0].tree && b.tiles[6][0].blocked, "tree tile is blocked");
	EXPECT(b.tiles[1][3].h == 3, "height parse");
	EXPECT(b.units.size() == 7, "roster size");
}

static void TestMovement()
{
	Battle b = Battle::Demo();
	Unit& k = U(b, "Aldric");
	const std::vector<Step> r = b.Reachable(k);
	bool water = false, tooFar = false;
	for (const Step& s : r)
	{
		if (b.tiles[s.z][s.x].blocked) water = true;
		if (Battle::Manh(s.x, s.z, k.x, k.z) > k.move) tooFar = true;
	}
	EXPECT(!water, "never stops on blocked tiles");
	EXPECT(!tooFar, "respects Move");
	EXPECT(!r.empty(), "has somewhere to go");
	// the mage (jump 2) cannot climb a 3-level cliff in one step
	Battle b2 = Battle::Demo();
	Unit& m = U(b2, "Seren");
	Put(m, 0, 3); // h0, next to (0,2) h1 -> fine; check a cliff: (2,3) h1 -> (3,2) is diagonal, use direct neighbor test
	b2.tiles[3][1].h = 4; // every neighbour is at height 0 or 1, so a jump of 2 cannot reach it
	bool climbed = false;
	for (const Step& s : b2.Reachable(m)) if (s.x == 1 && s.z == 3) climbed = true;
	EXPECT(!climbed, "jump limit blocks a 3-level climb");
	// enemies block passage, allies don't
	Battle b3 = Battle::Demo();
	Unit& kk = U(b3, "Aldric");
	Put(U(b3, "Snik"), 4, 5);
	const std::vector<Step> path = b3.PathTo(kk, 4, 6);
	bool through = false;
	for (const Step& s : path) if (s.x == 4 && s.z == 5) through = true;
	EXPECT(!through, "cannot walk through an enemy");
}

static void TestCombatMath()
{
	Battle b = Battle::Demo();
	Unit& k = U(b, "Aldric");
	Unit& g = U(b, "Snik");
	Put(k, 4, 5); Put(g, 4, 6);
	const Resolved atk = b.AbFor(k, "attack");
	g.fx = 0; g.fz = -1; // facing the knight
	const Calc front = b.CalcHit(atk, k, g, k.x, k.z, 0);
	g.fz = 1; // facing away
	const Calc back = b.CalcHit(atk, k, g, k.x, k.z, 0);
	EXPECT(front.dir == "front" && back.dir == "back", "facing direction");
	EXPECT(back.amount > front.amount && back.hit > front.hit, "back hits harder and more often");
	g.st.protect = 2;
	const Calc prot = b.CalcHit(atk, k, g, k.x, k.z, 0);
	EXPECT(prot.amount < back.amount, "Protect reduces damage");
	// height bonus
	g.st.protect = 0;
	b.tiles[5][4].h = 2; b.tiles[6][4].h = 0;
	const Calc high = b.CalcHit(atk, k, g, k.x, k.z, 0);
	EXPECT(high.amount > back.amount, "attacking from above hits harder");
}

static void TestAbilities()
{
	Battle b = Battle::Demo();
	Unit& m = U(b, "Seren");
	EXPECT(b.AbFor(m, "fireball").lv == 1, "starts at Lv1");
	m.xp["fireball"] = 1;
	EXPECT(b.AbFor(m, "fireball").lv == 2 && b.AbFor(m, "fireball").burn == 2, "Lv2 after one use, adds burn");
	m.xp["fireball"] = 3;
	Resolved f3 = b.AbFor(m, "fireball");
	EXPECT(f3.lv == 3 && f3.aoe == 2, "Lv3 widens the blast");
	m.mp = 12;
	Resolved low = b.AbFor(m, "fireball");
	EXPECT(low.lv == 1 && low.maxLv == 3, "falls back to an affordable level");
	m.mp = 48;

	// line skill hits everything in its path
	Unit& k = U(b, "Aldric");
	Put(k, 4, 4); Put(U(b, "Snik"), 4, 6); Put(U(b, "Grub"), 4, 7);
	const Resolved sw = b.AbFor(k, "shockwave");
	EXPECT(b.Affected(sw, k, 4, 8).size() == 2, "Shockwave hits all in line");
	bool diag = false;
	for (const Step& s : b.RangeTiles(sw, 4, 4)) if (s.x != 4 && s.z != 4) diag = true;
	EXPECT(!diag, "Shockwave only targets straight lines");

	// pierce
	m.xp["frost"] = 3;
	Put(m, 4, 2);
	const Resolved fr = b.AbFor(m, "frost");
	EXPECT(fr.pierce == 2 && b.Affected(fr, m, 4, 6).size() == 2, "Frost Lv3 pierces");

	// chain jumps to the same side only
	const Resolved ch = b.AbFor(m, "chain");
	for (int id : b.Affected(ch, m, 4, 6)) EXPECT(b.units[id].team == Team::Enemy, "chain stays on the target's side");

	// leap targets only empty tiles, never hits the caster
	const Resolved lp = b.AbFor(k, "leap");
	for (const Step& s : b.RangeTiles(lp, k.x, k.z)) EXPECT(!b.UnitAt(s.x, s.z) && !b.tiles[s.z][s.x].blocked, "leap lands on empty tiles");
	EXPECT(b.ValidTarget(lp, k, 5, 6) || b.tiles[6][5].blocked, "leap target validity");
	for (int id : b.Affected(lp, k, 3, 6)) EXPECT(id != k.id, "leap never hits the caster");

	// slam excludes self
	Unit& o = U(b, "Morg");
	const Resolved sl = b.AbFor(o, "slam");
	for (int id : b.Affected(sl, o, o.x, o.z)) EXPECT(id != o.id, "slam never hits the ogre");
}

static void TestStatusesAndTurns()
{
	Battle b = Battle::Demo();
	Unit& g = U(b, "Snik");
	g.st.burn = 2; g.st.burnDmg = 5;
	const int hp0 = g.hp;
	TickResult t1 = b.TickStatus(g);
	EXPECT(t1.burnDamage == 5 && g.hp == hp0 - 5, "burn ticks");
	b.TickStatus(g);
	EXPECT(g.st.burn == 0, "burn expires");
	g.st.slow = 2;
	EXPECT(Battle::EffSpd(g) == 5, "slow halves speed (9 -> 5)");
	// CT order: goblins (speed 9) act first from the starting CT
	Battle c = Battle::Demo();
	const int first = c.NextTurn();
	EXPECT(c.units[first].cls == "goblin", "fastest unit acts first");
	const std::vector<int> order = c.PredictOrder(first, 8);
	EXPECT(order.size() == 8 && order[0] == first, "order prediction");
	// level up through Perform
	Battle d = Battle::Demo();
	Unit& m = U(d, "Seren");
	Put(U(d, "Snik"), 4, 3);
	const ActionResult r = d.Perform(m, d.AbFor(m, "frost"), 4, 3);
	EXPECT(!r.hits.empty() && r.leveledUp && r.newLevel == 2, "first use levels a spell to Lv2");
	EXPECT(m.mp == 48 - 7, "MP spent");
}

static int SimulateBattle(uint32_t seed, Team* winner, std::set<std::string>* used)
{
	Battle b = Battle::Demo(seed);
	int turns = 0;
	while (!b.Over(winner) && turns < 400)
	{
		const int idx = b.NextTurn();
		Unit& u = b.units[idx];
		b.BeginTurn(u);
		b.TickStatus(u);
		if (!u.alive) continue;
		AIPlan p = b.PlanAI(idx); // both sides use the AI in the simulation
		if (p.move) b.MoveUnit(u, p.path);
		if (p.act)
		{
			const Resolved ab = b.AbFor(u, p.abilityId);
			b.Perform(u, ab, p.tx, p.tz);
			if (used) used->insert(p.abilityId);
		}
		b.EndTurn(u, p.move, p.act);
		++turns;
	}
	return turns;
}

static void TestSimulations()
{
	int p = 0, e = 0, maxTurns = 0;
	std::set<std::string> used;
	for (uint32_t seed = 1; seed <= 200; ++seed)
	{
		Team w = Team::Player;
		const int t = SimulateBattle(seed, &w, &used);
		maxTurns = std::max(maxTurns, t);
		EXPECT(t < 400, "battle finishes");
		(w == Team::Player ? p : e)++;
	}
	std::printf("200 AI-vs-AI battles: player wins %d, enemy wins %d, longest %d turns\n", p, e, maxTurns);
	std::printf("abilities used:");
	for (const std::string& s : used) std::printf(" %s", s.c_str());
	std::printf("\n");
	EXPECT(used.size() >= 8, "AI uses a wide range of abilities");
}

int main()
{
	TestMap();
	TestMovement();
	TestCombatMath();
	TestAbilities();
	TestStatusesAndTurns();
	TestSimulations();
	std::printf("%d passed, %d failed\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
