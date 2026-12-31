/*
 * The page's own HUD and menus: what the game tells them, and what they tell the server.
 *
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This file is part of Nostalgia's fork of ET: Legacy, free software under the GNU General Public License, version 3 or
 * later (COPYING.txt).
 */
/**
 * @file hud.c
 * @brief The link between the game and the HUD in the page. The other files: hud_server.c (what the server says), and,
 * inside cgame, hud_cgame.c (hides the game's own), hud_state.c, hud_marks.c, hud_events.c and hud_map.c.
 *
 * The page calls:
 *   Web_OwnHud(on)       1: the page draws the HUD and the menus. The game's own stay hidden and shut, and the mouse and
 *                        the keys belong to the page. 0: the game's own come back. Each call also makes every hook below
 *                        tell all it has, so a page that has just been loaded calls it once more. What belongs to the
 *                        world and the eyes stays: signs over heads, names over players while one watches, the red flash
 *                        of a hit (cg_bloodFlash 0 takes it away), fades. A hook may call it too, and all comes with the next
 *                        picture then: not each time onConfig begins, or it never ends.
 *   Web_Send(text)       One command to the server, as it stands: ccall('Web_Send', 'number', ['string'], [text]).
 *                        1: on its way. 0: not in a match, empty, longer than 1023 bytes, has a line break, or too many
 *                        wait already. The server splits it at spaces, so a chat text goes in quotes: say "hello all".
 *   Web_HudCost()        For the page's own checks: milliseconds a frame spent on this, since the last call.
 *
 * The page may set these on Module, before or during a game. A hook set later starts with all there is, onEvent and
 * onServerCommand with what comes from then on.
 *
 * onHud(Int32Array)      Once a frame, when a number other than the time has changed, or once a second for the time alone.
 *   Shares are 0 to 1000, angles tenths of a degree, times the server's milliseconds, places the game's units. "The
 *   player" is whom one looks through: with client != self he is another one. So it is too while self waits for the
 *   reinforcements (moveFlags has PMF_LIMBO, 16384): health, weapons and ammunition are then a mate's, team, class and
 *   livesLeft self's. Names in capitals are the game's (bg_public.h).
 *     0 version (1)         1 time               2 self               3 client
 *     4 moveType PM_*       5 moveFlags PMF_*    6 entityFlags EF_*   7 team (1 Axis, 2 Allies, 3 watches)
 *     8 class PC_*          9 health            10 maxHealth         11 xp
 *    12 livesLeft (-1: no limit)                13 spawnCount        14 reviveCount
 *    15 stamina, share     16 breath, share: below 1000 under water                      17 charge, share
 *    18 chargeCost, share: what one use of the weapon, or of the class's own thing, takes
 *    19 weapon WP_*        20 picked: the one on its way into the hands                  21 weaponState
 *    22 clip               23 reserve           24 akimboClip (each -1: not shown)       25 heat, share
 *    26 grenadeLeft: ms until the one in the hand goes off, 0 for none
 *    27 spread, share: how unsteady the aim is. Through a scope it is full in the air
 *    28 weaponsLow         29 weaponsHigh: a bit for each weapon held, WP_ 0 to 31 and 32 to 63
 *    30 adrenalineEnd      31 shieldEnd: a time, or 0       32 carries (1 red, 2 blue objective)
 *    33 disguised          34 disguiseClass PC_*
 *    35 hint HINT_*        36 hintAge, ms
 *    37 hintValue, share: how far building, arming or defusing is, full for a moment when it is done
 *    38 zoom (1 scope, 2 binoculars)            39 zoomValue: field of view, an angle    40 mounted
 *    41 thirdPerson        42 crosshairShown (1 crosshair, 2 the mortar's sight)         43 noShoot (1 a friend in disguise, 2 lies with a rocket)
 *    44 x                  45 y                 46 z                 47 yaw (0 to 3599)  48 pitch (- is up)
 *    49 layer of the map's picture              50 damageEnd: until when to show it      51 damageAngle (0 ahead, 900 right; -1 all round)
 *    52 mortarPitch        53 mortarYaw: where it was set up. It turns 300 to each side, 300 up and 200 down
 *    54 mortarImpactTime (-2 no shell, -1 in the air)
 *    55 targetKind: under the crosshair (0 nobody, 1 friend, 2 enemy in disguise whom a field ops sees through, 3 vehicle, 4 building, 5 explosive)
 *    56 targetClient: the friend, or whose explosive, else -1                            57 targetHealth       58 targetMax
 *    59 targetClass PC_*, of an explosive WP_*  60 targetAge, ms     61 targetEntity: of 3, 4, 5, else -1. Names: configstrings 28 and 29
 *    62 gameState GS_*     63 roundLeft: whole seconds, -1 without a limit or before the match
 *    64 reinfAxis          65 reinfAllies: seconds until they come; -1 before the match, and for the enemy's
 *    66 warmupAt           67 paused            68 flagBits (1 red, 2 blue objective is away from its home)
 *    69 redFlags           70 blueFlags: how many of them are carried. 0 with its bit in flagBits: it lies where it fell
 *    71 nearObjective      72 ping              73 connectionLost
 *    74 usableLow          75 usableHigh: weapons that can be taken in hand (held, with ammunition)
 *    76 chargedLow         77 chargedHigh: weapons held for which the charge is enough, or that need none
 *    78 bank: the key of `picked` (1 to 9). A scope, or a weapon set up on the ground, has that of its other form
 *    79 clipMax: of `clip`, both pistols together
 *    80 nextClass          81 mainWeapon        82 nextWeapon        83 secondWeapon     84 nextSecondWeapon: self's, now and after the next start
 *    85 tapOut (1 self lies wounded and may go to wait for the reinforcements, 2 the same, and his lives are counted)
 *       A jump does it at once then, without the game's question: the page holds that key back if it wants to ask.
 *    86 killer: of self, while he is not back; -1 for nobody                             87 killedBy MOD_*
 *    88 aimPitch           89 aimYaw: the mortar's now         90 shotPitch              91 shotYaw            92 shotAt: its last shell, 0 for none
 *    93 impactX            94 impactY           95 impactZ     96 impactOutside: the shell fell outside the map
 *   88 to 96 and 52 to 54 count only while crosshairShown is 2.
 *
 * onMarks(Int32Array)    Once for each snapshot: version (1), time, how many mates, how many marks, how many requests, then
 *   mates, 11 numbers each: client, x, y, z, yaw (-1 unknown), health (0 wounded, -1 waits for the reinforcements, -2 not
 *     known: with flag 1 and without flag 32 he stands), powerups (bits 1 << PW_*), weapon, spawnPoint, flags (1 in the
 *     server's snapshot: place and direction are exact, else a second old at most, 2 calls, 4 for a medic, 8 for ammunition,
 *     16 types, 32 wounded, 64 in the player's fireteam, 128 picked in its list, 256 his connection stalls, 512 the server
 *     has not said where he is), team.
 *     The whole of the player's own side but himself, near and far; when he only watches, those of both sides who are in the
 *     snapshot. A mate's weapon is known in the snapshot, and always in the player's fireteam; else it is 0 or the last
 *     known. His name and class are in his configstring (689 + client: n, c). The place of one who waits means nothing.
 *     The game's map shows a wounded mate only in the snapshot (flag 1) or in the player's fireteam (64). Here all are told.
 *   marks, 9 numbers each: kind (1 to blow up, 2 to build, 3 vehicle, 4 broken vehicle, 5 trap, 6 an objective to carry, at
 *     its home), entity (the sign's own number, not the vehicle's), x, y, z, team, objective (index of the configstrings 769
 *     and 787, or -1), sign (1 attack, 2 defend, 3 destroy, 4 build, 5 escort, 6 gather, 7 red objective, 8 blue objective, 0
 *     other), satchel (1: a satchel is enough). As on the game's compass there is no mark of kind 6 while flagBits is not 0,
 *     and none where an objective fell.
 *   requests, 5 numbers each: client, x, y, z, time: where a field ops has called for artillery. Shown for 25 s, gone after 30.
 *
 * onEvent(kind, a, b, c, d, text)
 *   "death"   a MOD_*, b who died, c who did it (-1 nobody), d 1 for a shot in the head
 *   "popup"   a PM_*, b and c by its kind, d state; text: the game's own line. Only what the player's side may know
 *   "near"    text: "You are near ...", when `nearObjective` begins, or the place changes
 *   "pickup"  a item, b its type IT_*, c its weapon or amount; text: its name
 *
 * onConfig(index, text)  All configstrings that are not empty after each new game state, the first with index -1 and the
 *   map's name; then each one that changes, long ones whole. Of an enemy's (689 + client) only n, t, m, mu, ref, sc, u and
 *   skill; an enemy fireteam (893 + i) as one that does not exist; a spawn point (753 + i) that is not the player's side's as
 *   \t\0. These come whole when the player only watches, and at the end of the match. The reinforcement seeds (31) never
 *   come: onHud has the seconds.
 *
 * onServerCommand(text)  Each command of the server once, in order, except the configstrings'. In sc0 and sc1 an enemy's
 *   powerups hold only the objective he carries. In entnfo, what the player's side has spotted, an enemy is left out when he
 *   may be in disguise, and the counts are right (the server's own can be too high). Nothing comes when nothing is left.
 *   Right after it comes a line of our own when enemies are in it: web_spotted, then client and class PC_* of each, as the
 *   game draws their class on the map. Who only watches has every class in the configstrings.
 *
 * onMap(json)            Once a map: name, longName, gameType (GT_*), bounds [left, top, right, bottom] of the picture (or
 *   null), layers [the height each ends at], pictures [paths without an ending, one a layer], briefing {axis, allies,
 *   neutral}, objectives [{axis, allies}], places [{id, axis, allies}: the short names behind the configstrings 769],
 *   chargeTimes {axis, allies: [ms by class]} and limboTimes {axis, allies: ms} as the map starts with them (changes come
 *   in the configstrings 38 and 0), weapons [{id, name, bank, slot, other: its second way to fire, charge: takes charge}].
 *   A scope, or a weapon set up on the ground, is not in the list itself: it is the `other` of one that is
 */

#include <emscripten.h>

#include "../src/client/client.h"
#include "../src/cgame/cg_public.h"
#include "hud.h"

#define WEB_SEND_WAITING 64   // commands that may wait for the server's answer. The game stops at 256, and needs some itself
#define WEB_SEND_BYTES   8192 // ... and their length: all of them go into each packet until it answers

EM_JS(int, Web_Hears, (void), {
	return (Module.onHud ? 1 : 0) | (Module.onMarks ? 2 : 0) | (Module.onEvent ? 4 : 0) | (Module.onConfig ? 8 : 0)
	       | (Module.onServerCommand ? 16 : 0) | (Module.onMap ? 32 : 0);
});

// The page's errors must not end the game's frame in its middle, so they are raised again outside of it.
EM_JS(void, Web_TellHud, (const int *numbers, int count), {
	try { Module.onHud(HEAP32.slice(numbers >> 2, (numbers >> 2) + count)); } catch (e) { setTimeout(function () { throw e; }); }
});

EM_JS(void, Web_TellMarks, (const int *numbers, int count), {
	try { Module.onMarks(HEAP32.slice(numbers >> 2, (numbers >> 2) + count)); } catch (e) { setTimeout(function () { throw e; }); }
});

EM_JS(void, Web_TellEvent, (const char *kind, int a, int b, int c, int d, const char *text), {
	try { Module.onEvent(UTF8ToString(kind), a, b, c, d, UTF8ToString(text)); } catch (e) { setTimeout(function () { throw e; }); }
});

EM_JS(void, Web_TellConfig, (int index, const char *text), {
	try { Module.onConfig(index, UTF8ToString(text)); } catch (e) { setTimeout(function () { throw e; }); }
});

EM_JS(void, Web_TellServerCommand, (const char *text), {
	try { Module.onServerCommand(UTF8ToString(text)); } catch (e) { setTimeout(function () { throw e; }); }
});

EM_JS(void, Web_TellMap, (const char *json), {
	try { Module.onMap(UTF8ToString(json)); } catch (e) { setTimeout(function () { throw e; }); }
});

static qboolean web_ours  = qfalse;
static qboolean web_anew  = qfalse;
static int      web_heard = 0;
static double   web_cost  = 0;
static int      web_costs = 0;

/**
 * @brief Closes the ui's menu, if one is open. The player could neither see it nor get out of it.
 */
static void Web_CloseMenu(void)
{
	if (web_ours && !clc.demo.playing && (cls.keyCatchers & KEYCATCH_UI) && uivm)
	{
		VM_Call(uivm, UI_SET_ACTIVE_MENU, UIMENU_NONE);
	}
}

/**
 * @brief cgame has read a new game state (web/modules.c)
 */
void Web_HudNewGame(int lastCommand)
{
	const int hears = Web_Hears();

	web_heard = hears;              // cgame starts clean, so the first picture tells everything
	web_anew  = qfalse;
	Web_ServerNewGame(lastCommand);
	Web_ServerFrame(hears, qfalse); // at once: the page can name the map while the first picture is on its way
}

/**
 * @brief Before cgame draws a picture (web/modules.c)
 */
void Web_HudBegin(void)
{
	const double start = emscripten_get_now();

	if (cls.state != CA_ACTIVE)
	{
		return; // the loading screen
	}
	Web_CloseMenu();
	Web_HudBefore(web_ours, cl.snap.valid && cl.snap.ps.pm_type == PM_INTERMISSION);
	web_cost += emscripten_get_now() - start;
}

/**
 * @brief After cgame has drawn a picture: the server's words first, then what follows from them
 */
void Web_HudEnd(void)
{
	const double start = emscripten_get_now();
	const int    hears = Web_Hears();
	const int    anew  = web_anew || (hears & ~web_heard);

	if (cls.state != CA_ACTIVE)
	{
		return;
	}
	web_anew  = qfalse; // before the hooks run: one of them may ask for everything again
	web_heard = hears;
	Web_ServerFrame(hears, anew);
	Web_HudAfter(web_ours, hears, anew);
	Web_CloseMenu();
	web_cost += emscripten_get_now() - start;
	web_costs++;
}

EMSCRIPTEN_KEEPALIVE void Web_OwnHud(int on)
{
	web_ours = on ? qtrue : qfalse;
	web_anew = qtrue;
}

EMSCRIPTEN_KEEPALIVE double Web_HudCost(void)
{
	const double cost = web_costs ? web_cost / web_costs : 0;

	web_cost  = 0;
	web_costs = 0;
	return cost;
}

EMSCRIPTEN_KEEPALIVE int Web_Send(const char *text)
{
	size_t bytes = strlen(text);
	int    i;

	if (cls.state != CA_ACTIVE || clc.demo.playing || !bytes || bytes >= sizeof(clc.reliableCommands[0]) || strpbrk(text, "\r\n"))
	{
		return 0;
	}
	if (clc.reliableSequence - clc.reliableAcknowledge >= WEB_SEND_WAITING)
	{
		return 0;
	}
	for (i = clc.reliableAcknowledge + 1; i <= clc.reliableSequence; i++)
	{
		bytes += strlen(clc.reliableCommands[i & (MAX_RELIABLE_COMMANDS - 1)]);
	}
	if (bytes > WEB_SEND_BYTES)
	{
		return 0;
	}
	CL_AddReliableCommand(text);
	return 1;
}
