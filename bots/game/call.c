/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file call.c
 * @brief The voice menu, both ways: a comrade's call brings the bot that can help best, and it says so; and bots call out
 * themselves, seldom and to the point.
 */
#include "bots.h"

#define CARRIES   2200.f // a call reaches this far
#define HELPED    25000  // ms a call stands, unless it is done before
#define FOLLOWS   45000  // and "follow me"
#define ANSWERS   900    // ms before one answers, and as much again by chance
#define SELDOM    9000   // ms between two calls of one side's bots
#define OWN_CALLS 25000  // and between two of the same bot

// In the game's g_cmds.c, without a header.
void G_Voice(gentity_t *ent, gentity_t *target, int mode, const char *id, const char *customChat, qboolean voiceonly, int vsayNum);

typedef struct
{
	call_t what;
	int until;
	int helper;      // the bot that comes, or -1
	int answerTime;  // when it says so, 0 for never
	const char *answer;
	vec3_t at;
} plea_t;

static plea_t pleas[MAX_CLIENTS];
static int    sideTime[2], botTime[MAX_CLIENTS];

void Call_Reset(void)
{
	Com_Memset(pleas, 0, sizeof(pleas));
	Com_Memset(sideTime, 0, sizeof(sideTime));
	Com_Memset(botTime, 0, sizeof(botTime));
}

/// The bot that can do it and has the shortest way. -1 for none.
static int bestHelper(const gentity_t *ent, call_t what)
{
	float nearest = CARRIES;
	int   i, best = -1;

	for (i = 0; i < level.maxclients; i++)
	{
		const gentity_t *mate = &g_entities[i];
		float           away;

		if (!bots[i].ours || !bots[i].alive || mate == ent || mate->client->sess.sessionTeam != ent->client->sess.sessionTeam)
		{
			continue;
		}
		if ((what == CALL_MEDIC && mate->client->sess.playerType != PC_MEDIC) || (what == CALL_AMMO && mate->client->sess.playerType != PC_FIELDOPS)
		    || (what == CALL_ENGINEER && mate->client->sess.playerType != PC_ENGINEER))
		{
			continue;
		}
		away = Distance(mate->client->ps.origin, ent->client->ps.origin);
		if (bots[i].task.kind == DO_DEFUSE || bots[i].task.kind == DO_BRING || (bots[i].task.kind == DO_REVIVE && what != CALL_MEDIC))
		{
			away += 1500; // has better to do
		}
		if (away < nearest)
		{
			nearest = away;
			best    = i;
		}
	}
	return best;
}

/// What someone said with the voice menu. Only what the bots can do something about.
qboolean Call_Heard(gentity_t *ent, const char *id, int now)
{
	static const struct
	{
		const char *id;
		call_t what;
		const char *answer;
	} known[] =
	{
		{ "Medic",        CALL_MEDIC,    "Affirmative" }, { "FTHealMe",     CALL_MEDIC,  "Affirmative" }, { "FTReviveMe",   CALL_MEDIC,  "Affirmative" },
		{ "NeedAmmo",     CALL_AMMO,     "Affirmative" }, { "FTResupplyMe", CALL_AMMO,   "Affirmative" }, { "NeedEngineer", CALL_ENGINEER, "Affirmative" },
		{ "NeedBackup",   CALL_FOLLOW,   "Affirmative" }, { "CoverMe",      CALL_FOLLOW, "Affirmative" }, { "FTCoverMe",    CALL_FOLLOW, "Affirmative" },
		{ "FollowMe",     CALL_FOLLOW,   "Affirmative" }, { "LetsGo",       CALL_FOLLOW, NULL },          { "FTAttack",     CALL_FOLLOW, "Affirmative" },
	};
	const int num = ent - g_entities;
	int       i;

	if (ent->client->sess.sessionTeam != TEAM_AXIS && ent->client->sess.sessionTeam != TEAM_ALLIES)
	{
		return qfalse;
	}
	for (i = 0; i < ARRAY_LEN(known); i++)
	{
		if (!Q_stricmp(id, known[i].id))
		{
			plea_t *plea = &pleas[num];

			plea->what   = known[i].what;
			plea->until  = now + (plea->what == CALL_FOLLOW ? FOLLOWS : HELPED);
			plea->helper = bestHelper(ent, plea->what);
			VectorCopy(ent->client->ps.origin, plea->at);
			plea->answer     = known[i].answer;
			plea->answerTime = plea->helper >= 0 && known[i].answer && !(ent->r.svFlags & SVF_BOT) ? now + ANSWERS + rand() % ANSWERS : 0;
			if (plea->helper >= 0)
			{
				bots[plea->helper].thinkTime = 0; // thinks of it at once
			}
			return qtrue;
		}
	}
	return qfalse;
}

call_t Call_Of(int num, int now)
{
	return now < pleas[num].until ? pleas[num].what : CALL_NONE;
}

qboolean Call_IsHelper(int num, int bot, int now)
{
	return now < pleas[num].until && pleas[num].helper == bot ? qtrue : qfalse;
}

qboolean Call_Out(gentity_t *ent, const char *id, int now)
{
	const int num = ent - g_entities, side = ent->client->sess.sessionTeam == TEAM_ALLIES ? 1 : 0;

	if (now < botTime[num] || now < sideTime[side] || ent->client->sess.muted)
	{
		return qfalse;
	}
	botTime[num]   = now + OWN_CALLS + rand() % OWN_CALLS;
	sideTime[side] = now + SELDOM;
	G_Voice(ent, NULL, SAY_TEAM, id, "", qfalse, -1);
	Call_Heard(ent, id, now);
	return qtrue;
}

void Call_Update(int now)
{
	int i;

	for (i = 0; i < level.maxclients; i++)
	{
		plea_t    *plea = &pleas[i];
		gentity_t *ent  = &g_entities[i];

		if (now >= plea->until)
		{
			plea->answerTime = 0;
			continue;
		}
		if (!ent->inuse || !ent->client || (ent->client->ps.pm_flags & PMF_LIMBO))
		{
			plea->until = 0;
			continue;
		}
		if (plea->what == CALL_MEDIC && ent->health >= ent->client->ps.stats[STAT_MAX_HEALTH] * 0.95f)
		{
			plea->until = 0; // helped
			continue;
		}
		if (plea->helper >= 0 && !bots[plea->helper].alive)
		{
			plea->helper = bestHelper(ent, plea->what); // fell on the way: someone else goes
		}
		if (plea->answerTime && now >= plea->answerTime && plea->helper >= 0)
		{
			plea->answerTime = 0;
			G_Voice(&g_entities[plea->helper], NULL, SAY_TEAM, plea->answer, "", qfalse, -1);
		}
	}
}
