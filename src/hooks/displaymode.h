// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

#include <windows.h>

#include <string>
#include <vector>

bool InstallDisplayModeHooks(bool knownExe);

bool DisplayFakeMode(int w, int h, DWORD bpp, bool testOnly);

void DisplayAttachWindow(HWND hwnd);
// The game's main window once attached; null before.
HWND DisplayGameWindow();
// The hotspot in logical game pixels, while the foreground game's picture is directly under the mouse.
bool DisplayGameCursor(int &x, int &y);
// The same hotspot in the window's own client pixels, as a mouse message of the window carries it.
bool DisplayGameCursorClient(int &x, int &y);

void DisplayGetLogicalSize(HWND hwnd, int &w, int &h);

BOOL DisplayRealClientRect(HWND hwnd, RECT *rc);

void DisplayApplySettings(bool windowModeChanged);
void DisplaySetResizeHandler(bool (*apply)(int width, int height));
void DisplayHoldResize(bool hold);
void DisplaySetWindowCursorCheck(bool (*active)());
void DisplayRefreshWindowCursor();

typedef LRESULT (*DisplayWindowHandler)(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

void DisplaySetWindowHandler(DisplayWindowHandler handler);

LRESULT DisplayForwardMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

bool DisplayIsWindowed();
// Steam's overlay opened or closed over the game: while it is open the game does not hold the cursor.
void DisplaySetSteamOverlay(bool open);
bool DisplaySteamOverlayOpen();

std::vector<std::string> DisplayMonitorLabels();
// Where each of them stands on the desktop, in the same order.
std::vector<RECT> DisplayMonitorRects();

void DisplayTargetSize(int &w, int &h);

void DisplayRestoreMonitor();

bool DisplayMonitorHasMode(int w, int h);

// For these, a negative monitor is the one chosen in the settings.
std::vector<POINT> DisplayExtendedSizes(int monitor = -1);

std::vector<POINT> DisplayWindowsSizes(int monitor = -1);

void DisplayMonitorSize(int monitor, int &w, int &h);

// The largest inner size a window has in the monitor's work area.
void DisplayWindowArea(int monitor, int &w, int &h);

bool DisplayModeAllowed(int w, int h);

bool DisplayFakesModeChange();
