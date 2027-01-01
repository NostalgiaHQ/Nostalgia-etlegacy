/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file mine.c
 * @brief Mines: on the way the enemy really takes, a little before they get to what they want.
 */
#include "bots.h"

#define FROM_AIM   160.f // no nearer to what the enemy wants, or its defenders stand on it
#define TO_AIM     800.f
#define APART      170.f // from the next mine
#define STARTS     64
#define OWN_WAY    150.f // no mine nearer than this to where its own side walks

/// A mine of this side near a place. @p armed -1 for either.
static gentity_t *mineNear(const vec3_t at, float radius, team_t team, int armed)
{
	int i;

	for (i = MAX_CLIENTS; i < level.num_entities; i++)
	{
		gentity_t *ent = &g_entities[i];

		if (ent->inuse && ent->s.eType == ET_MISSILE && ent->methodOfDeath == MOD_LANDMINE && ent->s.teamNum == team && Distance(ent->r.currentOrigin, at) < radius
		    && (armed < 0 || armed == (G_LandmineUnarmed(ent) ? 0 : 1)))
		{
			return ent;
		}
	}
	return NULL;
}

/// Earth, sand, grass and the like: the map says which floors take a mine.
static qboolean soft(const vec3_t feet)
{
	trace_t tr;
	vec3_t  from, to;

	VectorCopy(feet, from);
	VectorCopy(feet, to);
	from[2] += 20;
	to[2]   -= 20;
	trap_Trace(&tr, from, NULL, NULL, to, ENTITYNUM_NONE, MASK_SHOT);
	return tr.fraction < 1 && tr.entityNum == ENTITYNUM_WORLD && (tr.surfaceFlags & SURF_LANDMINE) ? qtrue : qfalse;
}

qboolean Mine_Wanted(const bot_t *bot, const gentity_t *ent)
{
	// Who has to attack keeps the charge for dynamite, and its own way free.
	return ent->client->sess.playerType == PC_ENGINEER && !Team_MustAttack(ent->client->sess.sessionTeam) && Skill_Get(bot->level)->care > 0.3f && Act_Charged(ent, WP_LANDMINE)
	       && G_CountTeamLandmines(ent->client->sess.sessionTeam) < team_maxLandmines.integer - 1 ? qtrue : qfalse;
}

/// Its own side walks here: the way from where it starts to the same aim.
static qboolean onOwnWay(const navCorner_t *own, int count, const vec3_t at)
{
	int i;

	for (i = 1; i < count; i++)
	{
		vec3_t way, to, near;
		float  length, along;

		VectorSubtract(own[i].at, own[i - 1].at, way);
		VectorSubtract(at, own[i - 1].at, to);
		length = VectorNormalize(way);
		along  = Com_Clamp(0, length, DotProduct(to, way));
		VectorMA(own[i - 1].at, along, way, near);
		if (Distance(near, at) < OWN_WAY)
		{
			return qtrue;
		}
	}
	return qfalse;
}

qboolean Mine_Choose(const gentity_t *ent, vec3_t out)
{
	static navCorner_t way[256], own[256];
	const navWalker_t  us    = { Walk_Allowed(ent), 0, 0 };
	const team_t       team  = ent->client->sess.sessionTeam;
	const navWalker_t  enemy = { NAV_WALK | NAV_CROUCH | (team == TEAM_AXIS ? NAV_ALLIES : NAV_AXIS), rand(), 0.5f };
	const objective_t  *aim  = NULL;
	vec3_t             start, feet;
	float              length, left = 0, wanted;
	int                i, whole, count = 0, ownCount = 0;

	for (i = 0; i < aimCount; i++)
	{
		if (aims[i].team != team && aims[i].spotCount && aims[i].value > 30 && aims[i].kind != DO_DEFUSE && aims[i].kind != DO_RIDE)
		{
			count += (int)aims[i].value; // the more it matters, the likelier
			aim    = rand() % count < (int)aims[i].value ? &aims[i] : aim;
		}
	}
	if (!aim || !Team_Start(team == TEAM_AXIS ? TEAM_ALLIES : TEAM_AXIS, start))
	{
		return qfalse;
	}
	start[2] -= FEET;
	if (!Nav_Place(botNav, start, 60, feet))
	{
		return qfalse;
	}
	count = Nav_Path(botNav, feet, aim->spots[0], &enemy, way, ARRAY_LEN(way), &whole, &length);
	if (!whole)
	{
		return qfalse;
	}
	if (Team_Start(team, start))
	{
		start[2] -= FEET;
		if (Nav_Place(botNav, start, 60, feet))
		{
			ownCount = Nav_Path(botNav, feet, aim->spots[0], &us, own, ARRAY_LEN(own), &whole, NULL);
		}
	}
	// Back from the end of their way.
	wanted = FROM_AIM + (MIN(TO_AIM, length * 0.5f) - FROM_AIM) * random();
	for (i = count - 1; i > 0; i--)
	{
		const float part = Distance(way[i].at, way[i - 1].at);
		float       along;

		for (along = MAX(0, wanted - left); along < part; along += 40)
		{
			vec3_t at;

			VectorSubtract(way[i - 1].at, way[i].at, at);
			VectorMA(way[i].at, along / part, at, at);
			if (Nav_Place(botNav, at, 40, out) && soft(out) && !mineNear(out, APART, team, -1) && !onOwnWay(own, ownCount, out))
			{
				return qtrue;
			}
			if (left + along > TO_AIM)
			{
				return qfalse;
			}
		}
		left += part;
	}
	return qfalse;
}

qboolean Mine_Holds(const bot_t *bot, const gentity_t *ent)
{
	const team_t team = ent->client->sess.sessionTeam;

	return mineNear(bot->task.at, 110, team, 0) || (Act_Charged(ent, WP_LANDMINE) && !mineNear(bot->task.at, 110, team, 1)) ? qtrue : qfalse;
}

gentity_t *Mine_ToArm(const bot_t *bot, const gentity_t *ent)
{
	return mineNear(bot->task.at, 110, ent->client->sess.sessionTeam, 0);
}
