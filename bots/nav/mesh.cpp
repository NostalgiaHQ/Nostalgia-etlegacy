/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file mesh.cpp
 * @brief Builds the navigation mesh with Recast.
 *
 * Recast usually shrinks the floor by a round figure's radius. The game's player is a square box that never turns, and
 * the game asks "does the box hit this solid?" by widening the solid's sides instead. We do the same: in the widened map
 * the player is a point, and the mesh is exactly where that point, the middle of the feet, can be.
 */
#include "mesh.h"

#include "DetourNavMeshBuilder.h"
#include "Recast.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

namespace
{
using nav::Solid;
using nav::Vec;

const float CELL     = 4.f;  // side of a cell
const float LAYER    = 2.f;  // height of one
const int TILE       = 96;   // cells along a square
const int MARGIN     = 1;    // cells kept free at every edge
const int BORDER     = MARGIN + 3;
const float HALF     = 18.f; // half the player's width
const float CROUCHED = 48.f;
const float STANDING = 72.f;
const float STEP     = 18.f;
const float SLOPE    = 0.7f; // MIN_WALK_NORMAL: steeper than this and the player slides
const int NUMBERS    = 22;   // bits Detour has for the number of a square and of a polygon in it

const float DEEP     = 56.f; // water higher than this above the floor carries the player
const float SEA      = 200.f; // and higher than this it is the sea or a lake, which nobody crosses
const float AIR      = 16.f; // room needed between the water and the ceiling to breathe

enum : unsigned char
{
	AREA_STAND = 1, AREA_CROUCH, AREA_DOOR, AREA_AXIS, AREA_ALLIES, AREA_SWIM, AREAS
};
const unsigned short FLAGS[AREAS] = { 0, NAV_WALK, NAV_CROUCH, NAV_DOOR, NAV_AXIS, NAV_ALLIES, NAV_SWIM };

/// Where the line up through (x, y) is inside the solid, once widened by half a player and lowered by its height.
/// False when it misses.
bool column(const Solid &s, Vec at, float half, float height, float x, float y, float &low, float &high, bool &walkable)
{
	low      = -1e9f;
	high     = 1e9f;
	walkable = false;
	for (const nav::Plane &p : s.planes)
	{
		const float d = p.d + half * (std::fabs(p.n.x) + std::fabs(p.n.y)) + (p.n.z < 0 ? -p.n.z * height : 0) + p.n.x * at.x + p.n.y * at.y
		                + p.n.z * at.z - p.n.x * x - p.n.y * y;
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
				high     = z;
				walkable = p.n.z >= SLOPE;
			}
		}
		else
		{
			low = std::max(low, d / p.n.z);
		}
	}
	return low < high;
}

/// A solid part of one cell's column, in layers.
struct Block
{
	int cell, bottom, top;
	bool walkable; ///< its top
};

/// Joins the blocks that touch and hands them to Recast. Its own joining is made for thin surfaces: it calls a steep top
/// walkable when a flat block lies under it.
void pile(std::vector<Block> &blocks, int size, rcContext &context, rcHeightfield &out)
{
	std::sort(blocks.begin(), blocks.end(), [](const Block &a, const Block &b) { return a.cell != b.cell ? a.cell < b.cell : a.bottom < b.bottom; });
	for (size_t i = 0; i < blocks.size();)
	{
		Block all = blocks[i];
		for (i++; i < blocks.size() && blocks[i].cell == all.cell && blocks[i].bottom <= all.top; i++)
		{
			const Block &next = blocks[i];
			// Of two tops at the same height the flatter one carries the player.
			all.walkable = next.top > all.top + 1 ? next.walkable : next.top < all.top - 1 ? all.walkable : all.walkable || next.walkable;
			all.top      = std::max(all.top, next.top);
		}
		rcAddSpan(&context, out, all.cell % size, all.cell / size, (unsigned short)all.bottom, (unsigned short)all.top, all.walkable ? AREA_STAND : RC_NULL_AREA, 0);
	}
}

struct Work
{
	rcContext context{ false };
	rcHeightfield *solid        = rcAllocHeightfield();
	rcCompactHeightfield *open  = rcAllocCompactHeightfield();
	rcContourSet *contours      = rcAllocContourSet();
	rcPolyMesh *polys           = rcAllocPolyMesh();
	rcPolyMeshDetail *detail    = rcAllocPolyMeshDetail();
	~Work()
	{
		rcFreeHeightField(solid);
		rcFreeCompactHeightfield(open);
		rcFreeContourSet(contours);
		rcFreePolyMesh(polys);
		rcFreePolyMeshDetail(detail);
	}
};
} // namespace

nav_s::~nav_s()
{
	stop = true;
	if (thread.joinable())
	{
		thread.join();
	}
	dtFreeNavMeshQuery(query);
	dtFreeNavMesh(mesh);
}

bool nav_s::start(std::string &why)
{
	const float side = TILE * CELL;
	across = (int)std::ceil((map.maxs.x - map.mins.x) / side);
	along  = (int)std::ceil((map.maxs.y - map.mins.y) / side);
	int bits = 0;
	while ((1 << bits) < across * along)
	{
		bits++;
	}
	if (across < 1 || along < 1 || bits > NUMBERS - 9) // a square has 20 polygons on average, and seldom over 100
	{
		why = "the map is too large";
		return false;
	}
	dtNavMeshParams params;
	memset(&params, 0, sizeof(params));
	params.orig[0]    = map.mins.x;
	params.orig[1]    = map.mins.z;
	params.orig[2]    = -map.maxs.y;
	params.tileWidth  = params.tileHeight = side;
	params.maxTiles   = across * along;
	params.maxPolys   = 1 << std::min(12, NUMBERS - bits);
	mesh              = dtAllocNavMesh();
	query             = dtAllocNavMeshQuery();
	if (!mesh || !query || dtStatusFailed(mesh->init(&params)) || dtStatusFailed(query->init(mesh, 16384)))
	{
		why = "not enough memory";
		return false;
	}

	nearby.resize(across * along);
	isWaiting.assign(across * along, 1);
	for (int i = across * along - 1; i >= 0; i--)
	{
		waiting.push_back(i);
	}
	const float room = HALF + BORDER * CELL;
	for (int i = 0; i < (int)map.solids.size(); i++)
	{
		const Solid &s = map.solids[i];
		if (s.model != 0)
		{
			moving.push_back(i);
			continue;
		}
		const int x0 = std::max(0, (int)((s.mins.x - room - map.mins.x) / side)), x1 = std::min(across - 1, (int)((s.maxs.x + room - map.mins.x) / side));
		const int y0 = std::max(0, (int)((map.maxs.y - s.maxs.y - room) / side)), y1 = std::min(along - 1, (int)((map.maxs.y - s.mins.y + room) / side));
		for (int y = y0; y <= y1; y++)
		{
			for (int x = x0; x <= x1; x++)
			{
				nearby[y * across + x].push_back(i);
			}
		}
	}

	// How the map's parts stand before the game says otherwise: what has yet to be built is missing, doors let through.
	parts.assign(map.models, Part{ false, { 0, 0, 0 }, 0 });
	parts[0].solid = true;
	for (const nav::Entity &e : map.entities)
	{
		const char *model = e.get("model"), *kind = e.get("classname");
		const int m       = *model == '*' ? atoi(model + 1) : 0;
		if (m > 0 && m < map.models)
		{
			parts[m].solid = strcmp(kind, "func_static") == 0 || strcmp(kind, "func_explosive") == 0
			                 || (strcmp(kind, "script_mover") == 0 && (atoi(e.get("spawnflags")) & 2));
			e.vec("origin", parts[m].origin);
			if (strncmp(kind, "func_door", 9) == 0)
			{
				const char *teams = e.get("allowteams");
				const bool axis = strstr(teams, "axis") != nullptr, allies = strstr(teams, "allies") != nullptr;
				parts[m].door = axis == allies ? NAV_DOOR : axis ? NAV_AXIS : NAV_ALLIES;
			}
		}
	}
	return true;
}

void nav_s::change(int model, bool solid, Vec origin)
{
	if (model < 1 || model >= map.models)
	{
		return;
	}
	Part &part       = parts[model];
	const Part before = part;
	const Vec o      = before.origin;
	if (before.solid == solid && (!solid || (o.x == origin.x && o.y == origin.y && o.z == origin.z)))
	{
		return;
	}
	part             = Part{ solid, origin, before.door };
	const float side = TILE * CELL, room = HALF + BORDER * CELL;
	for (int i : moving)
	{
		const Solid &s = map.solids[i];
		if (s.model != model)
		{
			continue;
		}
		for (const Part &p : { before, part })
		{
			if (!p.solid)
			{
				continue;
			}
			const int x0 = std::max(0, (int)((s.mins.x + p.origin.x - room - map.mins.x) / side)), x1 = std::min(across - 1, (int)((s.maxs.x + p.origin.x + room - map.mins.x) / side));
			const int y0 = std::max(0, (int)((map.maxs.y - s.maxs.y - p.origin.y - room) / side)), y1 = std::min(along - 1, (int)((map.maxs.y - s.mins.y - p.origin.y + room) / side));
			for (int y = y0; y <= y1; y++)
			{
				for (int x = x0; x <= x1; x++)
				{
					if (!isWaiting[y * across + x])
					{
						isWaiting[y * across + x] = 1;
						waiting.push_back(y * across + x);
					}
				}
			}
		}
	}
}

bool nav_s::work(int square)
{
	const int tx = square % across, ty = square / across;
	Work w;
	const int size       = TILE + 2 * BORDER;
	const float bmin[3]  = { map.mins.x + tx * TILE * CELL, map.mins.z - 8, -map.maxs.y + ty * TILE * CELL };
	const float bmax[3]  = { bmin[0] + TILE * CELL, map.maxs.z + 8, bmin[2] + TILE * CELL };
	const float wide0[3] = { bmin[0] - BORDER * CELL, bmin[1], bmin[2] - BORDER * CELL };
	const float wide1[3] = { bmax[0] + BORDER * CELL, bmax[1], bmax[2] + BORDER * CELL };
	const int climb      = (int)(STEP / LAYER);
	mesh->removeTile(mesh->getTileRefAt(tx, ty, 0), nullptr, nullptr);
	if (!rcCreateHeightfield(&w.context, *w.solid, size, size, wide0, wide1, CELL, LAYER))
	{
		return false;
	}

	std::vector<Block> blocks;
	const auto add = [&](const Solid &s, Vec at) {
		const int x0 = std::max(0, (int)std::floor((s.mins.x + at.x - HALF - wide0[0]) / CELL)), x1 = std::min(size - 1, (int)std::ceil((s.maxs.x + at.x + HALF - wide0[0]) / CELL));
		const int y0 = std::max(0, (int)std::floor((-s.maxs.y - at.y - HALF - wide0[2]) / CELL)), y1 = std::min(size - 1, (int)std::ceil((-s.mins.y - at.y + HALF - wide0[2]) / CELL));
		for (int y = y0; y <= y1; y++)
		{
			for (int x = x0; x <= x1; x++)
			{
				float low, high;
				bool walkable;
				if (!column(s, at, HALF, CROUCHED, wide0[0] + (x + 0.5f) * CELL, -(wide0[2] + (y + 0.5f) * CELL), low, high, walkable) || high <= wide0[1] || low >= wide1[1])
				{
					continue;
				}
				const int bottom = std::max(0, (int)std::floor((low - wide0[1]) / LAYER));
				const int top    = std::min(RC_SPAN_MAX_HEIGHT, std::max(bottom + 1, (int)std::ceil((std::min(high, wide1[1]) - wide0[1]) / LAYER - 0.01f)));
				if (bottom < top)
				{
					blocks.push_back({ y * size + x, bottom, top, walkable });
				}
			}
		}
	};
	std::vector<std::pair<const Solid *, Vec> > water;
	const auto take = [&](const Solid &s, Vec at) {
		s.water ? water.push_back(std::make_pair(&s, at)) : add(s, at);
	};
	for (int i : nearby[square])
	{
		take(map.solids[i], Vec{ 0, 0, 0 });
	}
	for (int i : moving)
	{
		const Part &part = parts[map.solids[i].model];
		if (part.solid && !part.door)
		{
			take(map.solids[i], part.origin);
		}
	}
	pile(blocks, size, w.context, *w.solid);

	// The solids were widened by a crouching player's height, so any gap at all is enough to crouch in.
	if (!rcBuildCompactHeightfield(&w.context, 1, climb, *w.solid, *w.open))
	{
		return false;
	}
	for (int i = 0; i < w.open->spanCount; i++)
	{
		if (w.open->areas[i] != RC_NULL_AREA && w.open->spans[i].h < (STANDING - CROUCHED) / LAYER)
		{
			w.open->areas[i] = AREA_CROUCH;
		}
	}
	for (const auto &pool : water)
	{
		for (int i = 0; i < size * size; i++)
		{
			float low, high;
			bool flat;
			if (!column(*pool.first, pool.second, 0, 0, wide0[0] + (i % size + 0.5f) * CELL, -(wide0[2] + (i / size + 0.5f) * CELL), low, high, flat))
			{
				continue;
			}
			const rcCompactCell &cell = w.open->cells[i];
			for (unsigned int k = cell.index; k < cell.index + cell.count; k++)
			{
				const float floor = wide0[1] + w.open->spans[k].y * LAYER, ceiling = floor + w.open->spans[k].h * LAYER + CROUCHED;
				if (w.open->areas[k] != RC_NULL_AREA && low < floor + DEEP && high > floor + DEEP)
				{
					w.open->areas[k] = (w.open->spans[k].h < 255 && high > ceiling - AIR) || high > floor + SEA ? (unsigned char)RC_NULL_AREA : (unsigned char)AREA_SWIM;
				}
			}
		}
	}
	const bool shrunk = rcErodeWalkableArea(&w.context, MARGIN, *w.open);
	for (int i : moving)
	{
		const Solid &s   = map.solids[i];
		const Part &part = parts[s.model];
		if (part.door)
		{
			const float a[3] = { s.mins.x + part.origin.x - HALF, s.mins.z + part.origin.z - STEP, -s.maxs.y - part.origin.y - HALF };
			const float b[3] = { s.maxs.x + part.origin.x + HALF, s.maxs.z + part.origin.z, -s.mins.y - part.origin.y + HALF };
			rcMarkBoxArea(&w.context, a, b, part.door == NAV_DOOR ? AREA_DOOR : part.door == NAV_AXIS ? AREA_AXIS : AREA_ALLIES, *w.open);
		}
	}
	if (!shrunk || !rcBuildDistanceField(&w.context, *w.open) || !rcBuildRegions(&w.context, *w.open, BORDER, 16, 200)
	    || !rcBuildContours(&w.context, *w.open, 1.1f, 24, *w.contours) || !rcBuildPolyMesh(&w.context, *w.contours, DT_VERTS_PER_POLYGON, *w.polys))
	{
		return false;
	}
	if (w.polys->npolys == 0)
	{
		return true;
	}
	if (!rcBuildPolyMeshDetail(&w.context, *w.polys, *w.open, 6 * CELL, 2 * LAYER, *w.detail))
	{
		return false;
	}
	for (int i = 0; i < w.polys->npolys; i++)
	{
		w.polys->flags[i] = w.polys->areas[i] < AREAS ? FLAGS[w.polys->areas[i]] : 0;
	}
	dtNavMeshCreateParams p;
	memset(&p, 0, sizeof(p));
	p.verts            = w.polys->verts;
	p.vertCount        = w.polys->nverts;
	p.polys            = w.polys->polys;
	p.polyAreas        = w.polys->areas;
	p.polyFlags        = w.polys->flags;
	p.polyCount        = w.polys->npolys;
	p.nvp              = w.polys->nvp;
	p.detailMeshes     = w.detail->meshes;
	p.detailVerts      = w.detail->verts;
	p.detailVertsCount = w.detail->nverts;
	p.detailTris       = w.detail->tris;
	p.detailTriCount   = w.detail->ntris;
	p.walkableHeight   = CROUCHED;
	p.walkableRadius   = MARGIN * CELL;
	p.walkableClimb    = STEP;
	p.tileX            = tx;
	p.tileY            = ty;
	rcVcopy(p.bmin, w.polys->bmin);
	rcVcopy(p.bmax, w.polys->bmax);
	p.cs          = CELL;
	p.ch          = LAYER;
	p.buildBvTree = true;
	unsigned char *data = nullptr;
	int bytes           = 0;
	if (!dtCreateNavMeshData(&p, &data, &bytes))
	{
		return false;
	}
	if (dtStatusFailed(mesh->addTile(data, bytes, DT_TILE_FREE_DATA, 0, nullptr)))
	{
		dtFree(data);
		return false;
	}
	return true;
}
