/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file mesh.cpp
 * @brief Builds the navigation mesh with Recast, a square at a time, on threads of its own.
 *
 * Recast usually shrinks the floor by a round figure's radius. Here the map's solids are widened instead (space.h), so
 * the mesh is exactly where the middle of a player's feet can be.
 */
#include "mesh.h"

#include "DetourNavMeshBuilder.h"
#include "Recast.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef __linux__
#include <unistd.h>
#endif

namespace
{
using nav::Solid;
using nav::Vec;

const float CELL   = 4.f;   // side of a cell
const float LAYER  = 2.f;   // height of one
const int TILE     = 96;    // cells along a square
const float SIDE   = TILE * CELL;
const int MARGIN   = 1;     // cells kept free at every edge
const int BORDER   = MARGIN + 3;
const float ROOM   = nav::HALF + BORDER * CELL; // solids this far outside a square still count in it
const float REACH  = 100.f; // and moving ones this much further, for the jumps
const float STEP   = 18.f;
const int CLIMB    = 8;     // layers: heights are rounded, so 18 units could really be up to 20, which nobody can step on
const int NUMBERS  = 22;    // bits Detour has for the number of a square and of a polygon in it
const int WAYS     = 160;   // most jumps, drops and ladders that start in a square
const float GRIP   = 12.f;  // how close to the floor's edge such a way has to start and end

const float DEEP   = 56.f;  // water higher than this above the floor carries the player
const float SEA    = 200.f; // and higher than this it is the sea or a lake, which nobody crosses
const float AIR    = 16.f;  // room needed between the water and the ceiling to breathe

const unsigned short FLAGS[nav::AREAS] = { 0, NAV_WALK, NAV_CROUCH, NAV_DOOR, NAV_AXIS, NAV_ALLIES, NAV_SWIM, NAV_DROP, NAV_DROP, NAV_JUMP, NAV_LADDER };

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
		rcAddSpan(&context, out, all.cell % size, all.cell / size, (unsigned short)all.bottom, (unsigned short)all.top, all.walkable ? (unsigned char)nav::AREA_STAND : RC_NULL_AREA, 0);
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
	{
		std::lock_guard<std::mutex> hold(lock);
		stop = true;
	}
	wake.notify_all();
	for (std::thread &t : workers)
	{
		t.join();
	}
	dtFreeNavMeshQuery(query);
	dtFreeNavMesh(mesh);
}

namespace
{
/// The squares a box touches.
struct Range
{
	int x0, x1, y0, y1;
	Range(const nav_s &nav, Vec mins, Vec maxs, float room)
		: x0(std::max(0, (int)((mins.x - room - nav.map.mins.x) / SIDE))), x1(std::min(nav.across - 1, (int)((maxs.x + room - nav.map.mins.x) / SIDE))),
		y0(std::max(0, (int)((nav.map.maxs.y - maxs.y - room) / SIDE))), y1(std::min(nav.along - 1, (int)((nav.map.maxs.y - mins.y + room) / SIDE)))
	{
	}
	bool holds(int x, int y) const { return x >= x0 && x <= x1 && y >= y0 && y <= y1; }
};
} // namespace

bool nav_s::start(std::string &why)
{
	across   = (int)std::ceil((map.maxs.x - map.mins.x) / SIDE);
	along    = (int)std::ceil((map.maxs.y - map.mins.y) / SIDE);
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
	params.tileWidth  = params.tileHeight = SIDE;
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
	wanted.assign(across * along, 0);
	isWaiting.assign(across * along, 1);
	for (int i = across * along - 1; i >= 0; i--)
	{
		waiting.push_back(i);
	}
	rank.assign(map.solids.size(), 0);
	std::vector<int> counts(map.models, 0);
	for (int i = 0; i < (int)map.solids.size(); i++)
	{
		const Solid &s = map.solids[i];
		if (s.model != 0)
		{
			rank[i] = counts[s.model]++;
			moving.push_back(i);
			continue;
		}
		const Range r(*this, s.mins, s.maxs, ROOM);
		for (int y = r.y0; y <= r.y1; y++)
		{
			for (int x = r.x0; x <= r.x1; x++)
			{
				nearby[y * across + x].push_back(i);
			}
		}
	}

	// How the map's parts stand before the game says otherwise: what has yet to be built is missing, doors let through.
	parts.assign(map.models, nav::Part{ false, { 0, 0, 0 }, 0, { 0, 0, 0 }, nullptr });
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
			else if (strcmp(kind, "trigger_hurt") == 0 && !(atoi(e.get("spawnflags")) & 1)) // barbed wire, a pit
			{
				hurts.push_back(map.boxes[m]);
			}
		}
	}
	return true;
}

/// Looks again at the squares a solid stands in.
void nav_s::touch(const Solid &solid, Vec at)
{
	const Range r(*this, solid.mins + at, solid.maxs + at, ROOM + REACH);
	for (int y = r.y0; y <= r.y1; y++)
	{
		for (int x = r.x0; x <= r.x1; x++)
		{
			if (!isWaiting[y * across + x])
			{
				isWaiting[y * across + x] = 1;
				waiting.push_back(y * across + x);
			}
		}
	}
}

/// Turns a solid as the game turns the part it belongs to: pitch, yaw and roll, in degrees.
static Solid asTurned(const Solid &solid, Vec angles)
{
	const float rad = 3.14159265f / 180;
	const float sp = std::sin(angles.x * rad), cp = std::cos(angles.x * rad), sy = std::sin(angles.y * rad), cy = std::cos(angles.y * rad), sr = std::sin(angles.z * rad), cr = std::cos(angles.z * rad);
	const Vec ahead = { cp * cy, cp * sy, -sp }, left = { sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, sr * cp }, up = { cr * sp * cy + sr * sy, cr * sp * sy - sr * cy, cr * cp };
	const auto turned = [&](Vec v) { return ahead * v.x + left * v.y + up * v.z; };
	Solid out         = solid;
	for (nav::Plane &p : out.planes)
	{
		p.n = turned(p.n);
	}
	out.mins = { 1e9f, 1e9f, 1e9f };
	out.maxs = { -1e9f, -1e9f, -1e9f };
	for (int i = 0; i < 8; i++)
	{
		const Vec v = turned(Vec{ i & 1 ? solid.maxs.x : solid.mins.x, i & 2 ? solid.maxs.y : solid.mins.y, i & 4 ? solid.maxs.z : solid.mins.z });
		out.mins    = { std::min(out.mins.x, v.x), std::min(out.mins.y, v.y), std::min(out.mins.z, v.z) };
		out.maxs    = { std::max(out.maxs.x, v.x), std::max(out.maxs.y, v.y), std::max(out.maxs.z, v.z) };
	}
	return out;
}

const Solid &nav_s::standing(const std::vector<nav::Part> &all, int solid) const
{
	const nav::Part &part = all[map.solids[solid].model];
	return part.turned ? (*part.turned)[rank[solid]] : map.solids[solid];
}

void nav_s::change(int model, bool solid, Vec origin, Vec angles)
{
	if (model < 1 || model >= map.models)
	{
		return;
	}
	nav::Part &part        = parts[model];
	const nav::Part before = part;
	const auto whole       = [](float degrees) { return std::fmod(std::round(degrees) + 720.f, 360.f); };
	origin                 = { std::round(origin.x), std::round(origin.y), std::round(origin.z) };
	angles                 = { whole(angles.x), whole(angles.y), whole(angles.z) };
	const bool same        = before.origin.x == origin.x && before.origin.y == origin.y && before.origin.z == origin.z
	                         && before.angles.x == angles.x && before.angles.y == angles.y && before.angles.z == angles.z;
	if (before.solid == solid && (!solid || same))
	{
		return;
	}
	for (int i : moving)
	{
		if (map.solids[i].model == model && before.solid)
		{
			touch(standing(parts, i), before.origin);
		}
	}
	part.solid  = solid;
	part.origin = origin;
	part.angles = angles;
	part.turned = nullptr;
	if (angles.x != 0 || angles.y != 0 || angles.z != 0)
	{
		auto turned = std::make_shared<std::vector<Solid> >();
		for (int i : moving)
		{
			if (map.solids[i].model == model)
			{
				turned->push_back(asTurned(map.solids[i], angles));
			}
		}
		part.turned = turned;
	}
	for (int i : moving)
	{
		if (map.solids[i].model == model && solid)
		{
			touch(standing(parts, i), origin);
		}
	}
}

/// A number that stands for a square and for all the parts in it, where they are now.
uint64_t nav_s::keyOf(int square) const
{
	uint64_t key = nav::hash(&square, sizeof(square));
	for (int i : moving)
	{
		const Solid &s        = standing(parts, i);
		const nav::Part &part = parts[s.model];
		if ((part.solid || part.door) && Range(*this, s.mins + part.origin, s.maxs + part.origin, ROOM + REACH).holds(square % across, square / across))
		{
			const int what[5] = { i, part.door, (int)std::lround(part.origin.x), (int)std::lround(part.origin.y), (int)std::lround(part.origin.z) };
			key               = nav::hash(what, sizeof(what), key);
			if (part.turned)
			{
				const int how[3] = { (int)part.angles.x, (int)part.angles.y, (int)part.angles.z };
				key              = nav::hash(how, sizeof(how), key);
			}
		}
	}
	return key;
}

void nav_s::place(int square, const nav::Blob &data)
{
	mesh->removeTile(mesh->getTileRefAt(square % across, square / across, 0), nullptr, nullptr);
	if (data.empty())
	{
		return;
	}
	unsigned char *copy = (unsigned char *)dtAlloc(data.size(), DT_ALLOC_PERM); // Detour writes in it
	if (!copy)
	{
		return;
	}
	memcpy(copy, data.data(), data.size());
	if (dtStatusFailed(mesh->addTile(copy, (int)data.size(), DT_TILE_FREE_DATA, 0, nullptr)))
	{
		dtFree(copy);
	}
}

void nav_s::startWorkers()
{
	const int count = std::min(4, std::max(1, (int)std::thread::hardware_concurrency() / 2));
	for (int i = 0; i < count; i++)
	{
		workers.emplace_back([this] { labour(); });
	}
}

void nav_s::labour()
{
#ifdef __linux__
	if (nice(10) == -1) // this thread only: the game goes first
	{
	}
#endif
	for (;;)
	{
		nav::Job job;
		{
			std::unique_lock<std::mutex> hold(lock);
			wake.wait(hold, [this] { return stop || !jobs.empty(); });
			if (stop)
			{
				return;
			}
			job = std::move(jobs.front());
			jobs.pop_front();
		}
		nav::Done d = { job.square, job.key, work(job) };
		std::lock_guard<std::mutex> hold(lock);
		done.push_back(std::move(d));
	}
}

int nav_s::turn(int most)
{
	std::vector<nav::Done> in;
	{
		std::lock_guard<std::mutex> hold(lock);
		const size_t n = std::min(done.size(), (size_t)most);
		in.assign(std::make_move_iterator(done.end() - n), std::make_move_iterator(done.end()));
		done.resize(done.size() - n);
	}
	for (const nav::Done &d : in)
	{
		underWay--;
		store.put(d.key, d.square, d.data);
		if (wanted[d.square] == d.key) // else something changed since it was handed out
		{
			place(d.square, d.data);
		}
	}
	int used = 0;
	std::shared_ptr<const std::vector<nav::Part> > now;
	while (!waiting.empty() && used < most)
	{
		const int square = waiting.back();
		waiting.pop_back();
		isWaiting[square] = 0;
		const uint64_t key = keyOf(square);
		if (key == wanted[square])
		{
			continue;
		}
		wanted[square] = key;
		if (const nav::Blob *known = store.find(key))
		{
			place(square, *known);
			used++;
			continue;
		}
		underWay++;
		if (!now)
		{
			now = std::make_shared<const std::vector<nav::Part> >(parts);
		}
		{
			std::lock_guard<std::mutex> hold(lock);
			jobs.push_back(nav::Job{ square, key, now });
		}
		wake.notify_one();
	}
	ready |= waiting.empty() && !underWay;
	return (int)waiting.size() + underWay;
}

/// The drops, jumps and ladders that start in a square.
void nav_s::findLinks(const nav::Job &job, const std::vector<nav::Edge> &edges, std::vector<nav::Link> &out) const
{
	const int tx = job.square % across, ty = job.square / across;
	std::vector<int> near;
	for (int y = std::max(0, ty - 1); y <= std::min(along - 1, ty + 1); y++)
	{
		for (int x = std::max(0, tx - 1); x <= std::min(across - 1, tx + 1); x++)
		{
			near.insert(near.end(), nearby[y * across + x].begin(), nearby[y * across + x].end());
		}
	}
	std::sort(near.begin(), near.end());
	near.erase(std::unique(near.begin(), near.end()), near.end());
	nav::Space space;
	std::vector<std::pair<const Solid *, Vec> > ladders;
	const auto take = [&](const Solid &s, Vec at) {
		if (!s.water)
		{
			space.add(&s, at);
			if (!s.rungs.empty())
			{
				ladders.push_back(std::make_pair(&s, at));
			}
		}
	};
	for (int i : near)
	{
		take(map.solids[i], Vec{ 0, 0, 0 });
	}
	for (int i : moving)
	{
		const nav::Part &part = (*job.parts)[map.solids[i].model];
		const Solid &s        = standing(*job.parts, i);
		if (part.solid && !part.door && Range(*this, s.mins + part.origin, s.maxs + part.origin, ROOM + SIDE).holds(tx, ty))
		{
			take(s, part.origin);
		}
	}
	for (const auto &ladder : ladders)
	{
		nav::linksFromLadder(space, *ladder.first, ladder.second, out);
	}
	for (const nav::Edge &edge : edges)
	{
		nav::linksFromEdge(space, edge, out);
	}
	const Vec lo = { map.mins.x + tx * SIDE, map.maxs.y - (ty + 1) * SIDE, 0 };
	out.erase(std::remove_if(out.begin(), out.end(), [&](const nav::Link &l) {
		return l.from.x < lo.x || l.from.x >= lo.x + SIDE || l.from.y <= lo.y || l.from.y > lo.y + SIDE || std::fabs(l.to.x - l.from.x) > SIDE || std::fabs(l.to.y - l.from.y) > SIDE;
	}), out.end());
	if (out.size() > (size_t)WAYS)
	{
		out.resize(WAYS);
	}
}

/// Runs on a worker. Reads the map, which never changes, and the job; nothing else.
nav::Blob nav_s::work(const nav::Job &job) const
{
	const int square = job.square, tx = square % across, ty = square / across;
	Work w;
	const int size       = TILE + 2 * BORDER;
	const float bmin[3]  = { map.mins.x + tx * SIDE, map.mins.z - 8, -map.maxs.y + ty * SIDE };
	const float bmax[3]  = { bmin[0] + SIDE, map.maxs.z + 8, bmin[2] + SIDE };
	const float wide0[3] = { bmin[0] - BORDER * CELL, bmin[1], bmin[2] - BORDER * CELL };
	const float wide1[3] = { bmax[0] + BORDER * CELL, bmax[1], bmax[2] + BORDER * CELL };
	if (!rcCreateHeightfield(&w.context, *w.solid, size, size, wide0, wide1, CELL, LAYER))
	{
		return {};
	}

	std::vector<Block> blocks;
	const auto add = [&](const Solid &s, Vec at) {
		const int x0 = std::max(0, (int)std::floor((s.mins.x + at.x - nav::HALF - wide0[0]) / CELL)), x1 = std::min(size - 1, (int)std::ceil((s.maxs.x + at.x + nav::HALF - wide0[0]) / CELL));
		const int y0 = std::max(0, (int)std::floor((-s.maxs.y - at.y - nav::HALF - wide0[2]) / CELL)), y1 = std::min(size - 1, (int)std::ceil((-s.mins.y - at.y + nav::HALF - wide0[2]) / CELL));
		for (int y = y0; y <= y1; y++)
		{
			for (int x = x0; x <= x1; x++)
			{
				float low, high;
				bool walkable;
				if (!nav::column(s, at, nav::HALF, nav::CROUCHED, wide0[0] + (x + 0.5f) * CELL, -(wide0[2] + (y + 0.5f) * CELL), low, high, walkable) || high <= wide0[1] || low >= wide1[1])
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
		const nav::Part &part = (*job.parts)[map.solids[i].model];
		if (part.solid && !part.door)
		{
			take(standing(*job.parts, i), part.origin);
		}
	}
	pile(blocks, size, w.context, *w.solid);

	// The solids were widened by a crouching player's height, so any gap at all is enough to crouch in.
	if (!rcBuildCompactHeightfield(&w.context, 1, CLIMB, *w.solid, *w.open))
	{
		return {};
	}
	for (int i = 0; i < w.open->spanCount; i++)
	{
		if (w.open->areas[i] != RC_NULL_AREA && w.open->spans[i].h < (nav::STANDING - nav::CROUCHED) / LAYER)
		{
			w.open->areas[i] = nav::AREA_CROUCH;
		}
	}
	for (const auto &pool : water)
	{
		for (int i = 0; i < size * size; i++)
		{
			float low, high;
			bool flat;
			if (!nav::column(*pool.first, pool.second, 0, 0, wide0[0] + (i % size + 0.5f) * CELL, -(wide0[2] + (i / size + 0.5f) * CELL), low, high, flat))
			{
				continue;
			}
			const rcCompactCell &cell = w.open->cells[i];
			for (unsigned int k = cell.index; k < cell.index + cell.count; k++)
			{
				const float floor = wide0[1] + w.open->spans[k].y * LAYER, ceiling = floor + w.open->spans[k].h * LAYER + nav::CROUCHED;
				if (w.open->areas[k] != RC_NULL_AREA && low < floor + DEEP && high > floor + DEEP)
				{
					w.open->areas[k] = (w.open->spans[k].h < 255 && high > ceiling - AIR) || high > floor + SEA ? (unsigned char)RC_NULL_AREA : (unsigned char)nav::AREA_SWIM;
				}
			}
		}
	}
	for (const auto &box : hurts)
	{
		const float a[3] = { box.first.x - nav::HALF, box.first.z - nav::STANDING, -box.second.y - nav::HALF };
		const float b[3] = { box.second.x + nav::HALF, box.second.z, -box.first.y + nav::HALF };
		rcMarkBoxArea(&w.context, a, b, RC_NULL_AREA, *w.open);
	}
	const bool shrunk = rcErodeWalkableArea(&w.context, MARGIN, *w.open);
	for (int i : moving)
	{
		const Solid &s        = standing(*job.parts, i);
		const nav::Part &part = (*job.parts)[s.model];
		if (part.door)
		{
			const float a[3] = { s.mins.x + part.origin.x - nav::HALF, s.mins.z + part.origin.z - STEP, -s.maxs.y - part.origin.y - nav::HALF };
			const float b[3] = { s.maxs.x + part.origin.x + nav::HALF, s.maxs.z + part.origin.z, -s.mins.y - part.origin.y + nav::HALF };
			rcMarkBoxArea(&w.context, a, b, part.door == NAV_DOOR ? nav::AREA_DOOR : part.door == NAV_AXIS ? nav::AREA_AXIS : nav::AREA_ALLIES, *w.open);
		}
	}
	if (!shrunk || !rcBuildDistanceField(&w.context, *w.open) || !rcBuildRegions(&w.context, *w.open, BORDER, 16, 200)
	    || !rcBuildContours(&w.context, *w.open, 1.1f, 24, *w.contours) || !rcBuildPolyMesh(&w.context, *w.contours, DT_VERTS_PER_POLYGON, *w.polys)
	    || w.polys->npolys == 0 || !rcBuildPolyMeshDetail(&w.context, *w.polys, *w.open, 6 * CELL, 2 * LAYER, *w.detail))
	{
		return {};
	}

	std::vector<nav::Edge> edges;
	const auto corner = [&](unsigned short v) {
		const unsigned short *at = &w.polys->verts[v * 3];
		const float r[3]         = { w.polys->bmin[0] + at[0] * CELL, w.polys->bmin[1] + (at[1] + 1) * LAYER, w.polys->bmin[2] + at[2] * CELL };
		Vec out;
		nav::toGame(r, &out.x);
		return out;
	};
	for (int i = 0; i < w.polys->npolys; i++)
	{
		w.polys->flags[i] = w.polys->areas[i] < nav::AREAS ? FLAGS[w.polys->areas[i]] : 0;
		const int nvp            = w.polys->nvp;
		const unsigned short *p  = &w.polys->polys[i * nvp * 2];
		Vec middle = { 0, 0, 0 };
		int n      = 0;
		for (; n < nvp && p[n] != RC_MESH_NULL_IDX; n++)
		{
			middle = middle + corner(p[n]);
		}
		middle = middle * (1.f / n);
		for (int j = 0; j < n && w.polys->areas[i] != nav::AREA_SWIM; j++)
		{
			if (p[nvp + j] == RC_MESH_NULL_IDX) // no neighbour: here the floor ends
			{
				const Vec a = corner(p[j]), b = corner(p[(j + 1) % n]);
				Vec o = { b.y - a.y, a.x - b.x, 0 };
				o     = o * (1 / std::max(0.01f, std::hypot(o.x, o.y)));
				edges.push_back({ a, b, dot(o, middle - a) > 0 ? o * -1 : o });
			}
		}
	}
	std::vector<nav::Link> links;
	findLinks(job, edges, links);
	std::vector<float> ends;
	std::vector<float> grip(links.size(), GRIP);
	std::vector<unsigned short> linkFlags;
	std::vector<unsigned char> linkAreas, oneWay(links.size(), 0);
	std::vector<unsigned int> faces;
	for (const nav::Link &l : links)
	{
		const nav::Area area = l.kind == nav::Link::DROP ? nav::AREA_DROP : l.kind == nav::Link::FALL ? nav::AREA_FALL : l.kind == nav::Link::JUMP ? nav::AREA_JUMP : nav::AREA_LADDER;
		float r[6];
		nav::toRecast(&l.from.x, r);
		nav::toRecast(&l.to.x, r + 3);
		ends.insert(ends.end(), r, r + 6);
		linkAreas.push_back(area);
		linkFlags.push_back(FLAGS[area] | (l.crouch ? NAV_DUCK : 0));
		faces.push_back(l.face);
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
	p.offMeshConVerts  = ends.data();
	p.offMeshConRad    = grip.data();
	p.offMeshConFlags  = linkFlags.data();
	p.offMeshConAreas  = linkAreas.data();
	p.offMeshConDir    = oneWay.data();
	p.offMeshConUserID = faces.data();
	p.offMeshConCount  = (int)links.size();
	p.walkableHeight   = nav::CROUCHED;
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
		return {};
	}
	nav::Blob out(data, data + bytes);
	dtFree(data);
	return out;
}
