/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file satchel.c
 * @brief The covert's satchel charge: put down at what it can bring down, set off from a safe distance. Left behind, it also
 * waits for whoever comes to look.
 */
#include "bots.h"

#define SAFE     360.f // from here on it does no harm to the one who set it
#define TOO_FAR  1900.f // the game's wire reaches 2000
#define ENOUGH   190.f // an enemy this near to it is worth it
#define PATIENCE 1500  // ms after it was put down, when it lies at something to bring down

gentity_t *Satchel_Of(const gentity_t *ent)
{
	int i;

	for (i = MAX_CLIENTS; i < level.num_entities; i++)
	{
		gentity_t *thing = &g_entities[i];

		if (thing->inuse && thing->s.eType == ET_MISSILE && thing->methodOfDeath == MOD_SATCHEL && thing->parent == ent)
		{
			return thing;
		}
	}
	return NULL;
}

qboolean Satchel_Fits(const gentity_t *ent, const objective_t *aim)
{
	return ent->client->sess.playerType == PC_COVERTOPS && aim->kind == DO_BLOW && aim->target >= MAX_CLIENTS && g_entities[aim->target].s.eType == ET_CONSTRUCTIBLE
	       && g_entities[aim->target].constructibleStats.weaponclass <= WEAPON_CLASS_FOR_MOD_SATCHEL && Act_Charged(ent, WP_SATCHEL) && Fight_Held(ent, WP_SATCHEL) > 0 && !Satchel_Of(ent) ? qtrue : qfalse;
}

/// Worth setting off now: an enemy beside it, or the thing it was put down for.
static qboolean isTime(const bot_t *bot, const gentity_t *ent, const gentity_t *satchel, int now)
{
	int i;

	for (i = 0; i < level.maxclients; i++)
	{
		if (bot->sight[i].seenTime && now - bot->sight[i].seenTime < 600 && Distance(bot->sight[i].at, satchel->r.currentOrigin) < ENOUGH)
		{
			return qtrue;
		}
	}
	for (i = 0; i < level.numConnectedClients; i++)
	{
		const gentity_t *mate = &g_entities[level.sortedClients[i]];

		if (mate != ent && mate->health > 0 && mate->client->sess.sessionTeam == ent->client->sess.sessionTeam && Distance(mate->client->ps.origin, satchel->r.currentOrigin) < SAFE)
		{
			return qfalse; // one of its own is too near
		}
	}
	return now - satchel->s.pos.trTime > PATIENCE ? qtrue : qfalse;
}

qboolean Satchel_Think(const bot_t *bot, const gentity_t *ent, usercmd_t *cmd, int now)
{
	const playerState_t *ps = &ent->client->ps;
	const gentity_t     *satchel;
	float               away;

	if (ent->client->sess.playerType != PC_COVERTOPS || Fight_Held(ent, WP_SATCHEL_DET) <= 0 || !(satchel = Satchel_Of(ent)))
	{
		return qfalse;
	}
	away = Distance(satchel->r.currentOrigin, ps->origin);
	if (away < SAFE || away > TOO_FAR || bot->walk.leap.going || !isTime(bot, ent, satchel, now))
	{
		return qfalse;
	}
	cmd->weapon    = WP_SATCHEL_DET;
	cmd->wbuttons &= ~WBUTTON_RELOAD;
	cmd->buttons  &= ~BUTTON_ATTACK;
	if (ps->weapon == WP_SATCHEL_DET && ps->weaponstate == WEAPON_READY && !(ent->client->buttons & BUTTON_ATTACK))
	{
		cmd->buttons |= BUTTON_ATTACK;
	}
	return qtrue;
}
