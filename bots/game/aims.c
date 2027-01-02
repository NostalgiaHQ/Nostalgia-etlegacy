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
#define BESIDE       72.f  // a charge can be defused from this far
#define SPOTS_OLD    8000  // looks for places to stand again after this long: walls fall, crates get built
#define MINOR        22.f  // a machine gun nest
#define POST         38.f  // a command post
#define CROSSING     45.f  // one more way over a river
#define LONG         600.f // what is built and reaches this far is there to be walked over: nests, barriers and posts are under 400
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
	int vainMs; // ridden since it last moved
	qboolean moved;
	int firstTime, lastTime; // when it first went anywhere, and when it last did
	vec3_t at;
} rides[8];
static int rideCount;

#define STANDS_STILL 9000  // ms with somebody beside it, and it has not moved: it can't
#define STOPPED      3000
#define GOES_WELL    15000
#define HALTS        18000 // the same for one that has moved before
#define LEFT_BRIEFLY 8000
#define LEFT_ALONE   40000 // then nobody waits beside it for this long, and twice as long each time after
#define LEFT_LONGEST 320000
#define IN_ITS_WAY   1000.f // a barrier this near to a vehicle is what holds it up
#define SWITCH_NEAR  2000.f // a switch this near to a vehicle that stands still may be what it waits for
#define SWITCH_AGAIN 20000  // ms
#define SWITCH_WANTED 60000 // ms it takes to get there, with some to spare

/// The switches of the map, and when each was last used.
static struct
{
	int ent, usedTime;
	int wantedUntil, team, ride; // by whom, and for which vehicle
} switches[16];
static int switchCount;

/// Whether it is of use to stand beside a vehicle. Some can't move before something else is done, or stand before a barrier.
static qboolean rideWorks(const gentity_t *trigger, team_t team, int now)
{
	// The place to stand goes along with the vehicle; the thing it names as its target may be a dummy that never moves.
	const float *at = trigger->r.absmin;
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
		rides[i].firstTime = rides[i].firstTime ? rides[i].firstTime : now;
		rides[i].lastTime  = now;
		rides[i].vainMs    = 0;
		return qtrue;
	}
	if (now < rides[i].idleUntil)
	{
		return qfalse;
	}
	for (k = 0; k < level.numConnectedClients; k++)
	{
		const gentity_t *ent = &g_entities[level.sortedClients[k]];

		if (ent->health > 0 && ent->client->sess.sessionTeam == team && trap_EntityContactCapsule(ent->r.absmin, ent->r.absmax, trigger))
		{
			near++;
		}
	}
	if (now / 20000 != (now - EVERY) / 20000 && trap_Cvar_VariableIntegerValue("bots_report"))
	{
		G_Printf("bots: %s stands at %.0f %.0f %.0f, %d beside it, ridden in vain for %d ms\n", trigger->track ? trigger->track : "a vehicle", at[0], at[1], at[2], near, rides[i].vainMs);
	}
	rides[i].riddenMs += near ? EVERY : 0;
	rides[i].vainMs   += near ? EVERY : 0;
	if (rides[i].riddenMs > (rides[i].moved ? HALTS : STANDS_STILL))
	{
		// One that has come some way may only have stopped to shoot a gate open. Only after long is it at the end of its way.
		rides[i].riddenMs  = 0;
		rides[i].idle      = MIN(LEFT_LONGEST, rides[i].idle ? rides[i].idle * 2 : rides[i].moved ? LEFT_BRIEFLY : LEFT_ALONE);
		rides[i].idleUntil = now + rides[i].idle;
		rides[i].moved     = rides[i].idle > LEFT_BRIEFLY * 8 ? qfalse : rides[i].moved;
		return qfalse;
	}
	return qtrue;
}

/// A vehicle stands before this place, or comes to it.
static qboolean holdsUpVehicle(const gentity_t *place)
{
	vec3_t middle, beside;
	int    i;

	VectorAdd(place->r.absmin, place->r.absmax, middle);
	VectorScale(middle, 0.5f, middle);
	for (i = MAX_CLIENTS; i < level.num_entities; i++)
	{
		const gentity_t *ent = &g_entities[i];

		VectorAdd(ent->r.absmin, ent->r.absmax, beside);
		VectorScale(beside, 0.5f, beside);

		if (ent->inuse && ent->s.eType == ET_OID_TRIGGER && ent->r.linked && (ent->spawnflags & TOI_VEHICLE) && ent != place && Distance(beside, middle) < IN_ITS_WAY)
		{
			return qtrue;
		}
	}
	return qfalse;
}

/// Whose vehicle it is.
static team_t rideTeam(int i)
{
	const gentity_t *ride = &g_entities[rides[i].ent];

	return ride->s.eType == ET_OID_TRIGGER ? (ride->spawnflags & TOI_ALLIES ? TEAM_ALLIES : TEAM_AXIS) : (ride->spawnflags & 1 ? TEAM_AXIS : TEAM_ALLIES);
}

qboolean Aims_IsNest(const objective_t *aim)
{
	return aim->kind == DO_BUILD && aim->value == MINOR ? qtrue : qfalse;
}

/// Long enough to be a bridge.
static qboolean isLong(const gentity_t *thing)
{
	return thing && MAX(thing->r.maxs[0] - thing->r.mins[0], thing->r.maxs[1] - thing->r.mins[1]) >= LONG ? qtrue : qfalse;
}

qboolean Aims_IsCrossing(const objective_t *aim)
{
	return aim->kind == DO_BUILD && !(g_entities[aim->ent].spawnflags & TOI_VEHICLE) && isLong(&g_entities[aim->target]) ? qtrue : qfalse;
}

qboolean Aims_IsVehicle(const objective_t *aim)
{
	return aim->kind == DO_RIDE || (aim->kind == DO_BUILD && (g_entities[aim->ent].spawnflags & TOI_VEHICLE)) ? qtrue : qfalse;
}

qboolean Aims_OpensWay(const objective_t *aim)
{
	return aim->kind == DO_BLOW && holdsUpVehicle(&g_entities[aim->ent]) ? qtrue : qfalse;
}

/// In the map's list of objectives.
static qboolean isListed(const gentity_t *ent)
{
	char info[MAX_INFO_STRING];

	trap_GetConfigstring(CS_OID_DATA + ent->s.teamNum, info, sizeof(info));
	return Q_atoi(Info_ValueForKey(info, "o")) ? qtrue : qfalse;
}

void Aims_Pressed(int ent, int now)
{
	int i;

	for (i = 0; i < switchCount && switches[i].ent != ent; i++)
	{
	}
	if (i < ARRAY_LEN(switches))
	{
		switches[i].ent         = ent;
		switches[i].usedTime    = now;
		switches[i].wantedUntil = 0;
		switchCount          = MAX(switchCount, i + 1);
	}
}

void Aims_Reset(void)
{
	aimCount = rideCount = switchCount = nextTime = 0;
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

/// Somewhere along the edge of a vehicle's own place, which turns with it: on the street, or on its roof.
static void besideVehicle(const gentity_t *place, qboolean onTop, vec3_t at)
{
	const float yaw  = DEG2RAD(place->r.currentAngles[YAW]);
	float       x    = place->r.mins[0] + (place->r.maxs[0] - place->r.mins[0]) * random();
	float       y    = place->r.mins[1] + (place->r.maxs[1] - place->r.mins[1]) * random();
	const int   side = rand() % 4;

	if (!onTop)
	{
		x = side == 0 ? place->r.mins[0] : side == 1 ? place->r.maxs[0] : x;
		y = side == 2 ? place->r.mins[1] : side == 3 ? place->r.maxs[1] : y;
	}
	VectorSet(at, place->r.currentOrigin[0] + x * cos(yaw) - y * sin(yaw), place->r.currentOrigin[1] + x * sin(yaw) + y * cos(yaw),
	          place->r.currentOrigin[2] + (onTop ? (place->r.mins[2] + place->r.maxs[2]) / 2 : place->r.mins[2]));
}

/// Finds places to stand in the aim's box.
static void findSpots(objective_t *aim, int now)
{
	const qboolean byTouch = aim->kind == DO_BUILD || aim->kind == DO_RIDE ? qtrue : qfalse;
	const qboolean isVehicle = byTouch && g_entities[aim->ent].r.bmodel && (g_entities[aim->ent].spawnflags & TOI_VEHICLE) && g_entities[aim->ent].s.eType == ET_OID_TRIGGER ? qtrue : qfalse;
	const int      tries = byTouch ? 90 : 40;
	int            i, k;

	if (aim->spotTime && now - aim->spotTime < SPOTS_OLD)
	{
		return;
	}
	aim->spotTime  = now;
	aim->spotCount = 0;
	for (i = 0; i < tries && aim->spotCount < ARRAY_LEN(aim->spots); i++)
	{
		vec3_t at, place;

		if (isVehicle)
		{
			if (i >= 60 && aim->spotCount)
			{
				break; // its roof only when there is no place beside it
			}
			besideVehicle(&g_entities[aim->ent], i >= 60 ? qtrue : qfalse, at);
		}
		else
		{
			for (k = 0; k < 2; k++)
			{
				at[k] = aim->mins[k] + (aim->maxs[k] - aim->mins[k]) * (i ? 0.1f + 0.8f * random() : 0.5f);
			}
			at[2] = aim->mins[2] + (aim->maxs[2] - aim->mins[2]) * (i & 1 ? 0.5f : 0);
		}
		if (!Nav_Place(botNav, at, 28, place) || place[0] + 14 < aim->mins[0] || place[0] - 14 > aim->maxs[0] || place[1] + 14 < aim->mins[1] || place[1] - 14 > aim->maxs[1]
		    || place[2] > aim->maxs[2] - 4 || place[2] + 60 < aim->mins[2] || (byTouch && !Act_Touches(place, 8, &g_entities[aim->ent])))
		{
			continue;
		}
		if (i < tries / 2 && Mount_Commands(aim->team, place, NULL))
		{
			continue; // rather where the thing itself hides one. But without any place nobody would go there at all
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
	// A charge at the foot of something or on a ledge: whoever comes this near can reach it still.
	if (!aim->spotCount && aim->kind == DO_DEFUSE)
	{
		vec3_t at = { (aim->mins[0] + aim->maxs[0]) / 2, (aim->mins[1] + aim->maxs[1]) / 2, aim->mins[2] + 24 }, place;
		float  wide;

		for (wide = 40; wide <= BESIDE && !aim->spotCount; wide += 16)
		{
			if (Nav_Place(botNav, at, wide, place) && fabs(place[2] - at[2]) < BESIDE)
			{
				VectorCopy(place, aim->spots[0]);
				aim->spotCount = 1;
			}
		}
	}
}

/// Something of note was done: a vehicle that could not move before may do so now.
static void tryRidesAgain(const vec3_t where, int now)
{
	int i;

	for (i = 0; i < rideCount; i++)
	{
		rides[i].idle      = 0;
		rides[i].idleUntil = MIN(rides[i].idleUntil, now);
		rides[i].riddenMs  = 0;
		if (Distance(rides[i].at, where) < IN_ITS_WAY * 1.5f)
		{
			rides[i].vainMs = 0;
		}
	}
}

qboolean Aims_Blocked(const objective_t *aim)
{
	int i, k;

	for (i = 0; i < rideCount && Aims_IsVehicle(aim); i++)
	{
		// It starts as soon as somebody is beside it, so a few seconds tell. What stands in its way has to go first.
		for (k = 0; k < aimCount && rides[i].vainMs >= STOPPED && Distance(rides[i].at, aim->mins) < 500; k++)
		{
			if (aims[k].kind == DO_BLOW && aims[k].team == aim->team && Distance(aims[k].mins, rides[i].at) < IN_ITS_WAY)
			{
				return qtrue;
			}
		}
	}
	return qfalse;
}

qboolean Aims_Advances(const objective_t *aim, int now)
{
	int i;

	for (i = 0; i < rideCount && Aims_IsVehicle(aim); i++)
	{
		if (rides[i].lastTime && now - rides[i].lastTime < GOES_WELL && Distance(rides[i].at, aim->mins) < 500)
		{
			return qtrue;
		}
	}
	return qfalse;
}

qboolean Aims_HasToWait(const objective_t *aim)
{
	int i, k;

	for (i = 0; i < rideCount && Aims_IsVehicle(aim) && Distance(rides[i].at, aim->mins) >= 500; i++)
	{
	}
	for (k = 0; k < rideCount && i < rideCount && Aims_IsVehicle(aim); k++)
	{
		// Of two that belong together, the one that set out first comes first, until it is where it has to be.
		if (k != i && g_entities[rides[i].ent].s.eType == ET_OID_TRIGGER && rides[k].firstTime && (!rides[i].firstTime || rides[k].firstTime < rides[i].firstTime) && rides[k].vainMs < HALTS && rideTeam(k) == aim->team)
		{
			return qtrue;
		}
	}
	return qfalse;
}

qboolean Aims_OnTheMove(const objective_t *aim)
{
	int i;

	for (i = 0; i < rideCount && (aim->kind == DO_RIDE || (aim->kind == DO_BUILD && (g_entities[aim->ent].spawnflags & TOI_VEHICLE))); i++)
	{
		// One that was ridden in vain for long is at the end of its way: what it came for is worth more now.
		if (rides[i].moved && rides[i].vainMs < HALTS && Distance(rides[i].at, aim->mins) < 500)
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

/// A vehicle that either side can move, each its own way: the map has a place to stand for each of them.
static void fromSharedVehicle(const gentity_t *ent, int beforeCount, int now)
{
	int i;

	for (i = MAX_CLIENTS; i < level.num_entities && ent->scriptName; i++)
	{
		const gentity_t *place = &g_entities[i];

		if (place->inuse && place->r.linked && place->classname && !Q_stricmp(place->classname, "trigger_multiple") && place->scriptName && !Q_stricmp(place->scriptName, ent->scriptName)
		    && ((place->spawnflags & 3) == 1 || (place->spawnflags & 3) == 2))
		{
			const team_t team = place->spawnflags & 1 ? TEAM_AXIS : TEAM_ALLIES;

			if (rideWorks(place, team, now))
			{
				add(DO_RIDE, team, place, -1, Team_MustAttack(team) ? MAJOR * 0.7f : POST, place->r.absmin, place->r.absmax, beforeCount);
			}
		}
	}
}

/// A switch near a vehicle that stands still although somebody is with it.
static void fromSwitch(gentity_t *ent, int beforeCount, int now)
{
	vec3_t middle, mins, maxs;
	int    i, k;

	for (k = 0; k < switchCount && switches[k].ent != ent->s.number; k++)
	{
	}
	if (k == ARRAY_LEN(switches))
	{
		return;
	}
	if (k == switchCount)
	{
		Com_Memset(&switches[k], 0, sizeof(switches[k]));
		switches[k].ent      = ent->s.number;
		switches[k].usedTime = -SWITCH_AGAIN;
		switchCount++;
	}
	if (now - switches[k].usedTime < SWITCH_AGAIN)
	{
		return;
	}
	VectorAdd(ent->r.absmin, ent->r.absmax, middle);
	VectorScale(middle, 0.5f, middle);
	for (i = 0; i < rideCount; i++)
	{
		const team_t team = rideTeam(i);

		if (now < rides[i].idleUntil && Distance(rides[i].at, middle) < SWITCH_NEAR && Team_MustAttack(team)
		    && (!ent->allowteams || (ent->allowteams & (team == TEAM_AXIS ? ALLOW_AXIS_TEAM : ALLOW_ALLIED_TEAM))))
		{
			switches[k].wantedUntil = now + SWITCH_WANTED;
			switches[k].team        = team;
			switches[k].ride        = i;
		}
	}
	// It counts until somebody has used it, or the vehicle goes on without.
	if (now >= switches[k].wantedUntil || Distance(rides[switches[k].ride].at, middle) > SWITCH_NEAR)
	{
		return;
	}
	for (i = 0; i < 3; i++)
	{
		mins[i] = ent->r.absmin[i] - (i < 2 ? 50 : 70);
		maxs[i] = ent->r.absmax[i] + (i < 2 ? 50 : 20);
	}
	add(DO_PRESS, switches[k].team, ent, -1, MAJOR * 1.3f, mins, maxs, beforeCount);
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
		if (rideWorks(ent, team, now))
		{
			add(DO_RIDE, team, ent, target ? target->s.number : -1, MAJOR * 0.7f, mins, maxs, beforeCount);
		}
	}
	else if (ent->spawnflags & TOI_VEHICLE)
	{
		fromSharedVehicle(ent, beforeCount, now);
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
			else if (value == MINOR && isListed(ent))
			{
				value = holdsUpVehicle(ent) ? MAJOR * 1.2f : LISTED;
			}
			if (thing && thing->s.teamNum == team && !G_ConstructionIsFullyBuilt(thing) && !(theirs && theirs != thing && G_ConstructionIsPartlyBuilt(theirs)))
			{
				add(DO_BUILD, team, ent, thing->s.number, value == MINOR && isLong(thing) ? CROSSING : value, ent->r.absmin, ent->r.absmax, beforeCount);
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
		const float worthIt = (ent->spawnflags & TOI_MAIN) || isListed(ent) ? MAJOR : POST;

		if (ent->spawnflags & TOI_AXIS)
		{
			add(DO_BLOW, TEAM_ALLIES, ent, target->s.number, worthIt, ent->r.absmin, ent->r.absmax, beforeCount);
		}
		if (ent->spawnflags & TOI_ALLIES)
		{
			add(DO_BLOW, TEAM_AXIS, ent, target->s.number, worthIt, ent->r.absmin, ent->r.absmax, beforeCount);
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
		else if (!Q_stricmp(ent->classname, "func_invisible_user"))
		{
			fromSwitch(ent, beforeCount, now);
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
		if (k == aimCount && before[i].value >= LISTED && before[i].kind != DO_DEFUSE && before[i].kind != DO_RIDE)
		{
			tryRidesAgain(before[i].mins, now); // done, or no longer asked for
			break;
		}
	}
	for (i = 0; i < aimCount; i++)
	{
		const qboolean isNew = aims[i].spotTime ? qfalse : qtrue;

		findSpots(&aims[i], now);
		if (isNew && trap_Cvar_VariableIntegerValue("bots_report"))
		{
			const gentity_t *ent = &g_entities[aims[i].ent];

			G_Printf("bots: aim %s of the %s, %s, worth %.0f, %d places, at %.0f %.0f %.0f\n", Task_Name(aims[i].kind), aims[i].team == TEAM_AXIS ? "Axis" : "Allies",
			         ent->track ? ent->track : ent->scriptName ? ent->scriptName : ent->classname, aims[i].value, aims[i].spotCount, (aims[i].mins[0] + aims[i].maxs[0]) / 2, (aims[i].mins[1] + aims[i].maxs[1]) / 2, aims[i].mins[2]);
		}
	}
}
