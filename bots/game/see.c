/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file see.c
 * @brief What a bot sees and hears of its enemies. It knows of nobody it could not know of: walls and smoke hide a
 * player, and so does the bot's own back.
 */
#include "bots.h"

#define RANGE       5000.f // further than this a player is a speck
#define LOUD        1700.f // how far a shot is heard
#define QUIET       350.f  // a silenced one
#define STEPS       550.f  // running feet
#define CALLED      1500.f // how far a comrade's call carries
#define CALL_AGAIN  2500   // ms before the same enemy is called out again
#define WATCHED     8000   // ms: who was there then still is
#define AFAR        1500.f // nobody gets at someone this far away in a moment
#define CLOSE       160.f  // nearer than this one is felt, even behind the back

static struct
{
	int clip, weapon;
	float heard;    // how far away it is heard now
	int time;       // when it made that noise
} noises[MAX_CLIENTS];

static struct
{
	vec3_t at;
	float size;
} smokes[8];
static int smokeCount;

void See_Eyes(const gentity_t *ent, vec3_t out)
{
	VectorCopy(ent->client->ps.origin, out);
	out[2] += ent->client->ps.viewheight;
}

void See_Listen(int now)
{
	int i;

	for (i = 0; i < level.numConnectedClients; i++)
	{
		const int           num   = level.sortedClients[i];
		const gentity_t     *ent  = &g_entities[num];
		const playerState_t *ps   = &ent->client->ps;
		const int           clip  = Fight_Clip(ent, ps->weapon) + Fight_Ammo(ent, ps->weapon);
		float               heard = 0;

		if (ent->health > 0 && ps->weapon == noises[num].weapon && clip < noises[num].clip)
		{
			heard = GetWeaponTableData(ps->weapon)->attributes & WEAPON_ATTRIBUT_SILENCED ? QUIET : LOUD;
		}
		else if (ent->health > 0 && ps->groundEntityNum != ENTITYNUM_NONE && !(ps->pm_flags & PMF_DUCKED)
		         && Square(ps->velocity[0]) + Square(ps->velocity[1]) > Square(160))
		{
			heard = STEPS;
		}
		if (heard >= noises[num].heard || now - noises[num].time > 300)
		{
			noises[num].heard = heard;
			noises[num].time  = now;
		}
		noises[num].weapon = ps->weapon;
		noises[num].clip   = clip;
	}
	smokeCount = 0;
	for (i = MAX_CLIENTS; i < level.num_entities && smokeCount < ARRAY_LEN(smokes); i++)
	{
		const gentity_t *ent = &g_entities[i];

		if (ent->inuse && ent->s.eType == ET_MISSILE && ent->s.weapon == WP_SMOKE_BOMB && ent->s.effect1Time > 16)
		{
			VectorCopy(ent->r.currentOrigin, smokes[smokeCount].at);
			smokes[smokeCount].size = ent->s.effect1Time * 0.4f; // the game counts the thin edge too
			smokeCount++;
		}
	}
}

static qboolean throughSmoke(const vec3_t from, const vec3_t to)
{
	vec3_t way, there;
	float  length, along;
	int    i;

	VectorSubtract(to, from, way);
	length = VectorNormalize(way);
	for (i = 0; i < smokeCount; i++)
	{
		VectorSubtract(smokes[i].at, from, there);
		along = Com_Clamp(0, length, DotProduct(there, way));
		VectorMA(there, -along, way, there);
		if (VectorLength(there) < smokes[i].size)
		{
			return qtrue;
		}
	}
	return qfalse;
}

static qboolean clear(const gentity_t *ent, const gentity_t *other, const vec3_t from, const vec3_t to)
{
	trace_t tr;

	trap_Trace(&tr, from, NULL, NULL, to, ent->s.number, CONTENTS_SOLID);
	return (tr.fraction == 1.f || tr.entityNum == other->s.number) && !throughSmoke(from, to) ? qtrue : qfalse;
}

qboolean See_Exposed(const bot_t *bot, const gentity_t *ent, const vec3_t at, int now)
{
	const vec3_t body = { at[0], at[1], at[2] + 40 };
	int          i;

	for (i = 0; i < level.maxclients; i++)
	{
		const sight_t *sight = &bot->sight[i];
		vec3_t        eyes;
		trace_t       tr;

		if (!sight->seenTime || now - sight->seenTime > WATCHED || Distance(sight->at, at) < AFAR)
		{
			continue;
		}
		VectorCopy(sight->at, eyes);
		eyes[2] += 36;
		trap_Trace(&tr, eyes, NULL, NULL, body, i, CONTENTS_SOLID);
		if ((tr.fraction == 1.f || tr.entityNum == ent->s.number) && !throughSmoke(eyes, body))
		{
			return qtrue;
		}
	}
	return qfalse;
}

/// An enemy in the other side's uniform passes for a friend, unless it is seen to shoot or comes very close.
static qboolean disguised(const gentity_t *other, float distance, float skill)
{
	return other->client->ps.powerups[PW_OPS_DISGUISED] && noises[other->s.number].heard < LOUD && distance > 90 + 250 * skill ? qtrue : qfalse;
}

/// Calls an enemy out to the comrades nearby. They know roughly where to look; seeing them is up to each.
static void callOut(const gentity_t *ent, int num, int now)
{
	const gentity_t *other = &g_entities[num];
	int             i, k;

	for (i = 0; i < level.maxclients; i++)
	{
		sight_t *sight = &bots[i].sight[num];

		if (!bots[i].ours || !bots[i].alive || &g_entities[i] == ent || g_entities[i].client->sess.sessionTeam != ent->client->sess.sessionTeam
		    || sight->sees || now - sight->seenTime < 700 || Distance(g_entities[i].client->ps.origin, ent->client->ps.origin) > CALLED)
		{
			continue;
		}
		for (k = 0; k < 3; k++)
		{
			sight->at[k] = other->client->ps.origin[k] + (k < 2 ? crandom() * 60 : 0);
		}
		VectorClear(sight->speed);
		sight->seenTime = sight->heardTime = now;
	}
}

void See_Think(bot_t *bot, const gentity_t *ent, int now)
{
	const skill_t *skill = Skill_Get(bot->level);
	vec3_t        eyes, forward, angles;
	int           i, passed = 100;

	if (ent->health < bot->lastHealth && ent->client->lasthurt_client >= 0 && ent->client->lasthurt_client < MAX_CLIENTS)
	{
		const gentity_t *other = &g_entities[ent->client->lasthurt_client];

		// It feels where a shot came from, roughly.
		if (other->client && other != ent && other->client->sess.sessionTeam != ent->client->sess.sessionTeam)
		{
			sight_t *sight = &bot->sight[ent->client->lasthurt_client];

			bot->hurtTime = now;
			VectorCopy(other->client->ps.origin, bot->hurtFrom);
			if (!sight->sees)
			{
				VectorCopy(other->client->ps.origin, sight->at);
				VectorClear(sight->speed);
				sight->seenTime = sight->heardTime = now;
			}
			sight->notice = MAX(sight->notice, 0.5f);
		}
	}
	bot->lastHealth = ent->health;
	if (now < bot->lookTime)
	{
		return;
	}
	bot->lookTime = now + passed;
	See_Eyes(ent, eyes);
	VectorSet(angles, bot->look.pitch, bot->look.yaw, 0);
	AngleVectors(angles, forward, NULL, NULL);
	for (i = 0; i < level.numConnectedClients; i++)
	{
		const int       num    = level.sortedClients[i];
		const gentity_t *other = &g_entities[num];
		sight_t         *sight = &bot->sight[num];
		vec3_t          head, chest, way;
		float           distance, off;
		qboolean        head_, chest_;

		sight->sees = qfalse;
		if (other == ent || !other->inuse || other->health <= 0 || other->client->ps.pm_type != PM_NORMAL || (other->client->ps.pm_flags & PMF_LIMBO)
		    || other->client->sess.sessionTeam == ent->client->sess.sessionTeam || other->client->sess.sessionTeam == TEAM_SPECTATOR)
		{
			sight->notice   = 0;
			sight->seenTime = 0;
			continue;
		}
		See_Eyes(other, head);
		VectorCopy(head, chest);
		chest[2] -= other->client->ps.eFlags & EF_PRONE ? 0 : 22;
		VectorSubtract(chest, eyes, way);
		distance = VectorNormalize(way);
		if (distance > RANGE || disguised(other, distance, skill->care))
		{
			sight->notice = MAX(0, sight->notice - 0.1f);
			continue;
		}
		off = RAD2DEG(acos(Com_Clamp(-1, 1, DotProduct(way, forward))));
		if (off < skill->view + (num == bot->enemy ? 25 : 0) || distance < CLOSE)
		{
			head_  = clear(ent, other, eyes, head);
			chest_ = clear(ent, other, eyes, chest);
			if (head_ || chest_)
			{
				float speed = 1;

				// In the corner of the eye, far away, lying still: it takes longer.
				speed *= 1.3f - 0.8f * off / 90;
				speed *= distance < 700 ? 1.2f : distance < 1800 ? 0.8f : 0.45f;
				speed *= other->client->ps.eFlags & EF_PRONE ? 0.5f : other->client->ps.pm_flags & PMF_DUCKED ? 0.75f : 1;
				speed *= noises[num].heard >= LOUD ? 1.8f : VectorLengthSquared(other->client->ps.velocity) > Square(60) ? 1.2f : 0.8f;
				if (now - sight->seenTime < skill->memory && sight->seenTime)
				{
					speed *= 2; // expected
				}
				sight->notice = MIN(1, sight->notice + speed * passed / skill->reaction);
				if (sight->notice >= 1)
				{
					if (now - sight->calledTime > CALL_AGAIN)
					{
						sight->calledTime = now;
						if (random() < skill->team)
						{
							callOut(ent, num, now);
						}
					}
					sight->sees     = qtrue;
					sight->head     = head_;
					sight->chest    = chest_;
					sight->seenTime = now;
					VectorCopy(other->client->ps.origin, sight->at);
					VectorCopy(other->client->ps.velocity, sight->speed);
				}
				continue;
			}
		}
		sight->notice = MAX(0, sight->notice - 0.06f);
		if (now - noises[num].time < 250 && distance < noises[num].heard * skill->hears && now - sight->seenTime > 700)
		{
			// Heard: about there.
			sight->at[0]    = other->client->ps.origin[0] + crandom() * distance * 0.15f;
			sight->at[1]    = other->client->ps.origin[1] + crandom() * distance * 0.15f;
			sight->at[2]    = other->client->ps.origin[2];
			VectorClear(sight->speed);
			sight->seenTime = sight->heardTime = now;
		}
	}
}
