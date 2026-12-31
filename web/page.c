/*
 * What the page around the canvas and the game tell each other.
 *
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This file is part of Nostalgia's fork of ET: Legacy, free software under the GNU General Public License, version 3 or
 * later (COPYING.txt).
 */
/**
 * @file page.c
 * @brief The page gives the game its keys, mouse and commands, and hears how the game is doing.
 *
 * The page may set these on Module:
 *   netSend(bytes), netRecv(heap, at, max)   carry the packets (src/qcommon/net_ip.c)
 *   nextCommand()                            the next console command, or nothing
 *   onState(state, ping, screen, message)    when one of them changes: connstate_t, the ping, WEB_SCREEN_* below, and
 *                                            why the last game ended
 *   onStop(error)                            the game has ended for good; error is null after a plain quit
 * What a HUD of the page's own needs is in hud.c.
 */

#include <emscripten.h>
#include <SDL.h>

#include "../src/client/client.h"

#define WEB_COMMANDS_PER_FRAME 64

// What is over the game, and how the player is. The page needs it for the mouse, and for what it shows itself. While the
// page draws the HUD (Web_OwnHud in hud.c) the first two stay away during a match: the game's screens are shut before
// anybody sees them.
#define WEB_SCREEN_CGAME        1  // the team screen, the debriefing: they take the mouse
#define WEB_SCREEN_MENU         2  // one of the game's menus, or a line to type in
#define WEB_SCREEN_CONSOLE      4
#define WEB_SCREEN_DEAD         8
#define WEB_SCREEN_INTERMISSION 16
#define WEB_SCREEN_FOLLOWING    32 // looking through another player's eyes

// Copies the page's next console command to `text` and returns its length, or 0 when none waits.
EM_JS(int, Web_GetCommand, (char *text, int max), {
	if (!Module.nextCommand) return 0;
	var command = Module.nextCommand();
	if (!command) return 0;
	var bytes = new TextEncoder().encode(command);
	if (bytes.length >= max) return 0;
	HEAPU8.set(bytes, text);
	HEAPU8[text + bytes.length] = 0;
	return bytes.length;
});

// The game's text at this place, for what is told to the page: only JavaScript calls it. The game writes UTF-8, but its own
// maps, and names from older games, are in Latin-1.
EM_JS(int, Web_Text, (const char *text), {
	var end = text;
	var plain = true;
	while (HEAPU8[end]) if (HEAPU8[end++] > 127) plain = false;
	var bytes = HEAPU8.slice(text, end);
	if (!plain) {
		try { return new TextDecoder("utf-8", { fatal: true }).decode(bytes); } catch (e) {}
	}
	return new TextDecoder("windows-1252").decode(bytes);
});

EM_JS(void, Web_TellState, (int state, int ping, int screen, const char *message), {
	if (Module.onState) Module.onState(state, ping, screen, Web_Text(message));
});

EM_JS(void, Web_TellStop, (const char *error), {
	if (Module.onStop) Module.onStop(error ? Web_Text(error) : null);
});

// Leaves every function the game is in, back to the browser. Emscripten takes this value as no error.
EM_JS(void, Web_Unwind, (void), {
	throw "unwind";
});

static qboolean web_stopped = qfalse;

/**
 * @brief Ends the game for good and tells the page why. Never returns.
 * @param[in] error NULL after a plain quit
 */
void __attribute__((noreturn)) Web_Stop(const char *error)
{
	web_stopped = qtrue;
	emscripten_cancel_main_loop();
	Web_TellStop(error);
	Web_Unwind();
	__builtin_unreachable();
}

static int Web_Screen(void)
{
	int screen = 0;

	if (cls.keyCatchers & KEYCATCH_CGAME)
	{
		screen |= WEB_SCREEN_CGAME;
	}
	if (cls.keyCatchers & KEYCATCH_UI)
	{
		screen |= WEB_SCREEN_MENU;
	}
	if (cls.keyCatchers & KEYCATCH_CONSOLE)
	{
		screen |= WEB_SCREEN_CONSOLE;
	}
	if (cls.state == CA_ACTIVE && cl.snap.valid)
	{
		if (cl.snap.ps.stats[STAT_HEALTH] <= 0)
		{
			screen |= WEB_SCREEN_DEAD;
		}
		if (cl.snap.ps.pm_type == PM_INTERMISSION)
		{
			screen |= WEB_SCREEN_INTERMISSION;
		}
		if (cl.snap.ps.pm_flags & PMF_FOLLOW)
		{
			screen |= WEB_SCREEN_FOLLOWING;
		}
	}
	return screen;
}

/**
 * @brief One frame of the game, called by the browser
 */
void Web_Frame(void)
{
	static int lastState = -1, lastPing = -1, lastScreen = -1;
	char       text[MAX_STRING_CHARS];
	int        i, ping, screen;

	for (i = 0; i < WEB_COMMANDS_PER_FRAME && Web_GetCommand(text, sizeof(text)) > 0; i++)
	{
		Cbuf_AddText(text);
		Cbuf_AddText("\n");
	}

	Com_Frame();

	ping   = cls.state == CA_ACTIVE ? cl.snap.ping : 0;
	screen = Web_Screen();
	if (cls.state != lastState || ping != lastPing || screen != lastScreen)
	{
		lastState  = cls.state;
		lastPing   = ping;
		lastScreen = screen;
		Web_TellState(lastState, lastPing, lastScreen, Cvar_VariableString("com_errorMessage"));
	}
}

/**
 * @brief A key or a mouse button, by the game's own number (keycodes.h)
 */
EMSCRIPTEN_KEEPALIVE void Web_Key(int key, int down)
{
	if (key > 0 && !web_stopped)
	{
		Com_QueueEvent(0, SE_KEY, key, down ? qtrue : qfalse, 0, NULL);
	}
}

/**
 * @brief A typed letter
 */
EMSCRIPTEN_KEEPALIVE void Web_Char(int letter)
{
	if (letter > 0 && !web_stopped)
	{
		Com_QueueEvent(0, SE_CHAR, letter, 0, 0, NULL);
	}
}

/**
 * @brief The mouse moved this far. The game's own sensitivity applies.
 */
EMSCRIPTEN_KEEPALIVE void Web_Mouse(int dx, int dy)
{
	if (!web_stopped)
	{
		Com_QueueEvent(0, SE_MOUSE, dx, dy, 0, NULL);
	}
}

/**
 * @brief Puts the cursor of the open screen here, from 0 to 1 across and down the picture
 */
EMSCRIPTEN_KEEPALIVE void Web_Cursor(float across, float down)
{
	vm_t  *vm;
	int   event;
	float width = SCREEN_WIDTH;

	if (web_stopped)
	{
		return;
	}
	if ((cls.keyCatchers & KEYCATCH_UI) && uivm)
	{
		vm    = uivm;
		event = UI_MOUSE_EVENT;
	}
	else if ((cls.keyCatchers & KEYCATCH_CGAME) && cgvm)
	{
		vm    = cgvm;
		event = CG_MOUSE_EVENT;
	}
	else
	{
		return;
	}
	// the screens are 480 high, and as wide as the picture's shape makes them
	if (cls.glconfig.vidWidth * SCREEN_HEIGHT > cls.glconfig.vidHeight * SCREEN_WIDTH)
	{
		width = (float)SCREEN_HEIGHT * cls.glconfig.vidWidth / cls.glconfig.vidHeight;
	}
	// they take steps only: to the corner first, where the edge stops the cursor, then to its place
	VM_Call(vm, event, -10000, -10000);
	VM_Call(vm, event, (int)(across * width), (int)(down * SCREEN_HEIGHT));
}

extern glconfig_t glConfig; // the renderer's own
extern vm_t       *currentVM;
void R_InitFBO(void);
void R_ShutdownFBO(void);
void Web_SizeCgame(const glconfig_t *config);
void Web_SizeUi(const glconfig_t *config);

/**
 * @brief Gives the picture a new size, in pixels. The canvas gets it too; how large it is on the page is up to its style.
 */
EMSCRIPTEN_KEEPALIVE void Web_Resize(int width, int height)
{
	vm_t *before = currentVM;

	if (web_stopped || width < 320 || height < 200)
	{
		return;
	}
	Cvar_Set("r_customwidth", va("%d", width)); // for the next start of the renderer
	Cvar_Set("r_customheight", va("%d", height));
	if (!cls.rendererStarted || (glConfig.vidWidth == width && glConfig.vidHeight == height))
	{
		return;
	}
	if (SDL_GL_GetCurrentWindow())
	{
		SDL_SetWindowSize(SDL_GL_GetCurrentWindow(), width, height); // it would put the old size back
	}
	glConfig.vidWidth     = glConfig.windowWidth = width;
	glConfig.vidHeight    = glConfig.windowHeight = height;
	glConfig.windowAspect = (float)width / (float)height;
	cls.glconfig          = glConfig;
	R_ShutdownFBO(); // what the renderer draws in before it goes on the canvas
	R_InitFBO();
	if (cgvm)
	{
		currentVM = cgvm;
		Web_SizeCgame(&glConfig);
	}
	if (uivm)
	{
		currentVM = uivm;
		Web_SizeUi(&glConfig);
		Cbuf_AddText("ui_load\n"); // the menus are laid out while they are read
	}
	currentVM = before;
}

/**
 * @brief Where the player stands (0 to 2) and looks (3 up and down, 4 around): for the page's own checks
 */
EMSCRIPTEN_KEEPALIVE float Web_View(int which)
{
	if (which < 0 || which > 4)
	{
		return 0;
	}
	return which < 3 ? cl.snap.ps.origin[which] : cl.viewangles[which - 3];
}
