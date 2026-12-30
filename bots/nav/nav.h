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
	NAV_ALL    = 511
};

typedef struct
{
	float at[3];
	int how;
} navCorner_t;

/// Reads a map file. Returns NULL, with the reason in @p why, when it can't be used.
nav_t *Nav_Create(const void *bsp, size_t size, char *why, int whySize);
void Nav_Free(nav_t *nav);

/// Tells whether a moving or changing part of the map ("*1" and up) is in the way now, and where it stands.
void Nav_SetModel(nav_t *nav, int model, int solid, const float origin[3]);
/// Works out the whole map on a thread of its own. Until Nav_Ready says it is done, only Nav_Ready and Nav_Free may be
/// called.
void Nav_Start(nav_t *nav);
int Nav_Ready(const nav_t *nav);
/// Works out up to @p most of the squares that have changed. Returns how many are left.
int Nav_Work(nav_t *nav, int most);

/// The nearest place to stand, no further than @p reach to the side. Returns 0 when there is none.
int Nav_Place(const nav_t *nav, const float at[3], float reach, float out[3]);
/// Whether one can walk there in a straight line.
int Nav_Straight(const nav_t *nav, const float from[3], const float to[3], int allowed);
/// Any place that can be walked to from here.
int Nav_Anywhere(const nav_t *nav, const float from[3], int allowed, float out[3]);
/// The corners of the shortest way. Returns how many, 0 for none. @p whole is 0 when the way ends as near as one can get.
int Nav_Path(const nav_t *nav, const float from[3], const float to[3], int allowed, navCorner_t *corners, int most, int *whole);

#ifdef __cplusplus
}
#endif

#endif
