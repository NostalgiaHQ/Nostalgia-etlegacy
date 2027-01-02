/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file bots.c
 * @brief Keeps the way finder in step with the map, and gives each bot its turn.
 */
#include "bots.h"

#define HEARS_FALL 1800.f // a medic this near looks at once whether to help who fell

nav_t *botNav;

bot_t bots[MAX_CLIENTS];

static nav_t    *building;      // the way finder while it is worked out beside the game
static int      buildStart, nextCount, nextParts, goalSerial;
static int      goalChanges = -1;
static vmCvar_t botsGoal, botsReport, botsPeace;

/// The mesh of this map from an earlier round. It is worked out again when there is none, or the map has changed.
static void loadSquares(nav_t *nav)
{
	fileHandle_t file;
	const int    size = trap_FS_FOpenFile(va("bots/%s.nav", level.rawmapname), &file, FS_READ);
	void         *data;

	if (size <= 0)
	{
		return;
	}
	data = malloc(size);
	if (data)
	{
		trap_FS_Read(data, size, file);
		Nav_Load(nav, data, size);
		free(data);
	}
	trap_FS_FCloseFile(file);
}

static void saveSquares(nav_t *nav)
{
	fileHandle_t file;
	size_t       size;
	void         *data;

	if (!nav || !Nav_Ready(nav) || !Nav_Unsaved(nav))
	{
		return;
	}
	data = Nav_Save(nav, &size);
	if (data && trap_FS_FOpenFile(va("bots/%s.nav", level.rawmapname), &file, FS_WRITE) >= 0)
	{
		trap_FS_Write(data, (int)size, file);
		trap_FS_FCloseFile(file);
	}
	free(data);
}

static void loadMap(void)
{
	char         why[128] = "";
	fileHandle_t file;
	void         *data;
	int          size;

	size = trap_FS_FOpenFile(va("maps/%s.bsp", level.rawmapname), &file, FS_READ);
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
	loadSquares(building);
	Nav_Start(building);
}

void Bots_Init(void)
{
	Com_Memset(bots, 0, sizeof(bots));
	Leap_Reset();
	Team_Reset();
	Plan_Load();
	Aims_Reset();
	Shun_Reset();
	Call_Reset();
	nextCount = level.time + 1000; // the map opens its starting places in its first moments
	nextParts = 0;
	Roster_Init();
	trap_Cvar_Register(&botsGoal, "bots_goal", "", 0);
	trap_Cvar_Register(&botsReport, "bots_report", "0", 0);
	trap_Cvar_Register(&botsPeace, "bots_peace", "0", 0);
	if (Roster_Wanted() > 0)
	{
		loadMap();
	}
}

void Bots_Shutdown(void)
{
	saveSquares(botNav);
	Nav_Free(botNav);
	Nav_Free(building);
	botNav = building = NULL;
}

void Bots_ClientConnected(int clientNum, qboolean isBot)
{
	Com_Memset(&bots[clientNum], 0, sizeof(bots[clientNum]));
	bots[clientNum].ours  = isBot;
	bots[clientNum].level = isBot ? Roster_Level(clientNum) : 3;
	bots[clientNum].enemy = -1;
}

void Bots_ClientGone(int clientNum)
{
	bots[clientNum].ours = qfalse;
}

/// Tells the way finder which walls stand, what has been built, and where things have moved to.
static void watchParts(void)
{
	static qboolean solid[MAX_MODELS];
	static vec3_t   origin[MAX_MODELS], angles[MAX_MODELS];
	static int      anglesOf;
	int             i, models = 0;

	Com_Memset(solid, 0, sizeof(solid));
	if (anglesOf != level.startTime)
	{
		anglesOf = level.startTime; // another match
		Com_Memset(angles, 0, sizeof(angles));
	}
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
		if (ent->s.apos.trType == TR_STATIONARY)
		{
			VectorCopy(ent->r.currentAngles, angles[model]); // a fan that never stops counts as it stood before
		}
	}
	for (i = 1; i <= MAX(models, 255) && i < MAX_MODELS; i++)
	{
		Nav_SetModel(botNav, i, solid[i], origin[i], angles[i]);
	}
}

void Bots_Command(int clientNum)
{
	char word[MAX_TOKEN_CHARS];
	int  i;

	trap_Argv(0, word, sizeof(word));
	if (Q_stricmp(word, "vsay_team") && Q_stricmp(word, "vsay") && Q_stricmp(word, "vsay_buddy"))
	{
		return;
	}
	// The line's name comes after a few numbers.
	for (i = 1; i < trap_Argc() && i < 48; i++)
	{
		trap_Argv(i, word, sizeof(word));
		if (Call_Heard(&g_entities[clientNum], word, level.time))
		{
			return;
		}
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
	const navWalker_t who = { Walk_Allowed(ent), 0, 0 };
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
		int                whole, count;

		at[axis]     = far ? maxs[axis] + 24 + reach * random() : mins[axis] - 24 - reach * random();
		at[1 - axis] = mins[1 - axis] + (maxs[1 - axis] - mins[1 - axis]) * random();
		at[2]        = mins[2];
		if (!Nav_Place(botNav, at, 16, place) || (i < 40 && placeTaken(ent, place)))
		{
			continue;
		}
		count = Nav_Path(botNav, feet, place, &who, way, ARRAY_LEN(way), &whole, &length);
		if (count && whole && length < best)
		{
			best = length;
			VectorCopy(place, out);
		}
	}
	return best < 1e9f ? qtrue : qfalse;
}

/// Sets out for what it wants to do, and looks for something else when that is done or no longer worth it.
static void followTask(bot_t *bot, gentity_t *ent, int now)
{
	const vec3_t before = { bot->task.at[0], bot->task.at[1], bot->task.at[2] };
	const doing_t kind  = bot->task.kind;

	if (bot->walk.leap.going || (now < bot->thinkTime && Task_Holds(bot, ent) && now < bot->task.until))
	{
		return;
	}
	bot->thinkTime = now + 1200 + rand() % 800; // comrades fall, walls too: looks again every now and then
	if (!Task_Holds(bot, ent))
	{
		bot->task.kind = DO_NOTHING;
	}
	if (!Task_Choose(bot, ent, now))
	{
		return;
	}
	if (bot->task.kind != kind || Distance(before, bot->task.at) > 24)
	{
		// Each by its own way, unless every second counts.
		bot->walk.who.spread = bot->task.kind == DO_DEFUSE || bot->task.kind == DO_REVIVE || bot->task.kind == DO_BRING || bot->task.kind == DO_RETURN ? 0 : Skill_Get(bot->level)->roam;
		if (bot->attacks && Team_Main(ent->client->sess.sessionTeam) && Team_Main(ent->client->sess.sessionTeam)->ent == bot->task.ent && bot->walk.who.spread > 0)
		{
			bot->walk.who.taste  = Team_Way(bot, ent);
			bot->walk.who.spread = 0.25f; // what parts the groups is Team_Trodden
		}
		Walk_To(&bot->walk, ent, bot->task.at, now);
		bot->arrived = qfalse;
	}
	if (bot->task.kind != kind && botsReport.integer && bot->task.kind == DO_MAN)
	{
		const float *gun = g_entities[bot->task.ent].r.currentOrigin;

		G_Printf("bots: %d did man, the gun at %.0f %.0f, %.0f away, worth %.0f, up for %d ms\n", (int)(ent - g_entities), gun[0], gun[1], Distance(gun, ent->client->ps.origin), bot->task.value, now - ent->client->pers.lastSpawnTime);
	}
	else if (bot->task.kind != kind && botsReport.integer)
	{
		G_Printf("bots: %d did %s, %s\n", (int)(ent - g_entities), Task_Name(bot->task.kind), bot->task.ent >= MAX_CLIENTS && g_entities[bot->task.ent].track ? g_entities[bot->task.ent].track : "");
	}
}

/// Calls for what it needs, as people do: not often, and only when somebody could come.
static void sayNeeds(const bot_t *bot, gentity_t *ent, int now)
{
	const skill_t  *skill = Skill_Get(bot->level);
	const weapon_t weapon = ent->client->ps.weapon;

	if (random() > 0.25f + 0.4f * skill->team)
	{
		return;
	}
	if (ent->health < ent->client->ps.stats[STAT_MAX_HEALTH] * 0.4f && ent->client->sess.playerType != PC_MEDIC && G_CountTeamMedics(ent->client->sess.sessionTeam, qtrue) > 0)
	{
		Call_Out(ent, "Medic", now);
	}
	else if (GetWeaponTableData(weapon)->useClip && GetWeaponTableData(weapon)->type & (WEAPON_TYPE_SMG | WEAPON_TYPE_RIFLE) && Fight_Ammo(ent, weapon) < GetWeaponTableData(weapon)->maxClip / 2
	         && ent->client->sess.playerType != PC_FIELDOPS)
	{
		Call_Out(ent, "NeedAmmo", now);
	}
}

/// At the end of its way it pushes against something: lets go for a while, and looks for another place.
static void letGo(bot_t *bot, const gentity_t *ent, usercmd_t *cmd, int now)
{
	const float *v = ent->client->ps.velocity;

	if (now < bot->restUntil)
	{
		cmd->forwardmove = cmd->rightmove = 0;
		return;
	}
	if (bot->walk.going || (!cmd->forwardmove && !cmd->rightmove) || Square(v[0]) + Square(v[1]) > Square(20))
	{
		bot->pressSince = now;
	}
	else if (now - bot->pressSince > 2500)
	{
		bot->restUntil  = now + 2500;
		bot->pressSince = now;
		bot->task.kind  = DO_NOTHING;
		bot->thinkTime  = 0;
	}
}

/// Tells why one stands about for long, for the report.
static void tellStill(bot_t *bot, const gentity_t *ent, const usercmd_t *cmd, qboolean busy, qboolean waits, int now)
{
	const walk_t *w = &bot->walk;

	if (Distance(ent->client->ps.origin, bot->stillAt) > 60 || !bot->stillSince)
	{
		VectorCopy(ent->client->ps.origin, bot->stillAt);
		bot->stillSince = now;
	}
	else if (now - bot->stillSince > 12000)
	{
		bot->stillSince = now;
		G_Printf("bots: %d stands at %.0f %.0f %.0f: %s %s, going %d, arrived %d, way %d of %d whole %d, leap %d, tries %d, waits %d, busy %d, enemy %d, keys %d %d %d, weapon %d\n", (int)(ent - g_entities), ent->client->ps.origin[0],
		         ent->client->ps.origin[1], ent->client->ps.origin[2] - FEET, Task_Name(bot->task.kind), bot->task.ent >= MAX_CLIENTS && g_entities[bot->task.ent].track ? g_entities[bot->task.ent].track : "", w->going, bot->arrived, w->next, w->count,
		         w->whole, w->leap.going, w->tries, waits, busy, bot->enemy, cmd->forwardmove, cmd->rightmove, cmd->upmove, ent->client->ps.weapon);
	}
}

/// Somebody fell: the medics nearby think again at once, not when they next would have.
static void wakeMedics(const gentity_t *fallen)
{
	int i;

	for (i = 0; i < level.maxclients; i++)
	{
		if (bots[i].ours && bots[i].alive && bots[i].task.kind != DO_REVIVE && g_entities[i].client->sess.playerType == PC_MEDIC && g_entities[i].client->sess.sessionTeam == fallen->client->sess.sessionTeam
		    && Distance(g_entities[i].client->ps.origin, fallen->client->ps.origin) < HEARS_FALL)
		{
			bots[i].thinkTime = 0;
		}
	}
}

static void think(int num, int now)
{
	bot_t     *bot = &bots[num];
	gentity_t *ent = &g_entities[num];
	usercmd_t cmd;
	vec3_t    view;
	qboolean  fighting = qfalse, early = qfalse, waits, presses;
	int       busy = 0; // with: 1 the binoculars, 2 a heavy weapon, 3 a satchel, 4 a grenade, 5 a machine gun of the map, 6 getting away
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
		const skill_t *skill = Skill_Get(bot->level);

		if (!bot->alive)
		{
			// Just started: it looks where the map tells it to.
			bot->alive         = qtrue;
			bot->look.yaw      = bot->look.wantYaw = ent->client->ps.viewangles[YAW];
			bot->look.pitch    = bot->look.wantPitch = 0;
			bot->lastHealth    = ent->health;
			bot->walk.who.taste = rand();
			Com_Memset(bot->sight, 0, sizeof(bot->sight));
			Com_Memset(&bot->task, 0, sizeof(bot->task));
			Com_Memset(&bot->toss, 0, sizeof(bot->toss));
			Com_Memset(&bot->heavy, 0, sizeof(bot->heavy));
			Com_Memset(&bot->spot, 0, sizeof(bot->spot));
			bot->walk.going      = qfalse;
			bot->walk.leap.going = qfalse; // it may have died in the air: it would hang there for ever
			bot->thinkTime       = 0;
			bot->stillSince      = 0;
			bot->enemy      = -1;
		}
		if (!botsPeace.integer)
		{
			See_Think(bot, ent, now);
		}
		presses    = Act_Presses(bot, ent);
		cmd.weapon = Fight_ToRun(bot, ent, now);
		fighting   = !presses && Fight_Think(bot, ent, &cmd, now) ? qtrue : qfalse;
		if (!presses && !botsPeace.integer && bot->task.kind != DO_REVIVE && !Mount_Mans(ent))
		{
			busy = Spot_Think(bot, ent, &cmd, now) ? 1 : Heavy_Think(bot, ent, &cmd, now) ? 2 : Satchel_Think(bot, ent, &cmd, now) ? 3 : Throw_Think(bot, ent, &cmd, now) ? 4 : 0;
		}
		if (Mount_Think(bot, ent, fighting, &cmd, now))
		{
			busy = 5;
		}
		Look_Turn(&bot->look, skill, (level.time - level.previousTime) / 1000.f);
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
				G_Printf("bots: %d finds no way to %s from %.0f %.0f %.0f, water %d\n", num, botsGoal.string, ent->client->ps.origin[0], ent->client->ps.origin[1], ent->client->ps.origin[2] - FEET, ent->waterlevel);
			}
		}
		if (!botsGoal.string[0])
		{
			followTask(bot, ent, now);
			early = !fighting && !busy && bot->walk.going && Act_Early(bot, ent) ? qtrue : qfalse;
		}
		if (!botsPeace.integer && Throw_Flee(bot, ent, &cmd, now))
		{
			busy = 6;
			if (Mount_Mans(ent) && !(ent->client->buttons & BUTTON_ACTIVATE))
			{
				cmd.buttons |= BUTTON_ACTIVATE; // lets go of the gun first
			}
		}
		else if (busy)
		{
			// Stands still to throw, unless it is on its way through the air.
			bot->walk.movedTime = bot->walk.checkTime = now;
			VectorCopy(ent->client->ps.origin, bot->walk.checkAt);
		}
		if (now >= bot->sayTime)
		{
			bot->sayTime = now + 700 + rand() % 700;
			sayNeeds(bot, ent, now);
		}
		waits = !fighting && !busy && !early && !botsGoal.string[0] && !bot->walk.leap.going && (Team_Waits(bot, ent) || Plan_Waits(bot, ent, now) || Heavy_Waits(bot, ent, now)) ? qtrue : qfalse;
		if (waits)
		{
			// Down, and an eye on where it is about to go.
			cmd.upmove           = -127;
			bot->walk.movedTime  = bot->walk.checkTime = now;
			VectorCopy(ent->client->ps.origin, bot->walk.checkAt);
		}
		if (bot->walk.going && !early && !busy && !waits && Walk_Think(bot, ent, fighting, &cmd, now))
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
		if (!busy && fighting && !bot->walk.going)
		{
			vec3_t dir = { 0, 0, 0 };

			Fight_Dodge(bot, ent, dir, now);
			Walk_Press(bot->look.yaw, dir, 1, &cmd);
		}
		else if (!busy && !fighting && (early || !bot->walk.going) && !botsGoal.string[0])
		{
			Act_Think(bot, ent, &cmd, now);
			letGo(bot, ent, &cmd, now);
		}
		if (bot->task.kind != DO_MINE)
		{
			Shun_Guard(ent, &bot->walk, bot->look.yaw, &cmd);
		}
		Fight_Count(bot, ent, &cmd, presses, busy);
		if (botsReport.integer)
		{
			tellStill(bot, ent, &cmd, busy, waits, now);
		}
		VectorSet(view, bot->look.pitch, bot->look.yaw, 0);
	}
	else
	{
		VectorCopy(ent->client->ps.viewangles, view);
		bot->alive = qfalse;
		if (ent->client->ps.pm_type == PM_DEAD && !(ent->client->ps.pm_flags & PMF_LIMBO))
		{
			if (!bot->deadTime)
			{
				bot->deadTime   = now;
				bot->giveUpTime = 600 + rand() % 2200; // before the wave
				Roster_Rethink(ent);
				Shun_Fell(ent, now);
				wakeMedics(ent);
				bot->goalSerial = 0; // sets out again after the next start
				bot->walk.going = qfalse;
				if (botsReport.integer)
				{
					G_Printf("bots: %d died at %.0f %.0f %.0f, water %d\n", num, ent->client->ps.origin[0], ent->client->ps.origin[1], ent->client->ps.origin[2] - FEET, ent->waterlevel);
				}
			}
			else if (now - bot->deadTime > 1500 && Team_Wave(ent->client->sess.sessionTeam) < (Task_Awaited(num) ? 400 : bot->giveUpTime))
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
	if (ent->client->ps.pm_flags & PMF_RESPAWNED)
	{
		// The game lets nobody shoot, jump or change weapons after a start before he asks for the weapon he holds, hands off
		// the trigger. Whoever asks for another one at once would stay like that for good.
		cmd.weapon    = ent->client->ps.weapon;
		cmd.buttons  &= ~BUTTON_ATTACK;
		cmd.wbuttons &= ~WBUTTON_RELOAD;
	}
	trap_BotUserCommand(num, &cmd);
}

void Bots_Frame(int now)
{
	int i;

	Roster_Update();
	trap_Cvar_Update(&botsGoal);
	trap_Cvar_Update(&botsReport);
	trap_Cvar_Update(&botsPeace);
	if (botsGoal.modificationCount != goalChanges)
	{
		goalChanges = botsGoal.modificationCount;
		goalSerial++;
	}
	if (!botNav && !building && Roster_Wanted() > 0 && nextCount >= 0 && now >= nextCount)
	{
		loadMap(); // the first bot was asked for during the game
		nextCount = building ? now : -1;
	}
	if (building)
	{
		Nav_Work(building, 1000);
	}
	if (building && Nav_Ready(building))
	{
		botNav   = building;
		building = NULL;
		saveSquares(botNav); // now as well as at the end: a server may be stopped at any time
		G_Printf("bots: way finder ready after %.1f s\n", (trap_Milliseconds() - buildStart) / 1000.f);
	}
	if (botNav)
	{
		if (now >= nextParts)
		{
			watchParts();
			Leap_Reopen(now);
			nextParts = now + 250;
		}
		Nav_Work(botNav, 16);
	}
	if (botNav && now >= nextCount) // not before they can find their way: some start in the water
	{
		Roster_Keep();
		nextCount = now + 200;
	}
	See_Listen(now);
	Aims_Update(now);
	Shun_Update(now);
	Call_Update(now);
	Team_Update(now);
	for (i = 0; i < level.maxclients; i++)
	{
		if (bots[i].ours)
		{
			think(i, now);
		}
	}
}
