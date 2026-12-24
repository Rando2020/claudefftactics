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

// ------------------------------------------------------------------ splat terrain
// A flat, open 12x12 board with every unit parked on the back rows, so each test sets up only what it needs.
static Battle FlatBoard()
{
	Battle b = Battle::Demo();
	for (int z = 0; z < D; ++z)
		for (int x = 0; x < W; ++x)
		{
			Tile& t = b.tiles[z][x];
			t.h = 0;
			t.water = t.blocked = t.tree = t.crystal = false;
			t.field = Field::None;
			t.fieldTurns = t.fieldPower = 0;
		}
	int px = 0, ex = 11;
	for (Unit& u : b.units)
	{
		if (u.team == Team::Player) Put(u, px++, 11);
		else Put(u, ex--, 0);
		u.st = Status();
	}
	return b;
}

static bool Has(const std::vector<Step>& v, int x, int z)
{
	for (const Step& s : v) if (s.x == x && s.z == z) return true;
	return false;
}

static void TestFieldsPainting()
{
	Battle b = FlatBoard();
	Unit& m = U(b, "Seren");
	Put(m, 2, 2);
	const Resolved f = b.AbFor(m, "fireball");
	EXPECT(b.ValidTarget(f, m, 5, 2), "Fireball can target bare ground");
	EXPECT(!b.ValidTarget(b.AbFor(m, "attack"), m, 3, 2), "Attack still needs a target");
	b.tiles[3][5].water = true;
	const int mp0 = m.mp;
	const ActionResult r = b.Perform(m, f, 5, 2);
	EXPECT(r.hits.empty() && m.mp == mp0 - f.mp, "casting at the ground spends MP without hits");
	EXPECT(r.fields.size() == 3, "Fireball skips the water and its sandy shore");
	EXPECT(b.FieldAt(5, 2) == Field::None && b.FieldAt(4, 2) == Field::Fire && b.FieldAt(5, 1) == Field::Fire, "fire on the blast");
	EXPECT(b.FieldAt(5, 3) == Field::None, "open water rejects fire");
	EXPECT(b.tiles[2][4].fieldTurns == FIRE_TURNS && b.tiles[2][4].fieldPower >= 2, "fire has a duration and power");
	for (const FieldChange& c : r.fields) EXPECT(c.before == Field::None && c.after == Field::Fire, "change records before/after");

	// Firebomb leaves a single burning tile
	Unit& g = U(b, "Snik");
	Put(g, 8, 8);
	const ActionResult rb = b.Perform(g, b.AbFor(g, "bomb"), 8, 10);
	EXPECT(rb.fields.size() == 1 && b.FieldAt(8, 10) == Field::Fire && b.tiles[10][8].fieldTurns == BOMB_FIRE_TURNS, "Firebomb burns one tile");

	// Frost can open an otherwise blocked crossing.
	Battle d = Battle::Demo();
	Unit& dm = U(d, "Seren");
	EXPECT(d.ValidTarget(d.AbFor(dm, "frost"), dm, 8, 2), "water accepts frost");
}

static void TestFireDamage()
{
	Battle b = FlatBoard();
	b.Paint(5, 5, Field::Fire, FIRE_TURNS, 6, Team::Player);
	b.Paint(6, 5, Field::Fire, FIRE_TURNS, 6, Team::Player);

	// standing in fire at the start of a turn
	Unit& g = U(b, "Snik");
	Put(g, 5, 5);
	const int hp0 = g.hp;
	const TickResult t = b.TickStatus(g);
	EXPECT(t.fireDamage == 6 && g.hp == hp0 - 6, "fire burns at turn start");
	g.st.protect = 2;
	const TickResult tp = b.TickStatus(g);
	EXPECT(tp.fireDamage == 4, "Protect softens fire (6 -> 4)");
	g.hp = 3;
	g.st.protect = 0;
	EXPECT(b.TickStatus(g).died && !g.alive, "fire can finish a unit");

	// walking through two fire tiles burns once
	Unit& k = U(b, "Aldric");
	Put(k, 4, 5);
	const int khp = k.hp;
	const MoveResult mr = b.MoveUnit(k, b.PathTo(k, 7, 5));
	EXPECT(k.x == 7 && k.z == 5, "walked across");
	EXPECT(mr.fireDamage == 6 && k.hp == khp - 6, "crossing fire burns once per move");

	// with two equally short routes, the path avoids fire
	Battle c = FlatBoard();
	Unit& a = U(c, "Aldric");
	Put(a, 3, 3);
	c.Paint(4, 3, Field::Fire, FIRE_TURNS, 6, Team::Enemy);
	std::vector<Step> p = c.PathTo(a, 4, 4);
	EXPECT(p.size() == 2 && p[0].x == 3 && p[0].z == 4, "route around fire");
	c.Paint(4, 3, Field::None, 0, 0, Team::Enemy);
	c.Paint(3, 4, Field::Fire, FIRE_TURNS, 6, Team::Enemy);
	p = c.PathTo(a, 4, 4);
	EXPECT(p.size() == 2 && p[0].x == 4 && p[0].z == 3, "route around fire, other side");
}

static void TestFieldsExpire()
{
	Battle b = FlatBoard();
	b.Paint(5, 5, Field::Fire, 3, 4, Team::Player);
	EXPECT(b.AgeFields().empty() && b.AgeFields().empty(), "fire lasts its turns");
	EXPECT(b.FieldAt(5, 5) == Field::Fire, "still burning after 2 of 3");
	const std::vector<FieldChange> gone = b.AgeFields();
	EXPECT(gone.size() == 1 && gone[0].before == Field::Fire && gone[0].after == Field::None, "reports what wore off");
	EXPECT(b.FieldAt(5, 5) == Field::None && b.tiles[5][5].fieldPower == 0, "fire burns out");

	// EndTurn is one unit turn
	b.Paint(6, 6, Field::Ice, 1, 0, Team::Player);
	b.EndTurn(U(b, "Aldric"), false, false);
	EXPECT(b.FieldAt(6, 6) == Field::None, "EndTurn ages fields");
}

static void TestCrossings()
{
	Battle b = FlatBoard();
	Unit& m = U(b, "Seren");
	Put(m, 2, 5);
	Tile& lake = b.tiles[5][3];
	lake.water = lake.blocked = true;
	EXPECT(!b.CanIgnite(2, 5) && b.IsShore(2, 5), "sand cannot ignite");
	EXPECT(b.CanIgnite(5, 5), "meadow can ignite");
	b.tiles[5][5].h = 1;
	EXPECT(b.CanIgnite(5, 5), "grass can ignite");
	for (int h : {2, 3, 4})
	{
		b.tiles[5][5].h = h;
		EXPECT(!b.Paint(5, 5, Field::Fire, 2, 3, m.team), "bare earth and stone reject fire");
	}
	EXPECT(!b.Paint(3, 5, Field::Holy, 3, 0, m.team), "no sanctifying open water");
	EXPECT(b.PathTo(m, 3, 5).empty(), "open water blocks entry");
	const auto fr = b.Perform(m, b.AbFor(m, "frost"), 3, 5);
	EXPECT(fr.fields.size() == 1 && !lake.blocked && lake.water, "Frost Lance opens water");
	auto path = b.PathTo(m, 4, 5);
	EXPECT(path.size() == 2 && path[0].x == 3 && path[0].z == 5, "slide across water");
	b.Perform(m, b.AbFor(m, "fireball"), 3, 5);
	EXPECT(lake.blocked && lake.field == Field::None && b.PathTo(m, 3, 5).empty(), "fire returns lake to water");
	b.Paint(3, 5, Field::Ice, 1, 0, m.team);
	b.AgeFields();
	EXPECT(lake.blocked && lake.field == Field::None, "natural thaw restores blocking");
	b.Paint(3, 5, Field::Ice, 4, 0, m.team);
	Put(m, 3, 5);
	b.Paint(3, 5, Field::Fire, 4, 3, m.team);
	b.AgeFields();
	EXPECT(!lake.blocked && lake.field == Field::Ice && lake.fieldTurns == 1, "occupied ice holds");
	b.MoveUnit(m, b.PathTo(m, 2, 5));
	b.AgeFields();
	EXPECT(lake.blocked && lake.field == Field::None, "thaw once vacated");
	Battle open = FlatBoard();
	Unit& archer = U(open, "Seren");
	Put(archer, 1, 5);
	archer.xp["frost"] = 3;
	for (int x = 3; x <= 5; ++x) open.tiles[5][x].blocked = open.tiles[5][x].water = true;
	const auto chain = open.Perform(archer, open.AbFor(archer, "frost"), 3, 5);
	EXPECT(chain.fields.size() == 3 && !open.tiles[5][5].blocked, "piercing lance builds a three-tile crossing");
	EXPECT(!open.CanPaint(4, 5, Field::Holy), "holy cannot erase a water crossing");
	const auto blast = open.Perform(archer, open.AbFor(archer, "fireball"), 4, 5);
	EXPECT(blast.fields.size() == 3 && open.tiles[5][5].blocked && open.tiles[5][3].blocked, "blast melts the full crossing without burning sand");
	Battle stone = FlatBoard();
	Unit& mage = U(stone, "Seren");
	Put(mage, 1, 5);
	for (auto& row : stone.tiles) for (Tile& cell : row) cell.h = 3;
	const auto spell = stone.AbFor(mage, "fireball");
	EXPECT(!stone.ValidTarget(spell, mage, 4, 5), "no empty fire cast on all-rock footprint");
	const int mana = mage.mp;
	stone.Perform(mage, spell, 4, 5);
	EXPECT(mage.mp == mana, "invalid ground cast spends no MP");
	Put(U(stone, "Snik"), 4, 5);
	const auto hit = stone.Perform(mage, spell, 4, 5);
	EXPECT(!hit.hits.empty() && hit.fields.empty(), "fire still hits units on rock without ground fire");
	Battle ridge = Battle::FromStage(Stages()[0], 3);
	EXPECT(ridge.tiles[3][8].bridge && !ridge.tiles[3][8].blocked && !ridge.CanIgnite(8, 3), "safe bridge");
	Unit& seren = U(ridge, "Seren");
	Put(seren, 4, 3);
	seren.xp["frost"] = 3;
	auto crossing = ridge.Perform(seren, ridge.AbFor(seren,"frost"), 9, 3);
	EXPECT(crossing.fields.size() == 3 && !ridge.tiles[3][11].blocked, "Ember Ridge can freeze three stream tiles together");
	Put(seren, 9, 2);
	auto over = ridge.PathTo(seren, 9, 4);
	EXPECT(over.size() == 2 && over.front().z == 3, "the new route crosses the stream");
	Battle mere = Battle::FromStage(Stages()[1], 3);
	EXPECT(mere.tiles[5][5].water && !mere.tiles[5][5].blocked, "lake starts frozen");
	EXPECT(mere.Paint(5, 5, Field::Fire, 3, 2, m.team) && mere.tiles[5][5].blocked, "melt opens water");
	EXPECT(!mere.CanIgnite(0, 5) && !Battle::FromStage(Stages()[2], 3).CanIgnite(3, 2), "snow and paving reject fire");
}

static void TestFieldInteractions()
{
	Battle b = FlatBoard();
	Unit& m = U(b, "Seren");
	Put(m, 2, 5);
	const ActionResult fr = b.Perform(m, b.AbFor(m, "frost"), 6, 5);
	EXPECT(fr.fields.size() == 1 && b.FieldAt(6, 5) == Field::Ice, "Frost Lance freezes its tile");

	// Lv3 frost freezes the tiles it pierces too
	Battle b3 = FlatBoard();
	Unit& m3 = U(b3, "Seren");
	m3.xp["frost"] = 3;
	Put(m3, 2, 5);
	b3.Perform(m3, b3.AbFor(m3, "frost"), 5, 5);
	EXPECT(b3.FieldAt(5, 5) == Field::Ice && b3.FieldAt(6, 5) == Field::Ice && b3.FieldAt(7, 5) == Field::Ice && b3.FieldAt(8, 5) == Field::None,
		"pierce freezes two tiles behind");

	// fire melts ice
	m.mp = m.mpMax;
	const ActionResult melt = b.Perform(m, b.AbFor(m, "fireball"), 6, 5);
	EXPECT(b.FieldAt(6, 5) == Field::None, "fire melts ice");
	bool melted = false;
	for (const FieldChange& c : melt.fields) if (c.x == 6 && c.z == 5 && c.before == Field::Ice && c.after == Field::None) melted = true;
	EXPECT(melted, "melting is reported");
	EXPECT(b.FieldAt(7, 5) == Field::Fire, "the rest of the blast burns");

	// ice puts out fire
	m.mp = m.mpMax;
	b.Perform(m, b.AbFor(m, "frost"), 7, 5);
	EXPECT(b.FieldAt(7, 5) == Field::None, "ice puts out fire");

	// holy ground resists both
	b.Paint(3, 3, Field::Holy, HOLY_TURNS, 5, Team::Player);
	EXPECT(!b.Paint(3, 3, Field::Fire, FIRE_TURNS, 5, Team::Enemy) && b.FieldAt(3, 3) == Field::Holy, "holy ground can't burn");
	EXPECT(!b.Paint(3, 3, Field::Ice, ICE_TURNS, 0, Team::Enemy) && b.FieldAt(3, 3) == Field::Holy, "holy ground can't freeze");
	EXPECT(b.Paint(4, 4, Field::Fire, FIRE_TURNS, 5, Team::Enemy) && b.Paint(4, 4, Field::Holy, HOLY_TURNS, 5, Team::Player) &&
			   b.FieldAt(4, 4) == Field::Holy,
		"consecrating cleanses fire");
}

static void TestIceSlide()
{
	Battle b = FlatBoard();
	Unit& k = U(b, "Aldric"); // Move 4
	Put(k, 0, 5);
	for (int x = 1; x <= 4; ++x) b.Paint(x, 5, Field::Ice, ICE_TURNS, 0, Team::Enemy);

	std::vector<Step> r = b.Reachable(k);
	EXPECT(Has(r, 5, 5), "slides off the end of the ice");
	EXPECT(!Has(r, 2, 5) && !Has(r, 3, 5) && !Has(r, 4, 5), "can't stop mid-slide");
	EXPECT(Has(r, 8, 5), "the slide is free: 8 tiles out with Move 4");
	const std::vector<Step> p = b.PathTo(k, 5, 5);
	EXPECT(p.size() == 5 && p[0].x == 1 && p[4].x == 5, "the path lists every tile slid over");
	const MoveResult mr = b.MoveUnit(k, p);
	EXPECT(mr.slid && k.x == 5 && k.z == 5 && k.fx == 1, "moved by sliding, facing the slide");

	// a unit in the way stops the slide on the ice in front of it
	Battle c = FlatBoard();
	Unit& a = U(c, "Aldric");
	Put(a, 0, 5);
	for (int x = 1; x <= 4; ++x) c.Paint(x, 5, Field::Ice, ICE_TURNS, 0, Team::Enemy);
	Put(U(c, "Lys"), 4, 5);
	r = c.Reachable(a);
	EXPECT(Has(r, 3, 5) && !Has(r, 4, 5), "an ally stops the slide");
	Put(U(c, "Lys"), 0, 11);
	Put(U(c, "Snik"), 4, 5);
	EXPECT(Has(c.Reachable(a), 3, 5), "an enemy stops the slide");
	Put(U(c, "Snik"), 11, 0);

	// so do walls and climbs, but a drop within Jump keeps it going
	c.tiles[5][5].blocked = true;
	EXPECT(Has(c.Reachable(a), 4, 5), "a blocked tile stops the slide at the edge of the ice");
	c.tiles[5][5].blocked = false;
	c.tiles[5][5].h = 1;
	EXPECT(Has(c.Reachable(a), 4, 5), "sliding can't climb: it stops at the foot of the rise");
	for (int x = 0; x <= 4; ++x) c.tiles[5][x].h = 2;
	c.tiles[5][5].h = 0;
	EXPECT(Has(c.Reachable(a), 5, 5), "sliding down a drop within Jump continues");
}

static void TestHolyGround()
{
	Battle b = FlatBoard();
	Unit& l = U(b, "Lys");
	Put(l, 2, 2);
	const ActionResult r = b.Perform(l, b.AbFor(l, "sanctuary"), 2, 4);
	EXPECT(r.fields.size() == 1 && b.FieldAt(2, 4) == Field::Holy && b.tiles[4][2].fieldTeam == Team::Player, "Sanctuary consecrates ground");

	Unit& k = U(b, "Aldric");
	Put(k, 2, 4);
	k.hp = k.hpMax - 20;
	k.st.burn = 2;
	k.st.burnDmg = 6;
	const int hp0 = k.hp;
	const TickResult t = b.TickStatus(k);
	EXPECT(t.cleansed && k.st.burn == 0 && t.burnDamage == 0, "holy ground cleanses Burn before it ticks");
	EXPECT(t.holyHeal == b.tiles[4][2].fieldPower && k.hp == hp0 + t.holyHeal, "holy ground heals its own side");

	Unit& g = U(b, "Snik");
	Put(k, 0, 11);
	Put(g, 2, 4);
	g.hp = g.hpMax - 10;
	const int ghp = g.hp;
	EXPECT(b.TickStatus(g).holyHeal == 0 && g.hp == ghp, "holy ground doesn't heal the other side");
}

static void TestAIAndFields()
{
	// a goblin closing in avoids ending its move in fire
	Battle b = FlatBoard();
	Unit& g = U(b, "Snik"); // Move 4
	Put(g, 5, 0);
	Put(U(b, "Aldric"), 5, 11);
	b.Paint(5, 4, Field::Fire, FIRE_TURNS, 4, Team::Player); // the one spot 7 tiles from the knight
	const AIPlan p = b.PlanAI(g.id);
	EXPECT(p.move && !p.act, "nothing in range, so it advances");
	const Step end = p.path.empty() ? Step{g.x, g.z} : p.path.back();
	EXPECT(b.FieldAt(end.x, end.z) != Field::Fire, "AI doesn't stop in fire");
	bool crossed = false;
	for (const Step& s : p.path) if (b.FieldAt(s.x, s.z) == Field::Fire) crossed = true;
	EXPECT(!crossed, "AI doesn't walk through fire when it doesn't have to");
}

static int SimulateBattle(uint32_t seed, Team* winner, std::set<std::string>* used, int* painted = nullptr, int* slides = nullptr, const Stage* stage = nullptr)
{
	Battle b = stage ? Battle::FromStage(*stage, seed) : Battle::Demo(seed);
	int turns = 0;
	while (!b.Over(winner) && turns < 400)
	{
		const int idx = b.NextTurn();
		Unit& u = b.units[idx];
		b.BeginTurn(u);
		b.TickStatus(u);
		if (!u.alive) continue;
		AIPlan p = b.PlanAI(idx); // both sides use the AI in the simulation
		if (p.move)
		{
			const MoveResult mr = b.MoveUnit(u, p.path);
			if (slides && mr.slid) ++*slides;
		}
		if (p.act && u.alive)
		{
			const Resolved ab = b.AbFor(u, p.abilityId);
			const ActionResult r = b.Perform(u, ab, p.tx, p.tz);
			if (used) used->insert(p.abilityId);
			if (painted) *painted += static_cast<int>(r.fields.size());
		}
		b.EndTurn(u, p.move, p.act);
		++turns;
	}
	return turns;
}

static void TestSimulations()
{
	int p = 0, e = 0, maxTurns = 0, painted = 0, slides = 0;
	std::set<std::string> used;
	for (uint32_t seed = 1; seed <= 200; ++seed)
	{
		Team w = Team::Player;
		const int t = SimulateBattle(seed, &w, &used, &painted, &slides);
		maxTurns = std::max(maxTurns, t);
		EXPECT(t < 400, "battle finishes");
		(w == Team::Player ? p : e)++;
	}
	std::printf("200 AI-vs-AI battles: player wins %d, enemy wins %d, longest %d turns\n", p, e, maxTurns);
	std::printf("abilities used:");
	for (const std::string& s : used) std::printf(" %s", s.c_str());
	std::printf("\n");
	EXPECT(used.size() >= 8, "AI uses a wide range of abilities");
	std::printf("splat terrain: %d tiles painted, %d moves slid on ice\n", painted, slides);
	EXPECT(painted > 0, "battles leave splat terrain");
}

static void TestStages()
{
	const std::vector<Stage>& st = Stages();
	EXPECT(st.size() == 3, "three battles in the slice");
	for (const Stage& s : st)
	{
		Battle b = Battle::FromStage(s, 7);
		std::set<int> spots;
		int players = 0, enemies = 0;
		for (const Unit& u : b.units)
		{
			const Tile* t = b.TileAt(u.x, u.z);
			EXPECT(t && !t->blocked, "units start on open ground");
			EXPECT(spots.insert(Battle::Key(u.x, u.z)).second, "one unit per tile");
			EXPECT(!b.Reachable(u).empty(), "every unit can move at the start");
			(u.team == Team::Player ? players : enemies)++;
		}
		EXPECT(players == 3 && enemies >= 3, "a full party against a band");
		for (int z = 0; z < D; ++z)
			for (int x = 0; x < W; ++x)
			{
				const char c = s.map[z][x];
				EXPECT(c == 'w' || c == 'b' || (c >= '0' && c <= '9'), "map rows use heights, bridges and water");
			}
		int painted = 0;
		for (int z = 0; z < D; ++z)
			for (int x = 0; x < W; ++x) painted += b.tiles[z][x].field != Field::None;
		EXPECT(painted == static_cast<int>(s.paint.size()), "stage terrain is painted on the board");
		EXPECT(!s.intro.empty() && !s.outro.empty(), "every battle has a story beat");
	}
	// each chapter shows off its own terrain trick
	auto Count = [](const Battle& b, Field f) { int n = 0; for (int z = 0; z < D; ++z) for (int x = 0; x < W; ++x) n += b.tiles[z][x].field == f; return n; };
	EXPECT(Count(Battle::FromStage(st[0], 1), Field::Fire) > 0, "Ember Ridge starts with burning ground");
	EXPECT(Count(Battle::FromStage(st[1], 1), Field::Ice) > 20, "the Frozen Mere is a sheet of ice");
	EXPECT(Count(Battle::FromStage(st[2], 1), Field::Holy) > 0, "the chapel altar is consecrated");
	// the enemy's altar belongs to them, and Sanctuary can take it back
	Battle ch = Battle::FromStage(st[2], 3);
	EXPECT(ch.tiles[8][5].fieldTeam == Team::Enemy, "altar blesses the enemy");
	EXPECT(ch.Paint(5, 8, Field::Holy, HOLY_TURNS, 4, Team::Player), "Sanctuary can reconsecrate the altar");
	EXPECT(ch.tiles[8][5].fieldTeam == Team::Player, "and it then blesses the party");
	EXPECT(!ch.Paint(6, 8, Field::Fire, FIRE_TURNS, 4, Team::Player), "fire can't burn the altar");
	// lasting terrain doesn't wear off during a battle
	Battle mere = Battle::FromStage(st[1], 2);
	for (int i = 0; i < 300; ++i) mere.AgeFields();
	EXPECT(Count(mere, Field::Ice) > 20, "the lake stays frozen");

	// spell levels carry from one battle to the next
	Battle a = Battle::FromStage(st[0], 4);
	U(a, "Seren").xp["fireball"] = 3;
	const PartyXP xp = a.CollectXP();
	EXPECT(xp.count("Seren") && xp.at("Seren").at("fireball") == 3, "party experience is collected");
	EXPECT(!xp.count("Snik"), "enemy experience is not");
	Battle next = Battle::FromStage(st[1], 4, &xp);
	EXPECT(next.SpellLv(U(next, "Seren"), "fireball") == 3, "Seren keeps Fireball Lv 3");
	EXPECT(next.SpellLv(U(next, "Vael"), "fireball") == 1, "enemies don't get the party's levels");

	// every chapter plays to an end; print how often the AI-driven party wins as a rough difficulty curve
	for (const Stage& s : st)
	{
		int p = 0, maxTurns = 0;
		std::set<std::string> used;
		for (uint32_t seed = 1; seed <= 100; ++seed)
		{
			Team w = Team::Player;
			const int t = SimulateBattle(seed, &w, &used, nullptr, nullptr, &s);
			maxTurns = std::max(maxTurns, t);
			EXPECT(t < 400, "chapter battle finishes");
			p += w == Team::Player;
		}
		std::printf("%-14s AI party wins %3d/100, longest %d turns\n", s.title, p, maxTurns);
	}
}

int main()
{
	TestMap();
	TestMovement();
	TestCombatMath();
	TestAbilities();
	TestStatusesAndTurns();
	TestFieldsPainting();
	TestCrossings();
	TestFireDamage();
	TestFieldsExpire();
	TestFieldInteractions();
	TestIceSlide();
	TestHolyGround();
	TestAIAndFields();
	TestSimulations();
	TestStages();
	std::printf("%d passed, %d failed\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
