/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file throw.c
 * @brief Hand grenades: at whoever went behind a corner or stands in a group. And out of the way of what is about to go off.
 */
#include "bots.h"

#define THROW_NEAR  260.f  // nearer than this it would hurt the one who throws
#define THROW_FAR   900.f
#define BLAST       260.f  // of a hand grenade, with some to spare
#define DYNAMITE    430.f
#define SHELLS      430.f
#define SPARED      330.f  // no comrade may be this near to where it lands
#define GRAVITY     800.f
#define FLIGHT      0.08f  // seconds between two looks along the arc
#define LONGEST     3.2f   // seconds it may fly and roll
#define BOUNCE      0.35f  // of its speed is left after each bounce
#define OFF_BY      130.f  // comes to rest this near to where it should: good enough
#define STRIKE_NEAR 520.f  // bombs fall along a line across the way it was thrown
#define STRIKE_SPARES 520.f
#define SMOKE_NEAR  300.f
#define SMOKE_BEFORE 260.f // what it has to hide
#define RIFLE_NEAR  420.f
#define RIFLE_FAR   2200.f
#define RIFLE_SPEED 2000.f
#define RIFLE_LEAD  0.15f  // seconds from the last look to the shot
#define RIFLE_ARMED 0.75f  // seconds; the first thing it touches after that sets it off
#define RUNS        300.f  // units a second
#define SOON        4.5f   // seconds from the thought to the blast
#define HOLD_LONGEST 6000  // ms for the whole throw, else something went wrong

/// Where throws came to nothing, for the report.
static int asked, noGrenade, noMark, noArc, thrown, strikes, smokes, rifles;

void Throw_Report(void)
{
	if (asked)
	{
		G_Printf("bots: grenades: asked %d times, had none %d, nobody to throw at %d, no arc %d, thrown %d; air strikes %d, smoke %d, rifle grenades %d\n", asked, noGrenade, noMark, noArc, thrown, strikes, smokes, rifles);
	}
	asked = noGrenade = noMark = noArc = thrown = strikes = smokes = rifles = 0;
}

static weapon_t grenadeOf(const gentity_t *ent)
{
	const weapon_t weapon = ent->client->sess.sessionTeam == TEAM_AXIS ? WP_GRENADE_LAUNCHER : WP_GRENADE_PINEAPPLE;

	return COM_BitCheck(ent->client->ps.weapons, weapon) && Fight_Held(ent, weapon) > 0 ? weapon : WP_NONE;
}

/// The grenade on the engineer's rifle.
static weapon_t rifleOf(const gentity_t *ent)
{
	const weapon_t weapon = ent->client->sess.sessionTeam == TEAM_AXIS ? WP_GPG40 : WP_M7;

	return Act_Charged(ent, weapon) && Fight_Held(ent, weapon) > 0 && Fight_Clip(ent, GetWeaponTableData(weapon)->weapAlts) > 0 ? weapon : WP_NONE;
}

static qboolean isRifle(weapon_t weapon)
{
	return GetWeaponTableData(weapon)->type & WEAPON_TYPE_RIFLENADE ? qtrue : qfalse;
}

/// It is on the rifle already: that takes two seconds, so it goes on while nobody is about.
static qboolean isMounted(const gentity_t *ent)
{
	return isRifle(ent->client->ps.weapon);
}

weapon_t Throw_Carries(const bot_t *bot, const gentity_t *ent)
{
	const weapon_t nade  = Skill_Get(bot->level)->care > 0.3f ? rifleOf(ent) : WP_NONE;
	const weapon_t rifle = nade == WP_NONE ? WP_NONE : GetWeaponTableData(nade)->weapAlts;

	if (nade == WP_NONE || Fight_Clip(ent, rifle) < GetWeaponTableData(rifle)->maxClip / 2)
	{
		return WP_NONE;
	}
	return ent->client->ps.weapon == rifle || isMounted(ent) ? nade : rifle; // first the rifle, then what goes on it
}

/// Where a grenade comes to rest that is thrown with this view, and after how long. It flies and bounces as the game makes it,
/// which throws harder the higher one looks.
static qboolean follow(const gentity_t *ent, qboolean rifle, const vec3_t eyes, float yaw, float pitch, vec3_t out, float *seconds)
{
	static const vec3_t mins = { -4, -4, 0 }, maxs = { 4, 4, 6 };
	const float         up   = pitch < 0 ? 1 - MIN(-pitch, 30) / 30 : 1;
	float               speed = MAX(0.1f, Com_Clamp(-50, 50, -pitch) / 100 + 0.5f) * 900 * (pitch < 0 ? 1 + 0.3f * up : 1.3f);
	vec3_t              angles, way, from, to;
	float               time;
	trace_t             tr;

	VectorSet(angles, pitch, yaw, 0);
	AngleVectors(angles, way, NULL, NULL);
	if (rifle)
	{
		speed = RIFLE_SPEED;
	}
	else
	{
		way[2] += 0.5f * up;
	}
	VectorNormalize(way);
	VectorMA(eyes, 8, way, from);
	from[2] -= 8;
	VectorScale(way, speed, way);
	for (time = 0; time < LONGEST; time += FLIGHT)
	{
		VectorMA(from, FLIGHT, way, to);
		to[2]  -= 0.5f * GRAVITY * FLIGHT * FLIGHT;
		way[2] -= GRAVITY * FLIGHT;
		trap_Trace(&tr, from, mins, maxs, to, ent->s.number, MASK_MISSILESHOT);
		if (tr.startsolid || (tr.surfaceFlags & SURF_NOIMPACT))
		{
			return qfalse;
		}
		VectorCopy(tr.endpos, from);
		if (tr.fraction < 1 && rifle && time >= RIFLE_ARMED)
		{
			break;
		}
		if (tr.fraction < 1)
		{
			const float into = DotProduct(way, tr.plane.normal); // first: VectorMA works its number out again for each part

			VectorMA(way, -2 * into, tr.plane.normal, way);
			VectorScale(way, BOUNCE, way);
			if (tr.plane.normal[2] > 0.2f && VectorLengthSquared(way) < Square(70))
			{
				break;
			}
		}
	}
	VectorCopy(from, out);
	*seconds = time;
	return qtrue;
}

/// What goes off there hits someone who stands here.
static qboolean reaches(const vec3_t from, const vec3_t feet)
{
	trace_t tr;
	vec3_t  high, body;

	VectorCopy(from, high);
	VectorCopy(feet, body);
	high[2] += 12;
	body[2] += 30;
	trap_Trace(&tr, high, NULL, NULL, body, ENTITYNUM_NONE, CONTENTS_SOLID);
	return tr.fraction == 1.f ? qtrue : qfalse;
}

/// Is this near to a place by about the time something goes off there, by the way it is on. Before that it may run past.
static qboolean passes(const gentity_t *other, const walk_t *w, const vec3_t at, float radius)
{
	float  left = RUNS * SOON, early = RUNS * SOON / 3;
	vec3_t from;
	int    i;

	VectorCopy(other->client->ps.origin, from);
	for (i = w->next; i < w->count && left > 0; i++)
	{
		vec3_t way, near;
		float  length, along;

		VectorSubtract(w->corners[i].at, from, way);
		length = VectorNormalize(way);
		VectorSubtract(at, from, near);
		along = Com_Clamp(MIN(length, MAX(0, early)), MIN(length, left), DotProduct(near, way));
		VectorMA(from, along, way, near);
		if ((length >= early || i == w->count - 1) && Distance(near, at) < radius)
		{
			return qtrue;
		}
		left  -= length;
		early -= length;
		VectorCopy(w->corners[i].at, from);
	}
	return qfalse;
}

/// Nobody of its own side is near there, or will be by the time it goes off.
static qboolean spares(const gentity_t *ent, const vec3_t at, float radius)
{
	int i, k;

	for (i = 0; i < level.numConnectedClients; i++)
	{
		const int       num    = level.sortedClients[i];
		const gentity_t *other = &g_entities[num];
		const bot_t     *mate  = &bots[num];

		if (other->health <= 0 || other->client->sess.sessionTeam != ent->client->sess.sessionTeam)
		{
			continue;
		}
		for (k = 0; k < 3; k++)
		{
			vec3_t soon;

			VectorMA(other->client->ps.origin, 1.5f * k, other->client->ps.velocity, soon);
			if (Distance(soon, at) < radius)
			{
				return qfalse;
			}
		}
		if (mate->ours && other != ent && mate->walk.going && passes(other, &mate->walk, at, radius))
		{
			return qfalse;
		}
	}
	return qtrue;
}

/// Where that one will be when the grenade goes off: not before three quarters of a second, however near.
static void leadRifle(const sight_t *sight, const gentity_t *ent, vec3_t out)
{
	VectorMA(sight->at, RIFLE_LEAD + MAX(RIFLE_ARMED, Distance(sight->at, ent->client->ps.origin) / RIFLE_SPEED) * 0.8f, sight->speed, out); // people turn
	out[2] = sight->at[2] - FEET;
}

/// Someone worth a grenade: gone behind something a moment ago, or standing with others.
static qboolean findMark(const bot_t *bot, const gentity_t *ent, qboolean rifle, vec3_t out, int *who, int now)
{
	int i, k;

	for (i = 0; i < level.maxclients; i++)
	{
		const sight_t *sight = &bot->sight[i];
		const int     ago    = now - sight->seenTime;
		const float   away   = Distance(sight->at, ent->client->ps.origin);
		int           near   = 0;

		if (!sight->seenTime || away < (rifle ? RIFLE_NEAR : THROW_NEAR) || away > (rifle ? (g_entities[i].client && Mount_StaysPut(&g_entities[i]) ? RIFLE_FAR * 1.8f : RIFLE_FAR) : THROW_FAR))
		{
			continue;
		}
		for (k = 0; k < level.maxclients; k++)
		{
			if (k != i && bot->sight[k].seenTime && now - bot->sight[k].seenTime < 2000 && Distance(bot->sight[k].at, sight->at) < BLAST * 0.8f)
			{
				near++;
			}
		}
		if ((!sight->sees && ago > 400 && ago < 4000) || (near && ago < 2000) || (rifle && sight->sees && away > RIFLE_NEAR))
		{
			VectorCopy(sight->at, out);
			out[2] -= FEET;
			if (rifle && sight->sees)
			{
				leadRifle(sight, ent, out);
			}
			if (spares(ent, out, SPARED))
			{
				*who = i;
				return qtrue;
			}
		}
	}
	return qfalse;
}

qboolean Throw_Spares(const gentity_t *ent, const vec3_t at, float radius)
{
	return spares(ent, at, radius);
}

qboolean Throw_OpenAbove(const vec3_t at)
{
	vec3_t  from, up;
	trace_t tr;

	VectorCopy(at, from);
	VectorCopy(at, up);
	from[2] += 16;
	up[2]   += 8192;
	trap_Trace(&tr, from, NULL, NULL, up, ENTITYNUM_NONE, MASK_SHOT);
	return tr.fraction == 1.f || (tr.surfaceFlags & SURF_NOIMPACT) ? qtrue : qfalse;
}

/// Where planes are worth calling: at two or more it knows of, or at what the enemy holds or wants while some are there.
static qboolean findStrike(const bot_t *bot, const gentity_t *ent, vec3_t out, int now)
{
	int i, k;

	for (i = 0; i < level.maxclients; i++)
	{
		const sight_t *sight = &bot->sight[i];
		const float   away   = Distance(sight->at, ent->client->ps.origin);
		int           near   = 0;

		if (!sight->seenTime || now - sight->seenTime > 5000 || away < STRIKE_NEAR || away > THROW_FAR + 150)
		{
			continue;
		}
		for (k = 0; k < level.maxclients; k++)
		{
			near += k != i && bot->sight[k].seenTime && now - bot->sight[k].seenTime < 5000 && Distance(bot->sight[k].at, sight->at) < 420 ? 1 : 0;
		}
		if (near || Team_IsMainPlace(sight->at, 500))
		{
			VectorCopy(sight->at, out);
			out[2] -= FEET;
			if (Throw_OpenAbove(out) && spares(ent, out, STRIKE_SPARES))
			{
				return qtrue;
			}
		}
	}
	return qfalse;
}

/// Smoke goes between what its side is about to do in the open and the ones who watch it.
static qboolean findSmoke(const bot_t *bot, const gentity_t *ent, vec3_t out)
{
	const objective_t *aim  = Team_Main(ent->client->sess.sessionTeam);
	const int         enemy = ent->client->sess.sessionTeam == TEAM_AXIS ? 1 : 0;
	float             away;
	int               i, mates = 0;
	vec3_t            muzzle, place, way;

	// Where the plan of the map wants it, while somebody works there.
	for (i = 0; i < Plan_Spots(ent->client->sess.sessionTeam, SPOT_SMOKE); i++)
	{
		int k;

		Plan_Spot(ent->client->sess.sessionTeam, SPOT_SMOKE, i, out);
		away = Distance(out, ent->client->ps.origin);
		for (k = 0; k < level.numConnectedClients && away > SMOKE_NEAR && away < THROW_FAR; k++)
		{
			const gentity_t *mate = &g_entities[level.sortedClients[k]];

			if (mate != ent && mate->health > 0 && mate->client->sess.sessionTeam == ent->client->sess.sessionTeam && Distance(mate->client->ps.origin, out) < 900)
			{
				return qtrue;
			}
		}
	}

	if (!aim || !aim->spotCount || !bot->attacks)
	{
		return qfalse;
	}
	VectorCopy(aim->spots[0], place);
	if (Mount_Commands(ent->client->sess.sessionTeam, place, muzzle))
	{
		// Before the eyes of whoever is behind the machine gun.
		VectorSubtract(muzzle, place, way);
		way[2] = 0;
		VectorNormalize(way);
		VectorMA(place, SMOKE_BEFORE, way, out);
	}
	else if ((aim->kind != DO_BLOW && aim->kind != DO_TAKE && aim->kind != DO_BUILD) || aim->away[enemy] < 0)
	{
		return qfalse;
	}
	else
	{
		for (i = 0; i < 3; i++)
		{
			out[i] = (aim->mins[i] + aim->maxs[i]) / 2 * 0.75f + aim->from[enemy][i] * 0.25f;
		}
	}
	out[2] = aim->spotCount ? aim->spots[0][2] : aim->mins[2]; // the box may begin far below the street
	away   = Distance(out, ent->client->ps.origin);
	for (i = 0; i < level.numConnectedClients; i++)
	{
		const gentity_t *mate = &g_entities[level.sortedClients[i]];

		mates += mate != ent && mate->health > 0 && mate->client->sess.sessionTeam == ent->client->sess.sessionTeam && Distance(mate->client->ps.origin, out) < 1400 ? 1 : 0;
	}
	return mates && away > SMOKE_NEAR && away < THROW_FAR ? qtrue : qfalse; // of use only with somebody to go through it
}

/// The view that brings a rifle grenade there. Returns how far from it the best one ends.
static float rifleArc(const gentity_t *ent, const vec3_t eyes, const vec3_t mark, float *yaw, float *pitch)
{
	// Flat, by the rule for a thrown body; a little higher and lower as well, for what stands in between.
	const float away[] = { mark[0] - eyes[0], mark[1] - eyes[1], mark[2] - eyes[2] };
	const float middle = RAD2DEG(atan2(away[1], away[0]));
	const float flat   = (float)sqrt(away[0] * away[0] + away[1] * away[1]), v2 = RIFLE_SPEED * RIFLE_SPEED;
	const float root   = v2 * v2 - GRAVITY * (GRAVITY * flat * flat + 2 * away[2] * v2);
	const float base   = root > 0 ? -RAD2DEG(atan2(v2 - sqrt(root), GRAVITY * flat)) : -45;
	float       best   = OFF_BY, seconds;
	vec3_t      lands;
	int         i;

	for (i = 0; i < 9 && best > OFF_BY * 0.4f; i++)
	{
		const float up = base + (i & 1 ? -0.6f : 0.6f) * ((i + 1) / 2);

		if (follow(ent, qtrue, eyes, middle, up, lands, &seconds) && Distance(lands, mark) < best && Distance(lands, ent->client->ps.origin) > RIFLE_NEAR * 0.8f && reaches(lands, mark))
		{
			best   = Distance(lands, mark);
			*yaw   = middle;
			*pitch = up;
		}
	}
	return best;
}

/// He has moved on since: aims anew, as badly as before.
static void aimAgain(bot_t *bot, const gentity_t *ent, int now)
{
	toss_t        *toss  = &bot->toss;
	const sight_t *sight = toss->mark >= 0 ? &bot->sight[toss->mark] : NULL;
	vec3_t        eyes, mark;
	float         yaw, pitch;

	if (!sight || !sight->sees || now - toss->aimTime < 100)
	{
		return;
	}
	toss->aimTime = now;
	See_Eyes(ent, eyes);
	leadRifle(sight, ent, mark);
	if (rifleArc(ent, eyes, mark, &yaw, &pitch) < OFF_BY)
	{
		toss->yaw   = yaw + toss->off[0];
		toss->pitch = pitch + toss->off[1];
		VectorCopy(mark, toss->at);
	}
}

static qboolean plan(bot_t *bot, const gentity_t *ent, weapon_t weapon, const vec3_t mark, int now)
{
	const skill_t *skill = Skill_Get(bot->level);
	toss_t        *toss  = &bot->toss;
	vec3_t        eyes, way, lands;
	float         best = OFF_BY, yaw, pitch, middle, seconds;
	int           i;

	See_Eyes(ent, eyes);
	VectorSubtract(mark, eyes, way);
	middle = RAD2DEG(atan2(way[1], way[0]));
	if (isRifle(weapon))
	{
		best = rifleArc(ent, eyes, mark, &toss->yaw, &toss->pitch);
	}
	for (i = 0; i < 5 && best > OFF_BY * 0.5f && !isRifle(weapon); i++)
	{
		yaw = middle + (i & 1 ? 8 : -8) * ((i + 1) / 2); // straight there, else off a wall
		for (pitch = -45; pitch <= 35; pitch += 8)
		{
			if (follow(ent, qfalse, eyes, yaw, pitch, lands, &seconds) && Distance(lands, mark) < best && Distance(lands, ent->client->ps.origin) > THROW_NEAR * 0.8f && reaches(lands, mark))
			{
				best        = Distance(lands, mark);
				toss->yaw   = yaw;
				toss->pitch = pitch;
				toss->fuse  = (int)(seconds * 1000);
			}
		}
	}
	if (best >= OFF_BY)
	{
		return qfalse;
	}
	// The practised hold a grenade for a while, so that nobody has time to run. The others go at once.
	toss->fuse   = weapon != grenadeOf(ent) ? 0 : MIN(3600, toss->fuse + (skill->care > 0.5f ? 200 + (int)(1500 * (1 - skill->care)) : 3000));
	toss->off[0] = crandom() * skill->error * (isRifle(weapon) ? 0.4f : 1);
	toss->off[1] = crandom() * skill->error * (isRifle(weapon) ? 0.15f : 0.5f);
	toss->yaw   += toss->off[0];
	toss->pitch += toss->off[1];
	toss->mark   = -1;
	toss->weapon = weapon;
	toss->since  = now;
	toss->held   = toss->aside = qfalse;
	VectorCopy(mark, toss->at);
	return qtrue;
}

/// With the pin out it has to go somewhere: where it hurts none of its own, with the least turning round.
static void throwAside(bot_t *bot, const gentity_t *ent)
{
	vec3_t eyes, lands;
	float  best = 1e9f, seconds;
	int    i, k;

	bot->toss.aside = qtrue;
	See_Eyes(ent, eyes);
	for (i = 0; i < 8; i++)
	{
		const float yaw = AngleNormalize180(bot->look.yaw + i * 45);

		for (k = 0; k < 2; k++)
		{
			const float pitch = k ? 5 : -25, turn = fabs(AngleNormalize180(yaw - bot->look.yaw)) + k;

			if (turn < best && follow(ent, qfalse, eyes, yaw, pitch, lands, &seconds) && Distance(lands, ent->client->ps.origin) > THROW_NEAR && spares(ent, lands, BLAST))
			{
				best = turn;
				bot->toss.yaw   = yaw;
				bot->toss.pitch = pitch;
				bot->toss.fuse  = 3600; // at once
				VectorCopy(lands, bot->toss.at);
			}
		}
	}
}

static qboolean aligned(const bot_t *bot, float degrees)
{
	return fabs(AngleNormalize180(bot->look.yaw - bot->toss.yaw)) + fabs(bot->look.pitch - bot->toss.pitch) < degrees ? qtrue : qfalse;
}

qboolean Throw_Think(bot_t *bot, const gentity_t *ent, usercmd_t *cmd, int now)
{
	const skill_t       *skill = Skill_Get(bot->level);
	const playerState_t *ps    = &ent->client->ps;
	toss_t              *toss  = &bot->toss;
	vec3_t              mark;
	int                 who = -1;

	if (!toss->weapon)
	{
		if (!bot->walk.going && (bot->task.kind == DO_BUILD || bot->task.kind == DO_BLOW || bot->task.kind == DO_DEFUSE || bot->task.kind == DO_PRESS))
		{
			return qfalse; // has its hands full
		}
		if (now < toss->nextTime || bot->walk.leap.going || ent->waterlevel > 1 || ps->groundEntityNum == ENTITYNUM_NONE)
		{
			return qfalse;
		}
		toss->nextTime = now + (isMounted(ent) ? 100 + rand() % 150 : 500 + rand() % 500);
		if (random() > skill->care * 0.6f)
		{
			return qfalse;
		}
		if (Act_Charged(ent, WP_SMOKE_MARKER) && G_AvailableAirstrike((gentity_t *)ent) && findStrike(bot, ent, mark, now) && plan(bot, ent, WP_SMOKE_MARKER, mark, now))
		{
			strikes++;
			return qtrue;
		}
		if (Act_Charged(ent, WP_SMOKE_BOMB) && random() < 0.5f && findSmoke(bot, ent, mark) && plan(bot, ent, WP_SMOKE_BOMB, mark, now))
		{
			smokes++;
			return qtrue;
		}
		if (rifleOf(ent) != WP_NONE && findMark(bot, ent, qtrue, mark, &who, now) && plan(bot, ent, rifleOf(ent), mark, now))
		{
			toss->mark = who;
			rifles++;
			return qtrue;
		}
		asked++;
		if (grenadeOf(ent) == WP_NONE)
		{
			noGrenade++;
			return qfalse;
		}
		if (!findMark(bot, ent, qfalse, mark, &who, now))
		{
			noMark++;
			return qfalse;
		}
		if (!plan(bot, ent, grenadeOf(ent), mark, now))
		{
			noArc++;
			return qfalse;
		}
		thrown++;
		if (trap_Cvar_VariableIntegerValue("bots_report"))
		{
			G_Printf("bots: %d did throw, %.0f away\n", (int)(ent - g_entities), Distance(mark, ps->origin));
		}
	}
	if (now - toss->since > HOLD_LONGEST || (toss->held && !ps->grenadeTimeLeft) || (!toss->held && bot->enemy >= 0 && bot->sight[bot->enemy].sees && Distance(bot->sight[bot->enemy].at, ps->origin) < 400))
	{
		toss->weapon   = WP_NONE;
		toss->nextTime = now + 4000 + rand() % 6000;
		return qfalse;
	}
	if (toss->weapon == grenadeOf(ent) && !toss->aside && !spares(ent, toss->at, BLAST))
	{
		// A comrade runs there by now.
		if (!toss->held)
		{
			toss->weapon   = WP_NONE;
			toss->nextTime = now + 1500 + rand() % 1500;
			return qfalse;
		}
		throwAside(bot, ent);
	}
	if (isRifle(toss->weapon))
	{
		aimAgain(bot, ent, now);
	}
	bot->look.wantYaw   = toss->yaw;
	bot->look.wantPitch = toss->pitch;
	bot->look.haste     = 1;
	cmd->weapon         = toss->weapon;
	cmd->wbuttons      &= ~WBUTTON_RELOAD;
	cmd->buttons       &= ~BUTTON_ATTACK;
	if (isRifle(toss->weapon))
	{
		const weapon_t rifle = GetWeaponTableData(toss->weapon)->weapAlts;

		if (ps->weapon != rifle && ps->weapon != toss->weapon)
		{
			cmd->weapon = rifle; // first the rifle, then what goes on it
		}
		if (rifleOf(ent) != toss->weapon)
		{
			toss->weapon   = WP_NONE; // gone
			toss->nextTime = now + 1000;
		}
		else if (ps->weapon == toss->weapon && ps->weaponstate == WEAPON_READY && aligned(bot, 1.5f))
		{
			vec3_t eyes, lands;
			float  seconds;

			See_Eyes(ent, eyes);
			if (follow(ent, qtrue, eyes, bot->look.yaw, bot->look.pitch, lands, &seconds) && Distance(lands, ent->client->ps.origin) > RIFLE_NEAR * 0.8f && spares(ent, lands, BLAST))
			{
				cmd->buttons |= BUTTON_ATTACK;
			}
		}
		return qtrue;
	}
	if (ps->weapon != toss->weapon)
	{
		return qtrue;
	}
	if (ps->grenadeTimeLeft > 0)
	{
		toss->held = qtrue;
	}
	// Holds it until it is time and the arm points the right way; not for too long, whatever happens.
	if (!toss->held && !toss->fuse && !aligned(bot, 5))
	{
		return qtrue; // these go at once: aims first
	}
	if (!toss->held || (toss->fuse && ps->grenadeTimeLeft > MAX(toss->fuse, 900)) || (ps->grenadeTimeLeft > 1200 && fabs(AngleNormalize180(bot->look.yaw - toss->yaw)) + fabs(bot->look.pitch - toss->pitch) > 5))
	{
		cmd->buttons |= BUTTON_ATTACK;
	}
	return qtrue;
}

qboolean Throw_Flee(bot_t *bot, const gentity_t *ent, usercmd_t *cmd, int now)
{
	const skill_t *skill = Skill_Get(bot->level);
	vec3_t        feet, shells, best = { 0, 0, 0 };
	const float   *from  = NULL;
	float         most   = 0, reach = 0;
	int           i;

	if (bot->walk.leap.going)
	{
		return qfalse;
	}
	for (i = MAX_CLIENTS; i < level.num_entities; i++)
	{
		const gentity_t *thing = &g_entities[i];
		const int       left   = thing->nextthink - now;
		float           radius;

		if (!thing->inuse || thing->s.eType != ET_MISSILE)
		{
			continue;
		}
		if (thing->methodOfDeath == MOD_GRENADE_LAUNCHER || thing->methodOfDeath == MOD_GRENADE_PINEAPPLE)
		{
			radius = now - thing->s.pos.trTime > skill->reaction ? BLAST : 0;
		}
		else if (thing->methodOfDeath == MOD_SATCHEL)
		{
			radius = thing->parent == ent ? 380 : 0; // its own: only then can it be set off
		}
		else if (thing->s.weapon == WP_SMOKE_MARKER)
		{
			radius = STRIKE_SPARES; // both sides see the coloured smoke
		}
		else
		{
			radius = thing->methodOfDeath == MOD_DYNAMITE && thing->s.effect1Time && left < 4000 + 2000 * skill->care ? DYNAMITE : 0;
			if (bot->task.kind == DO_DEFUSE && left > 3000)
			{
				radius = 0; // there is time to save it
			}
		}
		if (Distance(thing->r.currentOrigin, ent->client->ps.origin) < radius && trap_InPVS(thing->r.currentOrigin, ent->client->ps.origin))
		{
			from  = thing->r.currentOrigin;
			reach = radius;
			break;
		}
	}
	VectorCopy(ent->client->ps.origin, feet);
	feet[2] -= FEET;
	if (!from && skill->care > 0.3f && Shun_Shelled(feet, shells))
	{
		from  = shells;
		reach = SHELLS;
	}
	if (!from)
	{
		return qfalse;
	}
	for (i = 0; i < 8; i++)
	{
		vec3_t dir = { cos(i * M_PI / 4), sin(i * M_PI / 4), 0 }, to;
		float  far;

		VectorMA(feet, 130, dir, to);
		far = Distance(to, from) + (DotProduct(dir, ent->client->ps.velocity) > 0 ? 10 : 0);
		if (far > most && Nav_Straight(botNav, feet, to, NAV_WALK))
		{
			most = far;
			VectorCopy(dir, best);
		}
	}
	if (!most || most < MIN(reach, Distance(feet, from)))
	{
		return qfalse;
	}
	Walk_Press(bot->look.yaw, best, 1, cmd);
	cmd->upmove = 0;
	VectorCopy(ent->client->ps.origin, bot->walk.checkAt);
	bot->walk.checkTime = bot->walk.movedTime = now;
	bot->walk.pathTime  = 0;
	return qtrue;
}
