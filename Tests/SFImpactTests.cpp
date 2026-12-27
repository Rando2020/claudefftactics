// Standalone tests for how a struck body moves. Build: g++ -std=c++17 Tests/SFImpactTests.cpp
#include "../Source/Splatfall/Core/SFImpact.h"
#include <cstdio>

static int Failed = 0, Passed = 0;
#define EXPECT(cond, msg) \
	do { if (cond) ++Passed; else { ++Failed; std::printf("FAIL %d  %s\n", __LINE__, msg); } } while (0)

using namespace sf;

struct Peak { float along = 0.f, back = 0.f, lift = 0.f, lean = 0.f, squash = 0.f, side = 0.f; };

static Peak Run(BodyReaction& b, float dt = 1.f / 60.f, float seconds = 2.f)
{
	Peak p;
	for (float t = 0.f; t < seconds; t += dt)
	{
		b.Step(dt);
		p.along = std::max(p.along, b.x);
		p.back = std::min(p.back, b.x);
		p.lift = std::max(p.lift, b.lift);
		p.lean = std::max(p.lean, b.lean);
		p.squash = std::max(p.squash, b.squash);
		p.side = std::max(p.side, std::fabs(b.z));
		EXPECT(b.lift >= 0.f, "never sinks into the ground");
	}
	return p;
}

int main()
{
	{
		BodyReaction light, heavy;
		light.Strike(1.f, 0.f, .3f, Blow::Blunt);
		heavy.Strike(1.f, 0.f, 1.f, Blow::Blunt);
		const Peak a = Run(light), b = Run(heavy);
		EXPECT(a.along > 2.f, "a light hit is visible");
		EXPECT(b.along > a.along * 1.8f && b.lean > a.lean, "a harder hit throws the body farther");
		EXPECT(b.along <= BodyReaction::MAX_OFFSET, "the body stays on its tile");
		EXPECT(b.side < .01f, "recoil follows the blow");
		EXPECT(heavy.Resting() && heavy.x == 0.f && heavy.lift == 0.f && heavy.lean == 0.f, "and settles exactly where it stood");
	}
	{
		BodyReaction small, big;
		small.mass = .8f; big.mass = 1.6f;
		small.Strike(1.f, 0.f, .6f, Blow::Blunt);
		big.Strike(1.f, 0.f, .6f, Blow::Blunt);
		EXPECT(Run(small).along > Run(big).along * 1.4f, "heavy units give less ground");
	}
	{
		float at[3]; int i = 0;
		for (float fps : {30.f, 60.f, 144.f}) { BodyReaction b; b.Strike(1.f, 0.f, .8f, Blow::Fire); at[i++] = Run(b, 1.f / fps).along; }
		EXPECT(std::fabs(at[0] - at[2]) < 2.f && std::fabs(at[1] - at[2]) < 1.5f, "same reaction at any frame rate");
	}
	{
		BodyReaction fire, blunt, frost, bolt, pull, holy;
		fire.Strike(1.f, 0.f, .8f, Blow::Fire);
		blunt.Strike(1.f, 0.f, .8f, Blow::Blunt);
		frost.Strike(1.f, 0.f, .8f, Blow::Frost);
		bolt.Strike(1.f, 0.f, .8f, Blow::Thunder);
		pull.Strike(-1.f, 0.f, .8f, Blow::Gravity);
		holy.Strike(1.f, 0.f, .8f, Blow::Holy);
		const Peak f = Run(fire), k = Run(blunt), c = Run(frost), t = Run(bolt), g = Run(pull), h = Run(holy);
		EXPECT(f.lift > k.lift * 1.5f, "fire lifts them off their feet");
		EXPECT(c.along < k.along * .6f && c.lift == 0.f, "frost locks the body");
		EXPECT(t.side > 5.f, "thunder makes them convulse");
		EXPECT(g.back < -8.f, "gravity drags them toward the well");
		EXPECT(h.squash > k.squash * 1.5f && h.lean < 3.f, "holy light presses them straight down");
	}
	{
		BodyReaction s;
		s.Slam(1.f, 0.f, 1.f);
		const Peak p = Run(s);
		EXPECT(p.along <= BodyReaction::WALL_GAP + .01f, "a blocked shove stops at the obstacle");
		EXPECT(p.back < -2.f, "and rebounds off it");
		EXPECT(p.squash > .08f && s.Resting(), "with a crunch");
	}
	{
		BodyReaction b;
		b.Strike(0.f, 0.f, .7f, Blow::Blunt);
		EXPECT(Run(b).squash > 0.f && b.x == 0.f, "a blow with no direction still lands");
		b.Strike(1.f, 0.f, 0.f, Blow::Fire);
		b.Step(0.f); b.Step(-1.f); b.Step(10.f);
		EXPECT(b.Resting(), "odd inputs are safe");
		b.mass = 0.f;
		b.Strike(3.f, 4.f, 9.f, Blow::Blunt);
		b.Step(.05f);
		EXPECT(std::isfinite(b.x) && std::isfinite(b.z), "no division by zero mass");
	}
	{
		BodyReaction b;
		b.Land(.8f);
		EXPECT(Run(b).squash > .04f && b.Resting(), "touching down compresses a body that was at rest");
	}
	{
		BodyReaction b;
		for (int i = 0; i < 12; ++i) { b.Strike(1.f, 0.f, 1.f, Blow::Fire); b.Step(.03f); }
		EXPECT(b.x <= BodyReaction::MAX_OFFSET && Run(b).lift < 80.f && b.Resting(), "a flurry stays bounded");
	}
	{
		// the white hit flash lasts about a tenth of a second: the lean has to outlast it
		BodyReaction b;
		b.Strike(1.f, 0.f, .5f, Blow::Blunt);
		float peak = 0.f, late = 0.f;
		for (int i = 1; i <= 60; ++i) { b.Step(1.f / 60.f); peak = std::max(peak, b.lean); if (i == 13) late = b.lean; }
		EXPECT(peak > 12.f && late > peak * .6f, "a middling hit still leans well after the flash");
	}
	{
		BodyReaction weak, brute;
		brute.mass = 1.6f;
		weak.Slam(1.f, 0.f, .3f);
		brute.Slam(1.f, 0.f, .3f);
		EXPECT(Run(weak).back < -2.f && Run(brute).back < -1.f, "every blocked shove reaches the obstacle and rebounds");
	}
	{
		BodyReaction ice, steel;
		ice.Strike(1.f, 0.f, .6f, Blow::Frost);
		steel.Strike(1.f, 0.f, .6f, Blow::Blunt);
		float held = 0.f, low = 99.f, high = 0.f;
		for (int i = 1; i <= 27; ++i)
		{
			ice.Step(1.f / 60.f); steel.Step(1.f / 60.f);
			if (i >= 15) { low = std::min(low, ice.lean); high = std::max(high, ice.lean); held = ice.lean; }
		}
		EXPECT(low > 4.f && high - low < .5f && held > steel.lean, "frost holds the body mid-recoil");
		EXPECT((Run(ice), ice.Resting()), "and then lets go");
	}
	std::printf("%d passed, %d failed\n", Passed, Failed);
	return Failed ? 1 : 0;
}
