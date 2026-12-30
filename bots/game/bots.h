/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file bots.h
 * @brief Our bots, as the game sees them. They are players like any other: they join, and send the same commands a
 * person's keyboard and mouse would.
 */
#ifndef BOTS_BOTS_H
#define BOTS_BOTS_H

#include "../../src/game/g_local.h"
#include "../nav/nav.h"

// The game always has these two, but its header names them only in a build with Omni-Bot.
int trap_BotGetServerCommand(int clientNum, char *message, int size);
void trap_BotUserCommand(int clientNum, usercmd_t *ucmd);

#define WALK_CORNERS 64
#define FEET 24.f ///< the game's origin is this far above a player's feet

/// One bot on its way somewhere.
typedef struct
{
	vec3_t goal;                       ///< where to (feet)
	qboolean going;
	navCorner_t corners[WALK_CORNERS]; ///< the way there, or its first part
	int count, next;
	int whole;                         ///< the way leads all the way there
	int pathTime;                      ///< when the way was last worked out
	int startTime;
	vec3_t checkAt;                    ///< where it was at the last check, to notice being stuck
	int checkTime;
	int freeUntil;                     ///< getting itself free until then
	float freeYaw;                     ///< in this direction, from the way it wants to go
	int tries;                         ///< how often in a row
	int movedTime;                     ///< when it last moved at a fair speed
	int waitSince;                     ///< letting someone else through first, since then
	int stuck;                         ///< how often, since it left
	float yaw, pitch;                  ///< where it looks
	int doorTime;                      ///< when it last tried a door
} walk_t;

typedef struct
{
	qboolean ours;
	walk_t walk;
	int goalSerial;                    ///< the goal it knows; it gets a new one when the setting changes
	int retryTime;
	int deadTime, giveUpTime;          ///< when it died, and how long it waits for a medic
	qboolean arrived;
} bot_t;

/// The way finder of this map. NULL while it is being worked out, or when it can't be.
extern nav_t *botNav;

/// What this player may use on the way: its team's doors.
int Walk_Allowed(const gentity_t *ent);
void Walk_To(walk_t *w, gentity_t *ent, const vec3_t goal, int now);
/// Fills in the command for this moment. Returns qtrue on arrival.
qboolean Walk_Think(walk_t *w, gentity_t *ent, usercmd_t *cmd, int now);

void Bots_Init(void);
void Bots_Shutdown(void);
void Bots_Frame(int now);
void Bots_ClientConnected(int clientNum, qboolean isBot);
void Bots_ClientGone(int clientNum);

#endif
