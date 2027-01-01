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
#define KNOWN   4000   // ms: where they were then is where they still are
#define TOGETHER 500.f // others this near to the mark get their share
#define SPARES  700.f  // the shells fall this wide
#define TOO_NEAR 650.f // an enemy this near leaves no time for it
#define LONGEST 2600   // ms with the glasses up
#define STEADY  1.3f   // degrees off the mark at most

// In the game's g_active.c and g_weapon.c, without a header.
qboolean ReadyToCallArtillery(gentity_t *ent);
qboolean G_AvailableArtillery(gentity_t *ent);

/// The game sends the shells to what is in the middle of the glasses: that has to be the ground there, under the open sky.
static qboolean inView(const gentity_t *ent, const vec3_t at)
{
	vec3_t  eyes;
	trace_t tr;

	See_Eyes(ent, eyes);
	trap_Trace(&tr, eyes, NULL, NULL, at, ent->s.number, MASK_SHOT);
	return Distance(tr.endpos, at) < 120 && Throw_OpenAbove(at) ? qtrue : qfalse;
}

static qboolean findMark(const bot_t *bot, const gentity_t *ent, vec3_t out, int now)
{
	float most = 0;
	int   i, k;

	for (i = 0; i < level.maxclients; i++)
	{
		const sight_t *sight = &bot->sight[i];
		const float   away   = Distance(sight->at, ent->client->ps.origin);
		float         value  = (Team_IsMainPlace(sight->at, 600) ? 2 : 1) + (Mount_Mans(&g_entities[i]) ? 2 : 0); // that one goes nowhere
		vec3_t        at;

		if (!sight->seenTime || now - sight->seenTime > KNOWN || away < NEAREST || away > FURTHEST)
		{
			continue;
		}
		for (k = 0; k < level.maxclients; k++)
		{
			value += k != i && bot->sight[k].seenTime && now - bot->sight[k].seenTime < KNOWN && Distance(bot->sight[k].at, sight->at) < TOGETHER ? 1 : 0;
		}
		VectorCopy(sight->at, at);
		at[2] += 4 - FEET;
		if (value > most && inView(ent, at) && Throw_Spares(ent, at, SPARES))
		{
			most = value;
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
