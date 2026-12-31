/*
 * What stays the same for as long as a map runs.
 *
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This file is part of Nostalgia's fork of ET: Legacy, free software under the GNU General Public License, version 3 or
 * later (COPYING.txt).
 */
/**
 * @file hud_map.c
 * @brief Built into cgame. Writes onMap's text (web/hud.c). Names and descriptions come from the player's own files.
 */

#include "../src/cgame/cg_local.h"
#include "../src/qcommon/json/json.h"
#include "hud.h"

extern weapon_t weapBanksMultiPlayer[MAX_WEAP_BANKS_MP][MAX_WEAPS_IN_BANK_MP]; // cg_weapons.c

static cJSON *Web_Numbers(const int *numbers, int count)
{
	return cJSON_CreateIntArray(numbers, count);
}

/**
 * @brief Where the map's picture lies in the world, and which files it is in
 */
static void Web_Picture(cJSON *map)
{
	const int bounds[] = { (int)cg.mapcoordsMins[0], (int)cg.mapcoordsMins[1], (int)cg.mapcoordsMaxs[0], (int)cg.mapcoordsMaxs[1] };
	cJSON     *pictures = cJSON_AddArrayToObject(map, "pictures");
	int       i;

	cJSON_AddItemToObject(map, "bounds", cg.mapcoordsValid ? Web_Numbers(bounds, 4) : cJSON_CreateNull());
	cJSON_AddItemToObject(map, "layers", Web_Numbers(cgs.ccLayerCeils, cgs.ccLayers));
	if (!cgs.ccLayers)
	{
		cJSON_AddItemToArray(pictures, cJSON_CreateString(va("levelshots/%s_cc", cgs.rawmapname)));
	}
	for (i = 0; i < cgs.ccLayers; i++)
	{
		cJSON_AddItemToArray(pictures, cJSON_CreateString(va("levelshots/%s_%i_cc", cgs.rawmapname, i)));
	}
}

static void Web_Texts(cJSON *map)
{
	cJSON *briefing   = cJSON_AddObjectToObject(map, "briefing");
	cJSON *objectives = cJSON_AddArrayToObject(map, "objectives");
	cJSON *places     = cJSON_AddArrayToObject(map, "places");
	int   i, last = -1;

	cJSON_AddStringToObject(briefing, "axis", cg.objMapDescription_Axis);
	cJSON_AddStringToObject(briefing, "allies", cg.objMapDescription_Allied);
	cJSON_AddStringToObject(briefing, "neutral", cg.objMapDescription_Neutral);
	for (i = 0; i < MAX_OBJECTIVES; i++)
	{
		if (cg.objDescription_Axis[i][0] || cg.objDescription_Allied[i][0])
		{
			last = i;
		}
	}
	for (i = 0; i <= last; i++)
	{
		cJSON *one = cJSON_CreateObject();

		cJSON_AddStringToObject(one, "axis", cg.objDescription_Axis[i]);
		cJSON_AddStringToObject(one, "allies", cg.objDescription_Allied[i]);
		cJSON_AddItemToArray(objectives, one);
	}
	for (i = 0; i < MAX_OID_TRIGGERS; i++)
	{
		cJSON *one;

		if (!cg.oidTriggerInfoAxis[i][0] && !cg.oidTriggerInfoAllies[i][0])
		{
			continue;
		}
		one = cJSON_CreateObject();
		cJSON_AddNumberToObject(one, "id", i);
		cJSON_AddStringToObject(one, "axis", cg.oidTriggerInfoAxis[i]);
		cJSON_AddStringToObject(one, "allies", cg.oidTriggerInfoAllies[i]);
		cJSON_AddItemToArray(places, one);
	}
}

static void Web_Times(cJSON *map)
{
	cJSON *charge = cJSON_AddObjectToObject(map, "chargeTimes"), *limbo = cJSON_AddObjectToObject(map, "limboTimes");
	int   side;

	for (side = 0; side < 2; side++)
	{
		// in the order of the classes: PC_SOLDIER, PC_MEDIC, PC_ENGINEER, PC_FIELDOPS, PC_COVERTOPS
		const int times[] = { cg.soldierChargeTime[side], cg.medicChargeTime[side], cg.engineerChargeTime[side], cg.fieldopsChargeTime[side], cg.covertopsChargeTime[side] };

		cJSON_AddItemToObject(charge, side ? "allies" : "axis", Web_Numbers(times, ARRAY_LEN(times)));
		cJSON_AddNumberToObject(limbo, side ? "allies" : "axis", side ? cg_bluelimbotime.integer : cg_redlimbotime.integer);
	}
}

/**
 * @brief The weapons a player can choose with a key: which one, and in what order behind it
 */
static void Web_WeaponBanks(cJSON *map)
{
	cJSON *weapons = cJSON_AddArrayToObject(map, "weapons");
	int   bank, slot;

	for (bank = 1; bank < MAX_WEAP_BANKS_MP; bank++)
	{
		for (slot = 0; slot < MAX_WEAPS_IN_BANK_MP; slot++)
		{
			const int           weapon = weapBanksMultiPlayer[bank][slot];
			const weaponTable_t *table;
			cJSON               *one;

			if (!IS_VALID_WEAPON(weapon))
			{
				continue;
			}
			table = GetWeaponTableData(weapon);
			one   = cJSON_CreateObject();
			cJSON_AddNumberToObject(one, "id", weapon);
			cJSON_AddStringToObject(one, "name", table->desc ? table->desc : "");
			cJSON_AddNumberToObject(one, "bank", bank);
			cJSON_AddNumberToObject(one, "slot", slot);
			cJSON_AddNumberToObject(one, "other", table->weapAlts);
			cJSON_AddBoolToObject(one, "charge", (table->attributes & WEAPON_ATTRIBUT_CHARGE_TIME) != 0);
			cJSON_AddItemToArray(weapons, one);
		}
	}
}

/**
 * @brief How many pictures the map has, one above the other. With any at all, the server tells heights too.
 */
int Web_HudLayers(void)
{
	return cgs.ccLayers;
}

void Web_HudMap(void)
{
	cJSON *map;
	char  *text;

	Q_JSONInit();
	map = cJSON_CreateObject();
	cJSON_AddStringToObject(map, "name", cgs.rawmapname);
	cJSON_AddStringToObject(map, "longName", cgs.arenaInfoLoaded ? cgs.arenaData.longname : "");
	cJSON_AddNumberToObject(map, "gameType", cgs.gametype);
	Web_Picture(map);
	Web_Texts(map);
	Web_Times(map);
	Web_WeaponBanks(map);
	text = cJSON_PrintUnformatted(map);
	if (text)
	{
		Web_TellMap(text);
		cJSON_free(text);
	}
	cJSON_Delete(map);
}
