/*
 * What the two sides of the HUD's link share: the engine's (web/hud.c, hud_server.c) and cgame's (the other hud_*.c).
 *
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This file is part of Nostalgia's fork of ET: Legacy, free software under the GNU General Public License, version 3 or
 * later (COPYING.txt).
 */
/**
 * @file hud.h
 * @brief The names that begin with Web_ are the same on both sides: misc/web-names.sh leaves them alone.
 */

#ifndef INCLUDE_WEB_HUD_H
#define INCLUDE_WEB_HUD_H

// Which hooks the page has set. Numbers and texts are gathered for no others.
#define WEB_HEARS_HUD    1
#define WEB_HEARS_MARKS  2
#define WEB_HEARS_EVENTS 4
#define WEB_HEARS_CONFIG 8
#define WEB_HEARS_SERVER 16
#define WEB_HEARS_MAP    32

#define WEB_HUD_VERSION   1 // of onHud's numbers
#define WEB_MARKS_VERSION 1 // of onMarks' numbers

// The numbers of onHud, in their order. What each one means is written at the top of web/hud.c.
typedef enum
{
	WH_VERSION, WH_TIME, WH_SELF, WH_CLIENT,
	WH_MOVE_TYPE, WH_MOVE_FLAGS, WH_ENTITY_FLAGS, WH_TEAM, WH_CLASS,
	WH_HEALTH, WH_MAX_HEALTH, WH_XP, WH_LIVES_LEFT, WH_SPAWN_COUNT, WH_REVIVE_COUNT,
	WH_STAMINA, WH_BREATH, WH_CHARGE, WH_CHARGE_COST,
	WH_WEAPON, WH_PICKED, WH_WEAPON_STATE, WH_CLIP, WH_RESERVE, WH_AKIMBO_CLIP, WH_HEAT, WH_GRENADE_LEFT, WH_SPREAD,
	WH_WEAPONS_LOW, WH_WEAPONS_HIGH,
	WH_ADRENALINE_END, WH_SHIELD_END, WH_CARRIES, WH_DISGUISED, WH_DISGUISE_CLASS,
	WH_HINT, WH_HINT_AGE, WH_HINT_VALUE,
	WH_ZOOM, WH_ZOOM_VALUE, WH_MOUNTED, WH_THIRD_PERSON, WH_CROSSHAIR_SHOWN, WH_NO_SHOOT,
	WH_X, WH_Y, WH_Z, WH_YAW, WH_PITCH, WH_LAYER,
	WH_DAMAGE_END, WH_DAMAGE_ANGLE,
	WH_MORTAR_PITCH, WH_MORTAR_YAW, WH_MORTAR_IMPACT_TIME,
	WH_TARGET_KIND, WH_TARGET_CLIENT, WH_TARGET_HEALTH, WH_TARGET_MAX, WH_TARGET_CLASS, WH_TARGET_AGE, WH_TARGET_ENTITY,
	WH_GAME_STATE, WH_ROUND_LEFT, WH_REINF_AXIS, WH_REINF_ALLIES, WH_WARMUP_AT, WH_PAUSED,
	WH_FLAG_BITS, WH_RED_FLAGS, WH_BLUE_FLAGS, WH_NEAR_OBJECTIVE,
	WH_PING, WH_CONNECTION_LOST,
	WH_USABLE_LOW, WH_USABLE_HIGH, WH_CHARGED_LOW, WH_CHARGED_HIGH, WH_BANK, WH_CLIP_MAX,
	WH_NEXT_CLASS, WH_MAIN_WEAPON, WH_NEXT_WEAPON, WH_SECOND_WEAPON, WH_NEXT_SECOND_WEAPON,
	WH_TAP_OUT, WH_KILLER, WH_KILLED_BY,
	WH_AIM_PITCH, WH_AIM_YAW, WH_SHOT_PITCH, WH_SHOT_YAW, WH_SHOT_AT, WH_IMPACT_X, WH_IMPACT_Y, WH_IMPACT_Z, WH_IMPACT_OUTSIDE,
	WH_COUNT
} webHudNumber_t;

// To the page (web/hud.c). cgame's side calls them too.
void Web_TellHud(const int *numbers, int count);
void Web_TellMarks(const int *numbers, int count);
void Web_TellEvent(const char *kind, int a, int b, int c, int d, const char *text);
void Web_TellConfig(int index, const char *text);
void Web_TellServerCommand(const char *text);
void Web_TellMap(const char *json);

// What the server says (web/hud_server.c).
void Web_ServerNewGame(int lastCommand);
void Web_ServerFrame(int hears, int anew);

// cgame's side. All of it runs only inside a call of cgame.
void Web_HudBefore(int ours, int over);         // web/hud_cgame.c
void Web_HudAfter(int ours, int hears, int anew);
void Web_HudState(int anew);                    // web/hud_state.c
void Web_HudMarks(int anew);                    // web/hud_marks.c
void Web_HudEvents(int tell, int anew);         // web/hud_events.c
void Web_HudDeath(int *killer, int *means);
int Web_HudNearObjective(void);
void Web_HudMap(void);                          // web/hud_map.c
int Web_HudLayers(void);

// Nostalgia's pictures on the walls (web/signs.c), inside a call of cgame too.
void Web_LoadSigns(void);
void Web_AddSigns(void);

#endif // INCLUDE_WEB_HUD_H
