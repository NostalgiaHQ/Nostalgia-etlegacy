/*
 * Pictures on the walls, which the pack of a Nostalgia server adds to a map.
 *
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This file is part of Nostalgia's fork of ET: Legacy, free software under the GNU General Public License, version 3 or
 * later (COPYING.txt).
 */
/**
 * @file signs.c
 * @brief Built into cgame. The pack holds signs/<map>.txt, with a line for each sign:
 *
 *   x y z  pitch yaw roll  width height  light
 *
 * the centre of the picture on the wall, the angles it faces out along, its size in game units and how bright it is drawn,
 * 1 to 255. The picture is the shader nostalgia/sign, from the same pack. A game without the file has no signs.
 */

#include "../src/cgame/cg_local.h"
#include "hud.h"

#define WEB_MAX_SIGNS  8
#define WEB_SIGNS_FILE 2048
#define WEB_SIGN_GAP   1.0f // how far the picture hangs off its wall

typedef struct
{
	vec3_t origin; // before the wall, not in it
	polyVert_t corners[4];
} webSign_t;

static webSign_t web_signs[WEB_MAX_SIGNS];
static int       web_signCount = 0;
static qhandle_t web_signShader;

/**
 * @brief Reads a sign's numbers
 * @return qfalse at the end of the file. A line that stops short is no sign
 */
static qboolean Web_SignNumbers(char **text, float *values, int count)
{
	int i;

	for (i = 0; i < count; i++)
	{
		char *token = COM_ParseExt(text, i == 0 ? qtrue : qfalse);

		if (!token[0])
		{
			return qfalse;
		}
		values[i] = Q_atof(token);
	}
	return qtrue;
}

static void Web_PlaceSign(webSign_t *sign, const float *values)
{
	static const float at[4][2] = { { -1, 1 }, { 1, 1 }, { 1, -1 }, { -1, -1 } };
	const int          light    = Com_Clamp(1, 255, values[8]);
	vec3_t             forward, right, up;
	int                i;

	AngleVectors(values + 3, forward, right, up);
	VectorMA(values, WEB_SIGN_GAP, forward, sign->origin);
	for (i = 0; i < 4; i++)
	{
		polyVert_t *corner = &sign->corners[i];

		// the picture's left is on the right of the way it faces
		VectorMA(sign->origin, -at[i][0] * values[6] * 0.5f, right, corner->xyz);
		VectorMA(corner->xyz, at[i][1] * values[7] * 0.5f, up, corner->xyz);
		corner->st[0]       = (at[i][0] + 1) * 0.5f;
		corner->st[1]       = (1 - at[i][1]) * 0.5f;
		corner->modulate[0] = corner->modulate[1] = corner->modulate[2] = light;
		corner->modulate[3] = 255;
	}
}

/**
 * @brief Once for each map, after cgame has loaded it (web/modules.c)
 */
void Web_LoadSigns(void)
{
	char         map[MAX_QPATH], text[WEB_SIGNS_FILE];
	char         *at = text;
	float        values[9];
	fileHandle_t file;
	int          length;

	web_signCount = 0;
	COM_StripExtension(COM_SkipPath(cgs.mapname), map, sizeof(map));
	length = trap_FS_FOpenFile(va("signs/%s.txt", map), &file, FS_READ);
	if (!file)
	{
		return;
	}
	if (length <= 0 || length >= sizeof(text))
	{
		trap_FS_FCloseFile(file);
		return;
	}
	trap_FS_Read(text, length, file);
	text[length] = 0;
	trap_FS_FCloseFile(file);

	web_signShader = trap_R_RegisterShader("nostalgia/sign");
	while (web_signShader && web_signCount < WEB_MAX_SIGNS && Web_SignNumbers(&at, values, ARRAY_LEN(values)))
	{
		Web_PlaceSign(&web_signs[web_signCount++], values);
	}
}

/**
 * @brief For each picture, as the scene starts empty. One that no wall between can hide, because the map leaves that wall
 * out from here, is left out too.
 */
void Web_AddSigns(void)
{
	int i;

	for (i = 0; i < web_signCount; i++)
	{
		if (trap_R_inPVS(cg.refdef.vieworg, web_signs[i].origin))
		{
			trap_R_AddPolyToScene(web_signShader, 4, web_signs[i].corners);
		}
	}
}
