/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file entry.c
 * @brief Stands in front of the game's entry point, so that no line of the game itself changes: bots/bots.cmake gives
 * the game's own vmMain the name G_vmMain. The bots and the admins (admins/relay.c) hang on it.
 */
#include "../../admins/relay.h"
#include "bots.h"

extern intptr_t G_vmMain(intptr_t command, intptr_t arg0, intptr_t arg1, intptr_t arg2, intptr_t arg3, intptr_t arg4, intptr_t arg5, intptr_t arg6);

Q_EXPORT intptr_t vmMain(intptr_t command, intptr_t arg0, intptr_t arg1, intptr_t arg2, intptr_t arg3, intptr_t arg4, intptr_t arg5, intptr_t arg6)
{
	intptr_t result;

	if (command == GAME_RUN_FRAME)
	{
		Bots_Frame((int)arg0);
		Tally_Frame((int)arg0);
	}
	else if (command == GAME_SHUTDOWN)
	{
		Bots_Shutdown();
	}
	else if (command == GAME_CLIENT_DISCONNECT)
	{
		Bots_ClientGone((int)arg0);
		Relay_Leave((int)arg0);
	}
	else if (command == GAME_CLIENT_COMMAND && Relay_Command((int)arg0))
	{
		return 0;
	}
	else if (command == GAME_CONSOLE_COMMAND && Relay_Console())
	{
		return qtrue;
	}

	result = G_vmMain(command, arg0, arg1, arg2, arg3, arg4, arg5, arg6);

	if (command == GAME_CLIENT_COMMAND)
	{
		Bots_Command((int)arg0);
	}
	if (command == GAME_INIT)
	{
		Bots_Init();
		Tally_Init();
		Relay_Init();
	}
	else if (command == GAME_CLIENT_CONNECT && !result) // a result is the reason for turning the player away
	{
		Bots_ClientConnected((int)arg0, arg2 && Roster_Wanted() > 0 ? qtrue : qfalse);
		Relay_Player((int)arg0);
	}
	else if (command == GAME_CLIENT_USERINFO_CHANGED)
	{
		Relay_Player((int)arg0);
	}
	else if (command == GAME_CLIENT_BEGIN)
	{
		Relay_Begin((int)arg0);
	}
	return result;
}
