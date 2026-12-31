/*
 * What just happened: deaths, messages, things picked up.
 *
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This file is part of Nostalgia's fork of ET: Legacy, free software under the GNU General Public License, version 3 or
 * later (COPYING.txt).
 */
/**
 * @file hud_events.c
 * @brief Built into cgame. Reads each snapshot once and tells the page (onEvent, web/hud.c).
 */

#include "../src/cgame/cg_local.h"
#include "hud.h"

#define WEB_NEAR_STAYS 250 // as CG_DrawObjectiveInfo
#define WEB_SNAPS_KEPT 32  // how many snapshots the engine still has (PACKET_BACKUP in qcommon.h)

typedef struct
{
	int what[12]; // all that makes an event the one it is
	int snap;     // the last snapshot it was in
} webSeen_t;

static webSeen_t web_seen[MAX_GENTITIES];
static int       web_snaps  = 0; // read so far
static int       web_killer = -1, web_means = 0;
static char      web_near[256];

/**
 * @brief Whether this is the first snapshot with the event, which stays for 300 ms. The server gives its number to the
 * next event right after that: so it is the same one only when it was in the snapshot before, and nothing in it differs.
 */
static qboolean Web_IsNew(const entityState_t *es)
{
	const int what[] =
	{
		es->eType, es->eventParm, es->otherEntityNum, es->otherEntityNum2, es->effect1Time, es->effect2Time, es->effect3Time, es->density,
		es->teamNum, (int)es->origin[0], (int)es->origin[1], (int)es->origin[2]
	};
	webSeen_t *seen = &web_seen[es->number];
	qboolean  same  = seen->snap && seen->snap == web_snaps - 1 && !memcmp(seen->what, what, sizeof(what));

	Com_Memcpy(seen->what, what, sizeof(what));
	seen->snap = web_snaps;
	return !same;
}

static void Web_Event(const entityState_t *es, int tell)
{
	static centity_t cent;
	const char       *text;

	switch (es->eType - ET_EVENTS)
	{
	case EV_OBITUARY:
		if (es->eventParm == MOD_SWITCHTEAM || es->otherEntityNum < 0 || es->otherEntityNum >= MAX_CLIENTS)
		{
			break;
		}
		if (es->otherEntityNum == cg.clientNum)
		{
			web_killer = es->otherEntityNum2 >= 0 && es->otherEntityNum2 < MAX_CLIENTS ? es->otherEntityNum2 : -1;
			web_means  = es->eventParm;
		}
		if (tell)
		{
			Web_TellEvent("death", es->eventParm, es->otherEntityNum,
			              es->otherEntityNum2 >= 0 && es->otherEntityNum2 < MAX_CLIENTS ? es->otherEntityNum2 : -1, es->loopSound == 1, "");
		}
		break;
	case EV_POPUPMESSAGE:
		cent.currentState = *es; // the game's own copy may be of a later snapshot
		// no text: this player's side is not to know
		text = tell ? CG_GetPMItemText(&cent) : NULL;
		if (text)
		{
			Web_TellEvent("popup", es->effect1Time, es->effect2Time, es->effect3Time, es->density, text);
		}
		break;
	default:
		break;
	}
}

/**
 * @brief The player's own events: a ring of four, counted in eight bits
 */
static void Web_OwnEvents(const playerState_t *ps, int tell)
{
	static int client = -1, last = 0;
	int        seq  = ps->eventSequence & 255;
	int        many = (seq - last) & 255;
	int        i;

	if (ps->clientNum != client || many > 127)
	{
		client = ps->clientNum;
		many   = 0;
	}
	last = seq;
	many = many > MAX_EVENTS ? MAX_EVENTS : many;
	for (i = seq + 256 - many; tell && i < seq + 256; i++)
	{
		int event = ps->events[i & (MAX_EVENTS - 1)] & ~EV_EVENT_BITS;
		int parm  = ps->eventParms[i & (MAX_EVENTS - 1)];

		if ((event == EV_ITEM_PICKUP || event == EV_ITEM_PICKUP_QUIET) && parm > 0 && parm < ITEM_MAX_ITEMS)
		{
			Web_TellEvent("pickup", parm, BG_GetItem(parm)->giType, BG_GetItem(parm)->giWeapon, 0, CG_PickupItemText(parm));
		}
	}
}

/**
 * @brief "You are near ...": told once each time the player comes near, and again when the place is another
 */
static void Web_Near(int tell, int anew)
{
	char text[sizeof(web_near)];
	int  i;

	if (anew)
	{
		web_near[0] = 0;
	}
	if (!tell || !Web_HudNearObjective())
	{
		web_near[0] = 0;
		return;
	}
	Q_strncpyz(text, cg.oidPrint, sizeof(text));
	for (i = strlen(text) - 1; i >= 0 && (byte)text[i] <= ' '; i--) // the bytes of other letters than ASCII's are below 0
	{
		text[i] = 0;
	}
	for (i = 0; text[i]; i++)
	{
		if (text[i] == '\n')
		{
			text[i] = ' '; // broken for the game's own HUD
		}
	}
	if (Q_stricmp(text, web_near))
	{
		Q_strncpyz(web_near, text, sizeof(web_near));
		Web_TellEvent("near", 0, 0, 0, 0, text);
	}
}

int Web_HudNearObjective(void)
{
	return cg.oidPrintTime && cg.time - cg.oidPrintTime < WEB_NEAR_STAYS && cg.time >= cg.oidPrintTime;
}

/**
 * @brief Who killed the player, and how: -1 for nobody, and while he lives
 */
void Web_HudDeath(int *killer, int *means)
{
	*killer = web_killer;
	*means  = web_means;
}

static void Web_ReadSnapshot(const snapshot_t *snap, int tell)
{
	int i;

	web_snaps++;
	if (snap->ps.clientNum == cg.clientNum && snap->ps.stats[STAT_HEALTH] > 0)
	{
		web_killer = -1;
		web_means  = 0;
	}
	for (i = 0; i < snap->numEntities; i++)
	{
		const entityState_t *es = &snap->entities[i];

		if (es->eType >= ET_EVENTS && Web_IsNew(es))
		{
			Web_Event(es, tell);
		}
	}
	Web_OwnEvents(&snap->ps, tell);
}

/**
 * @brief After each picture, also when nobody hears of it: a hook set later is to begin with what comes then
 * @param[in] tell the page hears events
 * @param[in] anew tell again what still holds
 */
void Web_HudEvents(int tell, int anew)
{
	static snapshot_t snap;
	static int        time = 0, last = 0; // of the last snapshot read: the server's time, and its number or one less
	int               i;

	Web_Near(tell, anew);
	if (cg.snap->serverTime == time)
	{
		return;
	}
	// After a moment without pictures the game goes through several snapshots at once, and what happened may be in the
	// first of them only. The first picture of all begins with the snapshot it shows.
	i = MAX(last + 1, cgs.processedSnapshotNum - WEB_SNAPS_KEPT + 1);
	for (; time && i <= cgs.processedSnapshotNum; i++)
	{
		if (!trap_GetSnapshot(i, &snap) || snap.serverTime <= time)
		{
			continue;
		}
		if (snap.serverTime >= cg.snap->serverTime)
		{
			break;
		}
		Web_ReadSnapshot(&snap, tell);
	}
	last = i - 1;
	time = cg.snap->serverTime;
	Web_ReadSnapshot(cg.snap, tell);
}
