/*
 * A new size for the picture while a game runs: what cgame works out from it.
 *
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This file is part of Nostalgia's fork of ET: Legacy, free software under the GNU General Public License, version 3 or
 * later (COPYING.txt).
 */
/**
 * @file size_cgame.c
 * @brief Built into cgame. CG_Init works these out once; web/page.c asks for them again.
 */

#include "../src/cgame/cg_local.h"

void Web_SizeCgame(const glconfig_t *config)
{
	const float before = cgs.wideXoffset;
	float       offset;
	int         i, k;

	// as in CG_Init
	cgs.glconfig     = *config;
	cgs.screenXScale = (float)cgs.glconfig.vidWidth / 640.0f;
	cgs.screenYScale = (float)cgs.glconfig.vidHeight / 480.0f;
	cgs.adr43        = cgs.glconfig.windowAspect * RPRATIO43;
	cgs.r43da        = RATIO43 * 1.0f / cgs.glconfig.windowAspect;
	offset           = (cgs.glconfig.windowAspect > RATIO43) ? (640.0f * cgs.adr43 - 640.0f) * 0.5f : 0.0f;
	cgDC.xscale      = cgs.screenXScale;
	cgDC.yscale      = cgs.screenYScale;

	// These move their buttons by wideXoffset from where they are, so they get the difference.
	cgs.wideXoffset = offset - before;
	CG_LimboPanel_Init();
	CG_ChatPanel_Setup();
	cgs.wideXoffset = offset;

	for (i = 0; i < hudData.count; i++)
	{
		hudStucture_t *hud = hudData.list[i];

		if (!hud)
		{
			continue;
		}
		for (k = 0; k < HUD_COMPONENTS_NUM; k++)
		{
			if (hud->components[k])
			{
				hud->components[k]->computed = qfalse;
			}
		}
		hud->computed = qfalse;
		CG_ComputeComponentPositions(hud);
	}
}
