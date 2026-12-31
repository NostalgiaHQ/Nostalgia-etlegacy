/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file aims.c
 * @brief What the map asks of each team. No list was written for any map: the maps' own triggers say what is built, blown
 * up, stolen and taken, by whom, and whether it still can be.
 */
#include "bots.h"

#define MOST_AIMS    96
#define EVERY        500   // ms
#define SPOTS_OLD    8000  // looks for places to stand again after this long: walls fall, crates get built
#define MINOR        22.f  // a machine gun nest
#define POST         38.f  // a command post
#define MAJOR        100.f // one of the map's main objectives

// The flags of a trigger_objective_info, from the game's g_trigger.c.
#define TOI_AXIS     1
#define TOI_ALLIES   2
#define TOI_VEHICLE  8
#define TOI_MAIN     16
#define TOI_POST     64
#define TOI_OFF      128
// And of a flag, from g_team.c.
#define FLAG_AXIS_ONLY   4
#define FLAG_ALLIES_ONLY 8

objective_t        aims[MOST_AIMS];
int                aimCount;
static objective_t before[MOST_AIMS];
static int         nextTime;

/// What moves with players beside it, and whether it does.
static struct
{
	int ent, riddenMs, idleUntil, idle;
	qboolean moved;
	vec3_t at;
} rides[8];
static int rideCount;

#define STANDS_STILL 9000  // ms with somebody beside it, and it has not moved: it can't
#define LEFT_ALONE   40000 // then nobody waits beside it for this long, and twice as long each time after
#define LEFT_LONGEST 320000
#define IN_ITS_WAY   1000.f // a barrier this near to a vehicle is what holds it up

/// Whether it is of use to stand beside a vehicle. Some can't move before something else is done, or stand before a barrier.
static qboolean rideWorks(const gentity_t *trigger, const gentity_t *vehicle, team_t team, int now)
{
	const float *at = vehicle ? vehicle->r.currentOrigin : trigger->r.currentOrigin;
	int         i, k, near = 0;

	for (i = 0; i < rideCount && rides[i].ent != trigger->s.number; i++)
	{
	}
	if (i == rideCount)
	{
		if (rideCount == ARRAY_LEN(rides))
		{
			return qtrue;
		}
		Com_Memset(&rides[i], 0, sizeof(rides[i]));
		rides[i].ent = trigger->s.number;
		rideCount++;
		VectorCopy(at, rides[i].at);
	}
	if (Distance(at, rides[i].at) > 12)
	{
		VectorCopy(at, rides[i].at);
		rides[i].riddenMs  = 0;
		rides[i].idleUntil = 0;
		rides[i].idle      = 0;
		rides[i].moved     = qtrue;
		return qtrue;
	}
	if (now < rides[i].idleUntil)
	{
		return qfalse;
	}
	for (k = 0; k < level.numConnectedClients; k++)
	{
		const gentity_t *ent = &g_entities[level.sortedClients[k]];

		if (ent->health > 0 && ent->client->sess.sessionTeam == team && Act_Within(ent, trigger->r.absmin, trigger->r.absmax))
		{
			near++;
		}
	}
	rides[i].riddenMs += near ? EVERY : 0;
	if (rides[i].riddenMs > STANDS_STILL)
	{
		rides[i].riddenMs  = 0;
		rides[i].idle      = MIN(LEFT_LONGEST, rides[i].idle ? rides[i].idle * 2 : LEFT_ALONE);
		rides[i].idleUntil = now + rides[i].idle;
		rides[i].moved     = rides[i].idle > LEFT_ALONE * 2 ? qfalse : rides[i].moved; // at the end of its way, it seems
		return qfalse;
	}
	return qtrue;
}

/// A vehicle stands before this place, or comes to it.
static qboolean holdsUpVehicle(const gentity_t *place)
{
	vec3_t middle;
	int    i;

	VectorAdd(place->r.absmin, place->r.absmax, middle);
	VectorScale(middle, 0.5f, middle);
	for (i = MAX_CLIENTS; i < level.num_entities; i++)
	{
		const gentity_t *ent = &g_entities[i];

		if (ent->inuse && ent->s.eType == ET_OID_TRIGGER && ent->r.linked && (ent->spawnflags & TOI_VEHICLE) && ent != place && ent->target_ent
		    && ent->target_ent->s.eType != ET_CONSTRUCTIBLE && Distance(ent->target_ent->r.currentOrigin, middle) < IN_ITS_WAY)
		{
			return qtrue;
		}
	}
	return qfalse;
}

void Aims_Reset(void)
{
	aimCount = rideCount = nextTime = 0;
	Com_Memset(aims, 0, sizeof(aims));
}

static team_t other(team_t team)
{
	return team == TEAM_AXIS ? TEAM_ALLIES : TEAM_AXIS;
}

static void add(doing_t kind, team_t team, const gentity_t *ent, int target, float value, const vec3_t mins, const vec3_t maxs, int beforeCount)
{
	objective_t *aim;
	int         i;

	if (aimCount >= MOST_AIMS)
	{
		return;
	}
	aim = &aims[aimCount++];
	Com_Memset(aim, 0, sizeof(*aim));
	for (i = 0; i < beforeCount; i++)
	{
		if (before[i].kind == kind && before[i].ent == ent->s.number && before[i].team == team)
		{
			*aim = before[i]; // keeps the places it knows
			break;
		}
	}
	if (Distance(aim->mins, mins) > 8)
	{
		aim->spotTime = 0; // a vehicle that has moved on
	}
	aim->kind   = kind;
	aim->team   = team;
	aim->ent    = ent->s.number;
	aim->target = target;
	aim->value  = value;
	VectorCopy(mins, aim->mins);
	VectorCopy(maxs, aim->maxs);
}

/// Finds places to stand in the aim's box.
static void findSpots(objective_t *aim, int now)
{
	int i, k;

	if (aim->spotTime && now - aim->spotTime < SPOTS_OLD)
	{
		return;
	}
	aim->spotTime  = now;
	aim->spotCount = 0;
	for (i = 0; i < 40 && aim->spotCount < ARRAY_LEN(aim->spots); i++)
	{
		vec3_t at, place;

		for (k = 0; k < 2; k++)
		{
			at[k] = aim->mins[k] + (aim->maxs[k] - aim->mins[k]) * (i ? 0.1f + 0.8f * random() : 0.5f);
		}
		at[2] = aim->mins[2] + (aim->maxs[2] - aim->mins[2]) * (i & 1 ? 0.5f : 0);
		if (!Nav_Place(botNav, at, 28, place) || place[0] + 14 < aim->mins[0] || place[0] - 14 > aim->maxs[0] || place[1] + 14 < aim->mins[1] || place[1] - 14 > aim->maxs[1]
		    || place[2] > aim->maxs[2] - 4 || place[2] + 60 < aim->mins[2])
		{
			continue;
		}
		for (k = 0; k < aim->spotCount && Distance(aim->spots[k], place) > 36; k++)
		{
		}
		if (k == aim->spotCount)
		{
			VectorCopy(place, aim->spots[aim->spotCount]);
			aim->spotCount++;
		}
	}
}

/// Something of note was done: a vehicle that could not move before may do so now.
static void tryRidesAgain(int now)
{
	int i;

	for (i = 0; i < rideCount; i++)
	{
		rides[i].idle      = 0;
		rides[i].idleUntil = MIN(rides[i].idleUntil, now);
		rides[i].riddenMs  = 0;
	}
}

qboolean Aims_OnTheMove(const objective_t *aim)
{
	int i;

	for (i = 0; i < rideCount && (aim->kind == DO_RIDE || (aim->kind == DO_BUILD && (g_entities[aim->ent].spawnflags & TOI_VEHICLE))); i++)
	{
		if (rides[i].moved && Distance(rides[i].at, aim->mins) < 500)
		{
			return qtrue;
		}
	}
	return qfalse;
}

/// What has to be repaired can't be ridden.
static void dropBrokenRides(void)
{
	int i, k;

	for (i = 0; i < aimCount; i++)
	{
		for (k = 0; k < aimCount && aims[i].kind == DO_RIDE; k++)
		{
			if (aims[k].kind == DO_BUILD && aims[k].team == aims[i].team && (g_entities[aims[k].ent].spawnflags & TOI_VEHICLE) && Distance(aims[k].mins, aims[i].mins) < 500)
			{
				aims[i] = aims[--aimCount];
				i--;
				break;
			}
		}
	}
}

static void fromTrigger(gentity_t *ent, int beforeCount, int now)
{
	gentity_t *target = ent->target_ent;
	int       team;

	if (!ent->r.linked || (ent->spawnflags & TOI_OFF))
	{
		return;
	}
	if ((ent->spawnflags & TOI_VEHICLE) && (ent->spawnflags & (TOI_AXIS | TOI_ALLIES)))
	{
		vec3_t mins, maxs;

		team = ent->spawnflags & TOI_ALLIES ? TEAM_ALLIES : TEAM_AXIS;
		VectorCopy(ent->r.absmin, mins);
		VectorCopy(ent->r.absmax, maxs);
		if (rideWorks(ent, target, team, now))
		{
			add(DO_RIDE, team, ent, target ? target->s.number : -1, MAJOR * 0.7f, mins, maxs, beforeCount);
		}
	}
	if (!target)
	{
		return;
	}
	if (target->s.eType == ET_CONSTRUCTIBLE)
	{
		for (team = TEAM_AXIS; team <= TEAM_ALLIES; team++)
		{
			gentity_t *thing = G_ConstructionForTeam(ent, team), *theirs = G_ConstructionForTeam(ent, other(team));
			float     value  = ent->spawnflags & TOI_POST ? POST : ent->spawnflags & (TOI_MAIN | TOI_VEHICLE) ? MAJOR : MINOR;

			const gentity_t *any = thing ? thing : theirs;

			if (value == MINOR && any && !(any->spawnflags & CONSTRUCTIBLE_INVULNERABLE) && Q_stricmpn(ent->track ? ent->track : "", "the", 3))
			{
				value = holdsUpVehicle(ent) ? MAJOR * 1.2f : POST; // barriers, which have no article in their names
			}
			if (thing && thing->s.teamNum == team && !G_ConstructionIsFullyBuilt(thing) && !(theirs && theirs != thing && G_ConstructionIsPartlyBuilt(theirs)))
			{
				add(DO_BUILD, team, ent, thing->s.number, value, ent->r.absmin, ent->r.absmax, beforeCount);
			}
			else if (theirs && theirs->s.teamNum == other(team) && G_ConstructionIsPartlyBuilt(theirs) && theirs->constructibleStats.weaponclass >= 1 && !(theirs->spawnflags & CONSTRUCTIBLE_INVULNERABLE)
			         && !(ent->spawnflags & TOI_VEHICLE))
			{
				add(DO_BLOW, team, ent, theirs->s.number, value * 0.9f, ent->r.absmin, ent->r.absmax, beforeCount);
			}
		}
	}
	else if (!Q_stricmp(target->classname, "func_explosive") && target->r.linked && target->health > 0)
	{
		if (ent->spawnflags & TOI_AXIS)
		{
			add(DO_BLOW, TEAM_ALLIES, ent, target->s.number, ent->spawnflags & TOI_MAIN ? MAJOR : POST, ent->r.absmin, ent->r.absmax, beforeCount);
		}
		if (ent->spawnflags & TOI_ALLIES)
		{
			add(DO_BLOW, TEAM_AXIS, ent, target->s.number, ent->spawnflags & TOI_MAIN ? MAJOR : POST, ent->r.absmin, ent->r.absmax, beforeCount);
		}
	}
}

/// What can be carried away. The red one belongs to the Axis.
static void fromPrize(gentity_t *ent, int beforeCount)
{
	const team_t owner = ent->item->giPowerUp == PW_REDFLAG ? TEAM_AXIS : TEAM_ALLIES;
	vec3_t       mins, maxs;

	if (!ent->r.linked || (ent->s.eFlags & EF_NODRAW))
	{
		return;
	}
	// The game gives it to whoever comes this near (BG_PlayerTouchesItem), so also from beside the stand it lies on.
	VectorSet(mins, ent->r.currentOrigin[0] - 30, ent->r.currentOrigin[1] - 30, ent->r.currentOrigin[2] - 80);
	VectorSet(maxs, ent->r.currentOrigin[0] + 30, ent->r.currentOrigin[1] + 30, ent->r.currentOrigin[2] + 40);
	add(DO_TAKE, other(owner), ent, -1, MAJOR, mins, maxs, beforeCount);
	if (ent->flags & FL_DROPPED_ITEM)
	{
		add(DO_RETURN, owner, ent, -1, MAJOR * 1.3f, mins, maxs, beforeCount);
	}
}

void Aims_Update(int now)
{
	int i, beforeCount = aimCount;

	if (!botNav || now < nextTime)
	{
		return;
	}
	nextTime = now + EVERY;
	Com_Memcpy(before, aims, sizeof(aims[0]) * aimCount);
	aimCount = 0;
	for (i = MAX_CLIENTS; i < level.num_entities; i++)
	{
		gentity_t *ent = &g_entities[i];

		if (!ent->inuse || !ent->classname)
		{
			continue;
		}
		if (ent->s.eType == ET_OID_TRIGGER)
		{
			fromTrigger(ent, beforeCount, now);
		}
		else if (ent->s.eType == ET_ITEM && ent->item && ent->item->giType == IT_TEAM)
		{
			fromPrize(ent, beforeCount);
		}
		else if (!Q_stricmp(ent->classname, "team_WOLF_checkpoint"))
		{
			int team;

			for (team = TEAM_AXIS; team <= TEAM_ALLIES; team++)
			{
				if (ent->count != team && !(ent->spawnflags & (team == TEAM_AXIS ? FLAG_ALLIES_ONLY : FLAG_AXIS_ONLY)))
				{
					add(DO_FLAG, team, ent, -1, MAJOR * 0.8f, ent->r.absmin, ent->r.absmax, beforeCount);
				}
			}
		}
		else if (!Q_stricmpn(ent->classname, "trigger_flagonly", 16) && ent->r.linked)
		{
			// 1: the red one is brought here, 2: the blue one.
			add(DO_BRING, ent->spawnflags & 1 ? TEAM_ALLIES : TEAM_AXIS, ent, -1, MAJOR * 3, ent->r.absmin, ent->r.absmax, beforeCount);
		}
		else if (ent->s.eType == ET_MISSILE && ent->methodOfDeath == MOD_DYNAMITE && ent->s.effect1Time)
		{
			vec3_t mins, maxs;
			int    k;

			for (k = 0; k < 3; k++)
			{
				mins[k] = ent->r.currentOrigin[k] - (k < 2 ? 26 : 24);
				maxs[k] = ent->r.currentOrigin[k] + (k < 2 ? 26 : 40);
			}
			add(DO_DEFUSE, other(ent->s.teamNum), ent, -1, MAJOR * 1.4f, mins, maxs, beforeCount);
		}
	}
	dropBrokenRides();
	for (i = 0; i < beforeCount; i++)
	{
		int k;

		for (k = 0; k < aimCount && (aims[k].ent != before[i].ent || aims[k].kind != before[i].kind || aims[k].team != before[i].team); k++)
		{
		}
		if (k == aimCount && before[i].value >= MAJOR && before[i].kind != DO_DEFUSE)
		{
			tryRidesAgain(now); // done, or no longer asked for
			break;
		}
	}
	for (i = 0; i < aimCount; i++)
	{
		const qboolean isNew = aims[i].spotTime ? qfalse : qtrue;

		findSpots(&aims[i], now);
		if (isNew && aims[i].kind != DO_DEFUSE && trap_Cvar_VariableIntegerValue("bots_report"))
		{
			const gentity_t *ent = &g_entities[aims[i].ent];

			G_Printf("bots: aim %s of the %s, %s, worth %.0f, %d places, at %.0f %.0f %.0f\n", Task_Name(aims[i].kind), aims[i].team == TEAM_AXIS ? "Axis" : "Allies",
			         ent->track ? ent->track : ent->scriptName ? ent->scriptName : ent->classname, aims[i].value, aims[i].spotCount, (aims[i].mins[0] + aims[i].maxs[0]) / 2, (aims[i].mins[1] + aims[i].maxs[1]) / 2, aims[i].mins[2]);
		}
	}
}
