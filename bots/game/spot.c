/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file spot.c
 * @brief The field ops' binoculars: shells on those who are too far away for the marker of an air strike.
 */
#include "bots.h"

#define NEAREST 800.f  // nearer than this it is for the other weapons
#define FURTHEST 6000.f
#define KNOWN   6000   // ms: where they were then is where they still are
#define MANNED  30000  // ms: and whoever is behind a machine gun of the map stays there
#define TOGETHER 500.f // others this near to the mark get their share
#define SPARES  700.f  // the shells fall this wide
#define TOO_NEAR 650.f // an enemy this near leaves no time for it
#define BLIND   0.3f   // how often it is content with a place where nobody is seen
#define LONGEST 2600   // ms with the glasses up
#define STEADY  1.3f   // degrees off the mark at most

// In the game's g_active.c and g_weapon.c, without a header.
qboolean ReadyToCallArtillery(gentity_t *ent);
qboolean G_AvailableArtillery(gentity_t *ent);

/// The game sends the shells to what is in the middle of the glasses: that has to be the ground there, under the open sky.
static qboolean inView(const gentity_t *ent, const vec3_t at, float off)
{
	vec3_t  eyes;
	trace_t tr;

	See_Eyes(ent, eyes);
	trap_Trace(&tr, eyes, NULL, NULL, at, ent->s.number, MASK_SHOT);
	return Distance(tr.endpos, at) < off && Throw_OpenAbove(at) ? qtrue : qfalse;
}

/// The newest word of somebody, its own or a comrade's: they tell a field ops where shells are wanted.
static const sight_t *lastSight(const bot_t *bot, const gentity_t *ent, int num)
{
	const sight_t *newest = &bot->sight[num];
	int           i;

	for (i = 0; i < level.maxclients; i++)
	{
		if (bots[i].ours && bots[i].alive && g_entities[i].client->sess.sessionTeam == ent->client->sess.sessionTeam && bots[i].sight[num].seenTime > newest->seenTime)
		{
			newest = &bots[i].sight[num];
		}
	}
	return newest;
}

static qboolean findMark(const bot_t *bot, const gentity_t *ent, vec3_t out, int now)
{
	float most = 0;
	int   i, k;

	for (i = 0; i < level.maxclients; i++)
	{
		const sight_t *sight = lastSight(bot, ent, i);
		const float   away   = Distance(sight->at, ent->client->ps.origin);
		const qboolean mans  = g_entities[i].client && Mount_StaysPut(&g_entities[i]) ? qtrue : qfalse;
		float         value  = (Team_IsMainPlace(sight->at, 600) ? 2 : 1) + (mans ? 4 : 0);
		vec3_t        at;

		if (!sight->seenTime || now - sight->seenTime > (mans ? MANNED : KNOWN) || away < NEAREST || away > FURTHEST)
		{
			continue;
		}
		for (k = 0; k < level.maxclients; k++)
		{
			const sight_t *near = lastSight(bot, ent, k);

			value += k != i && near->seenTime && now - near->seenTime < KNOWN && Distance(near->at, sight->at) < TOGETHER ? 1 : 0;
		}
		VectorCopy(sight->at, at);
		at[2] += mans ? 0 : 4 - FEET; // the parapet hides that one's feet
		if (value > most && inView(ent, at, mans ? 220 : 120) && Throw_Spares(ent, at, SPARES))
		{
			most = value;
			VectorCopy(at, out);
		}
	}
	// What the plan of the map names, though nobody is seen there. Not at once: somebody may turn up who is worth more.
	for (i = 0; most <= 0 && random() < BLIND && i < Plan_Spots(ent->client->sess.sessionTeam, SPOT_SHELL); i++)
	{
		vec3_t at;
		float  away;

		Plan_Spot(ent->client->sess.sessionTeam, SPOT_SHELL, now / 10000 + i, at);
		away = Distance(at, ent->client->ps.origin);
		if (away > NEAREST && away < FURTHEST && inView(ent, at, 120) && Throw_Spares(ent, at, SPARES))
		{
			most = 1;
			VectorCopy(at, out);
		}
	}
	return most > 0 ? qtrue : qfalse;
}

static qboolean pressed(const bot_t *bot, const gentity_t *ent)
{
	const int near = bot->enemy;

	return near >= 0 && bot->sight[near].sees && Distance(bot->sight[near].at, ent->client->ps.origin) < TOO_NEAR ? qtrue : qfalse;
}

qboolean Spot_Think(bot_t *bot, gentity_t *ent, usercmd_t *cmd, int now)
{
	const skill_t *skill = Skill_Get(bot->level);
	spot_t        *spot  = &bot->spot;
	vec3_t        eyes;

	if (!spot->since)
	{
		if (ent->client->sess.playerType != PC_FIELDOPS || now < spot->nextTime || bot->walk.leap.going || ent->client->ps.groundEntityNum == ENTITYNUM_NONE || ent->waterlevel > 1)
		{
			return qfalse;
		}
		spot->nextTime = now + 500 + rand() % 400;
		if (random() > 0.15f + 0.85f * skill->care || pressed(bot, ent) || !ReadyToCallArtillery(ent) || !G_AvailableArtillery(ent) || !findMark(bot, ent, spot->at, now))
		{
			return qfalse;
		}
		spot->since = now;
	}
	if (now - spot->since > LONGEST || pressed(bot, ent) || !ReadyToCallArtillery(ent))
	{
		if (trap_Cvar_VariableIntegerValue("bots_report"))
		{
			G_Printf("bots: %d %s\n", (int)(ent - g_entities), ReadyToCallArtillery(ent) ? "gives up on the shells" : "called for shells");
		}
		spot->since    = 0;
		spot->nextTime = now + 2500;
		return qfalse;
	}
	See_Eyes(ent, eyes);
	Look_At(&bot->look, eyes, spot->at, 1);
	cmd->buttons  &= ~BUTTON_ATTACK;
	cmd->wbuttons &= ~WBUTTON_RELOAD;
	cmd->wbuttons |= WBUTTON_ZOOM;
	cmd->upmove    = 0;
	if (ent->client->ps.eFlags & EF_ZOOMING && now - spot->since > skill->reaction && Look_Off(&bot->look, eyes, spot->at) < STEADY && Throw_Spares(ent, spot->at, SPARES))
	{
		cmd->buttons |= BUTTON_ATTACK;
	}
	return qtrue;
}
