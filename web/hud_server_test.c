/*
 * What web/hud_server.c passes on to the page, checked without a game: made-up configstrings and commands.
 *
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This file is part of Nostalgia's fork of ET: Legacy, free software under the GNU General Public License, version 3 or
 * later (COPYING.txt).
 */
/**
 * @file hud_server_test.c
 * @brief Not part of the game. From the fork's folder:
 *   cc -w -o /tmp/hud-server-test web/hud_server_test.c src/qcommon/q_shared.c src/qcommon/q_math.c -lm && /tmp/hud-server-test
 */
#include "hud_server.c"
#include <stdarg.h>

clientActive_t     cl;
clientConnection_t clc;
clientStatic_t     cls;

static int  layers, failed, said, configs;
static char told[64][2048], config[MAX_CONFIGSTRINGS][1024];

int Web_HudLayers(void) { return layers; }
void Web_TellServerCommand(const char *text) { Q_strncpyz(told[said++ & 63], text, sizeof(told[0])); }
void Web_TellConfig(int index, const char *text) { if (index >= 0) { configs++; Q_strncpyz(config[index], text, sizeof(config[0])); } }
unsigned int Com_BlockChecksum(const void *buffer, size_t length) { unsigned h = 5381; const byte *b = buffer; while (length--) h = h * 33 + *b++; return h; }
void Com_Printf(const char *fmt, ...) {}
void Com_DPrintf(const char *fmt, ...) {}
void Com_Error(int code, const char *fmt, ...) { printf("Com_Error %s\n", fmt); exit(1); }

static void Set(int index, const char *text)
{
	cl.gameState.stringOffsets[index] = cl.gameState.dataCount;
	strcpy(cl.gameState.stringData + cl.gameState.dataCount, text);
	cl.gameState.dataCount += strlen(text) + 1;
}

static void Say(const char *text)
{
	Q_strncpyz(clc.serverCommands[++clc.serverCommandSequence & (MAX_RELIABLE_COMMANDS - 1)], text, MAX_STRING_CHARS);
	clc.lastExecutedServerCommand = clc.serverCommandSequence;
}

static void Check(const char *what, const char *got, const char *want)
{
	const int ok = !strcmp(got, want);

	failed += !ok;
	printf("%s %s%s%s%s%s\n", ok ? "PASS" : "FAIL", what, ok ? "" : ": got \"", ok ? "" : got, ok ? "" : "\" not \"", ok ? "" : want);
}

// What the page hears of one command, "(nothing)" for none
static const char *Heard(const char *command)
{
	const int before = said;

	Say(command);
	Web_ServerFrame(WEB_HEARS_CONFIG | WEB_HEARS_SERVER, 0);
	return said > before ? told[before & 63] : "(nothing)";
}

// ... and what comes right after it, from us
static const char *HeardThen(const char *command)
{
	const int before = said;

	Heard(command);
	return said > before + 1 ? told[(before + 1) & 63] : "(nothing)";
}

static void InSight(int client, int powerups)
{
	cl.snap.parseEntitiesNum = MAX_PARSE_ENTITIES - 1; // the ring's end, where an index may not run over it
	cl.snap.numEntities      = 2;
	cl.parseEntities[MAX_PARSE_ENTITIES - 1].number = 500;
	cl.parseEntities[0].number   = client;
	cl.parseEntities[0].powerups = powerups;
}

int main(void)
{
	int i;

	cl.gameState.dataCount = 1;
	Set(CS_SERVERINFO, "\\mapname\\oasis");
	Set(CS_PLAYERS + 2, "n\\Me\\t\\2\\c\\3\\dn\\-1");
	Set(CS_PLAYERS + 4, "n\\Mate\\t\\2\\c\\4\\dn\\7");     // a mate in disguise
	Set(CS_PLAYERS + 5, "n\\Plain\\t\\1\\c\\0\\dn\\-1");
	Set(CS_PLAYERS + 7, "n\\Spy\\t\\1\\c\\4\\dn\\4");
	Set(CS_PLAYERS + 8, "n\\SpyOf0\\t\\1\\c\\4");          // client 0's uniform: no key
	Set(CS_MULTI_SPAWNTARGETS, "\\s\\Garrison\\x\\7\\y\\4\\t\\1\\c\\5");
	Set(CS_MULTI_SPAWNTARGETS + 1, "\\s\\Camp\\x\\6\\y\\2\\t\\2\\c\\1");
	Set(CS_MULTI_SPAWNTARGETS + 2, "\\s\\City\\x\\3\\y\\7\\t\\257");
	Set(CS_MULTI_SPAWNTARGETS + 3, "\\s\\Bunker\\x\\3\\y\\7\\t\\0");
	clc.clientNum = 2;
	Web_ServerNewGame(0);
	Web_ServerFrame(WEB_HEARS_CONFIG | WEB_HEARS_SERVER, 0);

	Check("an enemy's spawn point", config[CS_MULTI_SPAWNTARGETS], "\\t\\0");
	Check("... a hidden one", config[CS_MULTI_SPAWNTARGETS + 2], "\\t\\0");
	Check("... nobody's", config[CS_MULTI_SPAWNTARGETS + 3], "\\t\\0");
	Check("the own side's is whole", config[CS_MULTI_SPAWNTARGETS + 1], "\\s\\Camp\\x\\6\\y\\2\\t\\2\\c\\1");
	configs = 0; Set(CS_MULTI_SPAWNTARGETS + 2, "\\s\\City\\x\\3\\y\\7\\t\\1\\c\\9"); Heard("cs 755 \"...\"");
	Check("a change of the enemy's is no news", configs ? "told" : "not told", "not told");
	Set(CS_MULTI_SPAWNTARGETS + 2, "\\s\\City\\x\\3\\y\\7\\t\\2\\c\\1"); Heard("cs 755 \"...\"");
	Check("taken by the own side it is told whole", config[CS_MULTI_SPAWNTARGETS + 2], "\\s\\City\\x\\3\\y\\7\\t\\2\\c\\1");

	Check("mates, things and a plain enemy pass", Heard("entnfo 0 5 0 -3 4 -90 2 0 1 2 90 4 0 5 6 0 5 10 32 58 10 7 1 2 30 306"), "entnfo 0 5 0 -3 4 -90 2 0 1 2 90 4 0 5 6 0 5 10 32 58 10 7 1 2 30 306");
	Check("... and the enemy's class, which his configstring leaves out", HeardThen("entnfo 0 2 0 -3 4 -90 2 0 5 6 0 5"), "web_spotted 5 0");
	Check("... none without an enemy", HeardThen("entnfo 0 2 0 -3 4 -90 2 4 1 2 300"), "(nothing)");
	Check("a count that is too high is put right", Heard("entnfo 0 9 0 -3 4 -90 2"), "entnfo 0 1 0 -3 4 -90 2");
	Check("an entry cut off is left out", Heard("entnfo 0 2 0 -3 4 -90 2 0 5 6"), "entnfo 0 1 0 -3 4 -90 2");
	Check("an enemy who may be disguised, out of sight", Heard("entnfo 0 3 0 5 5 0 7 4 1 2 300 0 5 6 0 8"), "entnfo 0 1 4 1 2 300");
	InSight(7, 1 << PW_OPS_DISGUISED);
	Check("... in sight and disguised", Heard("entnfo 0 2 0 5 5 0 7 4 1 2 300"), "entnfo 0 1 4 1 2 300");
	Check("... alone in the list", Heard("entnfo 0 1 0 5 5 0 7"), "(nothing)");
	InSight(7, 0);
	Check("... in sight, with no disguise left", Heard("entnfo 0 2 0 5 5 0 7 4 1 2 300"), "entnfo 0 2 0 5 5 0 7 4 1 2 300");
	Check("a field ops has seen through him", Heard("entnfo 0 2 2 5 5 0 7 4 1 2 300"), "entnfo 0 1 4 1 2 300");
	InSight(500, 0);
	Check("who carries an objective has no disguise", Heard("entnfo 0 1 3 5 5 0 7"), "entnfo 0 1 3 5 5 0 7");
	Check("... so his class is told", HeardThen("entnfo 0 2 3 5 5 0 7 0 5 6 0 5"), "web_spotted 7 4 5 0");
	Check("no such player", Heard("entnfo 0 2 0 5 5 0 64 4 1 2 300"), "entnfo 0 1 4 1 2 300");
	layers = 2;
	Check("a map with layers", Heard("entnfo 0 4 0 5 5 1 0 7 4 1 2 0 300 7 1 2 0 30 306 0 5 6 1 0 5"), "entnfo 0 3 4 1 2 0 300 7 1 2 0 30 306 0 5 6 1 0 5");
	layers = 0;
	Check("the scores without a disguise", Heard("sc0 1 2 1 7 5 40 3 129 0 -1"), va("sc0 1 2 1 7 5 40 3 %i 0 -1", 129 & WEB_FLAG_POWERUPS));

	// On the other side
	Set(CS_PLAYERS + 2, "n\\Me\\t\\1\\c\\3\\dn\\-1"); Heard("cs 691 \"...\"");
	Check("Axis: the counts stand on the other side", Heard("entnfo 2 0 0 -3 4 -90 2 0 1 2 90 4"), "entnfo 1 0 0 -3 4 -90 2");
	// Only watching
	Set(CS_PLAYERS + 2, "n\\Me\\t\\3\\sc\\1\\dn\\-1"); Heard("cs 691 \"...\"");
	Check("one who watches hears all", Heard("entnfo 1 1 0 5 5 0 7 0 1 2 90 4"), "entnfo 1 1 0 5 5 0 7 0 1 2 90 4");
	Check("... each class is in its configstring", HeardThen("entnfo 1 1 0 5 5 0 7 0 1 2 90 4"), "(nothing)");
	Check("... and sees all spawn points", config[CS_MULTI_SPAWNTARGETS], "\\s\\Garrison\\x\\7\\y\\4\\t\\1\\c\\5");

	// Commands that nobody heard are not told later, and none twice
	for (i = 0; i < 100; i++) { Say(va("chat old%i", i)); Web_ServerFrame(0, 0); }
	said = 0; Web_ServerFrame(WEB_HEARS_CONFIG | WEB_HEARS_SERVER, 1);
	Check("a hook set later hears nothing old", va("%i", said), "0");
	Check("... and what comes then", Heard("chat new"), "chat new");
	// The game is behind the server by 10, and we by more than the ring holds
	said = 0; for (i = 0; i < 300; i++) { Say(va("chat %i", i)); }
	clc.lastExecutedServerCommand -= 10; Web_ServerFrame(WEB_HEARS_SERVER, 0);
	Check("only what is not overwritten, up to what the game has read", va("%i %s", said, told[(said - 1) & 63]), "246 chat 289");
	clc.lastExecutedServerCommand += 10; Web_ServerFrame(WEB_HEARS_SERVER, 0);
	Check("... the rest once", va("%i %s", said, told[(said - 1) & 63]), "256 chat 299");

	printf("%s\n", failed ? "FAILED" : "all passed");
	return failed ? 1 : 0;
}
