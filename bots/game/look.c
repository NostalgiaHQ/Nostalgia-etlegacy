/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file look.c
 * @brief Turns the head as a hand on a mouse would: fast at first, slower near the mark.
 */
#include "bots.h"

static void anglesTo(const vec3_t from, const vec3_t at, float *yaw, float *pitch)
{
	vec3_t way;

	VectorSubtract(at, from, way);
	*yaw   = RAD2DEG(atan2(way[1], way[0]));
	*pitch = -RAD2DEG(atan2(way[2], sqrt(way[0] * way[0] + way[1] * way[1])));
}

void Look_At(look_t *look, const vec3_t from, const vec3_t at, float haste)
{
	anglesTo(from, at, &look->wantYaw, &look->wantPitch);
	look->haste = haste;
}

float Look_Off(const look_t *look, const vec3_t from, const vec3_t at)
{
	float yaw, pitch;

	anglesTo(from, at, &yaw, &pitch);
	yaw = AngleNormalize180(yaw - look->yaw) * cos(DEG2RAD(pitch));
	return (float)sqrt(Square(yaw) + Square(pitch - look->pitch));
}

void Look_Turn(look_t *look, const skill_t *skill, float seconds)
{
	const float most  = MAX(60, skill->turn * look->haste) * seconds;
	const float part  = MIN(1, seconds * (6 + skill->turn / 45));
	float       yaw   = AngleNormalize180(look->wantYaw - look->yaw) * part;
	float       pitch = (look->wantPitch - look->pitch) * part;
	const float both  = (float)sqrt(yaw * yaw + pitch * pitch);

	if (both > most)
	{
		yaw   *= most / both;
		pitch *= most / both;
	}
	look->yaw   = AngleNormalize180(look->yaw + yaw);
	look->pitch = Com_Clamp(-85, 85, look->pitch + pitch);
}
