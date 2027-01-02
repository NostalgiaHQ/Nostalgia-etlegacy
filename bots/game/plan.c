/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file plan.c
 * @brief What is special about one map. A plan is a text of its own for each map (bots/plans, described in the README there),
 * with one or more strategies for each side. A side follows one at a time, and takes another when that one gets it nowhere.
 * What a plan does not mention, and every map without one, goes by what the bots work out themselves.
 */
#include "bots.h"

#define STRATEGIES 6  // of a side
#define NAMED      16 // targets with a value of their own
#define POSTS      8
#define WAYS       PLAN_WAYS
#define NAME       48
#define POST_VALUE 300.f
#define FIGHTER    -2
#define SPOTS      6
#define NEEDS      3
#define GUNS       3
#define PATIENCE   15000 // at a gathering place
#define ONWARD     30000 // and for so long it goes on past that place, also when it turns back a little

typedef struct
{
	char name[NAME];
	float factor;
} named_t;

typedef struct
{
	int class; // -1 for any, FIGHTER for all but engineers
	vec3_t at, watch;
	float value;
} post_t;

typedef struct
{
	char name[NAME];
	float chance;          // against the others', when one is picked
	int from, lasts, fails; // seconds into the match, seconds, failed assaults; 0 for no limit
	struct
	{
		char name[NAME];
		qboolean stands;
	} needs[NEEDS];        // only while all of these stand, or are gone
	int needCount;
	float share;           // of the side that goes for the main effort, below 0 for the usual
	named_t aims[NAMED];
	int aimCount;
	int classes[NUM_PLAYER_CLASSES]; // at least so many; -1 for no wish
	int weapons[NUM_PLAYER_CLASSES]; // a weapon type's bit, 0 for no wish
	post_t posts[POSTS];
	int postCount;
	vec3_t spots[SPOT_KINDS][SPOTS];
	int spotCount[SPOT_KINDS];
	vec3_t guns[GUNS];     // always somebody behind these
	int gunCount;
	vec3_t gather;         // where attackers wait for each other, if gatherWide is above 0
	float gatherWide;
	int gatherMost;
	navShun_t ways[WAYS];
	int groups[WAYS];      // which of the two groups finds it dear: 0, 1, or 2 for both
	int wayCount;
} strategy_t;

typedef struct
{
	strategy_t list[STRATEGIES];
	int count, current; // current is below 0 without one
	int since, failures;
	qboolean undone[UNDO_KINDS]; // what all maps have, but this side of this map does better without
} plan_t;

static plan_t    plans[2];
static navShun_t dear[WAYS];
static int       waitsSince[MAX_CLIENTS], goesUntil[MAX_CLIENTS];

// Written by bots.cmake from bots/plans: the plans that come with the game.
extern const char *const planNames[];
extern const char *const planTexts[];

static const struct
{
	const char *name;
	int type;
} arms[] =
{
	{ "smg", WEAPON_TYPE_SMG }, { "rifle", WEAPON_TYPE_RIFLE }, { "scope", WEAPON_TYPE_SCOPABLE }, { "panzer", WEAPON_TYPE_PANZER }, { "gun", WEAPON_TYPE_MG }, { "flame", WEAPON_TYPE_BEAM }, { "mortar", WEAPON_TYPE_MORTAR },
};

static const char *const undoNames[UNDO_KINDS] = { [UNDO_MORTAR] = "mortar", [UNDO_STEADY] = "one-target" };

static plan_t *planOf(team_t team)
{
	return &plans[team == TEAM_ALLIES ? 1 : 0];
}

static const strategy_t *strategyOf(team_t team)
{
	const plan_t *plan = planOf(team);

	return plan->current >= 0 && plan->current < plan->count ? &plan->list[plan->current] : NULL;
}

static int classNamed(const char *name)
{
	int i;

	for (i = 0; i < NUM_PLAYER_CLASSES; i++)
	{
		if (!Q_stricmp(name, BG_ClassnameForNumber(i)))
		{
			return i;
		}
	}
	return !Q_stricmp(name, "engineer") ? PC_ENGINEER : !Q_stricmp(name, "fieldops") ? PC_FIELDOPS : !Q_stricmp(name, "covert") ? PC_COVERTOPS : -1;
}

static float number(char **text)
{
	return Q_atof(COM_ParseExt(text, qfalse));
}

/// A function, as the game's own macros would read the number twice.
static float between(float least, float most, float value)
{
	return value < least ? least : value > most ? most : value;
}

static void place(char **text, vec3_t out)
{
	out[0] = number(text);
	out[1] = number(text);
	out[2] = number(text);
}

static strategy_t *begin(plan_t *plan, const char *name)
{
	strategy_t *s;
	int        i;

	if (plan->count == STRATEGIES)
	{
		return NULL;
	}
	s = &plan->list[plan->count++];
	Com_Memset(s, 0, sizeof(*s));
	Q_strncpyz(s->name, name, sizeof(s->name));
	s->chance = 1;
	s->share  = -1;
	for (i = 0; i < NUM_PLAYER_CLASSES; i++)
	{
		s->classes[i] = -1;
	}
	return s;
}

/// One line of a strategy. What it does not know it says, and goes on.
static void line(strategy_t *s, const char *word, char **text)
{
	char token[NAME];
	int  i, class;

	if (!Q_stricmp(word, "chance"))
	{
		s->chance = number(text);
	}
	else if (!Q_stricmp(word, "from"))
	{
		s->from = (int)number(text);
	}
	else if (!Q_stricmp(word, "lasts"))
	{
		s->lasts = (int)number(text);
	}
	else if (!Q_stricmp(word, "fails"))
	{
		s->fails = (int)number(text);
	}
	else if ((!Q_stricmp(word, "stands") || !Q_stricmp(word, "gone")) && s->needCount < NEEDS)
	{
		s->needs[s->needCount].stands = !Q_stricmp(word, "stands") ? qtrue : qfalse;
		Q_strncpyz(s->needs[s->needCount++].name, COM_ParseExt(text, qfalse), NAME);
	}
	else if (!Q_stricmp(word, "share"))
	{
		s->share = between(0, 1, number(text));
	}
	else if (!Q_stricmp(word, "aim") && s->aimCount < NAMED)
	{
		Q_strncpyz(s->aims[s->aimCount].name, COM_ParseExt(text, qfalse), NAME);
		s->aims[s->aimCount++].factor = between(0, 100, number(text));
	}
	else if (!Q_stricmp(word, "class"))
	{
		class = classNamed(COM_ParseExt(text, qfalse));
		if (class >= 0)
		{
			s->classes[class] = (int)number(text);
		}
	}
	else if (!Q_stricmp(word, "weapon"))
	{
		class = classNamed(COM_ParseExt(text, qfalse));
		Q_strncpyz(token, COM_ParseExt(text, qfalse), sizeof(token));
		for (i = 0; i < ARRAY_LEN(arms) && class >= 0; i++)
		{
			s->weapons[class] = !Q_stricmp(token, arms[i].name) ? arms[i].type : s->weapons[class];
		}
	}
	else if (!Q_stricmp(word, "post") && s->postCount < POSTS)
	{
		post_t *post = &s->posts[s->postCount++];

		Q_strncpyz(token, COM_ParseExt(text, qfalse), sizeof(token));
		post->class = !Q_stricmp(token, "fighter") ? FIGHTER : classNamed(token);
		place(text, post->at);
		place(text, post->watch);
		post->value = number(text);
		post->value = post->value > 0 ? post->value : POST_VALUE;
	}
	else if ((!Q_stricmp(word, "shell") && s->spotCount[SPOT_SHELL] < SPOTS) || (!Q_stricmp(word, "smoke") && s->spotCount[SPOT_SMOKE] < SPOTS))
	{
		const spotKind_t kind = !Q_stricmp(word, "shell") ? SPOT_SHELL : SPOT_SMOKE;

		place(text, s->spots[kind][s->spotCount[kind]++]);
	}
	else if (!Q_stricmp(word, "man") && s->gunCount < GUNS)
	{
		place(text, s->guns[s->gunCount++]);
	}
	else if (!Q_stricmp(word, "gather"))
	{
		place(text, s->gather);
		s->gatherWide = number(text);
		s->gatherMost = (int)number(text);
	}
	else if (!Q_stricmp(word, "avoid") && s->wayCount < WAYS)
	{
		Q_strncpyz(token, COM_ParseExt(text, qfalse), sizeof(token));
		s->groups[s->wayCount] = !Q_stricmp(token, "first") ? 0 : !Q_stricmp(token, "second") ? 1 : 2;
		place(text, s->ways[s->wayCount].at);
		s->ways[s->wayCount].radius = number(text);
		s->ways[s->wayCount].dear   = number(text);
		s->wayCount++;
	}
	else
	{
		G_Printf("bots: the plan of %s: what is \"%s\"?\n", level.rawmapname, word);
	}
}

/// Takes one line at a time out of the text: COM_ParseExt goes on to the next line when it is asked for more than there is.
static const char *cutLine(const char *text, char *out, int size)
{
	int n = 0;

	for (; *text && *text != '\n'; text++)
	{
		if (n < size - 1 && *text != '\r')
		{
			out[n++] = *text;
		}
	}
	out[n] = 0;
	return *text ? text + 1 : text;
}

static void readPlan(const char *all)
{
	plan_t     *plan = NULL;
	strategy_t *s    = NULL;

	while (*all)
	{
		char row[512], word[NAME];
		char *text = row;

		all = cutLine(all, row, sizeof(row));
		Q_strncpyz(word, COM_ParseExt(&text, qfalse), sizeof(word));
		if (!word[0] || word[0] == '#')
		{
			continue; // an empty line or a remark
		}
		if (!Q_stricmp(word, "side"))
		{
			plan = planOf(!Q_stricmp(COM_ParseExt(&text, qfalse), "allies") ? TEAM_ALLIES : TEAM_AXIS);
			s    = NULL;
		}
		else if (!Q_stricmp(word, "undo") && plan)
		{
			const char *name = COM_ParseExt(&text, qfalse);
			int        i;

			for (i = 0; i < UNDO_KINDS && Q_stricmp(name, undoNames[i]); i++)
			{
			}
			if (i < UNDO_KINDS)
			{
				plan->undone[i] = qtrue;
			}
			G_Printf("bots: plan, %s \"%s\"\n", i < UNDO_KINDS ? "without" : "there is no", name);
		}
		else if (!Q_stricmp(word, "strategy") && plan)
		{
			s = begin(plan, COM_ParseExt(&text, qfalse));
		}
		else if (s)
		{
			line(s, word, &text);
		}
	}
}

/// The strategies as they were read, for whoever writes a plan.
static void tell(team_t team)
{
	const plan_t *plan = planOf(team);
	int          i, j;

	for (i = 0; i < plan->count && trap_Cvar_VariableIntegerValue("bots_report"); i++)
	{
		const strategy_t *s = &plan->list[i];

		G_Printf("bots: plan, %s \"%s\": chance %g, from %d, lasts %d, fails %d, share %g, %d posts, %d guns, %d places for shells, %d for smoke, %d ways to avoid\n", team == TEAM_AXIS ? "Axis" : "Allies", s->name, s->chance, s->from, s->lasts, s->fails, s->share, s->postCount, s->gunCount, s->spotCount[SPOT_SHELL], s->spotCount[SPOT_SMOKE], s->wayCount);
		for (j = 0; j < s->needCount; j++)
		{
			G_Printf("bots: plan,   while \"%s\" %s\n", s->needs[j].name, s->needs[j].stands ? "stands" : "is gone");
		}
		for (j = 0; j < s->aimCount; j++)
		{
			G_Printf("bots: plan,   aim \"%s\" %g\n", s->aims[j].name, s->aims[j].factor);
		}
		for (j = 0; j < NUM_PLAYER_CLASSES; j++)
		{
			if (s->classes[j] >= 0 || s->weapons[j])
			{
				G_Printf("bots: plan,   %s: at least %d, weapon type %d\n", BG_ClassnameForNumber(j), s->classes[j], s->weapons[j]);
			}
		}
	}
}

/// A file of the server's own comes before the plan that is built in.
void Plan_Load(void)
{
	static char  own[16384];
	fileHandle_t file;
	const int    size = trap_FS_FOpenFile(va("bots/%s.plan", level.rawmapname), &file, FS_READ);
	int          i;

	Com_Memset(plans, 0, sizeof(plans));
	plans[0].current = plans[1].current = -1;
	Com_Memset(waitsSince, 0, sizeof(waitsSince));
	Com_Memset(goesUntil, 0, sizeof(goesUntil));
	own[0]           = 0;
	if (size > 0 && size < (int)sizeof(own))
	{
		trap_FS_Read(own, size, file);
		own[size] = 0;
	}
	if (size > 0)
	{
		trap_FS_FCloseFile(file);
	}
	for (i = 0; planNames[i] && !own[0]; i++)
	{
		if (!Q_stricmp(planNames[i], level.rawmapname))
		{
			Q_strncpyz(own, planTexts[i], sizeof(own));
		}
	}
	if (own[0])
	{
		readPlan(own);
		G_Printf("bots: a plan for %s, strategies: Axis %d, Allies %d\n", level.rawmapname, plans[0].count, plans[1].count);
		tell(TEAM_AXIS);
		tell(TEAM_ALLIES);
	}
}

void Plan_Failed(team_t team)
{
	planOf(team)->failures++;
}

/// As the report names it.
static const char *nameOf(const objective_t *aim)
{
	const gentity_t *ent = &g_entities[aim->ent];

	return ent->track ? ent->track : ent->scriptName ? ent->scriptName : ent->classname ? ent->classname : "";
}

/// What is being built can be blown up too, but it stands only once its first stage is done.
static qboolean isDone(const gentity_t *built)
{
	return built->s.eType != ET_CONSTRUCTIBLE || built->s.angles2[1] != 0.f || built->grenadeFired > 1 || (built->grenadeFired == 1 && built->s.angles2[0] == 0.f) ? qtrue : qfalse;
}

/// Something stands as long as one side or the other can blow it up, or the map's own thing of that name is there.
static qboolean isThere(const char *name)
{
	int i;

	for (i = 0; i < aimCount; i++)
	{
		if (aims[i].kind == DO_BLOW && !Q_stricmp(nameOf(&aims[i]), name) && isDone(&g_entities[aims[i].target]))
		{
			return qtrue;
		}
	}
	for (i = MAX_CLIENTS; i < level.num_entities; i++)
	{
		const gentity_t *ent = &g_entities[i];

		if (ent->inuse && ent->r.linked && ent->scriptName && !Q_stricmp(ent->scriptName, name))
		{
			return qtrue;
		}
	}
	return qfalse;
}

static qboolean suits(const strategy_t *s)
{
	int i;

	for (i = 0; i < s->needCount; i++)
	{
		if (isThere(s->needs[i].name) != s->needs[i].stands)
		{
			return qfalse;
		}
	}
	return qtrue;
}

/// Begins with one of the strategies, and goes over to another when its time is up or it failed too often.
void Plan_Update(team_t team, int now)
{
	plan_t           *plan = planOf(team);
	const strategy_t *s    = strategyOf(team);
	const int        second = (now - level.startTime) / 1000;
	float            sum    = 0;
	int              i, next = -1;

	if (!plan->count || (s && suits(s) && !(s->lasts && now - plan->since > s->lasts * 1000) && !(s->fails && plan->failures >= s->fails)))
	{
		return;
	}
	for (i = 0; i < plan->count; i++)
	{
		if (i != plan->current && second >= plan->list[i].from && plan->list[i].chance > 0 && suits(&plan->list[i]))
		{
			sum += plan->list[i].chance;
			next = random() * sum < plan->list[i].chance ? i : next;
		}
	}
	plan->since    = now;
	plan->failures = 0;
	if (next < 0)
	{
		plan->current = s && !suits(s) ? -1 : plan->current; // no other: once more with this one, or as on any map
		return;
	}
	plan->current = next;
	if (trap_Cvar_VariableIntegerValue("bots_report"))
	{
		G_Printf("bots: the %s try \"%s\"\n", team == TEAM_AXIS ? "Axis" : "Allies", plan->list[next].name);
	}
}

int Plan_Spots(team_t team, spotKind_t kind)
{
	const strategy_t *s = strategyOf(team);

	return s ? s->spotCount[kind] : 0;
}

qboolean Plan_Spot(team_t team, spotKind_t kind, int which, vec3_t out)
{
	const strategy_t *s = strategyOf(team);

	if (!s || !s->spotCount[kind])
	{
		return qfalse;
	}
	VectorCopy(s->spots[kind][which % s->spotCount[kind]], out);
	return qtrue;
}

/// A gun of the map that always has somebody behind it.
qboolean Plan_Mans(team_t team, const gentity_t *gun)
{
	const strategy_t *s = strategyOf(team);
	int              i;

	for (i = 0; s && i < s->gunCount; i++)
	{
		if (Distance(gun->r.currentOrigin, s->guns[i]) < 64)
		{
			return qtrue;
		}
	}
	return qfalse;
}

/// The map's plan does without something that all maps have.
qboolean Plan_Undoes(team_t team, undo_t what)
{
	return planOf(team)->undone[what];
}

static qboolean isGathered(const gentity_t *ent, const strategy_t *s)
{
	return ent->health > 0 && Distance(ent->r.currentOrigin, s->gather) < s->gatherWide ? qtrue : qfalse;
}

/// Who attacks stops at the gathering place of the strategy, until enough others are there or none come.
qboolean Plan_Waits(const bot_t *bot, const gentity_t *ent, int now)
{
	const strategy_t *s  = strategyOf(ent->client->sess.sessionTeam);
	const int        num = (int)(ent - g_entities);
	int              i, here = 0;

	if (!s || s->gatherWide <= 0 || !bot->attacks || bot->enemy >= 0 || ent->waterlevel > 1 || now < goesUntil[num] || !isGathered(ent, s)
	    || (bot->task.kind != DO_BUILD && bot->task.kind != DO_BLOW && bot->task.kind != DO_COVER && bot->task.kind != DO_TAKE))
	{
		waitsSince[num] = 0;
		return qfalse;
	}
	waitsSince[num] = waitsSince[num] ? waitsSince[num] : now;
	for (i = 0; i < level.numConnectedClients; i++)
	{
		const gentity_t *other = &g_entities[level.sortedClients[i]];

		here += other->client->sess.sessionTeam == ent->client->sess.sessionTeam && isGathered(other, s) ? 1 : 0;
	}
	if (here < s->gatherMost && now - waitsSince[num] < PATIENCE)
	{
		return qtrue;
	}
	if (trap_Cvar_VariableIntegerValue("bots_report"))
	{
		G_Printf("bots: %d gathered with %d and goes on after %d\n", num, here, now - waitsSince[num]);
	}
	for (i = 0; i < level.numConnectedClients; i++)
	{
		const int other = level.sortedClients[i];

		if (g_entities[other].client->sess.sessionTeam == ent->client->sess.sessionTeam && isGathered(&g_entities[other], s))
		{
			goesUntil[other] = now + ONWARD; // all of them together
		}
	}
	return qfalse;
}

float Plan_Value(team_t team, const objective_t *aim)
{
	const strategy_t *s    = strategyOf(team);
	const char       *name = nameOf(aim);
	int              i;

	for (i = 0; s && name && i < s->aimCount; i++)
	{
		if (!Q_stricmp(name, s->aims[i].name))
		{
			return s->aims[i].factor;
		}
	}
	return 1;
}

float Plan_Share(team_t team, float usual)
{
	const strategy_t *s = strategyOf(team);

	return s && s->share >= 0 ? s->share : usual;
}

/// A class the strategy has too few of, or -1.
int Plan_Class(const gentity_t *ent, team_t team)
{
	const strategy_t *s = strategyOf(team);
	int              counts[NUM_PLAYER_CLASSES] = { 0 };
	int              i;

	if (!s)
	{
		return -1;
	}
	for (i = 0; i < level.numConnectedClients; i++)
	{
		const gclient_t *client = &level.clients[level.sortedClients[i]];

		if (client->sess.sessionTeam == team && client != ent->client)
		{
			counts[Com_Clamp(0, NUM_PLAYER_CLASSES - 1, client->sess.latchPlayerType)]++;
		}
	}
	if (counts[ent->client->sess.latchPlayerType] < s->classes[ent->client->sess.latchPlayerType])
	{
		return -1; // is one of those itself
	}
	for (i = 0; i < NUM_PLAYER_CLASSES; i++)
	{
		if (counts[i] < s->classes[i])
		{
			return i;
		}
	}
	return -1;
}

/// The weapon type the strategy wants for the class, 0 for none in particular.
int Plan_Weapon(int class, team_t team)
{
	const strategy_t *s = strategyOf(team);

	return s && class >= 0 && class < NUM_PLAYER_CLASSES ? s->weapons[class] : 0;
}

int Plan_Posts(team_t team)
{
	const strategy_t *s = strategyOf(team);

	return s ? s->postCount : 0;
}

/// How much that post is worth to someone of this class, 0 when it is not for him, and where it is.
float Plan_Post(team_t team, int post, int class, vec3_t at, vec3_t watch)
{
	const strategy_t *s = strategyOf(team);

	if (!s || post < 0 || post >= s->postCount || (s->posts[post].class >= 0 && s->posts[post].class != class) || (s->posts[post].class == FIGHTER && class == PC_ENGINEER))
	{
		return 0;
	}
	VectorCopy(s->posts[post].at, at);
	VectorCopy(s->posts[post].watch, watch);
	return s->posts[post].value;
}

/// The places the strategy keeps one of the two groups away from.
const navShun_t *Plan_Ways(team_t team, int group, int *count)
{
	const strategy_t *s = strategyOf(team);
	int              i;

	*count = 0;
	for (i = 0; s && i < s->wayCount; i++)
	{
		if (s->groups[i] == 2 || s->groups[i] == group)
		{
			dear[(*count)++] = s->ways[i];
		}
	}
	return dear;
}
