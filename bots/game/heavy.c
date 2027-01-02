/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file heavy.c
 * @brief The soldier's heavy weapons: the rocket, the machine gun that is set up lying down, and the mortar. And the
 * covert's telescope, which asks for the same patience.
 */
#include "bots.h"

#define ROCKET_SPEED  2500.f
#define ROCKET_SPIN   750   // ms between the trigger and the shot; the game's DELAY_HW
#define ROCKET_NEAR   380.f // nearer than this it would hurt the one who fires
#define ROCKET_FAR    2600.f
#define ROCKET_SPARES 340.f
#define ROCKET_LONG   4000  // ms for the whole shot, else something went wrong
#define GUN_ARC       19.f  // degrees to either side that the set-up gun can turn
#define GUN_CLEAR     500.f // it has to see at least this far from down there
#define GUN_HOT       0.8f  // lets it cool from here on

#define TUBE_NEAR     1100.f // of the mortar
#define SHELLS_TURN   9000   // ms, before it goes on to the next place that the plan names
#define TUBE_FAR      6600.f // a shell flies 6800
#define TUBE_POST     7500.f // this far from what the fight is about it stops: those who fight for it are nearer
#define TUBE_BORED    20000  // ms there without anything to fire at before it moves up
#define TUBE_MOVES    6000   // ms it walks then
#define TUBE_SPARES   520.f
#define TUBE_FLIES    5.f    // seconds from the trigger to the blast
#define TUBE_PARTS    16     // of its way, each looked at as a straight line
#define TUBE_OLD      25000  // ms: older news will do when there is nothing better, people who hold a place stay about
#define FULL_RUN      256.f
#define TUBE_ARC      27.f
#define TUBE_NEWS     7000  // ms for which it is worth firing at where someone was seen
#define TUBE_PATIENCE 9000  // ms without anything to fire at before it packs up

#define SCOPE_FAR     1000.f
#define SCOPE_PAUSE   4500  // ms it stops for on its way somewhere

static weapon_t rocketOf(const gentity_t *ent)
{
	const weapon_t weapon = ent->client->sess.sessionTeam == TEAM_AXIS ? WP_PANZERFAUST : WP_BAZOOKA;

	return Act_Charged(ent, weapon) && Fight_Held(ent, weapon) > 0 ? weapon : WP_NONE;
}

static qboolean mateNear(const gentity_t *ent, const vec3_t at, float radius)
{
	int i;

	for (i = 0; i < level.numConnectedClients; i++)
	{
		const gentity_t *mate = &g_entities[level.sortedClients[i]];

		if (mate != ent && mate->health > 0 && mate->client->sess.sessionTeam == ent->client->sess.sessionTeam && Distance(mate->client->ps.origin, at) < radius)
		{
			return qtrue;
		}
	}
	return qfalse;
}

/// The ground at someone's feet, where he will be when the rocket arrives. It has to get there without hitting anything first.
static qboolean rocketAt(const bot_t *bot, const gentity_t *ent, int num, int wait, vec3_t out)
{
	const sight_t *sight = &bot->sight[num];
	const float   away   = Distance(sight->at, ent->client->ps.origin);
	vec3_t        eyes;
	trace_t       tr;

	if (away < ROCKET_NEAR || away > (Mount_StaysPut(&g_entities[num]) ? ROCKET_FAR * 1.7f : ROCKET_FAR)) // that one won't run away from it
	{
		return qfalse;
	}
	See_Eyes(ent, eyes);
	VectorMA(sight->at, MIN(1.2f, wait / 1000.f + away / ROCKET_SPEED) * 0.8f, sight->speed, out); // people turn
	out[2] = sight->at[2] - FEET + 6;
	trap_Trace(&tr, eyes, NULL, NULL, out, ent->s.number, MASK_MISSILESHOT);
	if (tr.fraction * Distance(eyes, out) < ROCKET_NEAR || (tr.entityNum != num && Distance(tr.endpos, out) > 90))
	{
		return qfalse;
	}
	return mateNear(ent, tr.endpos, ROCKET_SPARES) ? qfalse : qtrue;
}

/// This way nothing stands close before the tube, and no comrade where the rocket ends.
static qboolean pathClear(const gentity_t *ent, float yaw, float pitch)
{
	static const vec3_t mins = { -14, -14, -10 }, maxs = { 14, 14, 10 };
	const vec3_t        angles = { pitch, yaw, 0 };
	vec3_t              eyes, way, to;
	trace_t             tr;

	See_Eyes(ent, eyes);
	AngleVectors(angles, way, NULL, NULL);
	VectorMA(eyes, ROCKET_FAR, way, to);
	trap_Trace(&tr, eyes, mins, maxs, to, ent->s.number, MASK_MISSILESHOT);
	return Distance(eyes, tr.endpos) > ROCKET_NEAR && !mateNear(ent, tr.endpos, ROCKET_SPARES) ? qtrue : qfalse;
}

/// Once the trigger is pulled the game fires, whatever the hand does then: when a comrade has come before it, points it to
/// where it hurts none of them.
static void pointAside(bot_t *bot, const gentity_t *ent)
{
	static const float turns[] = { 0, 20, -20, 45, -45, 80, -80, 130, -130, 180 };
	int                i, k;

	for (i = 0; i < ARRAY_LEN(turns); i++)
	{
		for (k = 0; k < 2; k++)
		{
			const float yaw = AngleNormalize180(bot->look.yaw + turns[i]), pitch = k ? -50 : -10;

			if (pathClear(ent, yaw, pitch))
			{
				bot->look.wantYaw   = yaw;
				bot->look.wantPitch = pitch;
				bot->look.haste     = 1;
				return;
			}
		}
	}
}

/// Fires a rocket when one is of use. Returns qtrue while it is at it.
static qboolean rocket(bot_t *bot, const gentity_t *ent, usercmd_t *cmd, int now)
{
	const skill_t *skill = Skill_Get(bot->level);
	heavy_t       *heavy = &bot->heavy;
	vec3_t        eyes, at;

	if (!heavy->rocket)
	{
		if (now < heavy->nextTime || bot->enemy < 0 || !bot->sight[bot->enemy].sees || bot->walk.leap.going || ent->waterlevel > 1)
		{
			return qfalse;
		}
		heavy->nextTime = now + 300 + rand() % 400;
		if (rocketOf(ent) == WP_NONE || random() > 0.3f + 0.6f * skill->care || !rocketAt(bot, ent, bot->enemy, ROCKET_SPIN, at))
		{
			return qfalse;
		}
		heavy->rocket = rocketOf(ent);
		heavy->mark   = bot->enemy;
		heavy->since  = now;
		heavy->fired  = 0;
		heavy->off[0] = crandom() * skill->error * 0.6f;
		heavy->off[1] = crandom() * skill->error * 0.3f;
	}
	if (now - heavy->since > ROCKET_LONG || rocketOf(ent) == WP_NONE || Distance(bot->sight[heavy->mark].at, ent->client->ps.origin) < ROCKET_NEAR * 0.8f)
	{
		heavy->rocket   = WP_NONE; // gone, or no longer wise
		heavy->nextTime = now + 1500;
		return qfalse;
	}
	See_Eyes(ent, eyes);
	cmd->weapon    = heavy->rocket;
	cmd->wbuttons &= ~WBUTTON_RELOAD;
	cmd->buttons  &= ~BUTTON_ATTACK;
	if (!heavy->fired)
	{
		if (!rocketAt(bot, ent, heavy->mark, ROCKET_SPIN, at))
		{
			return qtrue;
		}
		Look_At(&bot->look, eyes, at, 1);
		bot->look.wantYaw   += heavy->off[0];
		bot->look.wantPitch += heavy->off[1];
		if (ent->client->ps.weapon != heavy->rocket || Look_Off(&bot->look, eyes, at) >= 4 + skill->error || !pathClear(ent, bot->look.yaw, bot->look.pitch))
		{
			return qtrue;
		}
		heavy->fired = now;
	}
	else if (!pathClear(ent, bot->look.yaw, bot->look.pitch))
	{
		pointAside(bot, ent); // somebody ran before it
	}
	else if (rocketAt(bot, ent, heavy->mark, MAX(0, ROCKET_SPIN - (now - heavy->fired)), at))
	{
		Look_At(&bot->look, eyes, at, 1);
		bot->look.wantYaw   += heavy->off[0];
		bot->look.wantPitch += heavy->off[1];
	}
	else
	{
		bot->look.wantYaw   = bot->look.yaw; // he is gone: holds it where it points
		bot->look.wantPitch = bot->look.pitch;
	}
	cmd->buttons |= BUTTON_ATTACK;
	return qtrue;
}

static weapon_t gunOf(const gentity_t *ent)
{
	const weapon_t weapon = ent->client->sess.sessionTeam == TEAM_AXIS ? WP_MOBILE_MG42 : WP_MOBILE_BROWNING;

	return COM_BitCheck(ent->client->ps.weapons, weapon) && Fight_Held(ent, weapon) > 0 ? weapon : WP_NONE;
}

/// From down there it sees far enough the way it has to watch.
static qboolean clearBelow(const gentity_t *ent, const vec3_t watch)
{
	vec3_t  from, way, to;
	trace_t tr;

	VectorCopy(ent->client->ps.origin, from);
	from[2] += -FEET + 14;
	VectorSubtract(watch, from, way);
	way[2] = MAX(-60, MIN(60, way[2]));
	VectorNormalize(way);
	VectorMA(from, GUN_CLEAR, way, to);
	trap_Trace(&tr, from, NULL, NULL, to, ent->s.number, MASK_SHOT);
	return tr.fraction == 1.f || tr.entityNum < MAX_CLIENTS ? qtrue : qfalse;
}

/// Lies down behind the gun while it holds a place, and gets up again when there is something else to do.
static qboolean gun(bot_t *bot, const gentity_t *ent, usercmd_t *cmd, int now)
{
	const playerState_t *ps    = &ent->client->ps;
	heavy_t             *heavy = &bot->heavy;
	const weapon_t      weapon = gunOf(ent);
	const weapon_t      set    = weapon == WP_NONE ? WP_NONE : GetWeaponTableData(weapon)->weapAlts;
	const qboolean      isSet  = ps->weapon == WP_MOBILE_MG42_SET || ps->weapon == WP_MOBILE_BROWNING_SET ? qtrue : qfalse;
	const qboolean      lies   = ps->eFlags & EF_PRONE ? qtrue : qfalse;
	const qboolean      holds  = !bot->walk.going && (bot->task.kind == DO_GUARD || bot->task.kind == DO_COVER) ? qtrue : qfalse;
	const float         *watch = bot->enemy >= 0 ? bot->sight[bot->enemy].at : bot->task.watch;
	vec3_t              eyes, way;
	float               yaw;

	if (!isSet && !lies && (weapon == WP_NONE || !holds || now < heavy->gunTime))
	{
		return qfalse;
	}
	See_Eyes(ent, eyes);
	VectorSubtract(watch, eyes, way);
	yaw = RAD2DEG(atan2(way[1], way[0]));
	if (!isSet && !lies && (VectorCompare(watch, vec3_origin) || !clearBelow(ent, watch)))
	{
		heavy->gunTime = now + 3000;
		return qfalse;
	}
	cmd->wbuttons &= ~WBUTTON_RELOAD;
	cmd->upmove    = 0;
	if (weapon == WP_NONE || !holds || (isSet && fabs(AngleNormalize180(yaw - heavy->gunYaw)) > GUN_ARC) || (now - bot->hurtTime < 400 && !(bot->enemy >= 0 && bot->sight[bot->enemy].sees)))
	{
		// Takes the gun up first; then it can stand.
		heavy->gunTime = now + 2500;
		if (isSet)
		{
			cmd->weapon = GetWeaponTableData(ps->weapon)->weapAlts;
		}
		else
		{
			cmd->upmove = 127;
		}
		return qtrue;
	}
	cmd->weapon = isSet || lies ? set : weapon;
	if (!lies)
	{
		bot->look.wantYaw = yaw;
		if (ps->weapon == weapon && ps->weaponstate == WEAPON_READY && fabs(AngleNormalize180(bot->look.yaw - yaw)) < 6)
		{
			cmd->wbuttons |= WBUTTON_PRONE;
			heavy->gunTime = now + 1500; // no room to lie down here: later
			heavy->gunYaw  = yaw;
		}
		return qtrue;
	}
	if (!isSet)
	{
		cmd->buttons &= ~BUTTON_ATTACK;
		return qtrue;
	}
	if (ps->curWeapHeat > 255 * GUN_HOT || (heavy->cools && ps->curWeapHeat > 100))
	{
		heavy->cools  = qtrue;
		cmd->buttons &= ~BUTTON_ATTACK;
	}
	else
	{
		heavy->cools = qfalse;
	}
	if (!Fight_Clip(ent, weapon))
	{
		cmd->wbuttons |= WBUTTON_RELOAD;
	}
	return qtrue;
}

static weapon_t tubeOf(const gentity_t *ent)
{
	const weapon_t weapon = ent->client->sess.sessionTeam == TEAM_AXIS ? WP_MORTAR2 : WP_MORTAR;

	return COM_BitCheck(ent->client->ps.weapons, weapon) && Fight_Held(ent, weapon) > 0 ? weapon : WP_NONE;
}

/// The view with which a shell comes down there. The game fires 60 degrees above the view, forward twice as hard as up.
static qboolean tubeView(const gentity_t *ent, const vec3_t at, float *yaw, float *pitch)
{
	const float *from = ent->client->ps.origin;
	const float flat  = (float)sqrt(Square(at[0] - from[0]) + Square(at[1] - from[1])), high = at[2] - from[2];
	float       best  = 120, up;

	for (up = 46; up <= 86; up += 0.5f)
	{
		const float rise = 1650 * sin(DEG2RAD(up)), root = rise * rise - 1600 * high;
		const float off  = root < 0 ? 1e9f : fabs(3300 * cos(DEG2RAD(up)) * (rise + (float)sqrt(root)) / 800 - flat);

		if (off < best)
		{
			best   = off;
			*pitch = 60 - up;
		}
	}
	*yaw = RAD2DEG(atan2(at[1] - from[1], at[0] - from[0]));
	return best < 120 ? qtrue : qfalse;
}

/// A comrade is there, or will be by the time the shell comes down.
static qboolean mateSoon(const gentity_t *ent, const vec3_t at, float radius, float seconds)
{
	int i;

	for (i = 0; i < level.numConnectedClients; i++)
	{
		const int       num   = level.sortedClients[i];
		const gentity_t *mate = &g_entities[num];
		vec3_t          then;
		float           part;

		if (mate == ent || mate->health <= 0 || mate->client->sess.sessionTeam != ent->client->sess.sessionTeam)
		{
			continue;
		}
		for (part = 0; part <= 1; part += 0.5f)
		{
			VectorMA(mate->client->ps.origin, seconds * part, mate->client->ps.velocity, then);
			if (Distance(then, at) < radius)
			{
				return qtrue;
			}
		}
		if (bots[num].ours && bots[num].walk.going && Distance(bots[num].task.at, at) < radius && Distance(mate->client->ps.origin, at) < radius + FULL_RUN * seconds)
		{
			return qtrue; // round the corner, but on its way there
		}
	}
	return qfalse;
}

/// What any of its side last saw of someone: whoever stands far behind fires at what the others call out. NULL for nothing.
static const sight_t *toldOf(const gentity_t *ent, int num)
{
	const sight_t *last = NULL;
	int           i;

	for (i = 0; i < level.maxclients; i++)
	{
		const sight_t *sight = &bots[i].sight[num];

		if (bots[i].ours && bots[i].alive && g_entities[i].client->sess.sessionTeam == ent->client->sess.sessionTeam && sight->seenTime && (!last || sight->seenTime > last->seenTime))
		{
			last = sight;
		}
	}
	return last;
}

/// A shell on its way from here with that pitch meets nothing but the sky before it comes down there.
static qboolean tubeClear(const gentity_t *ent, const vec3_t at, float yaw, float pitch)
{
	const float up = DEG2RAD(60 - pitch), along = 3300 * cos(up), rise = 1650 * sin(up);
	const float flat = (float)sqrt(Square(at[0] - ent->client->ps.origin[0]) + Square(at[1] - ent->client->ps.origin[1])), whole = flat / along;
	const float left = (along * cos(DEG2RAD(yaw))), over = (along * sin(DEG2RAD(yaw)));
	vec3_t      eyes, from, to;
	trace_t     tr;
	int         i, k;

	See_Eyes(ent, eyes);
	// Up from here as far as the sky, and back up from there: what lies between them is above it.
	for (k = 0; k < 2; k++)
	{
		for (i = 0; i < TUBE_PARTS; i++)
		{
			const float t1 = whole * (k ? TUBE_PARTS - i : i) / TUBE_PARTS, t2 = whole * (k ? TUBE_PARTS - i - 1 : i + 1) / TUBE_PARTS;

			VectorSet(from, eyes[0] + left * t1, eyes[1] + over * t1, eyes[2] + rise * t1 - 400 * t1 * t1);
			VectorSet(to, eyes[0] + left * t2, eyes[1] + over * t2, eyes[2] + rise * t2 - 400 * t2 * t2);
			if (k && !i)
			{
				VectorCopy(at, from);
				from[2] += 30;
			}
			trap_Trace(&tr, from, NULL, NULL, to, ent->s.number, CONTENTS_SOLID);
			if (tr.fraction < 1)
			{
				if (tr.surfaceFlags & SURF_NOIMPACT)
				{
					break;
				}
				if (k || i < TUBE_PARTS - 1)
				{
					return qfalse;
				}
			}
		}
		if (i == TUBE_PARTS)
		{
			return qtrue; // all the way below the sky
		}
	}
	return qtrue;
}

/// Where it is worth sending a shell: at someone its side saw a moment ago, under the open sky, best where several are.
static qboolean tubeMark(const bot_t *bot, const gentity_t *ent, vec3_t out, int now)
{
	const heavy_t *heavy = &bot->heavy;
	const weapon_t held  = ent->client->ps.weapon;
	const qboolean isSet = held == WP_MORTAR_SET || held == WP_MORTAR2_SET ? qtrue : qfalse;
	const sight_t  *told[MAX_CLIENTS];
	float          most  = 0;
	int            i, k;

	for (i = 0; i < level.maxclients; i++)
	{
		told[i] = toldOf(ent, i);
	}
	for (i = 0; i < level.maxclients; i++)
	{
		const sight_t *sight = told[i];
		qboolean      mans;
		float         away, value, yaw, pitch;

		if (!sight)
		{
			continue;
		}
		away  = Distance(sight->at, ent->client->ps.origin);
		mans  = g_entities[i].client && Mount_StaysPut(&g_entities[i]) ? qtrue : qfalse; // that one goes nowhere
		value = (Team_IsMainPlace(sight->at, 600) ? 2 : 1) + (mans ? 4 : 0);
		value *= mans || now - sight->seenTime < TUBE_NEWS ? 1 : 0.3f;
		if (now - sight->seenTime > (mans ? TUBE_NEWS * 4 : TUBE_OLD) || away < TUBE_NEAR || away > TUBE_FAR || !tubeView(ent, sight->at, &yaw, &pitch)
		    || (isSet && fabs(AngleNormalize180(yaw - heavy->gunYaw)) > TUBE_ARC))
		{
			continue;
		}
		for (k = 0; k < level.maxclients; k++)
		{
			value += k != i && told[k] && now - told[k]->seenTime < TUBE_NEWS && Distance(told[k]->at, sight->at) < 400 ? 1 : 0;
		}
		if (value > most && !mateSoon(ent, sight->at, TUBE_SPARES, TUBE_FLIES) && Throw_OpenAbove(sight->at) && tubeClear(ent, sight->at, yaw, pitch))
		{
			most = value;
			VectorCopy(sight->at, out);
		}
	}
	// Nobody it could hit is known: then at what the plan of the map names, one place after another.
	for (i = 0; most <= 0 && i < Plan_Spots(ent->client->sess.sessionTeam, SPOT_SHELL); i++)
	{
		vec3_t at;
		float  away, yaw, pitch;

		Plan_Spot(ent->client->sess.sessionTeam, SPOT_SHELL, now / SHELLS_TURN + i, at);
		away = Distance(at, ent->client->ps.origin);
		if (away > TUBE_NEAR && away < TUBE_FAR && tubeView(ent, at, &yaw, &pitch) && !(isSet && fabs(AngleNormalize180(yaw - heavy->gunYaw)) > TUBE_ARC)
		    && !mateSoon(ent, at, TUBE_SPARES, TUBE_FLIES) && Throw_OpenAbove(at) && tubeClear(ent, at, yaw, pitch))
		{
			most = 1;
			VectorCopy(at, out);
		}
	}
	return most > 0 ? qtrue : qfalse;
}

/// Sets the mortar up where the sky is open, and fires at what the others see.
static qboolean tube(bot_t *bot, const gentity_t *ent, usercmd_t *cmd, int now)
{
	const playerState_t *ps    = &ent->client->ps;
	const skill_t       *skill = Skill_Get(bot->level);
	heavy_t             *heavy = &bot->heavy;
	const weapon_t      weapon = tubeOf(ent);
	const qboolean      isSet  = ps->weapon == WP_MORTAR_SET || ps->weapon == WP_MORTAR2_SET ? qtrue : qfalse;
	const qboolean      close  = now - bot->hurtTime < 800 || (bot->enemy >= 0 && bot->sight[bot->enemy].sees && Distance(bot->sight[bot->enemy].at, ps->origin) < TUBE_NEAR) ? qtrue : qfalse;
	vec3_t              at;
	float               yaw, pitch;

	if (!isSet && (weapon == WP_NONE || close || now < heavy->gunTime || bot->walk.leap.going || ps->groundEntityNum == ENTITYNUM_NONE || ent->waterlevel > 0))
	{
		return qfalse;
	}
	if (weapon != WP_NONE && !close && (isSet || Throw_OpenAbove(ps->origin)) && tubeMark(bot, ent, at, now) && tubeView(ent, at, &yaw, &pitch))
	{
		heavy->tubeTime = now;
		if (!isSet || heavy->tubeNext <= now)
		{
			// One guess for each shell: how far off it is, is the bot's skill.
			heavy->tubeNext = now + 3000;
			heavy->off[0]   = crandom() * skill->error * 0.5f;
			heavy->off[1]   = crandom() * skill->error * 0.35f;
		}
		bot->look.wantYaw   = yaw + heavy->off[0];
		bot->look.wantPitch = pitch + heavy->off[1];
		bot->look.haste     = 0.8f;
	}
	else if (!isSet)
	{
		heavy->gunTime = now + 1500 + rand() % 1500;
		return qfalse;
	}
	cmd->buttons  &= ~BUTTON_ATTACK;
	cmd->wbuttons &= ~WBUTTON_RELOAD;
	cmd->upmove    = 0;
	if (close || weapon == WP_NONE || now - heavy->tubeTime > TUBE_PATIENCE)
	{
		cmd->weapon    = isSet ? GetWeaponTableData(ps->weapon)->weapAlts : cmd->weapon; // packs up
		heavy->gunTime = now + 4000;
		return isSet;
	}
	if (!isSet)
	{
		const qboolean ready = ps->weapon == weapon && fabs(AngleNormalize180(bot->look.yaw - bot->look.wantYaw)) + fabs(bot->look.pitch - bot->look.wantPitch) < 4 ? qtrue : qfalse;

		cmd->weapon   = ready ? GetWeaponTableData(weapon)->weapAlts : weapon;
		heavy->gunYaw = bot->look.yaw;
		return qtrue;
	}
	cmd->weapon = ps->weapon;
	if (now == heavy->tubeTime && Act_Charged(ent, ps->weapon) && fabs(AngleNormalize180(bot->look.yaw - bot->look.wantYaw)) + fabs(bot->look.pitch - bot->look.wantPitch) < 1.2f)
	{
		cmd->buttons |= BUTTON_ATTACK;
	}
	return qtrue;
}

/// The rifle a telescope belongs to, with rounds in it.
static weapon_t scopedRifle(const gentity_t *ent)
{
	static const weapon_t rifles[] = { WP_K43, WP_GARAND, WP_FG42 };
	int                   i;

	for (i = 0; i < ARRAY_LEN(rifles); i++)
	{
		if (COM_BitCheck(ent->client->ps.weapons, rifles[i]) && COM_BitCheck(ent->client->ps.weapons, GetWeaponTableData(rifles[i])->weapAlts) && Fight_Clip(ent, rifles[i]) > 0)
		{
			return rifles[i];
		}
	}
	return WP_NONE;
}

/// Looks through the telescope at someone far away, or at where they come from while it holds a place. Stands still for it:
/// the game takes it from the eye of anyone who runs.
static qboolean scope(bot_t *bot, const gentity_t *ent, usercmd_t *cmd, int now)
{
	const playerState_t *ps    = &ent->client->ps;
	heavy_t             *heavy = &bot->heavy;
	const weapon_t      rifle  = scopedRifle(ent);
	const weapon_t      glass  = rifle == WP_NONE ? WP_NONE : GetWeaponTableData(rifle)->weapAlts;
	const qboolean      isSet  = rifle != WP_NONE && ps->weapon == glass ? qtrue : qfalse;
	const qboolean      holds  = !bot->walk.going && (bot->task.kind == DO_GUARD || bot->task.kind == DO_COVER) ? qtrue : qfalse;
	const float         far    = isSet ? SCOPE_FAR * 0.75f : SCOPE_FAR;
	qboolean            wants;

	if (rifle == WP_NONE || now < heavy->gunTime || bot->walk.leap.going || ps->groundEntityNum == ENTITYNUM_NONE || ent->waterlevel > 1 || now - bot->hurtTime < 500)
	{
		return qfalse;
	}
	if (bot->enemy >= 0)
	{
		wants = now - bot->sight[bot->enemy].seenTime < 2500 && Distance(bot->sight[bot->enemy].at, ps->origin) > far ? qtrue : qfalse;
	}
	else
	{
		wants = holds && Skill_Get(bot->level)->care > 0.5f && Distance(bot->task.watch, ps->origin) > far ? qtrue : qfalse;
	}
	if (!wants)
	{
		heavy->tubeTime = 0;
		return qfalse;
	}
	if (!heavy->tubeTime)
	{
		heavy->tubeTime = now;
	}
	else if (!holds && now - heavy->tubeTime > SCOPE_PAUSE)
	{
		heavy->tubeTime = 0;
		heavy->gunTime  = now + SCOPE_PAUSE * 2; // on with what it was about
		return qfalse;
	}
	cmd->weapon    = ps->weapon == rifle || isSet ? glass : rifle;
	cmd->wbuttons &= ~WBUTTON_RELOAD;
	cmd->upmove    = -127;
	return bot->enemy >= 0 || !holds ? qtrue : qfalse; // while it only watches, its eyes wander as always
}

/// Who carries the mortar has no business at the front: it stops at the first open place from which shells get there.
qboolean Heavy_Waits(bot_t *bot, const gentity_t *ent, int now)
{
	const team_t      team  = ent->client->sess.sessionTeam;
	heavy_t           *heavy = &bot->heavy;
	const objective_t *aim  = Team_Main(Team_MustAttack(team) ? team : team == TEAM_AXIS ? TEAM_ALLIES : TEAM_AXIS);
	float             away;

	if (ent->client->sess.playerType != PC_SOLDIER || tubeOf(ent) == WP_NONE || Plan_Undoes(team, UNDO_MORTAR) || !aim || !aim->spotCount || bot->task.kind == DO_MEND || bot->task.kind == DO_POST || now < heavy->postUntil
	    || ent->waterlevel > 0 || !Throw_OpenAbove(ent->client->ps.origin))
	{
		heavy->postSince = 0;
		return qfalse;
	}
	away = Distance(ent->client->ps.origin, aim->spots[0]);
	if (away < TUBE_NEAR * 1.5f || away > TUBE_POST)
	{
		heavy->postSince = 0;
		return qfalse;
	}
	if (!heavy->postSince)
	{
		heavy->postSince = now;
	}
	if (now - MAX(heavy->postSince, heavy->tubeTime) > TUBE_BORED)
	{
		heavy->postUntil = now + TUBE_MOVES;
		heavy->postSince = 0;
		return qfalse;
	}
	return qtrue;
}

qboolean Heavy_Think(bot_t *bot, const gentity_t *ent, usercmd_t *cmd, int now)
{
	if (ent->client->sess.playerType == PC_COVERTOPS)
	{
		return scope(bot, ent, cmd, now);
	}
	if (ent->client->sess.playerType != PC_SOLDIER)
	{
		return qfalse;
	}
	return rocket(bot, ent, cmd, now) || gun(bot, ent, cmd, now) || tube(bot, ent, cmd, now) ? qtrue : qfalse;
}
