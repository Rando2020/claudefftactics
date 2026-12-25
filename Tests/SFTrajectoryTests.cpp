// Spell path tests. Build: g++ -std=c++17 -O2 -Wall -Wextra -Wshadow -o aimtests Tests/SFTrajectoryTests.cpp
#include "../Source/Splatfall/Core/SFTrajectory.h"

#include <cstdio>
#include <random>

static int Passed = 0, Failed = 0;
static void Check(bool ok, const char* what)
{
	if (ok) ++Passed;
	else { ++Failed; std::printf("FAILED: %s\n", what); }
}
static bool Near(double a, double b, double e = 1e-6) { return std::fabs(a - b) <= e; }

static sf::ShotGrid Board(std::vector<double>& tops)
{
	sf::ShotGrid g;
	g.w = g.d = 12;
	g.top = [&tops](int x, int z) { return tops[static_cast<size_t>(z * 12 + x)]; };
	return g;
}

int main()
{
	std::vector<double> tops(144, 40.);
	const sf::ShotGrid g = Board(tops);

	{
		const sf::V3 from{g.MidX(1), g.MidY(5), 140.}, to{g.MidX(8), g.MidY(6), 40.};
		const sf::ShotPath p = sf::Solve(sf::Lob(from, to, 250., .9), g);
		Check(p.end == sf::ShotEnd::Ground && p.x == 8 && p.z == 6, "lob lands on its target tile");
		Check((p.points.back() - to).Length() < .5, "lob lands on its target point");
		const sf::V3 mid = p.At(.45);
		Check(Near(mid.z, 90. + 250., .1), "lob rises by the requested height over the midpoint");
	}
	{
		// the ghost arc is the curve the battle's Fireball draws: lerp + 1.8 * tile * k * (1 - k)
		sf::Shot s = sf::Lob({0, 0, 100}, {300, 200, 60}, 45., .3);
		s.ghost = true;
		s.maxSeconds = .3;
		const sf::ShotPath p = sf::Solve(s, g);
		bool same = true;
		for (int i = 0; i <= 30; ++i)
		{
			const double k = i / 30.;
			const sf::V3 want{300 * k, 200 * k, 100 - 40 * k + 180 * k * (1 - k)};
			same &= (p.At(.3 * k) - want).Length() < .1;
		}
		Check(same, "ghost arc matches the Fireball curve");
		Check((p.points.back() - sf::V3{300, 200, 60}).Length() < 1e-6, "ghost arc ends exactly on target");
	}
	{
		tops[5 * 12 + 9] = 400.; // a pillar due +X
		sf::Shot s = sf::Bolt({g.MidX(2), g.MidY(5), 120.}, {g.MidX(8), g.MidY(5), 0.}, 1200.);
		sf::ShotPath p = sf::Solve(s, g);
		Check(p.end == sf::ShotEnd::Wall && p.x == 8 && p.z == 5, "bolt bursts in front of a wall");
		Check(Near(p.points.back().x, g.MidX(9) - 50.), "bolt stops on the wall's face");
		s.bounces = 1;
		s.maxDistance = 900.;
		p = sf::Solve(s, g);
		Check(p.bounces.size() == 1 && p.end == sf::ShotEnd::Spent, "bolt bounces once, then runs out of range");
		Check(Near(p.points.back().x, g.MidX(9) - 50. - (900. - 650.), 1e-3), "a straight bounce comes straight back");
		Check(Near(p.points.back().z, 120.), "a level bolt stays level");
		double len = 0.;
		for (size_t i = 1; i < p.points.size(); ++i) len += (p.points[i] - p.points[i - 1]).Length();
		Check(Near(len, 900., 1e-3), "range is the distance travelled, bounces included");

		s = sf::Bolt({g.MidX(6), g.MidY(2), 120.}, {g.MidX(9), g.MidY(5), 0.}, 1200.);
		s.bounces = 1;
		s.maxDistance = 800.;
		p = sf::Solve(s, g);
		Check(p.bounces.size() == 1, "a diagonal bolt bounces");
		if (p.bounces.size() == 1)
		{
			const size_t b = static_cast<size_t>(p.bounces[0]);
			const sf::V3 in = p.points[b] - p.points[b - 1], out = p.points[b + 1] - p.points[b];
			Check((in.x * out.x < 0.) != (in.y * out.y < 0.), "a face reflects one axis only");
		}
		tops[5 * 12 + 9] = 40.;
	}
	{
		sf::Shot s = sf::Bolt({g.MidX(2), g.MidY(5), 120.}, {g.MidX(8), g.MidY(5), 0.}, 1200.);
		s.bodies.push_back({7, {g.MidX(6), g.MidY(5), 110.}, 40.});
		sf::ShotPath p = sf::Solve(s, g);
		Check(p.end == sf::ShotEnd::Body && p.body == 7 && p.x == 6, "bolt stops at the first unit in the way");
		s.bodies[0].at = s.from;
		Check(sf::Solve(s, g).body == -1, "a caster does not hit itself");
		Check(sf::Solve(s, g).end == sf::ShotEnd::Lost, "a bolt off the edge hits nothing");
	}
	{
		const sf::V3 from{g.MidX(1), g.MidY(6), 140.}, to{g.MidX(10), g.MidY(6), 40.};
		sf::Shot s = sf::Lob(from, to, 200., 1.);
		s.wells.push_back({{0., g.MidY(9), 200.}, 450., 2600.});
		const sf::ShotPath p = sf::Solve(s, g);
		Check(p.points.back().y > to.y + 20., "a gravity well bends the path towards itself");
		s.wells[0].pull = 0.;
		Check((sf::Solve(s, g).points.back() - to).Length() < .5, "a well with no pull changes nothing");
	}
	{
		sf::Shot s;
		s.from = {0, 0, 200};
		Check(!sf::Solve(s, g).Valid(), "a shot with no speed has no path");
		Check(!sf::Solve(sf::Bolt({0, 0, 200}, {1, 0, 0}, 500.), sf::ShotGrid{}).Valid(), "no board, no path");
		Check(sf::BlastCells(g, 5, 5, 1).size() == 5 && sf::BlastCells(g, 0, 0, 1).size() == 3, "blast is a clipped diamond");
	}

	// Milestone 1's target: 100 shots with ricochets, wells and rough ground land where the preview said, at 30, 60 and 120 fps.
	std::mt19937 rng(20261225);
	auto pick = [&rng](double a, double b) { return std::uniform_real_distribution<double>(a, b)(rng); };
	int shots = 0, bounced = 0, matched = 0, buried = 0, tries = 0;
	while (shots < 100 && tries++ < 10000)
	{
		for (double& t : tops) t = pick(0., 1.) < .12 ? 320. : 40. + 50. * std::floor(pick(0., 4.));
		const int cx = static_cast<int>(pick(0., 12.)), cz = static_cast<int>(pick(0., 12.));
		const int tx = static_cast<int>(pick(0., 12.)), tz = static_cast<int>(pick(0., 12.));
		if (cx == tx && cz == tz) continue;
		const sf::V3 from{g.MidX(cx), g.MidY(cz), g.top(cx, cz) + 90.}, to{g.MidX(tx), g.MidY(tz), g.top(tx, tz)};
		sf::Shot s = shots % 2 ? sf::Bolt(from, to, pick(700., 2000.)) : sf::Lob(from, to, pick(60., 400.), pick(.4, 1.2));
		s.bounces = static_cast<int>(pick(0., 5.));
		s.keep = pick(.6, 1.);
		s.maxDistance = shots % 2 ? 1600. : 0.;
		if (shots % 3 == 0) s.wells.push_back({{pick(-500., 500.), pick(-500., 500.), 200.}, 350., pick(500., 4000.)});
		const sf::ShotPath preview = sf::Solve(s, g);
		if (preview.x < 0) continue;
		++shots;
		bounced += !preview.bounces.empty();
		for (const sf::V3& p : preview.points)
		{
			// strictly inside a column, a hair away from every face
			const int x = g.CellX(p.x), z = g.CellZ(p.y);
			if (!g.Has(x, z) || p.z > g.top(x, z) - .01) continue;
			if (std::fabs(p.x - g.MidX(x)) < 49.99 && std::fabs(p.y - g.MidY(z)) < 49.99) ++buried;
		}
		bool ok = true;
		for (const double fps : {30., 60., 120.})
		{
			const sf::ShotPath fired = sf::Solve(s, g);
			sf::ShotPlayback play;
			std::vector<int> seen;
			int finished = 0;
			for (int f = 0; f < 5000 && !play.done; ++f)
				finished += play.Advance(fired, pick(.5, 1.5) / fps, [&seen](int i) { seen.push_back(i); });
			ok &= finished == 1 && fired.x == preview.x && fired.z == preview.z && fired.body == preview.body &&
				seen == preview.bounces && (fired.At(play.now) - preview.points.back()).Length() == 0.;
		}
		matched += ok;
	}
	std::printf("%d shots, %d with ricochets, %d landed as previewed at 30, 60 and 120 fps\n", shots, bounced, matched);
	Check(shots == 100 && matched == 100, "every shot lands as previewed");
	Check(bounced >= 25, "the sample includes ricochets");
	Check(buried == 0, "no path runs through solid ground");
	std::printf("%d passed, %d failed\n", Passed, Failed);
	return Failed ? 1 : 0;
}
