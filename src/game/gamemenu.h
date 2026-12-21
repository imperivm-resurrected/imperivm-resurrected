// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>

void InstallGameMenuHooks(bool knownExe);

void *GameMenuVisible();
void *EndMenuVisible();
void *StatisticsOpen();
void SetCoveredStatistics(void *dlg);
struct StatisticsPaintArea {
	void *dialog = nullptr;
	int left = 0, top = 0, right = 0, bottom = 0;
};
StatisticsPaintArea CoveredStatistics();
// A dialog of the game the mod draws its own window in place of: its frames and ornaments are no longer drawn, and its buttons and texts
// neither unless `keepControls` (the end menu's are read by whether they are seen). NativeButtonClick still clicks what is hidden.
void HideNativeDialog(void *dlg, bool keepControls);
void *ConfirmOpen();
std::string ConfirmText();

struct NativeButtonState {
	bool exists = false, visible = false, enabled = false;
};
NativeButtonState NativeButton(void *dlg, int id);
void NativeButtonClick(void *dlg, int id);
// A hidden button is neither drawn nor pressed by the game, and NativeButtonClick still clicks it.
void NativeButtonSetVisible(void *dlg, int id, bool visible);
bool NativeWindowVisible(void *window);
// Hides the dialog's child `id` of any of the kinds the menus use (text, button, picture button) if it is shown; true when it hid one.
bool NativeHideChild(void *dlg, int id);
void ToggleGameMenu();
void EndMenuLoadGame(void *dlg);
bool GameHasSeveralHumans();

// Empty when the control is missing or hidden.
std::string NativeText(void *dlg, int id);

int StatisticsPlayerCount(void *dlg);
int StatisticsPlayerIndex(void *dlg, int row);
