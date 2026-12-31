/*
 * The numbers of the player's own HUD.
 *
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This file is part of Nostalgia's fork of ET: Legacy, free software under the GNU General Public License, version 3 or
 * later (COPYING.txt).
 */
/**
 * @file hud_state.c
 * @brief Built into cgame. Works out onHud's numbers (web/hud.c) by the rules of the game's own HUD, so that the page
 * can show what the game would, and learns no more than the player may.
 */

#include "../src/cgame/cg_local.h"
#include "hud.h"

#define WEB_TARGET_FRIEND    1
#define WEB_TARGET_ENEMY     2 // in our uniform, and this player can tell
#define WEB_TARGET_VEHICLE   3
#define WEB_TARGET_BUILDING  4
#define WEB_TARGET_EXPLOSIVE 5

#define WEB_CLOCK 1000 // the page hears the time at least this often, in milliseconds

extern weapon_t weapBanksMultiPlayer[MAX_WEAP_BANKS_MP][MAX_WEAPS_IN_BANK_MP]; // cg_weapons.c

/**
 * @brief A share of the whole as 0 to 1000. Of nothing it is all: a charge that needs no time is full.
 */
static int Web_Share(float part, float whole)
{
	return whole > 0 ? (int)Com_Clamp(0, 1000, part * 1000 / whole) : 1000;
}

static int Web_Tenths(float angle)
{
	return (int)rint(angle * 10);
}

static int Web_Around(float angle)
{
	return Web_Tenths(AngleNormalize360(angle)) % 3600;
}

static qboolean Web_IsPlaying(void)
{
	return cg.snap->ps.persistant[PERS_TEAM] == TEAM_AXIS || cg.snap->ps.persistant[PERS_TEAM] == TEAM_ALLIES;
}

static qboolean Web_IsAlive(void)
{
	return Web_IsPlaying() && cg.snap->ps.stats[STAT_HEALTH] > 0;
}

/**
 * @brief Whether the game takes this player for one who only watches, and may see both sides
 */
static qboolean Web_IsWatching(void)
{
	return cgs.clientinfo[cg.clientNum].team == TEAM_SPECTATOR;
}

/**
 * @brief While one follows another player his air can be short although he is out of the water: CG_CheckPlayerUnderwater
 */
static qboolean Web_IsOutOfWater(const playerState_t *ps)
{
	vec3_t eyes;

	if (!(ps->pm_flags & PMF_FOLLOW))
	{
		return qfalse; // his own air tells it
	}
	VectorCopy(ps->origin, eyes);
	eyes[2] += 36;
	return !(CG_PointContents(eyes, ps->clientNum) & CONTENTS_WATER);
}

static void Web_Body(int *out)
{
	const playerState_t *ps = &cg.snap->ps;

	out[WH_SELF]         = cg.clientNum;
	out[WH_CLIENT]       = ps->clientNum;
	out[WH_MOVE_TYPE]    = ps->pm_type;
	out[WH_MOVE_FLAGS]   = ps->pm_flags;
	out[WH_ENTITY_FLAGS] = ps->eFlags;
	out[WH_TEAM]         = ps->persistant[PERS_TEAM];
	out[WH_CLASS]        = ps->stats[STAT_PLAYER_CLASS];
	out[WH_HEALTH]       = ps->stats[STAT_HEALTH];
	out[WH_MAX_HEALTH]   = ps->stats[STAT_MAX_HEALTH];
	out[WH_XP]           = ps->stats[STAT_XP];
	out[WH_LIVES_LEFT]   = ps->persistant[PERS_RESPAWNS_LEFT];
	out[WH_SPAWN_COUNT]  = ps->persistant[PERS_SPAWN_COUNT];
	out[WH_REVIVE_COUNT] = ps->persistant[PERS_REVIVE_COUNT];
	out[WH_STAMINA]      = Web_Share(ps->stats[STAT_SPRINTTIME], SPRINTTIME);
	out[WH_BREATH]       = Web_Share(ps->stats[STAT_AIRLEFT], HOLDBREATHTIME);
	if (out[WH_BREATH] < 1000 && Web_IsOutOfWater(ps))
	{
		out[WH_BREATH] = 1000;
	}

	out[WH_ADRENALINE_END] = ps->powerups[PW_ADRENALINE];
	out[WH_SHIELD_END]     = ps->pm_flags & PMF_LIMBO ? 0 : ps->powerups[PW_INVULNERABLE];
	out[WH_CARRIES]        = (ps->powerups[PW_REDFLAG] ? 1 : 0) | (ps->powerups[PW_BLUEFLAG] ? 2 : 0);
	if (ps->powerups[PW_OPS_DISGUISED])
	{
		out[WH_DISGUISED]      = 1;
		out[WH_DISGUISE_CLASS] = (cg_entities[ps->clientNum].currentState.powerups >> PW_OPS_CLASS_1) & 7;
	}
	if (Web_IsAlive())
	{
		out[WH_DAMAGE_END]   = (int)cg.v_dmg_time;
		out[WH_DAMAGE_ANGLE] = cg.v_dmg_angle < 0 ? -1 : Web_Around(cg.v_dmg_angle);
	}
}

/**
 * @brief The class of the player one looks through. The number STAT_PLAYER_CLASS stays self's while he waits for the
 * reinforcements and looks through a mate.
 */
static int Web_ClassInView(void)
{
	return cgs.clientinfo[cg.snap->ps.clientNum].cls;
}

/**
 * @brief How long the class takes to charge fully. 0: no time at all
 */
static int Web_ChargeTime(void)
{
	int side = cg.snap->ps.persistant[PERS_TEAM] - 1;

	switch (cg.snap->ps.stats[STAT_PLAYER_CLASS])
	{
	case PC_ENGINEER:
		return cg.engineerChargeTime[side];
	case PC_MEDIC:
		return cg.medicChargeTime[side];
	case PC_FIELDOPS:
		return cg.fieldopsChargeTime[side];
	case PC_COVERTOPS:
		return cg.covertopsChargeTime[side];
	default:
		return cg.soldierChargeTime[side];
	}
}

/**
 * @brief The part of the charge one use takes, as CG_CalcPowerState: skill makes it less
 */
static float Web_ChargeCost(int weapon)
{
	const weaponTable_t *table = GetWeaponTableData(weapon);

	return table->chargeTimeCoeff[BG_IsSkillAvailable(cgs.clientinfo[cg.snap->ps.clientNum].skill, table->skillBased, table->chargeTimeSkill) ? 1 : 0];
}

/**
 * @brief What the charge is for just now, as CG_DrawWeapRecharge: the weapon in the hands, or else the class's own
 */
static int Web_ChargedWeapon(void)
{
	const playerState_t *ps    = &cg.predictedPlayerState;
	int                 *held  = cg.snap->ps.weapons;
	int                 weapon = IS_VALID_WEAPON(ps->weapon) ? ps->weapon : WP_NONE;

	if (GetWeaponTableData(weapon)->attributes & WEAPON_ATTRIBUT_CHARGE_TIME)
	{
		return weapon;
	}
	switch (Web_ClassInView())
	{
	case PC_SOLDIER:
		return COM_BitCheck(held, WP_PANZERFAUST) ? WP_PANZERFAUST : COM_BitCheck(held, WP_BAZOOKA) ? WP_BAZOOKA
		       : COM_BitCheck(held, WP_MORTAR) ? WP_MORTAR_SET : COM_BitCheck(held, WP_MORTAR2) ? WP_MORTAR2_SET : WP_NONE;
	case PC_MEDIC:
		return WP_MEDKIT;
	case PC_FIELDOPS:
		return WP_ARTY;
	case PC_COVERTOPS:
		return WP_SATCHEL;
	case PC_ENGINEER:
		return COM_BitCheck(held, WP_GPG40) || COM_BitCheck(held, WP_M7) ? WP_GPG40 : WP_NONE;
	default:
		return WP_NONE;
	}
}

static int Web_BankOf(int weapon)
{
	int i, k;

	for (i = 1; i < MAX_WEAP_BANKS_MP; i++)
	{
		for (k = 0; k < MAX_WEAPS_IN_BANK_MP; k++)
		{
			if (weapon != WP_NONE && weapBanksMultiPlayer[i][k] == weapon)
			{
				return i;
			}
		}
	}
	return 0;
}

static void Web_Weapons(int *out)
{
	playerState_t *ps       = &cg.snap->ps;
	int           usable[2] = { 0, 0 }, charged[2] = { 0, 0 };
	int           time, weapon;

	out[WH_WEAPON]       = cg.predictedPlayerState.weapon;
	out[WH_PICKED]       = ps->clientNum == cg.clientNum && !(ps->pm_flags & PMF_FOLLOW) ? cg.weaponSelect : ps->weapon;
	out[WH_WEAPON_STATE] = cg.predictedPlayerState.weaponstate;
	CG_PlayerAmmoValue(&out[WH_CLIP], &out[WH_RESERVE], &out[WH_AKIMBO_CLIP], &out[WH_CLIP_MAX], NULL);
	out[WH_HEAT]         = Web_Share(ps->curWeapHeat, 255);
	out[WH_GRENADE_LEFT] = cg.predictedPlayerState.grenadeTimeLeft;
	// the game's crosshair knows nothing of a jump, its bar for the scope does: CG_DrawWeapStability
	out[WH_SPREAD]       = cg.zoomed && cg.predictedPlayerState.groundEntityNum == ENTITYNUM_NONE ? 1000 : Web_Share(ps->aimSpreadScale, 255);
	out[WH_WEAPONS_LOW]  = ps->weapons[0];
	out[WH_WEAPONS_HIGH] = ps->weapons[1];
	if ((out[WH_WEAPON] == WP_M7 || out[WH_WEAPON] == WP_GPG40) && out[WH_CLIP] >= 0)
	{
		out[WH_CLIP_MAX] = GetWeaponTableData(out[WH_WEAPON])->maxClip; // the game gives the reserve's here
	}
	out[WH_BANK] = Web_BankOf(out[WH_PICKED]);
	if (!out[WH_BANK] && IS_VALID_WEAPON(out[WH_PICKED]))
	{
		out[WH_BANK] = Web_BankOf(GetWeaponTableData(out[WH_PICKED])->weapAlts); // a scope, or a weapon set up on the ground
	}

	out[WH_CHARGE] = 1000;
	if (!Web_IsAlive())
	{
		return;
	}
	time                = Web_ChargeTime();
	out[WH_CHARGE]      = Web_Share(cg.time - ps->classWeaponTime, time);
	weapon              = Web_ChargedWeapon();
	out[WH_CHARGE_COST] = weapon ? (int)rint(Web_ChargeCost(weapon) * 1000) : 0;
	for (weapon = 1; weapon < WP_NUM_WEAPONS; weapon++)
	{
		int used = weapon; // what takes the charge

		if (!COM_BitCheck(ps->weapons, weapon))
		{
			continue;
		}
		if (CG_WeaponSelectable(weapon, qfalse))
		{
			COM_BitSet(usable, weapon);
		}
		if (weapon == WP_BINOCULARS && Web_ClassInView() == PC_FIELDOPS)
		{
			used = WP_ARTY;
		}
		if (!(GetWeaponTableData(used)->attributes & WEAPON_ATTRIBUT_CHARGE_TIME) || cg.time - ps->classWeaponTime >= time * Web_ChargeCost(used))
		{
			COM_BitSet(charged, weapon);
		}
	}
	out[WH_USABLE_LOW]   = usable[0];
	out[WH_USABLE_HIGH]  = usable[1];
	out[WH_CHARGED_LOW]  = charged[0];
	out[WH_CHARGED_HIGH] = charged[1];
}

/**
 * @brief What the player holds in his hand to use: a door, a gun, something to build
 */
static void Web_Hint(int *out)
{
	static int last = HINT_NONE;
	const int  age  = cg.time - cg.cursorHintTime;

	if (cg.cursorHintIcon != HINT_COMPLETED) // it is done: the game keeps the sign of what it was
	{
		last = cg.cursorHintIcon;
	}
	if (!Web_IsAlive() || !cg.cursorHintTime || age < 0 || age >= cg.cursorHintFade || last <= HINT_FORCENONE)
	{
		return;
	}
	out[WH_HINT]       = last;
	out[WH_HINT_AGE]   = age;
	out[WH_HINT_VALUE] = Web_Share(cg.cursorHintValue, 255);
}

/**
 * @brief The mortar's sight: how far it turns, where it points, and where the last shell went
 */
static void Web_Mortar(int *out)
{
	int i;

	out[WH_CROSSHAIR_SHOWN] = 2;
	out[WH_MORTAR_PITCH]    = Web_Tenths(AngleNormalize180(cg.pmext.mountedWeaponAngles[PITCH]));
	out[WH_MORTAR_YAW]      = Web_Around(cg.pmext.mountedWeaponAngles[YAW]);
	out[WH_AIM_PITCH]       = Web_Tenths(AngleNormalize180(cg.predictedPlayerState.viewangles[PITCH]));
	out[WH_AIM_YAW]         = Web_Around(cg.predictedPlayerState.viewangles[YAW]);
	if (!IS_VALID_WEAPON(cg.lastFiredWeapon) || !CHECKBITWISE(GetWeaponTableData(cg.lastFiredWeapon)->type, WEAPON_TYPE_MORTAR | WEAPON_TYPE_SET))
	{
		return;
	}
	out[WH_MORTAR_IMPACT_TIME] = cg.mortarImpactTime;
	if (cg.mortarImpactTime < -1)
	{
		return;
	}
	out[WH_SHOT_PITCH] = Web_Tenths(AngleNormalize180(cg.mortarFireAngles[PITCH]));
	out[WH_SHOT_YAW]   = Web_Around(cg.mortarFireAngles[YAW]);
	out[WH_SHOT_AT]    = cg.predictedPlayerEntity.firedTime;
	if (cg.mortarImpactTime > 0)
	{
		for (i = 0; i < 3; i++)
		{
			out[WH_IMPACT_X + i] = (int)cg.mortarImpactPos[i];
		}
		out[WH_IMPACT_OUTSIDE] = cg.mortarImpactOutOfMap ? 1 : 0;
	}
}

/**
 * @brief How the player looks at the world, by the rules of CG_DrawCrosshair
 */
static void Web_Sights(int *out)
{
	const playerState_t *ps = &cg.snap->ps;
	int                 hand = cg.predictedPlayerState.weapon;

	out[WH_MORTAR_IMPACT_TIME] = -2;
	out[WH_MOUNTED]            = BG_PlayerMounted(ps->eFlags) ? 1 : 0;
	out[WH_THIRD_PERSON]       = cg.renderingThirdPerson ? 1 : 0;
	if (cg.renderingThirdPerson || ps->pm_type == PM_INTERMISSION || (Web_IsPlaying() && ps->stats[STAT_HEALTH] <= 0 && !(ps->pm_flags & PMF_FOLLOW)))
	{
		return;
	}
	if (cg.zoomedBinoc || (cg.zoomed && !out[WH_MOUNTED]))
	{
		out[WH_ZOOM]       = cg.zoomedBinoc ? 2 : 1;
		out[WH_ZOOM_VALUE] = Web_Tenths(cg.zoomval);
		return;
	}
	if ((!out[WH_PICKED] && Web_IsPlaying()) || (ps->eFlags & EF_PRONE_MOVING))
	{
		return;
	}
	if (IS_VALID_WEAPON(hand) && CHECKBITWISE(GetWeaponTableData(hand)->type, WEAPON_TYPE_MORTAR | WEAPON_TYPE_SET)
	    && cg.predictedPlayerState.weaponstate != WEAPON_RAISING)
	{
		Web_Mortar(out);
		return;
	}
	if (ps->leanf != 0.f)
	{
		return;
	}
	out[WH_CROSSHAIR_SHOWN] = 1;
	if ((cg.predictedPlayerState.eFlags & EF_PRONE) && IS_VALID_WEAPON(ps->weapon) && (GetWeaponTableData(ps->weapon)->type & WEAPON_TYPE_PANZER))
	{
		out[WH_NO_SHOOT] = 2;
	}
	else if (cg.crosshairClientNoShoot && cg.crosshairEntTime && cg.time - cg.crosshairEntTime < cg_crosshairHintsFade.integer)
	{
		out[WH_NO_SHOOT] = 1;
	}
}

static void Web_Place(int *out)
{
	int i, layer = 0;

	for (i = 0; i < 3; i++)
	{
		out[WH_X + i] = (int)rint(cg.predictedPlayerEntity.lerpOrigin[i]);
	}
	out[WH_YAW]   = Web_Around(cg.refdefViewAngles[YAW]);
	out[WH_PITCH] = Web_Tenths(AngleNormalize180(cg.refdefViewAngles[PITCH]));

	// CG_CurLayerForZ, but it writes to the console on each call when no layer fits
	while (layer < cgs.ccLayers && out[WH_Z] > cgs.ccLayerCeils[layer])
	{
		layer++;
	}
	out[WH_LAYER] = layer < cgs.ccLayers ? layer : 0;
}

/**
 * @brief The player under the crosshair, as CG_DrawCrosshairNames and CG_DrawCrosshairHealthBar show him.
 *
 * An enemy in our uniform is told as the friend he plays, with nothing in the numbers that says so: no entity number, and
 * his health as a share of what that friend would have.
 */
static void Web_TargetPlayer(int *out, int seen)
{
	const clientInfo_t *viewer = &cgs.clientinfo[cg.snap->ps.clientNum], *target = &cgs.clientinfo[seen];
	int                client  = seen;
	int                health  = target->health;
	int                max     = CG_GetPlayerMaxHealth(seen, target->cls, target->team);

	if (!target->infoValid)
	{
		return;
	}
	if (cg.snap->ps.identifyClient == seen)
	{
		// a byte on its way here: what is below 0 comes as more than anybody has
		health = cg.snap->ps.identifyClientHealth > 156 ? 0 : cg.snap->ps.identifyClientHealth;
	}
	if (target->team == viewer->team)
	{
		out[WH_TARGET_CLASS] = target->cls;
	}
	else
	{
		int powerups = cg_entities[seen].currentState.powerups;
		int full;

		if (!(powerups & (1 << PW_OPS_DISGUISED)) || viewer->team == TEAM_SPECTATOR)
		{
			return;
		}
		if (viewer->cls == PC_FIELDOPS && BG_IsSkillAvailable(viewer->skill, SK_SIGNALS, SK_FIELDOPS_ENEMY_RECOGNITION))
		{
			out[WH_TARGET_KIND] = WEB_TARGET_ENEMY;
			return;
		}
		client = target->disguiseClientNum;
		if (client < 0 || client >= MAX_CLIENTS || !cgs.clientinfo[client].infoValid)
		{
			return;
		}
		out[WH_TARGET_CLASS] = (powerups >> PW_OPS_CLASS_1) & 7;
		full                 = CG_GetPlayerMaxHealth(client, out[WH_TARGET_CLASS], viewer->team);
		// until the server has told his health he seems unhurt: a friend's is always known
		health = cg.snap->ps.identifyClient == seen && max > 0 ? health * full / max : full;
		max    = full;
	}
	out[WH_TARGET_KIND]   = WEB_TARGET_FRIEND;
	out[WH_TARGET_CLIENT] = client;
	out[WH_TARGET_HEALTH] = health < 0 ? 0 : health;
	out[WH_TARGET_MAX]    = max;
}

static void Web_TargetThing(int *out, int seen)
{
	entityState_t *es = &cg_entities[seen].currentState;

	if (cgs.clientinfo[cg.snap->ps.clientNum].team == TEAM_SPECTATOR && !cgs.clientinfo[cg.clientNum].shoutcaster)
	{
		return;
	}
	if (es->eType == ET_MOVER && es->effect1Time)
	{
		out[WH_TARGET_KIND]   = WEB_TARGET_VEHICLE;
		out[WH_TARGET_HEALTH] = (int)Com_Clamp(0, 255, es->dl_intensity); // a wreck's is far below 0, a mended one's above
		out[WH_TARGET_MAX]    = 255;
	}
	else if (es->eType == ET_CONSTRUCTIBLE_MARKER)
	{
		out[WH_TARGET_KIND] = WEB_TARGET_BUILDING;
	}
	else if (es->eType == ET_MISSILE && es->teamNum == cgs.clientinfo[cg.snap->ps.clientNum].team && es->otherEntityNum < MAX_CLIENTS
	         && VectorDistance(cg.refdef.vieworg, es->origin) < 512)
	{
		out[WH_TARGET_KIND]   = WEB_TARGET_EXPLOSIVE;
		out[WH_TARGET_CLIENT] = es->otherEntityNum;
		out[WH_TARGET_CLASS]  = es->weapon;
	}
	else
	{
		return;
	}
	out[WH_TARGET_ENTITY] = seen;
}

static void Web_Target(int *out)
{
	const int seen = cg.crosshairEntNum;
	const int age  = cg.time - cg.crosshairEntTime;

	out[WH_TARGET_CLIENT] = out[WH_TARGET_ENTITY] = -1;
	if (seen < 0 || seen >= ENTITYNUM_WORLD || !cg.crosshairEntTime || age < 0 || age >= cg_drawCrosshairFade.integer)
	{
		return;
	}
	if (cg.crosshairNotLookingAtClient)
	{
		Web_TargetThing(out, seen);
	}
	else if (seen < MAX_CLIENTS && !(Web_IsWatching() && cgs.clientinfo[cg.clientNum].shoutcaster))
	{
		Web_TargetPlayer(out, seen);
	}
	if (out[WH_TARGET_KIND])
	{
		out[WH_TARGET_AGE] = age;
	}
}

/**
 * @brief Seconds until the side's next men come, or -1. The enemy's is for those who watch only.
 */
static int Web_Reinforcement(team_t team)
{
	const int every = team == TEAM_AXIS ? cg_redlimbotime.integer : cg_bluelimbotime.integer;

	if (cgs.gamestate != GS_PLAYING || cgs.gametype == GT_WOLF_LMS || every <= 0)
	{
		return -1;
	}
	return Web_IsWatching() || cgs.clientinfo[cg.clientNum].team == team ? CG_CalculateReinfTime(team) : -1;
}

/**
 * @brief The server has not answered for longer than the game can bridge, as CG_DrawDisconnect
 */
static qboolean Web_ConnectionLost(void)
{
	usercmd_t cmd;

	if (cg.serverRespawning || cg.intermissionStarted)
	{
		return qfalse;
	}
	trap_GetUserCmd(trap_GetCurrentCmdNumber() - cg.cmdBackup + 1, &cmd);
	return cmd.serverTime > cg.snap->ps.commandTime && cmd.serverTime <= cg.time;
}

static void Web_Match(int *out)
{
	const int left = (int)(cgs.timelimit * 60000.f) - (cg.time - cgs.levelStartTime);

	out[WH_GAME_STATE]      = cgs.gamestate;
	out[WH_ROUND_LEFT]      = cgs.gamestate != GS_PLAYING || cgs.timelimit <= 0 ? -1 : left > 0 ? left / 1000 : 0;
	out[WH_REINF_AXIS]      = Web_Reinforcement(TEAM_AXIS);
	out[WH_REINF_ALLIES]    = Web_Reinforcement(TEAM_ALLIES);
	out[WH_WARMUP_AT]       = cg.warmup;
	out[WH_PAUSED]          = cgs.matchPaused ? 1 : 0;
	out[WH_FLAG_BITS]       = (cg.flagIndicator & (1 << PW_REDFLAG) ? 1 : 0) | (cg.flagIndicator & (1 << PW_BLUEFLAG) ? 2 : 0);
	out[WH_RED_FLAGS]       = cg.redFlagCounter;
	out[WH_BLUE_FLAGS]      = cg.blueFlagCounter;
	out[WH_NEAR_OBJECTIVE]  = Web_HudNearObjective();
	out[WH_PING]            = cg.snap->ping;
	out[WH_CONNECTION_LOST] = Web_ConnectionLost() ? 1 : 0;
}

/**
 * @brief What the player has chosen for himself, and what he can do while he lies wounded
 */
static void Web_Choices(int *out)
{
	const clientInfo_t  *me = &cgs.clientinfo[cg.clientNum];
	const playerState_t *ps = &cg.snap->ps;

	out[WH_NEXT_CLASS]         = me->latchedcls;
	out[WH_MAIN_WEAPON]        = me->weapon;
	out[WH_NEXT_WEAPON]        = me->latchedweapon;
	out[WH_SECOND_WEAPON]      = me->secondaryweapon;
	out[WH_NEXT_SECOND_WEAPON] = me->latchedsecondaryweapon;
	Web_HudDeath(&out[WH_KILLER], &out[WH_KILLED_BY]);

	// as Cmd_ForceTapout_f in the server
	if (ps->clientNum == cg.clientNum && Web_IsPlaying() && ps->stats[STAT_HEALTH] <= 0 && !(ps->pm_flags & PMF_LIMBO)
	    && ps->pm_type != PM_INTERMISSION && !cgs.matchPaused)
	{
		out[WH_TAP_OUT] = cgs.gametype == GT_WOLF_LMS || ps->persistant[PERS_RESPAWNS_LEFT] >= 0 ? 2 : 1;
	}
}

/**
 * @brief Tells the page when a number other than the time has changed, or the time alone once a second
 */
void Web_HudState(int anew)
{
	static int      last[WH_COUNT];
	static qboolean told = qfalse;
	int             now[WH_COUNT];

	Com_Memset(now, 0, sizeof(now));
	now[WH_VERSION] = WEB_HUD_VERSION;
	Web_Body(now);
	Web_Weapons(now);
	Web_Hint(now);
	Web_Sights(now);
	Web_Place(now);
	Web_Target(now);
	Web_Match(now);
	Web_Choices(now);

	now[WH_TIME] = last[WH_TIME];
	if (told && !anew && cg.time >= last[WH_TIME] && cg.time - last[WH_TIME] < WEB_CLOCK && !memcmp(now, last, sizeof(now)))
	{
		return;
	}
	told         = qtrue;
	now[WH_TIME] = cg.time;
	Com_Memcpy(last, now, sizeof(last));
	Web_TellHud(now, WH_COUNT);
}
