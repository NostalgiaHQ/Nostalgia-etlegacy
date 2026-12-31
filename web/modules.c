/*
 * The game's two client modules, cgame and ui, linked into the program.
 *
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This file is part of Nostalgia's fork of ET: Legacy, free software under the GNU General Public License, version 3 or
 * later (COPYING.txt).
 */
/**
 * @file modules.c
 * @brief A desktop loads each module as a library, anew for each map, so its variables start clean. Here they are put
 * back to their first values instead. Each module has names of its own (misc/web-names.sh).
 */

#include "../src/qcommon/q_shared.h"
#include "../src/qcommon/qcommon.h"
#include "../src/cgame/cg_public.h"

typedef intptr_t (QDECL *syscall_t)(intptr_t arg, ...);

typedef struct
{
	const char *name;
	void (*dllEntry)(syscall_t syscall);
	VM_EntryPoint_t entry;
	char *data, *dataEnd; // the variables with a first value
	char *bss, *bssEnd;   // those that start as 0
	char *first;          // the first values, kept from before the module ran
} module_t;

#define MODULE(name) \
	extern intptr_t name ## __vmMain(intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t, intptr_t); \
	extern void name ## __dllEntry(syscall_t syscall); \
	extern int name ## _begin_data[], name ## _begin_bss[], name ## _end_data[], name ## _end_bss[]; \
	static intptr_t name ## _Entry(int command, intptr_t a0, intptr_t a1, intptr_t a2, intptr_t a3, intptr_t a4, intptr_t a5, intptr_t a6, intptr_t a7, \
	                               intptr_t a8, intptr_t a9, intptr_t a10, intptr_t a11, intptr_t a12, intptr_t a13, intptr_t a14, intptr_t a15) \
	{ \
		return name ## __vmMain(command, a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11); \
	}

MODULE(cgame)
MODULE(ui)

// The page's HUD has work around each picture of cgame's (web/hud.c).
void Web_HudNewGame(int lastCommand);
void Web_HudBegin(void);
void Web_HudEnd(void);
void Web_LoadSigns(void); // web/signs.c

static intptr_t cgame_Watched(int command, intptr_t a0, intptr_t a1, intptr_t a2, intptr_t a3, intptr_t a4, intptr_t a5, intptr_t a6, intptr_t a7,
                              intptr_t a8, intptr_t a9, intptr_t a10, intptr_t a11, intptr_t a12, intptr_t a13, intptr_t a14, intptr_t a15)
{
	intptr_t result;

	if (command == CG_DRAW_ACTIVE_FRAME)
	{
		Web_HudBegin();
	}
	result = cgame_Entry(command, a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15);
	if (command == CG_DRAW_ACTIVE_FRAME)
	{
		Web_HudEnd();
	}
	else if (command == CG_INIT)
	{
		Web_LoadSigns();
		Web_HudNewGame((int)a1);
	}
	return result;
}

#define ENTRY(name, entry) { # name, name ## __dllEntry, entry, (char *)name ## _begin_data, (char *)name ## _end_data, (char *)name ## _begin_bss, (char *)name ## _end_bss, NULL }

static module_t modules[] = { ENTRY(cgame, cgame_Watched), ENTRY(ui, ui_Entry) };

/**
 * @brief Loads a linked-in module as if from its file
 * @return NULL when there is no such module
 */
VM_EntryPoint_t Web_LoadModule(const char *name, syscall_t syscall)
{
	size_t i;

	for (i = 0; i < ARRAY_LEN(modules); i++)
	{
		module_t *m   = &modules[i];
		size_t   size = m->dataEnd - m->data;

		if (Q_stricmp(name, m->name))
		{
			continue;
		}
		if (m->first)
		{
			Com_Memcpy(m->data, m->first, size);
			Com_Memset(m->bss, 0, m->bssEnd - m->bss);
		}
		else if ((m->first = Com_Allocate(size)))
		{
			Com_Memcpy(m->first, m->data, size);
		}
		m->dllEntry(syscall);
		return m->entry;
	}
	return NULL;
}
