/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file walk.c
 * @brief Walking along a way: turning, keeping clear of other players, and getting free when stuck.
 */
#include "bots.h"

#define REPATH      600   // work the way out again this often (ms): the bot may have been pushed off it
#define CORNER_NEAR 4.f   // at a corner
#define CORNER_CUT  80.f  // from here on it may head for the next one, if nothing is in between
#define ARRIVED     40.f
#define EDGE_NEAR   12.f  // near enough to where a jump, a drop or a ladder starts
#define CHECK       500   // look for being stuck this often (ms)
#define CHECK_MOVE  20.f  // moving less than this in that time is stuck; walking makes about 100
#define PERSONAL    110.f // players closer than this are walked around
#define HOP         150   // held up this long (ms), it jumps: rubble and kerbs a little too high to step on
#define YIELD       1200  // lets others through first for this long at most (ms)
#define PATIENCE    3000  // free this long (ms) before the next time counts as a new one
#define CROWDED     130.f // near enough to the goal when others stand in the way

static void feetOf(const gentity_t *ent, vec3_t out)
{
	VectorCopy(ent->client->ps.origin, out);
	out[2] -= FEET;
}

/// At the height of a corner, or floating above it.
static qboolean levelWith(const gentity_t *ent, const vec3_t feet, const navCorner_t *corner)
{
	return feet[2] - corner->at[2] > -72 && (feet[2] - corner->at[2] < 72 || ent->waterlevel > 1) ? qtrue : qfalse;
}

static float flatDistance(const vec3_t a, const vec3_t b)
{
	return (float)sqrt(Square(a[0] - b[0]) + Square(a[1] - b[1]));
}

void Walk_To(walk_t *w, gentity_t *ent, const vec3_t goal, int now)
{
	const navWalker_t who       = w->who;
	const navShun_t   shun      = w->shun;
	const int         shunUntil = w->shunUntil;

	Com_Memset(w, 0, sizeof(*w));
	w->who       = who;
	w->shun      = shun;
	w->shunUntil = shunUntil;
	VectorCopy(goal, w->goal);
	VectorCopy(ent->client->ps.origin, w->checkAt);
	w->going     = qtrue;
	w->startTime = w->checkTime = now;
}

int Walk_Allowed(const gentity_t *ent)
{
	return NAV_WALK | NAV_CROUCH | NAV_DOOR | NAV_SWIM | NAV_LINK | (ent->client->sess.sessionTeam == TEAM_AXIS ? NAV_AXIS : NAV_ALLIES);
}

/// A closed door just ahead: looks at it and presses the use key now and then, as a person would.
static void openDoor(walk_t *w, look_t *look, gentity_t *ent, const vec3_t dir, usercmd_t *cmd, int now)
{
	vec3_t    eyes, ahead;
	trace_t   tr;
	gentity_t *door;

	VectorCopy(ent->client->ps.origin, eyes);
	eyes[2] += ent->client->ps.viewheight;
	VectorMA(eyes, 80, dir, ahead);
	trap_Trace(&tr, eyes, NULL, NULL, ahead, ent->s.number, CONTENTS_SOLID | CONTENTS_PLAYERCLIP);
	door = &g_entities[tr.entityNum];
	if (tr.fraction == 1.f || tr.entityNum >= ENTITYNUM_WORLD || !door->classname || Q_stricmpn(door->classname, "func_door", 9))
	{
		return;
	}
	Look_At(look, eyes, ahead, 1);
	if (Look_Off(look, eyes, ahead) < 25 && door->s.pos.trType == TR_STATIONARY && door->s.apos.trType == TR_STATIONARY && now - w->doorTime > 700)
	{
		cmd->buttons |= BUTTON_ACTIVATE;
		w->doorTime   = now;
	}
}

/// The way finder keeps to cheap ground, but its corners are joined by straight lines: puts one more corner beside each
/// place to keep away from that such a line still leads over.
static void goRound(walk_t *w, const vec3_t feet)
{
	int i, k, side;

	for (i = 1; i < w->count && i < 6 && w->count < WALK_CORNERS; i++)
	{
		const float *from = i == 1 ? feet : w->corners[i - 1].at, *to = w->corners[i].at;
		const float length = flatDistance(from, to);
		vec3_t      way;

		if (w->corners[i].link || length < 8)
		{
			continue;
		}
		VectorSet(way, (to[0] - from[0]) / length, (to[1] - from[1]) / length, 0);
		for (k = 0; k < w->who.shunCount; k++)
		{
			const navShun_t *shun = &w->who.shuns[k];

			if (shun->radius > NAV_WIDE)
			{
				continue; // nothing to step round: a whole place to stay away from
			}
			const float along = (shun->at[0] - from[0]) * way[0] + (shun->at[1] - from[1]) * way[1];
			const float aside = (shun->at[0] - from[0]) * way[1] - (shun->at[1] - from[1]) * way[0]; // to the right
			const float part  = Com_Clamp(0, 1, along / length);

			if (along < -shun->radius * 0.5f || along > length + shun->radius * 0.5f || fabs(aside) > shun->radius || fabs(from[2] + (to[2] - from[2]) * part - shun->at[2]) > 72
			    || flatDistance(from, shun->at) < shun->radius * 0.6f || flatDistance(to, shun->at) < shun->radius * 0.6f)
			{
				continue;
			}
			for (side = 0; side < 2; side++)
			{
				const float reach = (shun->radius + 12) * ((aside > 0) == (side == 0) ? -1 : 1); // first round the nearer side
				vec3_t      beside, place;

				VectorSet(beside, shun->at[0] + way[1] * reach, shun->at[1] - way[0] * reach, from[2] + (to[2] - from[2]) * part);
				if (Nav_Place(botNav, beside, 12, place) && Nav_Straight(botNav, from, place, NAV_WALK) && Nav_Straight(botNav, place, to, NAV_WALK))
				{
					memmove(&w->corners[i + 1], &w->corners[i], sizeof(w->corners[0]) * (w->count - i));
					Com_Memset(&w->corners[i], 0, sizeof(w->corners[i]));
					VectorCopy(place, w->corners[i].at);
					w->corners[i].how = NAV_WALK;
					w->count++;
					i++;
					break;
				}
			}
			break;
		}
	}
}

static void findWay(walk_t *w, const gentity_t *ent, const vec3_t feet, int now)
{
	w->who.allowed = Walk_Allowed(ent);
	w->who.shuns   = Shun_List(ent, w, now, &w->who.shunCount);
	w->count       = Nav_Path(botNav, feet, w->goal, &w->who, w->corners, WALK_CORNERS, &w->whole, NULL);
	goRound(w, feet);
	w->who.shuns   = NULL;
	w->next        = w->count > 1 ? 1 : 0;
	w->pathTime    = now;
}

/// At a narrow place the one nearest to it goes first; the others stop for a moment, or all of them jam in the door.
static qboolean letThrough(walk_t *w, const gentity_t *ent, const vec3_t feet, int now)
{
	const float *corner = w->corners[w->next].at;
	const float mine    = flatDistance(feet, corner);
	int         i;

	if (mine < 120 && now >= w->freeUntil)
	{
		for (i = 0; i < level.numConnectedClients; i++)
		{
			const gentity_t *other = &g_entities[level.sortedClients[i]];

			if (other == ent || !other->r.linked || !(other->r.contents & CONTENTS_BODY) || VectorLength(other->client->ps.velocity) < 15
			    || Distance(other->r.currentOrigin, ent->client->ps.origin) > 56 || flatDistance(other->r.currentOrigin, corner) > mine - 6)
			{
				continue;
			}
			if (!w->waitSince)
			{
				w->waitSince = now;
			}
			return now - w->waitSince < YIELD ? qtrue : qfalse;
		}
	}
	if (now - w->waitSince > YIELD * 2)
	{
		w->waitSince = 0;
	}
	return qfalse;
}

/// Leans the direction away from players just ahead. Two who meet both keep to their right.
static void avoidPlayers(const gentity_t *ent, vec3_t dir)
{
	vec3_t push = { 0, 0, 0 };
	int    i;

	for (i = 0; i < level.numConnectedClients; i++)
	{
		const gentity_t *other = &g_entities[level.sortedClients[i]];
		vec3_t          to;
		float           distance, ahead, side;

		if (other == ent || !other->inuse || !other->r.linked || other->health <= 0 || !(other->r.contents & CONTENTS_BODY))
		{
			continue;
		}
		VectorSubtract(other->r.currentOrigin, ent->client->ps.origin, to);
		if (fabs(to[2]) > 72)
		{
			continue;
		}
		to[2]    = 0;
		distance = VectorNormalize(to);
		ahead    = DotProduct(to, dir);
		if (distance > PERSONAL || ahead < 0.2f)
		{
			continue;
		}
		side     = dir[0] * to[1] - dir[1] * to[0]; // above 0: the other one is to the left
		side     = side > -0.1f ? 1 : -1;
		ahead   *= 2 * (1 - distance / PERSONAL) + 0.2f; // the closer, the further round
		push[0] += dir[1] * side * ahead;
		push[1] -= dir[0] * side * ahead;
	}
	VectorAdd(dir, push, dir);
	VectorNormalize(dir);
}

/// Steers against drifting sideways. Players keep some of their speed when they turn; without this they circle a corner.
static void brakeDrift(const gentity_t *ent, vec3_t dir)
{
	const float *v    = ent->client->ps.velocity;
	const float along = v[0] * dir[0] + v[1] * dir[1];

	dir[0] = dir[0] * 200 - (v[0] - along * dir[0]);
	dir[1] = dir[1] * 200 - (v[1] - along * dir[1]);
	VectorNormalize(dir);
}

void Walk_Press(float yaw, const vec3_t dir, float speed, usercmd_t *cmd)
{
	const float angle   = DEG2RAD(yaw);
	const float forward = dir[0] * cos(angle) + dir[1] * sin(angle), right = dir[0] * sin(angle) - dir[1] * cos(angle);
	const float most    = MAX(fabs(forward), fabs(right));

	if (most > 0.01f)
	{
		cmd->forwardmove = (signed char)(127 * speed * forward / most);
		cmd->rightmove   = (signed char)(127 * speed * right / most);
	}
}

static qboolean touchesPlayer(const gentity_t *ent)
{
	int i;

	for (i = 0; i < level.numConnectedClients; i++)
	{
		const gentity_t *other = &g_entities[level.sortedClients[i]];

		if (other != ent && other->r.linked && (other->r.contents & CONTENTS_BODY) && Distance(other->r.currentOrigin, ent->client->ps.origin) < 60)
		{
			return qtrue;
		}
	}
	return qfalse;
}

static qboolean headsAgainst(const walk_t *w, const vec3_t dir)
{
	const float *at = w->corners[w->next].at, *from = w->corners[MAX(0, w->next - 1)].at;

	return w->count && (at[0] - from[0]) * dir[0] + (at[1] - from[1]) * dir[1] < 0 ? qtrue : qfalse;
}

/// Someone comes the other way through a place too narrow for two: the one with the higher number makes room.
static qboolean makesRoom(const gentity_t *ent, const vec3_t dir)
{
	int i;

	for (i = 0; i < level.numConnectedClients; i++)
	{
		const int       num    = level.sortedClients[i];
		const gentity_t *other = &g_entities[num];
		vec3_t          to;

		if (other == ent || !other->r.linked || !(other->r.contents & CONTENTS_BODY) || Distance(other->r.currentOrigin, ent->client->ps.origin) > 60)
		{
			continue;
		}
		VectorSubtract(other->r.currentOrigin, ent->client->ps.origin, to);
		to[2] = 0;
		VectorNormalize(to);
		if (DotProduct(to, dir) < 0.4f)
		{
			continue;
		}
		if (!bots[num].ours)
		{
			return qtrue; // people go first
		}
		if (bots[num].walk.going && num < ent - g_entities && headsAgainst(&bots[num].walk, dir))
		{
			return qtrue;
		}
	}
	return qfalse;
}

static void checkStuck(walk_t *w, const gentity_t *ent, const vec3_t dir, int now)
{
	if (ent->client->ps.pm_flags & PMF_TIME_LOCKPLAYER)
	{
		VectorCopy(ent->client->ps.origin, w->checkAt); // just revived: the game holds it where it is
		w->checkTime = w->movedTime = now;
		return;
	}
	if (now - w->checkTime < CHECK)
	{
		return;
	}
	if (now >= w->freeUntil && Distance(ent->client->ps.origin, w->checkAt) < CHECK_MOVE)
	{
		w->stuck++;
		w->tries++;
		// First a little to one side; the longer it lasts, the further round and the longer.
		w->freeUntil = now + 300 + 100 * MIN(w->tries, 8);
		w->freeYaw   = (rand() & 1 ? 1 : -1) * (60 + MIN(w->tries, 6) * 20 * random());
		w->pathTime  = 0;
		if (makesRoom(ent, dir))
		{
			w->backUntil = now + 700 + rand() % 500;
			w->freeUntil = 0;
		}
		else if (w->tries >= 3 && !touchesPlayer(ent))
		{
			// Not this way, whatever the mesh says.
			VectorMA(ent->client->ps.origin, 24, dir, w->shun.at);
			w->shun.at[2]  -= FEET;
			w->shun.radius  = 30;
			w->shun.dear    = 600;
			w->shunUntil    = now + 20000;
		}
		if (trap_Cvar_VariableIntegerValue("bots_report"))
		{
			trace_t tr;
			vec3_t  ahead, dir, up;

			// What is in the way, a step's height up.
			VectorSubtract(w->corners[w->next].at, ent->client->ps.origin, dir);
			dir[2] = 0;
			VectorNormalize(dir);
			VectorCopy(ent->client->ps.origin, up);
			up[2] += 18;
			VectorMA(up, 16, dir, ahead);
			trap_Trace(&tr, up, ent->r.mins, ent->r.maxs, ahead, ent->s.number, MASK_PLAYERSOLID);
			G_Printf("bots: %d in the way: %s, side %.1f %.1f %.1f, free %.2f%s, speed %.0f\n", (int)(ent - g_entities),
			         tr.fraction == 1.f && !tr.startsolid ? "nothing" : tr.entityNum == ENTITYNUM_WORLD ? "the map" : g_entities[tr.entityNum].classname ? g_entities[tr.entityNum].classname : "?",
			         tr.plane.normal[0], tr.plane.normal[1], tr.plane.normal[2], tr.fraction, tr.startsolid ? " (inside it)" : "", VectorLength(ent->client->ps.velocity));
			G_Printf("bots: %d %s at %.0f %.0f %.0f, going to %.0f %.0f %.0f\n", (int)(ent - g_entities), touchesPlayer(ent) ? "blocked by a player" : "stuck", ent->client->ps.origin[0], ent->client->ps.origin[1],
			         ent->client->ps.origin[2] - FEET, w->corners[w->next].at[0], w->corners[w->next].at[1], w->corners[w->next].at[2]);
		}
	}
	else if (now >= w->freeUntil + PATIENCE)
	{
		w->tries = 0;
	}
	VectorCopy(ent->client->ps.origin, w->checkAt);
	w->checkTime = now;
}

qboolean Walk_Think(bot_t *bot, gentity_t *ent, qboolean fighting, usercmd_t *cmd, int now)
{
	walk_t *w = &bot->walk;
	vec3_t feet, dir;
	float  distance, turn;

	if (w->leap.going)
	{
		Leap_Think(&w->leap, ent, &bot->look, fighting, cmd, now);
		VectorCopy(ent->client->ps.origin, w->checkAt);
		w->checkTime = w->movedTime = now;
		w->pathTime  = 0;
		return qfalse;
	}
	feetOf(ent, feet);
	if (!w->pathTime || (now - w->pathTime >= REPATH && (ent->client->ps.groundEntityNum != ENTITYNUM_NONE || ent->waterlevel > 1)))
	{
		findWay(w, ent, feet, now);
	}
	if (!w->count)
	{
		return qfalse;
	}
	while (w->next < w->count - 1)
	{
		distance = flatDistance(feet, w->corners[w->next].at);
		if (w->corners[w->next + 1].link)
		{
			if (distance > EDGE_NEAR || !levelWith(ent, feet, &w->corners[w->next]))
			{
				break;
			}
			if (Leap_Busy(ent, &w->corners[w->next], &w->corners[w->next + 1]))
			{
				VectorCopy(ent->client->ps.origin, w->checkAt);
				w->checkTime = w->movedTime = now;
				return qfalse;
			}
			Leap_Start(&w->leap, &w->corners[w->next], &w->corners[w->next + 1], now);
			return qfalse;
		}
		if (distance > CORNER_NEAR + 10 * MIN(w->tries, 2) && (distance > CORNER_CUT || !Nav_Straight(botNav, feet, w->corners[w->next + 1].at, w->corners[w->next].how & w->corners[w->next + 1].how)))
		{
			break;
		}
		w->next++;
	}
	if (flatDistance(feet, w->corners[w->next].at) > flatDistance(w->corners[w->next].at, w->corners[MAX(w->next - 1, 0)].at) + 32)
	{
		w->pathTime = 0; // pushed off the way
	}
	distance = flatDistance(feet, w->corners[w->next].at);
	if (w->next == w->count - 1 && distance < ARRIVED && levelWith(ent, feet, &w->corners[w->next]) && (flatDistance(feet, w->goal) < ARRIVED * 2 || !w->whole))
	{
		w->going = qfalse;
		return qtrue;
	}

	VectorSubtract(w->corners[w->next].at, feet, dir);
	dir[2] = 0;
	VectorNormalize(dir);
	turn = AngleNormalize180(RAD2DEG(atan2(dir[1], dir[0])) - bot->look.yaw);
	if (!fighting)
	{
		// Looks where it goes: along the way rather than at its feet.
		const navCorner_t *far = &w->corners[distance < 120 && w->next < w->count - 1 ? w->next + 1 : w->next];
		vec3_t            eyes, at;

		See_Eyes(ent, eyes);
		VectorCopy(far->at, at);
		at[2] += FEET + 30;
		if (flatDistance(feet, at) > 24)
		{
			if (now >= bot->look.glanceTime)
			{
				// To the side every few seconds, seldom right behind. The careless look at where they walk.
				bot->look.glance      = AngleNormalize180(bot->look.yaw + (rand() & 1 ? 1 : -1) * (random() < 0.15f ? 170 : 40 + 60 * random()));
				bot->look.glanceUntil = bot->look.glanceTime ? now + 300 + rand() % 400 : 0;
				bot->look.glanceTime  = now + 2000 + (int)(7000 * random() * (1.4f - Skill_Get(bot->level)->care));
			}
			if (now < bot->look.glanceUntil && distance > 100)
			{
				bot->look.wantYaw   = bot->look.glance;
				bot->look.wantPitch = 0;
				bot->look.haste     = 0.6f;
			}
			else
			{
				Look_At(&bot->look, eyes, at, 0.8f);
				bot->look.wantPitch = Com_Clamp(-25, 25, bot->look.wantPitch);
			}
		}
	}

	if (letThrough(w, ent, feet, now))
	{
		VectorCopy(ent->client->ps.origin, w->checkAt);
		w->checkTime = w->movedTime = now;
		return qfalse;
	}
	checkStuck(w, ent, dir, now);
	if (now < w->backUntil)
	{
		vec3_t back, to;

		VectorNegate(dir, back);
		VectorMA(feet, 40, back, to);
		if (Nav_Straight(botNav, feet, to, NAV_WALK))
		{
			Walk_Press(bot->look.yaw, back, 1, cmd);
		}
		VectorCopy(ent->client->ps.origin, w->checkAt);
		w->checkTime = w->movedTime = now;
		return qfalse;
	}
	if (w->tries > 1 && flatDistance(feet, w->goal) < CROWDED + 20 * w->tries && touchesPlayer(ent))
	{
		w->going = qfalse;
		return qtrue;
	}
	if (now - w->startTime < 500 || Square(ent->client->ps.velocity[0]) + Square(ent->client->ps.velocity[1]) > Square(40))
	{
		w->movedTime = now;
	}
	if (now < w->freeUntil)
	{
		const float angle = DEG2RAD(w->freeYaw), x = dir[0];

		dir[0]      = x * cos(angle) - dir[1] * sin(angle);
		dir[1]      = x * sin(angle) + dir[1] * cos(angle);
		cmd->upmove = 127;
	}
	else
	{
		openDoor(w, &bot->look, ent, dir, cmd, now);
		if (fighting && !(w->corners[w->next].how & (NAV_CROUCH | NAV_SWIM)))
		{
			Fight_Dodge(bot, ent, dir, now);
			if (VectorLengthSquared(dir) < 0.5f)
			{
				VectorCopy(ent->client->ps.origin, w->checkAt);
				w->checkTime = w->movedTime = now;
				return qfalse;
			}
		}
		avoidPlayers(ent, dir);
		brakeDrift(ent, dir);
		if (ent->waterlevel > 1)
		{
			cmd->upmove = 127; // swimming: stay at the surface, where the air is
		}
		else if (w->corners[w->next].how & NAV_CROUCH)
		{
			cmd->upmove = -127;
		}
		else if (!fighting && fabs(turn) < 40 && (distance > 60 || w->next == w->count - 1))
		{
			cmd->buttons |= BUTTON_SPRINT;
		}
		if (now - w->movedTime > HOP && ent->waterlevel < 2 && !(w->corners[w->next].how & NAV_CROUCH) && !touchesPlayer(ent))
		{
			cmd->upmove  = 127;
			w->movedTime = now;
		}
	}
	Walk_Press(bot->look.yaw, dir, 1, cmd);
	return qfalse;
}
