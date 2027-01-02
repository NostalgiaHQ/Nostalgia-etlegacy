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
 * bot has just hung. A mine goes off under anybody, its own side too. And where many of a side fell lately: those who attack
 * then take another way, if there is one, and come back to the first when the other costs as much.
 */
#include "bots.h"

#define EVERY  250   // ms
#define MOST   24    // of one side, the last place is for the bot's own
#define MINE   76.f  // the game looks for feet this near (LANDMINE_TRIGGER_DIST), and a player is 18 wide each way
#define DEAR   900.f

#define FALLS    32      // of each side, the last ones
#define RECENT   90000   // ms
#define LOOKS    2000
#define PLACES   6
#define PLACE    200.f   // as wide as this
#define WARNED   3       // that many have to fall there first
#define PRICE    250.f   // for each who fell, as a longer way
#define PRICIEST 2500.f
#define MINED    3       // a mine counts as this many: where one lies there are more
#define MINES    16      // places of each side where one went off under somebody
#define MINEFIELD 190.f  // as wide as this is the place nobody goes to again
#define MINES_LAST 600000 // ms: they lie there until somebody steps on them, and are laid anew
#define MINE_PRICE 1400.f // as a longer way
#define SHELLED  430.f   // as far as they scatter and hurt
#define BARRAGES 4

static navShun_t known[2][MOST + MINES + PLACES + BARRAGES + TRODDEN + PLAN_WAYS];
static navShun_t deadly[2][PLACES];
static int       deadlyCount[2];
static vec3_t    shelled[BARRAGES];
static int       shelledCount;
static struct
{
	vec3_t at;
	int time;
	int weight;
} falls[2][FALLS];
static struct
{
	vec3_t at;
	int time;
} mined[2][MINES];
static int       nextMined[2];
static int       nextFall[2], nextLook;
static int       knownCount[2], nextTime;

void Shun_Reset(void)
{
	Com_Memset(falls, 0, sizeof(falls));
	Com_Memset(mined, 0, sizeof(mined));
	nextMined[0] = nextMined[1] = 0;
	deadlyCount[0] = deadlyCount[1] = nextFall[0] = nextFall[1] = nextTime = 0;
}

/// Somebody stepped on a mine there: the whole side hears of it, and keeps away for long.
static void noteMine(int side, const vec3_t feet, int now)
{
	int i, place = -1;

	for (i = 0; i < MINES && place < 0; i++)
	{
		if (mined[side][i].time && Distance(mined[side][i].at, feet) < MINEFIELD * 0.6f)
		{
			place = i;
		}
	}
	if (place < 0)
	{
		place = nextMined[side]++ % MINES;
		VectorCopy(feet, mined[side][place].at);
	}
	mined[side][place].time = now;
}

void Shun_Fell(const gentity_t *ent, int now)
{
	const int side = ent->client->sess.sessionTeam == TEAM_ALLIES ? 1 : 0;
	const int i    = nextFall[side]++ % FALLS;

	VectorCopy(ent->client->ps.origin, falls[side][i].at);
	falls[side][i].at[2] -= FEET;
	falls[side][i].time   = now;
	falls[side][i].weight = ent->client->lasthurt_mod == MOD_LANDMINE ? MINED : 1;
	if (ent->client->lasthurt_mod == MOD_LANDMINE)
	{
		noteMine(side, falls[side][i].at, now);
	}
}

/// The places where the most of a side fell lately.
static void findDeadly(int side, int now)
{
	qboolean taken[FALLS] = { qfalse };
	int      i, k;

	for (deadlyCount[side] = 0; deadlyCount[side] < PLACES; deadlyCount[side]++)
	{
		navShun_t *place = &deadly[side][deadlyCount[side]];
		int       most   = 0, best = 0;

		for (i = 0; i < FALLS; i++)
		{
			int count = 0;

			for (k = 0; k < FALLS && falls[side][i].time && !taken[i]; k++)
			{
				count += falls[side][k].time && !taken[k] && now - falls[side][k].time < RECENT && Distance(falls[side][k].at, falls[side][i].at) < PLACE ? falls[side][k].weight : 0;
			}
			if (count > most)
			{
				most = count;
				best = i;
			}
		}
		if (most < WARNED)
		{
			return;
		}
		VectorCopy(falls[side][best].at, place->at);
		place->radius = PLACE;
		place->dear   = MIN(PRICIEST, most * PRICE);
		for (k = 0; k < FALLS; k++)
		{
			taken[k] = taken[k] || Distance(falls[side][k].at, place->at) < PLACE ? qtrue : qfalse;
		}
	}
}

/// The game keeps the one who sends the shells in the sky above the mark, and counts them down. count2 is 1 until the first.
static void findShells(void)
{
	int i;

	for (i = MAX_CLIENTS, shelledCount = 0; i < level.num_entities && shelledCount < BARRAGES; i++)
	{
		const gentity_t *ent = &g_entities[i];
		vec3_t          down;
		trace_t         tr;

		if (!ent->inuse || ent->s.weapon != WP_ARTY || ent->s.eType == ET_MISSILE || ent->s.pos.trType != TR_STATIONARY || ent->count2 || ent->count <= 0)
		{
			continue;
		}
		VectorCopy(ent->s.pos.trBase, down);
		down[2] -= 16384;
		trap_Trace(&tr, ent->s.pos.trBase, NULL, NULL, down, ent->s.number, MASK_MISSILESHOT);
		VectorCopy(tr.endpos, shelled[shelledCount]);
		shelledCount++;
	}
}

qboolean Shun_Shelled(const vec3_t at, vec3_t middle)
{
	int i;

	for (i = 0; i < shelledCount; i++)
	{
		if (Square(at[0] - shelled[i][0]) + Square(at[1] - shelled[i][1]) < Square(SHELLED) && fabs(at[2] - shelled[i][2]) < 300 && Throw_OpenAbove(at))
		{
			if (middle)
			{
				VectorCopy(shelled[i], middle);
			}
			return qtrue;
		}
	}
	return qfalse;
}

void Shun_Update(int now)
{
	int i, side;

	if (now < nextTime && nextTime - now <= EVERY)
	{
		return;
	}
	nextTime      = now + EVERY;
	knownCount[0] = knownCount[1] = 0;
	if (now >= nextLook || nextLook - now > LOOKS)
	{
		nextLook = now + LOOKS;
		findDeadly(0, now);
		findDeadly(1, now);
	}
	findShells();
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
	const int       side = ent->client->sess.sessionTeam == TEAM_ALLIES ? 1 : 0;
	const navShun_t *trodden;
	const navShun_t *planned;
	int             i, ways;

	*count = knownCount[side];
	if (now < w->shunUntil)
	{
		known[side][(*count)++] = w->shun;
	}
	for (i = 0; i < MINES; i++)
	{
		if (mined[side][i].time && now - mined[side][i].time < MINES_LAST)
		{
			navShun_t *shun = &known[side][(*count)++];

			VectorCopy(mined[side][i].at, shun->at);
			shun->radius = MINEFIELD;
			shun->dear   = MINE_PRICE;
		}
	}
	if (bots[ent - g_entities].attacks)
	{
		Com_Memcpy(&known[side][*count], deadly[side], sizeof(navShun_t) * deadlyCount[side]);
		*count += deadlyCount[side];
	}
	trodden = Team_Trodden(&bots[ent - g_entities], ent, &ways);
	for (i = 0; i < ways && i < TRODDEN; i++)
	{
		known[side][(*count)++] = trodden[i];
	}
	planned = Plan_Ways(ent->client->sess.sessionTeam, (int)(ent - g_entities) / 2 % 2, &ways); // the groups of team.c
	for (i = 0; i < ways; i++)
	{
		known[side][(*count)++] = planned[i];
	}
	for (i = 0; i < shelledCount; i++)
	{
		navShun_t *shun = &known[side][(*count)++];

		VectorCopy(shelled[i], shun->at);
		shun->radius = SHELLED;
		shun->dear   = DEAR;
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
