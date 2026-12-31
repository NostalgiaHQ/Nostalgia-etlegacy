/*
 * What the server says, passed on to the page.
 *
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This file is part of Nostalgia's fork of ET: Legacy, free software under the GNU General Public License, version 3 or
 * later (COPYING.txt).
 */
/**
 * @file hud_server.c
 * @brief The configstrings and the server's commands (onConfig, onServerCommand in web/hud.c).
 *
 * The server sends every client more than its player may know: the class, the weapon and the disguise of each enemy, their
 * spawn points with how many of them wait at each, and the numbers that give away when their reinforcements come. The game
 * keeps that to itself, so it is taken out here.
 */

#include "../src/client/client.h"
#include "../src/game/bg_public.h"
#include "hud.h"

#define WEB_FLAG_POWERUPS ((1 << PW_REDFLAG) | (1 << PW_BLUEFLAG)) // the game's scoreboard shows these of an enemy
#define WEB_SCORE_NUMBERS 7                                        // of each player in sc0 and sc1

static qboolean web_tellAll = qfalse;
static int      web_told    = 0;  // the last command passed on
static int      web_team    = -1; // for whom the players were last told
static qboolean web_over    = qfalse;
static unsigned web_sums[MAX_CONFIGSTRINGS]; // of what the page has last been told

static const char *Web_Config(int index)
{
	return cl.gameState.stringData + cl.gameState.stringOffsets[index];
}

static int Web_TeamOf(int client)
{
	return client >= 0 && client < MAX_CLIENTS ? Q_atoi(Info_ValueForKey(Web_Config(CS_PLAYERS + client), "t")) : -1;
}

/**
 * @brief Whether the player may know all about this one: his own side, everybody once he watches or the match is over
 */
static qboolean Web_IsOpen(int client)
{
	return web_over || web_team == TEAM_SPECTATOR || client == clc.clientNum || Web_TeamOf(client) == web_team;
}

/**
 * @brief An enemy's configstring with only what the game's scoreboard shows of him
 */
static const char *Web_ClosedPlayer(const char *info)
{
	static const char *shown[] = { "n", "t", "m", "mu", "ref", "sc", "u", "skill" };
	static char       text[MAX_INFO_STRING];
	int               i;

	text[0] = 0;
	for (i = 0; i < ARRAY_LEN(shown); i++)
	{
		const char *value = Info_ValueForKey(info, shown[i]);

		if (*value)
		{
			Q_strcat(text, sizeof(text), va("%s%s\\%s", text[0] ? "\\" : "", shown[i], value));
		}
	}
	return text;
}

/**
 * @brief Tells one configstring, unless what is left of it is what the page knows already: that something about an enemy
 * has changed is for the player to find out
 */
static void Web_PassConfig(int index)
{
	const char *text = Web_Config(index);
	unsigned   sum;

	if (index == CS_REINFSEEDS)
	{
		return; // the page gets the seconds it may show in onHud
	}
	if (*text && index >= CS_PLAYERS && index < CS_PLAYERS + MAX_CLIENTS && !Web_IsOpen(index - CS_PLAYERS))
	{
		text = Web_ClosedPlayer(text);
	}
	else if (*text && index >= CS_FIRETEAMS && index < CS_FIRETEAMS + MAX_FIRETEAMS && !Web_IsOpen(Q_atoi(Info_ValueForKey(text, "l"))))
	{
		text = "\\id\\-1"; // as the server writes one that does not exist
	}
	else if (*text && index >= CS_MULTI_SPAWNTARGETS && index < CS_MULTI_SPAWNTARGETS + MAX_MULTI_SPAWNTARGETS
	         && !web_over && web_team != TEAM_SPECTATOR && (Q_atoi(Info_ValueForKey(text, "t")) & 0xF) != web_team)
	{
		text = "\\t\\0"; // the game shows a player only the points of his own side: the others come as nobody's
	}
	sum = Com_BlockChecksum(text, strlen(text) + 1);
	if (sum != web_sums[index])
	{
		web_sums[index] = sum;
		Web_TellConfig(index, text);
	}
}

static void Web_PassConfigs(int first, int count)
{
	int i;

	for (i = first; i < first + count; i++)
	{
		if (*Web_Config(i))
		{
			Web_PassConfig(i);
		}
	}
}

/**
 * @brief The scores, without the disguises of the other side
 */
static const char *Web_Scores(const char *command)
{
	static char text[MAX_STRING_CHARS * 2];
	const char  *at    = command;
	int         header = command[2] == '0' ? 3 : 1; // the sides' points come first in sc0
	int         open   = qtrue, i;
	char        *end;

	Q_strncpyz(text, command, 4);
	at += 3;
	for (i = -header;; i++, at = end)
	{
		long number = strtol(at, &end, 10);

		if (end == at)
		{
			break;
		}
		if (i >= 0 && i % WEB_SCORE_NUMBERS == 0)
		{
			open = Web_IsOpen(number);
		}
		if (i >= 0 && i % WEB_SCORE_NUMBERS == 4 && !open)
		{
			number &= WEB_FLAG_POWERUPS;
		}
		Q_strcat(text, sizeof(text), va(" %li", number));
	}
	return text;
}

/**
 * @brief Whether an enemy may stand there in our uniform. The server says in his configstring when he takes one, but not
 * when he loses it. So of one who is out of sight it is not known, and he counts as disguised.
 */
static qboolean Web_MayBeDisguised(int client)
{
	int i;

	if (Q_atoi(Info_ValueForKey(Web_Config(CS_PLAYERS + client), "dn")) == -1) // for client 0's uniform there is no key at all
	{
		return qfalse;
	}
	for (i = 0; i < cl.snap.numEntities; i++)
	{
		const entityState_t *es = &cl.parseEntities[(cl.snap.parseEntitiesNum + i) & (MAX_PARSE_ENTITIES - 1)];

		if (es->number == client)
		{
			return (es->powerups & (1 << PW_OPS_DISGUISED)) != 0;
		}
	}
	return qtrue;
}

static qboolean Web_IsHidden(int type, int client)
{
	if (client < 0 || client >= MAX_CLIENTS)
	{
		return qtrue;
	}
	if (type == ME_PLAYER_OBJECTIVE || Web_IsOpen(client)) // whoever carries an objective has lost his disguise
	{
		return qfalse;
	}
	return type == ME_PLAYER_DISGUISED || Web_MayBeDisguised(client);
}

/**
 * @brief What the player's side knows of the map (CG_ParseMapEntityInfo), without the enemies in its uniform.
 *
 * A covert ops who has one in view puts him in the whole side's list, with his number, and so may a field ops who sees
 * through him. The game draws him there like a mate. A page could not know that it has to, so he is left out, as he is
 * while no covert ops looks at him. The field ops still hears it of the one under his crosshair (onHud).
 * @param[out] classes of the enemies in it, which the game draws and their configstrings here leave out: " client class" each
 * @return NULL when nothing is left: the server sends nothing then either
 */
static const char *Web_Spotted(const char *command, char *classes, int size)
{
	static char text[MAX_STRING_CHARS];
	char        list[MAX_STRING_CHARS];
	const int   height = Web_HudLayers() ? 1 : 0;
	const char  *at    = command;
	char        *end;
	int         i, count = 0;

	list[0]    = 0;
	classes[0] = 0;
	for (i = 0; i < 3 && *at; i++) // the command's name, and how many the server says there are of each side: at times too many
	{
		at += strcspn(at, " ");
		at += strspn(at, " ");
	}
	while (1)
	{
		const char *first = at + strspn(at, " ");
		const long type   = strtol(at, &end, 10);
		const int  more   = (type >= ME_CONSTRUCT && type <= ME_COMMANDMAP_MARKER && type != ME_LANDMINE ? 3 : 4) + height; // a direction, or none
		long       who    = -1;

		for (i = 0; i < more && end != at; i++)
		{
			at  = end;
			who = strtol(at, &end, 10); // the last one says whom or what
		}
		if (end == at)
		{
			break;
		}
		at = end;
		if (type <= ME_PLAYER_OBJECTIVE && Web_IsHidden(type, who))
		{
			continue;
		}
		Q_strcat(list, sizeof(list), va(" %.*s", (int)(at - first), first));
		count++;
		if (type <= ME_PLAYER_OBJECTIVE && Web_TeamOf(who) != web_team)
		{
			Q_strcat(classes, size, va(" %i %i", (int)who, Q_atoi(Info_ValueForKey(Web_Config(CS_PLAYERS + who), "c"))));
		}
	}
	Com_sprintf(text, sizeof(text), "entnfo %i %i%s", web_team == TEAM_AXIS ? count : 0, web_team == TEAM_AXIS ? 0 : count, list);
	return count ? text : NULL;
}

static void Web_PassCommand(const char *command, int hears)
{
	char classes[MAX_STRING_CHARS];

	classes[0] = 0;
	if (!Q_strncmp(command, "cs ", 3) || !Q_strncmp(command, "bcs2 ", 5))
	{
		int index = Q_atoi(strchr(command, ' ') + 1);

		if ((hears & WEB_HEARS_CONFIG) && index >= 0 && index < MAX_CONFIGSTRINGS)
		{
			Web_PassConfig(index); // the engine has put it together by now
		}
		return;
	}
	if (!Q_strncmp(command, "bcs", 3) || !(hears & WEB_HEARS_SERVER))
	{
		return;
	}
	if (!Q_strncmp(command, "sc0 ", 4) || !Q_strncmp(command, "sc1 ", 4))
	{
		command = Web_Scores(command);
	}
	else if (!Q_strncmp(command, "entnfo ", 7) && !web_over && web_team != TEAM_SPECTATOR)
	{
		command = Web_Spotted(command, classes, sizeof(classes));
	}
	if (command)
	{
		Web_TellServerCommand(command);
	}
	if (classes[0])
	{
		Web_TellServerCommand(va("web_spotted%s", classes));
	}
}

/**
 * @brief A new game state has come, and with it a new count
 */
void Web_ServerNewGame(int lastCommand)
{
	web_told    = lastCommand;
	web_tellAll = qtrue;
}

/**
 * @brief Passes on what cgame has read since the last time
 * @param[in] hears WEB_HEARS_*
 * @param[in] anew  the page wants every configstring again
 */
void Web_ServerFrame(int hears, int anew)
{
	const qboolean over = cl.snap.valid && cl.snap.ps.pm_type == PM_INTERMISSION;
	const int      team = Web_TeamOf(clc.clientNum);
	const int      lost = clc.serverCommandSequence - MAX_RELIABLE_COMMANDS; // newer ones stand in the place of these

	if (!(hears & (WEB_HEARS_CONFIG | WEB_HEARS_SERVER)))
	{
		web_told = clc.lastExecutedServerCommand; // a hook set later begins with what comes then
		return;
	}
	if (hears & WEB_HEARS_CONFIG)
	{
		if (web_tellAll || anew)
		{
			web_team = team;
			web_over = over;
			Com_Memset(web_sums, 0, sizeof(web_sums));
			Web_TellConfig(-1, Info_ValueForKey(Web_Config(CS_SERVERINFO), "mapname"));
			Web_PassConfigs(0, MAX_CONFIGSTRINGS);
		}
	}
	web_tellAll = qfalse;
	if (team != web_team || over != web_over)
	{
		web_team = team;
		web_over = over;
		if (hears & WEB_HEARS_CONFIG)
		{
			Web_PassConfigs(CS_PLAYERS, MAX_CLIENTS); // the player may now know more, or less
			Web_PassConfigs(CS_FIRETEAMS, MAX_FIRETEAMS);
			Web_PassConfigs(CS_MULTI_SPAWNTARGETS, MAX_MULTI_SPAWNTARGETS);
		}
	}

	if (web_told < lost)
	{
		web_told = lost;
	}
	while (web_told < clc.lastExecutedServerCommand)
	{
		web_told++;
		Web_PassCommand(clc.serverCommands[web_told & (MAX_RELIABLE_COMMANDS - 1)], hears);
	}
}
