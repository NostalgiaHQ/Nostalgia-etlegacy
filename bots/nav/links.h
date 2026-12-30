/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file links.h
 * @brief Ways that are not walking: off a ledge, up or across with a jump, up and down a ladder.
 */
#ifndef BOTS_NAV_LINKS_H
#define BOTS_NAV_LINKS_H

#include "space.h"

#include <vector>

namespace nav
{
struct Link
{
	enum Kind { DROP, FALL, JUMP, LADDER }; ///< FALL is a drop that hurts
	Vec from, to;                           ///< feet
	Kind kind;
	bool crouch;                            ///< only fits crouched
	int face;                               ///< ladders: the direction to look in to hold on, in degrees; otherwise 0
};

/// A piece of the edge of the walkable floor, and the way out of it.
struct Edge
{
	Vec a, b;
	Vec out; ///< level, of length 1
};

/// Adds the ways off this edge.
void linksFromEdge(const Space &space, const Edge &edge, std::vector<Link> &out);
/// Adds the ways up and down a ladder.
void linksFromLadder(const Space &space, const Solid &ladder, Vec at, std::vector<Link> &out);
} // namespace nav

#endif
