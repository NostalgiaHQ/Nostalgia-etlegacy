/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file bots.h
 * @brief Our bots, as the game sees them. They are players like any other: they join, and send the same commands a
 * person's keyboard and mouse would.
 */
#ifndef BOTS_BOTS_H
#define BOTS_BOTS_H

#include "../../src/game/g_local.h"
#include "../nav/nav.h"

// The game always has these two, but its header names them only in a build with Omni-Bot.
int trap_BotGetServerCommand(int clientNum, char *message, int size);
void trap_BotUserCommand(int clientNum, usercmd_t *ucmd);

#define WALK_CORNERS 64
#define FEET 24.f ///< the game's origin is this far above a player's feet

/// A drop, a jump or a ladder, while a bot is on it.
typedef struct
{
	qboolean going;
	navCorner_t from, to;
	int startTime;
	qboolean left;                     ///< the ground, or the platform
	int leftTime;
	qboolean back;                     ///< taking a few steps back first
} leap_t;

/// One bot on its way somewhere.
typedef struct
{
	vec3_t goal;                       ///< where to (feet)
	qboolean going;
	navCorner_t corners[WALK_CORNERS]; ///< the way there, or its first part
	int count, next;
	int whole;                         ///< the way leads all the way there
	int pathTime;                      ///< when the way was last worked out
	int startTime;
	vec3_t checkAt;                    ///< where it was at the last check, to notice being stuck
	int checkTime;
	int freeUntil;                     ///< getting itself free until then
	float freeYaw;                     ///< in this direction, from the way it wants to go
	int tries;                         ///< how often in a row
	int movedTime;                     ///< when it last moved at a fair speed
	int waitSince;                     ///< letting someone else through first, since then
	int stuck;                         ///< how often, since it left
	int doorTime;                      ///< when it last tried a door
	navWalker_t who;                   ///< what it may use, and how much it strays from the shortest way
	leap_t leap;                       ///< the drop, jump or ladder it is on
} walk_t;

/// How good a bot is. bots/game/skill.c has the levels.
typedef struct
{
	const char *name;
	int reaction;  ///< ms until it notices an enemy in plain sight
	float turn;    ///< degrees a second at most
	float error;   ///< degrees it is off when it starts to aim
	float rest;    ///< degrees that remain however long it aims
	float settle;  ///< how fast it gets from the one to the other
	float head;    ///< how often it aims for the head, 0 to 1
	float view;    ///< how far to the side it notices things, in degrees
	int memory;    ///< ms it keeps an enemy in mind that it can't see
	float hears;   ///< how well, 0 to 1
	float dodge;   ///< how much it moves in a fight, 0 to 1
	float care;    ///< reloads in time, looks round corners, looks after itself, 0 to 1
	float team;    ///< looks after the others, 0 to 1
	float roam;    ///< how far it strays from the shortest way, 0 to 1
} skill_t;

#define SKILLS 5
const skill_t *Skill_Get(int level); ///< 1 to SKILLS

/// What a bot knows of another player.
typedef struct
{
	float notice;   ///< 0 to 1: at 1 it has become aware of them
	qboolean sees;  ///< now
	qboolean head;  ///< and the head in particular
	int seenTime;   ///< when it last saw or heard them, 0 for never
	int heardTime;  ///< when it last heard them, or of them
	int calledTime; ///< when it last told the others
	vec3_t at;      ///< where that was (the game's origin)
	vec3_t speed;
} sight_t;

/// Where a bot looks.
typedef struct
{
	float yaw, pitch;
	float wantYaw, wantPitch;
	float haste;    ///< 0 to 1: how much of its turning speed it uses
	float noise[2]; ///< the hand is never still
} look_t;

/// What a bot can set out to do.
typedef enum
{
	DO_NOTHING,
	// For the team: what the map asks for.
	DO_BUILD,   ///< construct something, or repair a vehicle
	DO_BLOW,    ///< plant dynamite and arm it
	DO_DEFUSE,
	DO_FLAG,    ///< take a flag that decides where a team starts
	DO_TAKE,    ///< steal what the others guard
	DO_BRING,   ///< carry it to where it belongs
	DO_RETURN,  ///< touch our own that lies about
	DO_RIDE,    ///< stay near our vehicle, so that it moves
	// Around those.
	DO_COVER,   ///< stand by while a comrade works
	DO_GUARD,   ///< hold a place the enemy wants
	// For someone in particular.
	DO_REVIVE, DO_HEAL, DO_SUPPLY,
	DO_MEND,    ///< get health or ammunition for itself
	DO_HUNT,    ///< go and look where an enemy was last seen or heard
	DO_MINE,    ///< lay a mine on the enemy's way
	DO_KINDS
} doing_t;

/// Something the map asks a team for. Worked out anew twice a second from the map's own entities.
typedef struct
{
	doing_t kind;
	team_t team;
	int ent;             ///< the trigger, flag or thing
	int target;          ///< what is built or blown up
	float value;
	vec3_t mins, maxs;   ///< where one has to stand
	vec3_t spots[4];     ///< places in there
	int spotCount, spotTime;
} objective_t;

typedef struct
{
	doing_t kind;
	int ent, target;
	vec3_t mins, maxs;
	vec3_t at;           ///< where to go (feet)
	vec3_t watch;        ///< where to look once there
	float value;
	int since, until;    ///< until: when it thinks again
	int stage;
} task_t;

/// A grenade it is about to throw.
typedef struct
{
	weapon_t weapon; ///< WP_NONE for none
	float yaw, pitch;
	int fuse;        ///< lets go when this much is left of it (ms)
	int since;
	qboolean held;   ///< the pin is out
	int nextTime;
} toss_t;

typedef struct
{
	qboolean ours;
	qboolean alive;
	int level;                         ///< of skill
	walk_t walk;
	look_t look;
	sight_t sight[MAX_CLIENTS];
	int lookTime;                      ///< when it next looks round for enemies

	int enemy;                         ///< whom it fights, or -1
	int enemyTime;                     ///< since when
	int aimTime;                       ///< since when it sees that one without a break
	qboolean forHead;
	int burstUntil, pauseUntil;
	int dodgeUntil;
	float dodgeSide;                   ///< -1 or 1
	int lastHealth;
	int hurtTime;
	vec3_t hurtFrom;

	toss_t toss;
	task_t task;
	int thinkTime;                     ///< when it next asks itself what to do
	int goalSerial;                    ///< the goal it knows; it gets a new one when the setting changes
	int retryTime;
	int deadTime, giveUpTime;          ///< when it died, and how long it waits for a medic
	qboolean arrived;
} bot_t;

/// The way finder of this map. NULL while it is being worked out, or when it can't be.
extern nav_t *botNav;
extern bot_t bots[MAX_CLIENTS];

/// What this player may use on the way: its team's doors, and so on.
int Walk_Allowed(const gentity_t *ent);
/// Turns a direction on the map into the keys for it, whatever way the bot looks. @p speed is a part of its full speed.
void Walk_Press(float yaw, const vec3_t dir, float speed, usercmd_t *cmd);

void Leap_Start(leap_t *leap, const navCorner_t *from, const navCorner_t *to, int now);
/// Someone else is on this ladder.
qboolean Leap_Busy(const gentity_t *ent, const navCorner_t *from, const navCorner_t *to);
/// Fills in the command for this moment. Sets going to qfalse at the end, whether it worked or not.
void Leap_Think(leap_t *leap, const gentity_t *ent, look_t *look, qboolean fighting, usercmd_t *cmd, int now);
/// Forgets which ways failed: another map.
void Leap_Reset(void);
/// Opens the ways again that were closed because bots failed on them.
void Leap_Reopen(int now);
void Walk_To(walk_t *w, gentity_t *ent, const vec3_t goal, int now);
/// Fills in the command for this moment. Returns qtrue on arrival.
qboolean Walk_Think(bot_t *bot, gentity_t *ent, qboolean fighting, usercmd_t *cmd, int now);

/// The eyes of a player.
void See_Eyes(const gentity_t *ent, vec3_t out);
/// Takes note of who shoots and who runs. Once for all bots, each frame.
void See_Listen(int now);
/// Looks and listens for enemies.
void See_Think(bot_t *bot, const gentity_t *ent, int now);

/// Turns towards something, and says how far off it still is, in degrees.
void Look_At(look_t *look, const vec3_t from, const vec3_t at, float haste);
void Look_Turn(look_t *look, const skill_t *skill, float seconds);
float Look_Off(const look_t *look, const vec3_t from, const vec3_t at);

/// Picks an enemy, aims, fires, and picks a weapon. Returns qtrue while it fights.
qboolean Fight_Think(bot_t *bot, gentity_t *ent, usercmd_t *cmd, int now);
/// Changes the direction it walks in, to be harder to hit. @p dir is of length 1, or 0 when it stands.
void Fight_Dodge(bot_t *bot, const gentity_t *ent, vec3_t dir, int now);
/// The best weapon it has for a distance.
weapon_t Fight_Weapon(const gentity_t *ent, float distance);
/// Rounds in the weapon, and rounds left for it.
int Fight_Clip(const gentity_t *ent, weapon_t weapon);
int Fight_Ammo(const gentity_t *ent, weapon_t weapon);

/// Throws a grenade when one is of use. Returns qtrue while it has one in hand; nothing else fits in between.
qboolean Throw_Think(bot_t *bot, const gentity_t *ent, usercmd_t *cmd, int now);
/// Runs from what is about to go off nearby. Returns qtrue while it does.
qboolean Throw_Flee(bot_t *bot, const gentity_t *ent, usercmd_t *cmd, int now);

/// This engineer could lay one now.
qboolean Mine_Wanted(const bot_t *bot, const gentity_t *ent);
/// Picks a place for it. Looks for a way, so not every frame.
qboolean Mine_Choose(const gentity_t *ent, vec3_t out);
/// There is still one to lay or to arm at the place of the task.
qboolean Mine_Holds(const bot_t *bot, const gentity_t *ent);
/// The one that lies there but is not armed. NULL for none.
gentity_t *Mine_ToArm(const bot_t *bot, const gentity_t *ent);

/// Works out what the map asks for. Once for all bots, each frame; it does little most of the time.
void Aims_Update(int now);
extern objective_t aims[];
extern int aimCount;
/// Picks what to do next. Returns qfalse when there is nothing.
qboolean Task_Choose(bot_t *bot, gentity_t *ent, int now);
/// Still worth doing.
qboolean Task_Holds(const bot_t *bot, const gentity_t *ent);
/// A medic is on the way to this one.
qboolean Task_Awaited(int num);
/// Does it, once there. Returns qtrue while the hands or the eyes are busy with it.
qboolean Act_Think(bot_t *bot, gentity_t *ent, usercmd_t *cmd, int now);
/// Near enough to begin, although it has not reached the exact place yet.
qboolean Act_Early(const bot_t *bot, const gentity_t *ent);
/// The player's box touches this one.
qboolean Act_Within(const gentity_t *ent, const vec3_t mins, const vec3_t maxs);
/// Dynamite near a place: of this team, armed or not. NULL for none.
gentity_t *Act_Dynamite(const vec3_t mins, const vec3_t maxs, team_t team, qboolean armed);
/// The special charge of its class is ready for this weapon.
qboolean Act_Charged(const gentity_t *ent, weapon_t weapon);

void Roster_Init(void);
void Roster_Update(void);
int Roster_Wanted(void);
/// Adds or removes one bot, when there are not as many as asked for.
void Roster_Keep(void);
int Roster_LackingClass(gentity_t *ent, team_t team);
weapon_t Roster_PickWeapon(gentity_t *ent, int class, team_t team);

void Bots_Init(void);
void Bots_Shutdown(void);
void Bots_Frame(int now);
void Bots_ClientConnected(int clientNum, qboolean isBot);
void Bots_ClientGone(int clientNum);

#endif
