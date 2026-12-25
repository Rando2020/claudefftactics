// Spell paths, engine-neutral C++17: where a thrown, ricocheting or pulled spell goes over a board of tile columns.
// The path is solved once at a fixed step. The preview draws it and the projectile replays it, so what you see while
// aiming is what happens, at any frame rate. Units are centimetres and seconds, Z up; grid x is X and grid z is Y.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <vector>

namespace sf
{
struct V3
{
	double x = 0., y = 0., z = 0.;
	V3 operator+(const V3& o) const { return {x + o.x, y + o.y, z + o.z}; }
	V3 operator-(const V3& o) const { return {x - o.x, y - o.y, z - o.z}; }
	V3 operator*(double s) const { return {x * s, y * s, z * s}; }
	double Dot(const V3& o) const { return x * o.x + y * o.y + z * o.z; }
	double Length() const { return std::sqrt(Dot(*this)); }
};

// The board as columns: Top(x, z) is the height of whatever is solid there, scenery included.
struct ShotGrid
{
	int w = 0, d = 0;
	double tile = 100.;
	std::function<double(int, int)> top;

	bool Has(int x, int z) const { return x >= 0 && z >= 0 && x < w && z < d; }
	double MidX(int x) const { return (x - (w - 1) * .5) * tile; }
	double MidY(int z) const { return (z - (d - 1) * .5) * tile; }
	int CellX(double v) const { return static_cast<int>(std::floor(v / tile + w * .5)); }
	int CellZ(double v) const { return static_cast<int>(std::floor(v / tile + d * .5)); }
};

// Pull is the acceleration at the centre (cm/s2) and fades to nothing at the rim, so it is never infinite.
struct ShotWell { V3 at; double radius = 0., pull = 0.; };
struct ShotBody { int id = -1; V3 at; double radius = 0.; };

struct Shot
{
	V3 from, velocity;
	double gravity = 0.;       // cm/s2, downwards
	int bounces = 0;           // how many surfaces it may bounce off before it bursts
	double keep = 1.;          // share of speed kept after each bounce
	double maxSeconds = 8.;
	double maxDistance = 0.;   // cm travelled, 0 = no limit
	bool ghost = false;        // passes through scenery and units and stops at maxSeconds
	std::vector<ShotWell> wells;
	std::vector<ShotBody> bodies;
};

enum class ShotEnd { Ground, Wall, Body, Spent, Lost };

struct ShotPath
{
	std::vector<V3> points;
	std::vector<double> times;   // seconds from launch, one per point
	std::vector<int> bounces;    // indices into points
	ShotEnd end = ShotEnd::Lost;
	int body = -1;               // the unit it struck
	int x = -1, z = -1;          // the tile it bursts over, -1 if it left the board

	bool Valid() const { return points.size() > 1; }
	double Seconds() const { return times.empty() ? 0. : times.back(); }
	V3 At(double t) const
	{
		if (points.empty()) return {};
		if (t <= 0.) return points.front();
		if (t >= Seconds()) return points.back();
		const size_t i = static_cast<size_t>(std::upper_bound(times.begin(), times.end(), t) - times.begin());
		const double span = times[i] - times[i - 1];
		return span > 0. ? points[i - 1] + (points[i] - points[i - 1]) * ((t - times[i - 1]) / span) : points[i];
	}
};

// A lob: a parabola that rises `rise` above the straight line between the ends and takes `seconds`.
inline Shot Lob(const V3& from, const V3& to, double rise, double seconds)
{
	Shot s;
	const double t = std::max(seconds, .05), r = std::max(rise, 0.);
	s.from = from;
	s.velocity = (to - from) * (1. / t);
	s.velocity.z += 4. * r / t;
	s.gravity = 8. * r / (t * t);
	return s;
}

// A bolt: flies level towards the target at a constant speed.
inline Shot Bolt(const V3& from, const V3& to, double speed)
{
	Shot s;
	s.from = from;
	const V3 flat{to.x - from.x, to.y - from.y, 0.};
	const double len = flat.Length();
	if (len > 1e-6) s.velocity = flat * (std::max(speed, 1.) / len);
	return s;
}

namespace trajectory
{
struct Touch { double t = 1.; V3 normal; bool hit = false; int x = 0, z = 0; };

// Walks the segment p to q cell by cell and finds the first column it runs into. x, z: the cell p is in.
inline Touch Trace(const ShotGrid& g, const V3& p, const V3& q, int x, int z)
{
	Touch out;
	const V3 v = q - p;
	double now = 0.;
	for (;;)
	{
		const double half = g.tile * .5;
		double tx = 2., ty = 2.;
		if (v.x > 0.) tx = (g.MidX(x) + half - p.x) / v.x;
		else if (v.x < 0.) tx = (g.MidX(x) - half - p.x) / v.x;
		if (v.y > 0.) ty = (g.MidY(z) + half - p.y) / v.y;
		else if (v.y < 0.) ty = (g.MidY(z) - half - p.y) / v.y;
		const double leave = std::max(now, std::min(tx, ty));
		if (g.Has(x, z) && v.z < 0.)
		{
			const double tz = std::max(now, (g.top(x, z) - p.z) / v.z);
			if (tz <= std::min(leave, 1.))
			{
				out.t = tz; out.normal = {0., 0., 1.}; out.hit = true; out.x = x; out.z = z;
				return out;
			}
		}
		if (leave > 1.) break;
		const bool alongX = tx <= ty;
		const int nx = x + (alongX ? (v.x > 0. ? 1 : -1) : 0);
		const int nz = z + (alongX ? 0 : (v.y > 0. ? 1 : -1));
		if (g.Has(nx, nz) && p.z + v.z * leave < g.top(nx, nz) - 1e-6)
		{
			out.t = leave; out.hit = true; out.x = x; out.z = z;
			out.normal = alongX ? V3{v.x > 0. ? -1. : 1., 0., 0.} : V3{0., v.y > 0. ? -1. : 1., 0.};
			return out;
		}
		x = nx; z = nz; now = leave;
	}
	out.x = x; out.z = z;
	return out;
}

// First time the segment enters a sphere, 2 if never. A shot that starts inside passes out freely.
inline double Enter(const V3& p, const V3& q, const ShotBody& b)
{
	const V3 v = q - p, m = p - b.at;
	const double a = v.Dot(v), c = m.Dot(m) - b.radius * b.radius;
	if (a < 1e-12 || c <= 0.) return 2.;
	const double h = m.Dot(v), disc = h * h - a * c;
	if (h >= 0. || disc < 0.) return 2.;
	const double t = (-h - std::sqrt(disc)) / a;
	return t >= 0. && t <= 1. ? t : 2.;
}
} // namespace trajectory

inline ShotPath Solve(const Shot& shot, const ShotGrid& g)
{
	constexpr double STEP = 1. / 120.;
	ShotPath out;
	V3 p = shot.from, v = shot.velocity;
	double now = 0., gone = 0.;
	int x = g.CellX(p.x), z = g.CellZ(p.y), left = std::max(shot.bounces, 0);
	auto mark = [&out, &p, &now]() { out.points.push_back(p); out.times.push_back(now); };
	auto finish = [&out, &g, &x, &z](ShotEnd why) {
		out.end = g.Has(x, z) ? why : ShotEnd::Lost;
		if (g.Has(x, z)) { out.x = x; out.z = z; }
	};
	mark();
	if (g.w <= 0 || g.d <= 0 || g.tile <= 0. || !g.top || v.Length() < 1e-6) return out;

	double lowest = g.Has(0, 0) ? g.top(0, 0) : 0.;
	for (int j = 0; j < g.d; ++j) for (int i = 0; i < g.w; ++i) lowest = std::min(lowest, g.top(i, j));

	const double end = std::max(shot.maxSeconds, STEP);
	double step = 0.; // what is left of the current fixed step after a bounce
	while (now < end - 1e-9)
	{
		if (step <= 1e-9) step = std::min(STEP, end - now);
		V3 pull{0., 0., -shot.gravity};
		for (const ShotWell& well : shot.wells)
		{
			const V3 to = well.at - p;
			const double range = to.Length();
			if (range > 1e-3 && range < well.radius) pull = pull + to * (well.pull * (1. - range / well.radius) / range);
		}
		V3 q = p + v * step + pull * (.5 * step * step);
		double part = 1.;
		bool spent = false;
		const double run = (q - p).Length();
		if (shot.maxDistance > 0. && gone + run >= shot.maxDistance)
		{
			spent = true;
			if (run > 1e-9) part = (shot.maxDistance - gone) / run;
			q = p + (q - p) * part;
		}

		trajectory::Touch touch;
		int struck = -1;
		if (!shot.ghost)
		{
			touch = trajectory::Trace(g, p, q, x, z);
			for (const ShotBody& b : shot.bodies)
			{
				const double t = trajectory::Enter(p, q, b);
				if (t <= 1. && t <= touch.t) { touch.t = t; struck = b.id; }
			}
		}
		const bool stopped = touch.hit || struck >= 0;
		const V3 next = stopped ? p + (q - p) * touch.t : q;
		const double used = step * part * (stopped ? touch.t : 1.);
		gone += (next - p).Length();
		p = next;
		v = v + pull * used;
		now += used;
		step -= used;
		mark();

		if (struck >= 0)
		{
			x = g.CellX(p.x); z = g.CellZ(p.y);
			out.body = struck;
			finish(ShotEnd::Body);
			return out;
		}
		if (touch.hit)
		{
			x = touch.x; z = touch.z;
			if (left-- <= 0) { finish(touch.normal.z > 0. ? ShotEnd::Ground : ShotEnd::Wall); return out; }
			out.bounces.push_back(static_cast<int>(out.points.size()) - 1);
			v = (v - touch.normal * (2. * v.Dot(touch.normal))) * std::clamp(shot.keep, 0., 1.);
			if (v.Length() < 1.) { finish(ShotEnd::Spent); return out; }
			continue;
		}
		if (shot.ghost) { x = g.CellX(p.x); z = g.CellZ(p.y); }
		else { x = touch.x; z = touch.z; }
		if (spent) { finish(ShotEnd::Spent); return out; }
		if (!shot.ghost && !g.Has(x, z) && p.z < lowest) return out; // fell off the edge
	}
	finish(ShotEnd::Spent);
	return out;
}

// Replays a solved path. Any frame length gives the same bounces in the same order and the same final point.
struct ShotPlayback
{
	double now = 0.;
	size_t bounce = 0;
	bool done = false;

	// Calls onBounce(point index) for each bounce passed. Returns true once, on the step that finishes the path.
	template <class F>
	bool Advance(const ShotPath& path, double dt, F&& onBounce)
	{
		if (done || !path.Valid()) return false;
		now = std::min(now + std::max(dt, 0.), path.Seconds());
		while (bounce < path.bounces.size() && path.times[static_cast<size_t>(path.bounces[bounce])] <= now)
			onBounce(path.bounces[bounce++]);
		done = now >= path.Seconds();
		return done;
	}
};

struct ShotCell { int x = 0, z = 0; };

// The tiles a burst covers: the same diamond the battle rules use.
inline std::vector<ShotCell> BlastCells(const ShotGrid& g, int x, int z, int radius)
{
	std::vector<ShotCell> out;
	if (!g.Has(x, z)) return out;
	for (int j = 0; j < g.d; ++j)
		for (int i = 0; i < g.w; ++i)
			if (std::abs(i - x) + std::abs(j - z) <= std::max(radius, 0)) out.push_back({i, j});
	return out;
}
} // namespace sf
