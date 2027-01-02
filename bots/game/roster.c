/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file roster.c
 * @brief How many bots there are, on which side, and as what: each takes the class its side lacks most.
 */
#include "../../admins/relay.h"
#include "bots.h"

// In the game's g_cmds.c, without a header.
qboolean G_IsClassFull(gentity_t *ent, int playerType, team_t team);

#define HELD_UP 300000 // ms
#define LEVEL_KEY "bots_level" // in a bot's userinfo, which outlives the map

static vmCvar_t botsCount, botsTeam, botsSkill, botsClass, botsWeapon;

static const char *names[] =
{
	"Archer", "Birch",  "Cole",   "Dorn",  "Ember", "Falk",  "Gale",  "Hawk",  "Iver",   "Juno",  "Kestrel", "Lark",  "Moss",  "Nash",  "Orrin", "Pike",
	"Quill",  "Rowan",  "Slate",  "Thorn", "Umber", "Vale",  "Wren",  "Yarrow", "Alder", "Brook", "Cedar",   "Drake", "Flint", "Heath", "Linden", "Reed"
};

/// The share of a team each class should have, by its number: soldier, medic, engineer, field ops, covert ops.
static const float shares[NUM_PLAYER_CLASSES] = { 0.14f, 0.27f, 0.25f, 0.22f, 0.12f };

void Roster_Init(void)
{
	trap_Cvar_Register(&botsCount, "bots_count", "0", CVAR_ARCHIVE);
	trap_Cvar_Register(&botsTeam, "bots_team", "", 0);
	trap_Cvar_Register(&botsSkill, "bots_skill", "3", CVAR_ARCHIVE);
	trap_Cvar_Register(&botsClass, "bots_class", "", 0);
	trap_Cvar_Register(&botsWeapon, "bots_weapon", "", 0); // for tests: the game's numbers for one weapon, or for one of each side
}

void Roster_Update(void)
{
	trap_Cvar_Update(&botsCount);
	trap_Cvar_Update(&botsTeam);
	trap_Cvar_Update(&botsSkill);
	trap_Cvar_Update(&botsClass);
	trap_Cvar_Update(&botsWeapon);
}

int Roster_Wanted(void)
{
	return botsCount.integer;
}

/// bots_skill is one level, or two for a mix: "2 4".
static int pickLevel(void)
{
	int low = 3, high;

	high = sscanf(botsSkill.string, "%d %d", &low, &high) == 2 ? high : low;
	low  = MAX(1, MIN(SKILLS, low));
	high = MAX(low, MIN(SKILLS, high));
	return low + rand() % (high - low + 1);
}

/// The level of a new bot. Every second one makes up for the one before it, so that neither side gets all the good ones.
static int levelFor(team_t team)
{
	int i, count[2] = { 0, 0 }, sum[2] = { 0, 0 }, low = 3, high;
	const int own = team == TEAM_ALLIES ? 1 : 0;

	for (i = 0; i < level.maxclients; i++)
	{
		if (bots[i].ours && g_entities[i].client && (g_entities[i].client->sess.sessionTeam == TEAM_AXIS || g_entities[i].client->sess.sessionTeam == TEAM_ALLIES))
		{
			const int side = g_entities[i].client->sess.sessionTeam == TEAM_ALLIES ? 1 : 0;

			count[side]++;
			sum[side] += bots[i].level;
		}
	}
	if (count[own] >= count[1 - own])
	{
		return pickLevel();
	}
	high = sscanf(botsSkill.string, "%d %d", &low, &high) == 2 ? high : low;
	low  = MAX(1, MIN(SKILLS, low));
	return MAX(low, MIN(MAX(low, MIN(SKILLS, high)), sum[1 - own] - sum[own]));
}

int Roster_Level(int clientNum)
{
	char      userinfo[MAX_INFO_STRING];
	const int kept = (trap_GetUserinfo(clientNum, userinfo, sizeof(userinfo)), Q_atoi(Info_ValueForKey(userinfo, LEVEL_KEY)));

	return kept >= 1 && kept <= SKILLS ? kept : pickLevel();
}

int Roster_LackingClass(gentity_t *ent, team_t team)
{
	int   counts[NUM_PLAYER_CLASSES] = { 0 };
	int   i, total = 1, best = PC_ENGINEER;
	float most = -1e9f;

	for (i = 0; i < NUM_PLAYER_CLASSES; i++)
	{
		if (!Q_stricmp(botsClass.string, BG_ClassnameForNumber(i)))
		{
			return i;
		}
	}
	for (i = 0; i < level.numConnectedClients; i++)
	{
		const gclient_t *client = &level.clients[level.sortedClients[i]];

		if (client->sess.sessionTeam == team && client != ent->client)
		{
			counts[Com_Clamp(0, NUM_PLAYER_CLASSES - 1, client->sess.latchPlayerType)]++;
			total++;
		}
	}
	for (i = 0; i < NUM_PLAYER_CLASSES; i++)
	{
		const float lack = shares[i] * total - counts[i];

		if (lack > most && !G_IsClassFull(ent, i, team))
		{
			most = lack;
			best = i;
		}
	}
	return best;
}

/// Nobody else on this side carries it: one of each heavy weapon is enough.
static qboolean isSpare(const gentity_t *ent, team_t team, weapon_t weapon)
{
	int i;

	for (i = 0; i < level.numConnectedClients; i++)
	{
		const gclient_t *client = &level.clients[level.sortedClients[i]];

		if (client != ent->client && client->sess.sessionTeam == team && client->sess.latchPlayerType == PC_SOLDIER && client->sess.latchPlayerWeapon == weapon)
		{
			return qfalse;
		}
	}
	return qtrue;
}

/// An engineer of this side has the rifle that fires grenades.
static qboolean carriesRifle(const gentity_t *ent, team_t team)
{
	int i;

	for (i = 0; i < level.numConnectedClients; i++)
	{
		const gclient_t *client = &level.clients[level.sortedClients[i]];

		if (client != ent->client && client->sess.sessionTeam == team && client->sess.latchPlayerType == PC_ENGINEER && GetWeaponTableData(GetWeaponTableData(client->sess.latchPlayerWeapon)->weapAlts)->type & WEAPON_TYPE_RIFLENADE)
		{
			return qtrue;
		}
	}
	return qfalse;
}

/// It attacks, and has not won after a time in which quick attacks do.
static qboolean isHeldUp(team_t team)
{
	return Team_MustAttack(team) && level.time - level.startTime > HELD_UP && !Plan_Undoes(team, UNDO_MORTAR) ? qtrue : qfalse;
}

/// A weapon for the class. Most take the ordinary one; the odd ones make a team harder to read.
weapon_t Roster_PickWeapon(gentity_t *ent, int class, team_t team)
{
	const bg_playerclass_t *info = BG_GetPlayerClassInfo(team, class);
	weapon_t               found[MAX_WEAPS_PER_CLASS];
	int                    i, count = 0, asked[2] = { WP_NONE, WP_NONE };

	sscanf(botsWeapon.string, "%d %d", &asked[0], &asked[1]);
	for (i = 0; i < MAX_WEAPS_PER_CLASS; i++)
	{
		const weapon_t w = info->classPrimaryWeapons[i].weapon;

		if (w != WP_NONE && (w == asked[0] || w == asked[1]))
		{
			return w;
		}

		const qboolean heavy = GetWeaponTableData(w)->type & (WEAPON_TYPE_MG | WEAPON_TYPE_PANZER | WEAPON_TYPE_BEAM | WEAPON_TYPE_MORTAR) ? qtrue : qfalse;

		if (w == WP_NONE || G_IsWeaponDisabled(ent, w) || (heavy && !isSpare(ent, team, w)))
		{
			continue;
		}
		if (GetWeaponTableData(w)->type & Plan_Weapon(class, team))
		{
			return w;
		}
		if (GetWeaponTableData(w)->type & WEAPON_TYPE_MORTAR)
		{
			if (class == PC_SOLDIER && isHeldUp(team))
			{
				return w; // from far behind it reaches those who sit and wait for the others
			}
			if (Team_MustAttack(team) && !Plan_Undoes(team, UNDO_MORTAR))
			{
				continue; // while it goes fast, nobody is missed in front
			}
		}
		found[count++] = w;
	}
	if (!count)
	{
		return info->classPrimaryWeapons[0].weapon;
	}
	if (class == PC_ENGINEER && count > 1)
	{
		return found[carriesRifle(ent, team) ? 0 : 1]; // one rifle with grenades a side, the others have more use for a submachine gun
	}
	// On the way to something a heavy weapon is a burden; who waits for the others makes more of it.
	return found[random() < (class == PC_SOLDIER ? (Team_MustAttack(team) ? 0.6f : 0.4f) : class == PC_COVERTOPS ? 0.45f : 0.7f) ? 0 : rand() % count];
}

void Roster_Rethink(gentity_t *ent)
{
	const team_t team  = ent->client->sess.sessionTeam;
	const int    class = botsClass.string[0] ? -1 : Team_NeededClass(ent, team);

	if (class < 0 || class == ent->client->sess.latchPlayerType || G_IsClassFull(ent, class, team))
	{
		if ((ent->client->sess.latchPlayerType == PC_SOLDIER && isHeldUp(team)) || Plan_Weapon(ent->client->sess.latchPlayerType, team))
		{
			ent->client->sess.latchPlayerWeapon = Roster_PickWeapon(ent, ent->client->sess.latchPlayerType, team); // the mortar, unless somebody has it
		}
		return;
	}
	ent->client->sess.latchPlayerType    = class;
	ent->client->sess.latchPlayerWeapon  = Roster_PickWeapon(ent, class, team);
	ent->client->sess.latchPlayerWeapon2 = BG_GetPlayerClassInfo(team, class)->classSecondaryWeapons[0].weapon;
	if (trap_Cvar_VariableIntegerValue("bots_report"))
	{
		G_Printf("bots: %d comes back as %s\n", (int)(ent - g_entities), BG_ClassnameForNumber(class));
	}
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
	team_t     team;
	int        i, first = rand() % ARRAY_LEN(names), num = trap_BotAllocateClient(0);

	if (num < 0)
	{
		return;
	}
	for (i = 0; i < ARRAY_LEN(names) && !name; i++)
	{
		const char *next = names[(first + i) % ARRAY_LEN(names)];

		name = nameTaken(next) ? NULL : next;
	}
	Info_SetValueForKey(userinfo, "name", name ? name : va("Bot %d", num));
	Info_SetValueForKey(userinfo, "rate", "25000");
	Info_SetValueForKey(userinfo, "snaps", "20");
	Info_SetValueForKey(userinfo, "ip", "bot");
	if (botsTeam.string[0])
	{
		team = !Q_stricmp(botsTeam.string, "axis") ? TEAM_AXIS : TEAM_ALLIES;
	}
	else
	{
		team = TeamCount(-1, TEAM_AXIS) < TeamCount(-1, TEAM_ALLIES) ? TEAM_AXIS : TEAM_ALLIES;
	}
	Info_SetValueForKey(userinfo, LEVEL_KEY, va("%d", levelFor(team)));
	trap_SetUserinfo(num, userinfo);
	reason = ClientConnect(num, qtrue, qtrue);
	if (reason)
	{
		G_Printf("bots: could not add one: %s\n", reason);
		trap_DropClient(num, "disconnected", 0);
		return;
	}
	Bots_ClientConnected(num, qtrue);
	Relay_Player(num); // the server's program hears of everyone

	ent = &g_entities[num];
	i                                 = Roster_LackingClass(ent, team);
	ent->client->sess.latchPlayerType = i;
	SetTeam(ent, team == TEAM_AXIS ? "red" : "blue", qtrue, Roster_PickWeapon(ent, i, team), BG_GetPlayerClassInfo(team, i)->classSecondaryWeapons[0].weapon, qtrue);
	G_Printf("bots: %d is %s, level %d, %s, %s\n", num, ent->client->pers.netname, bots[num].level, team == TEAM_AXIS ? "axis" : "allies", BG_ClassnameForNumber(i));
}

void Roster_Keep(void)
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
