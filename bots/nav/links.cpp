/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file links.cpp
 * @brief Tries each edge of the floor the way a player would: walk off it, jump up, jump across.
 */
#include "links.h"

#include <algorithm>
#include <cmath>

namespace nav
{
namespace
{
const float SPACING  = 32.f;  // between two tries along an edge
const float STEP_UP  = 16.f;  // higher than this needs a jump
const float JUMP_UP  = 56.f;  // a jump lifts the feet 45 units, and near its top one can still step up 18
const float LIFT     = 270.f; // upward speed of a jump
const float RUN      = 230.f; // a little less than a player's
const float UNHURT   = 230.f; // a fall of this height does no harm
const float HURT     = 340.f; // and this one takes at most 15 of 100
const float NEAR     = 24.f;  // two ways that start and end closer than this are the same

float level(Vec a, Vec b) { return std::hypot(a.x - b.x, a.y - b.y); }

void put(std::vector<Link> &out, const Link &link)
{
	for (const Link &l : out)
	{
		if ((l.kind == link.kind || (l.kind < Link::JUMP && link.kind < Link::JUMP)) && level(l.from, link.from) < NEAR * 1.8f && level(l.to, link.to) < NEAR * 2 && std::fabs(l.from.z - link.from.z) < NEAR
		    && std::fabs(l.to.z - link.to.z) < NEAR)
		{
			return;
		}
	}
	out.push_back(link);
}

/// Up onto something in front, or through a window.
bool climb(const Space &space, Vec at, Vec out, std::vector<Link> &links)
{
	for (float distance = 12; distance <= 52; distance += 10)
	{
		const Vec above = at + out * distance + Vec{ 0, 0, JUMP_UP + 2 };
		for (float height : { STANDING, CROUCHED })
		{
			Vec top;
			if (!space.floor(above, JUMP_UP - STEP_UP + 2, height, top))
			{
				continue;
			}
			// Straight up, then over: the way a jump against a wall goes.
			const Vec over = { at.x, at.y, top.z + 1 };
			if (space.trace(at + Vec{ 0, 0, 1 }, over, height).part < 1 || space.trace(over, { top.x, top.y, top.z + 1 }, height).part < 1)
			{
				continue;
			}
			// A little further on it still stands: not the top of a railing.
			Vec further;
			if (space.floor(top + out * 10 + Vec{ 0, 0, 2 }, 12, height, further))
			{
				top = further;
			}
			put(links, { at, top, Link::JUMP, height == CROUCHED, 0 });
			return true;
		}
	}
	return false;
}
} // namespace

void linksFromEdge(const Space &space, const Edge &edge, std::vector<Link> &out)
{
	const float length = level(edge.a, edge.b);
	const int tries    = std::max(1, (int)(length / SPACING));
	for (int i = 0; i < tries; i++)
	{
		Vec at;
		const Vec rough = edge.a + (edge.b - edge.a) * ((i + 0.5f) / tries) - edge.out;
		bool crouch     = false;
		if (!space.floor(rough + Vec{ 0, 0, 10 }, 28, STANDING, at))
		{
			crouch = true;
			if (!space.floor(rough + Vec{ 0, 0, 10 }, 28, CROUCHED, at))
			{
				continue;
			}
		}
		const float height = crouch ? CROUCHED : STANDING;
		const Vec start    = at + Vec{ 0, 0, 1 };
		const Hit ahead    = space.trace(start, start + edge.out * 20, height);
		if (ahead.part < 1)
		{
			climb(space, at, edge.out, out);
			continue;
		}
		Vec below;
		if (space.floor(ahead.end, STEP_UP + 2, height, below))
		{
			// The floor goes on: a gap in the mesh, narrow or not, and nothing to jump over.
			climb(space, at, edge.out, out);
			continue;
		}
		float lowest = 1e9f;
		for (float speed : { 110.f, RUN })
		{
			Vec landed;
			if (space.fly(start, edge.out * speed, height, landed) && at.z - landed.z > STEP_UP && at.z - landed.z < HURT && landed.z < lowest - NEAR)
			{
				put(out, { at, landed, at.z - landed.z > UNHURT ? Link::FALL : Link::DROP, crouch, 0 });
				lowest = landed.z;
			}
		}
		Vec landed;
		if (!crouch && space.fly(start, edge.out * RUN + Vec{ 0, 0, LIFT }, height, landed) && level(at, landed) > 56 && at.z - landed.z < 120
		    && (lowest > 1e8f || landed.z > lowest + NEAR))
		{
			put(out, { at, landed, Link::JUMP, false, 0 });
		}
	}
}

void linksFromLadder(const Space &space, const Solid &ladder, Vec at, std::vector<Link> &out)
{
	const Vec mins = ladder.mins + at, maxs = ladder.maxs + at;
	for (int face : ladder.rungs)
	{
		const Vec n      = ladder.planes[face].n;
		const Vec aside  = { -n.y, n.x, 0 };
		const float wide = std::fabs(aside.x) * (maxs.x - mins.x) + std::fabs(aside.y) * (maxs.y - mins.y);
		if (wide < 16)
		{
			continue; // the side of a thin one
		}
		const Vec middle  = { (mins.x + maxs.x) / 2, (mins.y + maxs.y) / 2, 0 };
		const float reach = widened(ladder.planes[face], at, HALF, 0) - dot(n, middle) + 2;
		Vec foot = middle + n * reach, bottom;
		// From half way up, or a person's height: the foot of a long ladder may hang above the floor.
		foot.z = std::min(mins.z + 80, (mins.z + maxs.z) / 2);
		if (!space.floor(foot, foot.z - mins.z + 60, STANDING, bottom))
		{
			continue;
		}
		const float deep = maxs.z - bottom.z;
		if (deep < 40)
		{
			continue;
		}
		const int look = ((int)std::lround(std::atan2(-n.y, -n.x) * 57.29578f) + 360) % 360;
		for (Vec way : { n * -1, aside, aside * -1, n })
		{
			bool found = false;
			for (float distance = 28; distance <= 76 && !found; distance += 12)
			{
				// Where one steps off: beyond the ladder, to a side, or behind.
				const Vec off = middle + n * (dot(way, n) < -0.5f ? 0 : reach) + way * distance;
				Vec top;
				if (!space.floor({ off.x, off.y, maxs.z + 40 }, 150, STANDING, top) && !space.floor({ off.x, off.y, maxs.z + 10 }, 120, CROUCHED, top))
				{
					continue;
				}
				if (top.z - bottom.z < 40)
				{
					continue;
				}
				const Vec high = { bottom.x, bottom.y, top.z + 2 };
				if (space.trace(bottom + Vec{ 0, 0, 1 }, high, CROUCHED).part < 1 || space.trace(high, top + Vec{ 0, 0, 2 }, CROUCHED).part < 1)
				{
					continue;
				}
				put(out, { bottom, top, Link::LADDER, false, look });
				put(out, { top, bottom, Link::LADDER, false, look });
				found = true;
			}
			if (found)
			{
				break;
			}
		}
	}
}
} // namespace nav
