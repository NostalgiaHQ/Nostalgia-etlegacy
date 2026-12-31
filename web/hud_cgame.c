/*
 * The game's own HUD and menus, out of the way of the page's.
 *
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This file is part of Nostalgia's fork of ET: Legacy, free software under the GNU General Public License, version 3 or
 * later (COPYING.txt).
 */
/**
 * @file hud_cgame.c
 * @brief Built into cgame. web/hud.c calls Web_HudBefore and Web_HudAfter around each picture cgame draws.
 */

#include "../src/cgame/cg_local.h"
#include "hud.h"

void CG_setClientFlags(void); // cg_main.c

typedef void (*webDraw_t)(hudComponent_t *comp);

static qboolean  web_hidden = qfalse;
static qboolean  web_held   = qfalse;
static qboolean  web_quiet  = qfalse; // the game does not know just now that this is a campaign
static webDraw_t web_draw[MAXHUDS][HUD_COMPONENTS_NUM];
static byte      web_visible[MAXHUDS][HUD_COMPONENTS_NUM];

/**
 * @brief Takes the drawing away from every part of every HUD and keeps it, or gives it back.
 *
 * All of them, and before each picture: the game may change to another HUD inside a frame, and reading a HUD file gives
 * the parts their drawing back. They stay visible, because some of the game's work asks for that.
 */
static void Web_HidePieces(qboolean hide)
{
	int i, k;

	for (i = 0; i < MAXHUDS; i++)
	{
		hudStucture_t *hud = &hudData.huds[i];

		for (k = 0; k < HUD_COMPONENTS_NUM; k++)
		{
			hudComponent_t *comp = hud->components[k];
			int            place = comp ? comp - &hud->compass : -1; // in the HUD itself: the list may be sorted anew

			if (place < 0 || place >= HUD_COMPONENTS_NUM)
			{
				continue;
			}
			if (hide && comp->draw)
			{
				web_draw[i][place]    = comp->draw;
				web_visible[i][place] = comp->visible ? 1 : 0;
				comp->draw            = NULL;
				comp->visible         = qtrue;
			}
			else if (!hide && !comp->draw && web_draw[i][place])
			{
				comp->draw    = web_draw[i][place];
				comp->visible = web_visible[i][place];
			}
		}
	}
}

/**
 * @brief The settings our HUD needs. Only cgame's copies change, so the player's own stay as they are and are saved so.
 */
static void Web_OurSettings(void)
{
	cg_draw2D.integer           = 1; // without it the game looks for no player under the crosshair, and gives no hints
	cg_drawEnvAwareness.integer = 0; // marks of the objectives over the picture
	cg_specHelp.integer         = 0; // the keys for watching
	cg_instanttapout.integer    = 1; // the page asks, before it lets the jump through
	if (cg_drawCrosshair.integer < 0)
	{
		cg_drawCrosshair.integer = 0; // below 0 nobody is looked for under it either
	}
	if (cg_autoAction.integer)
	{
		cg_autoAction.integer = 0; // files written at the end of a map
		CG_setClientFlags();
	}
}

static void Web_TheirSettings(void)
{
	vmCvar_t *changed[] = { &cg_draw2D, &cg_drawEnvAwareness, &cg_specHelp, &cg_instanttapout, &cg_drawCrosshair, &cg_autoAction };
	int      i;

	for (i = 0; i < ARRAY_LEN(changed); i++)
	{
		changed[i]->modificationCount = -1; // read again
		trap_Cvar_Update(changed[i]);
	}
	CG_setClientFlags();
}

/**
 * @brief Closes the screen cgame has open: the limbo panel, or one of its lists
 */
static void Web_CloseScreens(void)
{
	cg.showScores = qfalse;
	if (cgs.eventHandling != CGAME_EVENT_NONE)
	{
		CG_EventHandling(CGAME_EVENT_NONE, qfalse);
	}
	if (trap_Key_GetCatcher() & KEYCATCH_CGAME)
	{
		trap_Key_SetCatcher(trap_Key_GetCatcher() & ~KEYCATCH_CGAME);
	}
}

/**
 * @brief Before cgame draws a picture
 * @param[in] ours the page draws the HUD and the menus
 * @param[in] over the newest snapshot belongs to the end of the match
 */
void Web_HudBefore(int ours, int over)
{
	web_held = qfalse;
	if (cg.demoPlayback)
	{
		ours = 0;
	}
	if (!ours)
	{
		if (web_hidden)
		{
			Web_HidePieces(qfalse);
			Web_TheirSettings();
			web_hidden = qfalse;
		}
		return;
	}
	web_hidden = qtrue;
	Web_HidePieces(qtrue);
	Web_OurSettings();
	Web_CloseScreens();

	// In a campaign the first snapshot of a map opens the team screen, too late to shut it before it is drawn.
	if (!cg.snap && cgs.campaignInfoLoaded)
	{
		web_quiet              = qtrue;
		cgs.campaignInfoLoaded = qfalse;
	}

	// The debriefing asks the server for its numbers, then leaves when a menu of the ui has the keys. It is told so for
	// as long as it runs: no menu is open, and nobody misses a key.
	if (over || (cg.snap && cg.snap->ps.pm_type == PM_INTERMISSION))
	{
		web_held = qtrue;
		trap_Key_SetCatcher(trap_Key_GetCatcher() | KEYCATCH_UI);
	}
}

/**
 * @brief After cgame has drawn a picture: tells the page what is new
 * @param[in] ours
 * @param[in] hears WEB_HEARS_*
 * @param[in] anew  tell everything, changed or not
 */
void Web_HudAfter(int ours, int hears, int anew)
{
	static int due = 0; // asked for all again, and nothing told since

	due |= anew;
	if (web_quiet)
	{
		web_quiet              = qfalse;
		cgs.campaignInfoLoaded = qtrue;
	}
	if (web_held)
	{
		web_held = qfalse;
		trap_Key_SetCatcher(trap_Key_GetCatcher() & ~KEYCATCH_UI);
	}
	if (ours && !cg.demoPlayback)
	{
		Web_CloseScreens(); // what this frame's snapshots opened
	}
	// as in CG_DrawActiveFrame: until then there is nothing but the loading screen
	if (cg.infoScreenText[0] || !cg.snap || (cg.snap->snapFlags & SNAPFLAG_NOT_ACTIVE))
	{
		return;
	}
	if (hears & WEB_HEARS_MAP)
	{
		static qboolean told = qfalse;

		if (!told || due)
		{
			told = qtrue;
			Web_HudMap();
		}
	}
	Web_HudEvents(hears & WEB_HEARS_EVENTS, due); // before the numbers: they name the killer
	if (hears & WEB_HEARS_MARKS)
	{
		Web_HudMarks(due);
	}
	if (hears & WEB_HEARS_HUD)
	{
		Web_HudState(due);
	}
	due = 0;
}
