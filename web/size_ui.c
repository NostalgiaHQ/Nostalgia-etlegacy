/*
 * A new size for the picture while a game runs: what the menus work out from it.
 *
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This file is part of Nostalgia's fork of ET: Legacy, free software under the GNU General Public License, version 3 or
 * later (COPYING.txt).
 */
/**
 * @file size_ui.c
 * @brief Built into ui. UI_Init works these out once; web/page.c asks for them again, then has the menus read anew.
 */

#include "../src/ui/ui_local.h"

void Web_SizeUi(const glconfig_t *config)
{
	displayContextDef_t *dc = &uiInfo.uiDC;

	// as in UI_Init
	dc->glconfig = *config;
	dc->yscale   = dc->glconfig.vidHeight * (1.0f / 480.0f);
	dc->xscale   = dc->glconfig.vidWidth * (1.0f / 640.0f);
	dc->bias     = 0;
	if (dc->glconfig.vidWidth * SCREEN_HEIGHT > dc->glconfig.vidHeight * SCREEN_WIDTH)
	{
		dc->bias = 0.5f * (dc->glconfig.vidWidth - (dc->glconfig.vidHeight * (640.0f / 480.0f)));
	}
}
