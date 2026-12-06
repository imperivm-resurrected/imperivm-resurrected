// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <functional>
#include <string>
#include <vector>

bool ScaleBmpToCover(const std::vector<unsigned char> &src, int w, int h, std::vector<unsigned char> &out);

bool ExtendBarBmp(const std::vector<unsigned char> &src, int w, std::vector<unsigned char> &out);

bool WidenBarRects(std::string &ini, int from, int to);

bool MenuLayoutIsFixed(const std::string &mainMenu, const std::string &tmpl);

// The files of the game's main menu screen: its layout (mainmenu*.ini), the background shared by the menus (menuback*.ini) and the pictures it and a
// patch can point at (MenuBackground*, Logo*, Menu_16_9, Menu_4_3 .bmp, in CurrentLang\, Local\<language>\ and the menu pictures' folder ui\menu\). The
// mod draws its own main menu over that screen, so they are always the game's: a content pack's copy, or its patch (mods/patchwalk.h), would add
// its own panels (tips, logos, credits) and background under it. Any spelling of the path. The buttons and frames of ui\menu\ are not here.
bool IsMenuShellFile(const std::string &path);

bool FitFullFrameImages(std::string &ini, const std::function<std::string(const std::string &image)> &fit);
