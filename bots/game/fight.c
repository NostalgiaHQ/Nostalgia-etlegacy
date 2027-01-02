/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file fight.c
 * @brief Whom to fight, where to aim, when to fire, with what, and how not to be hit.
 *
 * A bot aims with an error that shrinks while it follows a player and grows again when that one turns or hides. How
 * large it is, and how fast it shrinks, is its skill. The shots themselves spread by the game's own rules.
 */
#include "bots.h"
#ifdef FEATURE_SERVERMDX
#include "../../src/game/g_mdx.h"
#endif

#define LOST        1500  // still on guard for this long after losing sight (ms)
#define WARY        1400.f // looks round for someone it hears nearer than this
#define UNSTEADY    0.35f // how slowly the hand drifts, in seconds
#define FLAME_FAR   460.f // the flames reach a little farther
#define LOOK_ROUND  900   // ms, after hearing them
#define SHORT_ARMS  1900.f // further than this nobody is a danger at once
#define HEAD_FAR    1800.f // the best aim for the head up to this far, the others less: who misses a head far away hits nothing
#define NECK        3.f    // below the middle of the head: what goes low still hits
#define FINE        700.f
#define AT_IT       140.f // as near as one has to be to a charge to defuse it, and a little more
#define SWITCH      1.35f // another enemy has to matter this much more to change over

/// What keeps one from firing at the enemy it sees.
enum { FIRES, PRESSES, RELOADS, CHANGES, PAUSES, OFF_MARK, IN_THE_WAY, IS_BUSY, HOLDS = IS_BUSY + 6 };
static int held[SKILLS][HOLDS]; // ms, by level

#define SINGLE_SHOT (WEAPON_FIRING_MODE_SEMI_AUTOMATIC | WEAPON_FIRING_MODE_MANUAL)

void Fight_Count(const bot_t *bot, const gentity_t *ent, const usercmd_t *cmd, qboolean presses, int busy)
{
	const int state = ent->client->ps.weaponstate;
	int       why   = bot->holds;

	if (bot->enemy < 0 || !bot->sight[bot->enemy].sees)
	{
		return;
	}
	if (presses || (busy && (busy == 4 || !(cmd->buttons & BUTTON_ATTACK))))
	{
		why = presses ? PRESSES : IS_BUSY + busy - 1;
	}
	else if (state == WEAPON_RELOADING || state == WEAPON_RAISING || state == WEAPON_DROPPING || state == WEAPON_RAISING_TORELOAD || state == WEAPON_DROPPING_TORELOAD)
	{
		why = state == WEAPON_RAISING || state == WEAPON_DROPPING ? CHANGES : RELOADS;
	}
	else if (cmd->buttons & BUTTON_ATTACK)
	{
		why = FIRES;
	}
	held[MAX(1, MIN(SKILLS, bot->level)) - 1][why] += level.time - level.previousTime;
}

void Fight_Report(void)
{
	static const char *const names[HOLDS] = { "fires", "has its hands full", "reloads", "changes weapon", "pauses", "off the mark", "something in the way", "with the binoculars", "with a heavy weapon", "with a satchel", "with a grenade", "at a machine gun", "flees" };
	int                      i, k;

	for (i = 0; i < SKILLS; i++)
	{
		int sum = 0;

		for (k = 0; k < HOLDS; k++)
		{
			sum += held[i][k];
		}
		for (k = 0; k < HOLDS && sum; k++)
		{
			G_Printf("bots: level %d with an enemy in sight: %s %.1f %%\n", i + 1, names[k], 100.f * held[i][k] / sum);
		}
	}
	Com_Memset(held, 0, sizeof(held));
}

int Fight_Clip(const gentity_t *ent, weapon_t weapon)
{
	return ent->client->ps.ammoclip[GetWeaponTableData(weapon)->clipIndex];
}

int Fight_Ammo(const gentity_t *ent, weapon_t weapon)
{
	return GetWeaponTableData(weapon)->useClip ? ent->client->ps.ammo[GetWeaponTableData(weapon)->ammoIndex] : 0;
}

int Fight_Held(const gentity_t *ent, weapon_t weapon)
{
	return ent->client->ps.ammo[GetWeaponTableData(weapon)->ammoIndex] + ent->client->ps.ammoclip[GetWeaponTableData(weapon)->clipIndex];
}

weapon_t Fight_ToRun(const bot_t *bot, const gentity_t *ent, int now)
{
	const weapon_t held = ent->client->ps.weapon;
	int            w;

	if (!bot->walk.going || GetWeaponTableData(held)->skillBased != SK_HEAVY_WEAPONS || (GetWeaponTableData(held)->type & WEAPON_TYPE_SET) || (ent->client->ps.eFlags & EF_PRONE)
	    || ent->client->ps.weaponDelay || (bot->enemy >= 0 && now - bot->sight[bot->enemy].seenTime < 1500))
	{
		return held;
	}
	for (w = WP_NONE + 1; w < WP_NUM_WEAPONS; w++)
	{
		if (COM_BitCheck(ent->client->ps.weapons, w) && GetWeaponTableData(w)->skillBased != SK_HEAVY_WEAPONS && (GetWeaponTableData(w)->type & (WEAPON_TYPE_PISTOL | WEAPON_TYPE_SMG)) && Fight_Held(ent, w) > 0)
		{
			return w;
		}
	}
	return held;
}

weapon_t Fight_Weapon(const gentity_t *ent, float distance)
{
	weapon_t best = WP_NONE;
	float    most = 0;
	int      w;

	for (w = WP_NONE + 1; w < WP_NUM_WEAPONS; w++)
	{
		const weaponTable_t *table = GetWeaponTableData(w);
		float               value  = 0;

		if (!COM_BitCheck(ent->client->ps.weapons, w) || (table->type & (WEAPON_TYPE_SCOPED | WEAPON_TYPE_SET)))
		{
			continue;
		}
		if (table->type & WEAPON_TYPE_MELEE)
		{
			value = 1;
		}
		else if (table->type & WEAPON_TYPE_BEAM)
		{
			value = distance < FLAME_FAR && Fight_Held(ent, w) > 0 ? 130 : 0;
		}
		else if (!(table->type & (WEAPON_TYPE_PISTOL | WEAPON_TYPE_SMG | WEAPON_TYPE_RIFLE | WEAPON_TYPE_MG)) || Fight_Clip(ent, w) + Fight_Ammo(ent, w) <= 0)
		{
			continue;
		}
		else
		{
			value = table->type & WEAPON_TYPE_SMG ? (distance < 1300 ? 100 : 70) : table->type & WEAPON_TYPE_RIFLE ? (distance < 500 ? 60 : 90) : table->type & WEAPON_TYPE_MG ? 45 : 40;
			if (!Fight_Clip(ent, w))
			{
				value *= distance < 700 ? 0.3f : 0.7f; // no time to reload with someone this close
			}
			if (w == ent->client->ps.weapon)
			{
				value += 5;
			}
			else if (GetWeaponTableData(ent->client->ps.weapon)->type & WEAPON_TYPE_RIFLENADE && GetWeaponTableData(ent->client->ps.weapon)->weapAlts == w)
			{
				value *= distance < FINE ? 0.35f : 0.7f; // the grenade has to come off it first: two seconds
			}
		}
		if (value > most)
		{
			most = value;
			best = w;
		}
	}
	return best;
}

/// How much an enemy in sight matters.
static float threat(const bot_t *bot, const gentity_t *ent, int num, int now)
{
	const gentity_t *other   = &g_entities[num];
	const float     distance = Distance(ent->client->ps.origin, other->client->ps.origin);
	float           value    = 1000 / (distance + 300);

	if (ent->client->lasthurt_client == num && now - bot->hurtTime < 3000)
	{
		value *= 1.6f;
	}
	if (other->client->ps.powerups[PW_REDFLAG] || other->client->ps.powerups[PW_BLUEFLAG])
	{
		value *= 2.5f; // carries what we want back
	}
	if (other->health < 50)
	{
		value *= 1.2f;
	}
	if (Mount_StaysPut(other))
	{
		value *= distance > FINE ? 3.2f : 1.8f; // stands still, and does the most harm, from far away above all
	}
	if ((bot->task.kind == DO_COVER || bot->task.kind == DO_GUARD) && (other->client->ps.weapon == WP_PLIERS || other->client->ps.weapon == WP_DYNAMITE) && Act_Within(other, bot->task.mins, bot->task.maxs))
	{
		value *= 2.5f; // has his hands on what this one is there for
	}
	else if (bot->task.kind == DO_COVER && Distance(other->client->ps.origin, bot->task.watch) < AT_IT)
	{
		value *= 3; // right at the charge it has to keep them from
	}
	return num == bot->enemy ? value * SWITCH : value;
}

static void chooseEnemy(bot_t *bot, const gentity_t *ent, int now)
{
	const skill_t *skill = Skill_Get(bot->level);
	int           i, best = -1;
	float         most = 0;

	for (i = 0; i < level.numConnectedClients; i++)
	{
		const int num = level.sortedClients[i];

		if (bot->sight[num].sees)
		{
			const float value = threat(bot, ent, num, now);

			if (value > most)
			{
				most = value;
				best = num;
			}
		}
	}
	if (best < 0 && bot->enemy >= 0 && bot->sight[bot->enemy].seenTime && now - bot->sight[bot->enemy].seenTime < skill->memory)
	{
		return; // keeps the one it lost in mind
	}
	if (best != bot->enemy)
	{
		bot->enemy     = best;
		bot->enemyTime = now;
		bot->aimTime   = now;
		bot->forHead   = random() < skill->head ? qtrue : qfalse;
	}
}

/// Flames spread: nobody of its own side may be anywhere before it.
static qboolean flameSpares(const gentity_t *ent, const vec3_t eyes, const vec3_t forward)
{
	int i;

	for (i = 0; i < level.numConnectedClients; i++)
	{
		const gentity_t *mate = &g_entities[level.sortedClients[i]];
		vec3_t          way;

		if (mate == ent || mate->health <= 0 || mate->client->sess.sessionTeam != ent->client->sess.sessionTeam)
		{
			continue;
		}
		VectorSubtract(mate->client->ps.origin, eyes, way);
		if (VectorNormalize(way) < FLAME_FAR + 150 && DotProduct(way, forward) > 0.85f)
		{
			return qfalse;
		}
	}
	return qtrue;
}

/// Nobody of its own side is in the line of fire, and nothing solid.
static qboolean mayFire(const bot_t *bot, const gentity_t *ent, const gentity_t *other, const vec3_t eyes, float distance)
{
	vec3_t    angles, forward, end;
	trace_t   tr;
	gentity_t *hit;

	VectorSet(angles, bot->look.pitch, bot->look.yaw, 0);
	AngleVectors(angles, forward, NULL, NULL);
	if (GetWeaponTableData(ent->client->ps.weapon)->type & WEAPON_TYPE_BEAM && !flameSpares(ent, eyes, forward))
	{
		return qfalse;
	}
	VectorMA(eyes, distance + 100, forward, end);
	trap_Trace(&tr, eyes, NULL, NULL, end, ent->s.number, MASK_SHOT);
	hit = &g_entities[tr.entityNum];
	if (tr.entityNum < MAX_CLIENTS)
	{
		return hit->client->sess.sessionTeam != ent->client->sess.sessionTeam || hit->health <= 0 ? qtrue : qfalse;
	}
	return hit == other || tr.fraction * (distance + 100) > distance - 80 ? qtrue : qfalse;
}

/// Lets the hand drift: two numbers that wander around 0, about 1 large.
static void drift(look_t *look, float seconds)
{
	const float keep = seconds / UNSTEADY, push = (float)sqrt(2 * keep);
	int         i;

	for (i = 0; i < 2; i++)
	{
		look->noise[i] += -look->noise[i] * keep + push * (crandom() + crandom() + crandom());
	}
}

/// The middle of somebody's head, as everyone sees it: it leans and bobs with the way they move.
static void headOf(gentity_t *other, vec3_t out)
{
	vec3_t forward, right;

#ifdef FEATURE_SERVERMDX
	if (g_realHead.integer & 1)
	{
		grefEntity_t body;

		mdx_gentity_to_grefEntity(other, &body, level.time);
		mdx_head_position(other, &body, out);
		return;
	}
#endif
	AngleVectors(other->client->ps.viewangles, forward, right, NULL);
	VectorMA(other->client->ps.origin, 5, forward, out);
	VectorMA(out, 5, right, out);
	out[2] = other->client->ps.origin[2] + 22 + (other->client->ps.pm_flags & PMF_DUCKED ? (other->client->ps.crouchViewHeight - 12) / 2 : other->client->ps.viewheight / 2);
}

static void aim(bot_t *bot, const gentity_t *ent, const vec3_t eyes, usercmd_t *cmd, int now)
{
	const skill_t *skill = Skill_Get(bot->level);
	const sight_t *sight = &bot->sight[bot->enemy];
	gentity_t     *other = &g_entities[bot->enemy];
	const float   since  = (now - bot->aimTime) / 1000.f;
	const float   far    = Distance(eyes, other->client->ps.origin);
	vec3_t        at, way, across;
	float         distance, error, rest, sideways, off, wide;
	qboolean      single;

	// Where that one must be by now, going by the last look.
	VectorMA(sight->at, MIN(0.4f, (now - sight->seenTime) / 1000.f), sight->speed, at);
	if (sight->sees && sight->head && ((bot->forHead && far < HEAD_FAR * skill->head) || !sight->chest || other->client->ps.eFlags & EF_PRONE))
	{
		vec3_t head;

		headOf(other, head);
		VectorSubtract(head, other->client->ps.origin, head);
		VectorAdd(at, head, at);
		at[2] -= NECK;
	}
	else
	{
		at[2] += other->client->ps.viewheight + (other->client->ps.eFlags & EF_PRONE ? -4 : -20);
	}
	VectorSubtract(at, eyes, way);
	distance = VectorNormalize(way);

	// Someone who runs across is harder to follow than one who comes nearer.
	VectorMA(sight->speed, -DotProduct(sight->speed, way), way, across);
	sideways = RAD2DEG(VectorLength(across) / MAX(distance, 100));
	rest     = skill->rest * (distance > FINE ? MAX(0.25f, FINE / distance) : 1); // the smaller the mark, the finer one aims
	error    = rest + (skill->error - rest) * (float)exp(-skill->settle * since) + sideways * 0.05f * skill->rest;
	error   *= 1 + 0.3f * MIN(1, VectorLength(ent->client->ps.velocity) / 250) + (ent->client->ps.groundEntityNum == ENTITYNUM_NONE ? 0.8f : 0);
	Look_At(&bot->look, eyes, at, 1);
	bot->look.wantYaw   += error * bot->look.noise[0];
	bot->look.wantPitch += error * bot->look.noise[1] * 0.6f;

	bot->holds = PAUSES;
	if (now < bot->pauseUntil || !sight->sees)
	{
		return;
	}
	off  = Look_Behind(&bot->look); // it believes it is on the mark, wrong as that may be
	wide = RAD2DEG(atan2(18, distance)) + 0.8f + 2.2f * (1 - skill->care);
	wide *= ent->client->buttons & BUTTON_ATTACK ? 1.5f : 1; // goes on with what it has begun
	wide += GetWeaponTableData(ent->client->ps.weapon)->type & WEAPON_TYPE_BEAM ? 6 : Mount_Mans(ent) ? 1.5f : 0;
	bot->holds = off > wide ? OFF_MARK : IN_THE_WAY;
	if (off > wide || !mayFire(bot, ent, other, eyes, distance))
	{
		return;
	}
	if (Mount_Mans(ent))
	{
		cmd->buttons |= BUTTON_ATTACK; // as long as it stays cool: mount.c
		return;
	}
	bot->holds = PAUSES;
	if (now >= bot->burstUntil)
	{
		// Short bursts at a distance: the spread grows with every shot.
		if (bot->burstUntil && distance > 900 && now - bot->burstUntil < 200)
		{
			bot->pauseUntil = now + 60 + (int)(90 * random());
			bot->burstUntil = 0;
			return;
		}
		bot->burstUntil = now + (distance > 900 ? 800 : 1500) + rand() % 200;
	}
	single = GetWeaponTableData(ent->client->ps.weapon)->firingMode & SINGLE_SHOT ? qtrue : qfalse;
	if (!single || !(ent->client->buttons & BUTTON_ATTACK))
	{
		cmd->buttons |= BUTTON_ATTACK;
	}
}

static void takeWeapon(const bot_t *bot, const gentity_t *ent, qboolean fighting, usercmd_t *cmd, int now)
{
	const skill_t  *skill = Skill_Get(bot->level);
	const float    distance = bot->enemy >= 0 ? Distance(ent->client->ps.origin, bot->sight[bot->enemy].at) : 800;
	const weapon_t carries  = fighting || bot->enemy >= 0 ? WP_NONE : Throw_Carries(bot, ent);
	const weapon_t weapon   = carries != WP_NONE ? carries : Fight_Weapon(ent, fighting ? distance : 1000);

	if (weapon == WP_NONE)
	{
		return;
	}
	cmd->weapon = weapon;
	if (weapon == ent->client->ps.weapon && GetWeaponTableData(weapon)->useClip && Fight_Ammo(ent, weapon) > 0 && ent->client->ps.weaponstate == WEAPON_READY)
	{
		const int clip = Fight_Clip(ent, weapon), full = GetWeaponTableData(weapon)->maxClip;

		// The careful reload whenever nobody is about, the others when the last round is gone.
		if (!clip || (!fighting && clip < full * (0.2f + 0.6f * skill->care)))
		{
			cmd->wbuttons |= WBUTTON_RELOAD;
		}
	}
}

/// Looks where it heard someone, or was told of someone, if that is not behind a wall right beside it.
static qboolean lookRound(bot_t *bot, const gentity_t *ent, const vec3_t eyes, int now)
{
	const skill_t *skill   = Skill_Get(bot->level);
	float         nearest = WARY * (0.3f + 0.7f * skill->care);
	int           i, who = -1;
	trace_t       tr;

	if (!bot->walk.going && bot->task.kind != DO_GUARD && bot->task.kind != DO_COVER && bot->task.kind != DO_RIDE)
	{
		return qfalse; // has its hands full
	}
	for (i = 0; i < level.maxclients; i++)
	{
		const sight_t *sight = &bot->sight[i];

		if (sight->heardTime && sight->seenTime && now - sight->heardTime < LOOK_ROUND && Distance(sight->at, eyes) < nearest)
		{
			nearest = Distance(sight->at, eyes);
			who     = i;
		}
	}
	if (who < 0)
	{
		return qfalse;
	}
	trap_Trace(&tr, eyes, NULL, NULL, bot->sight[who].at, ent->s.number, CONTENTS_SOLID);
	if (tr.fraction * nearest < 200)
	{
		return qfalse;
	}
	Look_At(&bot->look, eyes, bot->sight[who].at, 0.6f);
	return qtrue;
}

/// Has somewhere to be: fires as it runs, and stops for a steady shot only now and then.
static qboolean pushesOn(const bot_t *bot, int now)
{
	if (!bot->walk.going || (now / 900 + (int)(bot - bots)) % 4 == 0)
	{
		return qfalse;
	}
	switch (bot->task.kind)
	{
	case DO_BUILD:
	case DO_BLOW:
	case DO_DEFUSE:
	case DO_FLAG:
	case DO_TAKE:
	case DO_BRING:
	case DO_RETURN:
	case DO_PRESS:
	case DO_RIDE:
	case DO_REVIVE:
		return qtrue;
	case DO_COVER:
	case DO_ESCORT:
		return bot->attacks;
	default:
		return qfalse;
	}
}

/// Came to do something with its hands.
static qboolean hasWork(const bot_t *bot)
{
	return bot->task.kind == DO_BUILD || bot->task.kind == DO_BLOW || bot->task.kind == DO_DEFUSE || bot->task.kind == DO_PRESS || bot->task.kind == DO_REVIVE ? qtrue : qfalse;
}

/// So far away that getting the work done is worth more than firing back.
static qboolean leavesIt(const bot_t *bot, const gentity_t *ent)
{
	return hasWork(bot) && Distance(ent->client->ps.origin, bot->sight[bot->enemy].at) > SHORT_ARMS ? qtrue : qfalse;
}

qboolean Fight_Think(bot_t *bot, gentity_t *ent, usercmd_t *cmd, int now)
{
	vec3_t   eyes;
	qboolean fighting;

	chooseEnemy(bot, ent, now);
	drift(&bot->look, (level.time - level.previousTime) / 1000.f);
	if (Mount_Mans(ent))
	{
		Mount_Muzzle(ent, eyes);
	}
	else
	{
		See_Eyes(ent, eyes);
	}
	fighting = bot->enemy >= 0 && now - bot->sight[bot->enemy].seenTime < LOST ? qtrue : qfalse;
	if (bot->enemy >= 0 && !bot->sight[bot->enemy].sees && now - bot->sight[bot->enemy].seenTime > 250)
	{
		bot->aimTime = now; // has to find its aim again
	}
	if (fighting && leavesIt(bot, ent))
	{
		fighting = qfalse;
	}
	takeWeapon(bot, ent, fighting, cmd, now);
	if (fighting)
	{
		aim(bot, ent, eyes, cmd, now);
		if (bot->dodgeSide == 0 && !pushesOn(bot, now) && bot->sight[bot->enemy].sees && now >= bot->coverUntil && Skill_Get(bot->level)->care > 0.3f && Distance(ent->client->ps.origin, bot->sight[bot->enemy].at) > 650)
		{
			cmd->upmove = -127; // stands still for the shot: down, which steadies it and makes it a smaller mark
		}
	}
	else if (now - bot->hurtTime < 1200 && !hasWork(bot) && Distance(bot->hurtFrom, ent->client->ps.origin) < SHORT_ARMS)
	{
		vec3_t at;

		VectorCopy(bot->hurtFrom, at);
		at[2] += 20;
		Look_At(&bot->look, eyes, at, 0.8f);
		return qtrue;
	}
	else
	{
		return lookRound(bot, ent, eyes, now);
	}
	return fighting;
}

/// Somewhere near that the enemy can't see: to reload, or to stay alive.
static qboolean findCover(const bot_t *bot, const gentity_t *ent, const vec3_t feet, vec3_t out)
{
	const gentity_t *other = &g_entities[bot->enemy];
	vec3_t          eyes;
	float           best = 1e9f;
	int             i;

	See_Eyes(other, eyes);
	for (i = 0; i < 12; i++)
	{
		const float angle = i * M_PI / 6, away = i & 1 ? 110 : 220;
		vec3_t      to, place, chest;
		trace_t     tr;

		VectorSet(to, feet[0] + cos(angle) * away, feet[1] + sin(angle) * away, feet[2]);
		if (away > best || !Nav_Place(botNav, to, 24, place) || !Nav_Straight(botNav, feet, place, NAV_WALK))
		{
			continue;
		}
		VectorCopy(place, chest);
		chest[2] += 44;
		trap_Trace(&tr, eyes, NULL, NULL, chest, other->s.number, CONTENTS_SOLID);
		if (tr.fraction < 1)
		{
			best = away;
			VectorCopy(place, out);
		}
	}
	return best < 1e9f ? qtrue : qfalse;
}

/// Goes behind something while it reloads or is badly hurt, if it knows better than to stand there.
static qboolean takesCover(bot_t *bot, const gentity_t *ent, const vec3_t feet, vec3_t dir, int now)
{
	const skill_t  *skill = Skill_Get(bot->level);
	const qboolean busy   = ent->client->ps.weaponstate == WEAPON_RELOADING ? qtrue : qfalse;
	const qboolean hurt   = ent->health < ent->client->ps.stats[STAT_MAX_HEALTH] * 0.35f ? qtrue : qfalse;
	vec3_t         to;

	if (now >= bot->coverUntil && now >= bot->coverTime && (busy || hurt))
	{
		bot->coverTime = now + 900 + rand() % 900;
		if (random() < skill->care * (busy ? 0.9f : 0.6f) && findCover(bot, ent, feet, bot->cover))
		{
			bot->coverUntil = now + (busy ? 1500 : 2500);
		}
	}
	if (now >= bot->coverUntil)
	{
		return qfalse;
	}
	VectorSubtract(bot->cover, feet, to);
	to[2] = 0;
	if (VectorNormalize(to) < 14)
	{
		VectorClear(dir);
	}
	else
	{
		VectorCopy(to, dir);
	}
	return qtrue;
}

void Fight_Dodge(bot_t *bot, const gentity_t *ent, vec3_t dir, int now)
{
	const skill_t *skill = Skill_Get(bot->level);
	vec3_t        feet, way, side, to;
	float         distance;

	if (bot->enemy < 0 || leavesIt(bot, ent) || (!bot->sight[bot->enemy].sees && now >= bot->coverUntil))
	{
		return;
	}
	VectorCopy(ent->client->ps.origin, feet);
	feet[2] -= FEET;
	if (takesCover(bot, ent, feet, dir, now))
	{
		return;
	}
	VectorSubtract(bot->sight[bot->enemy].at, ent->client->ps.origin, way);
	way[2]   = 0;
	distance = VectorNormalize(way);
	VectorSet(side, -way[1], way[0], 0);
	if (now >= bot->dodgeUntil)
	{
		// To and fro, never in a rhythm. Now and then it stands still, for a better aim; more so far away.
		bot->dodgeSide  = random() > skill->dodge * (distance > 1200 ? 0.6f : 1) ? 0 : random() < 0.5f ? -1 : 1;
		bot->dodgeUntil = now + 250 + (int)(700 * random());
	}
	if (bot->dodgeSide != 0)
	{
		VectorMA(feet, 40 * bot->dodgeSide, side, to);
		if (!Nav_Straight(botNav, feet, to, NAV_WALK))
		{
			bot->dodgeSide = -bot->dodgeSide;
			VectorMA(feet, 40 * bot->dodgeSide, side, to);
			if (!Nav_Straight(botNav, feet, to, NAV_WALK))
			{
				bot->dodgeSide = 0;
			}
		}
		VectorMA(dir, 1.3f * bot->dodgeSide, side, dir);
		VectorNormalize(dir);
	}
	else if (distance > 350 && !pushesOn(bot, now))
	{
		VectorClear(dir); // holds still
	}
}
