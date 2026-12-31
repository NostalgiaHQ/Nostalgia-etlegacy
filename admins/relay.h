/*
 * Nostalgia: a server's admins, for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file relay.h
 * @brief What bots/game/entry.c, which stands in front of the game's entry point, calls of admins/relay.c.
 */
#ifndef ADMINS_RELAY_H
#define ADMINS_RELAY_H

#include "../src/game/g_local.h"

void Relay_Init(void);
void Relay_Player(int clientNum);      ///< joined, or changed what their game says of them
void Relay_Begin(int clientNum);       ///< is in the game, also on each new map
void Relay_Leave(int clientNum);
qboolean Relay_Command(int clientNum); ///< whether the command a player sent is the admins'
qboolean Relay_Console(void);          ///< whether the command on the server's console is one of the program's

#endif // ADMINS_RELAY_H
