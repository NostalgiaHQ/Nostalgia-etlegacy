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
#define LISTED       70.f  ///< in the map's own list of objectives, which every player can read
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
	navShun_t shun;                    ///< where it hung just now
	int shunUntil;
	int backUntil;                     ///< makes room for someone who comes the other way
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
	qboolean chest; ///< and the chest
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
	float speed[2]; ///< degrees a second it turns now, yaw and pitch
	int glanceUntil, glanceTime; ///< looks aside until then, and does so again at that time
	float glance;   ///< in this direction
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
	DO_PRESS,   ///< use a switch: one that sets a track, or fires a gun
	DO_RIDE,    ///< stay near our vehicle, so that it moves
	// Around those.
	DO_COVER,   ///< stand by while a comrade works
	DO_GUARD,   ///< hold a place the enemy wants
	// For someone in particular.
	DO_REVIVE, DO_HEAL, DO_SUPPLY,
	DO_MEND,    ///< get health or ammunition for itself
	DO_HUNT,    ///< go and look where an enemy was last seen or heard
	DO_MINE,    ///< lay a mine on the enemy's way
	DO_ESCORT,  ///< stay with someone: he carries the prize, or asked for it
	DO_MAN,     ///< take a machine gun that stands on the map
	DO_POST,    ///< hold a place the plan of this map names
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
	float away[2];       ///< how far it is for the Axis and for the Allies from where they start, below 0 when they can't get there
	vec3_t from[2];      ///< the last bend each side comes round on its way there
	int wayTime;
	int lost[2];         ///< how often in a row no way was found, for either side
	int nearTime[2];     ///< when away was last found as short as it is
	qboolean wasClosed[2]; ///< there was none for long, so if there is one now, somebody opened it
} objective_t;

typedef struct
{
	doing_t kind;
	int ent, target;
	vec3_t mins, maxs;
	vec3_t at;           ///< where to go (feet)
	vec3_t watch;        ///< where to look once there
	vec3_t watchFrom;    ///< a post: the place the plan named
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
	qboolean aside;  ///< a comrade came in the way: it goes somewhere else
	vec3_t at;       ///< where it should come to rest
	int mark;        ///< the player a rifle grenade is meant for, or -1
	float off[2];    ///< how far off it aims that one, in degrees
	int aimTime;     ///< when it last worked out the shot anew
	int nextTime;
} toss_t;

/// The rocket it is about to fire, and the machine gun it set up.
typedef struct
{
	weapon_t rocket; ///< WP_NONE for none
	int mark;        ///< at this player
	int since, fired, nextTime;
	float off[2];    ///< how far off it aims, in degrees
	int gunTime;     ///< it does not set the gun up before
	float gunYaw;    ///< the way it points
	qboolean cools;
	int postSince, postUntil; ///< since when it stands where it can use the mortar; until when it moves up instead
	int tubeTime, tubeNext; ///< when the mortar last had something to fire at; when it guesses anew how far off to aim
} heavy_t;

/// Shells it is about to call for.
typedef struct
{
	int since;       ///< 0 for none
	int nextTime;
	vec3_t at;       ///< the ground there
} spot_t;

typedef struct
{
	qboolean ours;
	qboolean alive;
	int level;                         ///< of skill
	qboolean attacks;                  ///< goes for the side's main effort; the others hold
	walk_t walk;
	look_t look;
	sight_t sight[MAX_CLIENTS];
	int lookTime;                      ///< when it next looks round for enemies

	int enemy;                         ///< whom it fights, or -1
	int enemyTime;                     ///< since when
	int aimTime;                       ///< since when it sees that one without a break
	qboolean forHead;
	int burstUntil, pauseUntil;
	int holds;                         ///< why it does not fire at the one it sees, for the report: see fight.c
	int dodgeUntil;
	float dodgeSide;                   ///< -1 or 1
	int lastHealth;
	int hurtTime;
	vec3_t hurtFrom;
	int coverUntil, coverTime;         ///< out of the enemy's sight until then; when it next looks for such a place
	vec3_t cover;                      ///< (feet)

	toss_t toss;
	heavy_t heavy;
	spot_t spot;
	int mountTime;                     ///< it does not take a machine gun of the map before
	task_t task;
	int thinkTime;                     ///< when it next asks itself what to do
	int goalSerial;                    ///< the goal it knows; it gets a new one when the setting changes
	int retryTime;
	int mendTime;                      ///< before that it does not go for health or ammunition again: the last place gave none
	int mendSince, mendSeen, mendHas;  ///< at a cabinet: since when it gave nothing, when it was last at it, and what it had by then
	int pressSince, restUntil;         ///< pushes on at the end of its way without moving; lets go until then
	int stillSince;                    ///< when it last got anywhere
	vec3_t stillAt;
	int sayTime;                       ///< when it next asks itself whether to call for something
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

/// Finds the mines each side knows of. Once for all bots; it does little most of the time.
void Shun_Update(int now);
/// Shells are coming down here: the first has shown everybody where.
qboolean Shun_Shelled(const vec3_t at, vec3_t middle);
/// Another match.
void Shun_Reset(void);
/// This one has just died: where many do, the others stop going.
void Shun_Fell(const gentity_t *ent, int now);
/// The places this one keeps away from. The list is good until the next call.
const navShun_t *Shun_List(const gentity_t *ent, const walk_t *w, int now, int *count);

/// Turns a step that would lead onto a known mine.
void Shun_Guard(const gentity_t *ent, const walk_t *w, float yaw, usercmd_t *cmd);

/// The eyes of a player.
void See_Eyes(const gentity_t *ent, vec3_t out);
/// Takes note of who shoots and who runs. Once for all bots, each frame.
void See_Listen(int now);
/// An enemy this one saw a moment ago, and who is far away, has a clear line to this place (feet).
qboolean See_Exposed(const bot_t *bot, const gentity_t *ent, const vec3_t at, int now);
/// Looks and listens for enemies.
void See_Think(bot_t *bot, const gentity_t *ent, int now);

/// Turns towards something, and says how far off it still is, in degrees.
void Look_At(look_t *look, const vec3_t from, const vec3_t at, float haste);
void Look_Turn(look_t *look, const skill_t *skill, float seconds);
float Look_Off(const look_t *look, const vec3_t from, const vec3_t at);
/// How far the head still is from where it wants to look, in degrees: that is all one knows of one's own aim.
float Look_Behind(const look_t *look);

/// Picks an enemy, aims, fires, and picks a weapon. Returns qtrue while it fights.
qboolean Fight_Think(bot_t *bot, gentity_t *ent, usercmd_t *cmd, int now);
/// Changes the direction it walks in, to be harder to hit. @p dir is of length 1, or 0 when it stands.
void Fight_Dodge(bot_t *bot, const gentity_t *ent, vec3_t dir, int now);
/// Counts what it makes of an enemy in sight, for the report.
void Fight_Count(const bot_t *bot, const gentity_t *ent, const usercmd_t *cmd, qboolean presses, int busy);
/// Tells those sums.
void Fight_Report(void);
/// The best weapon it has for a distance.
weapon_t Fight_Weapon(const gentity_t *ent, float distance);
/// What to have in hand on the way: the heavy weapons slow one down, and nobody gets over a wall with one.
weapon_t Fight_ToRun(const bot_t *bot, const gentity_t *ent, int now);
/// Rounds in the weapon, and rounds left for it.
int Fight_Clip(const gentity_t *ent, weapon_t weapon);
int Fight_Ammo(const gentity_t *ent, weapon_t weapon);
/// Both together. The game keeps what has no clip among the rounds.
int Fight_Held(const gentity_t *ent, weapon_t weapon);

/// What an engineer with grenades for the rifle has in hand while nobody is about, or WP_NONE: no such rifle, no charge.
weapon_t Throw_Carries(const bot_t *bot, const gentity_t *ent);
/// Throws a grenade when one is of use. Returns qtrue while it has one in hand; nothing else fits in between.
qboolean Throw_Think(bot_t *bot, const gentity_t *ent, usercmd_t *cmd, int now);
/// The soldier's rocket and machine gun. Returns qtrue while it is busy with one and must not walk.
qboolean Heavy_Think(bot_t *bot, const gentity_t *ent, usercmd_t *cmd, int now);
qboolean Heavy_Waits(bot_t *bot, const gentity_t *ent, int now);
/// The satchel this one has put down. NULL for none.
gentity_t *Satchel_Of(const gentity_t *ent);
/// It has one, and it would bring this down.
qboolean Satchel_Fits(const gentity_t *ent, const objective_t *aim);
/// Sets it off when it is time. Returns qtrue while the wire is in its hands.
qboolean Satchel_Think(const bot_t *bot, const gentity_t *ent, usercmd_t *cmd, int now);
/// Calls for shells through the binoculars. Returns qtrue while it has them up, and must not walk.
qboolean Spot_Think(bot_t *bot, gentity_t *ent, usercmd_t *cmd, int now);

/// It is behind a machine gun of the map.
qboolean Mount_Mans(const gentity_t *ent);
/// It lies behind a gun it has set up, or is behind one of the map: it goes nowhere.
qboolean Mount_StaysPut(const gentity_t *ent);
/// Where that one's rounds come from.
void Mount_Muzzle(const gentity_t *ent, vec3_t out);
/// A machine gun of the map, with one of the other side behind it, commands this place (feet). @p muzzle may be NULL.
qboolean Mount_Commands(team_t team, const vec3_t at, vec3_t muzzle);
/// What it is worth to man this one, 0 when it can't or nothing is before it; where to stand for it and where to look.
float Mount_Value(const bot_t *bot, const gentity_t *ent, int num, vec3_t stand, vec3_t watch, int now);
/// The one of its task can still be had.
qboolean Mount_Holds(const bot_t *bot, const gentity_t *ent);
/// Takes hold of it, once there.
void Mount_Take(bot_t *bot, const gentity_t *ent, usercmd_t *cmd, int now);
/// Lets it cool, watches, and leaves it when it is time. Returns qtrue while it is behind one.
qboolean Mount_Think(bot_t *bot, const gentity_t *ent, qboolean fighting, usercmd_t *cmd, int now);

/// Nobody of its own side is there, or will be in a moment.
qboolean Throw_Spares(const gentity_t *ent, const vec3_t at, float radius);
/// Nothing but sky above: bombs and shells reach it.
qboolean Throw_OpenAbove(const vec3_t at);
/// Tells how many came to be thrown, and why not the others.
void Throw_Report(void);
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
/// It is about a vehicle that has come some way already.
qboolean Aims_OnTheMove(const objective_t *aim);
/// This vehicle has got further a moment ago.
qboolean Aims_Advances(const objective_t *aim, int now);
/// Another vehicle of its side set out before this one and is not where it has to be.
qboolean Aims_HasToWait(const objective_t *aim);
/// This vehicle has come to something that its side has to blow up first.
qboolean Aims_Blocked(const objective_t *aim);
/// It is about riding a vehicle, or repairing it.
qboolean Aims_IsVehicle(const objective_t *aim);
/// It is about building one of the map's machine gun nests.
qboolean Aims_IsNest(const objective_t *aim);
#define TRODDEN 24 ///< places along that way at most
/// The way the first group of a side takes to its main effort, for one of the second group: it looks for another.
const navShun_t *Team_Trodden(const bot_t *bot, const gentity_t *ent, int *count);
/// Somebody of the other side is behind the gun whose nest is there.
qboolean Mount_IsManned(team_t team, const vec3_t mins, const vec3_t maxs);
/// A bridge to be built: an engineer goes ahead and does it, before the vehicle is there.
qboolean Aims_IsCrossing(const objective_t *aim);
/// What is to be blown up stands in a vehicle's way.
qboolean Aims_OpensWay(const objective_t *aim);
/// Somebody has just used this switch: nobody needs to for a while.
void Aims_Pressed(int ent, int now);
/// Another match.
void Aims_Reset(void);
extern objective_t aims[];
extern int aimCount;
/// Picks what to do next. Returns qfalse when there is nothing.
qboolean Task_Choose(bot_t *bot, gentity_t *ent, int now);
/// What a bot is at, for the report.
const char *Task_Name(doing_t kind);
/// Still worth doing.
qboolean Task_Holds(const bot_t *bot, const gentity_t *ent);
/// A medic is on the way to this one.
qboolean Task_Awaited(int num);
/// Does it, once there. Returns qtrue while the hands or the eyes are busy with it.
qboolean Act_Think(bot_t *bot, gentity_t *ent, usercmd_t *cmd, int now);
/// Has its hands on what matters, and goes on with it although somebody shoots.
qboolean Act_Presses(const bot_t *bot, const gentity_t *ent);
/// Near enough to begin, although it has not reached the exact place yet.
qboolean Act_Early(const bot_t *bot, const gentity_t *ent);
/// The player's box touches this one.
qboolean Act_Within(const gentity_t *ent, const vec3_t mins, const vec3_t maxs);
qboolean Act_Touches(const vec3_t feet, float wide, const gentity_t *thing);
/// Dynamite near a place: of this team, armed or not. NULL for none.
gentity_t *Act_Dynamite(const vec3_t mins, const vec3_t maxs, team_t team, qboolean armed);
/// The special charge of its class is ready for this weapon.
qboolean Act_Charged(const gentity_t *ent, weapon_t weapon);

/// The mind of each side: see team.c. Team_Update once for all bots, each frame.
void Team_Reset(void);
void Team_Update(int now);
/// Where a side starts now, one of the places.
qboolean Team_Start(team_t team, vec3_t out);
/// ms until the next of its fallen come back.
int Team_Wave(team_t team);
/// The map names the other side as the one that defends: this one has to get somewhere before the time is up.
qboolean Team_MustAttack(team_t team);
/// Its main effort. NULL for none.
const objective_t *Team_Main(team_t team);
/// The main effort of either side.
qboolean Team_IsMain(team_t team, const objective_t *aim);

// plan.c: what is special about one map. Without a plan for it nothing changes: see bots/plans/README.md
#define PLAN_WAYS 12
typedef enum
{
	UNDO_MORTAR, ///< an attacker's mortar after five minutes, fired from far behind
	UNDO_STEADY, ///< the shortest way of the last half minute counts when a main target is chosen
	UNDO_KINDS
} undo_t;
qboolean Plan_Undoes(team_t team, undo_t what);
typedef enum
{
	SPOT_SHELL, ///< where shells and planes are of use though nobody is seen there
	SPOT_SMOKE, ///< where smoke hides its own side at work
	SPOT_KINDS
} spotKind_t;
qboolean Plan_Spot(team_t team, spotKind_t kind, int which, vec3_t out); ///< counts round and round; qfalse without any
int Plan_Spots(team_t team, spotKind_t kind);
void Plan_Load(void);
void Plan_Update(team_t team, int now);
void Plan_Failed(team_t team);
float Plan_Value(team_t team, const objective_t *aim);
float Plan_Share(team_t team, float usual);
qboolean Plan_Mans(team_t team, const gentity_t *gun);
qboolean Plan_Waits(const bot_t *bot, const gentity_t *ent, int now);
int Plan_Class(const gentity_t *ent, team_t team);
int Plan_Weapon(int class, team_t team);
int Plan_Posts(team_t team);
float Plan_Post(team_t team, int post, int class, vec3_t at, vec3_t watch);
const navShun_t *Plan_Ways(team_t team, int group, int *count);
/// The main effort of either side is this near.
qboolean Team_IsMainPlace(const vec3_t at, float radius);
/// How much more, or less, an aim matters to this one than to others.
float Team_Weight(const bot_t *bot, const gentity_t *ent, const objective_t *aim, doing_t kind);
/// It should wait here for the others.
qboolean Team_Waits(const bot_t *bot, const gentity_t *ent);

/// How many of the other side are known to be there, by anyone of this one: they tell each other.
qboolean Team_IsLastCharge(const gentity_t *ent, const objective_t *aim); ///< it ticks at what ends the map, and can still be reached
int Team_Invaders(team_t team, const objective_t *aim);
/// The taste its group has in ways.
unsigned Team_Way(const bot_t *bot, const gentity_t *ent);
/// A class the side can't do without and lacks, or -1.
int Team_NeededClass(const gentity_t *ent, team_t team);

/// What someone asked for with the voice menu. See call.c.
typedef enum { CALL_NONE, CALL_MEDIC, CALL_AMMO, CALL_ENGINEER, CALL_FOLLOW } call_t;
void Call_Reset(void);
void Call_Update(int now);
/// Someone said this. Returns qfalse for a line the bots can do nothing about.
qboolean Call_Heard(gentity_t *ent, const char *id, int now);
call_t Call_Of(int num, int now);
/// This bot is the one that should come.
qboolean Call_IsHelper(int num, int bot, int now);
/// Says a line to its side, unless one was said a moment ago.
qboolean Call_Out(gentity_t *ent, const char *id, int now);

void Roster_Init(void);
void Roster_Update(void);
int Roster_Wanted(void);
/// The level a bot was given when it joined. It lasts: on each new map and restart the server connects its bots again.
int Roster_Level(int clientNum);
/// Adds or removes one bot, when there are not as many as asked for.
void Roster_Keep(void);
int Roster_LackingClass(gentity_t *ent, team_t team);
/// Comes back as another class when its side can't do without one.
void Roster_Rethink(gentity_t *ent);
weapon_t Roster_PickWeapon(gentity_t *ent, int class, team_t team);

/// Counts, for tests, how players spend their time. See tally.c.
void Tally_Init(void);
void Tally_Frame(int now);

void Bots_Init(void);
void Bots_Shutdown(void);
void Bots_Frame(int now);
void Bots_ClientConnected(int clientNum, qboolean isBot);
void Bots_ClientGone(int clientNum);
/// A player sent a command: listens for the voice menu.
void Bots_Command(int clientNum);

#endif
