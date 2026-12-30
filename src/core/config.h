// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

#include <cstdint>
#include <string>

#include "core/log.h"

// The ally colours' presets, you, allies and enemies: blue, yellow and red; and for colour blindness, which keeps to the blue-yellow
// axis and lightness that red-green colour blindness still tells apart (a purple would look blue to most of them), blue, light blue
// and orange.
constexpr uint32_t kAllyPresets[2][3] = {{0x0000ff, 0xffff00, 0xff0000}, {0x0048ff, 0x28e0ff, 0xff8800}};

struct Config {
	bool renderEnabled = true;
	bool vsync = true;
	int brightness = 100;
	int movieVolume = 50;
	bool movieMute = false;
	bool largeAddress = true;
	bool fakeModeChange = true;

	bool windowed = false;
	bool trapMouse = true;
	int monitor = 0;
	int windowClientW = 0;
	int windowClientH = 0;
	int resolutionW = 0;
	int resolutionH = 0;
	int resolutionScreenW = 0;
	int resolutionScreenH = 0;
	// The window's size and the screen it was chosen on: resolutionW/H is the full screen's.
	int windowW = 0;
	int windowH = 0;
	int windowScreenW = 0;
	int windowScreenH = 0;
	bool extendedView = false;
	int fpsLimit = 0;
	int imageScaling = 0;
	bool showPerf = false;
	bool showNet = false;
	int panelX = 1000;
	int panelY = 0;
	bool panelCompact = true;
	int panelOpacity = 90;
	// [Perf]: what the performance panel shows (its graphs and its rows), the time its graphs and numbers cover (s), its size (%), how
	// often its numbers change (ms) and how long a capture of frame times lasts (s).
	bool perfGraphFrame = true, perfGraphCpu = false, perfGraphGpu = false, perfGraphMemory = false, perfGraphPing = true;
	bool perfShowLows = true, perfShowCpu = true, perfShowGpu = true, perfShowMemory = true, perfShowSim = true;
	int perfWindow = 30;
	int perfScale = 100;
	int perfRefresh = 500;
	int perfCapture = 30;
	// Where the chat sits, in thousandths of the screen: its left edge and its bottom edge. -1 is the default place.
	int chatX = -1;
	int chatY = -1;
	bool dpiAware = true;

	bool muteInBackground = true;
	bool modernAudio = true;
	bool fixVoices = true;
	bool onlineAlerts = true;
	// [Sound] AlertVolume: how loud the online alerts are (the horn, the chat's and the rooms' tones), 1 to 100.
	int alertVolume = 50;
	// [Sound] VoiceVolume: how loud the players of the voice chat are, 0 (not heard) to 100.
	int voiceVolume = 50;
	// [Sound] VoiceMode: 0 no voice chat, 1 the microphone is on while its key is held, 2 whenever the player talks. VoiceSensitivity: for the
	// last one, 0 (only when loud) to 100 (with any sound).
	int voiceMode = 1;
	int voiceSensitivity = 65;
	// [Sound] VoiceEnemies: in a match the player also talks with the enemies who have it on too.
	bool voiceEnemies = false;

	float scrollSpeed = 1.0f;
	bool autosave = true;
	int autosaveMinutes = 10;
	bool autosaveOnExit = false;
	int autosaveSlots = 3;
	bool crashFix = true;
	int healthBarOwners = 0;
	bool healthBarHeroesOnly = false;
	// [Game] AllyColors: on this PC, the player blue, allies yellow and enemies red in the game (game/allycolors.h).
	bool allyColors = false;
	// [Game] AllyPalette: 0 classic, 1 for colour blindness, 2 the player's own; AllySelf, AllyAllies, AllyEnemies: the colours (0xRRGGBB).
	int allyPalette = 0;
	uint32_t allyRgb[3] = {0x0000ff, 0xffff00, 0xff0000};
	// [Game] Theme: the theme of the interface this player chose, "<package id>/<theme id>" (mods/themes.h); empty is the default look. Per player, not per
	// content profile, and never sent to other players.
	std::string theme;
	bool pauseInBackground = false;
	// [Game] RespawnTimers: the time until the item sites seen have their item back (game/respawnsites.h).
	bool respawnTimers = true;
	// [Map] ZoomExtras: the icons of the groups 6 to 0 on the bar (game/quickicons.h).
	bool zoomExtras = true;
	// [Map] ZoomSpeed: how far each step of the wheel takes the camera (game/worldzoom.h), in percent (50 to 200).
	int zoomSpeed = 100;
	// [Map] OwnerOutlines: from afar, the outline of each settlement and army in its player's colour.
	bool ownerOutlines = true;
	// [Map] Minimap: the whole map, small, in the corner of the view (game/minimap.h).
	bool minimap = true;
	// [Map] MinimapSize, MinimapX and MinimapY: which of its sizes it has and its place (MinimapSpot).
	int minimapSize = 0, minimapX = 10000, minimapY = 10000;
	// [Map] LiveMap: with the classic way of playing, the strategic map is the match itself drawn whole, not the game's own picture.
	bool liveMap = true;
	// [Map] MinimapRoutes: the supply routes and the route of what is selected show on the minimap too.
	bool minimapRoutes = true;
	// [Map] UnitRoutes: the route of what is selected (kUnitRoutesWhole and the others of game/unitroutes.h).
	int unitRoutes = 0;

	bool modOverrides = true;
	// [Mods] LayerIndex: an open asks the scan of each mounted pack's folder before it asks the disk (mods/layerindex.h). 0 goes back to asking the disk.
	bool layerIndex = true;
	// [Mods] LoadNeeded: a match reads the classes and scripts of the packs whose civilizations it plays, not those of every pack (mods/needplan.h). 0 reads them all
	// and leaves the draw of the Random civilizations where the game has it.
	bool loadNeeded = true;
	// [Mods] AutoRuleset: an adventure or a conquest plays the ruleset of its pack (the game's own if it has none), a saved game or a replay the one it was saved with, and
	// what the player had mounted comes back after (mods/rulesetauto.h). 0 leaves them with whatever the last room mounted.
	bool autoRuleset = true;
	// [Mods] MultiTail=1: every package's rle.mmp.tail is served by the DLL from a window of its own after the game's rle.mmp, so several can be on at once (mods/rletail.h,
	// docs/plans/multi-rle-tail.md). Off until it has been tried in a game.
	bool multiTail = false;
	// imperivm-mod.ini still has [Mods] ConstHotReload or FullHotReload: they are ignored (the switch without restart has no flag), and logged once.
	bool hotReloadKeysFound = false;

	LogLevel logLevel = kLogInfo;
	bool logFiles = false;
	bool rejoinTrace = false;
	// [Debug] MemoryTrace=1: walk the heaps at every step of a game and follow the large blocks (see game/memcensus.h). Slows the loads; for finding leaks.
	bool memoryTrace = false;
	std::string dumpFiles;
	std::string dumpAtStartup;

	int masterVolume = 100;
	int natureVolume = -1;
	int conversationVolume = 50;
	std::string outputDevice;
	// [Sound] Microphone: the voice chat's; empty, the default one of Windows.
	std::string microphone;

	// [League]: the server's address (empty: the public one) and the account linked to this computer. The token is kept encrypted
	// for this Windows user; here it is plain. Only the league client touches these, under its own lock.
	std::string leagueUrl;
	std::string leagueToken, leagueSteamId, leagueName;
	// [Tables]: how the player left the columns of each (core/tablelayout.h); empty while they are as they come.
	std::string tableRooms, tableClans, tableCups, tableLeague, tableMembers, tableBoard;
	// [League] OfferLink: Ranked and Tournaments offer to link the account until the player says "Not now".
	bool leagueOfferLink = true;
	// [League] ChatBadges: the league badge after each name in the chat; MatchFoundSound: the horn when a ranked match is found or a cup
	// match is ready; AlertFront: the game's window brought to the front then, and when a room's countdown starts (core/playeralert.h).
	bool chatBadges = true;
	bool matchFoundSound = true;
	bool alertFront = true;
};

const Config &GetConfig();
// The size saved for full screen or for a window, and the screen it was chosen on; 0 when none was.
struct SavedSize {
	int w = 0, h = 0, screenW = 0, screenH = 0;
};
SavedSize ConfigSavedSize(const Config &c, bool windowed);
void ConfigSetSavedSize(Config &c, bool windowed, const SavedSize &s);
Config &MutableConfig();
void SaveConfig();
// The player chose a way of playing (ControlsModern) on the screen shown once, or closed it: [Controls] WayAsked of imperivm-mod.ini.
bool ConfigWayAsked();
void ConfigSetWayAsked();
void SaveWindowClient(int width, int height);
void LoadConfig();
// Writes only the league account ([League] Token, SteamId and Name), or removes it when the token is empty.
void SaveLeagueAccount();
// Writes only [Game] HealthBarOwners, which the health bars key changes during a match.
void SaveHealthBarOwners();
// Writes only [League] OfferLink.
void SaveLeagueOffer();
