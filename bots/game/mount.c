/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file mount.c
 * @brief The machine guns that stand on the map: which is worth manning, and what whoever mans one does there.
 */
#include "bots.h"

#define GUN_FAR     6000.f // it can hold what is this near: its bullets lose nothing on the way
#define GUN_WALK    1500.f // nobody goes further for one
#define GUN_WORTH   5000.f // one that lies behind its own holds as much
#define GUN_POST    9000.f // who has just come to life goes this far to the post
#define GUN_CLOSE   180.f  // who comes this near has got past it
#define FRESH       5000   // ms: an enemy seen then is a reason to go there
#define IDLE        25000  // ms without anyone to fire at, then there is better to do
#define HOT         200    // of 255: lets it cool before it jams
#define COOLED      110
#define AGAIN       12000  // ms before it takes one again that it has just left
#define KNOWN       30000  // ms: who lies behind a gun is still there
#define LYING_ARC   24.f   // degrees to either side
#define POSTED      420.f  // what it is worth to keep one there
#define JUST_BORN   12000  // ms
#define ITS_NEST    450.f  // the materials for a nest lie this near to its gun, a storey below at times
#define PRESSES     6      // tries to take hold of it this often

qboolean Mount_Mans(const gentity_t *ent)
{
	return ent->client->ps.persistant[PERS_HWEAPON_USE] && ent->active ? qtrue : qfalse;
}

qboolean Mount_StaysPut(const gentity_t *ent)
{
	return Mount_Mans(ent) || GetWeaponTableData(ent->client->ps.weapon)->type & WEAPON_TYPE_SET ? qtrue : qfalse;
}

static void report(const gentity_t *ent, const char *what, int now)
{
	if (trap_Cvar_VariableIntegerValue("bots_report"))
	{
		G_Printf("%8d bots: %d gun: %s\n", now, (int)(ent - g_entities), what);
	}
}

/// It works, and nobody else has it.
static qboolean isFree(const gentity_t *gun, const gentity_t *ent)
{
	return gun->inuse && gun->r.linked && gun->s.eType == ET_MG42_BARREL && gun->health > 0 && !gun->s.frame && gun->takedamage && gun->entstate == STATE_DEFAULT
	       && (gun->r.ownerNum == ent->s.number || gun->r.ownerNum == gun->s.number || !gun->active) ? qtrue : qfalse;
}

static void muzzleOf(const gentity_t *gun, vec3_t out)
{
	VectorCopy(gun->s.pos.trBase, out);
	out[2] += gun->spawnflags & 1 ? 16 : 0;
}

void Mount_Muzzle(const gentity_t *ent, vec3_t out)
{
	const gentity_t *gun = &g_entities[ent->client->ps.viewlocked_entNum];
	int             i;

	if (gun->s.eType != ET_MG42_BARREL || gun->r.ownerNum != ent->s.number)
	{
		for (i = MAX_CLIENTS, gun = NULL; i < level.num_entities && !gun; i++)
		{
			gun = g_entities[i].inuse && g_entities[i].s.eType == ET_MG42_BARREL && g_entities[i].r.ownerNum == ent->s.number ? &g_entities[i] : NULL;
		}
	}
	if (!gun)
	{
		See_Eyes(ent, out);
		return;
	}
	muzzleOf(gun, out);
}

/// The gun turns this far: as far up as varc says, and half of that down.
static qboolean turnsTo(const gentity_t *gun, const vec3_t at)
{
	vec3_t muzzle, way, angles;
	float  up;

	muzzleOf(gun, muzzle);
	VectorSubtract(at, muzzle, way);
	vectoangles(way, angles);
	up = -AngleNormalize180(angles[PITCH] - gun->s.angles[PITCH]);
	return VectorLength(way) > GUN_CLOSE && fabs(AngleNormalize180(angles[YAW] - gun->s.angles[YAW])) < gun->harc && up < gun->varc && up > -gun->varc / 2 ? qtrue : qfalse;
}

/// It turns this far, and nothing solid is in between.
static qboolean covers(const gentity_t *gun, const vec3_t at)
{
	vec3_t  muzzle;
	trace_t tr;

	muzzleOf(gun, muzzle);
	if (Distance(at, muzzle) > GUN_FAR || !turnsTo(gun, at))
	{
		return qfalse;
	}
	trap_Trace(&tr, muzzle, NULL, NULL, at, gun->s.number, CONTENTS_SOLID);
	return tr.fraction > 0.97f || tr.entityNum == gun->mg42BaseEnt ? qtrue : qfalse;
}

/// The other side comes this way to something that matters: where to look, if the gun holds such a place.
static qboolean watches(const gentity_t *gun, team_t team, qboolean onlyMain, vec3_t out)
{
	const int enemy = team == TEAM_AXIS ? 1 : 0;
	int       i, k;

	for (i = 0; i < aimCount; i++)
	{
		vec3_t places[2];

		if (aims[i].value < 50 || aims[i].away[enemy] < 0 || (onlyMain && &aims[i] != Team_Main(team == TEAM_AXIS ? TEAM_ALLIES : TEAM_AXIS)))
		{
			continue;
		}
		VectorCopy(aims[i].from[enemy], places[0]);
		VectorAdd(aims[i].mins, aims[i].maxs, places[1]);
		VectorScale(places[1], 0.5f, places[1]);
		places[1][2] = aims[i].spotCount ? aims[i].spots[0][2] : aims[i].mins[2];
		for (k = 0; k < 2; k++)
		{
			places[k][2] += 50;
			if (covers(gun, places[k]))
			{
				VectorCopy(places[k], out);
				return qtrue;
			}
		}
	}
	return qfalse;
}

/// Somebody of this side saw that one not long ago.
static qboolean isKnown(team_t team, int num)
{
	int i;

	for (i = 0; i < level.maxclients; i++)
	{
		if (bots[i].ours && g_entities[i].client && g_entities[i].client->sess.sessionTeam == team && bots[i].sight[num].seenTime && level.time - bots[i].sight[num].seenTime < KNOWN)
		{
			return qtrue;
		}
	}
	return qfalse;
}

/// A machine gun somebody has set up lying down holds that place, and this side knows of it.
static qboolean liesBefore(team_t team, const vec3_t body, vec3_t muzzle)
{
	int i;

	for (i = 0; i < level.numConnectedClients; i++)
	{
		const int       num    = level.sortedClients[i];
		const gentity_t *other = &g_entities[num];
		vec3_t          from, way, angles;
		trace_t         tr;

		if (other->health <= 0 || other->client->sess.sessionTeam == team || (other->client->ps.weapon != WP_MOBILE_MG42_SET && other->client->ps.weapon != WP_MOBILE_BROWNING_SET) || !isKnown(team, num))
		{
			continue;
		}
		See_Eyes(other, from);
		VectorSubtract(body, from, way);
		vectoangles(way, angles);
		if (VectorLength(way) > GUN_WORTH || fabs(AngleNormalize180(angles[YAW] - other->client->ps.viewangles[YAW])) > LYING_ARC)
		{
			continue;
		}
		trap_Trace(&tr, from, NULL, NULL, body, num, CONTENTS_SOLID);
		if (tr.fraction == 1.f)
		{
			if (muzzle)
			{
				VectorCopy(from, muzzle);
			}
			return qtrue;
		}
	}
	return qfalse;
}

qboolean Mount_Commands(team_t team, const vec3_t at, vec3_t muzzle)
{
	const vec3_t body = { at[0], at[1], at[2] + 44 };
	int          i;

	for (i = MAX_CLIENTS; i < level.num_entities; i++)
	{
		const gentity_t *gun = &g_entities[i];

		if (!gun->inuse || gun->s.eType != ET_MG42_BARREL || !gun->active || gun->r.ownerNum >= MAX_CLIENTS || !g_entities[gun->r.ownerNum].client
		    || g_entities[gun->r.ownerNum].client->sess.sessionTeam == team || !covers(gun, body))
		{
			continue;
		}
		if (muzzle)
		{
			muzzleOf(gun, muzzle);
		}
		return qtrue;
	}
	return liesBefore(team, body, muzzle);
}

qboolean Mount_IsManned(team_t team, const vec3_t mins, const vec3_t maxs)
{
	vec3_t middle;
	int    i;

	VectorAdd(mins, maxs, middle);
	VectorScale(middle, 0.5f, middle);
	for (i = MAX_CLIENTS; i < level.num_entities; i++)
	{
		const gentity_t *gun = &g_entities[i];

		if (gun->inuse && gun->s.eType == ET_MG42_BARREL && gun->active && gun->r.ownerNum < MAX_CLIENTS && g_entities[gun->r.ownerNum].client
		    && g_entities[gun->r.ownerNum].client->sess.sessionTeam != team && Distance(gun->s.pos.trBase, middle) < ITS_NEST)
		{
			return qtrue;
		}
	}
	return qfalse;
}

/// Right behind it, where the game puts whoever takes it.
static qboolean standBehind(const gentity_t *gun, vec3_t out)
{
	vec3_t forward, at;

	AngleVectors(gun->s.angles, forward, NULL, NULL);
	VectorMA(gun->r.currentOrigin, -42, forward, at);
	at[2] -= 24;
	return Nav_Place(botNav, at, 30, out) && fabs(out[2] - at[2]) < 48 ? qtrue : qfalse;
}

/// Somebody else of this side is behind a gun of the map, or on the way to one. For who is at it already only the first counts:
/// two who leave it to each other would both go.
static qboolean hasGunner(const gentity_t *ent, qboolean onlyBehind)
{
	int i;

	for (i = 0; i < level.maxclients; i++)
	{
		if (bots[i].ours && bots[i].alive && &g_entities[i] != ent && bots[i].task.kind == DO_MAN && g_entities[i].client->sess.sessionTeam == ent->client->sess.sessionTeam
		    && (!onlyBehind || (Mount_Mans(&g_entities[i]) && !Mount_Mans(ent))))
		{
			return qtrue;
		}
	}
	return qfalse;
}

/// It stands nearer to where its side starts than to where the others do. Theirs look at the same ways, from the wrong end.
static qboolean isOurs(const gentity_t *gun, team_t team)
{
	vec3_t start, theirs;

	return Team_Start(team, start) && Team_Start(team == TEAM_AXIS ? TEAM_ALLIES : TEAM_AXIS, theirs)
	       && Distance(gun->r.currentOrigin, start) < Distance(gun->r.currentOrigin, theirs) ? qtrue : qfalse;
}

float Mount_Value(const bot_t *bot, const gentity_t *ent, int num, vec3_t stand, vec3_t watch, int now)
{
	const gentity_t *gun = &g_entities[num];
	const skill_t   *skill = Skill_Get(bot->level);
	const qboolean  mine = Mount_Mans(ent) && gun->r.ownerNum == ent->s.number ? qtrue : qfalse;
	const team_t    team  = ent->client->sess.sessionTeam;
	const float     away  = Distance(gun->r.currentOrigin, ent->client->ps.origin);
	float           value = 0;
	int             i, seen = 0;
	const qboolean  has   = bot->task.kind == DO_MAN && bot->task.ent == num ? qtrue : qfalse;
	const qboolean  named = Plan_Mans(team, gun);
	qboolean        commands, holds;

	if (gun->s.eType != ET_MG42_BARREL || !isFree(gun, ent) || now < bot->mountTime || (away > GUN_POST && !named))
	{
		return 0;
	}
	if (named)
	{
		vec3_t forward;

		AngleVectors(gun->s.angles, forward, NULL, NULL); // unless there is something better to look at
		VectorMA(gun->r.currentOrigin, 1500, forward, watch);
	}
	commands = !Team_MustAttack(team) && watches(gun, team, qtrue, watch) ? qtrue : qfalse;
	// Who only has to hold the map always has somebody behind a gun that looks at what the others need, whatever they are after
	// just now. That one goes there, and stays. It is somebody near, or who has just come to life: from the front the way back
	// leads through all the shooting, and most of them fell on it.
	holds = (has || away < GUN_WALK || now - ent->client->pers.lastSpawnTime < JUST_BORN) && !Team_MustAttack(team) && !bot->attacks && ent->client->sess.playerType != PC_ENGINEER && (commands || watches(gun, team, qfalse, watch)) && !hasGunner(ent, has) && isOurs(gun, team) ? qtrue : qfalse;
	if (named && !bot->attacks && ent->client->sess.playerType != PC_ENGINEER)
	{
		holds = qtrue; // wherever it stands: only one goes, as for every gun
	}
	if (away > GUN_WALK && !holds)
	{
		return 0;
	}
	for (i = 0; i < level.maxclients; i++)
	{
		const sight_t *sight = &bot->sight[i];

		if (sight->seenTime && now - sight->seenTime < (mine ? IDLE : FRESH) && covers(gun, sight->at))
		{
			if (!seen++)
			{
				VectorCopy(sight->at, watch);
			}
		}
	}
	if (seen)
	{
		value = 105 + 25 * MIN(3, seen - 1) + (commands ? 60 : 0);
	}
	else if (commands)
	{
		value = 170; // the best place to hold it from
	}
	else if (!bot->attacks && watches(gun, team, qfalse, watch))
	{
		value = 80;
	}
	value = holds ? MAX(value, has ? POSTED * 2 : POSTED) : value; // what comes up meanwhile is for the others
	if (value <= 0 || !standBehind(gun, stand))
	{
		return 0;
	}
	value *= ent->client->sess.playerType == PC_MEDIC || ent->client->sess.playerType == PC_ENGINEER ? 0.7f : 1;
	value *= bot->attacks ? 0.8f : 1; // it does not win the map for who has to get somewhere
	return value * (0.45f + 0.55f * skill->care);
}

qboolean Mount_Holds(const bot_t *bot, const gentity_t *ent)
{
	return isFree(&g_entities[bot->task.ent], ent);
}

void Mount_Take(bot_t *bot, const gentity_t *ent, usercmd_t *cmd, int now)
{
	const gentity_t *gun = &g_entities[bot->task.ent];
	vec3_t          at, eyes;

	See_Eyes(ent, eyes);
	VectorAdd(gun->r.absmin, gun->r.absmax, at);
	VectorScale(at, 0.5f, at);
	Look_At(&bot->look, eyes, at, 1);
	if (Distance(at, eyes) > 92 || Look_Off(&bot->look, eyes, at) > 8 || ent->client->buttons & BUTTON_ACTIVATE)
	{
		return;
	}
	cmd->buttons |= BUTTON_ACTIVATE;
	report(ent, "reaches for it", now);
	if (++bot->task.stage > PRESSES)
	{
		bot->mountTime = now + AGAIN; // it can't be had from here
		bot->task.kind = DO_NOTHING;
		bot->thinkTime = 0;
	}
}

qboolean Mount_Think(bot_t *bot, const gentity_t *ent, qboolean fighting, usercmd_t *cmd, int now)
{
	const char *leaves = bot->task.kind != DO_MAN ? "leaves for another task" : NULL;
	vec3_t   muzzle;

	if (!Mount_Mans(ent))
	{
		return qfalse;
	}
	bot->walk.going = qfalse;
	// Somebody it can't turn the gun to: one who got round it, or who shoots from the side.
	if (bot->enemy >= 0 && bot->sight[bot->enemy].sees && !turnsTo(&g_entities[ent->client->ps.viewlocked_entNum], bot->sight[bot->enemy].at) && Distance(bot->sight[bot->enemy].at, ent->client->ps.origin) < (now - bot->hurtTime < 1500 ? 1200 : 500))
	{
		leaves = "leaves, one is beside it";
	}
	if (ent->health < 30 && now - bot->hurtTime < 800 && (bot->enemy < 0 || !bot->sight[bot->enemy].sees)) // whoever it is, it can't fire back
	{
		leaves = "leaves, hurt";
	}
	if (leaves)
	{
		cmd->buttons &= ~BUTTON_ATTACK;
		if (!(ent->client->buttons & BUTTON_ACTIVATE))
		{
			report(ent, leaves, now);
			cmd->buttons  |= BUTTON_ACTIVATE;
			bot->mountTime = now + AGAIN;
			if (bot->task.kind == DO_MAN)
			{
				bot->task.kind = DO_NOTHING;
				bot->thinkTime = 0;
			}
		}
		return qtrue;
	}
	if (ent->client->ps.curWeapHeat > HOT || (bot->heavy.cools && ent->client->ps.curWeapHeat > COOLED))
	{
		bot->heavy.cools = qtrue;
		cmd->buttons    &= ~BUTTON_ATTACK;
	}
	else
	{
		bot->heavy.cools = qfalse;
	}
	if (!fighting)
	{
		Mount_Muzzle(ent, muzzle);
		Look_At(&bot->look, muzzle, bot->task.watch, 0.5f);
	}
	return qtrue;
}
