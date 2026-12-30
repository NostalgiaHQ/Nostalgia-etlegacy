/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file space.cpp
 * @brief Traces against widened solids, and a player's flight.
 */
#include "space.h"

#include <algorithm>
#include <cmath>

namespace nav
{
namespace
{
const float OFF     = 0.125f; // the game keeps players this far from every surface
const float GRAVITY = 800.f;
const float TICK    = 0.05f;
const float DEEPEST = 480.f;  // a fall of more than this kills
} // namespace

bool column(const Solid &s, Vec at, float half, float height, float x, float y, float &low, float &high, bool &flat)
{
	low  = -1e9f;
	high = 1e9f;
	flat = false;
	for (const Plane &p : s.planes)
	{
		const float d = widened(p, at, half, height) - p.n.x * x - p.n.y * y;
		if (std::fabs(p.n.z) < 1e-4f)
		{
			if (d <= 0)
			{
				return false;
			}
		}
		else if (p.n.z > 0)
		{
			const float z = d / p.n.z;
			if (z < high)
			{
				high = z;
				flat = p.n.z >= FLAT;
			}
		}
		else
		{
			low = std::max(low, d / p.n.z);
		}
	}
	return low < high;
}

Hit Space::trace(Vec from, Vec to, float height) const
{
	Hit hit{ 1, to, { 0, 0, 0 }, false, nullptr };
	const Vec lo = { std::min(from.x, to.x), std::min(from.y, to.y), std::min(from.z, to.z) };
	const Vec hi = { std::max(from.x, to.x), std::max(from.y, to.y), std::max(from.z, to.z) };
	for (const Placed &p : placed)
	{
		const Solid &s = *p.solid;
		if (hi.x < s.mins.x + p.at.x - HALF - 1 || lo.x > s.maxs.x + p.at.x + HALF + 1 || hi.y < s.mins.y + p.at.y - HALF - 1 || lo.y > s.maxs.y + p.at.y + HALF + 1
		    || hi.z < s.mins.z + p.at.z - height - 1 || lo.z > s.maxs.z + p.at.z + 1)
		{
			continue;
		}
		float enter = -1, leave = 1;
		bool out = false, missed = false;
		Vec normal = { 0, 0, 0 };
		for (const Plane &plane : s.planes)
		{
			const float d  = widened(plane, p.at, HALF, height);
			const float d1 = dot(plane.n, from) - d, d2 = dot(plane.n, to) - d;
			out |= d1 > 0;
			if (d1 > 0 && (d2 >= OFF || d2 >= d1))
			{
				missed = true;
				break;
			}
			if (d1 <= 0 && d2 <= 0)
			{
				continue;
			}
			if (d1 > d2)
			{
				const float f = std::max(0.f, (d1 - OFF) / (d1 - d2));
				if (f > enter)
				{
					enter  = f;
					normal = plane.n;
				}
			}
			else
			{
				leave = std::min(leave, (d1 + OFF) / (d1 - d2));
			}
		}
		if (missed)
		{
			continue;
		}
		if (!out)
		{
			hit.part   = 0;
			hit.end    = from;
			hit.inside = true;
			hit.solid  = &s;
			return hit;
		}
		if (enter > -1 && enter < leave && enter < hit.part)
		{
			hit.part   = enter;
			hit.normal = normal;
			hit.solid  = &s;
		}
	}
	hit.end = from + (to - from) * hit.part;
	return hit;
}

bool Space::floor(Vec from, float depth, float height, Vec &out) const
{
	const Hit hit = trace(from, from - Vec{ 0, 0, depth }, height);
	out = hit.end;
	return !hit.inside && hit.part < 1 && hit.normal.z >= FLAT;
}

bool Space::fly(Vec at, Vec speed, float height, Vec &landed) const
{
	const float start = at.z;
	for (int i = 0; i < 50 && at.z > start - DEEPEST; i++)
	{
		const Vec move = { speed.x * TICK, speed.y * TICK, (speed.z - GRAVITY * TICK / 2) * TICK };
		const Hit hit  = trace(at, at + move, height);
		if (hit.inside)
		{
			return false;
		}
		speed.z -= GRAVITY * TICK;
		at       = hit.end;
		if (hit.part == 1)
		{
			continue;
		}
		if (hit.normal.z >= FLAT)
		{
			landed = at;
			return true;
		}
		speed = speed - hit.normal * (dot(speed, hit.normal) * 1.001f); // slides along it
	}
	return false;
}
} // namespace nav
