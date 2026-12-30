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

#include "map.h"
#include "nav.h"

#include "DetourNavMesh.h"
#include "DetourNavMeshQuery.h"

#include <atomic>
#include <thread>

struct nav_s
{
	struct Part
	{
		bool solid;
		nav::Vec origin;
		int door; ///< 0, or who can open it: NAV_DOOR for everyone, NAV_AXIS, NAV_ALLIES
	};

	nav::Map map;
	std::vector<Part> parts;                ///< one for each model of the map; the first is the world
	std::vector<std::vector<int> > nearby;  ///< for each square, the world's solids that touch it
	std::vector<int> moving;                ///< the solids that belong to other models
	std::vector<int> waiting;               ///< the squares to work out, last first
	std::vector<char> isWaiting;
	int across = 0, along = 0;
	dtNavMesh *mesh       = nullptr;
	dtNavMeshQuery *query = nullptr;
	std::thread thread;
	std::atomic<bool> ready{ false }, stop{ false };

	~nav_s();
	bool start(std::string &why);
	void change(int model, bool solid, nav::Vec origin);
	bool work(int square);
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
