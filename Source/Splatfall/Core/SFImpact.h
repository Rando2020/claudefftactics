#pragma once

// How a struck body moves on its tile. Pure presentation: the rules decide where a unit stands,
// this only decides how it gets hit. Plain C++17, no Unreal types. Distances in centimetres.
#include <algorithm>
#include <cmath>

namespace sf
{
enum class Blow { Blunt, Fire, Frost, Thunder, Gravity, Holy, Shadow };

struct BodyReaction
{
	static constexpr float MAX_OFFSET = 38.f; // a tile is 100 across: the feet never leave it
	static constexpr float WALL_GAP = 10.f;   // where whatever blocked a shove is felt
	static constexpr float MAX_LEAN = 30.f;   // degrees; the hit animation bends the body further

	float mass = 1.f;             // brute 1.6, goblin 0.8
	float x = 0.f, z = 0.f;       // offset on the board
	float lift = 0.f;
	float lean = 0.f;             // degrees, away along dirX, dirZ
	float squash = 0.f;           // 0.2 = a fifth shorter
	float dirX = 0.f, dirZ = 0.f;

	// Force runs from 0 to 1. The direction is the way the blow travels.
	void Strike(float dx, float dz, float force, Blow blow)
	{
		if (force <= 0.f) return;
		force = std::min(force, 1.f) / std::max(mass, .25f);
		Aim(dx, dz);
		wall = false;
		convulse = hold = 0.f;
		float push = 560.f, up = 0.f, tip = 480.f, crush = 1.4f;
		stiff = 110.f;
		switch (blow)
		{
		case Blow::Blunt: up = 90.f; break;
		case Blow::Fire: push = 620.f; up = 230.f; tip = 540.f; break;                 // blown off their feet
		case Blow::Frost: push = 230.f; tip = 300.f; crush = .5f; hold = .5f; break; // seizes up mid-recoil
		case Blow::Thunder: push = 150.f; tip = 140.f; crush = 1.f; convulse = 8.f + 9.f * force; break;
		case Blow::Gravity: push = 700.f; tip = 520.f; crush = -1.6f; stiff = 80.f; break; // drawn out toward the well
		case Blow::Holy: push = 50.f; tip = 25.f; crush = 6.5f; break;                 // pressed straight down
		case Blow::Shadow: push = 420.f; tip = 270.f; crush = 2.2f; stiff = 90.f; break;
		}
		vx = dirX * push * force;
		vz = dirZ * push * force;
		if (lift < 8.f) vLift = std::max(vLift, up * force); // no juggling: one launch at a time
		vLean = (dirX != 0.f || dirZ != 0.f) ? tip * force : 0.f;
		vSquash = crush * force;
	}

	// A shove that had nowhere to go: into the obstacle and back.
	void Slam(float dx, float dz, float force)
	{
		Strike(dx, dz, std::max(force, .6f * std::max(mass, 1.f)), Blow::Blunt); // always hard enough to reach it
		wall = dirX != 0.f || dirZ != 0.f;
	}

	// Touching down after being thrown.
	void Land(float force)
	{
		if (force <= 0.f) return;
		vSquash = std::max(vSquash, 2.6f * std::min(force, 1.f));
		live = true;
	}

	void Step(float dt)
	{
		if (dt <= 0.f || Resting()) return;
		dt = std::min(dt, 3.f);
		while (dt > 0.f)
		{
			const float h = std::min(dt, 1.f / 240.f);
			dt -= h;
			Tick(h);
		}
		if (std::fabs(x) + std::fabs(z) < .05f && std::fabs(vx) + std::fabs(vz) < 1.f && lift <= 0.f && std::fabs(lean) < .05f &&
			std::fabs(vLean) < 1.f && std::fabs(squash) < .001f && std::fabs(vSquash) < .02f && convulse < .1f) Reset();
	}

	bool Resting() const { return !live; }
	void Reset()
	{
		x = z = lift = lean = squash = vx = vz = vLift = vLean = vSquash = convulse = hold = 0.f;
		wall = live = false;
	}

private:
	float vx = 0.f, vz = 0.f, vLift = 0.f, vLean = 0.f, vSquash = 0.f;
	float spineX = 0.f, spineZ = 0.f; // the sprung offset, before the convulsion on top
	float stiff = 170.f, convulse = 0.f, hold = 0.f, clock = 0.f;
	bool wall = false, live = false;

	void Aim(float dx, float dz)
	{
		const float len = std::sqrt(dx * dx + dz * dz);
		dirX = len > .001f ? dx / len : 0.f;
		dirZ = len > .001f ? dz / len : 0.f;
		if (!live) { spineX = spineZ = clock = 0.f; }
		live = true;
	}

	void Tick(float h)
	{
		// Frozen stiff at the far end of the recoil.
		if (hold > 0.f && vLean <= 0.f) { hold -= h; vx = vz = vLean = vSquash = 0.f; return; }
		const float damp = 1.15f * std::sqrt(stiff); // a little under critical: one small overshoot
		vx += (-stiff * spineX - damp * vx) * h;
		vz += (-stiff * spineZ - damp * vz) * h;
		spineX += vx * h;
		spineZ += vz * h;
		if (wall)
		{
			const float along = spineX * dirX + spineZ * dirZ, speed = vx * dirX + vz * dirZ;
			if (along >= WALL_GAP && speed > 0.f)
			{
				spineX += dirX * (WALL_GAP - along);
				spineZ += dirZ * (WALL_GAP - along);
				vx -= dirX * speed * 1.9f;
				vz -= dirZ * speed * 1.9f;
				vSquash = std::max(vSquash, 3.f);
				vLean -= 260.f; // whipped back upright and past it
				wall = false;
			}
		}
		const float reach = std::sqrt(spineX * spineX + spineZ * spineZ), room = MAX_OFFSET - 6.f;
		if (reach > room) { spineX *= room / reach; spineZ *= room / reach; }

		if (lift > 0.f || vLift > 0.f)
		{
			vLift -= 980.f * h;
			lift += vLift * h;
			if (lift <= 0.f)
			{
				lift = 0.f;
				const float hit = -vLift;
				vLift = hit > 140.f ? hit * .3f : 0.f; // one small bounce after a hard throw
				vSquash = std::max(vSquash, std::min(hit / 90.f, 2.4f));
			}
		}
		vLean += (-75.f * lean - 9.5f * vLean) * h;
		lean = std::min(std::max(lean + vLean * h, -MAX_LEAN), MAX_LEAN);
		vSquash += (-260.f * squash - 17.f * vSquash) * h;
		squash = std::min(std::max(squash + vSquash * h, -.22f), .3f);

		clock += h;
		convulse *= std::exp(-3.f * h);
		const float jerk = convulse > .1f ? convulse * std::sin(clock * 88.f) : 0.f;
		const float jolt = convulse > .1f ? convulse * std::sin(clock * 61.f + 1.f) : 0.f;
		const bool aimed = dirX != 0.f || dirZ != 0.f;
		x = spineX + (aimed ? -dirZ * jerk : jerk) + dirX * jolt * .5f;
		z = spineZ + (aimed ? dirX * jerk : jolt) + dirZ * jolt * .5f;
	}
};
} // namespace sf
