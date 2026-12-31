/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file mesh.h
 * @brief The navigation mesh: the map cut into squares, each worked out on its own, so a wall that falls costs little.
 */
#ifndef BOTS_NAV_MESH_H
#define BOTS_NAV_MESH_H

#include "links.h"
#include "map.h"
#include "nav.h"
#include "store.h"

#include "DetourNavMesh.h"
#include "DetourNavMeshQuery.h"

#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>

namespace nav
{
/// What a piece of the floor, or a way between two, is. Detour knows them by number, up to 63.
enum Area : unsigned char
{
	AREA_NONE, AREA_STAND, AREA_CROUCH, AREA_DOOR, AREA_AXIS, AREA_ALLIES, AREA_SWIM, AREA_DROP, AREA_FALL, AREA_JUMP, AREA_LADDER, AREAS
};

/// A moving or changing part of the map.
struct Part
{
	bool solid;
	Vec origin;
	int door; ///< 0, or who can open it: NAV_DOOR for everyone, NAV_AXIS, NAV_ALLIES
	Vec angles = { 0, 0, 0 };
	std::shared_ptr<const std::vector<Solid> > turned; ///< its solids as they stand, when it is not as the map drew it
};

/// A square to work out, and how the map's parts stand for it.
struct Job
{
	int square;
	uint64_t key;
	std::shared_ptr<const std::vector<Part> > parts;
};
struct Done
{
	int square;
	uint64_t key;
	Blob data; ///< for Detour; empty when there is nothing to stand on
};
} // namespace nav

struct nav_s
{
	nav::Map map;
	uint64_t mapHash = 0;
	std::vector<nav::Part> parts;           ///< one for each model of the map; the first is the world
	std::vector<std::vector<int> > nearby;  ///< for each square, the world's solids that touch it
	std::vector<int> moving;                ///< the solids that belong to other models
	std::vector<int> rank;                ///< for each solid, the how many-eth of its model it is
	std::vector<std::pair<nav::Vec, nav::Vec> > hurts; ///< boxes nobody should walk into
	int across = 0, along = 0;
	dtNavMesh *mesh       = nullptr;
	dtNavMeshQuery *query = nullptr;
	nav::Store store;

	// Only the game's own thread uses these.
	std::vector<int> waiting;               ///< the squares to look at again
	std::vector<char> isWaiting;
	std::vector<uint64_t> wanted;           ///< for each square, the key of what stands in it now
	int underWay = 0;                       ///< jobs given out and not yet back
	bool ready   = false;                   ///< every square has been worked out once

	~nav_s();
	bool start(std::string &why);
	void change(int model, bool solid, nav::Vec origin, nav::Vec angles);
	void startWorkers();
	/// Hands out the squares that wait, and puts in up to @p most of those that are done. Returns how many are left.
	int turn(int most);

private:
	std::vector<std::thread> workers;
	std::mutex lock; // for the four below
	std::condition_variable wake;
	std::deque<nav::Job> jobs;
	std::vector<nav::Done> done;
	bool stop = false;

	void touch(const nav::Solid &solid, nav::Vec at);
	/// A solid of a moving part, turned as the part is.
	const nav::Solid &standing(const std::vector<nav::Part> &all, int solid) const;
	uint64_t keyOf(int square) const;
	void place(int square, const nav::Blob &data);
	void labour();
	nav::Blob work(const nav::Job &job) const;
	void findLinks(const nav::Job &job, const std::vector<nav::Edge> &edges, std::vector<nav::Link> &out) const;
};

namespace nav
{
/// Recast has y up, the game z.
inline void toRecast(const float *v, float *out)
{
	out[0] = v[0], out[1] = v[2], out[2] = -v[1];
}
inline void toGame(const float *v, float *out)
{
	const float x = v[0], y = v[1], z = v[2];
	out[0] = x, out[1] = -z, out[2] = y;
}
} // namespace nav

#endif
