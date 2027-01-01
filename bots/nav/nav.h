/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file nav.h
 * @brief Finding the way on a map. Plain C, so the game's code can use it. Positions are the game's (z is up), at a
 * player's FEET: the game's own origin is 24 higher.
 */
#ifndef BOTS_NAV_H
#define BOTS_NAV_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct nav_s nav_t;

/// How to get to a corner of a path from the one before it.
enum
{
	NAV_WALK   = 1,
	NAV_CROUCH = 2,  ///< a low ceiling on the way
	NAV_DROP   = 4,  ///< step off the edge and fall
	NAV_JUMP   = 8,  ///< jump up or across
	NAV_LADDER = 16,
	NAV_DOOR   = 32,
	NAV_AXIS   = 64,  ///< a door only the Axis can open
	NAV_ALLIES = 128, ///< a door only the Allies can open
	NAV_SWIM   = 256, ///< deep water with air above it; nobody goes where there is none, or into the sea
	NAV_ALL    = 511,
	NAV_DUCK   = 512, ///< with a jump or a drop: crouched, it only fits so
	NAV_CLOSED = 1024, ///< see Nav_Close
	NAV_LINK   = NAV_DROP | NAV_JUMP | NAV_LADDER
};

typedef struct
{
	float at[3];
	int how;
	unsigned link; ///< which drop, jump or ladder leads here; 0 for a way on foot
	int face;      ///< ladders: the direction to look in to hold on, in degrees
} navCorner_t;

#define NAV_WIDE 100.f ///< a place to shun that is wider costs by how far one goes through it, not once for each step

/// A round place one would rather not walk over: a mine, or a spot where one hung before.
typedef struct
{
	float at[3];
	float radius;
	float dear; ///< seems this much further away
} navShun_t;

/// Who wants to go somewhere.
typedef struct
{
	int allowed;    ///< NAV_ values
	unsigned taste; ///< any number: with it the same places always seem as far, to another number other ones do
	float spread;   ///< 0 takes the shortest way; 1 finds some places up to twice as far as they are
	const navShun_t *shuns; ///< may be NULL
	int shunCount;
} navWalker_t;

/// Reads a map file. Returns NULL, with the reason in @p why, when it can't be used.
nav_t *Nav_Create(const void *bsp, size_t size, char *why, int whySize);
void Nav_Free(nav_t *nav);

/// What was worked out before for this map, to be kept in a file. Nav_Save's result is to be given to free().
/// Nav_Load belongs between Nav_Create and Nav_Start, and returns 0 when the file is of another map or damaged.
int Nav_Load(nav_t *nav, const void *data, size_t size);
void *Nav_Save(nav_t *nav, size_t *size);
/// Whether there is anything new to save.
int Nav_Unsaved(const nav_t *nav);

/// Tells whether a moving or changing part of the map ("*1" and up) is in the way now, and where it stands.
void Nav_SetModel(nav_t *nav, int model, int solid, const float origin[3], const float angles[3]);
/// Starts to work out the map, on threads of its own. Nothing below may be used before Nav_Ready says it is done.
void Nav_Start(nav_t *nav);
int Nav_Ready(const nav_t *nav);
/// To be called all the time: puts in up to @p most squares that are ready. Returns how many are left to do.
int Nav_Work(nav_t *nav, int most);

/// The nearest place to stand, no further than @p reach to the side. Returns 0 when there is none.
int Nav_Place(const nav_t *nav, const float at[3], float reach, float out[3]);
/// Whether one can walk there in a straight line.
int Nav_Straight(const nav_t *nav, const float from[3], const float to[3], int allowed);
/// Any place one can get to from here, and back.
int Nav_Anywhere(const nav_t *nav, const float from[3], int allowed, float out[3]);
/// The corners of the best way. Returns how many, 0 for none. @p whole is 0 when the way ends as near as one can get.
/// @p length may be NULL, or gets how far it is, counting slow parts as further.
int Nav_Path(const nav_t *nav, const float from[3], const float to[3], const navWalker_t *who, navCorner_t *corners, int most, int *whole, float *length);
/// Closes a drop, jump or ladder that turned out not to work, or opens it again.
void Nav_Close(nav_t *nav, unsigned link, int closed);

#ifdef __cplusplus
}
#endif

#endif
