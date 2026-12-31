/*
 * Nostalgia: a server's admins, for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file relay.c
 * @brief The program that runs this server keeps its admins and its bans, and decides who may do what: the game only
 * tells it who is here and what they ask, on the console, and carries out what it says. Our builds of ioquake3 and of
 * OpenArena's game have the same (g_relay.c).
 *
 * It starts the server with a secret in nostalgia_relay, and each line for it starts with that secret, so no name and no
 * chat can pass for one. Without the secret nothing here does anything.
 *
 *   <secret> player <slot> <bot> "<browser's key>" "<game's key>" "<name>"   joined, or changed their name
 *   <secret> begin <slot>                                                    is in the game, also on each new map
 *   <secret> leave <slot>
 *   <secret> said <slot> <command>                                           "admin <code>" or "oa_...", as they sent it
 */
#include "relay.h"

#define RELAY_TEXT 200

static char relaySecret[64];

void Relay_Init(void)
{
	trap_Cvar_VariableStringBuffer("nostalgia_relay", relaySecret, sizeof(relaySecret));
}

/**
 * @brief On one line, in one pair of quotes
 */
static void Relay_Plain(const char *in, char *out, int size)
{
	int i;

	for (i = 0; in[i] && i < size - 1; i++)
	{
		out[i] = (in[i] < ' ' || in[i] > '~' || in[i] == '"') ? '?' : in[i];
	}
	out[i] = 0;
}

void Relay_Player(int clientNum)
{
	gentity_t *ent = &g_entities[clientNum];
	char      userinfo[MAX_INFO_STRING], browser[64], key[64], bare[MAX_NETNAME], name[MAX_NETNAME];

	if (!relaySecret[0] || !ent->client || ent->client->pers.connected == CON_DISCONNECTED)
	{
		return;
	}
	trap_GetUserinfo(clientNum, userinfo, sizeof(userinfo));
	Relay_Plain(Info_ValueForKey(userinfo, "_oa"), browser, sizeof(browser));
	Relay_Plain(Info_ValueForKey(userinfo, "cl_guid"), key, sizeof(key));
	// Without its colours: this is how the program writes of them.
	Q_strncpyz(bare, ent->client->pers.netname, sizeof(bare));
	Q_CleanStr(bare);
	Relay_Plain(bare, name, sizeof(name));
	G_Printf("%s player %i %i \"%s\" \"%s\" \"%s\"\n", relaySecret, clientNum, (ent->r.svFlags & SVF_BOT) ? 1 : 0, browser, key, name);
}

void Relay_Begin(int clientNum)
{
	if (relaySecret[0])
	{
		G_Printf("%s begin %i\n", relaySecret, clientNum);
	}
}

void Relay_Leave(int clientNum)
{
	if (relaySecret[0])
	{
		G_Printf("%s leave %i\n", relaySecret, clientNum);
	}
}

/**
 * @brief Passes a player's command on when it is for the admins' program. In the chat it is "/admin <code>", which nobody
 * else sees then.
 */
qboolean Relay_Command(int clientNum)
{
	char cmd[MAX_TOKEN_CHARS], text[RELAY_TEXT];
	int  skip = 0;

	if (!relaySecret[0])
	{
		return qfalse;
	}
	trap_Argv(0, cmd, sizeof(cmd));
	if (!Q_stricmpn(cmd, "say", 3))
	{
		Relay_Plain(ConcatArgs(1), text, sizeof(text));
		if (Q_stricmpn(text, "/admin", 6) || (text[6] && text[6] != ' '))
		{
			return qfalse;
		}
		skip = 1;
	}
	else if (!Q_stricmp(cmd, "admin") || !Q_stricmpn(cmd, "oa_", 3))
	{
		Relay_Plain(ConcatArgs(0), text, sizeof(text));
	}
	else
	{
		return qfalse;
	}
	G_Printf("%s said %i %s\n", relaySecret, clientNum, text + skip);
	return qtrue;
}

/**
 * @brief The player in the slot a console command names, or NULL when nobody is there
 */
static gentity_t *Relay_Target(int arg)
{
	char text[MAX_TOKEN_CHARS];
	int  slot;

	trap_Argv(arg, text, sizeof(text));
	slot = Q_atoi(text);
	if (text[0] < '0' || text[0] > '9' || slot >= level.maxclients || level.clients[slot].pers.connected == CON_DISCONNECTED)
	{
		return NULL;
	}
	return &g_entities[slot];
}

/**
 * @brief As the game's own forceteam, which looks for somebody with the slot's number for a name first: to another side,
 * with the same weapons or that side's equal to them
 */
static void Relay_Team(gentity_t *ent, const char *team)
{
	const clientSession_t *sess = &ent->client->sess;
	int                   first = 0, second = 0;

	if (sess->sessionTeam != TEAM_SPECTATOR)
	{
		first  = GetWeaponTableData(sess->playerWeapon)->weapEquiv;
		second = GetWeaponTableData(sess->playerWeapon2)->weapEquiv;
		first  = first ? first : sess->playerWeapon;
		second = second ? second : sess->playerWeapon2;
	}
	SetTeam(ent, team, qtrue, first, second, qtrue);
}

/**
 * @brief The game's own vote on a map, with the asker's yes: "oa_vote map <map> <slot>", because the game reads what the
 * vote is on from the command itself. For as long as that takes they pass for a referee, who may ask while they watch,
 * more often than others, and on a server without votes.
 */
static void Relay_Vote(void)
{
	gentity_t *ent = Relay_Target(3);
	int       before;

	if (!ent)
	{
		return;
	}
	before                     = ent->client->sess.referee;
	ent->client->sess.referee = 1;
	Cmd_CallVote_f(ent, 0, qfalse);
	ent->client->sess.referee = before;
}

/**
 * @brief The program's commands, on the server's console:
 *   oa_send <slot> "<line>"    a line for the player's page. A game outside a page would not know it, so it gets none
 *   oa_tell <slot> "<text>"    text in the middle of the player's picture
 *   oa_news "<text>"           a line among the news for everyone, as the game tells who joined
 *   oa_drop <slot> "<reason>"  off the server, without a ban on their address
 *   oa_team <slot> <team>
 *   oa_slay <slot>
 *   oa_vote map <map> <slot>
 */
qboolean Relay_Console(void)
{
	gentity_t *ent;
	char      cmd[MAX_TOKEN_CHARS], text[MAX_TOKEN_CHARS];

	trap_Argv(0, cmd, sizeof(cmd));
	if (!relaySecret[0] || Q_stricmpn(cmd, "oa_", 3))
	{
		return qfalse;
	}
	if (!Q_stricmp(cmd, "oa_vote"))
	{
		Relay_Vote();
		return qtrue;
	}
	if (!Q_stricmp(cmd, "oa_news"))
	{
		trap_Argv(1, text, sizeof(text));
		trap_SendServerCommand(-1, va("cpm \"%s\n\"", text));
		return qtrue;
	}
	ent = Relay_Target(1);
	if (!ent)
	{
		return qtrue;
	}
	trap_Argv(2, text, sizeof(text));
	if (!Q_stricmp(cmd, "oa_send"))
	{
		char userinfo[MAX_INFO_STRING];

		trap_GetUserinfo(ent - g_entities, userinfo, sizeof(userinfo));
		if (*Info_ValueForKey(userinfo, "_oa"))
		{
			trap_SendServerCommand(ent - g_entities, va("oa \"%s\"", text));
		}
	}
	else if (!Q_stricmp(cmd, "oa_tell"))
	{
		trap_SendServerCommand(ent - g_entities, va("cp \"%s\n\"", text));
	}
	else if (!Q_stricmp(cmd, "oa_drop"))
	{
		trap_DropClient(ent - g_entities, text, 0);
	}
	else if (ent->client->pers.connected != CON_CONNECTED)
	{
		return qtrue; // the rest is for those who are in the game
	}
	else if (!Q_stricmp(cmd, "oa_team"))
	{
		Relay_Team(ent, text);
	}
	else if (!Q_stricmp(cmd, "oa_slay"))
	{
		Cmd_Kill_f(ent, 0, 0);
	}
	return qtrue;
}
