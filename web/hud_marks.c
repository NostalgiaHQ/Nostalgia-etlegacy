/*
 * What stands on the compass and the map: team mates, objectives, calls for the mortar.
 *
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This file is part of Nostalgia's fork of ET: Legacy, free software under the GNU General Public License, version 3 or
 * later (COPYING.txt).
 */
/**
 * @file hud_marks.c
 * @brief Built into cgame. Works out onMarks' numbers (web/hud.c), once for each snapshot.
 *
 * An enemy is never among them, unless the player only watches. What the player's side has spotted comes from the server
 * itself, in its command "entnfo".
 */

#include "../src/cgame/cg_local.h"
#include "hud.h"

#define WEB_MATE_NUMBERS    11
#define WEB_MARK_NUMBERS    9
#define WEB_REQUEST_NUMBERS 5
#define WEB_MARKS_MAX       64  // no map has near as many objectives in sight at once
#define WEB_HEADER          5
#define WEB_NUMBERS_MAX     (WEB_HEADER + MAX_CLIENTS * (WEB_MATE_NUMBERS + WEB_REQUEST_NUMBERS) + WEB_MARKS_MAX * WEB_MARK_NUMBERS)

#define WEB_REQUEST_STAYS   30000 // as in CG_DrawMortarReticle: 25 s, and 5 s to fade

#define WEB_HEALTH_UNKNOWN  -2

// flags of a mate
#define WEB_MATE_SEEN       1   // in the snapshot: his place and direction are exact
#define WEB_MATE_CALLS      2   // has just called something by voice
#define WEB_MATE_MEDIC      4   // ... for a medic
#define WEB_MATE_AMMO       8   // ... for ammunition
#define WEB_MATE_TYPES      16
#define WEB_MATE_WOUNDED    32  // waits for a medic
#define WEB_MATE_FIRETEAM   64  // in the player's fireteam
#define WEB_MATE_SELECTED   128 // ... and picked in its list
#define WEB_MATE_OFFLINE    256 // his connection stalls
#define WEB_MATE_LOST       512 // the server has not said where he is

typedef struct
{
	qhandle_t *icon;
	int sign;
} webSign_t;

static int web_numbers[WEB_NUMBERS_MAX];

/**
 * @brief One team mate, near or far: the list of the fireteam must never miss one of them
 *
 * Who is not in the snapshot is known from the server's command "tinfo", once a second, and from its entity for the
 * player's fireteam, which also holds the weapon.
 */
static int Web_Mate(int *out, int client, qboolean watching)
{
	const clientInfo_t *ci    = &cgs.clientinfo[client];
	const centity_t    *cent  = &cg_entities[client];
	const float        *at    = ci->location;
	int                health = ci->health, flags = 0, i;

	if (cent->currentValid)
	{
		at     = cent->lerpOrigin;
		flags |= WEB_MATE_SEEN;
		flags |= cent->currentState.eFlags & EF_TALK ? WEB_MATE_TYPES : 0;
		flags |= cent->currentState.eFlags & EF_CONNECTION ? WEB_MATE_OFFLINE : 0;
	}
	else if (watching)
	{
		return 0;
	}
	else if (at[0] == 0.f && at[1] == 0.f && at[2] == 0.f)
	{
		flags |= WEB_MATE_LOST;
	}
	if (cent->voiceChatSpriteTime > cg.time)
	{
		flags |= WEB_MATE_CALLS;
		flags |= cent->voiceChatSprite == cgs.media.medicIcon ? WEB_MATE_MEDIC : 0;
		flags |= cent->voiceChatSprite == cgs.media.ammoIcon ? WEB_MATE_AMMO : 0;
	}
	if ((watching && !cgs.clientinfo[cg.clientNum].shoutcaster) || ((flags & WEB_MATE_LOST) && !health))
	{
		health = WEB_HEALTH_UNKNOWN; // the server tells those who only watch nobody's, and nothing of a mate's at first
	}
	if (cent->currentValid ? cent->currentState.eFlags & EF_DEAD : health == 0)
	{
		flags |= WEB_MATE_WOUNDED;
		health = health > 0 ? 0 : health; // told once a second, seen at once
	}
	else if (cent->currentValid && health <= 0)
	{
		health = WEB_HEALTH_UNKNOWN; // he stands again, and how well he is comes within a second
	}
	if (CG_IsOnSameFireteam(cg.clientNum, client))
	{
		flags |= WEB_MATE_FIRETEAM | (ci->selected ? WEB_MATE_SELECTED : 0);
	}

	*out++ = client;
	for (i = 0; i < 3; i++)
	{
		*out++ = (int)rint(at[i]);
	}
	*out++ = cent->currentValid ? (int)rint(AngleNormalize360(cent->lerpAngles[YAW]) * 10) % 3600 : -1;
	*out++ = health;
	*out++ = cent->currentValid ? cent->currentState.powerups : ci->powerups;
	*out++ = cent->currentValid ? cent->currentState.weapon : ci->currentWeapon;
	*out++ = ci->spawnpt;
	*out++ = flags;
	*out++ = ci->team;
	return WEB_MATE_NUMBERS;
}

/**
 * @brief What the game's compass would put on its ring for this entity, or nothing
 */
static int Web_Mark(int *out, entityState_t *es)
{
	const webSign_t signs[] =
	{
		{ &cgs.media.attackShader,        1 },
		{ &cgs.media.defendShader,        2 },
		{ &cgs.media.destroyShader,       3 },
		{ &cgs.media.constructShader,     4 },
		{ &cgs.media.escortShader,        5 },
		{ &cgs.media.regroupShader,       6 },
		{ &cgs.media.objectiveRedShader,  7 },
		{ &cgs.media.objectiveBlueShader, 8 },
	};
	const centity_t *cent = &cg_entities[es->number];
	qhandle_t       icon;
	int             kind, i;

	switch (es->eType)
	{
	case ET_EXPLOSIVE_INDICATOR:
		kind = 1;
		break;
	case ET_CONSTRUCTIBLE_INDICATOR:
		kind = 2;
		break;
	case ET_TANK_INDICATOR:
		kind = 3;
		break;
	case ET_TANK_INDICATOR_DEAD:
		kind = 4;
		break;
	case ET_TRAP:
		kind = 5;
		break;
	case ET_ITEM:
		kind = 6;
		break;
	default:
		return 0; // players are Web_Mate's
	}
	icon = CG_GetCompassIcon(es, qfalse, qfalse, qtrue, qtrue, qtrue, qfalse, NULL);
	if (!icon)
	{
		return 0;
	}
	*out++ = kind;
	*out++ = es->number;
	for (i = 0; i < 3; i++)
	{
		*out++ = (int)rint(cent->lerpOrigin[i]);
	}
	*out++ = es->teamNum;
	*out++ = kind <= 4 ? es->modelindex2 : -1;
	*out   = 0;
	for (i = 0; i < ARRAY_LEN(signs); i++)
	{
		if (icon == *signs[i].icon)
		{
			*out = signs[i].sign;
			break;
		}
	}
	out++;
	*out++ = kind == 1 && es->effect1Time == 1; // as CG_GetCompassIcon: a satchel is enough
	return WEB_MARK_NUMBERS;
}

void Web_HudMarks(int anew)
{
	static int     time     = 0;
	const team_t   team     = cgs.clientinfo[cg.clientNum].team;
	const qboolean watching = team == TEAM_SPECTATOR;
	int            n        = WEB_HEADER, i, size;

	if (cg.snap->serverTime == time && !anew)
	{
		return;
	}
	time = cg.snap->serverTime;

	Com_Memset(web_numbers, 0, WEB_HEADER * sizeof(int));
	web_numbers[0] = WEB_MARKS_VERSION;
	web_numbers[1] = time;
	for (i = 0; i < cgs.maxclients; i++)
	{
		const clientInfo_t *ci = &cgs.clientinfo[i];

		if (i == cg.clientNum || !ci->infoValid || (watching ? ci->team != TEAM_AXIS && ci->team != TEAM_ALLIES : ci->team != team))
		{
			continue;
		}
		size            = Web_Mate(web_numbers + n, i, watching);
		n              += size;
		web_numbers[2] += size ? 1 : 0;
	}
	for (i = 0; i < cg.snap->numEntities && web_numbers[3] < WEB_MARKS_MAX; i++)
	{
		size            = Web_Mark(web_numbers + n, &cg.snap->entities[i]);
		n              += size;
		web_numbers[3] += size ? 1 : 0;
	}
	for (i = 0; i < cgs.maxclients; i++)
	{
		if (cg.artilleryRequestTime[i] <= 0 || cg.time - cg.artilleryRequestTime[i] >= WEB_REQUEST_STAYS)
		{
			continue;
		}
		web_numbers[n++] = i;
		web_numbers[n++] = (int)cg.artilleryRequestPos[i][0];
		web_numbers[n++] = (int)cg.artilleryRequestPos[i][1];
		web_numbers[n++] = (int)cg.artilleryRequestPos[i][2];
		web_numbers[n++] = cg.artilleryRequestTime[i];
		web_numbers[4]++;
	}
	Web_TellMarks(web_numbers, n);
}
