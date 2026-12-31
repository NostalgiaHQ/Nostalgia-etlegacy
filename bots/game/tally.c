/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file tally.c
 * @brief For tests: how everyone in a match spends their time, whoever they are. It looks at players from outside, so
 * people, these bots and any others are counted alike. bots_tally 1 turns it on; the sums come at the end of the match.
 */
#include "bots.h"

#define SLOW     20.f  // units a second: stands
#define HANGS    1500  // ms of pushing on without getting anywhere, for the place to be told
#define TOGETHER 500.f // this near to a comrade is not alone

static struct
{
	int alive, still, pushes, crouched, prone, together; // ms
	int pushSince;
	float way;
	vec3_t at;
} tallies[MAX_CLIENTS];

static vmCvar_t botsTally;
static int      lastTime;
static qboolean ended;

void Tally_Init(void)
{
	trap_Cvar_Register(&botsTally, "bots_tally", "0", 0);
	Com_Memset(tallies, 0, sizeof(tallies));
	lastTime = 0;
	ended    = qfalse;
}

static qboolean hasCompany(const gentity_t *ent)
{
	int i;

	for (i = 0; i < level.numConnectedClients; i++)
	{
		const gentity_t *mate = &g_entities[level.sortedClients[i]];

		if (mate != ent && mate->health > 0 && mate->client->sess.sessionTeam == ent->client->sess.sessionTeam && Distance(mate->client->ps.origin, ent->client->ps.origin) < TOGETHER)
		{
			return qtrue;
		}
	}
	return qfalse;
}

/// It moves again, or has stopped trying.
static void movesOn(int num, int now)
{
	const float *at = tallies[num].at;

	if (tallies[num].pushSince && now - tallies[num].pushSince > HANGS)
	{
		G_Printf("tally: %d hung for %d ms at %.0f %.0f %.0f\n", num, now - tallies[num].pushSince, at[0], at[1], at[2] - FEET);
	}
	tallies[num].pushSince = 0;
}

static void count(int num, int passed, int now)
{
	const gentity_t     *ent = &g_entities[num];
	const playerState_t *ps  = &ent->client->ps;
	const usercmd_t     *cmd = &ent->client->pers.cmd;
	const float         speed = VectorLength(ps->velocity), moved = Distance(ps->origin, tallies[num].at);

	if (speed > SLOW || (!cmd->forwardmove && !cmd->rightmove) || ps->pm_type != PM_NORMAL)
	{
		movesOn(num, now);
	}
	VectorCopy(ps->origin, tallies[num].at);
	if (ent->client->sess.sessionTeam == TEAM_SPECTATOR || (ps->pm_flags & PMF_LIMBO) || ps->pm_type != PM_NORMAL || ent->health <= 0)
	{
		tallies[num].pushSince = 0;
		return;
	}
	tallies[num].alive += passed;
	if (moved < 100)
	{
		tallies[num].way += moved; // not a start or a teleport
	}
	tallies[num].crouched += ps->pm_flags & PMF_DUCKED ? passed : 0;
	tallies[num].prone    += ps->eFlags & EF_PRONE ? passed : 0;
	tallies[num].together += hasCompany(ent) ? passed : 0;
	if (speed > SLOW)
	{
		return;
	}
	if (cmd->buttons & BUTTON_ATTACK)
	{
		return; // at work, or shooting
	}
	tallies[num].still += passed;
	if (cmd->forwardmove || cmd->rightmove)
	{
		tallies[num].pushes   += passed;
		tallies[num].pushSince = tallies[num].pushSince ? tallies[num].pushSince : now;
	}
}

static void tell(int now)
{
	char cs[MAX_STRING_CHARS];
	int  i;

	trap_GetConfigstring(CS_MULTI_MAPWINNER, cs, sizeof(cs));
	for (i = 0; i < level.numConnectedClients; i++)
	{
		const int       num  = level.sortedClients[i];
		const gclient_t *who = &level.clients[num];

		if (who->sess.sessionTeam != TEAM_SPECTATOR)
		{
			G_Printf("tally: %d %s class %d level %d alive %d still %d pushes %d crouched %d prone %d together %d way %.0f\n", num, who->sess.sessionTeam == TEAM_AXIS ? "axis" : "allies", who->sess.playerType,
			         bots[num].ours ? bots[num].level : 0, tallies[num].alive, tallies[num].still, tallies[num].pushes, tallies[num].crouched, tallies[num].prone, tallies[num].together, tallies[num].way);
		}
	}
	Throw_Report();
	G_Printf("tally: over after %d s, winner %s\n", (now - level.startTime) / 1000, Info_ValueForKey(cs, "w"));
}

void Tally_Frame(int now)
{
	const int passed = lastTime ? now - lastTime : 0;
	int       i;

	trap_Cvar_Update(&botsTally);
	lastTime = now;
	if (!botsTally.integer || ended)
	{
		return;
	}
	if (level.intermissiontime)
	{
		ended = qtrue;
		tell(now);
		return;
	}
	if (g_gamestate.integer != GS_PLAYING)
	{
		return;
	}
	for (i = 0; i < level.numConnectedClients; i++)
	{
		count(level.sortedClients[i], passed, now);
	}
}
