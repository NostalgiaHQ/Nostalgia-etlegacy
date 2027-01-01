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

float Look_Behind(const look_t *look)
{
	const float yaw = AngleNormalize180(look->wantYaw - look->yaw) * cos(DEG2RAD(look->pitch));

	return (float)sqrt(Square(yaw) + Square(look->wantPitch - look->pitch));
}

/// A hand has weight: it speeds up, slows down before the mark, and goes a little past it when it was in a hurry.
void Look_Turn(look_t *look, const skill_t *skill, float seconds)
{
	const float most  = MAX(60, skill->turn * look->haste);
	const float quick = 7 + skill->turn / 45; // how hard it pulls
	const float steps = 5, part = seconds / steps;
	int         i;

	for (i = 0; i < steps; i++)
	{
		const float yaw = AngleNormalize180(look->wantYaw - look->yaw), pitch = look->wantPitch - look->pitch;
		float       both;

		look->speed[0] += (yaw * quick * quick - 1.6f * quick * look->speed[0]) * part;
		look->speed[1] += (pitch * quick * quick - 1.6f * quick * look->speed[1]) * part;
		both            = (float)sqrt(Square(look->speed[0]) + Square(look->speed[1]));
		if (both > most)
		{
			look->speed[0] *= most / both;
			look->speed[1] *= most / both;
		}
		look->yaw   = AngleNormalize180(look->yaw + look->speed[0] * part);
		look->pitch = Com_Clamp(-85, 85, look->pitch + look->speed[1] * part);
	}
}
