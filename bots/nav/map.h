/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file map.h
 * @brief What a player bumps into, read from a map file (.bsp).
 */
#ifndef BOTS_NAV_MAP_H
#define BOTS_NAV_MAP_H

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace nav
{
struct Vec
{
	float x, y, z;
};

struct Plane
{
	Vec n; ///< points out of the solid
	float d;
};

/// A convex solid: a brush of the map, or one triangle of a curved surface made a little thick.
struct Solid
{
	std::vector<Plane> planes;
	Vec mins, maxs;
	int model;   ///< 0 is the world, others are the moving or changing parts ("*1" and up)
	bool water;  ///< not solid at all: to swim in
	std::vector<int> rungs; ///< which of its planes can be climbed like a ladder
};

/// One entity of the map, as its keys and values.
struct Entity
{
	std::vector<std::pair<std::string, std::string> > keys;
	const char *get(const char *key, const char *otherwise = "") const;
	bool vec(const char *key, Vec &out) const;
};

struct Map
{
	std::vector<Solid> solids;
	std::vector<Entity> entities;
	int models = 0;
	std::vector<std::pair<Vec, Vec> > boxes; ///< around each model
	Vec mins, maxs;
	std::string error;

	bool read(const void *data, size_t size);
};
} // namespace nav

#endif
