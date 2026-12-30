/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file space.h
 * @brief Where a player's box fits, and what it hits on its way.
 *
 * The game's player is a square box that never turns, and the game asks "does the box hit this solid?" by widening the
 * solid's sides instead. We do the same: in the widened map the player is a point, the middle of its feet.
 */
#ifndef BOTS_NAV_SPACE_H
#define BOTS_NAV_SPACE_H

#include "map.h"

namespace nav
{
const float HALF     = 18.f; ///< half the player's width
const float CROUCHED = 48.f;
const float STANDING = 72.f;
const float FLAT     = 0.7f; ///< MIN_WALK_NORMAL: steeper than this and the player slides

/// How far a plane of a solid reaches towards the player's point, with the solid standing at @p at.
inline float widened(const Plane &p, Vec at, float half, float height)
{
	return p.d + half * ((p.n.x < 0 ? -p.n.x : p.n.x) + (p.n.y < 0 ? -p.n.y : p.n.y)) + (p.n.z < 0 ? -p.n.z * height : 0) + p.n.x * at.x + p.n.y * at.y + p.n.z * at.z;
}

/// Where the line up through (x, y) is inside the widened solid. False when it misses. @p flat: its top carries the player.
bool column(const Solid &s, Vec at, float half, float height, float x, float y, float &low, float &high, bool &flat);

struct Hit
{
	float part;  ///< how much of the way was free, 0 to 1
	Vec end;     ///< the point reached, just off the surface
	Vec normal;
	bool inside; ///< started within a solid
	const Solid *solid;
};

/// A piece of the map with the solids in it, for tracing.
class Space
{
public:
	void add(const Solid *solid, Vec at) { placed.push_back({ solid, at }); }
	Hit trace(Vec from, Vec to, float height) const;
	/// The floor under a place a player fits in, no further down than @p depth. False when there is none or it is too steep.
	bool floor(Vec from, float depth, float height, Vec &out) const;
	/// Lets a player fly from @p at until it lands on a floor. False when it falls too far or too long.
	bool fly(Vec at, Vec speed, float height, Vec &landed) const;

private:
	struct Placed
	{
		const Solid *solid;
		Vec at;
	};
	std::vector<Placed> placed;
};

inline Vec operator+(Vec a, Vec b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
inline Vec operator-(Vec a, Vec b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
inline Vec operator*(Vec a, float f) { return { a.x * f, a.y * f, a.z * f }; }
inline float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
} // namespace nav

#endif
