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

static vmCvar_t botsCount, botsTeam, botsSkill, botsClass;

static const char *names[] =
{
	"Archer", "Birch",  "Cole",   "Dorn",  "Ember", "Falk",  "Gale",  "Hawk",  "Iver",   "Juno",  "Kestrel", "Lark",  "Moss",  "Nash",  "Orrin", "Pike",
	"Quill",  "Rowan",  "Slate",  "Thorn", "Umber", "Vale",  "Wren",  "Yarrow", "Alder", "Brook", "Cedar",   "Drake", "Flint", "Heath", "Linden", "Reed"
};

/// The share of a team each class should have, by its number: soldier, medic, engineer, field ops, covert ops.
static const float shares[NUM_PLAYER_CLASSES] = { 0.16f, 0.27f, 0.30f, 0.15f, 0.12f };

void Roster_Init(void)
{
	trap_Cvar_Register(&botsCount, "bots_count", "0", CVAR_ARCHIVE);
	trap_Cvar_Register(&botsTeam, "bots_team", "", 0);
	trap_Cvar_Register(&botsSkill, "bots_skill", "3", CVAR_ARCHIVE);
	trap_Cvar_Register(&botsClass, "bots_class", "", 0);
}

void Roster_Update(void)
{
	trap_Cvar_Update(&botsCount);
	trap_Cvar_Update(&botsTeam);
	trap_Cvar_Update(&botsSkill);
	trap_Cvar_Update(&botsClass);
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

/// A weapon for the class. Most take the ordinary one; the odd ones make a team harder to read.
weapon_t Roster_PickWeapon(gentity_t *ent, int class, team_t team)
{
	const bg_playerclass_t *info = BG_GetPlayerClassInfo(team, class);
	weapon_t               found[MAX_WEAPS_PER_CLASS];
	int                    i, count = 0;

	for (i = 0; i < MAX_WEAPS_PER_CLASS; i++)
	{
		const weapon_t w = info->classPrimaryWeapons[i].weapon;

		// Not yet for bots: what has to be set up first, thrown or steered.
		if (w == WP_NONE || G_IsWeaponDisabled(ent, w) || (GetWeaponTableData(w)->type & (WEAPON_TYPE_MORTAR | WEAPON_TYPE_MG | WEAPON_TYPE_PANZER | WEAPON_TYPE_BEAM)))
		{
			continue;
		}
		found[count++] = w;
	}
	if (!count)
	{
		return info->classPrimaryWeapons[0].weapon;
	}
	return found[random() < 0.7f ? 0 : rand() % count];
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
	bots[num].level = pickLevel();

	ent = &g_entities[num];
	if (botsTeam.string[0])
	{
		team = !Q_stricmp(botsTeam.string, "axis") ? TEAM_AXIS : TEAM_ALLIES;
	}
	else
	{
		team = TeamCount(-1, TEAM_AXIS) < TeamCount(-1, TEAM_ALLIES) ? TEAM_AXIS : TEAM_ALLIES;
	}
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
