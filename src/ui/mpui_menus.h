// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#define NOMINMAX
#include <windows.h>

#include <cstdint>
#include <string>

// The menu of the right button in the multiplayer screens (ui/contextmenu.h): what each thing under the mouse offers. Under g_lock.
namespace mpui_impl {

// What the menu is about: a player, a clan, or a room of the list by its id.
struct MenuSubject {
	enum Kind { None, Player, Clan, Room } kind = None;
	uint64_t id = 0;
	int clan = 0;
	std::string name;
};

// The right button let go at a point of the window; false when nothing there has a menu.
bool MenuOpenAt(POINT at);
// The room is chosen in the list, which shows it whatever it was filtered by; false when it is gone.
bool MenuShowRoom(uint64_t id);
// One of its lines, and the keyboard while it is open.
void MenuPick(int line);
void MenuKey(WPARAM key);
// A table has another order: the rooms choose their first one again and the lists go back to their top.
void TableOrdered(int table);

}
