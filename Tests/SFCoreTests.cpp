// Standalone tests for the Splatfall rules. Build: see Tests/README.md (g++ or MSVC, no Unreal needed).
#include "../Source/Splatfall/Core/SFCore.h"
#include "../Source/Splatfall/Core/SFTree.h"
#include "../Source/Splatfall/SFSpellStyle.h"

#include "../Source/Splatfall/SFVariation.h"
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

static void TestSkillTags()
{
	EXPECT(SkillTags("fireball") == (TagDamage | TagFire), "Fireball is damage and fire");
	EXPECT(SkillTags("icewall") == (TagUtility | TagFrost), "Ice Wall is utility and frost");
	EXPECT(SkillTags("firewall") == (TagDamage | TagUtility | TagFire), "Fire Wall hurts and controls");
	EXPECT((SkillTags("tempest") & (TagFrost | TagLightning)) == (TagFrost | TagLightning), "Tempest is two elements");
	EXPECT(SkillTags("mend") == TagHealing, "Mend heals");
	EXPECT(SkillTags("haste") == (TagUtility | TagTime) && (SkillTags("gravwell") & TagTime), "time magic has its own tag");
	EXPECT(SkillTags("nothing") == 0, "an unknown skill has no tags");
	int named = 0;
	for (const TagName& entry : SkillTagNames()) named |= entry.tag;
	for (const auto& entry : Abilities())
	{
		const int tags = SkillTags(entry.first);
		EXPECT((tags & (TagDamage | TagHealing | TagUtility)) != 0, "every skill has a role");
		EXPECT((tags & ~named) == 0, "every tag has a name to filter by");
	}
}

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
	EXPECT(!b.Learn(m, "fireball"), "no free upgrade");
	m.job.jp = 80;
	EXPECT(!b.Learn(m, "renewal"), "wrong job");
	EXPECT(b.Learn(m, "fireball") && m.job.jp == 50, "buy rank II");
	EXPECT(b.AbFor(m, "fireball").lv == 2 && b.AbFor(m, "fireball").burn == 2, "Lv2 after purchase, adds burn");
	EXPECT(b.Learn(m, "fireball") && m.job.jp == 0, "buy rank III");
	EXPECT(b.AbFor(m, "fireball", 1).mp == 10 && b.AbFor(m, "fireball", 2).burn == 2, "lower ranks remain selectable");
	m.job.jp = 100;
	EXPECT(!b.Learn(m, "fireball") && m.job.jp == 100, "max rank cannot be rebought");
	for (const char* id : {"cinder", "rime", "fulgur"})
	{
		EXPECT(!b.AbFor(m, id).lv && b.Learn(m, id), "unlock alternate spell");
		EXPECT(b.LearnCost(m,id)==30 && b.AbFor(m, id).lv == 1, "unlock before rank II");
	}
	EXPECT(m.job.jp == 40 && b.AbFor(m,"cinder").burn == 3 && b.AbFor(m,"rime").slow == 2 && b.AbFor(m,"fulgur").range == 7, "variant costs and effects");
	Resolved f3 = b.AbFor(m, "fireball");
	EXPECT(f3.lv == 3 && f3.aoe == 1 && f3.burn == 3, "Lv3 strengthens unit burn without widening the square");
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
	m.job.learned["frost"] = 3;
	Put(m, 4, 2);
	const Resolved fr = b.AbFor(m, "frost");
	EXPECT(fr.pierce == 2 && b.Affected(fr, m, 4, 6).size() == 2, "Frost Lv3 pierces");

	// chain jumps to the same side only
	const Resolved ch = b.AbFor(m, "chain");
	for (int id : b.Affected(ch, m, 4, 6)) EXPECT(b.units[id].team == Team::Enemy, "chain stays on the target's side");

	const auto arcs = b.Perform(m, ch, 4, 6);
	EXPECT(arcs.hits.size() >= 2 && arcs.jpEarned == 10 && m.job.jp == 50, "multiple targets earn one reward");
	EXPECT(b.AbFor(m, "fulgur").chain == 0 && b.AbFor(m, "cinder").aoe == 0, "single-target alternatives");

	m.job.jp = 60;
	EXPECT(b.Learn(m,"flare") && b.Learn(m,"whiteout") && b.Learn(m,"staticarc"), "three control spells");
	const auto ring = b.AbFor(m,"flare");
	EXPECT(ring.noSelf && ring.aoe == 1 && ring.burn == 1, "ring protects caster");
	EXPECT(b.AbFor(m,"whiteout").aoe == 1 && b.AbFor(m,"whiteout").slow == 1, "area slow");
	EXPECT(b.AbFor(m,"staticarc").chain == 1 && b.AbFor(m,"staticarc").slow == 1, "two-target slow");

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
	// Award JP through Perform
	Battle d = Battle::Demo();
	Unit& m = U(d, "Seren");
	Put(U(d, "Snik"), 4, 3);
	const ActionResult r = d.Perform(m, d.AbFor(m, "frost"), 4, 3);
	EXPECT(!r.hits.empty() && r.jpEarned == 10 && m.job.jp == 10 && d.SpellLv(m,"frost") == 1, "skill earns JP without leveling");
	EXPECT(m.mp == 48 - 7, "MP spent");
	Put(U(d, "Grub"), 4, 2);
	Put(m, 4, 1);
	EXPECT(!d.Perform(m, d.AbFor(m,"attack"), 4,2).hits.empty(), "basic attack connects");
	EXPECT(m.job.jp == 20, "landed basic attack earns JP");
	EXPECT(d.Perform(m,d.AbFor(m,"rime"),4,2).hits.empty() && m.job.jp == 20, "locked cast rejected");
	EXPECT(d.Perform(m,d.AbFor(m,"chain"),0,0).jpEarned == 0, "empty cast earns no JP");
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
			t.water = t.blocked = t.tree = t.crystal = t.bridge = false;
			t.grass = true;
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

static void TestResonance()
{
	// The pair opens the skill, and it has to be bought.
	{
		Battle b = Battle::FromStage(Stages()[0], 5);
		Unit& rowan = U(b,"Rowan");
		EXPECT(std::count(rowan.spells.begin(),rowan.spells.end(),"wildshot") == 1 && b.SpellLv(rowan,"wildshot") == 0, "Rowan's pair offers Wildshot, not learned");
		rowan.job.jp = RESONANCE_JP - 1;
		EXPECT(!b.Learn(rowan,"wildshot"), "too little JP");
		rowan.job.jp = RESONANCE_JP;
		EXPECT(b.Learn(rowan,"wildshot") && !rowan.job.jp && b.SpellLv(rowan,"wildshot") == 1 && !b.LearnCost(rowan,"wildshot"), "bought once");
		Unit& lys = U(b,"Lys");
		PartyGear bag;
		EXPECT(!std::count(lys.spells.begin(),lys.spells.end(),"rewind"), "no Time Mage, no Rewind");
		const auto rows = Training(b,lys,3);
		for (size_t i = 0; i < rows.size(); ++i) if (rows[i].id == "chrono") Train(b,lys,bag,3,static_cast<int>(i));
		EXPECT(std::count(lys.spells.begin(),lys.spells.end(),"rewind") == 1, "White Mage with Time Mage offers Rewind");
		Unit orin = lys;
		orin.cls = "chrono";
		EXPECT(Pairings()[1].Open("chrono","cleric") && !Pairings()[1].Open("chrono","shaper"), "either way round");
	}
	// Wildshot takes on the last ground it crosses.
	for (Field ground : {Field::None,Field::Fire,Field::Ice,Field::Wet})
	{
		Battle b = FlatBoard();
		Unit& archer = U(b,"Seren");
		Unit& foe = U(b,"Snik");
		archer.job.learned["wildshot"] = 1;
		Put(archer,1,5); Put(foe,5,5);
		archer.mp = archer.mpMax = 100; foe.hp = foe.hpMax = 500;
		if (ground != Field::None) b.Paint(3,5,ground,9,3,archer.team);
		Resolved shot = b.AbFor(archer,"wildshot");
		shot.hitMin = 100;
		EXPECT(b.ArrowCharge(archer,5,5) == ground, "charge read from the flight path");
		const ActionResult r = b.Perform(archer,shot,5,5);
		EXPECT(r.hits.size() == 1 && r.hits[0].amount > 0 && foe.hp < 500, "the arrow hits");
		const bool thrown = ground == Field::Fire || ground == Field::Wet;
		EXPECT(foe.x == (thrown ? 6 : 5) && r.shoves.size() == (thrown ? 1u : 0u), "fire and water throw the target one tile");
		EXPECT((foe.st.burn > 0) == (ground == Field::Fire) && (foe.st.slow > 0) == (ground == Field::Ice) && (foe.st.broken > 0) == (ground == Field::None), "each charge leaves its own mark");
		if (ground == Field::None) EXPECT(b.tiles[5][5].rubble > 0 && b.tiles[4][5].rubble > 0, "plain earth leaves rubble");
		else EXPECT(b.FieldAt(5,5) == ground && b.FieldAt(5,4) == ground, "the landing changes the ground");
	}
	{
		Battle b = FlatBoard();
		Unit& archer = U(b,"Seren");
		Unit& ally = U(b,"Lys");
		archer.job.learned["wildshot"] = 1;
		Put(archer,1,5); Put(ally,5,5);
		const Resolved shot = b.AbFor(archer,"wildshot");
		EXPECT(!b.ValidTarget(shot,archer,5,5) && b.ValidTarget(shot,archer,4,5) && !b.ValidTarget(shot,archer,2,5), "not at an ally, the ground is fine, not too close");
		const int mp = archer.mp;
		const ActionResult r = b.Perform(archer,shot,4,5);
		EXPECT(r.hits.empty() && archer.mp == mp - shot.mp && b.tiles[5][4].rubble > 0, "a shot into the ground still changes it");
	}
	// Rewind: place, HP, a clean slate, and a ward that runs out.
	{
		Battle b = FlatBoard();
		Unit& lys = U(b,"Lys");
		Unit& seren = U(b,"Seren");
		Unit& foe = U(b,"Snik");
		lys.job.learned["rewind"] = 1;
		lys.mp = lys.mpMax = 100;
		Put(lys,4,4); Put(seren,2,2); Put(foe,10,10);
		seren.hp = 20;
		b.BeginTurn(seren);
		Put(seren,5,5);
		seren.hp = 6;
		seren.st.burn = 2; seren.st.burnDmg = 3; seren.st.slow = 2; seren.st.paralyzed = 1;
		const Resolved spell = b.AbFor(lys,"rewind");
		EXPECT(!b.ValidTarget(spell,lys,4,4) && !b.ValidTarget(spell,lys,5,4), "an ally other than the caster");
		const ActionResult r = b.Perform(lys,spell,5,5);
		EXPECT(r.hits.size() == 1 && r.hits[0].amount == 14 && seren.hp == 20, "HP goes back");
		EXPECT(seren.x == 2 && seren.z == 2 && r.shoves.size() == 1, "place goes back");
		EXPECT(!seren.st.burn && !seren.st.slow && !seren.st.paralyzed && seren.st.warded == 2, "statuses cleared, ward up");
		EXPECT(!Battle::ApplySlow(seren,2) && !b.Shock(seren) && !seren.st.slow && !seren.st.numb, "the ward blocks new ones");
		b.TickStatus(seren); b.TickStatus(seren);
		EXPECT(!seren.st.warded && Battle::ApplySlow(seren,2), "it wears off after two turns");
		// Healthier than before, and someone on the old tile: nothing is taken away.
		seren.hp = 25;
		Put(seren,5,5); Put(foe,2,2);
		b.Perform(lys,b.AbFor(lys,"rewind"),5,5);
		EXPECT(seren.hp == 25 && seren.x == 5 && seren.z == 5 && !seren.st.slow, "never lowers HP, stays put when the tile is taken");
	}
}

static bool Has(const std::vector<Step>& v, int x, int z)
{
	for (const Step& s : v) if (s.x == x && s.z == z) return true;
	return false;
}

static void TestWhiteMagic()
{
	Battle b = FlatBoard();
	auto& lys = U(b,"Lys");
	auto& ally = U(b,"Aldric");
	auto& foe = U(b,"Snik");
	Put(lys,2,5); Put(ally,4,5); Put(foe,5,5);
	lys.mp = lys.mpMax = 150;
	lys.job.learned["sunthread"] = 1;
	ally.hp = 5;
	foe.hp = foe.hpMax = 150;
	auto ignite = [&](int x) { EXPECT(b.Paint(x,5,Field::Fire,2,3,foe.team),"fixture fire"); };
	ignite(4); ignite(5);
	auto heal = b.Perform(lys,b.AbFor(lys,"renewal"),4,5);
	EXPECT(ally.hp>5 && heal.fields.size()==1 && b.FieldAt(4,5)==Field::None,"renewal heals and quenches allied ground");
	EXPECT(b.FieldAt(5,5)==Field::Fire,"renewal leaves enemy ground burning");
	auto hit = b.Perform(lys,b.AbFor(lys,"sunlance"),5,5);
	EXPECT(foe.hp<150 && hit.fields.size()==1 && b.FieldAt(5,5)==Field::Holy,"light converts fire on hit");
	b.EndTurn(lys,false,true);
	EXPECT(b.tiles[5][5].fieldTurns==HOLY_TURNS,"new blessing survives caster turn");
	for (int i=0;i<HOLY_TURNS;++i) b.AgeFields();
	EXPECT(b.FieldAt(5,5)==Field::None,"temporary blessing expires");
	b.Perform(lys,b.AbFor(lys,"sunlance"),5,5);
	EXPECT(b.FieldAt(5,5)==Field::None,"no consecration without fire");
	const auto thread = b.AbFor(lys,"sunthread");
	for (int i=0; i<4; ++i)
	{
		ally.st.barrier=0;
		ally.st.burn=i&1;
		if (i&2) ignite(4);
		b.Perform(lys,thread,4,5);
		EXPECT(ally.st.barrier==(i ? 8 : 4) && !ally.st.burn && b.FieldAt(4,5)==Field::None,"thread consumes either or both fires once");
	}
	b.Paint(4,5,Field::Holy,LASTING,3,lys.team);
	b.Perform(lys,b.AbFor(lys,"sanctuary"),4,5);
	EXPECT(ally.st.protect && b.tiles[5][4].fieldTurns==LASTING,"sanctuary preserves permanent holy tiles");
}

static void TestStormSpells()
{
	Battle b = FlatBoard();
	Unit& m = U(b,"Seren");
	Unit& a = U(b,"Snik");
	Unit& c = U(b,"Grub");
	Unit& d = U(b,"Morg");
	Put(m,1,5); Put(a,3,5); Put(c,8,5); Put(d,8,9);
	m.job.learned["frost"] = 3;
	const auto chain = b.AbFor(m,"chain",1);
	EXPECT(b.Affected(chain,m,3,5).size()==1,"dry lightning stops after three tiles");
	b.tiles[5][3].bridge = true;
	EXPECT(b.Affected(chain,m,3,5)==std::vector<int>({a.id,c.id}),"bridge extends only its own outgoing hop");
	b.tiles[5][3].bridge = false;
	b.Paint(8,5,Field::Ice,ICE_TURNS,0,m.team);
	EXPECT(b.Affected(chain,m,3,5).size()==1,"ice on the destination does not extend a dry jump");
	a.hp = a.hpMax = 200;
	EXPECT(b.Paint(5,5,Field::Fire,FIRE_TURNS,4,m.team),"ignite before placing adjacent water");
	b.tiles[5][4].water = b.tiles[5][4].blocked = true;
	const auto lance = b.AbFor(m,"frost",3);
	EXPECT(b.FieldFootprint(lance,m,3,5).size()==3 && b.FieldFootprint(lance,m,W-1,5).size()==1,"frost line clips at board edge");
	const auto frost = b.Perform(m,lance,3,5);
	EXPECT(frost.fields.size()==3 && b.FieldAt(5,5)==Field::None && !b.tiles[5][4].blocked,"lance freezes water and extinguishes fire");
	b.EndTurn(m,false,true);
	EXPECT(b.tiles[5][4].fieldTurns==ICE_TURNS,"caster does not consume crossing duration");
	EXPECT(b.Affected(chain,m,3,5)==std::vector<int>({a.id,c.id,d.id}),"two icy relays link three enemies in order");
	auto variant = chain;
	variant.id="thundercrown";
	EXPECT(b.Affected(variant,m,3,5).size()==1,"other lightning abilities retain their reach");
	const auto bolts = b.Perform(m,chain,3,5);
	EXPECT(bolts.hits.size()==3 && a.st.charged==2 && c.st.charged==2 && d.st.charged==2,"all three relay strikes charge their targets");
	b.Paint(3,5,Field::Fire,2,1,m.team);
	EXPECT(b.Affected(chain,m,3,5).size()==1,"melting the source removes the relay");
	b.Paint(7,7,Field::Ice,LASTING,0,m.team);
	for (int turn=0; turn<ICE_TURNS; ++turn) b.AgeFields();
	EXPECT(b.tiles[5][4].blocked && b.FieldAt(4,5)==Field::None,"empty crossing thaws after twelve full turns");
	EXPECT(b.tiles[7][7].fieldTurns==LASTING,"permanent ice does not count down");
}

static void TestFireballSquare()
{
	for (int rank = 1; rank <= 3; ++rank)
	{
		Battle b = FlatBoard();
		Unit& mage = U(b, "Seren");
		Unit& foe = U(b, "Snik");
		Put(mage, 2, 5);
		Put(foe, 6, 6);
		mage.job.learned["fireball"] = rank;
		const auto spell = b.AbFor(mage, "fireball", rank);
		EXPECT(spell.lv == rank && b.AoeTiles(spell, 5, 5).size() == 9, "all ranks cover nine tiles");
		EXPECT(b.AoeTiles(spell, 0, 5).size() == 6 && b.AoeTiles(spell, W-1, D-1).size() == 4, "square clips at edges");
		EXPECT(b.AoeTiles(spell, -1, 0).empty(), "invalid center has no area");
		const auto targets = b.Affected(spell, mage, 5, 5);
		EXPECT(targets.size() == 1 && targets.front() == foe.id, "diagonal unit is targeted once");
		auto result = b.Perform(mage, spell, 5, 5);
		EXPECT(result.hits.size() == 1 && result.fields.size() == 9, "square resolves all nine cells");
		const Tile& tile = b.tiles[6][6];
		EXPECT(tile.fireball && tile.fieldTurns == 2 && b.FieldAt(7,5) == Field::None, "exact fire boundary");
		b.EndTurn(mage, false, true);
		EXPECT(tile.fieldTurns == 2, "casting does not consume the first burn turn");
		b.EndTurn(foe, false, false);
		EXPECT(tile.fieldTurns == 1, "one unit turn remains");
		b.EndTurn(mage, false, false);
		EXPECT(tile.field == Field::None && !tile.fireball, "second full turn clears marker and fire");
	}
}

static void TestFieldsPainting()
{
	{
		Battle board = FlatBoard();
		Unit& caster = U(board, "Seren");
		Put(caster, 2, 5);
		const auto spell = board.AbFor(caster, "fireball");
		board.Perform(caster, spell, 5, 5);
		board.AgeFields();
		board.Perform(caster, spell, 6, 5);
		EXPECT(board.tiles[5][4].fieldTurns == 1 && board.tiles[5][5].fieldTurns == 2, "only overlapping tiles refresh");
		board.EndTurn(caster, false, true);
		EXPECT(board.FieldAt(4,5) == Field::None && board.tiles[5][5].fieldTurns == 2, "old and new footprints age independently");
		board.Paint(5,5,Field::Ice,ICE_TURNS,0,Team::Enemy);
		EXPECT(!board.tiles[5][5].fireball && board.FieldAt(5,5) == Field::None, "ice clears Fireball residue immediately");
	}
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
	EXPECT(r.fields.size() == 5, "Fireball skips the water and its sandy shore");
	EXPECT(b.FieldAt(5, 2) == Field::None && b.FieldAt(4, 2) == Field::Fire && b.FieldAt(5, 1) == Field::Fire, "fire on the blast");
	EXPECT(b.FieldAt(5, 3) == Field::None, "open water rejects fire");
	EXPECT(b.tiles[2][4].fieldTurns == FIREBALL_TURNS && b.tiles[2][4].fieldPower >= 2, "fire has a duration and power");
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
	FieldChange fading{};
	EXPECT(b.Paint(3, 5, Field::Fire, 4, 3, m.team, &fading) && fading.after==Field::Ice,
		"occupied thaw signals a visual refresh");
	b.AgeFields();
	EXPECT(!lake.blocked && lake.field == Field::Ice && lake.fieldTurns == 1, "occupied ice holds");
	b.MoveUnit(m, b.PathTo(m, 2, 5));
	b.AgeFields();
	EXPECT(lake.blocked && lake.field == Field::None, "thaw once vacated");
	Battle open = FlatBoard();
	Unit& archer = U(open, "Seren");
	Put(archer, 1, 5);
	archer.job.learned["frost"] = 3;
	for (int x = 3; x <= 5; ++x) open.tiles[5][x].blocked = open.tiles[5][x].water = true;
	const auto chain = open.Perform(archer, open.AbFor(archer, "frost"), 3, 5);
	EXPECT(chain.fields.size() == 3 && !open.tiles[5][5].blocked, "piercing lance builds a three-tile crossing");
	EXPECT(!open.CanPaint(4, 5, Field::Holy), "holy cannot erase a water crossing");
	open.tiles[5][3].fieldTurns = LASTING;
	open.Paint(3, 5, Field::Ice, 12, 0, archer.team);
	EXPECT(open.tiles[5][3].fieldTurns == LASTING, "Frost preserves permanent ice");
	Battle pierce = open;
	Unit& behind = pierce.units.back();
	Put(behind, 4, 5);
	const auto targets = pierce.Affected(open.AbFor(archer,"frost"), U(pierce,"Seren"), 3, 5);
	EXPECT(targets.size()==1 && targets.front()==behind.id, "piercing Frost hits behind empty water");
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
	seren.job.learned["frost"] = 3;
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
	m3.job.learned["frost"] = 3;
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
		EXPECT(players == 5 && enemies >= 3, "a full party against a band");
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
	Battle hunt = Battle::FromStage(st[0], 7);
	Unit& ranger = U(hunt, "Rowan");
	Unit& raider = U(hunt, "Snik");
	EXPECT(ranger.name == "Rowan" && ranger.cls == "ranger", "Rowan joins the party");
	raider.x = ranger.x + 5;
	raider.z = ranger.z;
	const auto shot = hunt.AbFor(ranger, "attack");
	EXPECT(shot.range == 5 && shot.mp == 0 && hunt.AbFor(hunt.units[0], "attack").range == 1, "only the ranger has bow reach");
	hunt.Perform(ranger, hunt.AbFor(ranger, "pinshot"), raider.x, raider.z);
	EXPECT(raider.hp < raider.hpMax && raider.st.prison == 1 && ranger.mp == ranger.mpMax - 6, "pinning shot damages and roots");
	Battle range = Battle::FromStage(st[0], 12);
	Unit& archer = U(range, "Rowan");
	Unit& nearFoe = U(range, "Snik");
	Unit& farFoe = U(range, "Grub");
	Unit& ally = U(range, "Lys");
	nearFoe.x=6; nearFoe.z=1;
	ally.x=7; ally.z=1;
	farFoe.x=8; farFoe.z=1;
	const auto wind = range.AbFor(archer,"windpiercer");
	const auto rain = range.AbFor(archer,"arrowrain");
	const auto eye = range.AbFor(archer,"hawkeye");
	EXPECT(range.AoeTiles(wind,9,1).size()==5 && range.Affected(wind,archer,9,1)==std::vector<int>({nearFoe.id,farFoe.id}), "pierce in travel order past allies");
	EXPECT(!range.ValidTarget(wind,archer,8,2) && !range.ValidTarget(wind,archer,11,1), "reject diagonal and overlong shots");
	EXPECT(range.AoeTiles(rain,7,1).size()==5 && range.AoeTiles(rain,0,0).size()==3, "arrow rain cross clips at edges");
	EXPECT(!range.ValidTarget(eye,archer,7,1) && !range.ValidTarget(rain,archer,5,1), "no allied or point blank target");
	EXPECT(range.Perform(archer,rain,7,1).hits.size()==2 && ally.hp==ally.hpMax, "volley spares center ally");
	EXPECT(range.Perform(archer,eye,8,1).hits.size()==1 && farFoe.st.broken==2, "hawk shot breaks armor");
	EXPECT(range.Perform(archer,wind,9,1).hits.size()==2 && archer.mp==archer.mpMax-18, "one full sequence costs 18 MP");
	for (const char* skill : {"windpiercer","arrowrain","hawkeye"})
	{
		archer.job.jp=100;
		EXPECT(range.Learn(archer,skill) && range.Learn(archer,skill) && range.AbFor(archer,skill,3).lv==3,"train archery to rank three");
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
	U(a, "Seren").job.learned["fireball"] = 3;
	U(a, "Seren").job.jp = 20;
	const PartyXP xp = a.CollectXP();
	EXPECT(xp.count("Seren") && xp.at("Seren").learned.at("fireball") == 3, "party experience is collected");
	EXPECT(!xp.count("Snik"), "enemy experience is not");
	Battle next = Battle::FromStage(st[1], 4, &xp);
	EXPECT(U(next, "Seren").job.jp == 20, "JP carries forward");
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

static void TestElementVariants()
{
	for (const char* id : {"whiteout","rime","cinder","flare"})
	{
		Battle b = FlatBoard();
		Unit& m = U(b,"Seren");
		Put(m,4,4);
		m.job.learned[id] = 1;
		const auto spell = b.AbFor(m,id);
		const bool cold = ElementFX(id) == "frost";
		const int x = spell.noSelf ? 4 : 5;
		if (cold) b.tiles[4][x].water = b.tiles[4][x].blocked = true;
		const auto action = b.Perform(m,spell,x,4);
		EXPECT(action.jpEarned == 10, "one award per terrain cast");
		EXPECT(action.fields.size() == (spell.noSelf ? 4u : spell.aoe ? 5u : 1u), "variant footprint");
		if (cold)
			EXPECT(!b.tiles[4][x].blocked && b.FieldAt(x,4)==Field::Ice,"cold variant opens water");
		else
			EXPECT(b.FieldAt(5,4)==Field::Fire && b.FieldAt(4,4)==Field::None,"fire variant spares caster");
	}
}

static void TestRiverArt()
{
	using namespace SFHighlands;
	using SFVariation::Atlas;
	Battle board = Battle::FromStage(Stages()[0],17);
	int faces=0;
	for (int z=0; z<D; ++z)
		for (int x=0; x<W; ++x)
			if (SFVariation::Outlets(board,x,z)) ++faces;
	EXPECT(faces==4,"Ember Ridge has four outlets");
	EXPECT(SFVariation::Outlets(board,W-1,3)==2,"east river spills");
	EXPECT(!SFVariation::Outlets(board,7,3),"inland water stays level");
	EXPECT(!SFVariation::Outlets(board,0,0),"dry perimeter stays rock");
	board.tiles[0][0].water=true;
	board.tiles[D-1][W-1].water=true;
	EXPECT(SFVariation::Outlets(board,0,0)==5,"northwest corner spills on two walls");
	EXPECT(SFVariation::Outlets(board,W-1,D-1)==10,"southeast corner spills on two walls");
	board.tiles[D-1][2].bridge=true;
	EXPECT(SFVariation::Outlets(board,2,D-1)==8,"water flows under a perimeter bridge");
	int kinds[W*D]{};
	Atlas a(board,kinds,Region::Ridge,19);
	std::vector<uint32_t> row(Atlas::Detail), replay(Atlas::Detail);
	EXPECT(row.size()==4096,"4K board width");
	for (int v : {0,2047,4095})
	{
		a.DetailRow(v,row.data(),kinds,19);
		a.DetailRow(v,replay.data(),kinds,19);
		EXPECT(row==replay,"4K texture is deterministic");
		a.DetailRow(v,replay.data(),kinds,22);
		EXPECT(row!=replay,"4K grain uses the art seed");
		bool opaque=true;
		for (auto pixel : row) opaque &= (pixel>>24)==255;
		EXPECT(opaque,"opaque terrain across atlas wrap");
	}
}

static void TestTileKit()
{
	using namespace SFHighlands;
	using SFVariation::Atlas;
	Battle board{};
	int kinds[W*D]{};
	for (int i=0; i<4; ++i) board.tiles[0][i].h=i;
	EXPECT(SFVariation::Stair(board,2,0,-1,0), "rotated chapel approach");
	board.tiles[0][0].bridge=true;
	EXPECT(!SFVariation::Stair(board,2,0,-1,0), "no steps on timber");
	board.tiles[0][0].bridge=false;
	board.tiles[3][3].bridge = true;
	board.tiles[3][4].water = board.tiles[3][2].water = true;
	EXPECT(!SFVariation::AcrossX(board,3,3), "deck spans north to south");
	board.tiles[3][4].water = board.tiles[3][2].water = false;
	board.tiles[4][3].water = board.tiles[2][3].water = true;
	EXPECT(SFVariation::AcrossX(board,3,3), "deck spans east to west");

	for (Region area : {Region::Ridge, Region::Mere, Region::Chapel})
	{
		for (unsigned seed=1; seed<=32; ++seed)
		{
			for (int z=0; z<D; ++z)
			for (int x=0; x<W; ++x)
			{
				int k = int(SFVariation::Roll(seed,x,z,9)%7);
				kinds[z*W+x] = k;
				board.tiles[z][x].h = k <= Grass || k == Sand ? 0 : 2;
			}
			Atlas a(board,kinds,area,seed);
			bool valid=true;
			for (int z=0; z<D; ++z)
			for (int x=0; x<W; ++x)
			{
				int p=a.Pick[z][x];
				valid &= p>=0 && p<16 && (!x || p!=a.Pick[z][x-1]) && (!z || p!=a.Pick[z-1][x]);
			}
			EXPECT(valid, "no repeated neighbours on a mixed board");
			if (seed==1)
			{
				EXPECT(a.Pixels==Atlas(board,kinds,area,seed).Pixels, "seed replays exactly");
				EXPECT(a.Pixels!=Atlas(board,kinds,area,seed+1).Pixels, "seed changes painting");
			}
		}
		for (int& kind : kinds) kind=Grass;
		kinds[1]=Sand;
		board.tiles[0][0].h=board.tiles[0][1].h=0;
		const int edgeX=Atlas::Offset(63), edgeZ=Atlas::Offset(32);
		const int idx=edgeZ*Atlas::Width+edgeX, src=(edgeZ%256)*256+edgeX%256;
		EXPECT(Atlas(board,kinds,area,117).Pixels[idx]==Sheet(Sand,false,area).Pixels[src],
			"level grass borrows the beach rim");
		board.tiles[0][0].h=1;
		EXPECT(Atlas(board,kinds,area,117).Pixels[idx]==Sheet(Grass,false,area).Pixels[src],
			"beach stops at a ledge");

		for (int k=0; k<=Water; ++k)
		{
			for (int& kind : kinds) kind=k;
			Atlas a(board,kinds,area,117);
			Sheet base(k,false,area);
			bool rim=true;
			for (int v=0; v<Atlas::Width; ++v)
			for (int u=0; u<Atlas::Width; ++u)
				if (u%64==31 || u%64==32 || v%64==31 || v%64==32)
					rim &= a.Pixels[v*Atlas::Width+u]==base.Pixels[(v%256)*256+u%256];
			EXPECT(rim,"edges match continuous painting in both axes");
		}
	}
}

static void TestEquipment()
{
	const std::vector<Stage>& st = Stages();
	Battle b = Battle::FromStage(st[0], 5);
	Unit& ald = U(b, "Aldric");
	EXPECT(ald.hpMax == 46 && ald.pa == 13 && ald.def == 7 && ald.move == 4, "the starting outfit adds up to the class table");
	EXPECT(ald.base.pa == 10, "bare stats exclude the sword");
	for (const Unit& u : b.units)
		for (int k = 0; k < SLOTS; ++k)
		{
			const Item* it = FindItem(u.gear[k]);
			EXPECT(it && static_cast<int>(it->slot) == k && Battle::CanEquip(u, *it), "everyone starts with something wearable in every slot");
		}
	std::string old;
	EXPECT(Battle::Equip(ald, 0, "lionheart", &old) && old == "squire_sword", "swapping returns the old sword");
	EXPECT(ald.pa == 15 && ald.hpMax == 50 && ald.hp == 46, "new sword: stronger, more max HP, no free healing");
	EXPECT(!Battle::Equip(ald, 0, "tidecaller") && ald.gear[0] == "lionheart", "a knight can't wield a staff");
	EXPECT(!Battle::Equip(ald, 1, "lionheart"), "a sword isn't a hat");
	EXPECT(Battle::Equip(ald, 3, "") && ald.hpMax == 47, "a slot can be left empty");
	ald.hp = ald.hpMax;
	Battle::Equip(ald, 2, "");
	EXPECT(ald.hp == ald.hpMax && ald.hpMax == 39, "HP never exceeds the new maximum");

	// ground effects
	Battle f = Battle::FromStage(st[1], 5);
	Unit& s = U(f, "Seren");
	for (Unit& u : f.units) if (u.name != "Seren") u.alive = false;
	Put(s, 2, 5);
	for (int z = 0; z < D; ++z) for (int x = 0; x < W; ++x) f.tiles[z][x].field = Field::None;
	for (int x = 3; x <= 8; ++x) f.Paint(x, 5, Field::Ice, 99, 0, Team::Enemy);
	bool far = false;
	for (const Step& q : f.Reachable(s)) far |= q.x > 2 + s.move;
	EXPECT(far, "ice carries Seren past her Move");
	Battle::Equip(s, 3, "frost_greaves");
	far = false;
	bool near = false;
	for (const Step& q : f.Reachable(s)) { far |= q.x > 2 + s.move; near |= q.x == 3 && q.z == 5; }
	EXPECT(!far && near, "Frostspike Greaves: walk on ice like ground");
	f.Paint(3, 4, Field::Fire, 99, 6, Team::Enemy);
	Battle::Equip(s, 3, "cinder_boots");
	const int hp = s.hp;
	EXPECT(f.MoveUnit(s, {{2, 4}, {3, 4}}).fireDamage == 0 && f.TickStatus(s).fireDamage == 0 && s.hp == hp, "Cinder Boots: fire doesn't hurt");

	// carrying it to the next battle
	PartyGear g = StartingGear();
	Battle c = Battle::FromStage(st[0], 6);
	Battle::Equip(U(c, "Aldric"), 0, "lionheart");
	c.CollectGear(g);
	EXPECT(g.worn.size() == 5 && g.worn.count("Orin") && !g.worn.count("Morg"), "only the party's gear is kept");
	Battle n = Battle::FromStage(st[1], 6, nullptr, &g);
	EXPECT(U(n, "Aldric").gear[0] == "lionheart" && U(n, "Aldric").hp == U(n, "Aldric").hpMax, "Lionheart comes along, at full HP");
	for (const Stage& sg : st) for (const std::string& id : sg.loot) EXPECT(FindItem(id), "loot exists");
	for (const std::string& id : g.bag) EXPECT(FindItem(id), "starting bag exists");
}

static void TestBattlefield()
{
	Battle b = Battle::Demo();
	for (auto& row : b.tiles) for (auto& t : row)
	{
		t.blocked = t.water = t.bridge = t.tree = t.crystal = false;
		t.grass = true;
		t.field = Field::None;
		t.h = 0;
	}
	Unit& m = U(b,"Seren");
	Unit& v = U(b,"Snik");
	for (Unit& u : b.units) if (&u != &m && &u != &v) u.alive = false;
	Put(m,2,4); Put(v,5,4);
	m.job.jp = 200; m.mp = 500; v.hp = 500;
	for (const auto& id : m.spells)
		if (Battlefield(id)) EXPECT(b.Learn(m,id), "learn battlefield art");
	EXPECT(!m.job.jp, "six arts and two advanced arts");
	auto spell = [&](const char* id) { return b.AbFor(m,id); };
	auto cast = [&](const char* id) { return b.Perform(m,spell(id),5,4); };
	EXPECT(!cast("detonate").jpEarned && !cast("thermal").jpEarned && m.mp == 500, "combos need setup");
	v.st.burn = 3; v.st.burnDmg = 4;
	const int blast = b.CalcHit(spell("detonate"),m,v,2,4,0).amount;
	EXPECT(cast("detonate").hits.size() == 1 && !v.st.burn && v.hp == 500-blast, "detonation consumes burn once");
	EXPECT(v.x == 6, "detonation throws the target back");
	Put(v,5,4);
	cast("prison");
	EXPECT(v.st.prison && b.Reachable(v).empty(), "prison roots");
	cast("thermal");
	EXPECT(!v.st.prison && !b.Reachable(v).empty(), "thermal breaks prison");
	Put(v,5,4);
	cast("prison"); b.EndTurn(v,false,false);
	EXPECT(!v.st.prison, "root expires after victim turn");
	EXPECT(!cast("icewall").jpEarned, "wall cannot bury unit");
	Put(v,6,4);
	b.tiles[3][5].blocked = true;
	EXPECT(cast("icewall").jpEarned && b.tiles[4][5].blocked && b.tiles[5][5].wall, "wall spans free tiles");
	EXPECT(b.PathTo(v,5,4).empty(), "wall blocks movement");
	for (int i=0;i<7;++i) b.EndTurn(m,false,false);
	EXPECT(!b.tiles[4][5].blocked && b.tiles[3][5].blocked, "only temporary blockers expire");
	b.tiles[5][5].grass = false;
	EXPECT(cast("firewall").fields.size() == 1 && b.tiles[4][5].field == Field::Fire, "grass-only fire wall");
	EXPECT(cast("beacon").jpEarned && !cast("beacon").jpEarned, "mark once");
	Put(v,5,4);
	EXPECT(b.EndTurn(m,false,true).empty() && b.EndTurn(v,false,false).empty(), "beacon waits");
	EXPECT(b.EndTurn(m,false,false).size() == 1 && b.EndTurn(v,false,false).empty(), "beacon strikes occupant once");
	cast("tempest");
	EXPECT(v.st.slow && b.tiles[4][5].field == Field::None && b.tiles[5][5].field == Field::Ice, "tempest counters fire and chills ground");
	Put(v,5,5);
	EXPECT(b.Perform(m,spell("thermal"),5,5).jpEarned && b.tiles[5][5].field == Field::None, "shatter ice terrain");
	for (int x=3;x<=5;++x) b.tiles[4][x].water = true;
	b.tiles[5][6].water = true;
	const auto area = b.AoeTiles(spell("conduction"),3,4);
	bool leak = false;
	for (auto p : area) if (p.x == 6 && p.z == 6) leak = true;
	EXPECT(!leak && !b.ValidTarget(spell("conduction"),m,5,5), "no diagonal propagation or dry casts");
	Put(v,5,5); // the thermal shove moved them off the bank
	EXPECT(b.Perform(m,spell("conduction"),3,4).hits.size()==2, "connected banks include caster and foe");
}

static void TestMastery()
{
	Battle b = Battle::Demo();
	Unit& m = U(b,"Seren");
	m.job.jp = 300;
	EXPECT(!b.Learn(m,"steam") && !b.Learn(m,"sunfall") && m.job.jp==300,"no prerequisites, no debit");
	U(b,"Aldric").job.jp=100;
	EXPECT(!b.Learn(U(b,"Aldric"),"plasma"),"mage only");
	EXPECT(b.Learn(m,"fireball") && !b.Learn(m,"steam") && !b.Learn(m,"sunfall"),"one branch II insufficient");
	EXPECT(b.Learn(m,"frost") && b.Learn(m,"steam") && m.job.jp == 230,"two II branches connect");
	EXPECT(!b.Learn(m,"steam") && !b.Learn(m,"thundercrown"),"no duplicate or unrelated unlock");
	EXPECT(b.Learn(m,"sunfall") && b.Learn(m,"winterhold") && m.job.jp == 170,"linked ultimates");
	EXPECT(b.LearnCost(m,"sunfall")==30 && b.AbFor(m,"fireball",1).mp == 10,"retain base skill");
	EXPECT(b.Learn(m,"chain") && b.Learn(m,"plasma") && b.Learn(m,"sleet"),"complete links");
	EXPECT(b.Learn(m,"thundercrown") && m.job.jp == 90,"full tree cost");
	auto& foe = U(b,"Snik");
	auto& ally = U(b,"Aldric");
	Put(m,1,4); Put(foe,5,4); Put(ally,5,5);
	for (auto& u : b.units) { u.hp=400; u.mdef=0; }
	for (auto& row : b.tiles) for (auto& t : row) { t.blocked=t.water=t.bridge=t.crystal=t.tree=false; t.h=0; t.grass=true; t.field=Field::None; }
	b.tiles[5][5].grass=false;
	// Ultimate previews and resolution must agree even on an all-water footprint.
	Battle lake = b;
	Unit& wizard = U(lake,"Seren");
	for (Unit& occupant : lake.units) if (&occupant != &wizard) occupant.alive=false;
	for (auto& row : lake.tiles) for (auto& cell : row)
	{
		cell.grass=false;
		cell.water=cell.blocked=true;
	}
	const auto freeze = lake.AbFor(wizard,"winterhold");
	const auto thaw = lake.AbFor(wizard,"sunfall");
	wizard.mp=100;
	EXPECT(!lake.ValidTarget(thaw,wizard,3,2), "no solar fire on empty open water");
	EXPECT(lake.Perform(wizard,freeze,3,2).fields.size()==13, "Winterhold creates a broad crossing");
	EXPECT(lake.ValidTarget(thaw,wizard,3,2), "Sunfall can melt frozen water");
	EXPECT(lake.Perform(wizard,thaw,3,2).fields.size()==13 && lake.tiles[2][3].blocked,
		"Sunfall removes the entire crossing without igniting water");
	const int before=m.mp;
	const auto sun = b.Perform(m,b.AbFor(m,"sunfall"),5,4);
	EXPECT(sun.jpEarned==10 && sun.mpReturned==2 && m.mp==before-24,"links refund once per action");
	EXPECT(foe.st.burn && ally.st.burn && b.tiles[4][5].field==Field::Fire && b.tiles[5][5].field==Field::None,"sunfall burns units, grass only for terrain");
	Put(foe,5,4); Put(ally,5,5); // back where the blast found them
	m.mp=48;
	const auto ice=b.Perform(m,b.AbFor(m,"winterhold"),5,4);
	EXPECT(ice.mpReturned==2 && foe.st.prison && ally.st.prison && b.tiles[4][5].field==Field::None && b.tiles[5][5].field==Field::Ice,"winterhold roots and extinguishes");
	Put(U(b,"Grub"),6,4);
	m.mp=48;
	const auto thunder=b.Perform(m,b.AbFor(m,"thundercrown"),5,4);
	EXPECT(thunder.hits.size()>=2,"thundercrown chains");
	// Resolve applies independent damage variance. Compare base damage before that roll.
	const auto crown=b.AbFor(m,"thundercrown");
	EXPECT(b.CalcHit(crown,m,foe,1,4,0).amount==b.CalcHit(crown,m,foe,1,4,5).amount,"no bounce falloff");
	const auto basic=b.AbFor(m,"chain",1);
	EXPECT(b.CalcHit(basic,m,foe,1,4,0).amount>b.CalcHit(basic,m,foe,1,4,1).amount,"normal chain retains falloff");
	for (auto& hit : thunder.hits) EXPECT(b.units[hit.unit].team==Team::Enemy,"lightning stays on one side");
	const auto progress = b.CollectXP();
	Battle next=Battle::FromStage(Stages()[1],2,&progress);
	auto& hero=U(next,"Seren");
	EXPECT(next.Linked(hero,"frost") && next.SpellLv(hero,"winterhold")==1,"masteries survive victory");
	for (const char* id : {"sunfall","winterhold","thundercrown"})
	{
		hero.job = {};
		hero.job.jp=109;
		EXPECT(next.Learn(hero,ElementFX(id)) && next.Learn(hero,ElementFX(id)),"single specialization");
		EXPECT(!next.Learn(hero,id) && hero.job.jp==29,"insufficient JP preserved");
		hero.job.jp++;
		EXPECT(next.Learn(hero,id) && hero.job.jp==0,"rank III solo path");
	}
}

static void TestWhiteMastery()
{
	Battle b=Battle::Demo();
	auto& lys=U(b,"Lys");
	auto& mage=U(b,"Seren");
	auto& knight=U(b,"Aldric");
	auto& enemy=U(b,"Snik");
	lys.job.jp=300; mage.job.jp=100;
	EXPECT(!b.Learn(lys,"steam") && !b.Learn(mage,"grace"),"links are class specific");
	EXPECT(!b.Learn(lys,"grace") && !b.Learn(lys,"daybreak") && lys.job.jp==300,"no bypass");
	EXPECT(b.Learn(lys,"renewal") && b.Learn(lys,"sunlance") && b.Learn(lys,"grace"),"white hybrid path");
	EXPECT(b.Learn(lys,"daybreak") && b.Learn(lys,"judgment") && !b.Learn(lys,"haven"),"only linked ultimates");
	EXPECT(b.Learn(lys,"sanctuary") && b.Learn(lys,"refuge") && b.Learn(lys,"vigil") && b.Learn(lys,"haven"),"complete tree");
	EXPECT(lys.job.jp==90 && b.LearnCost(lys,"haven")==30,"correct JP spent once");
	EXPECT(!b.Concord(lys,"renewal"),"no free combo");
	for (const char* id : {"fireball","frost","chain"}) EXPECT(b.Learn(mage,id),"partner trained");
	for (const char* id : {"renewal","sunlance","sanctuary"}) EXPECT(b.Concord(lys,id),"combo active");
	mage.alive=false;
	EXPECT(!b.Concord(lys,"renewal"),"fallen partner disables combo");
	mage.alive=true;
	Put(lys,3,3); Put(mage,4,4); Put(knight,4,3); Put(enemy,5,3);
	for (auto& row : b.tiles) for (auto& t : row) { t.blocked=t.water=false; t.field=Field::None; }
	lys.mpMax=lys.mp=200; enemy.hp=enemy.hpMax=500;
	knight.hp=1; knight.st.slow=2; knight.st.prison=1; knight.st.burn=3;
	auto cast=[&](const char* id){ return b.Perform(lys,b.AbFor(lys,id),4,3); };
	const auto heal=cast("renewal");
	EXPECT(!knight.st.slow && !knight.st.prison && knight.st.burn && heal.mpReturned==2,"thaw and nonstacking refund");
	knight.hp=1; knight.st.slow=2; knight.st.prison=1;
	enemy.st.burn=1;
	const auto dawn=cast("daybreak");
	EXPECT(knight.hp>1 && !knight.st.burn && !knight.st.slow && !knight.st.prison && knight.st.regen==3,"daybreak restores and cleanses");
	EXPECT(enemy.st.burn && dawn.jpEarned==10,"daybreak spares enemy and pays once");
	const auto sun=b.AbFor(lys,"sunlance");
	const int boosted=b.CalcHit(sun,lys,enemy,3,3,0).amount;
	enemy.st.burn=0;
	EXPECT(boosted>b.CalcHit(sun,lys,enemy,3,3,0).amount,"sunfire rewards burn");
	enemy.st.protect=3;
	const int hp=knight.hp;
	cast("judgment");
	EXPECT(!enemy.st.protect && enemy.hp<500 && knight.hp==hp,"judgment breaks ward without friendly fire");
	mage.mp=1; enemy.st.protect=0;
	cast("haven");
	EXPECT(mage.mp==4 && mage.st.protect==4 && !enemy.st.protect && b.tiles[3][4].field==Field::Holy,"haven and stormguard");
	const auto xp=b.CollectXP();
	Battle next=Battle::FromStage(Stages()[1],1,&xp);
	auto& hero=U(next,"Lys");
	EXPECT(next.Concord(hero,"sunlance") && next.SpellLv(hero,"haven")==1,"both trees persist");
	for (const char* id : {"daybreak","judgment","haven"})
	{
		hero.job={}; hero.job.jp=110;
		EXPECT(next.Learn(hero,ElementFX(id)) && next.Learn(hero,ElementFX(id)) && next.Learn(hero,id) && !hero.job.jp,"white solo path");
	}
}

static void TestKnightPaths()
{
	Battle b=Battle::Demo();
	auto& k=U(b,"Aldric");
	auto& m=U(b,"Seren");
	auto& l=U(b,"Lys");
	auto& e=U(b,"Snik");
	auto& g=U(b,"Grub");
	for (auto& row : b.tiles) for (auto& t : row)
	{
		t.water=false; t.blocked=false; t.field=Field::None; t.h=0; t.grass=true; // fire needs grass
	}
	for (auto& u : b.units)
	{
		u.hp=u.hpMax=800; u.mp=u.mpMax=200; u.job.jp=210;
		if (&u!=&k && &u!=&m && &u!=&l && &u!=&e && &u!=&g) u.alive=false;
	}
	Put(k,3,4); Put(e,4,4); Put(g,5,4); Put(l,3,5); Put(m,3,3);
	EXPECT(!b.Learn(k,"earthbreaker") && !b.Learn(k,"aegis") && !b.Learn(k,"sleet"),"knight prerequisites");
	EXPECT(!b.Learn(m,"guard") && !b.Learn(l,"onslaught"),"no cross-job purchases");
	EXPECT(b.Learn(k,"shockwave") && b.Learn(k,"guard") && b.Learn(k,"bulwark"),"vanguard guardian link");
	EXPECT(b.Learn(k,"earthbreaker") && b.Learn(k,"bastion") && !b.Learn(k,"prismatic"),"hybrid choices");
	EXPECT(b.Learn(k,"runeblade") && b.Learn(k,"aegis") && b.Learn(k,"onslaught") && b.Learn(k,"prismatic"),"finish paths");
	EXPECT(k.job.jp==0 && b.AbFor(k,"leap").lv==1 && b.AbFor(k,"guard",1).mp==4,"cost and earlier moves");
	EXPECT(!b.Concord(k,"fireball") && !b.Concord(k,"sanctuary"),"ally rank required");
	for (const char* id : {"chain","fireball","frost"}) EXPECT(b.Learn(m,id) && b.Concord(k,id),"Seren links");
	EXPECT(b.Learn(l,"sanctuary") && b.Concord(k,"sanctuary"),"Lys link");
	auto cast=[&](const char* id,int x,int z){return b.Perform(k,b.AbFor(k,id),x,z);};
	const auto quake=cast("earthbreaker",6,4);
	EXPECT(quake.pushed.size()==2 && e.x==5 && g.x==6 && quake.mpReturned==2 && quake.jpEarned==10,"push farthest first, single rewards");
	b.tiles[4][7].blocked=true;
	EXPECT(cast("earthbreaker",6,4).pushed.empty() && e.x==5 && g.x==6,"no wall clipping");
	b.tiles[4][7].blocked=false;
	auto wave=b.AbFor(k,"shockwave",2); wave.hitMin=100; e.st.slow=g.st.slow=0;
	b.Perform(k,wave,6,4);
	EXPECT(e.st.slow==2 && g.st.slow==2,"chain II adds slow to Shockwave II");
	Put(e,4,5); Put(g,6,4);
	EXPECT(!cast("guard",4,4).jpEarned,"guard centered on caster only");
	cast("guard",3,4);
	EXPECT(k.st.cover==1 && l.st.protect==3 && l.st.regen==2 && e.st.protect==0,"Lys reinforces allied defenses");
	auto strike=b.AbFor(e,"attack"); strike.hitMin=100;
	const int hp=l.hp, khp=k.hp;
	auto block=b.Perform(e,strike,3,5);
	EXPECT(block.intercepted==l.id && k.hp<khp && l.hp==hp && !k.st.cover,"direct attack intercepted");
	b.Perform(e,strike,3,5);
	EXPECT(l.hp<hp,"cover exhausted");
	cast("bastion",3,4);
	EXPECT(k.st.cover==3 && l.st.protect==5 && !e.st.protect,"bastion protects allies only");
	auto blast=b.Perform(e,b.AbFor(e,"fireball"),3,5);
	EXPECT(blast.hits.size()>=2 && blast.intercepted<0 && k.st.cover==3,"no area interception");
	b.BeginTurn(k);
	EXPECT(!k.st.cover,"expires at knight turn");
	l.alive=false; m.alive=false;
	EXPECT(!b.Concord(k,"sanctuary") && !b.Concord(k,"frost"),"fallen partners disable links");
	l.alive=true; m.alive=true;
	Put(e,4,4); Put(g,5,4);
	b.Paint(3,3,Field::Fire,6,3,k.team);
	EXPECT(!b.AbFor(k,"runeblade",1).burn && b.AbFor(k,"runeblade",2).burn==3,"adjacent fire needs rank II");
	const auto fire=cast("prismatic",4,4);
	EXPECT(fire.hits.size()==2 && e.st.burn==3 && g.st.burn==3 && fire.fields.size()==1 && b.FieldAt(3,3)==Field::None,"fire prism consumes once, spares allies");
	b.Paint(3,4,Field::None,0,0,k.team);
	EXPECT(b.Paint(3,4,Field::Ice,7,0,k.team),"infusion source prepared");
	auto frost=cast("runeblade",4,4);
	EXPECT(frost.fields.size()==1 && e.st.slow==3 && b.FieldAt(3,4)==Field::None,"ice infusion");
	b.Paint(3,4,Field::Ice,LASTING,0,k.team);
	b.Paint(2,4,Field::Fire,6,2,e.team);
	EXPECT(!b.BladeSource(k),"no permanent or hostile terrain consumption");
	const auto xp=b.CollectXP();
	Battle next=Battle::FromStage(Stages()[1],5,&xp);
	auto& hero=U(next,"Aldric");
	EXPECT(next.SpellLv(hero,"prismatic")==1 && next.Linked(hero,"guard") && next.Concord(hero,"chain"),"progress survives stage change");
	for (const char* id : {"earthbreaker","bastion","prismatic"})
	{
		hero.job={}; hero.job.jp=110;
		EXPECT(next.Learn(hero,ElementFX(id)) && next.Learn(hero,ElementFX(id)) && next.Learn(hero,id) && !hero.job.jp,"knight solo route");
	}
}

static void TestValorGrace()
{
	Battle b=Battle::Demo();
	auto& a=U(b,"Aldric"); auto& l=U(b,"Lys"); auto& s=U(b,"Seren"); auto& g=U(b,"Grub");
	for (auto& row:b.tiles) for (auto& t:row) { t.blocked=t.water=t.tree=t.crystal=t.bridge=false; t.grass=true; t.h=0; t.field=Field::None; }
	Put(a,4,4); Put(l,4,3); Put(s,3,4); Put(g,5,4);
	g.hp=g.hpMax=999;
	for (Unit* hero : {&a,&l})
	{
		hero->job.jp=2000;
		for (auto& id : hero->spells)
		{
			EXPECT(Abilities().count(id)==1,"all skills registered");
			if (FocusCost(id)==3) EXPECT(!b.Learn(*hero,id),"no bypassing finisher gate");
		}
		for (auto& id : hero->spells)
			if (!Ultimate(id)) while (b.SpellLv(*hero,id)<(ElementFX(id)==id ? 3 : 1) && b.Learn(*hero,id)) {}
		for (auto& id : hero->spells)
			if (Ultimate(id) && id!="trinity") EXPECT(b.Learn(*hero,id),"finisher purchased");
		EXPECT(b.Learn(*hero,"trinity"),"team finisher purchased");
		EXPECT(b.LearnCost(*hero,"trinity")==30,"next team rank available");
		for (auto& id:hero->spells) EXPECT(b.AbFor(*hero,id).lv>0,"learned skill resolves");
	}
	auto cast=[&](Unit& u,const char* id,int x,int z) {
		u.mp=u.mpMax;
		return b.Perform(u,b.AbFor(u,id),x,z);
	};
	const int jp=a.job.jp;
	cast(a,"attack",5,4);
	EXPECT(a.job.jp==jp+10 && a.focus==0,"landed attack grants JP and preserves Valor");
	EXPECT(cast(a,"wrath",5,4).hits.empty() && a.job.jp==jp+10,"unfunded ultimate rejected");
	cast(a,"breakarmor",5,4);
	EXPECT(g.st.broken==3 && a.focus==1,"break grants valor");
	EXPECT(cast(l,"judgment",5,4).combo=="execution","divine execution");
	cast(s,"chain",5,4);
	EXPECT(cast(a,"bash",5,4).combo=="thunderclap" && g.ct==0,"thunderclap");
	g.st={}; Put(g,5,4);
	b.Paint(5,4,Field::Ice,5,0,a.team);
	EXPECT(cast(a,"split",5,4).combo=="shatter" && b.tiles[4][5].rubble && b.FieldAt(5,4)==Field::None,"shatter creates rubble");
	b.Paint(5,4,Field::Fire,5,4,a.team);
	b.tiles[4][6].tree=b.tiles[4][6].blocked=true;
	EXPECT(cast(a,"shockwave",5,4).combo.empty() && b.FieldAt(6,4)==Field::None,"firestorm cannot ignite trees");
	b.tiles[4][6].tree=b.tiles[4][6].blocked=false;
	EXPECT(cast(a,"shockwave",5,4).combo=="firestorm" && b.FieldAt(6,4)==Field::Fire,"firestorm");
	Put(g,7,4);
	cast(l,"hallow",6,4);
	EXPECT(cast(a,"leap",6,4).combo=="impact","holy impact");
	a.st.burn=2;
	EXPECT(cast(s,"fireball",6,4).combo=="sacred" && !a.st.burn,"sacred flame");
	EXPECT(cast(s,"frost",6,4).combo=="cathedral" && a.st.barrier>=12,"crystal cathedral");
	Put(a,4,4); Put(g,6,4);
	cast(a,"sentinel",4,4);
	EXPECT(b.MoveUnit(g,{{5,4}}).counter>0 && !a.st.sentinel,"sentinel reaction");
	a.hp=0; a.alive=false;
	EXPECT(cast(l,"rebirth",4,4).hits.size()==1 && a.alive && a.hp==a.hpMax*2/5,"rebirth");
	EXPECT(cast(l,"rebirth",4,4).hits.empty(),"cannot revive a living ally");
	a.st.slow=2;
	cast(l,"purify",4,4);
	EXPECT(!a.st.slow,"cleanse");
	cast(l,"shell",4,4); cast(l,"veil",4,4);
	EXPECT(a.st.shell==3 && a.st.barrier==14,"shell and veil");
	a.focus=l.focus=3; s.focus=2;
	EXPECT(!b.ReadyFocus(a,"trinity"),"needs all three");
	s.focus=3;
	EXPECT(cast(l,"trinity",5,4).combo=="trinity" && !s.focus && !a.focus && !l.focus,"spend all charges");
	a.focus=3; cast(a,"heavenfall",4,6);
	EXPECT(a.z==6 && !a.focus,"heavenfall moves and consumes");
	l.focus=3; a.st.burn=1; a.hp=2;
	cast(l,"seraph",4,3);
	EXPECT(a.hp>2 && !a.st.burn && a.st.protect && !l.focus,"party healing finisher");
	Put(a,4,4); Put(g,7,4);
	b.tiles[4][6].blocked=true;
	EXPECT(cast(a,"rush",7,4).hits.empty() && a.x==4,"cannot rush through obstacles");
	b.tiles[4][6].blocked=false;
	cast(a,"rush",7,4);
	EXPECT(a.x==6 && g.x==8,"rush advances and displaces");
	Put(a,4,4); Put(g,5,4);
	cast(a,"intercept",4,3);
	EXPECT(b.Affected(b.AbFor(g,"attack"),g,4,3)==std::vector<int>{a.id},"intercept redirects intended ally");
	EXPECT(b.Affected(b.AbFor(g,"attack"),g,3,4)==std::vector<int>{s.id},"other ally not covered");
	a.focus=3;
	cast(a,"eternal",4,4);
	EXPECT(a.st.cover==3 && a.st.wardTarget<0 && l.st.barrier>0,"eternal covers the party");
	l.focus=3;
	cast(l,"celestial",4,3);
	EXPECT(a.st.shell && b.FieldAt(4,3)==Field::Holy,"celestial blessings");
	a.focus=3;
	cast(a,"wrath",5,4);
	EXPECT(g.st.broken && !a.focus,"wrath sunders");
	l.focus=3; g.st.protect=3;
	cast(l,"revelation",5,4);
	EXPECT(!g.st.protect && !l.focus,"revelation dispels");
	a.focus=3;
	cast(a,"lionheart",5,4);
	EXPECT(!a.focus,"lionheart consumes Valor");
}

static void TestCutIn()
{
	Battle b = Battle::Demo();
	Unit& a = U(b,"Aldric");
	Unit& g = U(b,"Snik");
	Put(a,4,4);
	Put(g,5,4);
	Resolved atk = b.AbFor(a,"attack");
	Resolved finisher = atk;
	finisher.id = "wrath";
	EXPECT(b.ShouldCutIn(finisher,a,5,4),"Valor finisher has a cue");
	finisher.id = "haven";
	EXPECT(b.ShouldCutIn(finisher,a,4,4),"support finisher has a cue");
	int cues = 0;
	bool consistent = true;
	for (unsigned seed = 0; seed < 500; ++seed)
	{
		b.rng.seed(seed);
		const auto before = b.rng;
		atk.lv = 3;
		const bool cue = b.ShouldCutIn(atk,a,5,4);
		atk.lv = 1;
		consistent &= before == b.rng;
		Battle actual = b;
		const auto result = actual.Perform(actual.units[a.id],atk,5,4);
		consistent &= result.hits.size() == 1 && cue == result.hits[0].critical &&
			(!cue || !result.hits[0].miss);
		if (cue) ++cues;
	}
	EXPECT(consistent,"rank alone never triggers a cue and preview preserves combat rolls");
	EXPECT(cues > 0 && cues < 50,"crit cues are rare");
}

static void TestSkillTree()
{
	auto grow = [](Unit& u, const char* skill, int branch, int steps) {
		u.job.trees[skill].own[branch] = steps;
		u.job.trees[skill].live = branch;
	};
	// Buying: in order, one branch active, switching is free.
	{
		Battle b = FlatBoard();
		Unit& u = U(b,"Seren");
		u.job.jp = 109;
		EXPECT(TreeCost(b,u,"fireball",0) == 30 && !TreeCost(b,u,"fireball",3) && !TreeCost(b,u,"attack",0) && !TreeCost(b,U(b,"Aldric"),"fireball",0), "only skills you own, with a tree");
		EXPECT(GrowTree(b,u,"fireball",0) && TreeCost(b,u,"fireball",0) == 50 && GrowTree(b,u,"fireball",0) && u.job.jp == 29, "30 then 50 JP");
		EXPECT(!TreeCost(b,u,"fireball",0) && !GrowTree(b,u,"fireball",1), "finished branch, then too little JP");
		EXPECT(!UseBranch(u,"fireball",1) && b.AbFor(u,"fireball").twist.push == 3, "the bought branch is active");
		u.job.jp = 30;
		EXPECT(GrowTree(b,u,"fireball",1) && !b.AbFor(u,"fireball").twist.push && b.AbFor(u,"fireball").twist.spread, "a new branch takes over");
		EXPECT(UseBranch(u,"fireball",0) && b.AbFor(u,"fireball").twist.push == 3 && UseBranch(u,"fireball",0) && !b.AbFor(u,"fireball").twist.push, "switch back, then off");
	}
	// Fireball
	{
		Battle b = FlatBoard();
		Unit& u = U(b,"Seren"); Unit& foe = U(b,"Snik");
		Put(u,2,5); Put(foe,6,5);
		u.mp = u.mpMax = 200; foe.hp = foe.hpMax = 999;
		grow(u,"fireball",0,1);
		b.Perform(u,b.AbFor(u,"fireball"),5,5);
		EXPECT(foe.x == 8, "Forceful throws two tiles");
		Put(foe,6,5);
		grow(u,"fireball",0,2);
		b.Perform(u,b.AbFor(u,"fireball"),5,5);
		EXPECT(foe.x == 9, "Blast Wave throws three");
	}
	{
		Battle b = FlatBoard();
		Unit& u = U(b,"Seren");
		Put(u,2,5);
		u.mp = u.mpMax = 200;
		grow(u,"fireball",1,2);
		b.Perform(u,b.AbFor(u,"fireball"),6,5);
		EXPECT(b.FieldAt(8,5) == Field::Fire && b.FieldAt(8,6) == Field::Fire && b.FieldAt(8,7) == Field::None, "Wildfire reaches past the blast");
		EXPECT(b.tiles[5][6].fieldTurns == FIREBALL_TURNS + 2, "Slow Burn lasts longer");
	}
	{
		Battle b = FlatBoard();
		Unit& u = U(b,"Seren"); Unit& mid = U(b,"Snik"); Unit& edge = U(b,"Grub");
		Put(u,2,5); Put(edge,5,4); Put(mid,6,5);
		const Resolved plain = b.AbFor(u,"fireball");
		grow(u,"fireball",2,1);
		const Resolved twin = b.AbFor(u,"fireball");
		const auto order = b.Affected(twin,u,6,5);
		EXPECT(order.size() == 2 && order[0] == mid.id, "the middle comes first");
		EXPECT(b.CalcHit(twin,u,mid,2,5,0).amount > b.CalcHit(plain,u,mid,2,5,0).amount && b.CalcHit(twin,u,edge,2,5,1).amount == b.CalcHit(plain,u,edge,2,5,1).amount, "only the middle is hit twice");
	}
	// Frost Lance
	{
		Battle b = FlatBoard();
		Unit& u = U(b,"Seren"); Unit& foe = U(b,"Snik"); Unit& side = U(b,"Grub");
		u.mp = u.mpMax = 200; foe.hp = foe.hpMax = side.hp = side.hpMax = 999;
		Put(u,2,5); Put(foe,4,5);
		b.Perform(u,b.AbFor(u,"frost"),4,5);
		EXPECT(foe.x == 4, "the plain lance doesn't push");
		grow(u,"frost",0,1);
		b.Perform(u,b.AbFor(u,"frost"),4,5);
		EXPECT(foe.x == 5, "Ram knocks back");
		Put(foe,4,7); Put(u,2,7);
		grow(u,"frost",0,2);
		b.Perform(u,b.AbFor(u,"frost"),4,7);
		EXPECT(foe.x > 5 && b.FieldAt(5,7) == Field::Ice && b.FieldAt(6,7) == Field::Ice, "Ice Trail makes them slide");
		Put(u,2,9); Put(foe,4,9); Put(side,5,9);
		grow(u,"frost",1,2);
		Resolved lance = b.AbFor(u,"frost");
		EXPECT(b.Affected(lance,u,4,9).size() == 2, "Skewer goes one deeper");
		foe.st.slow = 0;
		const int cold = b.CalcHit(lance,u,foe,2,9,0).amount;
		foe.st.slow = 1;
		EXPECT(b.CalcHit(lance,u,foe,2,9,0).amount > cold, "Shatter punishes the slowed");
		foe.st.slow = side.st.slow = 0;
		Put(side,4,10);
		grow(u,"frost",2,2);
		lance = b.AbFor(u,"frost");
		const auto cells = b.FieldFootprint(lance,u,4,9);
		EXPECT(cells.size() == 3 && cells[0].x == 4 && cells[0].z == 9, "Split Lance: straight tile first, then both sides");
		b.Perform(u,lance,4,9);
		EXPECT(foe.st.slow && side.st.slow, "Frostbite slows them all");
	}
	// Chain Lightning
	{
		Battle b = FlatBoard();
		Unit& u = U(b,"Seren"); Unit& one = U(b,"Snik"); Unit& two = U(b,"Grub");
		u.mp = u.mpMax = 200; one.hp = one.hpMax = two.hp = two.hpMax = 999;
		Put(u,1,5); Put(one,4,5); Put(two,8,5);
		EXPECT(b.Affected(b.AbFor(u,"chain"),u,4,5).size() == 1, "four tiles is too far");
		grow(u,"chain",0,2);
		EXPECT(b.Affected(b.AbFor(u,"chain"),u,4,5).size() == 2 && b.AbFor(u,"chain").chain == 4, "Long Arc gets there");
		grow(u,"chain",1,2);
		const Resolved bolt = b.AbFor(u,"chain");
		EXPECT(b.CalcHit(bolt,u,one,1,5,2).amount > b.CalcHit(bolt,u,one,1,5,0).amount, "Build Up grows");
		grow(u,"chain",2,1);
		one.ct = 50;
		b.Perform(u,b.AbFor(u,"chain"),4,5);
		EXPECT(one.ct == 30, "Stagger takes 20 CT");
	}
	// Every step shows something on the little board, and the plain words exist.
	{
		Battle b = FlatBoard();
		const Unit& u = U(b,"Seren");
		for (const SkillTree& tree : SkillTrees())
			for (int branch = 0; branch < 3; ++branch)
				for (int step = 0; step < 2; ++step)
				{
					const TreeView view = PreviewTree(u,tree.skill,branch,step);
					EXPECT(view.cells[3][3].hit && view.cells[3][3].damage > 0, tree.steps[branch][step].name);
				}
		const TreeView push = PreviewTree(u,"fireball",0,0);
		EXPECT(push.cells[3][6].arrow.x == 1 && push.cells[0][3].arrow.z == -1, "the board shows the throw");
		EXPECT(u.job.trees.empty(), "looking costs nothing");
	}
}

static void TestPassives()
{
	Battle b = FlatBoard();
	Unit& u = U(b,"Seren");
	u.job.jp = 60;
	EXPECT(!b.Learn(u,"longsight") && b.Learn(u,"manaspring") && u.job.jp == 40 && !b.LearnCost(u,"manaspring"), "only your own classes teach a passive, once");
	u.job.second = "chrono";
	EXPECT(b.Learn(u,"quickening"), "a second class teaches its passive too");
	EXPECT(!WearPassive(u,"steadfast") && WearPassive(u,"manaspring") && u.job.passive == "manaspring", "only a learned one goes on");
	u.mp = 5;
	b.EndTurn(u,true,true);
	EXPECT(u.mp == 5 + SPRING_MP, "MP back at the end of the turn");
	u.mp = u.mpMax - 1;
	b.EndTurn(u,true,true);
	EXPECT(u.mp == u.mpMax, "never above the maximum");
	EXPECT(WearPassive(u,"manaspring") && u.job.passive.empty(), "again takes it off");
	auto after = [&](const char* worn, bool moved, bool acted) {
		u.job.passive = worn;
		u.ct = 100;
		b.EndTurn(u,moved,acted);
		return u.ct;
	};
	EXPECT(after("quickening",true,false) == after("",true,false) + QUICK_CT && after("quickening",true,true) == after("",true,true), "quicker only after a short turn");
	u.job.passive.clear();
	const int bolt = b.AbFor(u,"fireball").range, swing = b.AbFor(u,"attack").range;
	u.job.passive = "longsight";
	EXPECT(b.AbFor(u,"fireball").range == bolt + 1 && b.AbFor(u,"attack").range == swing, "reach for spells, not for a staff");
}

static void TestTraining()
{
	Battle b=Battle::FromStage(Stages()[0],42);
	PartyGear gear=StartingGear();
	auto& u=b.units[0];
	auto pick=[&](int page,std::string id){
		int i=0;
		for (const auto& row:Training(b,u,page))
		{
			if (row.id==id) return Train(b,u,gear,page,i);
			++i;
		}
		return false;
	};
	EXPECT(!pick(2,"steadfast"),"no free passives");
	u.job.jp=120;
	EXPECT(pick(2,"steadfast") && pick(4,"steadfast") && u.sureFooted,"equip footing");
	EXPECT(pick(2,"anchorfall"),"anchor learned");
	auto& foe=U(b, "Snik");
	foe.x=u.x; foe.z=u.z+1; foe.st.broken=2; foe.ct=44;
	b.Perform(u,b.AbFor(u,"anchorfall"),foe.x,foe.z);
	EXPECT(foe.ct==24 && u.st.barrier==6,"steal CT against broken");
	EXPECT(pick(1,"mage") && u.sureFooted && !gear.bag.empty(),"swap preserves passive");
	EXPECT(pick(2,"stormdebt") && pick(3,"anchorfall"),"borrow knight skill");
	foe.hp=foe.hpMax; foe.alive=true; foe.st.charged=2;
	const int before=u.mp;
	b.Perform(u,b.AbFor(u,"stormdebt"),foe.x,foe.z);
	EXPECT(!foe.st.charged && foe.st.slow==2 && u.mp==before-2,"cash in charge");
	EXPECT(pick(1,"cleric") && pick(2,"sunthread"),"thread learned");
	u.hp-=6; u.st.burn=2;
	b.Perform(u,b.AbFor(u,"sunthread"),u.x,u.z);
	EXPECT(!u.st.burn && u.st.barrier==8,"burn converted");
	auto xp=b.CollectXP();
	b.CollectGear(gear);
	auto next=Battle::FromStage(Stages()[1],13,&xp,&gear);
	const auto& saved=next.units[0];
	EXPECT(saved.cls=="cleric" && saved.job.secondary=="anchorfall" && saved.sureFooted && saved.spells.back()=="anchorfall","loadout survives chapter");
	EXPECT(pick(1,"knight") && u.job.secondary.empty(),"no duplicate command");
	EXPECT(!Train(b,foe,gear,1,0),"enemies cannot change jobs");
}

static void TestShower()
{
	Battle b=FlatBoard();
	Unit& m=U(b,"Seren");
	Put(m,2,5);
	b.Paint(3,5,Field::Fire,4,3,m.team);
	b.Rain(4,5,1,4);
	EXPECT(b.FieldAt(3,5)==Field::Wet && b.tiles[5][3].fieldPower==0,"shower puts out fire");
	EXPECT(b.PathTo(m,3,5).size()==1,"wet ground permits a normal stop");
	m.job.learned["conduction"]=1;
	auto arc=b.AbFor(m,"conduction");
	bool bank=false, beyond=false;
	for (auto s : b.AoeTiles(arc,3,5))
	{
		bank |= s.x==6 && s.z==5;
		beyond |= s.x==7 && s.z==5;
	}
	EXPECT(bank && !beyond,"lightning follows rain to first dry bank");
	b.Paint(3,5,Field::Ice,5,0,m.team);
	EXPECT(b.PathTo(m,4,5).size()==2 && b.PathTo(m,3,5).empty(),"freezing rain creates slippery ground");
	b.Rain(3,5,0,8);
	EXPECT(b.FieldAt(3,5)==Field::Ice,"rain cannot overwrite ice");
	b.Paint(4,5,Field::Fire,6,3,m.team);
	EXPECT(b.FieldAt(4,5)==Field::None,"first flame dries grass");
	b.Paint(4,5,Field::Fire,6,3,m.team);
	EXPECT(b.FieldAt(4,5)==Field::Fire,"dry meadow ignites");
	for (int i=0;i<4;++i) b.AgeFields();
	EXPECT(b.FieldAt(5,5)==Field::None,"wet ground dries naturally");
	auto ridge=Battle::FromStage(Stages()[0],117);
	EXPECT(ridge.FieldAt(2,6)==Field::Wet,"Ember Ridge shower");
	ridge.Rain(8,3,1,9);
	EXPECT(ridge.FieldAt(8,3)==Field::None && ridge.tiles[3][9].blocked,"rain preserves bridge and stream");
}

static void TestRankEffects()
{
	for (int rank=1;rank<=3;++rank)
	{
		auto b=Battle::Demo();
		for (auto& row:b.tiles) for (auto& tile:row) { tile.blocked=tile.water=tile.tree=tile.crystal=tile.bridge=false; tile.h=0; }
		auto& mage=U(b,"Seren");
		auto& knight=U(b,"Aldric");
		auto& lys=U(b,"Lys");
		Put(mage,2,3); Put(lys,2,4); Put(knight,3,4);
		auto cast=[&](Unit& u,const char* id,int x,int z) {
			u.mp=u.mpMax;
			u.job.learned[id]=3;
			return b.Perform(u,b.AbFor(u,id,rank),x,z);
		};
		cast(mage,"icewall",5,3);
		auto& wall=b.tiles[3][5];
		EXPECT(wall.wall==7+2*(rank-1) && wall.blocked,"ranked wall created");
		cast(mage,"beacon",4,3);
		auto& beacon=b.tiles[3][4];
		EXPECT(beacon.beaconRank==rank && beacon.boltPower==mage.ma*(rank+3)/2,"beacon stores cast strength");
		auto& target=U(b,"Snik");
		Put(target,4,3);
		const int damage=beacon.boltPower-target.mdef/2;
		for (int i=0;i<2;++i) EXPECT(b.EndTurn(mage,false,false).empty(),"beacon waits");
		auto hits=b.EndTurn(mage,false,false);
		EXPECT(hits.size()==1 && hits[0].amount==damage && !beacon.beaconRank,"beacon strikes once and clears rank");
		for (int i=3;i<7+2*(rank-1);++i) b.EndTurn(mage,false,false);
		EXPECT(!wall.blocked && !wall.wall,"ranked wall expires");
		knight.alive=false; knight.hp=0;
		cast(lys,"rebirth",3,4);
		EXPECT(knight.alive && knight.hp==knight.hpMax*(1+rank)/5,"rebirth scales restored health");
		cast(lys,"veil",3,4);
		EXPECT(knight.st.barrier==14+6*(rank-1),"veil absorbs more damage");
		cast(knight,"intercept",2,4);
		EXPECT(knight.st.cover==rank && knight.st.wardTarget==lys.id,"intercept gains charges");
		cast(knight,"sentinel",3,4);
		EXPECT(knight.st.sentinel==rank,"sentinel gains counters");
	}
}

static void TestRankCoverage()
{
	Battle b=Battle::Demo();
	Battle chapter=Battle::FromStage(Stages()[0],7);
	b.units.push_back(U(chapter,"Rowan"));
	std::set<std::string> sounds, seals;
	for (Unit u : b.units)
	{
		if (u.cls=="goblin" || u.cls=="brute") continue;
		for (const auto& id : u.spells)
		{
			if (Resonance(id)) continue; // one rank for now, by design
			const auto& levels=Abilities().at(id).levels;
			EXPECT(levels.size()==3,"each class skill has three ranks");
			const auto* style=StyleFor(id,u.cls);
			EXPECT(style,"each class skill has an impact");
			if (!style || levels.size()!=3) continue;
			EXPECT(sounds.insert(std::string(style->body)+"/"+style->accent).second,"unique impact pair");
			EXPECT(seals.insert(std::to_string(style->points)+"/"+std::to_string(style->pattern)).second,"unique seal");
			Unit hero=u;
			hero.mp=hero.mpMax;
			for (const auto& school : u.spells) hero.job.learned[school]=3;
			hero.job.learned[id]=1;
			if (hero.team==Team::Player)
			{
				hero.job.jp=29;
				EXPECT(!b.Learn(hero,id) && hero.job.jp==29,"insufficient JP leaves rank I unchanged");
				hero.job.jp=80;
				EXPECT(b.Learn(hero,id) && hero.job.jp==50,"rank II costs 30");
				EXPECT(b.Learn(hero,id) && !hero.job.jp,"rank III costs 50");
				hero.job.jp=100;
				EXPECT(!b.Learn(hero,id) && hero.job.jp==100,"rank cap");
			}
			else hero.job.learned[id]=3;
			for(int rank=1;rank<=3;++rank)
			{
				auto ab=b.AbFor(hero,id,rank);
				EXPECT(ab.lv==rank && ab.mp<=hero.mpMax && ab.mp==levels[rank-1].mp,"selectable and affordable at full MP");
				if(rank>1) EXPECT(ab.mp>levels[rank-2].mp,"increasing MP");
				hero.mp=ab.mp;
				EXPECT(b.AbFor(hero,id).lv==rank,"auto rank respects MP");
			}
		}
	}
}

// Gravity draws foes in: nearest first, up one level at most, down any drop, and ice carries them to the center.
static void TestPull()
{
	auto Fresh = [] {
		Battle b = FlatBoard();
		for (Unit& u : b.units) u.hp = u.hpMax = 500;
		return b;
	};
	{
		Battle b = Fresh();
		Unit& near = U(b, "Snik");
		Unit& far = U(b, "Grub");
		Unit& ally = U(b, "Aldric");
		Put(near, 6, 5);
		Put(far, 7, 5);
		Put(ally, 5, 6);
		const auto moved = b.PullToward(5, 5, 2, 1, Team::Player);
		EXPECT(near.x == 5 && far.x == 6 && moved.size() == 2, "the nearest foe moves first and makes room");
		EXPECT(moved[0].unit == near.id && moved[0].from.x == 6 && moved[0].path.size() == 1, "the pull path is recorded");
		EXPECT(ally.x == 5 && ally.z == 6, "the spared side stays put");
		EXPECT(b.PullToward(5, 5, 2, 2, Team::Player).empty(), "a full center holds the rest where they are");
	}
	{
		Battle b = Fresh();
		Unit& foe = U(b, "Snik");
		Put(foe, 8, 5);
		EXPECT(b.PullToward(5, 5, 2, 2, Team::Player).empty() && foe.x == 8, "out of reach");
		b.PullToward(5, 5, 3, 2, Team::Player);
		EXPECT(foe.x == 6, "two steps, no more");
		Put(foe, 7, 6);
		b.tiles[6][6].blocked = true;
		b.PullToward(5, 5, 3, 1, Team::Player);
		EXPECT(foe.x == 7 && foe.z == 5, "a blocked way in tries the other axis");
	}
	{
		Battle b = Fresh();
		Unit& foe = U(b, "Snik");
		Put(foe, 6, 5);
		b.tiles[5][5].h = 2;
		EXPECT(b.PullToward(5, 5, 2, 1, Team::Player).empty(), "two levels up is a wall");
		b.tiles[5][5].h = 1;
		EXPECT(b.PullToward(5, 5, 2, 1, Team::Player).size() == 1, "one level up is a climb");
		Put(foe, 6, 5);
		b.tiles[5][5].h = 0;
		b.tiles[5][6].h = 5;
		EXPECT(b.PullToward(5, 5, 2, 1, Team::Player).size() == 1, "any drop is allowed");
		Put(foe, 7, 5);
		foe.st.iron = 1;
		EXPECT(b.PullToward(5, 5, 2, 1, Team::Player).empty(), "Iron Resolve holds its ground");
		foe.st.iron = 0;
		foe.st.prison = 1;
		EXPECT(b.PullToward(5, 5, 2, 1, Team::Player).empty(), "Glacial Prison holds its captive");
	}
	{
		Battle b = Fresh();
		Unit& foe = U(b, "Snik");
		for (int x = 2; x <= 8; ++x) b.Paint(x, 5, Field::Ice, 0, 5, Team::Player);
		Put(foe, 8, 5);
		b.PullToward(5, 5, 3, 1, Team::Player);
		EXPECT(foe.x == 5, "ice carries a foe to the center, where the well catches it");
		Put(foe, 8, 5);
		b.PullToward(5, 5, 3, 1, Team::Player, false);
		EXPECT(foe.x == 1, "without the catch it slides across and off the far end");
		Put(foe, 8, 5);
		foe.sureFooted = true;
		b.PullToward(5, 5, 3, 1, Team::Player);
		EXPECT(foe.x == 7, "sure feet take one step");
	}
}

static void TestTimeMage()
{
	// time magic belongs to the Time Mage; the White Mage keeps none of it
	{
		for (const Stage& stage : Stages())
		{
			const Battle b = Battle::FromStage(stage, 7);
			int mages = 0;
			for (const Unit& u : b.units)
			{
				int time = 0;
				for (const std::string& id : u.spells) time += TimeMagic(id);
				if (u.cls != "chrono") { EXPECT(time == 0 && u.job.second != "chrono", "nobody else sets out with time magic"); continue; }
				++mages;
				EXPECT(u.name == "Orin" && u.team == Team::Player && time == 3, "the Time Mage brings Haste, Slow and Gravity Well");
				EXPECT(!b.tiles[u.z][u.x].blocked && b.UnitAt(u.x, u.z) == &u, "a free tile to stand on");
				EXPECT(!b.Reachable(u).empty(), "and a way off it");
			}
			EXPECT(mages == 1, "one Time Mage in every chapter");
		}
		EXPECT(SecondKit("slow") == "chrono" && SecondKit("gale") == "shaper" && SecondKit("fireball").empty(), "each second kit knows its own skills");
	}
	// a fifth party member makes every enemy one step tougher, and only while they are in the roster
	{
		for (const Stage& stage : Stages())
		{
			Stage four = stage;
			four.units.erase(std::remove_if(four.units.begin(), four.units.end(), [](const StageUnit& u) { return std::string(u.name) == "Orin"; }), four.units.end());
			Battle five = Battle::FromStage(stage, 7), before = Battle::FromStage(four, 7);
			for (const Unit& u : before.units)
			{
				const Unit& now = U(five, u.name.c_str());
				const int step = u.team == Team::Enemy ? 1 : 0;
				EXPECT(now.hpMax == u.hpMax + 6 * step && now.hp == now.hpMax && now.pa == u.pa + step, "enemies match the party's size");
			}
		}
	}
	// anyone can train as one, or borrow the kit; progress carries over
	{
		Battle b = Battle::FromStage(Stages()[0], 7);
		PartyGear gear = StartingGear();
		Unit& lys = U(b, "Lys");
		auto pick = [&](Unit& u, int page, const char* id) {
			const auto rows = Training(b, u, page);
			for (int r = 0; r < static_cast<int>(rows.size()); ++r) if (rows[r].id == id) return Train(b, u, gear, page, r);
			return false;
		};
		EXPECT(pick(lys, 3, "chrono") && lys.job.second == "chrono" && b.AbFor(lys, "haste").lv == 1, "the kit can still be borrowed");
		EXPECT(pick(lys, 1, "chrono") && lys.cls == "chrono" && lys.job.second.empty(), "or taken as the main class");
		EXPECT(std::count(lys.spells.begin(), lys.spells.end(), "haste") == 1, "never listed twice");
		EXPECT(pick(lys, 1, "cleric") && std::find(lys.spells.begin(), lys.spells.end(), "haste") == lys.spells.end(), "a White Mage again, without time magic");
		Unit& orin = U(b, "Orin");
		orin.job.jp = 30;
		EXPECT(b.Learn(orin, "haste"), "the Time Mage ranks up");
		const PartyXP xp = b.CollectXP();
		Battle next = Battle::FromStage(Stages()[1], 7, &xp);
		EXPECT(U(next, "Orin").cls == "chrono" && next.AbFor(U(next, "Orin"), "haste").lv == 2, "and keeps it in the next chapter");
	}
	// haste and slow change the clock and clear each other; neither touches movement
	{
		Battle b = FlatBoard();
		Unit& lys = U(b, "Lys"); // any caster will do
		lys.spells = {"haste", "slow", "gravwell"};
		Unit& ally = U(b, "Aldric");
		Unit& foe = U(b, "Snik");
		Put(lys, 3, 5);
		Put(ally, 4, 5);
		Put(foe, 6, 5);
		lys.mp = lys.mpMax = 200;
		const int spd = b.EffSpd(ally), foeSpd = b.EffSpd(foe);
		const size_t tiles = b.Reachable(foe).size();
		b.Perform(lys, b.AbFor(lys, "haste"), 4, 5);
		EXPECT(ally.st.haste == 3 && b.EffSpd(ally) == (spd * 3 + 1) / 2, "haste is half again as fast");
		b.Perform(lys, b.AbFor(lys, "slow"), 6, 5);
		EXPECT(foe.st.slow == 2 && b.EffSpd(foe) < foeSpd, "slow drags a foe's clock");
		EXPECT(b.Reachable(foe).size() == tiles, "slow leaves movement alone");
		for (int k = 0; k < 4; ++k) b.Perform(lys, b.AbFor(lys, "slow"), 6, 5);
		EXPECT(foe.st.slow == 4, "more slow lasts longer, up to four turns");
		Battle::ApplyHaste(foe, 3);
		EXPECT(foe.st.slow == 0 && foe.st.haste == 0, "haste only clears a slow");
		Battle::ApplySlow(ally, 2);
		EXPECT(ally.st.slow == 0 && ally.st.haste == 0, "slow only clears a haste");
		Battle::ApplyHaste(ally, 1);
		b.TickStatus(ally);
		EXPECT(ally.st.haste == 0, "haste runs down on the unit's own turn");
		const int mp = lys.mp;
		b.Perform(lys, b.AbFor(lys, "haste"), 6, 5);
		b.Perform(lys, b.AbFor(lys, "slow"), 4, 5);
		EXPECT(foe.st.haste == 0 && ally.st.slow == 0 && lys.mp == mp, "wrong side: nothing happens and nothing is spent");
	}
	// the forecast lets a condition run out where it really will
	{
		Battle b = FlatBoard();
		for (Unit& u : b.units) u.alive = u.name == "Aldric" || u.name == "Snik";
		Unit& ally = U(b, "Aldric");
		Unit& foe = U(b, "Snik");
		ally.spd = foe.spd = 8;
		ally.ct = foe.ct = 0;
		auto Turns = [&](int id) { const auto order = b.PredictOrder(-1, 24); return static_cast<int>(std::count(order.begin(), order.end(), id)); };
		EXPECT(Turns(ally.id) == 12, "even clocks share the turns");
		ally.st.haste = 3;
		const int brief = Turns(ally.id);
		ally.st.haste = 99;
		EXPECT(brief == 13 && Turns(ally.id) > brief, "three hasted turns buy one more turn, then the clock is normal");
		ally.st.haste = 0;
		foe.st.slow = 2;
		EXPECT(Turns(foe.id) == 11, "two slowed turns cost one, then the clock is normal");
	}
	// Gravity Well hurts, then gathers
	{
		Battle b = FlatBoard();
		Unit& lys = U(b, "Lys"); // any caster will do
		lys.spells = {"haste", "slow", "gravwell"};
		Unit& ally = U(b, "Aldric");
		Unit& one = U(b, "Snik");
		Unit& two = U(b, "Grub");
		Put(lys, 2, 5);
		Put(ally, 5, 6);
		Put(one, 4, 5);
		Put(two, 7, 5);
		one.hp = one.hpMax = two.hp = two.hpMax = 300;
		const int allyHp = ally.hp;
		const ActionResult r = b.Perform(lys, b.AbFor(lys, "gravwell"), 5, 5);
		EXPECT(r.hits.size() == 2 && r.shoves.size() == 2 && r.pushed.size() == 2, "both foes are hit and pulled");
		EXPECT(one.x == 5 && two.x == 6 && one.hp < 300 && two.hp < 300, "they end up side by side");
		EXPECT(ally.hp == allyHp && ally.z == 6, "allies are spared");
	}
}

static void TestLandshaper()
{
	// Rowan sets out with the second class, on top of the bow
	{
		Battle b = Battle::FromStage(Stages()[0], 5);
		Unit& m = U(b, "Rowan");
		EXPECT(m.job.second == "shaper" && b.AbFor(m, "downpour").lv == 1 && b.AbFor(m, "landswrath").lv == 1, "second class ready to use");
		EXPECT(b.AbFor(m, "pinshot").lv == 1, "main class kept");
		EXPECT(m.mpMax == 26 && m.mp == 26, "MP for four rains");
		EXPECT(U(b, "Seren").job.second.empty() && !b.LearnCost(U(b, "Seren"), "gale"), "Seren is a Black Mage only");
		m.job.jp = 30;
		EXPECT(b.Learn(m, "gale") && b.AbFor(m, "gale").lv == 2, "second class ranks up");
	}
	// soak, freeze the whole puddle from one end, then blow someone along it
	{
		Battle b = FlatBoard();
		Unit& m = U(b, "Seren");
		Unit& g = U(b, "Snik");
		Unit& a = U(b, "Aldric");
		Put(m, 1, 5);
		Put(a, 4, 5);
		Put(g, 5, 6);
		m.mp = 48;
		const int ally = a.hp;
		const ActionResult rain = b.Perform(m, b.AbFor(m, "downpour"), 4, 5);
		EXPECT(rain.fields.size() == 5 && b.FieldAt(5, 5) == Field::Wet, "rain soaks a cross");
		EXPECT(a.hp == ally, "the land spares allies");
		b.Paint(6, 5, Field::Wet, 12, 0, m.team);
		b.Paint(9, 5, Field::Wet, 12, 0, m.team);
		b.Perform(m, b.AbFor(m, "flashfreeze"), 3, 5);
		EXPECT(b.FieldAt(3, 5) == Field::Ice && b.FieldAt(6, 5) == Field::Ice && b.FieldAt(4, 6) == Field::Ice, "one tile freezes the puddle");
		EXPECT(b.FieldAt(9, 5) == Field::Wet, "a separate puddle stays wet");
		Put(a, 11, 0);
		Put(g, 2, 5);
		g.hp = g.hpMax = 500;
		const ActionResult wind = b.Perform(m, b.AbFor(m, "gale"), 2, 5);
		EXPECT(g.x == 7 && g.z == 5, "a shoved unit slides to the end of the ice");
		EXPECT(wind.shoves.size() == 1 && wind.shoves[0].path.size() == 5 && wind.shoves[0].from.x == 2, "shove path recorded");
		Put(g, 2, 5);
		g.sureFooted = true;
		b.Perform(m, b.AbFor(m, "gale"), 2, 5);
		EXPECT(g.x == 3, "sure feet stop at once");
		g.sureFooted = false;
		Put(g, 2, 5);
		Put(a, 6, 5);
		b.Perform(m, b.AbFor(m, "gale"), 2, 5);
		EXPECT(g.x == 5, "the slide stops at another unit");
	}
	// the kit: Stone Pillar is in, Flash Freeze has gone to whoever brings ice
	{
		std::vector<std::string> kit;
		Battle b = Battle::FromStage(Stages()[0], 5);
		for (const std::string& id : U(b, "Rowan").spells) if (Landshaping(id)) kit.push_back(id);
		EXPECT(kit.size() == 5 && std::count(kit.begin(), kit.end(), "stonepillar") == 1 && std::count(kit.begin(), kit.end(), "flashfreeze") == 0, "five skills, no freeze of its own");
	}
	// Stone Pillar blocks the way, stops a slide, smothers fire and crumbles
	{
		Battle b = FlatBoard();
		Unit& m = U(b, "Rowan");
		Unit& g = U(b, "Snik");
		Put(m, 1, 5);
		Put(g, 2, 5);
		m.mp = m.mpMax = 200;
		g.hp = g.hpMax = 500;
		for (int x = 3; x <= 8; ++x) b.Paint(x, 5, Field::Ice, 12, 0, m.team);
		const Resolved pillar = b.AbFor(m, "stonepillar");
		EXPECT(!b.ValidTarget(pillar, m, 2, 5), "not on top of someone");
		const int mp = m.mp;
		EXPECT(b.Perform(m, pillar, 2, 5).hits.empty() && m.mp == mp && !b.tiles[5][2].wall, "a refused cast is free");
		const ActionResult r = b.Perform(m, pillar, 5, 5);
		EXPECT(b.tiles[5][5].blocked && b.tiles[5][5].stone && b.FieldAt(5, 5) == Field::None && r.fields.size() == 1, "the rock stands and clears its tile");
		EXPECT(m.mp == mp - 6 && r.jpEarned == 10, "costs 6 MP and earns JP");
		EXPECT(!b.ValidTarget(pillar, m, 5, 5), "one rock per tile");
		b.Perform(m, b.AbFor(m, "gale"), 2, 5);
		EXPECT(g.x == 4 && g.z == 5, "the slide stops at the rock");
		for (int i = 0; i < 6; ++i) b.EndTurn(m, false, false);
		EXPECT(b.tiles[5][5].blocked, "stands for six turns after the caster's");
		b.EndTurn(m, false, false);
		EXPECT(!b.tiles[5][5].blocked && !b.tiles[5][5].stone && !b.tiles[5][5].wall, "then crumbles");
		b.Paint(3, 7, Field::Holy, 12, 3, m.team);
		EXPECT(!b.ValidTarget(pillar, m, 3, 7), "holy ground refuses it");
		m.job.learned["stonepillar"] = 3;
		b.Perform(m, b.AbFor(m, "stonepillar"), 3, 6);
		EXPECT(b.tiles[6][3].wall == 11, "level 3 stands longer");
	}
	// Gale spreads fire downwind, one tile per level, and only where it can burn
	{
		Battle b = FlatBoard();
		b.vegetated = true;
		for (auto& row : b.tiles) for (Tile& t : row) t.grass = true;
		Unit& m = U(b, "Rowan");
		Unit& g = U(b, "Snik");
		Put(m, 1, 5);
		Put(g, 11, 11);
		m.mp = m.mpMax = 200;
		EXPECT(!b.ValidTarget(b.AbFor(m, "gale"), m, 3, 5), "nothing to blow on");
		b.Paint(3, 5, Field::Fire, 5, 4, m.team);
		EXPECT(!b.ValidTarget(b.AbFor(m, "gale"), m, 2, 5), "the wind has to reach the fire");
		EXPECT(b.ValidTarget(b.AbFor(m, "gale"), m, 3, 5), "fire can be fanned with nobody there");
		const ActionResult one = b.Perform(m, b.AbFor(m, "gale"), 3, 5);
		EXPECT(one.fields.size() == 1 && b.FieldAt(4, 5) == Field::Fire && b.FieldAt(5, 5) == Field::None, "level 1 spreads one tile");
		EXPECT(b.tiles[5][4].fieldPower == 4 && b.tiles[5][4].fieldTurns == 5, "it burns like the fire it came from");
		m.job.learned["gale"] = 3;
		b.Paint(7, 5, Field::Wet, 12, 0, m.team);
		const ActionResult three = b.Perform(m, b.AbFor(m, "gale"), 4, 5);
		EXPECT(three.fields.size() == 2 && b.FieldAt(6, 5) == Field::Fire && b.FieldAt(7, 5) == Field::Wet && b.FieldAt(8, 5) == Field::None, "wet ground stops it");
		// a foe shoved out of the fire has it follow them
		Battle c = FlatBoard();
		c.vegetated = true;
		for (auto& row : c.tiles) for (Tile& t : row) t.grass = true;
		Unit& r = U(c, "Rowan");
		Unit& f = U(c, "Snik");
		Put(r, 1, 5);
		Put(f, 3, 5);
		f.hp = f.hpMax = 500;
		c.Paint(3, 5, Field::Fire, 1, 4, r.team);
		c.Perform(r, c.AbFor(r, "gale"), 3, 5);
		EXPECT(f.x == 4 && c.FieldAt(4, 5) == Field::Fire && c.tiles[5][4].fieldTurns == FIREBALL_TURNS, "the flames chase the foe");
		c.EndTurn(r, false, true);
		EXPECT(c.FieldAt(3, 5) == Field::None && c.FieldAt(4, 5) == Field::Fire, "embers catch before the old fire dies");
	}
	// a knight's shove slides them too, and Frost Lance also freezes a puddle without hurting who stands in it
	{
		Battle b = FlatBoard();
		Unit& a = U(b, "Aldric");
		Unit& m = U(b, "Seren");
		Unit& g = U(b, "Grub");
		Unit& s = U(b, "Snik");
		Put(a, 1, 8);
		Put(g, 2, 8);
		for (int x = 3; x <= 6; ++x) b.Paint(x, 8, Field::Wet, 12, 0, a.team);
		Put(m, 3, 3);
		Put(s, 6, 8);
		const int hp = s.hp;
		b.Perform(m, b.AbFor(m, "frost"), 3, 8);
		EXPECT(b.FieldAt(6, 8) == Field::Ice && s.hp == hp, "puddle freezes, bystander unhurt");
		Put(s, 11, 11);
		a.job.learned["bash"] = 1;
		g.hp = g.hpMax = 500;
		b.Perform(a, b.AbFor(a, "bash"), 2, 8);
		EXPECT(g.x == 7 && g.z == 8, "bash sends them down the ice");
	}
	// map water still freezes tile by tile
	{
		Battle b = FlatBoard();
		Unit& m = U(b, "Seren");
		Put(m, 1, 5);
		for (int x = 4; x <= 6; ++x) { b.tiles[5][x].water = true; b.tiles[5][x].blocked = true; }
		b.Perform(m, b.AbFor(m, "flashfreeze"), 4, 5);
		EXPECT(b.FieldAt(4, 5) == Field::Ice && b.FieldAt(5, 5) == Field::None && b.tiles[5][5].blocked, "rivers freeze one tile at a time");
	}
	// Land's Wrath and Rockfall
	{
		Battle b = FlatBoard();
		Unit& m = U(b, "Seren");
		Unit& g = U(b, "Morg");
		Put(m, 3, 5);
		Put(g, 6, 5);
		m.mp = m.mpMax = 200;
		g.hp = g.hpMax = 900;
		const Resolved wrath = b.AbFor(m, "landswrath");
		const int plain = b.CalcHit(wrath, m, g, 3, 5, 0).amount;
		b.Paint(6, 5, Field::Wet, 12, 0, m.team);
		EXPECT(b.CalcHit(wrath, m, g, 3, 5, 0).amount > plain, "changed ground hits harder");
		b.Perform(m, wrath, 6, 5);
		EXPECT(g.st.slow == 2, "wet ground slows");
		b.Paint(6, 5, Field::Ice, 12, 0, m.team);
		b.Perform(m, wrath, 6, 5);
		EXPECT(g.st.prison == 1, "ice roots");
		b.Perform(m, b.AbFor(m, "rockfall"), 6, 5);
		EXPECT(b.tiles[5][6].rubble == 8 && b.FieldAt(6, 5) == Field::None, "rocks break ice and leave rubble");
		b.Perform(m, wrath, 6, 5);
		EXPECT(g.st.broken == 2, "rubble breaks armor");
		EXPECT(b.ValidTarget(b.AbFor(m, "rockfall"), m, 3, 8) && !b.ValidTarget(wrath, m, 3, 8), "rocks can land on empty ground");
	}
	// Vael uses both on empty ground when it sets something up, and only when a foe is near
	{
		Battle b = FlatBoard();
		Unit& v = U(b, "Vael");
		EXPECT(b.AbFor(v, "downpour").lv == 1 && b.AbFor(v, "flashfreeze").lv == 1, "Vael has water and ice");
		for (Unit& o : b.units) if (o.name != "Vael" && o.name != "Aldric") o.alive = false;
		Unit& a = U(b, "Aldric");
		Put(v, 10, 5);
		Put(a, 1, 5);
		v.move = 0;
		v.mp = 50;
		EXPECT(!b.PlanAI(v.id).act, "no rain on ground nobody is near");
		for (int x = 2; x <= 7; ++x) b.Paint(x, 5, Field::Wet, 12, 0, v.team);
		Put(a, 5, 7);
		AIPlan p = b.PlanAI(v.id);
		EXPECT(p.act && p.abilityId == "flashfreeze", "Vael freezes a puddle near a foe");
	}
	// handing the second class over, and carrying it into the next battle
	{
		Battle b = Battle::FromStage(Stages()[0], 5);
		PartyGear gear = StartingGear();
		auto toggle = [&](Unit& u) {
			const auto rows = Training(b, u, 3);
			for (int i = 0; i < static_cast<int>(rows.size()); ++i)
				if (rows[static_cast<size_t>(i)].id == "shaper") return Train(b, u, gear, 3, i);
			return false;
		};
		Unit& m = U(b, "Rowan");
		Unit& a = U(b, "Aldric");
		EXPECT(toggle(m) && !m.st.slow && !b.LearnCost(m, "gale"), "taken off");
		EXPECT(toggle(a) && b.LearnCost(a, "gale") == 30, "given to another hero");
		const PartyXP xp = b.CollectXP();
		Battle next = Battle::FromStage(Stages()[1], 6, &xp);
		EXPECT(U(next, "Rowan").job.second.empty() && !next.LearnCost(U(next, "Rowan"), "gale"), "stays off next battle");
		EXPECT(U(next, "Aldric").job.second == "shaper" && next.LearnCost(U(next, "Aldric"), "gale") == 30, "stays on next battle");
	}
}

static void TestFirePush()
{
	// a blast throws everyone outward, allies included; the unit in the middle flies away from the caster
	{
		Battle b = FlatBoard();
		Unit& m = U(b, "Seren");
		Unit& mid = U(b, "Snik");
		Unit& side = U(b, "Grub");
		Unit& ally = U(b, "Aldric");
		Put(m, 1, 5); Put(mid, 5, 5); Put(side, 5, 6); Put(ally, 4, 5);
		for (Unit* u : {&mid, &side, &ally}) u->hp = u->hpMax = 500;
		const ActionResult r = b.Perform(m, b.AbFor(m, "fireball"), 5, 5);
		EXPECT(mid.x == 6 && mid.z == 5, "the unit at the centre is thrown away from the caster");
		EXPECT(side.x == 5 && side.z == 7, "a unit beside the centre is thrown outward");
		EXPECT(ally.x == 3 && ally.z == 5, "a blast throws allies too");
		EXPECT(r.shoves.size() == 3 && r.pushed.size() == 3, "each shove is reported");
		EXPECT(b.FieldAt(5, 5) == Field::Fire, "the ground still burns");
	}
	// a corner has two ways out: along the cast first, the other when that is blocked
	{
		Battle b = FlatBoard();
		Unit& m = U(b, "Seren");
		Unit& g = U(b, "Snik");
		Put(m, 1, 5); Put(g, 6, 6);
		g.hp = g.hpMax = 500;
		m.mp = m.mpMax = 200;
		b.Perform(m, b.AbFor(m, "fireball"), 5, 5);
		EXPECT(g.x == 7 && g.z == 6, "a corner unit goes along the cast");
		Put(g, 6, 6);
		b.tiles[6][7].blocked = true;
		b.Perform(m, b.AbFor(m, "fireball"), 5, 5);
		EXPECT(g.x == 6 && g.z == 7, "a blocked corner unit goes the other way out");
	}
	// ice slides, and what holds a unit still
	{
		Battle b = FlatBoard();
		Unit& m = U(b, "Seren");
		Unit& g = U(b, "Snik");
		Put(m, 1, 5); Put(g, 3, 5);
		g.hp = g.hpMax = 500;
		m.mp = m.mpMax = 300;
		m.job.learned["cinder"] = 1;
		for (int x = 4; x <= 6; ++x) b.Paint(x, 5, Field::Ice, LASTING, 0, m.team);
		const Resolved ember = b.AbFor(m, "cinder");
		const ActionResult r = b.Perform(m, ember, 3, 5);
		EXPECT(g.x == 7 && r.shoves.size() == 1 && r.shoves[0].path.size() == 4, "a fire shove onto ice becomes a slide");
		Put(g, 3, 5); g.st.iron = 3;
		b.Perform(m, ember, 3, 5);
		EXPECT(g.x == 3, "Iron Resolve holds against fire");
		g.st.iron = 0; g.st.prison = 1;
		b.Perform(m, ember, 3, 5);
		EXPECT(g.x == 3, "Glacial Prison holds against fire");
		g.st.prison = 0; b.tiles[5][4].h = b.tiles[5][3].h + 2;
		b.Perform(m, ember, 3, 5);
		EXPECT(g.x == 3, "a cliff stops the shove");
	}
	// a ring around the caster leaves the caster in place, and frost doesn't push
	{
		Battle b = FlatBoard();
		Unit& m = U(b, "Seren");
		Unit& g = U(b, "Snik");
		Put(m, 5, 5); Put(g, 5, 4);
		g.hp = g.hpMax = 500;
		m.mp = m.mpMax = 200;
		m.job.learned["flare"] = 1;
		b.Perform(m, b.AbFor(m, "flare"), 5, 5);
		EXPECT(g.x == 5 && g.z == 3 && m.x == 5 && m.z == 5, "Flare Ring throws neighbours outward");
		b.Perform(m, b.AbFor(m, "frost"), 5, 3);
		EXPECT(g.z == 3, "frost does not shove");
	}
}

static void TestThunder()
{
	// dry: less Move through the target's next turn
	{
		Battle b = FlatBoard();
		Unit& m = U(b, "Seren");
		Unit& g = U(b, "Snik");
		Put(m, 1, 5); Put(g, 4, 5);
		g.hp = g.hpMax = 500;
		m.mp = m.mpMax = 200;
		const size_t before = b.Reachable(g).size();
		const ActionResult r = b.Perform(m, b.AbFor(m, "chain"), 4, 5);
		EXPECT(g.st.numb == 1 && !g.st.paralyzed && r.numbed == std::vector<int>({g.id}), "dry thunder numbs");
		EXPECT(Battle::EffMove(g) == g.move - NUMB_MOVE && b.Reachable(g).size() < before, "numb units reach less");
		b.EndTurn(m, false, true);
		EXPECT(g.st.numb == 1, "another unit's turn does not use it up");
		b.EndTurn(g, true, true);
		EXPECT(!g.st.numb && Battle::EffMove(g) == g.move, "gone after one turn");
		Unit slowpoke = g;
		slowpoke.move = 2; slowpoke.st.numb = 1;
		EXPECT(Battle::EffMove(slowpoke) == 1, "always one step left");
		slowpoke.move = 0;
		EXPECT(Battle::EffMove(slowpoke) == 0, "never adds Move");
	}
	// wet: the next turn is lost, then one free turn of immunity
	{
		Battle b = FlatBoard();
		Unit& m = U(b, "Seren");
		Unit& g = U(b, "Snik");
		Put(m, 1, 5); Put(g, 4, 5);
		g.hp = g.hpMax = 500;
		m.mp = m.mpMax = 200;
		b.Paint(4, 5, Field::Wet, LASTING, 0, m.team);
		const Resolved bolt = b.AbFor(m, "chain");
		const ActionResult r = b.Perform(m, bolt, 4, 5);
		EXPECT(g.st.paralyzed == 1 && !g.st.numb && r.paralyzed == std::vector<int>({g.id}), "thunder on wet ground paralyzes");
		EXPECT(b.Reachable(g).empty(), "paralyzed units can't move");
		b.MoveUnit(g, {{5, 5}});
		EXPECT(g.x == 4, "a forced move is refused");
		const AIPlan plan = b.PlanAI(g.id);
		EXPECT(!plan.move && !plan.act, "the AI knows it can't do anything");
		const int hp = m.hp;
		Put(m, 5, 5);
		EXPECT(b.Perform(g, b.AbFor(g, "attack"), 5, 5).hits.empty() && m.hp == hp, "paralyzed units can't act");
		Put(m, 1, 5);
		b.EndTurn(g, false, false);
		EXPECT(!g.st.paralyzed && g.st.steady, "one turn only");
		b.Perform(m, bolt, 4, 5);
		EXPECT(!g.st.paralyzed && g.st.numb, "no paralysis twice in a row, only numb");
		b.EndTurn(g, true, true);
		b.Perform(m, bolt, 4, 5);
		EXPECT(g.st.paralyzed == 1, "open to it again after a free turn");
	}
	// frozen water doesn't conduct; Storm Beacon counts as thunder; cures work
	{
		Battle b = FlatBoard();
		Unit& m = U(b, "Seren");
		Unit& g = U(b, "Snik");
		Put(m, 1, 5); Put(g, 4, 5);
		g.hp = g.hpMax = 500;
		m.mp = m.mpMax = 200;
		b.tiles[5][4].water = true;
		b.tiles[5][4].field = Field::Ice;
		EXPECT(!b.WouldParalyze(g), "ice over water doesn't conduct");
		b.tiles[5][4].water = false;
		b.tiles[5][4].field = Field::Wet;
		b.tiles[5][4].fieldTurns = LASTING;
		b.tiles[5][4].beacon = 1;
		b.tiles[5][4].boltPower = 10;
		b.EndTurn(m, false, false);
		EXPECT(g.st.paralyzed == 1, "a Storm Beacon paralyzes on wet ground");
		Unit& healer = U(b, "Lys");
		Unit& ally = U(b, "Aldric");
		EXPECT(healer.cls == "cleric", "found the healer");
		Put(healer, 1, 8); Put(ally, 2, 8);
		ally.st.numb = ally.st.paralyzed = 1;
		healer.job.learned["purify"] = 1;
		b.Perform(healer, b.AbFor(healer, "purify"), 2, 8);
		EXPECT(!ally.st.numb && !ally.st.paralyzed, "Purify clears thunder");
	}
}

static void TestAIElementForces()
{
	// a shove into standing fire is worth more than the same hit without it
	{
		Battle b = FlatBoard();
		Unit& foe = U(b, "Snik");
		Unit& hero = U(b, "Aldric");
		for (Unit& u : b.units) if (u.id != foe.id && u.id != hero.id) u.alive = false;
		Put(foe, 1, 5); Put(hero, 4, 5);
		foe.move = 0;
		hero.hp = hero.hpMax = 500;
		foe.spells = {"cinder"};
		foe.job.learned["cinder"] = 1;
		foe.mp = foe.mpMax = 100;
		foe.ma = 10;
		const float plain = b.PlanAI(foe.id).value;
		b.Paint(5, 5, Field::Fire, LASTING, 9, foe.team);
		const AIPlan plan = b.PlanAI(foe.id);
		EXPECT(plan.act && plan.abilityId == "cinder" && plan.value > plain, "the AI values a shove into fire");
		EXPECT(hero.x == 4 && hero.z == 5, "planning leaves everyone where they stood");
	}
	// lightning on a wet target is worth more than on a dry one
	{
		Battle b = FlatBoard();
		Unit& foe = U(b, "Snik");
		Unit& hero = U(b, "Aldric");
		for (Unit& u : b.units) if (u.id != foe.id && u.id != hero.id) u.alive = false;
		Put(foe, 1, 5); Put(hero, 4, 5);
		foe.move = 0;
		hero.hp = hero.hpMax = 500;
		foe.spells = {"fulgur"};
		foe.job.learned["fulgur"] = 1;
		foe.mp = foe.mpMax = 100;
		foe.ma = 10;
		const float dry = b.PlanAI(foe.id).value;
		b.Paint(4, 5, Field::Wet, LASTING, 0, foe.team);
		const float wet = b.PlanAI(foe.id).value;
		EXPECT(wet > dry, "the AI prefers a wet target");
		hero.st.steady = 1;
		EXPECT(b.PlanAI(foe.id).value < wet, "but not one that just recovered");
	}
}

int main()
{
	TestPull();
	TestTimeMage();
	TestFirePush();
	TestThunder();
	TestAIElementForces();
	TestLandshaper();
	TestTraining();
	TestRankEffects();
	TestRankCoverage();
	TestCutIn();
	TestShower();
	TestValorGrace();
	TestElementVariants();
	TestRiverArt();
	TestTileKit();
	TestResonance();
	TestPassives();
	TestSkillTree();
	TestSkillTags();
	TestMap();
	TestMovement();
	TestCombatMath();
	TestAbilities();
	TestBattlefield();
	TestMastery();
	TestWhiteMastery();
	TestKnightPaths();
	TestStatusesAndTurns();
	TestWhiteMagic();
	TestStormSpells();
	TestFireballSquare();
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
	TestEquipment();
	std::printf("%d passed, %d failed\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
