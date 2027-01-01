/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file nav.cpp
 * @brief The functions of nav.h.
 */
#include "nav.h"

#include "mesh.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

namespace
{
/// Measures how far things seem to one walker.
class Filter : public dtQueryFilter
{
public:
	explicit Filter(int allowed, unsigned taste = 0, float spread = 0, const navShun_t *shuns = nullptr, int shunCount = 0)
		: taste(taste), spread(spread), shuns(shuns), shunCount(shunCount)
	{
		setIncludeFlags((unsigned short)(allowed & NAV_ALL));
		setExcludeFlags(NAV_CLOSED);
		setAreaCost(nav::AREA_CROUCH, 2.f);
		setAreaCost(nav::AREA_SWIM, 3.f);
		setAreaCost(nav::AREA_FALL, 9.f); // hurts
		setAreaCost(nav::AREA_JUMP, 2.5f);
		setAreaCost(nav::AREA_LADDER, 2.f);
	}
	float getCost(const float *a, const float *b, const dtPolyRef prevRef, const dtMeshTile *prevTile, const dtPoly *prevPoly, const dtPolyRef curRef, const dtMeshTile *curTile,
	              const dtPoly *curPoly, const dtPolyRef nextRef, const dtMeshTile *nextTile, const dtPoly *nextPoly) const override
	{
		float cost = dtQueryFilter::getCost(a, b, prevRef, prevTile, prevPoly, curRef, curTile, curPoly, nextRef, nextTile, nextPoly);
		if (curPoly->getType() == DT_POLYTYPE_OFFMESH_CONNECTION)
		{
			// Slowing down, turning, getting ready: not for the sake of a few steps.
			cost += curPoly->getArea() == nav::AREA_JUMP ? 150.f : 50.f;
		}
		if (spread > 0)
		{
			const int at[3] = { (int)taste, curTile->header->x, curTile->header->y };
			cost           *= 1 + spread * (nav::hash(at, sizeof(at)) >> 40) / (float)(1 << 24);
		}
		for (int i = 0; i < shunCount; i++)
		{
			if (passes(shuns[i], a, b))
			{
				const float dx = b[0] - a[0], dz = b[2] - a[2];
				cost += shuns[i].radius > NAV_WIDE ? shuns[i].dear * std::min(1.f, std::sqrt(dx * dx + dz * dz) / shuns[i].radius) : shuns[i].dear;
			}
		}
		return cost;
	}

private:
	unsigned taste;
	float spread;
	const navShun_t *shuns;
	int shunCount;

	/// Whether a straight piece of a way, in Recast's measure, leads over such a place.
	static bool passes(const navShun_t &shun, const float *a, const float *b)
	{
		float c[3];
		nav::toRecast(shun.at, c);
		const float x = b[0] - a[0], y = b[2] - a[2], length = x * x + y * y;
		const float t = length > 0 ? std::min(1.f, std::max(0.f, ((c[0] - a[0]) * x + (c[2] - a[2]) * y) / length)) : 0;
		const float u = a[0] + x * t - c[0], v = a[2] + y * t - c[2];
		return u * u + v * v < shun.radius * shun.radius && std::fabs(a[1] + (b[1] - a[1]) * t - c[1]) < 72;
	}
};

const float AROUND[3] = { 40, 72, 40 };

/// The floor someone is on, or swims or falls above.
dtPolyRef under(const nav_t *nav, const float from[3], const dtQueryFilter &filter, float *at)
{
	float p[3];
	dtPolyRef ref = 0;
	nav::toRecast(from, p);
	for (int i = 0; i < 4 && !ref; i++, p[1] -= 72)
	{
		nav->query->findNearestPoly(p, AROUND, &filter, &ref, at);
	}
	return ref;
}
} // namespace

nav_t *Nav_Create(const void *bsp, size_t size, char *why, int whySize)
{
	std::unique_ptr<nav_t> nav(new nav_t);
	std::string reason;
	if (!nav->map.read(bsp, size))
	{
		reason = nav->map.error;
	}
	else if (nav->start(reason))
	{
		nav->mapHash = nav::hash(bsp, size);
		return nav.release();
	}
	snprintf(why, whySize, "%s", reason.c_str());
	return nullptr;
}

void Nav_Free(nav_t *nav)
{
	delete nav;
}

int Nav_Load(nav_t *nav, const void *data, size_t size)
{
	return nav->store.read(data, size, nav->mapHash);
}

void *Nav_Save(nav_t *nav, size_t *size)
{
	const nav::Blob all = nav->store.write(nav->mapHash);
	void *out           = malloc(all.size());
	*size               = out ? all.size() : 0;
	if (out)
	{
		memcpy(out, all.data(), all.size());
	}
	return out;
}

int Nav_Unsaved(const nav_t *nav)
{
	return nav->store.changed;
}

void Nav_SetModel(nav_t *nav, int model, int solid, const float origin[3], const float angles[3])
{
	nav->change(model, solid != 0, nav::Vec{ origin[0], origin[1], origin[2] }, nav::Vec{ angles[0], angles[1], angles[2] });
}

void Nav_Start(nav_t *nav)
{
	nav->startWorkers();
}

int Nav_Ready(const nav_t *nav)
{
	return nav->ready;
}

int Nav_Work(nav_t *nav, int most)
{
	return nav->turn(most);
}

int Nav_Place(const nav_t *nav, const float at[3], float reach, float out[3])
{
	float p[3], found[3];
	const float room[3] = { reach, 72, reach };
	const Filter filter(NAV_ALL);
	dtPolyRef ref = 0;
	nav::toRecast(at, p);
	if (dtStatusFailed(nav->query->findNearestPoly(p, room, &filter, &ref, found)) || !ref)
	{
		return 0;
	}
	nav::toGame(found, out);
	return 1;
}

int Nav_Straight(const nav_t *nav, const float from[3], const float to[3], int allowed)
{
	const float room[3] = { 8, 40, 8 };
	float p[3], q[3], a[3], t = 0, normal[3], height;
	dtPolyRef start = 0, way[256];
	int count       = 0;
	const Filter filter(allowed);
	nav::toRecast(from, p);
	nav::toRecast(to, q);
	if (dtStatusFailed(nav->query->findNearestPoly(p, room, &filter, &start, a)) || !start
	    || dtStatusFailed(nav->query->raycast(start, a, q, &filter, &t, normal, way, &count, 256)) || t < 1.f || !count)
	{
		return 0;
	}
	// The line is drawn on the map: make sure it ends on the same floor.
	return dtStatusSucceed(nav->query->getPolyHeight(way[count - 1], q, &height)) && height > q[1] - 24 && height < q[1] + 24;
}

int Nav_Anywhere(const nav_t *nav, const float from[3], int allowed, float out[3])
{
	const Filter filter(allowed);
	float a[3], found[3];
	const dtPolyRef start = under(nav, from, filter, a);
	for (int i = 0; i < 8 && start; i++)
	{
		static dtPolyRef back[2048];
		dtPolyRef ref = 0;
		int count     = 0;
		if (dtStatusSucceed(nav->query->findRandomPointAroundCircle(start, a, 1e5f, &filter, [] { return rand() / (RAND_MAX + 1.f); }, &ref, found)) && ref
		    && dtStatusSucceed(nav->query->findPath(ref, start, found, a, &filter, back, &count, 2048)) && count && back[count - 1] == start)
		{
			nav::toGame(found, out);
			return 1;
		}
	}
	return 0;
}

int Nav_Path(const nav_t *nav, const float from[3], const float to[3], const navWalker_t *who, navCorner_t *corners, int most, int *whole, float *length)
{
	const int LONGEST = 2048;
	static dtPolyRef polys[LONGEST];
	float a[3], b[3], p[3];
	int count = 0;
	const Filter filter(who->allowed, who->taste, who->spread, who->shuns, who->shuns ? who->shunCount : 0);
	const dtPolyRef start = under(nav, from, filter, a);
	dtPolyRef end         = 0;
	*whole                = 0;
	nav::toRecast(to, p);
	nav->query->findNearestPoly(p, AROUND, &filter, &end, b);
	if (!start || !end || dtStatusFailed(nav->query->findPath(start, end, a, b, &filter, polys, &count, LONGEST)) || !count)
	{
		return 0;
	}
	*whole = polys[count - 1] == end;
	if (!*whole)
	{
		nav->query->closestPointOnPoly(polys[count - 1], b, b, nullptr);
	}
	std::vector<float> at(most * 3);
	std::vector<unsigned char> flags(most);
	std::vector<dtPolyRef> refs(most);
	int n = 0;
	nav->query->findStraightPath(a, b, polys, count, at.data(), flags.data(), refs.data(), &n, most, DT_STRAIGHTPATH_AREA_CROSSINGS);
	for (int i = 0; i < n; i++)
	{
		unsigned short how = NAV_WALK;
		corners[i].link    = 0;
		corners[i].face    = 0;
		if (i > 0 && refs[i - 1])
		{
			nav->mesh->getPolyFlags(refs[i - 1], &how);
			if (const dtOffMeshConnection *link = nav->mesh->getOffMeshConnectionByRef(refs[i - 1]))
			{
				corners[i].link = refs[i - 1];
				corners[i].face = (int)link->userId;
			}
		}
		nav::toGame(&at[i * 3], corners[i].at);
		corners[i].how = how;
	}
	if (length)
	{
		*length = 0;
		for (int i = 1; i < n; i++)
		{
			const float *u = corners[i - 1].at, *v = corners[i].at;
			*length += std::sqrt((v[0] - u[0]) * (v[0] - u[0]) + (v[1] - u[1]) * (v[1] - u[1]) + (v[2] - u[2]) * (v[2] - u[2])) * (corners[i].how & (NAV_CROUCH | NAV_SWIM | NAV_JUMP) ? 2.f : 1.f);
		}
	}
	return n;
}

void Nav_Close(nav_t *nav, unsigned link, int closed)
{
	unsigned short flags = 0;
	if (dtStatusSucceed(nav->mesh->getPolyFlags(link, &flags)))
	{
		nav->mesh->setPolyFlags(link, (unsigned short)(closed ? flags | NAV_CLOSED : flags & ~NAV_CLOSED));
	}
}
