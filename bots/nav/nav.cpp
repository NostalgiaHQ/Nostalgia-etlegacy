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

#include <cstdio>
#include <cstdlib>
#include <memory>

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
		return nav.release();
	}
	snprintf(why, whySize, "%s", reason.c_str());
	return nullptr;
}

void Nav_Free(nav_t *nav)
{
	delete nav;
}

void Nav_SetModel(nav_t *nav, int model, int solid, const float origin[3])
{
	nav->change(model, solid != 0, nav::Vec{ origin[0], origin[1], origin[2] });
}

void Nav_Start(nav_t *nav)
{
	nav->thread = std::thread([nav] {
		while (!nav->stop && Nav_Work(nav, 1))
		{
		}
		nav->ready = true;
	});
}

int Nav_Ready(const nav_t *nav)
{
	return nav->ready;
}

int Nav_Work(nav_t *nav, int most)
{
	for (; most > 0 && !nav->waiting.empty(); most--)
	{
		const int square = nav->waiting.back();
		nav->waiting.pop_back();
		nav->isWaiting[square] = 0;
		nav->work(square);
	}
	return (int)nav->waiting.size();
}

int Nav_Place(const nav_t *nav, const float at[3], float reach, float out[3])
{
	float p[3], found[3];
	const float room[3] = { reach, 72, reach };
	dtQueryFilter filter;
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
	dtQueryFilter filter;
	filter.setIncludeFlags((unsigned short)allowed);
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
	const float room[3] = { 40, 72, 40 };
	float p[3], a[3], found[3];
	dtPolyRef start = 0, ref = 0;
	dtQueryFilter filter;
	filter.setIncludeFlags((unsigned short)allowed);
	nav::toRecast(from, p);
	nav->query->findNearestPoly(p, room, &filter, &start, a);
	if (!start || dtStatusFailed(nav->query->findRandomPointAroundCircle(start, a, 1e5f, &filter, [] { return rand() / (RAND_MAX + 1.f); }, &ref, found)) || !ref)
	{
		return 0;
	}
	nav::toGame(found, out);
	return 1;
}

int Nav_Path(const nav_t *nav, const float from[3], const float to[3], int allowed, navCorner_t *corners, int most, int *whole)
{
	const int LONGEST = 1024;
	dtPolyRef start = 0, end = 0, polys[LONGEST];
	float a[3], b[3], p[3];
	const float room[3] = { 40, 72, 40 };
	int count           = 0;
	dtQueryFilter filter;
	filter.setIncludeFlags((unsigned short)allowed);
	filter.setAreaCost(2, 2.f); // crouching is slow, AREA_CROUCH
	filter.setAreaCost(6, 3.f); // and so is swimming, AREA_SWIM
	*whole = 0;
	nav::toRecast(from, p);
	for (int i = 0; i < 4 && !start; i++, p[1] -= 72) // someone swimming or falling is high above the floor
	{
		nav->query->findNearestPoly(p, room, &filter, &start, a);
	}
	nav::toRecast(to, p);
	nav->query->findNearestPoly(p, room, &filter, &end, b);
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
		if (i > 0 && refs[i - 1])
		{
			nav->mesh->getPolyFlags(refs[i - 1], &how);
		}
		nav::toGame(&at[i * 3], corners[i].at);
		corners[i].how = how;
	}
	return n;
}
