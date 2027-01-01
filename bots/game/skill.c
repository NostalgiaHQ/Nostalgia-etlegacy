/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file skill.c
 * @brief The levels of skill. They change how a bot plays, not only how it aims.
 */
#include "bots.h"

static const skill_t skills[SKILLS] =
{
	//              reaction turn  error  rest  settle head   view memory hears  dodge  care   team   roam
	{ "Recruit",    900,     180,  9.0f,  2.8f, 1.2f,  0.00f, 40,  1500,  0.25f, 0.05f, 0.10f, 0.15f, 0.10f },
	{ "Private",    650,     280,  6.5f,  1.9f, 1.8f,  0.05f, 48,  3000,  0.45f, 0.30f, 0.35f, 0.40f, 0.25f },
	{ "Corporal",   400,     520,  3.4f,  0.8f, 4.5f,  0.30f, 55,  5000,  0.65f, 0.60f, 0.60f, 0.65f, 0.45f },
	{ "Sergeant",   280,     750,  2.3f,  0.45f, 7.0f, 0.60f, 62,  7000,  0.85f, 0.85f, 0.85f, 0.90f, 0.65f },
	{ "Veteran",    180,     1100, 1.2f,  0.18f, 12.0f, 0.95f, 70,  9000,  1.00f, 1.00f, 1.00f, 1.00f, 0.80f },
};

const skill_t *Skill_Get(int level)
{
	return &skills[MAX(1, MIN(SKILLS, level)) - 1];
}
