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

static void fromTrigger(gentity_t *ent, int beforeCount)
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
		add(DO_RIDE, team, ent, target ? target->s.number : -1, MAJOR * 0.7f, mins, maxs, beforeCount);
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

			if (value == MINOR && thing && !(thing->spawnflags & CONSTRUCTIBLE_INVULNERABLE) && Q_stricmpn(ent->track ? ent->track : "", "the", 3))
			{
				value = POST; // barriers, which have no article in their names, hold a vehicle up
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
	VectorCopy(ent->r.absmin, mins);
	VectorCopy(ent->r.absmax, maxs);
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
			fromTrigger(ent, beforeCount);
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
	for (i = 0; i < aimCount; i++)
	{
		findSpots(&aims[i], now);
	}
}
