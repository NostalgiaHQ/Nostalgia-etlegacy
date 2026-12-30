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
#define SPARED      280.f  // no comrade may be this near to where it lands
#define GRAVITY     800.f
#define FLIGHT      0.08f  // seconds between two looks along the arc
#define LONGEST     3.2f   // seconds it may fly and roll
#define BOUNCE      0.35f  // of its speed is left after each bounce
#define OFF_BY      130.f  // comes to rest this near to where it should: good enough
#define HOLD_LONGEST 6000  // ms for the whole throw, else something went wrong

static weapon_t grenadeOf(const gentity_t *ent)
{
	const weapon_t weapon = ent->client->sess.sessionTeam == TEAM_AXIS ? WP_GRENADE_LAUNCHER : WP_GRENADE_PINEAPPLE;

	return COM_BitCheck(ent->client->ps.weapons, weapon) && Fight_Clip(ent, weapon) > 0 ? weapon : WP_NONE;
}

/// Where a grenade comes to rest that is thrown with this view, and after how long. It flies and bounces as the game makes it,
/// which throws harder the higher one looks.
static qboolean follow(const gentity_t *ent, const vec3_t eyes, float yaw, float pitch, vec3_t out, float *seconds)
{
	static const vec3_t mins = { -4, -4, 0 }, maxs = { 4, 4, 6 };
	const float         up   = pitch < 0 ? 1 - MIN(-pitch, 30) / 30 : 1;
	float               speed = MAX(0.1f, Com_Clamp(-50, 50, -pitch) / 100 + 0.5f) * 900 * (pitch < 0 ? 1 + 0.3f * up : 1.3f);
	vec3_t              angles, way, from, to;
	float               time;
	trace_t             tr;

	VectorSet(angles, pitch, yaw, 0);
	AngleVectors(angles, way, NULL, NULL);
	way[2] += 0.5f * up;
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
		if (tr.fraction < 1)
		{
			VectorMA(way, -2 * DotProduct(way, tr.plane.normal), tr.plane.normal, way);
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

/// Nobody of its own side stands near there.
static qboolean spares(const gentity_t *ent, const vec3_t at)
{
	int i;

	for (i = 0; i < level.numConnectedClients; i++)
	{
		const gentity_t *other = &g_entities[level.sortedClients[i]];

		if (other->health > 0 && other->client->sess.sessionTeam == ent->client->sess.sessionTeam && Distance(other->client->ps.origin, at) < SPARED)
		{
			return qfalse;
		}
	}
	return qtrue;
}

/// Someone worth a grenade: gone behind something a moment ago, or standing with others.
static qboolean findMark(const bot_t *bot, const gentity_t *ent, vec3_t out, int now)
{
	int i, k;

	for (i = 0; i < level.maxclients; i++)
	{
		const sight_t *sight = &bot->sight[i];
		const int     ago    = now - sight->seenTime;
		const float   away   = Distance(sight->at, ent->client->ps.origin);
		int           near   = 0;

		if (!sight->seenTime || away < THROW_NEAR || away > THROW_FAR)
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
		if ((!sight->sees && ago > 400 && ago < 4000) || (near && ago < 2000))
		{
			VectorCopy(sight->at, out);
			out[2] -= FEET;
			if (spares(ent, out))
			{
				return qtrue;
			}
		}
	}
	return qfalse;
}

static qboolean plan(bot_t *bot, const gentity_t *ent, const vec3_t mark, int now)
{
	const skill_t *skill = Skill_Get(bot->level);
	toss_t        *toss  = &bot->toss;
	vec3_t        eyes, way, lands;
	float         best = OFF_BY, yaw, pitch, middle, seconds;
	int           i;

	See_Eyes(ent, eyes);
	VectorSubtract(mark, eyes, way);
	middle = RAD2DEG(atan2(way[1], way[0]));
	for (i = 0; i < 5 && best > OFF_BY * 0.5f; i++)
	{
		yaw = middle + (i & 1 ? 8 : -8) * ((i + 1) / 2); // straight there, else off a wall
		for (pitch = -45; pitch <= 35; pitch += 8)
		{
			if (follow(ent, eyes, yaw, pitch, lands, &seconds) && Distance(lands, mark) < best && Distance(lands, ent->client->ps.origin) > THROW_NEAR * 0.8f && reaches(lands, mark))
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
	// The practised hold it for a while, so that nobody has time to run.
	toss->fuse   = MIN(3600, toss->fuse + (skill->care > 0.5f ? 200 + (int)(1500 * (1 - skill->care)) : 3000));
	toss->yaw   += crandom() * skill->error;
	toss->pitch += crandom() * skill->error * 0.5f;
	toss->weapon = grenadeOf(ent);
	toss->since  = now;
	toss->held   = qfalse;
	return qtrue;
}

qboolean Throw_Think(bot_t *bot, const gentity_t *ent, usercmd_t *cmd, int now)
{
	const skill_t       *skill = Skill_Get(bot->level);
	const playerState_t *ps    = &ent->client->ps;
	toss_t              *toss  = &bot->toss;
	vec3_t              mark;

	if (!toss->weapon)
	{
		if (now < toss->nextTime || bot->walk.leap.going || ent->waterlevel > 1 || ps->groundEntityNum == ENTITYNUM_NONE)
		{
			return qfalse;
		}
		toss->nextTime = now + 500 + rand() % 500;
		if (random() > skill->care * 0.6f || grenadeOf(ent) == WP_NONE || !findMark(bot, ent, mark, now) || !plan(bot, ent, mark, now))
		{
			return qfalse;
		}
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
	bot->look.wantYaw   = toss->yaw;
	bot->look.wantPitch = toss->pitch;
	bot->look.haste     = 1;
	cmd->weapon         = toss->weapon;
	cmd->wbuttons      &= ~WBUTTON_RELOAD;
	cmd->buttons       &= ~BUTTON_ATTACK;
	if (ps->weapon != toss->weapon)
	{
		return qtrue;
	}
	if (ps->grenadeTimeLeft > 0)
	{
		toss->held = qtrue;
	}
	// Holds it until it is time and the arm points the right way; not for too long, whatever happens.
	if (!toss->held || ps->grenadeTimeLeft > MAX(toss->fuse, 900) || (ps->grenadeTimeLeft > 1200 && fabs(AngleNormalize180(bot->look.yaw - toss->yaw)) + fabs(bot->look.pitch - toss->pitch) > 5))
	{
		cmd->buttons |= BUTTON_ATTACK;
	}
	return qtrue;
}

qboolean Throw_Flee(bot_t *bot, const gentity_t *ent, usercmd_t *cmd, int now)
{
	const skill_t *skill = Skill_Get(bot->level);
	vec3_t        feet, best = { 0, 0, 0 };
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
		else
		{
			radius = thing->methodOfDeath == MOD_DYNAMITE && thing->s.effect1Time && left < 2500 + 3000 * skill->care ? DYNAMITE : 0;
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
	if (!from)
	{
		return qfalse;
	}
	VectorCopy(ent->client->ps.origin, feet);
	feet[2] -= FEET;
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
