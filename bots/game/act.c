/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file act.c
 * @brief What the hands do at the place itself: pliers, dynamite, syringe, packs.
 */
#include "bots.h"

#define PRESSED 300.f // an enemy this near has to be dealt with first
#define BESIDE  500.f
#define REACH 46.f // from the eyes of someone crouched, to dynamite on the floor or a comrade who lies there

qboolean Act_Within(const gentity_t *ent, const vec3_t mins, const vec3_t maxs)
{
	int i;

	for (i = 0; i < 3; i++)
	{
		if (ent->r.absmax[i] < mins[i] + 1 || ent->r.absmin[i] > maxs[i] - 1)
		{
			return qfalse;
		}
	}
	return qtrue;
}

/// The game's own test, by the thing's real shape: the box round one that stands at an angle is far wider than it is.
qboolean Act_Touches(const vec3_t feet, float wide, const gentity_t *thing)
{
	const vec3_t mins = { feet[0] - wide, feet[1] - wide, feet[2] };
	const vec3_t maxs = { feet[0] + wide, feet[1] + wide, feet[2] + 72 };

	return trap_EntityContactCapsule(mins, maxs, thing);
}

gentity_t *Act_Dynamite(const vec3_t mins, const vec3_t maxs, team_t team, qboolean armed)
{
	int i, k;

	for (i = MAX_CLIENTS; i < level.num_entities; i++)
	{
		gentity_t *ent = &g_entities[i];

		if (!ent->inuse || ent->s.eType != ET_MISSILE || ent->methodOfDeath != MOD_DYNAMITE || ent->s.teamNum != team || (ent->s.effect1Time != 0) != armed)
		{
			continue;
		}
		for (k = 0; k < 3 && ent->r.currentOrigin[k] > mins[k] - 60 && ent->r.currentOrigin[k] < maxs[k] + 60; k++)
		{
		}
		if (k == 3)
		{
			return ent;
		}
	}
	return NULL;
}

qboolean Act_Charged(const gentity_t *ent, weapon_t weapon)
{
	const weaponTable_t *table = GetWeaponTableData(weapon);
	const int           side   = ent->client->sess.sessionTeam == TEAM_AXIS ? 0 : 1;
	int                 full;

	switch (ent->client->sess.playerType)
	{
	case PC_SOLDIER:    full = level.soldierChargeTime[side]; break;
	case PC_MEDIC:      full = level.medicChargeTime[side]; break;
	case PC_ENGINEER:   full = level.engineerChargeTime[side]; break;
	case PC_FIELDOPS:   full = level.fieldopsChargeTime[side]; break;
	default:            full = level.covertopsChargeTime[side]; break;
	}
	return COM_BitCheck(ent->client->ps.weapons, weapon) && level.time - ent->client->ps.classWeaponTime >= full * table->chargeTimeCoeff[BG_IsSkillAvailable(ent->client->sess.skill, table->skillBased, table->chargeTimeSkill)] ? qtrue : qfalse;
}

/// Takes something in hand. Returns qtrue once it can be used.
static qboolean hold(const gentity_t *ent, weapon_t weapon, usercmd_t *cmd)
{
	cmd->weapon = weapon;
	cmd->wbuttons &= ~WBUTTON_RELOAD;
	return ent->client->ps.weapon == weapon && ent->client->ps.weaponstate != WEAPON_RAISING && ent->client->ps.weaponstate != WEAPON_DROPPING && ent->client->ps.weaponstate != WEAPON_RELOADING ? qtrue : qfalse;
}

/// Goes a step nearer to something. Returns qtrue when it is near enough already.
static qboolean closeIn(const bot_t *bot, const gentity_t *ent, const vec3_t to, float near, usercmd_t *cmd)
{
	vec3_t way;
	float  distance;

	VectorSubtract(to, ent->client->ps.origin, way);
	way[2]   = 0;
	distance = VectorNormalize(way);
	if (distance > near)
	{
		Walk_Press(bot->look.yaw, way, distance > near + 60 ? 1 : 0.4f, cmd);
		return qfalse;
	}
	return qtrue;
}

/// Works on something with the hands: looks at it and holds the button.
static void workOn(bot_t *bot, const gentity_t *ent, weapon_t with, const vec3_t at, float slack, usercmd_t *cmd)
{
	vec3_t eyes;

	See_Eyes(ent, eyes);
	Look_At(&bot->look, eyes, at, 1);
	if (hold(ent, with, cmd) && Look_Off(&bot->look, eyes, at) < slack)
	{
		cmd->buttons |= BUTTON_ATTACK;
	}
}

/// Waits at a cabinet for as long as it gives something. One for health has no ammunition, and an empty one has nothing.
static void mend(bot_t *bot, const gentity_t *ent, usercmd_t *cmd, int now)
{
	const weapon_t weapon = Fight_Weapon(ent, 800);
	const int      has    = ent->health * 10 + (weapon == WP_NONE ? 0 : Fight_Clip(ent, weapon) + Fight_Ammo(ent, weapon));

	// Not in the task: that one is made anew every other second.
	if (has > bot->mendHas || now - bot->mendSeen > 3000)
	{
		bot->mendSince = now;
	}
	bot->mendHas  = has;
	bot->mendSeen = now;
	if (now - bot->mendSince > 2200)
	{
		bot->mendTime  = now + 20000;
		bot->thinkTime = 0;
	}
	if (!Act_Within(ent, g_entities[bot->task.ent].r.absmin, g_entities[bot->task.ent].r.absmax))
	{
		closeIn(bot, ent, bot->task.at, 8, cmd);
	}
}

/// Whether pliers held out at this would work on what is meant for the place: the game wants the ground or the open there.
/// On the steel of the tank itself they do nothing.
static qboolean takesPliers(const gentity_t *ent, const vec3_t eyes, const vec3_t at)
{
	vec3_t  way, end;
	trace_t tr;

	VectorSubtract(at, eyes, way);
	VectorNormalize(way);
	VectorMA(eyes, CH_MAX_DIST, way, end);
	trap_EngineerTrace((gentity_t *)ent, &tr, eyes, NULL, NULL, end, ent->s.number, MASK_SHOT);
	return tr.fraction == 1.f || tr.entityNum == ENTITYNUM_WORLD || tr.entityNum == ENTITYNUM_NONE || Distance(eyes, tr.endpos) > CH_BREAKABLE_DIST || g_entities[tr.entityNum].s.eType == ET_CONSTRUCTIBLE ? qtrue : qfalse;
}

/// Where to hold them: at the thing when that works, else at the ground beside it, else past it.
static void findHold(const gentity_t *ent, const vec3_t eyes, vec3_t at)
{
	const float straight = RAD2DEG(atan2(at[1] - eyes[1], at[0] - eyes[0]));
	int         i;

	for (i = 0; i < 16 && !takesPliers(ent, eyes, at); i++)
	{
		const float yaw = DEG2RAD(straight + (i & 1 ? 45 : -45) * ((i % 8 + 1) / 2));

		VectorSet(at, eyes[0] + 40 * cos(yaw), eyes[1] + 40 * sin(yaw), eyes[2] - (i < 8 ? 45 : 4));
	}
}

static qboolean build(bot_t *bot, gentity_t *ent, usercmd_t *cmd)
{
	gentity_t *thing = &g_entities[bot->task.target];
	vec3_t    at, eyes;

	VectorCopy(ent->client->ps.origin, at);
	at[2] += ent->r.mins[2];
	if (!Act_Within(ent, bot->task.mins, bot->task.maxs))
	{
		return qfalse;
	}
	if (!Act_Touches(at, 18, &g_entities[bot->task.ent]))
	{
		if (!bot->walk.going)
		{
			closeIn(bot, ent, bot->task.at, 4, cmd);
		}
		return qfalse;
	}
	if (!ReadyToConstruct(ent, thing, qfalse))
	{
		bot->task.stage = 1; // spent: gather strength with the gun in hand
	}
	else if (bot->task.stage == 1 && level.time - ent->client->ps.classWeaponTime > level.engineerChargeTime[ent->client->sess.sessionTeam == TEAM_AXIS ? 0 : 1] * 0.35f)
	{
		bot->task.stage = 0;
	}
	if (bot->task.stage == 1)
	{
		return qfalse;
	}
	// Down in front of it: the pliers work on whatever is meant for this place, as long as nothing else is in the way.
	See_Eyes(ent, eyes);
	VectorAdd(bot->task.mins, bot->task.maxs, at);
	VectorScale(at, 0.5f, at);
	if (Distance(at, eyes) < 30)
	{
		VectorSet(at, eyes[0] + 40 * cos(DEG2RAD(bot->look.yaw)), eyes[1] + 40 * sin(DEG2RAD(bot->look.yaw)), eyes[2] - 30);
	}
	findHold(ent, eyes, at);
	workOn(bot, ent, WP_PLIERS, at, 12, cmd);
	return qtrue;
}

static qboolean blow(bot_t *bot, gentity_t *ent, usercmd_t *cmd)
{
	const team_t team   = ent->client->sess.sessionTeam;
	gentity_t    *stick = Act_Dynamite(bot->task.mins, bot->task.maxs, team, qfalse);

	if (stick)
	{
		vec3_t at;

		VectorCopy(stick->r.currentOrigin, at);
		at[2] += 3;
		if (Distance(at, ent->client->ps.origin) > 200)
		{
			return qfalse;
		}
		closeIn(bot, ent, at, 26, cmd);
		cmd->upmove = -127;
		workOn(bot, ent, WP_PLIERS, at, 9, cmd);
		return qtrue;
	}
	if (!Act_Within(ent, bot->task.mins, bot->task.maxs) || !Act_Charged(ent, WP_DYNAMITE))
	{
		return qfalse;
	}
	else
	{
		gentity_t *wall = &g_entities[bot->task.target];
		vec3_t    at, eyes;

		// Down at the foot of what is to fall.
		See_Eyes(ent, eyes);
		VectorAdd(wall->r.absmin, wall->r.absmax, at);
		VectorScale(at, 0.5f, at);
		VectorSubtract(at, eyes, at);
		at[2] = 0;
		VectorNormalize(at);
		VectorMA(eyes, 20, at, at);
		at[2] -= 45;
		workOn(bot, ent, WP_DYNAMITE, at, 12, cmd);
		if (ent->client->buttons & BUTTON_ATTACK)
		{
			cmd->buttons &= ~BUTTON_ATTACK; // one press for one stick
		}
		return qtrue;
	}
}

static qboolean mine(bot_t *bot, gentity_t *ent, usercmd_t *cmd)
{
	const gentity_t *laid = Mine_ToArm(bot, ent);
	vec3_t          at, eyes;

	cmd->upmove = -127;
	if (laid)
	{
		VectorCopy(laid->r.currentOrigin, at);
		at[2] += 3;
		closeIn(bot, ent, at, 26, cmd);
		workOn(bot, ent, WP_PLIERS, at, 9, cmd);
		return qtrue;
	}
	See_Eyes(ent, eyes);
	VectorSet(at, eyes[0] + 14 * cos(DEG2RAD(bot->look.yaw)), eyes[1] + 14 * sin(DEG2RAD(bot->look.yaw)), eyes[2] - 45);
	workOn(bot, ent, WP_LANDMINE, at, 12, cmd);
	if (ent->client->buttons & BUTTON_ATTACK)
	{
		cmd->buttons &= ~BUTTON_ATTACK;
	}
	return qtrue;
}

/// Puts the satchel down at the foot of it; satchel.c sets it off once this one is away.
static qboolean plantSatchel(bot_t *bot, const gentity_t *ent, usercmd_t *cmd)
{
	const gentity_t *thing = &g_entities[bot->task.target];
	vec3_t          at, eyes;

	if (!Act_Within(ent, bot->task.mins, bot->task.maxs) || Satchel_Of(ent) || !Act_Charged(ent, WP_SATCHEL))
	{
		return qfalse;
	}
	See_Eyes(ent, eyes);
	VectorAdd(thing->r.absmin, thing->r.absmax, at);
	VectorScale(at, 0.5f, at);
	VectorSubtract(at, eyes, at);
	at[2] = 0;
	VectorNormalize(at);
	VectorMA(eyes, 20, at, at);
	at[2] -= 45;
	workOn(bot, ent, WP_SATCHEL, at, 12, cmd);
	if (ent->client->buttons & BUTTON_ATTACK)
	{
		cmd->buttons &= ~BUTTON_ATTACK;
	}
	return qtrue;
}

/// Uses a switch, as a person would: looks at it and presses the key.
static qboolean press(bot_t *bot, const gentity_t *ent, usercmd_t *cmd, int now)
{
	const gentity_t *thing = &g_entities[bot->task.ent];
	vec3_t          at, eyes;

	See_Eyes(ent, eyes);
	VectorAdd(thing->r.absmin, thing->r.absmax, at);
	VectorScale(at, 0.5f, at);
	if (Distance(at, eyes) > 150)
	{
		return qfalse;
	}
	closeIn(bot, ent, at, 40, cmd);
	Look_At(&bot->look, eyes, at, 1);
	if (Look_Off(&bot->look, eyes, at) < 6 && !(ent->client->buttons & BUTTON_ACTIVATE))
	{
		cmd->buttons   |= BUTTON_ACTIVATE;
		bot->task.stage++;
		if (bot->task.stage > 2)
		{
			Aims_Pressed(bot->task.ent, now);
			bot->task.kind = DO_NOTHING;
			bot->thinkTime = 0;
		}
	}
	return qtrue;
}

static qboolean defuse(bot_t *bot, gentity_t *ent, usercmd_t *cmd)
{
	gentity_t *stick = &g_entities[bot->task.ent];
	vec3_t    at;

	if (!stick->inuse || stick->methodOfDeath != MOD_DYNAMITE || Distance(stick->r.currentOrigin, ent->client->ps.origin) > 160)
	{
		return qfalse;
	}
	VectorCopy(stick->r.currentOrigin, at);
	at[2] += 3;
	closeIn(bot, ent, at, 26, cmd);
	cmd->upmove = -127;
	workOn(bot, ent, WP_PLIERS, at, 9, cmd);
	return qtrue;
}

static qboolean revive(bot_t *bot, gentity_t *ent, usercmd_t *cmd)
{
	const gentity_t *mate = &g_entities[bot->task.ent];
	vec3_t          at;

	VectorAdd(mate->r.absmin, mate->r.absmax, at);
	VectorScale(at, 0.5f, at);
	if (Distance(at, ent->client->ps.origin) > 130)
	{
		return qfalse;
	}
	if (closeIn(bot, ent, at, REACH - 12, cmd))
	{
		cmd->upmove = -127;
	}
	workOn(bot, ent, WP_MEDIC_SYRINGE, at, 12, cmd);
	return qtrue;
}

/// Throws a pack to a comrade.
static qboolean give(bot_t *bot, gentity_t *ent, weapon_t pack, usercmd_t *cmd)
{
	const gentity_t *mate = &g_entities[bot->task.ent];
	const float     distance = Distance(mate->client->ps.origin, ent->client->ps.origin);
	vec3_t          at, eyes;
	trace_t         tr;

	VectorCopy(mate->client->ps.origin, at);
	See_Eyes(ent, eyes);
	trap_Trace(&tr, eyes, NULL, NULL, at, ent->s.number, CONTENTS_SOLID);
	if (distance > 190 || tr.fraction < 1)
	{
		return qfalse;
	}
	closeIn(bot, ent, at, 90, cmd);
	workOn(bot, ent, pack, at, 14, cmd);
	return qtrue;
}

/// Stands watch: mostly at what matters, now and then to the sides.
static qboolean watch(bot_t *bot, gentity_t *ent, usercmd_t *cmd, int now)
{
	const skill_t *skill = Skill_Get(bot->level);
	vec3_t        eyes;

	See_Eyes(ent, eyes);
	if (now >= bot->task.stage)
	{
		bot->task.stage = now + 900 + rand() % 2200;
		Look_At(&bot->look, eyes, bot->task.watch, 0.5f);
		if (random() < 0.3f + 0.4f * skill->care)
		{
			bot->look.wantYaw = AngleNormalize180(bot->look.wantYaw + crandom() * 130);
		}
		bot->look.wantPitch = Com_Clamp(-20, 20, bot->look.wantPitch);
	}
	if (skill->care > 0.5f && (bot->task.since / 1000) % 2)
	{
		cmd->upmove = -127; // a smaller mark
	}
	return qtrue;
}

qboolean Act_Presses(const bot_t *bot, const gentity_t *ent)
{
	const task_t *task = &bot->task;
	int          i;

	if (task->kind == DO_REVIVE)
	{
		const gentity_t *mate = &g_entities[task->ent];

		// A comrade on his feet again is worth more than the shots fired meanwhile, unless the enemy stands right there.
		return mate->client && mate->client->ps.pm_type == PM_DEAD && Distance(mate->r.currentOrigin, ent->client->ps.origin) < 90
		       && (bot->enemy < 0 || !bot->sight[bot->enemy].sees || Distance(bot->sight[bot->enemy].at, ent->client->ps.origin) > PRESSED) ? qtrue : qfalse;
	}
	if (task->kind == DO_MAN)
	{
		return !bot->walk.going && !Mount_Mans(ent) && (bot->enemy < 0 || !bot->sight[bot->enemy].sees || Distance(bot->sight[bot->enemy].at, ent->client->ps.origin) > PRESSED) ? qtrue : qfalse;
	}
	if (bot->walk.going || (task->kind != DO_BLOW && task->kind != DO_DEFUSE && task->kind != DO_BUILD && task->kind != DO_PRESS))
	{
		return qfalse;
	}
	if (task->kind != DO_DEFUSE && !Act_Within(ent, task->mins, task->maxs))
	{
		return qfalse;
	}
	if ((task->kind == DO_BUILD && task->stage == 1) || (task->kind == DO_BLOW && !Act_Charged(ent, WP_DYNAMITE) && !Act_Dynamite(task->mins, task->maxs, ent->client->sess.sessionTeam, qfalse)))
	{
		return qfalse; // nothing to do but wait
	}
	if (bot->enemy < 0 || !bot->sight[bot->enemy].sees || Distance(bot->sight[bot->enemy].at, ent->client->ps.origin) > PRESSED)
	{
		return qtrue;
	}
	// Face to face it is only for who has somebody beside it to do the shooting.
	for (i = 0; i < level.numConnectedClients; i++)
	{
		const gentity_t *mate = &g_entities[level.sortedClients[i]];

		if (mate != ent && mate->health > 0 && mate->client->sess.sessionTeam == ent->client->sess.sessionTeam && Distance(mate->client->ps.origin, ent->client->ps.origin) < BESIDE)
		{
			return qtrue;
		}
	}
	return qfalse;
}

qboolean Act_Early(const bot_t *bot, const gentity_t *ent)
{
	const task_t *task = &bot->task;
	trace_t      tr;
	vec3_t       eyes;
	float        near = 0;

	if (bot->walk.leap.going)
	{
		return qfalse;
	}
	switch (task->kind)
	{
	case DO_DEFUSE:
	case DO_REVIVE:
		near = 75;
		break;
	case DO_HEAL:
	case DO_SUPPLY:
		near = 160;
		break;
	default:
		return qfalse;
	}
	if (Distance(g_entities[task->ent].r.currentOrigin, ent->client->ps.origin) > near)
	{
		return qfalse;
	}
	See_Eyes(ent, eyes);
	trap_Trace(&tr, eyes, NULL, NULL, g_entities[task->ent].r.currentOrigin, ent->s.number, CONTENTS_SOLID);
	return tr.fraction == 1.f || tr.entityNum == task->ent ? qtrue : qfalse;
}

qboolean Act_Think(bot_t *bot, gentity_t *ent, usercmd_t *cmd, int now)
{
	if (!bot->walk.going && bot->task.kind < DO_RIDE)
	{
		vec3_t at;

		// The last step, right onto it.
		VectorCopy(bot->task.at, at);
		if (bot->task.kind != DO_DEFUSE && !(bot->task.kind == DO_BLOW && Act_Dynamite(bot->task.mins, bot->task.maxs, ent->client->sess.sessionTeam, qfalse)))
		{
			closeIn(bot, ent, at, 8, cmd);
		}
	}
	switch (bot->task.kind)
	{
	case DO_BUILD:
		return build(bot, ent, cmd);
	case DO_BLOW:
		return ent->client->sess.playerType == PC_COVERTOPS ? plantSatchel(bot, ent, cmd) : blow(bot, ent, cmd);
	case DO_DEFUSE:
		return defuse(bot, ent, cmd);
	case DO_MINE:
		return mine(bot, ent, cmd);
	case DO_PRESS:
		return press(bot, ent, cmd, now);
	case DO_REVIVE:
		return revive(bot, ent, cmd);
	case DO_MAN:
		closeIn(bot, ent, bot->task.at, 14, cmd);
		Mount_Take(bot, ent, cmd, now);
		return qtrue;
	case DO_HEAL:
		return give(bot, ent, WP_MEDKIT, cmd);
	case DO_SUPPLY:
		return give(bot, ent, WP_AMMO, cmd);
	case DO_MEND:
		mend(bot, ent, cmd, now);
		return qtrue;
	case DO_COVER:
	case DO_GUARD:
	case DO_RIDE:
	case DO_ESCORT:
		return bot->walk.going ? qfalse : watch(bot, ent, cmd, now);
	default:
		return qfalse;
	}
}
