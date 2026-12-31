/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file shun.c
 * @brief Where not to walk: mines a side knows of, which are its own and the enemy's that were spotted, and the spot where a
 * bot has just hung. A mine goes off under anybody, its own side too.
 */
#include "bots.h"

#define EVERY  250   // ms
#define MOST   24    // of one side, the last place is for the bot's own
#define MINE   76.f  // the game looks for feet this near (LANDMINE_TRIGGER_DIST), and a player is 18 wide each way
#define DEAR   900.f

static navShun_t known[2][MOST];
static int       knownCount[2], nextTime;

void Shun_Update(int now)
{
	int i, side;

	if (now < nextTime && nextTime - now <= EVERY)
	{
		return;
	}
	nextTime      = now + EVERY;
	knownCount[0] = knownCount[1] = 0;
	for (i = MAX_CLIENTS; i < level.num_entities; i++)
	{
		const gentity_t *ent = &g_entities[i];

		if (!ent->inuse || ent->s.eType != ET_MISSILE || ent->methodOfDeath != MOD_LANDMINE || G_LandmineUnarmed((gentity_t *)ent))
		{
			continue;
		}
		for (side = 0; side < 2; side++)
		{
			const team_t team = side ? TEAM_ALLIES : TEAM_AXIS;

			if (knownCount[side] < MOST - 1 && (ent->s.teamNum == team || G_LandmineSpotted((gentity_t *)ent)))
			{
				navShun_t *shun = &known[side][knownCount[side]++];

				VectorCopy(ent->r.currentOrigin, shun->at);
				shun->radius = MINE;
				shun->dear   = DEAR;
			}
		}
	}
}

const navShun_t *Shun_List(const gentity_t *ent, const walk_t *w, int now, int *count)
{
	const int side = ent->client->sess.sessionTeam == TEAM_ALLIES ? 1 : 0;

	*count = knownCount[side];
	if (now < w->shunUntil)
	{
		known[side][(*count)++] = w->shun;
	}
	return known[side];
}

void Shun_Guard(const gentity_t *ent, const walk_t *w, float yaw, usercmd_t *cmd)
{
	const int   side  = ent->client->sess.sessionTeam == TEAM_ALLIES ? 1 : 0;
	const float angle = DEG2RAD(yaw);
	vec3_t      dir   = { cmd->forwardmove * cos(angle) + cmd->rightmove * sin(angle), cmd->forwardmove * sin(angle) - cmd->rightmove * cos(angle), 0 };
	qboolean    turned = qfalse;
	int         i;

	if (VectorNormalize(dir) < 1 || w->leap.going || w->tries > 4) // with no other way left it takes the chance
	{
		return;
	}
	for (i = 0; i < knownCount[side]; i++)
	{
		vec3_t to;
		float  distance, into;

		VectorSubtract(known[side][i].at, ent->client->ps.origin, to);
		if (fabs(to[2]) > 90)
		{
			continue;
		}
		to[2]    = 0;
		distance = VectorNormalize(to);
		into     = DotProduct(to, dir);
		if (distance < MINE + 34 && into > 0)
		{
			// Along the edge instead of over it; away from it when it is too near already.
			VectorMA(dir, -into - (distance < MINE + 8 ? 0.5f : 0), to, dir);
			turned = qtrue;
		}
	}
	if (turned)
	{
		cmd->forwardmove = cmd->rightmove = 0;
		if (VectorNormalize(dir) > 0.1f)
		{
			Walk_Press(yaw, dir, 1, cmd);
		}
	}
}
