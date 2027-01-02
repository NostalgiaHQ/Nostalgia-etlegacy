/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file leap.c
 * @brief Ways that are not walking: off a ledge, up or across with a jump, up and down a ladder.
 */
#include "bots.h"

#define FULL_SPEED 256.f // units a second, running
#define GRAVITY    800.f
#define LIFT       270.f // upward speed of a jump
#define RUN_UP     56.f
#define JUMP_DELAY 850   // ms between two jumps
#define LANDED     64.f  // landing this near is good enough
#define ASKEW      9.f   // this far beside the place to jump from
#define DRIFT      30.f  // units a second to the side
#define SETTLES    1500  // ms, then it jumps as it stands
#define FAILURES   2     // in a row, by any bot, and nobody tries that way for a while
#define CLOSED     60000 // ms, and twice as long after each further failure

static struct
{
	unsigned link;
	int failures, until;
} faults[64];

static void feetOf(const gentity_t *ent, vec3_t out)
{
	VectorCopy(ent->client->ps.origin, out);
	out[2] -= FEET;
}

static void finish(leap_t *leap, const gentity_t *ent, qboolean worked, int now)
{
	int i, slot = 0;

	leap->going = qfalse;
	for (i = 0; i < ARRAY_LEN(faults); i++)
	{
		if (faults[i].link == leap->to.link)
		{
			slot = i;
			break;
		}
		if (faults[i].until < faults[slot].until)
		{
			slot = i;
		}
	}
	if (worked)
	{
		if (faults[slot].link == leap->to.link)
		{
			faults[slot].failures = 0;
		}
		return;
	}
	if (faults[slot].link != leap->to.link)
	{
		faults[slot].link     = leap->to.link;
		faults[slot].failures = 0;
	}
	faults[slot].failures++;
	if (faults[slot].failures >= FAILURES)
	{
		faults[slot].until = now + (CLOSED << MIN(faults[slot].failures - FAILURES, 4));
		Nav_Close(botNav, leap->to.link, 1);
	}
	if (trap_Cvar_VariableIntegerValue("bots_report"))
	{
		G_Printf("bots: %d failed the %s from %.0f %.0f %.0f to %.0f %.0f %.0f, is at %.0f %.0f %.0f\n", (int)(ent - g_entities),
		         leap->to.how & NAV_LADDER ? "ladder" : leap->to.how & NAV_JUMP ? "jump" : "drop", leap->from.at[0], leap->from.at[1], leap->from.at[2],
		         leap->to.at[0], leap->to.at[1], leap->to.at[2], ent->client->ps.origin[0], ent->client->ps.origin[1], ent->client->ps.origin[2] - FEET);
	}
}

void Leap_Reset(void)
{
	Com_Memset(faults, 0, sizeof(faults));
}

void Leap_Reopen(int now)
{
	int i;

	for (i = 0; i < ARRAY_LEN(faults); i++)
	{
		if (faults[i].until && now >= faults[i].until)
		{
			faults[i].until = 0;
			Nav_Close(botNav, faults[i].link, 0);
		}
	}
}

void Leap_Start(leap_t *leap, const navCorner_t *from, const navCorner_t *to, int now)
{
	Com_Memset(leap, 0, sizeof(*leap));
	leap->going     = qtrue;
	leap->from      = *from;
	leap->to        = *to;
	leap->startTime = now;
}

qboolean Leap_Busy(const gentity_t *ent, const navCorner_t *from, const navCorner_t *to)
{
	const float *foot = from->at[2] < to->at[2] ? from->at : to->at;
	int         i;

	if (!(to->how & NAV_LADDER))
	{
		return qfalse;
	}
	for (i = 0; i < level.numConnectedClients; i++)
	{
		const gentity_t *other = &g_entities[level.sortedClients[i]];
		const float     *at    = other->client->ps.origin;

		if (other != ent && other->health > 0 && (other->client->ps.pm_flags & PMF_LADDER) && Square(at[0] - foot[0]) + Square(at[1] - foot[1]) < Square(48)
		    && at[2] > MIN(from->at[2], to->at[2]) - 20 && at[2] < MAX(from->at[2], to->at[2]) + 60)
		{
			return qtrue;
		}
	}
	return qfalse;
}

/// How long it takes to fall, or to jump, to a place this much higher.
static float airTime(float higher, qboolean jump)
{
	const float lift = jump ? LIFT : 0;

	return (lift + (float)sqrt(MAX(0, lift * lift - 2 * GRAVITY * higher))) / GRAVITY;
}

/// On the floor it was heading for: beside the place itself, or with a straight way to it.
static qboolean landed(const leap_t *leap, const vec3_t feet)
{
	if (fabs(feet[2] - leap->to.at[2]) > 28)
	{
		return qfalse;
	}
	return Square(feet[0] - leap->to.at[0]) + Square(feet[1] - leap->to.at[1]) < Square(LANDED) || Nav_Straight(botNav, feet, leap->to.at, NAV_WALK) ? qtrue : qfalse;
}

static void ladder(leap_t *leap, const gentity_t *ent, const vec3_t feet, look_t *look, usercmd_t *cmd, int now)
{
	const qboolean up      = leap->to.at[2] > leap->from.at[2] ? qtrue : qfalse;
	const float    *foot   = up ? leap->from.at : leap->to.at;
	const qboolean holds   = ent->client->ps.pm_flags & PMF_LADDER ? qtrue : qfalse;
	const qboolean stands  = ent->client->ps.groundEntityNum != ENTITYNUM_NONE ? qtrue : qfalse;
	const float    angle   = DEG2RAD(leap->to.face);
	vec3_t         to;

	// One holds on only while looking at the ladder, whoever shoots.
	look->wantYaw   = leap->to.face;
	look->wantPitch = 0;
	look->haste     = 1;
	if (!leap->left && fabs(AngleNormalize180(look->yaw - look->wantYaw)) > 30)
	{
		if (now - leap->startTime > 3000)
		{
			finish(leap, ent, qfalse, now);
		}
		return;
	}
	if (up ? feet[2] >= leap->to.at[2] - 1 : !holds)
	{
		// Beside the ladder: over the top, or from the platform out in front of it.
		VectorSubtract(leap->to.at, feet, to);
		to[2] = 0;
		if (up && stands && VectorLength(to) < 24)
		{
			finish(leap, ent, qtrue, now);
			return;
		}
		if (!up && stands && feet[2] < leap->from.at[2] - 30)
		{
			finish(leap, ent, qtrue, now);
			return;
		}
		if (VectorNormalize(to) > 4)
		{
			Walk_Press(look->yaw, to, holds || up ? 1 : 0.5f, cmd);
		}
	}
	else
	{
		const float aside = (foot[0] - feet[0]) * sin(angle) - (foot[1] - feet[1]) * cos(angle); // to the right

		cmd->forwardmove = up ? 127 : -127;
		cmd->rightmove   = fabs(aside) > 5 ? (aside > 0 ? 50 : -50) : 0;
	}
	if (holds)
	{
		leap->left = qtrue;
	}
	if (now - leap->startTime > 3000 + 12 * (int)fabs(leap->to.at[2] - leap->from.at[2]))
	{
		finish(leap, ent, qfalse, now);
	}
}

void Leap_Think(leap_t *leap, const gentity_t *ent, look_t *look, qboolean fighting, usercmd_t *cmd, int now)
{
	const playerState_t *ps    = &ent->client->ps;
	const qboolean      stands = ps->groundEntityNum != ENTITYNUM_NONE ? qtrue : qfalse;
	const float         higher = leap->to.at[2] - leap->from.at[2];
	vec3_t              feet, way, left;
	float               length, speed, distance;

	feetOf(ent, feet);
	if (trap_Cvar_VariableIntegerValue("bots_report") > 1)
	{
		G_Printf("leap: %d %4d ms to %.0f %.0f %.0f: at %.0f %.0f %.1f speed %.0f %.0f %.0f %s%s%s\n", (int)(ent - g_entities), now - leap->startTime, leap->to.at[0], leap->to.at[1], leap->to.at[2],
		         feet[0], feet[1], feet[2], ps->velocity[0], ps->velocity[1], ps->velocity[2], stands ? "stands " : "", leap->left ? "left " : "", ps->pm_flags & PMF_LADDER ? "ladder" : "");
	}
	if (leap->to.how & NAV_LADDER)
	{
		ladder(leap, ent, feet, look, cmd, now);
		return;
	}
	VectorSubtract(leap->to.at, leap->from.at, way);
	way[2] = 0;
	length = VectorNormalize(way);
	VectorSubtract(leap->to.at, feet, left);
	left[2] = 0;
	if (!fighting)
	{
		look->wantYaw   = RAD2DEG(atan2(way[1], way[0]));
		look->wantPitch = 10;
		look->haste     = 1;
	}

	if (leap->left)
	{
		if (stands && now - leap->leftTime > 100)
		{
			// Off a ledge any floor further down will do: the way goes on from there.
			finish(leap, ent, (!(leap->to.how & NAV_JUMP) && feet[2] < leap->from.at[2] - 14) || landed(leap, feet) ? qtrue : qfalse, now);
			return;
		}
		// In the air one still steers a little: on towards the place, or back when it is behind.
		if (VectorNormalize(left) > 6)
		{
			Walk_Press(look->yaw, left, 1, cmd);
		}
		if (leap->to.how & NAV_DUCK)
		{
			cmd->upmove = -127;
		}
		if (now - leap->leftTime > 3500)
		{
			finish(leap, ent, qfalse, now);
		}
		return;
	}
	if (now - leap->startTime > 2500)
	{
		finish(leap, ent, qfalse, now);
		return;
	}
	if (leap->to.how & NAV_JUMP)
	{
		const float along = DotProduct(ps->velocity, way);
		const float past  = (feet[0] - leap->from.at[0]) * way[0] + (feet[1] - leap->from.at[1]) * way[1]; // the starting point
		const float side  = fabs((feet[0] - leap->from.at[0]) * way[1] - (feet[1] - leap->from.at[1]) * way[0]);
		const float drift = fabs(ps->velocity[0] * way[1] - ps->velocity[1] * way[0]);
		// What it jumps onto may be narrow, and in the air it can hardly steer: first in front of it, and not sliding past.
		const qboolean askew = (side > ASKEW || drift > DRIFT) && now - leap->startTime < SETTLES ? qtrue : qfalse;

		// A step was enough, before the jump was ready.
		// A slope may even have carried it on beyond the place.
		if (stands && (higher > 16 ? feet[2] > leap->to.at[2] - 6 : past > length - 8) && (landed(leap, feet) || (higher > 16 && past > length && past < length + 120)))
		{
			finish(leap, ent, qtrue, now);
			return;
		}
		speed = length / airTime(higher, qtrue);
		if (length > 60 && !leap->back && along < speed * 0.8f && past > -16 && now - leap->startTime < 100)
		{
			vec3_t behind;

			VectorMA(leap->from.at, -RUN_UP, way, behind);
			leap->back = Nav_Straight(botNav, feet, behind, NAV_WALK) ? qtrue : qfalse;
		}
		if (leap->back)
		{
			vec3_t away;

			VectorNegate(way, away);
			Walk_Press(look->yaw, away, 1, cmd);
			if (past < -RUN_UP + 12 || now - leap->startTime > 700)
			{
				leap->back = qfalse;
			}
			return;
		}
		if (stands && higher > 16 && length < 48 && ((ps->pm_flags & PMF_JUMP_HELD) || now - ent->client->pmext.jumpTime < JUMP_DELAY || VectorLength(ps->velocity) > along + 60 || askew))
		{
			vec3_t to;

			// Not ready to jump: waits right in front of it. Pushing on would only slide it along the wall.
			VectorSubtract(leap->from.at, feet, to);
			to[2] = 0;
			distance = VectorNormalize(to);
			VectorMA(to, -0.01f, ps->velocity, to);
			if (distance > 6 || VectorLength(ps->velocity) > 60)
			{
				Walk_Press(look->yaw, to, distance > 24 ? 1 : 0.5f, cmd);
			}
			return;
		}
		Walk_Press(look->yaw, way, 1, cmd);
		if (speed > FULL_SPEED * 0.9f)
		{
			cmd->buttons |= BUTTON_SPRINT;
		}
		if (stands && past > -10 && !(ps->pm_flags & PMF_JUMP_HELD))
		{
			cmd->upmove = 127;
		}
		if (!stands && ps->velocity[2] > 60)
		{
			leap->left     = qtrue;
			leap->leftTime = now;
		}
		return;
	}
	speed = MAX(100, length / airTime(higher, qfalse));
	Walk_Press(look->yaw, way, MIN(1, speed / FULL_SPEED), cmd);
	if (leap->to.how & NAV_DUCK)
	{
		cmd->upmove = -127;
	}
	if (!stands && feet[2] < leap->from.at[2] - 8)
	{
		leap->left     = qtrue;
		leap->leftTime = now;
	}
	else if (stands && feet[2] < leap->from.at[2] - 14) // slid down
	{
		finish(leap, ent, qtrue, now);
	}
}
