/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file task.c
 * @brief Each bot weighs everything that could be done: how much it matters, whether it can do it, how far it is and how
 * many others are at it already. The best wins. So a team spreads out by itself, and fills in where someone falls.
 */
#include "bots.h"

#define RIDERS 3      // as many right at a vehicle, the others round it
#define LEFT   900.f  // a vehicle this far from who covers it has driven on
#define APART  230.f  // between two who stand and watch
#define FAR       2600.f // this far away something is worth half as much
#define KEEP      1.3f   // what it does already counts this much more
#define TRIED     5      // looks for a way to this many of the best things
#define LOW_AMMO  0.35f  // of what a player carries at most
#define LEAVES    7000   // ms before its own charge goes off
#define LIES      40000  // ms a machine gunner keeps the place where it lies
#define STAY      9000   // stands guard for about this long (ms), then thinks again

typedef struct
{
	doing_t kind;
	int ent, target;
	float value;
	float far;               // this far away it is worth half as much
	const objective_t *aim;
	vec3_t at;
	vec3_t watch;            // where to look from there, for a machine gun
	qboolean exact;          // at is the place itself; else look for one near the aim
} choice_t;

const char *Task_Name(doing_t kind)
{
	static const char *const names[DO_KINDS] = { "nothing", "build", "blow up", "defuse", "flag", "take", "bring", "return", "press", "ride", "cover", "guard", "revive", "heal", "supply", "mend", "hunt", "mine", "escort", "man", "hold a post" };

	return names[kind];
}

// In the game's g_fireteams.c, without a header.
qboolean G_IsOnFireteam(int entityNum, fireteamData_t **teamNum);

static team_t teamOf(const gentity_t *ent)
{
	return ent->client->sess.sessionTeam;
}

static int classOf(const gentity_t *ent)
{
	return ent->client->sess.playerType;
}

static qboolean carries(const gentity_t *ent)
{
	return ent->client->ps.powerups[PW_REDFLAG] || ent->client->ps.powerups[PW_BLUEFLAG] ? qtrue : qfalse;
}

/// A person this bot is in a fireteam with: whoever invites a bot wants it along.
static qboolean leads(const gentity_t *mate, const gentity_t *ent)
{
	fireteamData_t *one, *two;

	return !(mate->r.svFlags & SVF_BOT) && G_IsOnFireteam(mate - g_entities, &one) && G_IsOnFireteam(ent - g_entities, &two) && one == two ? qtrue : qfalse;
}

/// How many others of its side are at it.
static int others(const gentity_t *ent, doing_t kind, int target)
{
	int i, count = 0;

	for (i = 0; i < level.maxclients; i++)
	{
		if (bots[i].ours && &g_entities[i] != ent && bots[i].alive && bots[i].task.kind == kind && bots[i].task.ent == target && teamOf(&g_entities[i]) == teamOf(ent))
		{
			count++;
		}
	}
	return count;
}

/// People of its side who can do it and are there already: they get to do it, and the bots stand by.
static int peopleAt(const gentity_t *ent, doing_t kind, const objective_t *aim)
{
	int i, count = 0;

	if (kind != DO_BUILD && kind != DO_BLOW && kind != DO_DEFUSE)
	{
		return 0;
	}
	for (i = 0; i < level.numConnectedClients; i++)
	{
		const int       num    = level.sortedClients[i];
		const gentity_t *other = &g_entities[num];

		if (!(other->r.svFlags & SVF_BOT) && other->health > 0 && teamOf(other) == teamOf(ent) && classOf(other) == PC_ENGINEER && Distance(other->client->ps.origin, aim->mins) < 350)
		{
			count++;
		}
	}
	return count;
}

static float ammoShare(const gentity_t *ent)
{
	const weapon_t weapon = Fight_Weapon(ent, 800);

	if (weapon == WP_NONE || !GetWeaponTableData(weapon)->useClip)
	{
		return 0;
	}
	return (Fight_Clip(ent, weapon) + Fight_Ammo(ent, weapon)) / (float)(GetWeaponTableData(weapon)->maxClip + GetWeaponTableData(weapon)->maxAmmo);
}

static float healthShare(const gentity_t *ent)
{
	return ent->health / (float)MAX(1, ent->client->ps.stats[STAT_MAX_HEALTH]);
}

static void put(choice_t *choices, int *count, int most, const choice_t *choice)
{
	int i;

	// With a full list, only a better one than its last gets in.
	if (choice->value <= 0 || (*count == most && choice->value <= choices[most - 1].value))
	{
		return;
	}
	for (i = MIN(*count, most - 1); i > 0 && choices[i - 1].value < choice->value; i--)
	{
		choices[i] = choices[i - 1];
	}
	if (i < most && (i < *count || *count < most))
	{
		choices[i] = *choice;
		*count     = MIN(*count + 1, most);
	}
}

/// The value of an aim to this bot, before the way there is known; 0 when it is not for it.
static float worth(const bot_t *bot, const gentity_t *ent, const objective_t *aim, doing_t *kind)
{
	static const int wanted[DO_KINDS] = { [DO_BUILD] = 1, [DO_BLOW] = 2, [DO_DEFUSE] = 2, [DO_FLAG] = 3, [DO_TAKE] = 3, [DO_BRING] = 1, [DO_RETURN] = 3, [DO_PRESS] = 2, [DO_RIDE] = 3, [DO_COVER] = 2, [DO_GUARD] = 2 };
	const int        class   = classOf(ent);
	const qboolean   mine    = aim->team == teamOf(ent) ? qtrue : qfalse;
	float            value   = aim->value;
	int              crowd, most;

	*kind = aim->kind;
	if (carries(ent))
	{
		return mine && aim->kind == DO_BRING ? value : 0;
	}
	if (aim->kind == DO_BRING)
	{
		return 0;
	}
	if (!mine)
	{
		// What the others want is ours to hold. A mine that ticks is no place to stand.
		if (aim->kind == DO_DEFUSE || aim->kind == DO_PRESS || aim->kind == DO_RETURN || (aim->kind == DO_RIDE && !Team_MustAttack(aim->team)))
		{
			return 0;
		}
		*kind  = DO_GUARD;
		value *= aim->kind == DO_BUILD ? 0.45f : 0.6f;
		value *= class == PC_SOLDIER ? 1.15f : 1;
		if (Team_MustAttack(teamOf(ent)))
		{
			value *= aim->kind == DO_BUILD ? 0.2f : 0.5f; // standing about does not win it
		}
	}
	else if (aim->kind == DO_BUILD || aim->kind == DO_BLOW || aim->kind == DO_DEFUSE)
	{
		if (Satchel_Fits(ent, aim))
		{
			value *= 0.9f;
		}
		else if (class != PC_ENGINEER)
		{
			*kind  = DO_COVER;
			value *= class == PC_MEDIC ? 0.75f : 0.65f;
			if (aim->value < 50)
			{
				return 0;
			}
		}
		else if (aim->kind == DO_BLOW && Act_Dynamite(aim->mins, aim->maxs, aim->team, qtrue))
		{
			*kind  = DO_COVER; // it ticks: keep their engineers away
			value *= 1.1f;
		}
	}
	else if (aim->kind == DO_RIDE)
	{
		value *= class == PC_ENGINEER ? 0.7f : 1; // it repairs instead
		if (others(ent, DO_RIDE, aim->ent) >= RIDERS)
		{
			*kind = DO_COVER; // one makes it go: all of them beside it would fall to one shell
		}
	}
	crowd  = others(ent, *kind, aim->ent) + peopleAt(ent, *kind, aim);
	if (*kind == DO_PRESS && crowd >= wanted[DO_PRESS])
	{
		return 0; // one hand is enough, and one more in case that one falls
	}
	if (*kind == DO_COVER && aim->kind == DO_BLOW)
	{
		const gentity_t *stick = Act_Dynamite(aim->mins, aim->maxs, teamOf(ent), qtrue);

		if (stick && stick->nextthink - level.time < LEAVES)
		{
			return 0; // nobody can stop it any more: away from there
		}
		crowd = stick && Team_IsMain(teamOf(ent), aim) ? 0 : crowd; // the more the better
	}
	if (*kind == DO_COVER && Team_IsLastCharge(ent, aim))
	{
		crowd = 0; // whoever kneels there alone is shot: everybody comes
	}
	most   = wanted[*kind] + (Team_IsMain(teamOf(ent), aim) && *kind == DO_BUILD ? 1 : 0) + (Team_IsMain(teamOf(ent), aim) && (*kind == DO_COVER || *kind == DO_GUARD || *kind == DO_RIDE || *kind == DO_FLAG) ? 3 : 0);
	if (*kind == DO_GUARD && !Team_MustAttack(teamOf(ent)) && !Team_IsMain(teamOf(ent), aim))
	{
		most += MIN(3, Team_Invaders(teamOf(ent), aim)); // as many as come for it
	}
	value *= Team_Weight(bot, ent, aim, *kind) * (aim->kind == DO_DEFUSE ? 1 : Plan_Value(teamOf(ent), aim));
	return value / (1 + 1.4f * MAX(0, crowd + 1 - most) / most + (Team_IsMain(teamOf(ent), aim) ? 0.05f : 0.15f) * crowd);
}

/// What a comrade or it needs.
static void addNeeds(const bot_t *bot, const gentity_t *ent, choice_t *choices, int *count, int most)
{
	const skill_t *skill = Skill_Get(bot->level);
	const int     class  = classOf(ent);
	const float   health = healthShare(ent), ammo = ammoShare(ent);
	int           i;

	for (i = 0; i < level.numConnectedClients; i++)
	{
		const int       num    = level.sortedClients[i];
		const gentity_t *mate  = &g_entities[num];
		choice_t        choice;
		float           distance;
		const call_t    asks   = Call_Of(num, level.time);
		const qboolean  helps  = Call_IsHelper(num, ent - g_entities, level.time);

		if (mate == ent || teamOf(mate) != teamOf(ent) || (mate->client->ps.pm_flags & PMF_LIMBO))
		{
			continue;
		}
		distance = Distance(mate->client->ps.origin, ent->client->ps.origin);
		if (distance > (helps ? 3000 : 2000))
		{
			continue;
		}
		Com_Memset(&choice, 0, sizeof(choice));
		choice.exact = qtrue;
		choice.ent   = choice.target = num;
		VectorCopy(mate->client->ps.origin, choice.at);
		choice.at[2] -= FEET;
		if (class == PC_MEDIC && mate->client->ps.pm_type == PM_DEAD && mate->client->ps.groundEntityNum != ENTITYNUM_NONE)
		{
			choice.kind  = DO_REVIVE;
			choice.value = (90 + 130 * skill->team) * (distance < 600 ? 1.3f : distance < 1200 ? 1 : 0.6f) * (mate->r.svFlags & SVF_BOT ? 1 : 1.3f);
			if (Mount_Commands(teamOf(ent), choice.at, NULL) || Shun_Shelled(choice.at, NULL))
			{
				choice.value *= 0.25f; // both would only fall again
			}
			if (bot->task.kind == DO_REVIVE && bot->task.ent == num)
			{
				choice.value *= distance < 400 ? 2.5f : 1.5f; // half way there is no time for anybody's scratches
			}
		}
		else if (class == PC_MEDIC && mate->health > 0 && healthShare(mate) < (asks == CALL_MEDIC ? 0.95f : 0.7f) && Act_Charged(ent, WP_MEDKIT) && (distance < 1100 || helps))
		{
			choice.kind  = DO_HEAL;
			choice.value = (20 + 110 * skill->team) * (1 - healthShare(mate));
		}
		else if (class == PC_FIELDOPS && mate->health > 0 && ammoShare(mate) < (asks == CALL_AMMO ? 0.95f : 0.5f) && Act_Charged(ent, WP_AMMO) && (distance < 1100 || helps))
		{
			choice.kind  = DO_SUPPLY;
			choice.value = (20 + 110 * skill->team) * (0.8f - ammoShare(mate));
		}
		if (choice.kind)
		{
			if (asks)
			{
				choice.value += helps ? 110 : 30;
			}
			choice.value /= 1 + 2 * others(ent, choice.kind, num);
			put(choices, count, most, &choice);
		}
		if (mate->health > 0 && (asks == CALL_FOLLOW || (asks == CALL_ENGINEER && helps) || leads(mate, ent)))
		{
			choice.kind  = DO_ESCORT;
			choice.value = (asks ? 130 : 70) / (1 + 1.5f * MAX(0, others(ent, DO_ESCORT, num) - 1)) * (helps || leads(mate, ent) ? 1 : distance < 1000 ? 0.7f : 0);
			put(choices, count, most, &choice);
		}
		if (carries(mate) && !carries(ent) && mate->health > 0)
		{
			choice.kind  = DO_ESCORT;
			choice.value = 150 * (0.4f + 0.6f * skill->team) / (1 + MAX(0, others(ent, DO_ESCORT, num) - 1));
			put(choices, count, most, &choice);
		}
	}
	// Cabinets on the wall, packs on the floor.
	for (i = MAX_CLIENTS; i < level.num_entities && level.time >= bot->mendTime && (health < 0.6f || ammo < LOW_AMMO); i++)
	{
		const gentity_t *thing = &g_entities[i];
		choice_t        choice;
		qboolean        heals, loads;

		if (!thing->inuse || !thing->r.linked || !thing->classname)
		{
			continue;
		}
		heals = !Q_stricmp(thing->classname, "trigger_heal") || (thing->s.eType == ET_ITEM && thing->item && thing->item->giType == IT_HEALTH) ? qtrue : qfalse;
		loads = !Q_stricmp(thing->classname, "trigger_ammo") || (thing->s.eType == ET_ITEM && thing->item && thing->item->giType == IT_AMMO) ? qtrue : qfalse;
		if (!heals && !loads)
		{
			continue;
		}
		Com_Memset(&choice, 0, sizeof(choice));
		choice.kind  = DO_MEND;
		choice.exact = qtrue;
		choice.ent   = choice.target = i;
		choice.value = MAX(heals ? (0.75f - health) * 170 : 0, loads ? (0.6f - ammo) * 190 : 0) * (0.3f + 0.7f * skill->care);
		choice.at[0] = (thing->r.absmin[0] + thing->r.absmax[0]) / 2;
		choice.at[1] = (thing->r.absmin[1] + thing->r.absmax[1]) / 2;
		choice.at[2] = thing->r.absmin[2] + 2;
		if (thing->s.eType == ET_ITEM && Distance(choice.at, ent->client->ps.origin) > 1200)
		{
			continue;
		}
		choice.value /= 1 + 0.8f * others(ent, DO_MEND, i);
		put(choices, count, most, &choice);
	}
	// A machine gun of the map that has something before it.
	for (i = MAX_CLIENTS; i < level.num_entities; i++)
	{
		choice_t choice;

		if (!g_entities[i].inuse || g_entities[i].s.eType != ET_MG42_BARREL || carries(ent))
		{
			continue;
		}
		Com_Memset(&choice, 0, sizeof(choice));
		choice.kind  = DO_MAN;
		choice.exact = qtrue;
		choice.ent   = choice.target = i;
		choice.value = Mount_Value(bot, ent, i, choice.at, choice.watch, level.time);
		if (bot->task.kind == DO_MAN && bot->task.ent == i)
		{
			choice.value *= KEEP;
		}
		if (choice.value > 0 && !others(ent, DO_MAN, i))
		{
			put(choices, count, most, &choice);
		}
	}
	// A mine, when the charge for it is there. The one it has in mind stays the same.
	if (Mine_Wanted(bot, ent) || (bot->task.kind == DO_MINE && Mine_Holds(bot, ent)))
	{
		choice_t choice;

		Com_Memset(&choice, 0, sizeof(choice));
		choice.kind  = DO_MINE;
		choice.exact = qtrue;
		choice.value = (bot->enemy < 0 ? 150 : 60) * skill->care;
		VectorCopy(bot->task.at, choice.at);
		if (bot->task.kind == DO_MINE || (random() < 0.8f && Mine_Choose(ent, choice.at)))
		{
			put(choices, count, most, &choice);
		}
	}
	// Someone it lost sight of.
	if (bot->enemy >= 0 && health > 0.45f && ammo > 0.2f && level.time - bot->sight[bot->enemy].seenTime < skill->memory)
	{
		choice_t choice;

		Com_Memset(&choice, 0, sizeof(choice));
		choice.kind  = DO_HUNT;
		choice.exact = qtrue;
		choice.ent   = choice.target = bot->enemy;
		choice.value = (class == PC_ENGINEER ? 40 : 65) * (0.5f + 0.5f * skill->care);
		VectorCopy(bot->sight[bot->enemy].at, choice.at);
		choice.at[2] -= FEET;
		put(choices, count, most, &choice);
	}
}

/// Its own side's charge that ticks there. NULL for none.
static const gentity_t *ticking(const gentity_t *ent, const objective_t *aim)
{
	return aim->kind == DO_BLOW && aim->team == teamOf(ent) ? Act_Dynamite(aim->mins, aim->maxs, aim->team, qtrue) : NULL;
}

static float farFrom(const objective_t *aim, const vec3_t at)
{
	vec3_t middle;

	VectorAdd(aim->mins, aim->maxs, middle);
	VectorScale(middle, 0.5f, middle);
	return Distance(middle, at);
}

/// A place from which one sees the aim without standing on it, and that nobody has taken.
static qboolean lookout(const gentity_t *ent, const objective_t *aim, float nearest, float furthest, vec3_t out)
{
	vec3_t middle, eyes;
	int    i, k, tries;

	// A box may reach far below the street: where one can stand in it tells how high the floor is.
	const float ground = aim->spotCount ? aim->spots[0][2] : aim->mins[2];

	const gentity_t *stick = ticking(ent, aim);
	const float     wide   = aim->spotCount && Mount_Commands(teamOf(ent), aim->spots[0], NULL) ? furthest * 2 : furthest; // further back when a machine gun holds it

	VectorAdd(aim->mins, aim->maxs, middle);
	VectorScale(middle, 0.5f, middle);
	middle[2] = MAX(middle[2], ground + 40);
	if (stick)
	{
		VectorCopy(stick->r.currentOrigin, middle); // whoever kneels there has to be in plain sight
		middle[2] += 24;
	}
	for (tries = 0; tries < 24; tries++)
	{
		const float turn = random() * 2 * M_PI, away = nearest + (wide - nearest) * random();
		vec3_t      at, place;
		trace_t     tr;

		VectorSet(at, middle[0] + cos(turn) * away, middle[1] + sin(turn) * away, ground + (tries % 3 - (aim->spotCount ? 1 : 0)) * 60);
		if (!Nav_Place(botNav, at, 60, place))
		{
			continue;
		}
		if (tries < 16 && (Mount_Commands(teamOf(ent), place, NULL) || Shun_Shelled(place, NULL) || See_Exposed(&bots[ent - g_entities], ent, place, level.time)))
		{
			continue;
		}
		VectorCopy(place, eyes);
		eyes[2] += 60;
		trap_Trace(&tr, eyes, NULL, NULL, middle, ent->s.number, CONTENTS_SOLID);
		if (tr.fraction < 0.8f && Distance(tr.endpos, middle) > Distance(aim->mins, aim->maxs) * 0.5f + 40)
		{
			continue; // a tank that fills the place hides its middle, and still is in plain sight
		}
		for (i = 0, k = 0; i < level.maxclients; i++)
		{
			// One shell should not hurt two of them. Where there is no room for that, next to each other.
			if (bots[i].ours && bots[i].alive && &g_entities[i] != ent && teamOf(&g_entities[i]) == teamOf(ent) && Distance(bots[i].task.at, place) < (tries < 16 ? APART : 90))
			{
				k++;
			}
		}
		if (!k)
		{
			VectorCopy(place, out);
			return qtrue;
		}
	}
	return qfalse;
}

qboolean Task_Awaited(int num)
{
	return others(&g_entities[num], DO_REVIVE, num) > 0 ? qtrue : qfalse;
}

qboolean Task_Holds(const bot_t *bot, const gentity_t *ent)
{
	const task_t *task = &bot->task;
	int          i;

	switch (task->kind)
	{
	case DO_NOTHING:
		return qfalse;
	case DO_REVIVE:
		return g_entities[task->ent].client->ps.pm_type == PM_DEAD && !(g_entities[task->ent].client->ps.pm_flags & PMF_LIMBO) ? qtrue : qfalse;
	case DO_HEAL:
		return g_entities[task->ent].health > 0 && healthShare(&g_entities[task->ent]) < 0.95f && Act_Charged(ent, WP_MEDKIT) ? qtrue : qfalse;
	case DO_SUPPLY:
		return g_entities[task->ent].health > 0 && ammoShare(&g_entities[task->ent]) < 0.7f && Act_Charged(ent, WP_AMMO) ? qtrue : qfalse;
	case DO_MEND:
		return level.time >= bot->mendTime && g_entities[task->ent].inuse && g_entities[task->ent].r.linked && (healthShare(ent) < 0.95f || ammoShare(ent) < 0.8f) ? qtrue : qfalse;
	case DO_HUNT:
		return bot->enemy == task->ent ? qtrue : qfalse;
	case DO_MINE:
		return Mine_Holds(bot, ent);
	case DO_MAN:
		return Mount_Holds(bot, ent);
	case DO_POST:
	{
		vec3_t at, watch;

		return Plan_Post(teamOf(ent), task->ent, classOf(ent), at, watch) > 0 && Distance(at, task->watchFrom) < 1 ? qtrue : qfalse; // the strategy may have changed
	}
	case DO_ESCORT:
		return g_entities[task->ent].inuse && g_entities[task->ent].health > 0
		       && (carries(&g_entities[task->ent]) || Call_Of(task->ent, level.time) == CALL_FOLLOW || Call_Of(task->ent, level.time) == CALL_ENGINEER || leads(&g_entities[task->ent], ent)) ? qtrue : qfalse;
	case DO_COVER:
	case DO_GUARD:
		for (i = 0; i < aimCount && aims[i].ent != task->ent; i++)
		{
		}
		return i < aimCount ? qtrue : qfalse;
	default:
		for (i = 0; i < aimCount; i++)
		{
			if (aims[i].ent == task->ent && aims[i].kind == task->kind && aims[i].team == teamOf(ent))
			{
				return qtrue;
			}
		}
		return qfalse;
	}
}

/// The places the plan of this map wants held, one of them by each.
static void addPosts(const bot_t *bot, const gentity_t *ent, choice_t *choices, int *count, int most)
{
	int i;

	for (i = 0; i < Plan_Posts(teamOf(ent)); i++)
	{
		choice_t choice;

		Com_Memset(&choice, 0, sizeof(choice));
		choice.kind  = DO_POST;
		choice.exact = qtrue;
		choice.ent   = choice.target = i;
		choice.value = carries(ent) ? 0 : Plan_Post(teamOf(ent), i, classOf(ent), choice.at, choice.watch);
		if (bot->task.kind == DO_POST && bot->task.ent == i)
		{
			choice.value *= KEEP;
		}
		if (choice.value > 0 && !others(ent, DO_POST, i))
		{
			put(choices, count, most, &choice);
		}
	}
}

qboolean Task_Choose(bot_t *bot, gentity_t *ent, int now)
{
	static navCorner_t way[256];
	const navWalker_t  who = { Walk_Allowed(ent), 0, 0 };
	choice_t           choices[TRIED];
	vec3_t             feet, at = { 0, 0, 0 }, bestAt = { 0, 0, 0 };
	float              best = 0;
	int                i, k, whole, count = 0, chosen = -1;

	VectorCopy(ent->client->ps.origin, feet);
	feet[2] -= FEET;
	for (i = 0; i < aimCount; i++)
	{
		choice_t choice;
		vec3_t   middle;

		if (!aims[i].spotCount && aims[i].team == teamOf(ent))
		{
			continue;
		}
		Com_Memset(&choice, 0, sizeof(choice));
		choice.aim    = &aims[i];
		choice.ent    = aims[i].ent;
		choice.target = aims[i].target;
		choice.value  = worth(bot, ent, &aims[i], &choice.kind);
		VectorAdd(aims[i].mins, aims[i].maxs, middle);
		VectorScale(middle, 0.5f, middle);
		choice.far    = bot->attacks && &aims[i] == Team_Main(teamOf(ent)) ? FAR * 4 : FAR;
		choice.value /= 1 + Distance(middle, feet) / choice.far;
		choice.value *= 0.85f + 0.3f * random(); // no two weigh things quite alike
		if (bot->task.kind == choice.kind && bot->task.ent == choice.ent)
		{
			choice.value *= KEEP;
		}
		put(choices, &count, TRIED, &choice);
	}
	addNeeds(bot, ent, choices, &count, TRIED);
	addPosts(bot, ent, choices, &count, TRIED);

	for (i = 0; i < count && choices[i].value > best; i++)
	{
		const choice_t *choice = &choices[i];
		float          length  = 0, value;
		int            tries   = choice->exact || choice->kind == DO_COVER || choice->kind == DO_GUARD ? 1 : choice->aim->spotCount;

		for (k = 0, value = 0; k < tries; k++)
		{
			float worthIt, safe = 1;

			if (choice->exact)
			{
				VectorCopy(choice->at, at);
			}
			else if (choice->kind == DO_COVER || choice->kind == DO_GUARD)
			{
				const gentity_t *stick = ticking(ent, choice->aim);

				if (bot->task.kind == choice->kind && bot->task.ent == choice->ent && now < bot->task.since + (GetWeaponTableData(ent->client->ps.weapon)->type & WEAPON_TYPE_SET ? LIES : STAY * 2) && !(stick && bot->task.since < stick->s.effect1Time)
				    && !(Aims_IsVehicle(choice->aim) && farFrom(choice->aim, bot->task.at) > LEFT)) // it has driven on
				{
					VectorCopy(bot->task.at, at);
				}
				else if (!(stick && (ent - g_entities) % 2 && lookout(ent, choice->aim, 50, 220, at)) // half of them right at the charge
				         && !(stick && lookout(ent, choice->aim, 280, 650, at)) && !lookout(ent, choice->aim, choice->kind == DO_COVER ? (Aims_IsVehicle(choice->aim) ? 200 : 90) : 140, choice->kind == DO_COVER ? (Aims_IsVehicle(choice->aim) ? 650 : 420) : 750, at))
				{
					continue;
				}
			}
			else
			{
				VectorCopy(choice->aim->spots[k], at);
				safe = See_Exposed(bot, ent, at, now) ? 0.6f : 1;
			}
			if (!Nav_Path(botNav, feet, at, &who, way, ARRAY_LEN(way), &whole, &length) || !whole)
			{
				continue;
			}
			worthIt = choice->exact ? 0 : choice->value * (1 + Distance(at, feet) / choice->far) / (1 + length / choice->far);
			if (choice->exact)
			{
				worthIt = choice->value / (1 + length / (choice->kind == DO_MAN || choice->kind == DO_POST ? FAR : FAR * 0.4f)); // a comrade far away is someone else's
			}
			worthIt *= safe;
			if (worthIt > value)
			{
				value = worthIt;
				if (value > best)
				{
					best   = value;
					chosen = i;
					VectorCopy(at, bestAt);
				}
			}
			if (tries > 1 && value > 0 && random() < 0.5f)
			{
				break; // not all to the same corner of it
			}
		}
	}
	if (chosen < 0)
	{
		bot->task.kind = DO_NOTHING;
		return qfalse;
	}
	else
	{
		const choice_t *choice = &choices[chosen];
		const qboolean same    = bot->task.kind == choice->kind && bot->task.ent == choice->ent ? qtrue : qfalse;
		task_t         *task   = &bot->task;

		if (!same)
		{
			Com_Memset(task, 0, sizeof(*task));
			task->since = now;
		}
		task->kind   = choice->kind;
		task->ent    = choice->ent;
		task->target = choice->target;
		task->value  = best;
		VectorCopy(bestAt, task->at);
		if (choice->aim)
		{
			VectorCopy(choice->aim->mins, task->mins);
			VectorCopy(choice->aim->maxs, task->maxs);
			VectorAdd(task->mins, task->maxs, task->watch);
			VectorScale(task->watch, 0.5f, task->watch);
			if ((task->kind == DO_COVER || task->kind == DO_GUARD) && choice->aim->away[teamOf(ent) == TEAM_AXIS ? 1 : 0] >= 0)
			{
				VectorCopy(choice->aim->from[teamOf(ent) == TEAM_AXIS ? 1 : 0], task->watch); // where they come from
				task->watch[2] += 50;
			}
			if (task->kind == DO_COVER)
			{
				const gentity_t *stick = ticking(ent, choice->aim);

				if (stick)
				{
					task->since = MAX(task->since, stick->s.effect1Time); // has a place for it now
					VectorCopy(stick->r.currentOrigin, task->watch); // that is where they have to go
					task->watch[2] += 24;
				}
			}
		}
		else
		{
			const qboolean knows = choice->kind == DO_MAN || choice->kind == DO_POST ? qtrue : qfalse;

			VectorCopy(knows ? choice->watch : bestAt, task->watch);
			task->watch[2] += knows ? 0 : 24;
			VectorCopy(bestAt, task->watchFrom);
		}
		task->until = now + ((task->kind == DO_GUARD || task->kind == DO_COVER) && !(choice->aim && choice->aim->kind == DO_RIDE) ? STAY : 4000) + rand() % 2000;
		return qtrue;
	}
}
