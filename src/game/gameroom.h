// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "game/bonuses.h"
#include "mods/modoptions.h"

const unsigned kSiteCaves = 0x2;
const unsigned kSiteRuins = 0x10;
const unsigned kSiteStrongholds = 0x80;
const unsigned kSiteItems = 0x200;
const unsigned kSiteMask = kSiteCaves | kSiteRuins | kSiteStrongholds | kSiteItems;

const unsigned kRuleBlindPick = 0x10000;
const unsigned kRuleLockDiplomacy = 0x40000;
const unsigned kRuleCheats = 0x8000000;
// The respawn timers of the map are not allowed (game/respawnsites.h); without it, as in rooms of older builds, they are.
const unsigned kRuleNoTimers = 0x40000000;
// Nobody can change the game speed during the game (game/options.h); without it, as in rooms of older builds, everybody can.
const unsigned kRuleFixedSpeed = 0x80000000u;
const unsigned kRuleBaseMask = kRuleBlindPick | kRuleFreeAttach | kRuleLockDiplomacy | kRuleCheats | kRuleNoTimers | kRuleFixedSpeed;
unsigned GameRuleMask();
#define kRuleMask (GameRuleMask())

struct GameRoomSlot {
	bool used = false;
	bool local = false;
	// On the host, the connection occupying this seat. Zero for local, AI and joining players.
	uint64_t session = 0;
	std::string name;
	int type = 0;
	int color = 0;
	bool ready = false;
	int team = 0xff;
	int race = 0;
	int bonus = 0;
	std::vector<std::string> raceNames;
	std::vector<std::string> nameItems;
	int nameSel = -1;
	bool aiAllowed = true;
	bool exists = true;
	bool joining = false;
	int fixedRace = -1;
	// A player of a preset map that nobody can take: the scenario plays it, with its fixed civilization.
	bool scenario = false;
	// That player's colour in the map (0xRRGGBB), 0 when unknown.
	uint32_t scenarioColor = 0;
};

struct GameRoomOption {
	int id = 0;
	std::string label;
	bool checkbox = false;
	bool value = false;
	std::vector<std::string> items;
	std::vector<char> itemDisabled;
	// The league's id behind each item of the map type and size lists (core/leaguemaps.h), empty where there is none.
	std::vector<std::string> keys;
	int sel = -1;
};

// After the label of a list in GameRoomSnapshot::optionsText, the line with the game's key of the choice (mods/lang.h): the host's
// text is in its language, the key is shown in each player's.
inline constexpr char kOptionKeySuffix[] = " (key)";
// The key of a mod's option is its id after this.
inline constexpr char kModOptionKeyPrefix[] = "mod:";

struct GameRoomSnapshot {
	bool active = false;
	uint64_t roomEpoch = 0;
	bool host = false;
	bool online = false;
	bool busy = false;
	bool randomMap = false;
	unsigned siteFlags = 0;
	unsigned rules = 0;
	int localSlot = 0;
	// Values of GameRoomSlot::team: 0 is no team, 1..teamChoices-1 are the teams.
	int teamChoices = 5;
	GameRoomSlot slots[8];
	std::vector<GameRoomOption> options;
	uint32_t colors[12] = {};
	std::string optionsText;
	std::string scenario;
	bool scenarioMissing = false;
	std::string mode;
	// The Steam room's name (lobby data "name"); in a local network game, the name the host announces to the LAN browsers.
	// Empty for a guest of a local network game and in a game without network.
	std::string roomName;
	bool picker = false;
	std::vector<std::string> pickerItems;
	std::string pickerDescription;
	std::vector<std::string> pickerPaths;
	// The last scenario offered to the selector that the game refused (not for multiplayer, or unreadable): its path.
	std::string pickerRefused;
	std::vector<BonusDef> bonuses;
	// The game's speed in the room's options (+0x5c, from the profile's gamespeed): the match's pace, kRoomSpeedMin to kRoomSpeedMax
	// (1000 is real time), or -1 for the game's normal one, normalSpeed (GamePlay/NormalSpeed, 1400 in the game's own data).
	int gameSpeed = -1;
	int normalSpeed = 1400;
	// GameRoomLockOptions holds the room.
	bool optionsLocked = false;
};

void GameRoomInstall(bool knownExe);
void GameRoomTick();
GameRoomSnapshot GameRoomGet();
bool GameRoomActive();
// The game's room dialog (CVXUIMultiplayerGame) while it exists; game thread.
void *GameRoomDialog();
// GamePlay/NormalSpeed of the game's data (1400 in the game's own): the pace of a game left at its normal speed.
int GameRoomNormalSpeed();
std::string GameRoomTakeReplacedScenario();

// The host changed the room's civilization sets: from now on, sending a slot back to Random is told.
void GameRoomCivSetsEdited();
void GameRoomSetRace(int slot, int index);
void GameRoomSetSlotItem(int slot, int index);
void GameRoomSetSlotType(int slot, int type);
void GameRoomKick(int slot);
// Game thread only. Checks the current room, connection and ready flag immediately before removal.
bool GameRoomKickUnreadyNow(uint64_t roomEpoch, uint64_t session);
void GameRoomPlayerLeft(const std::string &name);
void GameRoomSetSiteFlags(unsigned bits);
void GameRoomSetRules(unsigned bits);
// The speed the room's game is played at, for every player: -1 the game's normal speed, or the pace, kRoomSpeedMin to kRoomSpeedMax (the
// options' slider goes over the same); kRoomSpeedProfile leaves the host's own (the profile's game speed, as the game takes it).
constexpr int kRoomSpeedProfile = -2;
constexpr int kRoomSpeedMin = 700, kRoomSpeedMax = 3000;
void GameRoomSetSpeed(int value);
int GameRoomSpeed();
// A ranked or cup room, host or guest, until it closes: the player's own options for normal games are kept aside. Nothing of the room
// is written to imperivm-mod.ini or read from it, and the profile's last room (player.ini), which the game overwrites when the game
// starts or the player leaves, is put back and saved when the room closes.
void GameRoomKeepPlayerPrefs();
// The host of a ranked or cup room, until it closes (GameRoomKeepPlayerPrefs included): every time the room's options are applied
// they carry these rules (kRuleMask) and removed sites (kSiteMask), and the normal game speed. GameRoomSetRules and
// GameRoomSetSiteFlags change nothing meanwhile.
void GameRoomLockOptions(unsigned rules, unsigned sites, int speed = -1);
int GameRoomLoadSetting(const char *key, int def);
void GameRoomSaveSetting(const char *key, int value);
void GameRoomRefreshChoices();

void GameRulesOnGameStart();
// A game started from the multiplayer room (a saved game loaded in it, or rejoined) is being played.
bool GameRoomGameRunning();
void GameRulesOnGameEnd();
// Team 0 is no team, 1..teamChoices-1 a team. Only the slot's own player, or the host for an AI, and not while the local
// player is ready in a network room: the same rows the native team button allows.
void GameRoomSetTeam(int slot, int team);
void GameRoomSetBonus(int slot, int index);
// `why` goes to the log: every change of ready is a click on the same button, so a stale reading flips it the wrong way.
void GameRoomToggleReady(const char *why);
void GameRoomStart();

// Start countdown of a network room (Steam or local network). When every human is ready (AIs count as ready), nothing is
// blocking and the room did not change in the last second, the host counts kRoomCountdownMs down and then starts the game
// as GameRoomStart does. It stops for everyone when someone is not ready, a player joins or leaves, a slot, team,
// civilization, colour or option changes, the start gate blocks or the host cancels it. In Steam rooms the guests get it
// over the mod's channel; in local network rooms only the host counts.
// Milliseconds left on this PC, 0 while waiting for the start, -1 without a countdown.
int GameRoomCountdownLeftMs();
// The game's 12 player colours (0xRRGGBB), the same a room shows; zero when they cannot be read.
void GameRoomPalette(uint32_t out[12]);
// Off by default: the host only counts down once the interface turns it on.
void GameRoomSetAutoStart(bool on);
// While on, the menus' click sound is not played: in a league's room the mod presses the room's buttons itself (civilization, team,
// the AI's seats, the options), and each press clicked.
void GameRoomSetQuietClicks(bool on);
// Called on the game thread, from GameRoomTick, with no lock of the room held: true while the game must not start (players
// still joining or downloading, a saved game being placed...). Pass nullptr to remove it.
void GameRoomSetStartGate(bool (*blocked)());
// From the network: the host's countdown of `ms` (already corrected for the latency), or its cancellation when ms < 0.
void GameRoomCountdownReceived(unsigned seq, int ms);
void GameRoomCancel();
void GameRoomSetOption(int id, int index);
void GameRoomToggleOption(int id);
void GameRoomSetColor(int slot, int color);
void GameRoomSwapSlots(int a, int b);
// Host only. Cleaned like the creation dialog's name (RoomNameClean). In a Steam room it changes the lobby's name, which the
// room list, the players, the spectator room and the Steam/Discord presence show; in a local network game, the name the
// host announces to the LAN browsers (63 bytes at most).
void GameRoomRename(const std::string &name);
// The chat of a local network room, which has no Steam lobby: it goes through the game's own room (CNGameShell).
struct GameRoomChatLine {
	std::string who, text;
	int minute = 0;
	// GetTickCount when it arrived.
	uint32_t at = 0;
};
void GameRoomSendChat(const std::string &who, const std::string &text);
// On the game thread, send the LAN warning before its 30 seconds start.
bool GameRoomSendReadyWarningNow(uint64_t roomEpoch, const std::string &text);
void GameRoomEndReadyWarningNow(uint64_t roomEpoch);
int GameRoomLanReadyLeftMs(uint64_t roomEpoch);
// The lines of the open room; `serial` grows with each new one.
std::vector<GameRoomChatLine> GameRoomChat(uint32_t &serial);
void GameRoomUseOnlineName(const std::string &name);
void GameRoomRestoreProfileName();
bool GameRoomOnlineNameActive();
void GameRoomPickerSelect(int index);
// The game's selector opens without reading any map (it read them all, one after another, before the room could be drawn again). A
// scenario chosen from the mod's own list is offered to it: the selector reads that one file and holds it, selected; with accept, it is
// taken on the next tick. A file the game refuses is told in pickerRefused.
void GameRoomPickerOffer(const std::string &scenarioPath, bool accept);
void GameRoomPickerAccept();
void GameRoomPickerCancel();
