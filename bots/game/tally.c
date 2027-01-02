/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file tally.c
 * @brief For tests: how everyone in a match spends their time, whoever they are. It looks at players from outside, so
 * people, these bots and any others are counted alike. bots_tally 1 turns it on; the sums come at the end of the match.
 */
#include "bots.h"

#define SLOW     20.f  // units a second: stands
#define HANGS    1500  // ms of pushing on without getting anywhere, for the place to be told
#define TOGETHER 500.f // this near to a comrade is not alone
#define IN_RANGE 1500.f // an enemy this near is one to shoot at
#define CHARGES  3000  // ms between two lines about a charge that ticks
#define LOOKS    100   // ms between two looks for one

static struct
{
	int alive, still, pushes, crouched, prone, together; // ms
	int held; // ms after a start in which the game lets it neither shoot nor jump
	int pushSince;
	float way;
	vec3_t at;
} tallies[MAX_CLIENTS];

/// An enemy in plain view and not far away: what someone makes of it.
static struct
{
	int nextLook, since;          // since when there is one
	qboolean shot;                // has fired at all since then
	int inView, before, shooting; // ms with one in view, of these with one in front of the eyes, and of these with the trigger pulled
	int chances, answers, delay;  // how often one came into view, how often that led to a shot, and after how many ms in sum
} chances[MAX_CLIENTS];

static int      nextCharges;
static vmCvar_t botsTally;
static int      lastTime;
static qboolean ended;

void Tally_Init(void)
{
	trap_Cvar_Register(&botsTally, "bots_tally", "0", 0);
	Com_Memset(tallies, 0, sizeof(tallies));
	Com_Memset(chances, 0, sizeof(chances));
	lastTime    = 0;
	nextCharges = 0;
	ended       = qfalse;
}

static qboolean hasCompany(const gentity_t *ent)
{
	int i;

	for (i = 0; i < level.numConnectedClients; i++)
	{
		const gentity_t *mate = &g_entities[level.sortedClients[i]];

		if (mate != ent && mate->health > 0 && mate->client->sess.sessionTeam == ent->client->sess.sessionTeam && Distance(mate->client->ps.origin, ent->client->ps.origin) < TOGETHER)
		{
			return qtrue;
		}
	}
	return qfalse;
}

/// It moves again, or has stopped trying.
static void movesOn(int num, int now)
{
	const float *at = tallies[num].at;

	if (tallies[num].pushSince && now - tallies[num].pushSince > HANGS)
	{
		G_Printf("tally: %d hung for %d ms at %.0f %.0f %.0f\n", num, now - tallies[num].pushSince, at[0], at[1], at[2] - FEET);
	}
	tallies[num].pushSince = 0;
}

/// The nearest to the middle of the view among the enemies in plain sight, in degrees; -1 when there is none.
static float enemyInView(const gentity_t *ent)
{
	vec3_t eyes, forward, way;
	float  best = -1;
	int    i;

	See_Eyes(ent, eyes);
	AngleVectors(ent->client->ps.viewangles, forward, NULL, NULL);
	for (i = 0; i < level.numConnectedClients; i++)
	{
		const gentity_t *other = &g_entities[level.sortedClients[i]];
		trace_t         tr;
		vec3_t          chest;
		float           off;

		if (other->health <= 0 || other->client->ps.pm_type != PM_NORMAL || (other->client->ps.pm_flags & PMF_LIMBO) || other->client->ps.powerups[PW_OPS_DISGUISED]
		    || other->client->sess.sessionTeam == TEAM_SPECTATOR || other->client->sess.sessionTeam == ent->client->sess.sessionTeam)
		{
			continue;
		}
		VectorCopy(other->client->ps.origin, chest);
		chest[2] += other->client->ps.viewheight - 12;
		VectorSubtract(chest, eyes, way);
		if (VectorNormalize(way) > IN_RANGE)
		{
			continue;
		}
		off = RAD2DEG(acos(Com_Clamp(-1, 1, DotProduct(way, forward))));
		if (best >= 0 && off >= best)
		{
			continue;
		}
		trap_Trace(&tr, eyes, NULL, NULL, chest, ent->s.number, CONTENTS_SOLID);
		if (tr.fraction == 1.f || tr.entityNum == other->s.number)
		{
			best = off;
		}
	}
	return best;
}

static void countChances(int num, int now)
{
	const gentity_t *ent = &g_entities[num];
	const qboolean  pulls = ent->client->pers.cmd.buttons & BUTTON_ATTACK ? qtrue : qfalse;
	float           off;

	if (now < chances[num].nextLook)
	{
		return;
	}
	chances[num].nextLook = now + LOOKS;
	off                   = enemyInView(ent);
	if (off < 0)
	{
		chances[num].since = 0;
		return;
	}
	if (!chances[num].since)
	{
		chances[num].since = now;
		chances[num].shot  = qfalse;
		chances[num].chances++;
	}
	chances[num].inView   += LOOKS;
	chances[num].before   += off < 45 ? LOOKS : 0;
	chances[num].shooting += off < 45 && pulls ? LOOKS : 0;
	if (pulls && off < 20 && !chances[num].shot)
	{
		chances[num].shot = qtrue;
		chances[num].answers++;
		chances[num].delay += now - chances[num].since;
	}
}

/// Somebody fell: from how far, to whom, and whether a bot of ours had seen that one in the last second.
static void countFall(int num, int now)
{
	static qboolean fallen[MAX_CLIENTS];
	const gentity_t *ent  = &g_entities[num];
	const int       by    = ent->client->lasthurt_client;
	const qboolean  down  = ent->health <= 0 ? qtrue : qfalse;

	if (down && !fallen[num] && by >= 0 && by < MAX_CLIENTS && by != num && g_entities[by].client)
	{
		const float *from = g_entities[by].client->ps.origin;

		G_Printf("tally: %d fell to %d from %.0f away at %.0f %.0f %.0f, mounted %d, known %d, weapon %d\n", num, by, Distance(from, ent->client->ps.origin), from[0], from[1], from[2], Mount_Mans(&g_entities[by]),
		         bots[num].ours && bots[num].sight[by].seenTime && now - bots[num].sight[by].seenTime < 1000, ent->client->lasthurt_mod);
	}
	fallen[num] = down;
}

static void count(int num, int passed, int now)
{
	const gentity_t     *ent = &g_entities[num];
	const playerState_t *ps  = &ent->client->ps;
	const usercmd_t     *cmd = &ent->client->pers.cmd;
	const float         speed = VectorLength(ps->velocity), moved = Distance(ps->origin, tallies[num].at);

	countFall(num, now);
	if (speed > SLOW || (!cmd->forwardmove && !cmd->rightmove) || ps->pm_type != PM_NORMAL)
	{
		movesOn(num, now);
	}
	VectorCopy(ps->origin, tallies[num].at);
	if (ent->client->sess.sessionTeam == TEAM_SPECTATOR || (ps->pm_flags & PMF_LIMBO) || ps->pm_type != PM_NORMAL || ent->health <= 0)
	{
		tallies[num].pushSince = 0;
		return;
	}
	tallies[num].alive += passed;
	tallies[num].held  += ps->pm_flags & PMF_RESPAWNED ? passed : 0;
	countChances(num, now);
	if (moved < 100)
	{
		tallies[num].way += moved; // not a start or a teleport
	}
	tallies[num].crouched += ps->pm_flags & PMF_DUCKED ? passed : 0;
	tallies[num].prone    += ps->eFlags & EF_PRONE ? passed : 0;
	tallies[num].together += hasCompany(ent) ? passed : 0;
	if (speed > SLOW)
	{
		return;
	}
	if (cmd->buttons & BUTTON_ATTACK)
	{
		return; // at work, or shooting
	}
	tallies[num].still += passed;
	if (cmd->forwardmove || cmd->rightmove)
	{
		tallies[num].pushes   += passed;
		tallies[num].pushSince = tallies[num].pushSince ? tallies[num].pushSince : now;
	}
}

/// The guns in the hand, without what is thrown or laid.
static qboolean isGun(int stat)
{
	switch (stat)
	{
	case WS_LUGER:
	case WS_COLT:
	case WS_MP40:
	case WS_THOMPSON:
	case WS_STEN:
	case WS_FG42:
	case WS_MG42:
	case WS_BROWNING:
	case WS_CARBINE:
	case WS_KAR98:
	case WS_GARAND:
	case WS_K43:
	case WS_MP34:
		return qtrue;
	default:
		return qfalse;
	}
}

/// What the game itself counted of someone's shots.
static void tellShots(int num, const gclient_t *who)
{
	int i, shots = 0, hits = 0, heads = 0, smg[2] = { 0, 0 };

	for (i = 0; i < WS_MAX; i++)
	{
		if (isGun(i))
		{
			shots += who->sess.aWeaponStats[i].atts;
			hits  += who->sess.aWeaponStats[i].hits;
			heads += who->sess.aWeaponStats[i].headshots;
			if (i == WS_MP40 || i == WS_THOMPSON || i == WS_STEN)
			{
				smg[0] += who->sess.aWeaponStats[i].atts;
				smg[1] += who->sess.aWeaponStats[i].hits;
			}
		}
	}
	G_Printf("tally: %d fired %d hit %d heads %d gave %d took %d\n", num, shots, hits, heads, who->sess.damage_given, who->sess.damage_received);
	G_Printf("tally: %d smg %d hit %d view %d front %d shooting %d chances %d answers %d delay %d\n", num, smg[0], smg[1], chances[num].inView, chances[num].before, chances[num].shooting, chances[num].chances, chances[num].answers, chances[num].delay);
}

static void tell(int now)
{
	char cs[MAX_STRING_CHARS];
	int  i;

	trap_GetConfigstring(CS_MULTI_MAPWINNER, cs, sizeof(cs));
	for (i = 0; i < level.numConnectedClients; i++)
	{
		const int       num  = level.sortedClients[i];
		const gclient_t *who = &level.clients[num];

		if (who->sess.sessionTeam != TEAM_SPECTATOR)
		{
			G_Printf("tally: %d %s class %d level %d alive %d still %d pushes %d crouched %d prone %d together %d way %.0f\n", num, who->sess.sessionTeam == TEAM_AXIS ? "axis" : "allies", who->sess.playerType,
			         bots[num].ours ? bots[num].level : 0, tallies[num].alive, tallies[num].still, tallies[num].pushes, tallies[num].crouched, tallies[num].prone, tallies[num].together, tallies[num].way);
			G_Printf("tally: %d held for %d ms of %d\n", num, tallies[num].held, tallies[num].alive);
			tellShots(num, who);
		}
	}
	Throw_Report();
	Fight_Report();
	G_Printf("tally: over after %d s, winner %s\n", (now - level.startTime) / 1000, Info_ValueForKey(cs, "w"));
}

/// Who is how near to each charge that ticks: of the side that laid it, and of the other.
static void tellCharges(int now)
{
	int i, k, side;

	if (now < nextCharges)
	{
		return;
	}
	nextCharges = now + CHARGES;
	for (i = MAX_CLIENTS; i < level.num_entities; i++)
	{
		const gentity_t *stick = &g_entities[i];
		char            line[512] = "";

		if (!stick->inuse || stick->s.eType != ET_MISSILE || stick->methodOfDeath != MOD_DYNAMITE || !stick->s.effect1Time)
		{
			continue;
		}
		for (side = 0; side < 2; side++)
		{
			Q_strcat(line, sizeof(line), side ? " | others" : " | own");
			for (k = 0; k < level.numConnectedClients; k++)
			{
				const gentity_t *who = &g_entities[level.sortedClients[k]];

				if (who->health > 0 && who->client->sess.sessionTeam != TEAM_SPECTATOR && (who->client->sess.sessionTeam == stick->s.teamNum) == !side)
				{
					Q_strcat(line, sizeof(line), va(" %d:%.0f", level.sortedClients[k], Distance(who->client->ps.origin, stick->r.currentOrigin)));
				}
			}
		}
		G_Printf("tally: charge %d of %s, %d ms left, at %.0f %.0f %.0f%s\n", i, stick->s.teamNum == TEAM_AXIS ? "axis" : "allies", stick->nextthink - now, stick->r.currentOrigin[0], stick->r.currentOrigin[1], stick->r.currentOrigin[2], line);
	}
}

void Tally_Frame(int now)
{
	const int passed = lastTime ? now - lastTime : 0;
	int       i;

	trap_Cvar_Update(&botsTally);
	lastTime = now;
	if (!botsTally.integer || ended)
	{
		return;
	}
	if (level.intermissiontime)
	{
		ended = qtrue;
		tell(now);
		return;
	}
	if (g_gamestate.integer != GS_PLAYING)
	{
		return;
	}
	for (i = 0; i < level.numConnectedClients; i++)
	{
		count(level.sortedClients[i], passed, now);
	}
	tellCharges(now);
}
