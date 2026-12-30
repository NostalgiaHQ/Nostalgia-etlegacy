/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file bots.c
 * @brief Adds and removes the bots, keeps the way finder in step with the map, and tells each bot what to do.
 */
#include "bots.h"

nav_t *botNav;

static bot_t    bots[MAX_CLIENTS];
static nav_t    *building;      // the way finder while it is worked out beside the game
static int      buildStart, nextCount, nextParts, goalSerial;
static int      goalChanges = -1;
static vmCvar_t botsCount, botsTeam, botsGoal, botsReport;

static const char *names[] = { "Archer", "Birch", "Cole", "Dorn", "Ember", "Falk", "Gale", "Hawk", "Iver", "Juno", "Kestrel", "Lark", "Moss", "Nash", "Orrin", "Pike" };

static void loadMap(void)
{
	char         map[MAX_QPATH], why[128] = "";
	fileHandle_t file;
	void         *data;
	int          size;

	trap_Cvar_VariableStringBuffer("mapname", map, sizeof(map));
	size = trap_FS_FOpenFile(va("maps/%s.bsp", map), &file, FS_READ);
	if (size <= 0)
	{
		return;
	}
	data = malloc(size);
	if (data)
	{
		trap_FS_Read(data, size, file);
		building = Nav_Create(data, size, why, sizeof(why));
		free(data);
	}
	trap_FS_FCloseFile(file);
	if (!building)
	{
		G_Printf(S_COLOR_YELLOW "bots: no way finder for this map: %s\n", why);
		return;
	}
	buildStart = trap_Milliseconds();
	Nav_Start(building);
}

void Bots_Init(void)
{
	Com_Memset(bots, 0, sizeof(bots));
	nextCount = level.time + 1000; // the map opens its starting places in its first moments
	nextParts = 0;
	trap_Cvar_Register(&botsCount, "bots_count", "0", CVAR_ARCHIVE);
	trap_Cvar_Register(&botsTeam, "bots_team", "", 0);
	trap_Cvar_Register(&botsGoal, "bots_goal", "", 0);
	trap_Cvar_Register(&botsReport, "bots_report", "0", 0);
	if (botsCount.integer > 0)
	{
		loadMap();
	}
}

void Bots_Shutdown(void)
{
	Nav_Free(botNav);
	Nav_Free(building);
	botNav = building = NULL;
}

void Bots_ClientConnected(int clientNum, qboolean isBot)
{
	Com_Memset(&bots[clientNum], 0, sizeof(bots[clientNum]));
	bots[clientNum].ours = isBot;
}

void Bots_ClientGone(int clientNum)
{
	bots[clientNum].ours = qfalse;
}

static qboolean nameTaken(const char *name)
{
	int i;

	for (i = 0; i < level.numConnectedClients; i++)
	{
		if (!Q_stricmp(level.clients[level.sortedClients[i]].pers.netname, name))
		{
			return qtrue;
		}
	}
	return qfalse;
}

static void addBot(void)
{
	char       userinfo[MAX_INFO_STRING] = "";
	const char *name                     = NULL;
	const char *reason;
	gentity_t  *ent;
	int        i, num = trap_BotAllocateClient(0);
	qboolean   axis;

	if (num < 0)
	{
		return;
	}
	for (i = 0; i < ARRAY_LEN(names) && !name; i++)
	{
		name = nameTaken(names[i]) ? NULL : names[i];
	}
	Info_SetValueForKey(userinfo, "name", name ? name : va("Bot %d", num));
	Info_SetValueForKey(userinfo, "rate", "25000");
	Info_SetValueForKey(userinfo, "snaps", "20");
	Info_SetValueForKey(userinfo, "ip", "bot");
	trap_SetUserinfo(num, userinfo);
	reason = ClientConnect(num, qtrue, qtrue);
	if (reason)
	{
		G_Printf("bots: could not add one: %s\n", reason);
		trap_DropClient(num, "disconnected", 0);
		return;
	}
	Bots_ClientConnected(num, qtrue);

	ent = &g_entities[num];
	if (botsTeam.string[0])
	{
		axis = !Q_stricmp(botsTeam.string, "axis") ? qtrue : qfalse;
	}
	else
	{
		axis = TeamCount(-1, TEAM_AXIS) < TeamCount(-1, TEAM_ALLIES) ? qtrue : qfalse;
	}
	ent->client->sess.latchPlayerType = PC_ENGINEER;
	SetTeam(ent, axis ? "red" : "blue", qtrue, axis ? WP_MP40 : WP_THOMPSON, axis ? WP_LUGER : WP_COLT, qtrue);
}

/// Adds or removes one bot at a time, until there are as many as asked for.
static void keepCount(void)
{
	int i, count = 0, last = -1;

	for (i = 0; i < level.maxclients; i++)
	{
		if (bots[i].ours)
		{
			count++;
			last = i;
		}
	}
	if (count < botsCount.integer)
	{
		addBot();
	}
	else if (count > botsCount.integer && last >= 0)
	{
		trap_DropClient(last, "disconnected", 0);
	}
}

/// Tells the way finder which walls stand, what has been built, and where things have moved to.
static void watchParts(void)
{
	static qboolean solid[MAX_MODELS];
	static vec3_t   origin[MAX_MODELS];
	int             i, models = 0;

	Com_Memset(solid, 0, sizeof(solid));
	for (i = MAX_CLIENTS; i < level.num_entities; i++)
	{
		const gentity_t *ent = &g_entities[i];
		int             model;

		if (!ent->inuse || !ent->model || ent->model[0] != '*')
		{
			continue;
		}
		model = Q_atoi(ent->model + 1);
		if (model < 1 || model >= MAX_MODELS)
		{
			continue;
		}
		models = MAX(models, model);
		// Doors open for the bot, and what is moving now will be somewhere else by the time it gets there.
		solid[model] = ent->r.linked && (ent->r.contents & (CONTENTS_SOLID | CONTENTS_PLAYERCLIP | CONTENTS_WATER)) && ent->s.pos.trType == TR_STATIONARY
		               && Q_stricmpn(ent->classname, "func_door", 9) ? qtrue : qfalse;
		VectorCopy(ent->r.currentOrigin, origin[model]);
	}
	for (i = 1; i <= MAX(models, 255) && i < MAX_MODELS; i++)
	{
		Nav_SetModel(botNav, i, solid[i], origin[i]);
	}
}

static qboolean placeTaken(const gentity_t *ent, const vec3_t place)
{
	int i;

	for (i = 0; i < level.maxclients; i++)
	{
		if (bots[i].ours && &g_entities[i] != ent && (bots[i].walk.going || bots[i].arrived) && Distance(bots[i].walk.goal, place) < 44)
		{
			return qtrue;
		}
	}
	return qfalse;
}

/// A place to stand next to an entity of the map, the nearest to walk to. bots_goal is its name, "x y z", or
/// "anywhere" for a tour of the map without an end.
static qboolean findGoal(gentity_t *ent, vec3_t out)
{
	gentity_t *target = NULL;
	vec3_t    mins, maxs, feet;
	float     best = 1e9f;
	int       i;

	if (!Q_stricmp(botsGoal.string, "anywhere"))
	{
		VectorCopy(ent->client->ps.origin, feet);
		feet[2] -= FEET;
		return Nav_Anywhere(botNav, feet, Walk_Allowed(ent), out) ? qtrue : qfalse;
	}
	if (sscanf(botsGoal.string, "%f %f %f", &out[0], &out[1], &out[2]) == 3)
	{
		return qtrue;
	}
	for (i = MAX_CLIENTS; i < level.num_entities && !target; i++)
	{
		gentity_t *e = &g_entities[i];

		if (e->inuse && ((e->scriptName && !Q_stricmp(e->scriptName, botsGoal.string)) || (e->targetname && !Q_stricmp(e->targetname, botsGoal.string))))
		{
			target = e;
		}
	}
	if (!target)
	{
		return qfalse;
	}
	VectorCopy(target->r.absmin, mins);
	VectorCopy(target->r.absmax, maxs);
	VectorCopy(ent->client->ps.origin, feet);
	feet[2] -= FEET;
	for (i = 0; i < 48 && (i < 32 || best == 1e9f); i++)
	{
		static navCorner_t way[256];
		const int          axis = i & 1, far = (i >> 1) & 1, reach = 40 + 4 * i;
		vec3_t             at, place;
		float              length = 0;
		int                k, whole, count;

		at[axis]     = far ? maxs[axis] + 24 + reach * random() : mins[axis] - 24 - reach * random();
		at[1 - axis] = mins[1 - axis] + (maxs[1 - axis] - mins[1 - axis]) * random();
		at[2]        = mins[2];
		if (!Nav_Place(botNav, at, 16, place) || (i < 40 && placeTaken(ent, place)))
		{
			continue;
		}
		count = Nav_Path(botNav, feet, place, Walk_Allowed(ent), way, ARRAY_LEN(way), &whole);
		for (k = 1; k < count; k++)
		{
			length += Distance(way[k - 1].at, way[k].at);
		}
		if (count && whole && length < best)
		{
			best = length;
			VectorCopy(place, out);
		}
	}
	return best < 1e9f ? qtrue : qfalse;
}

static void think(int num, int now)
{
	bot_t     *bot = &bots[num];
	gentity_t *ent = &g_entities[num];
	usercmd_t cmd;
	vec3_t    view;
	char      ignored[MAX_STRING_CHARS];
	int       i;

	// What the server tells a player's screen. Bots have none, but the server drops those who never collect it.
	while (trap_BotGetServerCommand(num, ignored, sizeof(ignored)))
	{
	}
	if (!ent->inuse || !ent->client || ent->client->pers.connected != CON_CONNECTED)
	{
		return;
	}
	Com_Memset(&cmd, 0, sizeof(cmd));
	cmd.serverTime = now;
	cmd.weapon     = ent->client->ps.weapon;

	if (ent->client->ps.pm_type != PM_DEAD)
	{
		bot->deadTime = 0;
	}
	if (ent->client->sess.sessionTeam != TEAM_SPECTATOR && !(ent->client->ps.pm_flags & PMF_LIMBO) && ent->client->ps.pm_type == PM_NORMAL && ent->health > 0 && botNav)
	{
		if (bot->goalSerial != goalSerial && botsGoal.string[0] && now >= bot->retryTime)
		{
			vec3_t goal;

			bot->goalSerial = goalSerial;
			bot->arrived    = qfalse;
			if (findGoal(ent, goal))
			{
				Walk_To(&bot->walk, ent, goal, now);
			}
			else
			{
				bot->goalSerial = 0;
				bot->retryTime  = now + 1000;
				G_Printf("bots: %d finds no way to %s\n", num, botsGoal.string);
			}
		}
		if (bot->walk.going && Walk_Think(&bot->walk, ent, &cmd, now))
		{
			bot->arrived = qtrue;
			if (!Q_stricmp(botsGoal.string, "anywhere"))
			{
				bot->goalSerial = 0;
			}
			if (botsReport.integer)
			{
				G_Printf("bots: %d arrived after %.1f s, stuck %d times\n", num, (now - bot->walk.startTime) / 1000.f, bot->walk.stuck);
			}
		}
		VectorSet(view, 0, bot->walk.yaw, 0);
	}
	else
	{
		VectorCopy(ent->client->ps.viewangles, view);
		if (ent->client->ps.pm_type == PM_DEAD && !(ent->client->ps.pm_flags & PMF_LIMBO))
		{
			if (!bot->deadTime)
			{
				bot->deadTime   = now;
				bot->giveUpTime = 2000 + rand() % 3000;
				bot->goalSerial = 0; // sets out again after the next start
				bot->walk.going = qfalse;
				if (botsReport.integer)
				{
					G_Printf("bots: %d died at %.0f %.0f %.0f, water %d\n", num, ent->client->ps.origin[0], ent->client->ps.origin[1], ent->client->ps.origin[2] - FEET, ent->waterlevel);
				}
			}
			else if (now - bot->deadTime > bot->giveUpTime)
			{
				cmd.upmove = 127;
			}
		}
	}
	if (ent->waterlevel > 1 && !bot->walk.going && ent->health > 0)
	{
		cmd.upmove = 127; // nowhere to go, or the way finder is not ready: up for air
	}
	for (i = 0; i < 3; i++)
	{
		cmd.angles[i] = ANGLE2SHORT(view[i]) - ent->client->ps.delta_angles[i];
	}
	trap_BotUserCommand(num, &cmd);
}

void Bots_Frame(int now)
{
	int i;

	trap_Cvar_Update(&botsCount);
	trap_Cvar_Update(&botsTeam);
	trap_Cvar_Update(&botsGoal);
	trap_Cvar_Update(&botsReport);
	if (botsGoal.modificationCount != goalChanges)
	{
		goalChanges = botsGoal.modificationCount;
		goalSerial++;
	}
	if (!botNav && !building && botsCount.integer > 0 && nextCount >= 0 && now >= nextCount)
	{
		loadMap(); // the first bot was asked for during the game
		nextCount = building ? now : -1;
	}
	if (building && Nav_Ready(building))
	{
		botNav   = building;
		building = NULL;
		G_Printf("bots: way finder ready after %.1f s\n", (trap_Milliseconds() - buildStart) / 1000.f);
	}
	if (botNav)
	{
		if (now >= nextParts)
		{
			watchParts();
			nextParts = now + 250;
		}
		Nav_Work(botNav, 1);
	}
	if (botNav && now >= nextCount) // not before they can find their way: some start in the water
	{
		keepCount();
		nextCount = now + 200;
	}
	for (i = 0; i < level.maxclients; i++)
	{
		if (bots[i].ours)
		{
			think(i, now);
		}
	}
}
