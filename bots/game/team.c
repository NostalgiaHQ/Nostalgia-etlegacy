/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file team.c
 * @brief A mind for each side: what its main effort is, who joins it and who holds, when they go in together, and which
 * way they try. It knows what any player can see on the map, not where the enemy is. Each bot still decides for itself what
 * is near it.
 */
#include "bots.h"

#define EVERY      400     // ms
#define SOON       1500    // and at the way to what ends the map after this long
#define NEARER     30000   // for so long the shortest way found counts
#define FRESH      7000    // looks at the way to an aim again after this long
#define ATTACKERS  0.65f   // of a side that has something main to do, when the map does not say who defends
#define ALL_OUT    0.9f    // of the side that loses when the time is up
#define MINDS      0.75f   // and when it has something of its own to look after
#define DEFENDERS  0.25f   // the side that only has to hold
#define SAVES      1200.f  // a flag that makes the way shorter by this much is worth taking before what comes next
#define SAVED      2500.f  // and by this much more, twice as much worth
#define ROUNDABOUT 1.3f    // ways are longer than the crow flies
#define INVADES    900.f   // an enemy this near to an aim is there for it
#define AT_HOME    2       // that many of the others seen near what ends the map: everybody home
#define DECIDES    90.f    // worth this much, it ends the map or opens the way to that: somebody stays with it
#define SEEN       8000    // ms: for so long a side knows of someone one of them saw
#define DEFUSES    7000    // ms it takes, with getting down to it
#define NEAR_AIM   1500.f  // here they gather
#define TOO_NEAR   650.f   // and no nearer than this
#define PATIENT    8000    // ms at most for those who are behind
#define ASSAULT    35000   // an attack that has not worked by then has failed
#define TIRED      3       // failures before the side tries another way
#define AVOIDED    60000   // ms
#define TICKS      5.f
#define PRIZE      2.4f
#define DONE       0.25f   // what a vehicle is still worth once the way it was for lies open
#define TROD_EVERY 300.f   // one this often
#define TROD_WIDE  200.f
#define TROD_DEAR  200.f   // the second group finds each of them this much further: it goes round unless that is twice as far
#define TROD_START 700.f   // where they start and where they arrive all go the same way
#define TROD_END   600.f
#define STICKS     60000   // ms for which only something far better changes its mind

typedef struct
{
	doing_t kind;            // DO_NOTHING when there is nothing main to do
	int ent;
	int since, gatherSince, goSince, emptySince;
	qboolean going;
	int failures;
	unsigned way;            // which way they try: any number
	int avoid, avoidUntil;   // an aim to leave alone for a while
	int flags;               // how often a flag was its main effort
	int parts;               // how many there were when the parts were handed out
} mind_t;

static mind_t minds[2];
static navShun_t trodden[2][TRODDEN];
static int       troddenCount[2];
static int    nextTime, nextAim;
static vmCvar_t botsLead; // 0 for tests: each for itself, as before there was a mind

/// Each side has two groups. Its players mostly have every other number, so the last digit tells nothing.
static unsigned groupOf(const gentity_t *ent)
{
	return (unsigned)(ent - g_entities) / 2 % 2;
}

static mind_t *mindOf(team_t team)
{
	return &minds[team == TEAM_ALLIES ? 1 : 0];
}

static team_t otherTeam(team_t team)
{
	return team == TEAM_AXIS ? TEAM_ALLIES : TEAM_AXIS;
}

void Team_Reset(void)
{
	Com_Memset(minds, 0, sizeof(minds));
	troddenCount[0] = troddenCount[1] = 0;
	minds[0].way = rand();
	minds[1].way = rand();
	nextTime     = nextAim = 0;
	trap_Cvar_Register(&botsLead, "bots_lead", "1", 0);
}

/// One of the places where a side starts now.
qboolean Team_Start(team_t team, vec3_t out)
{
	const char *name = team == TEAM_AXIS ? "team_CTF_redspawn" : "team_CTF_bluespawn";
	int        i, count = 0;

	for (i = MAX_CLIENTS; i < level.num_entities; i++)
	{
		const gentity_t *ent = &g_entities[i];

		if (ent->inuse && ent->classname && (ent->spawnflags & 2) && !Q_stricmp(ent->classname, name) && rand() % ++count == 0)
		{
			VectorCopy(ent->s.origin, out);
		}
	}
	return count > 0 ? qtrue : qfalse;
}

/// Whom the map names as the defender: TEAM_FREE when it does not.
static team_t defender(void)
{
	char info[MAX_INFO_STRING], *who;

	trap_GetConfigstring(CS_MULTI_INFO, info, sizeof(info));
	who = Info_ValueForKey(info, "d");
	return !who[0] ? TEAM_FREE : Q_atoi(who) ? TEAM_ALLIES : TEAM_AXIS;
}

qboolean Team_MustAttack(team_t team)
{
	return defender() == otherTeam(team) ? qtrue : qfalse;
}

int Team_Wave(team_t team)
{
	const int every = MAX(1000, team == TEAM_AXIS ? g_redlimbotime.integer : g_bluelimbotime.integer);
	const int since = ((team == TEAM_AXIS ? level.dwRedReinfOffset : level.dwBlueReinfOffset) + level.timeCurrent - level.startTime) % every;

	return every - since;
}

/// Keeps the way to the main effort: one group takes it, and the other looks for another.
static void noteWay(int side, const vec3_t start, const navCorner_t *way, int count)
{
	vec3_t at;
	float  gone = 0, next = TROD_START;
	int    i;

	VectorCopy(start, at);
	for (i = 0, troddenCount[side] = 0; i < count; i++)
	{
		const float part = Distance(at, way[i].at);

		for (; next <= gone + part && troddenCount[side] < TRODDEN && part > 0; next += TROD_EVERY)
		{
			navShun_t *place = &trodden[side][troddenCount[side]];
			vec3_t    on;

			VectorSubtract(way[i].at, at, on);
			VectorMA(at, (next - gone) / part, on, on);
			if (Distance(on, way[count - 1].at) > TROD_END)
			{
				VectorCopy(on, place->at);
				place->radius = TROD_WIDE;
				place->dear   = TROD_DEAR;
				troddenCount[side]++;
			}
		}
		gone += part;
		VectorCopy(way[i].at, at);
	}
}

const navShun_t *Team_Trodden(const bot_t *bot, const gentity_t *ent, int *count)
{
	const team_t      team  = ent->client->sess.sessionTeam;
	const objective_t *main = Team_Main(team);
	const int         side  = team == TEAM_ALLIES ? 1 : 0;

	*count = bot->attacks && main && main->ent == bot->task.ent && Team_Way(bot, ent) % 2 ? troddenCount[side] : 0;
	return trodden[side];
}

/// How far an aim is for each side, and from where each comes to it: the last bend of the way before it.
static void lookAtWays(objective_t *aim, int now)
{
	static navCorner_t way[256];
	const qboolean     first = aim->wayTime ? qfalse : qtrue;
	int                side;

	aim->wayTime = now;
	for (side = 0; side < 2; side++)
	{
		const team_t      team = side ? TEAM_ALLIES : TEAM_AXIS;
		const navWalker_t who  = { NAV_WALK | NAV_CROUCH | NAV_DOOR | NAV_SWIM | NAV_LINK | (team == TEAM_AXIS ? NAV_AXIS : NAV_ALLIES), 0, 0 };
		vec3_t            start, feet;
		float             length = 0, left = 480;
		int               i, whole = 0, count;

		// Not every place to start from has a way: only after a few looks without one there is none.
		if (!first && ++aim->lost[side] > 3)
		{
			aim->away[side]      = -1;
			aim->wasClosed[side] = qtrue;
		}
		if (first)
		{
			aim->away[side] = -1;
		}
		if (!aim->spotCount || !Team_Start(team, start))
		{
			continue;
		}
		start[2] -= FEET;
		if (!Nav_Place(botNav, start, 60, feet))
		{
			continue;
		}
		// A place beside it that nobody gets to says nothing about the others.
		for (i = 0, count = 0; i < (Plan_Undoes(team, UNDO_STEADY) ? 1 : aim->spotCount) && !(count && whole); i++)
		{
			count = Nav_Path(botNav, feet, aim->spots[i], &who, way, ARRAY_LEN(way), &whole, &length);
		}
		if (!count || !whole)
		{
			continue;
		}
		aim->lost[side] = 0;
		// A side may start in two places, and its players take the nearer one.
		if (aim->away[side] >= 0 && length > aim->away[side] * 1.1f && now - aim->nearTime[side] < NEARER && !Plan_Undoes(team, UNDO_STEADY))
		{
			continue;
		}
		aim->away[side]     = length;
		aim->nearTime[side] = now;
		if (aim == Team_Main(team))
		{
			noteWay(side, feet, way, count);
		}
		VectorCopy(way[0].at, aim->from[side]);
		for (i = count - 1; i > 0; i--)
		{
			const float part = Distance(way[i].at, way[i - 1].at);

			if (part >= left)
			{
				vec3_t back;

				VectorSubtract(way[i - 1].at, way[i].at, back);
				VectorMA(way[i].at, left / part, back, aim->from[side]);
				break;
			}
			left -= part;
		}
	}
}

const objective_t *Team_Main(team_t team)
{
	const mind_t *mind = mindOf(team);
	int          i;

	for (i = 0; i < aimCount && mind->kind; i++)
	{
		if (aims[i].ent == mind->ent && aims[i].kind == mind->kind && aims[i].team == team)
		{
			return &aims[i];
		}
	}
	return NULL;
}

int Team_Invaders(team_t team, const objective_t *aim)
{
	vec3_t middle;
	int    i, k, count = 0;

	VectorAdd(aim->mins, aim->maxs, middle);
	VectorScale(middle, 0.5f, middle);
	for (i = 0; i < level.maxclients; i++)
	{
		for (k = 0; k < level.maxclients; k++)
		{
			const sight_t *sight = &bots[k].sight[i];

			if (bots[k].ours && bots[k].alive && g_entities[k].client->sess.sessionTeam == team && sight->seenTime && level.time - sight->seenTime < SEEN && Distance(sight->at, middle) < INVADES)
			{
				count++;
				break;
			}
		}
	}
	return count;
}

/// Whether none of this side are ours: then what it wants can only be guessed.
static qboolean isGuess(team_t team)
{
	int i;

	for (i = 0; i < level.maxclients; i++)
	{
		if (bots[i].ours && g_entities[i].client && g_entities[i].client->sess.sessionTeam == team)
		{
			return qfalse;
		}
	}
	return qtrue;
}

/// Who holds a flag starts there. How much nearer that brings the side to what it wants most: 1 for not at all.
static float flagGain(const objective_t *flag, team_t team)
{
	const int         side = team == TEAM_ALLIES ? 1 : 0;
	const objective_t *next = NULL;
	float             most  = 0, saved;
	int               i;

	for (i = 0; i < aimCount; i++)
	{
		const objective_t *aim  = &aims[i];
		const float       value = aim->value * (Aims_Blocked(aim) || Aims_HasToWait(aim) ? 0.4f : 1) / (1 + MAX(0, aim->away[side]) / 12000);

		if (aim->team == team && aim->spotCount && aim->away[side] >= 0 && (aim->kind == DO_BLOW || aim->kind == DO_TAKE || aim->kind == DO_BUILD || aim->kind == DO_RIDE) && value > most)
		{
			most = value;
			next = aim;
		}
	}
	if (!next || !flag->spotCount)
	{
		return 1;
	}
	saved = next->away[side] - Distance(flag->spots[0], next->spots[0]) * ROUNDABOUT;
	return saved < SAVES ? 1 : 1.6f + MIN(1, (saved - SAVES) / SAVED);
}

/// What ends the map was out of reach, and now there is a way to it: the vehicle and the doors have done their part.
static qboolean isOpened(const objective_t *aim, team_t team)
{
	const int side = team == TEAM_ALLIES ? 1 : 0;

	return aim->team == team && aim->kind == DO_BLOW && aim->value >= DECIDES && aim->spotCount && aim->away[side] >= 0 && aim->wasClosed[side] && !Aims_OpensWay(aim) ? qtrue : qfalse;
}

static void chooseMain(team_t team, int now)
{
	mind_t            *mind = mindOf(team);
	const int         side  = team == TEAM_ALLIES ? 1 : 0;
	const qboolean    guess = isGuess(team);
	const objective_t *best = NULL;
	float             most  = 30; // a machine gun nest is nobody's main effort
	qboolean          opened = qfalse, rides = qfalse, takes = qfalse;
	int               i;

	for (i = 0; i < aimCount && Team_MustAttack(team); i++)
	{
		opened = opened || isOpened(&aims[i], team) ? qtrue : qfalse;
		rides  = rides || (aims[i].team == team && Aims_IsVehicle(&aims[i])) ? qtrue : qfalse;
		takes  = takes || (aims[i].team == team && aims[i].kind == DO_TAKE) ? qtrue : qfalse;
	}
	opened = opened && rides && !takes ? qtrue : qfalse; // without a vehicle, or with something to steal, a door that can be reached is only one more door
	for (i = 0; i < aimCount; i++)
	{
		const objective_t *aim = &aims[i];
		const float       gain  = aim->team == team && aim->kind == DO_FLAG && Team_MustAttack(team) ? flagGain(aim, team) : 1;
		float             value = aim->value;

		if (aim->team != team || !aim->spotCount || aim->away[side] < 0 || aim->kind == DO_DEFUSE || aim->kind == DO_BRING || aim->kind == DO_RETURN)
		{
			continue;
		}
		if (Aims_Blocked(aim) || Aims_HasToWait(aim))
		{
			value *= 0.4f; // of no use before its way is open, or its turn has come
		}
		else
		{
			if (aim->kind == DO_RIDE)
			{
				value *= Aims_OnTheMove(aim) ? 1.35f : 0.6f; // this is how such a map is won, once it runs
			}
			value *= Aims_OnTheMove(aim) ? 1.6f : 1;
		}
		value *= Plan_Value(team, aim);
		value /= 1 + aim->away[side] / 12000;
		if (aim->ent == mind->avoid && now < mind->avoidUntil)
		{
			value *= 0.7f;
		}
		if (aim->kind == DO_FLAG && !(aim->ent == mind->ent && aim->kind == mind->kind))
		{
			value /= 1 + (gain > 1 ? 0.2f : 0.5f) * mind->flags; // it goes to and fro: taking it once more is not what wins
		}
		value *= gain;
		if (opened && Aims_IsVehicle(aim))
		{
			value *= DONE;
		}
		if (aim->kind == DO_TAKE || (opened && isOpened(aim, team)))
		{
			value *= PRIZE; // there is a way to it: whatever had to be opened for it has done its part
		}
		if (aim->kind == DO_BLOW && aim->value >= LISTED && Act_Dynamite(aim->mins, aim->maxs, team, qtrue))
		{
			value *= TICKS; // half a minute, and it is done: as long as nobody gets to it
		}
		if (aim->ent == mind->ent && aim->kind == mind->kind)
		{
			value *= now - mind->since < STICKS && !guess ? 1.8f : 1.3f;
		}
		if (guess)
		{
			value *= 1 + 0.4f * MIN(4, Team_Invaders(otherTeam(team), aim)); // where they are seen is what they want
		}
		if (value > most)
		{
			most = value;
			best = aim;
		}
	}
	if (best ? best->ent == mind->ent && best->kind == mind->kind : !mind->kind)
	{
		return;
	}
	mind->kind        = best ? best->kind : DO_NOTHING;
	mind->ent         = best ? best->ent : 0;
	mind->since       = now;
	mind->flags      += mind->kind == DO_FLAG ? 1 : 0;
	mind->going       = qfalse;
	mind->gatherSince = mind->emptySince = 0;
	mind->failures    = 0;
	if (best && trap_Cvar_VariableIntegerValue("bots_report"))
	{
		G_Printf("bots: the %s want to %s %s\n", team == TEAM_AXIS ? "Axis" : "Allies", Task_Name(best->kind), g_entities[best->ent].track ? g_entities[best->ent].track : "it");
	}
}

/// A side that has to attack may have something of its own that it can't win without, and that the others can blow up.
static qboolean hasToMind(team_t team)
{
	int i;

	for (i = 0; i < aimCount && Team_MustAttack(team); i++)
	{
		if (aims[i].team != team && aims[i].kind == DO_BLOW && aims[i].value >= DECIDES)
		{
			return qtrue;
		}
	}
	return qfalse;
}

/// Who goes for the main effort, and who holds. Hands, a medic and guns go together; nobody changes without need.
static qboolean endsIt(team_t team, const objective_t *aim);

/// The way to what ends the map was shut, and the others have opened it: from now on there is nothing to win anywhere else.
static qboolean isLastStand(team_t team)
{
	int i;

	for (i = 0; i < aimCount; i++)
	{
		if (isOpened(&aims[i], otherTeam(team)) || (endsIt(team, &aims[i]) && Team_Invaders(team, &aims[i]) >= AT_HOME))
		{
			return qtrue;
		}
	}
	return qfalse;
}

static void handOutParts(team_t team)
{
	// Who only has to hold needs its engineers at home.
	static const int raid[]  = { PC_COVERTOPS, PC_MEDIC, PC_FIELDOPS, PC_SOLDIER, PC_MEDIC, PC_COVERTOPS, PC_FIELDOPS, PC_SOLDIER, PC_MEDIC, PC_ENGINEER };
	// And who has something at home to mind leaves an engineer and a soldier there.
	static const int most[]  = { PC_ENGINEER, PC_MEDIC, PC_FIELDOPS, PC_MEDIC, PC_COVERTOPS, PC_FIELDOPS, PC_MEDIC, PC_SOLDIER, PC_ENGINEER, PC_COVERTOPS };
	static const int order[] = { PC_ENGINEER, PC_MEDIC, PC_ENGINEER, PC_SOLDIER, PC_FIELDOPS, PC_COVERTOPS, PC_MEDIC, PC_ENGINEER, PC_SOLDIER, PC_FIELDOPS };
	const mind_t     *mind   = mindOf(team);
	const team_t     holds   = defender();
	const qboolean   atHome  = hasToMind(team);
	const int        *first  = holds == team ? raid : atHome ? most : order;
	const float      share   = Plan_Share(team, holds == TEAM_FREE ? ATTACKERS : holds == team ? DEFENDERS : atHome ? MINDS : ALL_OUT);
	qboolean         taken[MAX_CLIENTS] = { qfalse };
	int              i, k, all = 0, attack = 0, wanted, left;

	for (i = 0; i < level.maxclients; i++)
	{
		if (bots[i].ours && g_entities[i].client && g_entities[i].client->sess.sessionTeam == team)
		{
			all++;
			attack += bots[i].attacks ? 1 : 0;
		}
	}
	wanted = mind->kind && !(holds == team && isLastStand(team)) ? (int)(all * share + 0.5f) : 0;
	if (attack == wanted && mind->parts == all)
	{
		return;
	}
	mindOf(team)->parts = all;
	for (k = 0, left = wanted; left > 0 && k < ARRAY_LEN(order) * MAX_CLIENTS / 4; k++)
	{
		for (i = 0; i < level.maxclients; i++)
		{
			if (bots[i].ours && !taken[i] && g_entities[i].client && g_entities[i].client->sess.sessionTeam == team && g_entities[i].client->sess.playerType == first[k % ARRAY_LEN(order)])
			{
				taken[i] = qtrue;
				left--;
				break;
			}
		}
	}
	for (i = 0; i < level.maxclients; i++)
	{
		if (bots[i].ours && g_entities[i].client && g_entities[i].client->sess.sessionTeam == team)
		{
			bots[i].attacks = taken[i];
		}
	}
}

/// Gathers them out of reach of the aim, sends them in together, and draws a lesson when it did not work.
static void leadAttack(team_t team, int now)
{
	mind_t            *mind = mindOf(team);
	const objective_t *aim  = Team_Main(team);
	vec3_t            middle;
	int               i, members = 0, near = 0;

	if (!aim)
	{
		return;
	}
	VectorAdd(aim->mins, aim->maxs, middle);
	VectorScale(middle, 0.5f, middle);
	for (i = 0; i < level.numConnectedClients; i++)
	{
		const int       num  = level.sortedClients[i];
		const gentity_t *ent = &g_entities[num];
		const qboolean  here = ent->health > 0 && Distance(ent->client->ps.origin, middle) < NEAR_AIM ? qtrue : qfalse;

		if (ent->client->sess.sessionTeam != team || (ent->client->ps.pm_flags & PMF_LIMBO))
		{
			continue;
		}
		if (bots[num].ours ? bots[num].attacks && bots[num].alive && bots[num].task.ent == mind->ent : here)
		{
			members++; // people count as soon as they are there
			near += here ? 1 : 0;
		}
	}
	if (!mind->going)
	{
		if (near && !mind->gatherSince)
		{
			mind->gatherSince = now;
		}
		if (near && (near >= MAX(2, (int)(members * 0.6f + 0.5f)) || now - mind->gatherSince > PATIENT))
		{
			mind->going      = qtrue;
			mind->goSince    = now;
			mind->emptySince = 0;
		}
		else if (!near)
		{
			mind->gatherSince = 0;
		}
		return;
	}
	if (near)
	{
		mind->emptySince = 0;
	}
	else if (!mind->emptySince)
	{
		mind->emptySince = now;
	}
	if (Act_Dynamite(aim->mins, aim->maxs, team, qtrue))
	{
		mind->goSince = now; // it ticks: now it only has to be held
		return;
	}
	if (Aims_Advances(aim, now))
	{
		mind->goSince  = now; // it goes well, whoever falls on the way
		mind->failures = 0;
		return;
	}
	if ((mind->emptySince && now - mind->emptySince > 2500) || now - mind->goSince > ASSAULT)
	{
		mind->going       = qfalse;
		mind->gatherSince = mind->emptySince = 0;
		mind->failures++;
		Plan_Failed(team);
		if (mind->failures % TIRED == 0)
		{
			mind->way        = rand(); // the ways seem as long as the others' taste says: another one looks the best now
			mind->avoid      = mind->ent;
			mind->avoidUntil = now + AVOIDED;
			if (trap_Cvar_VariableIntegerValue("bots_report"))
			{
				G_Printf("bots: the %s try another way\n", team == TEAM_AXIS ? "Axis" : "Allies");
			}
		}
	}
}

/// The others start as near to it as this side does, or nearer.
static qboolean contested(const objective_t *aim, team_t team)
{
	const int side = team == TEAM_ALLIES ? 1 : 0;

	return aim->away[1 - side] >= 0 && aim->away[1 - side] < aim->away[side] * 1.1f ? qtrue : qfalse;
}

qboolean Team_Waits(const bot_t *bot, const gentity_t *ent)
{
	const mind_t      *mind = mindOf(ent->client->sess.sessionTeam);
	const objective_t *aim  = Team_Main(ent->client->sess.sessionTeam);
	vec3_t            middle, eyes;
	float             away;
	trace_t           tr;

	if (!aim || mind->going || (mind->kind == DO_FLAG && mind->flags <= 1) || !bot->attacks || bot->task.ent != mind->ent || mind->kind == DO_RIDE || bot->enemy >= 0 || ent->waterlevel > 1
	    || (bot->task.kind == DO_BUILD && !contested(aim, ent->client->sess.sessionTeam))
	    || (bot->task.kind != DO_BUILD && bot->task.kind != DO_BLOW && bot->task.kind != DO_COVER && bot->task.kind != DO_TAKE && bot->task.kind != DO_FLAG))
	{
		return qfalse;
	}
	VectorAdd(aim->mins, aim->maxs, middle);
	VectorScale(middle, 0.5f, middle);
	middle[2] = MAX(middle[2], aim->spots[0][2] + 40);
	away = Distance(ent->client->ps.origin, middle);
	if (away > NEAR_AIM - 150 || away < TOO_NEAR)
	{
		return qfalse;
	}
	See_Eyes(ent, eyes);
	trap_Trace(&tr, eyes, NULL, NULL, middle, ent->s.number, CONTENTS_SOLID);
	return tr.fraction < 0.9f || away < TOO_NEAR + 200 ? qtrue : qfalse; // not where they are seen from there
}

/// What ends the map or opens the way to that, as far as the other side can get there. When no way to any of these is known,
/// all of them count: people find ways that the bots don't know of.
static qboolean endsIt(team_t team, const objective_t *aim)
{
	const int enemy = team == TEAM_ALLIES ? 0 : 1;
	int       i;

	if (aim->team == team || (aim->kind != DO_BLOW && aim->kind != DO_TAKE) || aim->value < DECIDES)
	{
		return qfalse;
	}
	if (Team_MustAttack(team))
	{
		return aim->kind == DO_BLOW ? qtrue : qfalse; // it can't win without this
	}
	for (i = 0; i < aimCount && aim->away[enemy] < 0; i++)
	{
		if (aims[i].team != team && (aims[i].kind == DO_BLOW || aims[i].kind == DO_TAKE) && aims[i].value >= DECIDES && aims[i].away[enemy] >= 0)
		{
			return qfalse;
		}
	}
	return qtrue;
}

/// Engineers and soldiers of a side that only has to hold stay with what would end the map, wherever the fight is.
static qboolean keeps(const bot_t *bot, const gentity_t *ent)
{
	const int class = ent->client->sess.playerType;

	return !bot->attacks && (class == PC_ENGINEER || class == PC_SOLDIER) ? qtrue : qfalse;
}

/// The other side's charge ticks: what it would bring down says how much that matters, and it has to be stopped in time.
static float alarm(const gentity_t *ent, const objective_t *aim, doing_t kind)
{
	const gentity_t *stick = &g_entities[aim->ent];
	const int       left   = stick->nextthink - level.time;
	const float     away   = Distance(stick->r.currentOrigin, ent->client->ps.origin);
	float           most   = 40;
	int             i;

	if (left < (kind == DO_DEFUSE ? DEFUSES : 3000) + away / 300 * 1000)
	{
		return 0; // too late
	}
	for (i = 0; i < aimCount; i++)
	{
		if (aims[i].kind == DO_BLOW && aims[i].team != aim->team && Act_Dynamite(aims[i].mins, aims[i].maxs, aims[i].team, qtrue) && aims[i].value > most)
		{
			most = aims[i].value;
		}
	}
	return most / 22 * (kind == DO_DEFUSE && most >= DECIDES ? 3 : 1); // 4 and more for what decides the map: to stop that comes before all else
}

qboolean Team_IsLastCharge(const gentity_t *ent, const objective_t *aim)
{
	return aim->kind == DO_DEFUSE && aim->team == ent->client->sess.sessionTeam && alarm(ent, aim, DO_COVER) * 22 >= DECIDES ? qtrue : qfalse;
}

float Team_Weight(const bot_t *bot, const gentity_t *ent, const objective_t *aim, doing_t kind)
{
	const team_t      team   = ent->client->sess.sessionTeam;
	const objective_t *ours  = Team_Main(team), *theirs = Team_Main(otherTeam(team));

	if (aim->kind == DO_DEFUSE && aim->team == team)
	{
		return alarm(ent, aim, kind);
	}
	if (aim->team == team && aim->kind == DO_BLOW && defender() == team && isLastStand(team))
	{
		return 0.15f; // a bridge far behind them stops nobody any more
	}
	if (aim->team == team && aim->kind == DO_BUILD && Aims_IsNest(aim) && defender() == team && ent->client->sess.playerType == PC_ENGINEER)
	{
		return 9; // who holds a place begins with its machine guns. One of them does it: others() sees to that
	}
	if (aim->team == team && kind == DO_BLOW && aim->value < 30 && bot->attacks && (ent->client->sess.playerType == PC_COVERTOPS || groupOf(ent)) && Mount_IsManned(team, aim->mins, aim->maxs))
	{
		return 8; // who mans it holds up everybody: one with a charge goes and blows it up
	}
	if (aim->team == team && Aims_IsCrossing(aim) && Team_MustAttack(team) && ent->client->sess.playerType == PC_ENGINEER)
	{
		return 7; // before anything else, and by one of them: whoever holds one way can't hold two
	}
	if (aim->team == team && ours && aim->kind != DO_DEFUSE && aim->kind != DO_BRING && aim->kind != DO_RETURN)
	{
		const qboolean hands = ent->client->sess.playerType == PC_ENGINEER && (ours->kind == DO_BUILD || ours->kind == DO_BLOW) ? qtrue : qfalse;

		if (aim == ours && kind == DO_COVER && bot->attacks && aim->kind == DO_BLOW && Act_Dynamite(aim->mins, aim->maxs, team, qtrue))
		{
			return 4; // all of them stay with it
		}
		// A vehicle needs its way open as much as somebody beside it: every second engineer sees to that.
		if (aim != ours && bot->attacks && ent->client->sess.playerType == PC_ENGINEER && Aims_IsVehicle(ours) && groupOf(ent) && Aims_OpensWay(aim))
		{
			return 2.6f;
		}
		if (ours->kind == DO_FLAG && aim->kind == DO_BUILD && ent->client->sess.playerType == PC_ENGINEER)
		{
			return 2; // the others take the flag: meanwhile it builds what will be of use
		}
		return aim == ours ? (bot->attacks ? (hands ? 2.6f : 1.8f) : 0.6f) : bot->attacks ? (hands ? 0.5f : 0.75f) : 1;
	}
	if (kind == DO_GUARD)
	{
		const int      there = Team_MustAttack(team) ? 0 : Team_Invaders(team, aim);
		const qboolean ends  = endsIt(team, aim);

		if (ends && keeps(bot, ent))
		{
			return 3.2f * (1 + 0.3f * MIN(4, there));
		}
		return (aim == theirs ? 1.5f : ends ? 1.2f : there ? 1 : 0.7f) * (bot->attacks ? 0.5f : 1.2f) * (1 + 0.3f * MIN(4, there));
	}
	return 1;
}

qboolean Team_IsMain(team_t team, const objective_t *aim)
{
	return aim && (aim == Team_Main(team) || aim == Team_Main(otherTeam(team))) ? qtrue : qfalse;
}

qboolean Team_IsMainPlace(const vec3_t at, float radius)
{
	int side;

	for (side = 0; side < 2; side++)
	{
		const objective_t *aim = Team_Main(side ? TEAM_ALLIES : TEAM_AXIS);

		if (aim && Distance(aim->spotCount ? aim->spots[0] : aim->mins, at) < radius)
		{
			return qtrue;
		}
	}
	return qfalse;
}

unsigned Team_Way(const bot_t *bot, const gentity_t *ent)
{
	// Two groups, each by a way of its own.
	return mindOf(ent->client->sess.sessionTeam)->way + groupOf(ent);
}

int Team_NeededClass(const gentity_t *ent, team_t team)
{
	const objective_t *aim = Team_Main(team);
	int               i, engineers = 0, medics = 0, all = 0;

	for (i = 0; i < level.numConnectedClients; i++)
	{
		const gclient_t *client = &level.clients[level.sortedClients[i]];

		if (client->sess.sessionTeam == team)
		{
			all++;
			if (client != ent->client)
			{
				engineers += client->sess.latchPlayerType == PC_ENGINEER ? 1 : 0;
				medics    += client->sess.latchPlayerType == PC_MEDIC ? 1 : 0;
			}
		}
	}
	if (aim && (aim->kind == DO_BLOW || aim->kind == DO_BUILD || aim->kind == DO_RIDE) && engineers < (all > 4 ? 2 : 1))
	{
		return PC_ENGINEER;
	}
	return all > 3 && !medics ? PC_MEDIC : Plan_Class(ent, team);
}

static qboolean waysKnown(void)
{
	int i;

	for (i = 0; i < aimCount && aims[i].wayTime; i++)
	{
	}
	return i == aimCount ? qtrue : qfalse;
}

void Team_Update(int now)
{
	int side;

	if (!botNav || now < nextTime)
	{
		return;
	}
	nextTime = now + EVERY;
	if (aimCount)
	{
		int i;

		// The ways cost some time: one aim each turn, a new one first.
		for (i = 0; i < aimCount && aims[i].wayTime; i++)
		{
		}
		if (i == aimCount)
		{
			// What ends the map in between the others: whether there is a way to it now changes what both sides do.
			for (i = 0; i < aimCount && !(aims[i].kind == DO_BLOW && aims[i].value >= DECIDES && now - aims[i].wayTime > SOON); i++)
			{
			}
			i = i < aimCount && nextAim % 2 ? i : nextAim % aimCount;
			nextAim++;
		}
		if (!aims[i].wayTime || now - aims[i].wayTime > (aims[i].value >= DECIDES ? SOON : FRESH))
		{
			lookAtWays(&aims[i], now);
		}
	}
	for (side = 0; side < 2; side++)
	{
		const team_t team = side ? TEAM_ALLIES : TEAM_AXIS;

		// At the start, not before every way is known: the first choice sticks for a while.
		if (botsLead.integer && (mindOf(team)->kind || waysKnown()))
		{
			Plan_Update(team, now);
			chooseMain(team, now);
			handOutParts(team);
			leadAttack(team, now);
		}
	}
}
