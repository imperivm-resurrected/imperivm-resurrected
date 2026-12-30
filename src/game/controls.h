// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/mouseicon.h"

struct HKL__;

void InstallControls(bool knownExe);
// The commands file the registry's command at `index` came from, in upper case without its folder nor extension ("UNIT"); empty when
// it is not known.
std::string ControlsCommandFile(size_t index);

enum ModKey {
	kModKeyPanel = 0,
	kModKeySpecPause,
	kModKeySpecFaster,
	kModKeySpecSlower,
	kModKeySpecBack,
	kModKeySpecForward,
	kModKeySpecLive,
	kModKeySpecUi,
	kModKeySpecBar,
	kModKeyCheats,
	kModKeyPing,
	kModKeyPingAttack,
	kModKeyPingDanger,
	kModKeyPingRegroup,
	kModKeyAllyColors,
	kModKeyPerfCapture,
	kModKeySpecFollow,
	kModKeyMinimapSize,
	kModKeyVoice,
	kModKeyCount
};
bool ControlsModKeyPressed(int id, unsigned vk);
// The wheel turned, as two keys Windows has no use for; the buttons have their own.
constexpr unsigned short kVkWheelUp = 0x9a, kVkWheelDown = 0x9b;
bool ControlsIsMouse(unsigned short vk);
// What an icon of the mouse says besides the part it fills: the number of a side button, the way the wheel turns.
const char *ControlsMouseSign(unsigned short vk);
MousePart ControlsMousePart(unsigned short vk);
// What the wheel or the middle button does on the map with the modifiers held now.
enum MouseUse { kMouseFree, kMouseKey, kMouseZoomIn, kMouseZoomOut, kMouseWholeMap, kMouseCamera };
MouseUse ControlsMouseUse(unsigned short vk);
// Which way the camera goes with it, when its use is kMouseCamera: -1, 0 or 1 in each axis.
void ControlsMouseCamera(unsigned short vk, int &dx, int &dy);
// A button of the mouse pressed or let go that has an action: true when it is to reach the game as the key `vk`.
bool ControlsMouseButton(unsigned msg, unsigned wp, unsigned &vk, bool &down);
// `held`: the message is a repetition of a key that was already down.
bool ControlsEatChar(unsigned msg, unsigned wp, bool held = false);
bool ControlsMapHasFocus();
// The command bar of the match on screen, in game pixels; false when it is not shown.
bool ControlsCmdBarRect(int &left, int &top, int &right, int &bottom);
uint16_t ControlsPovCommandAt(int x, int y);
bool ControlsPovCommandRect(uint16_t command, int &left, int &top, int &right, int &bottom);
std::string ControlsPovCommandName(uint16_t command);

enum : unsigned char { kKeyCtrl = 1, kKeyShift = 2, kKeyAlt = 4 };

struct ControlKey {
	unsigned short vk = 0;
	unsigned char mods = 0;
	bool operator==(const ControlKey &o) const { return vk == o.vk && mods == o.mods; }
	bool operator!=(const ControlKey &o) const { return !(*this == o); }
};
ControlKey ControlsModKey(int id);
// Its main key (0) or the second one (1), whichever there are.
ControlKey ControlsModKeyAt(int id, int slot);

enum KeyRule {
	kRuleAny,
	kRulePlain,
	// Plain, and it lasts while the key is held.
	kRuleHeld,
	// The camera's: plain on the keyboard; a key of the mouse can have modifiers, and the wheel moves it a step.
	kRuleCamera,
	kRuleOrder,
	kRuleShortcut,
};

enum ControlPage {
	kPageCamera, kPageSelection, kPageGroups, kPageGame, kPageInterface, kPageMod,
	kPageUnits, kPageHero, kPageDruid, kPageBuildings, kPageModOrders, kPageCount
};
const char *ControlsPageName(int page);
bool ControlsPageIsOrders(int page);

struct ControlInfo {
	std::string id;
	std::string name;
	std::string hint;
	std::string section;
	int page = 0;
	bool order = false;
	int context = 0;
	KeyRule rule = kRuleAny;
	bool withOrders = false;
	ControlKey key, def;
	ControlKey key2, def2;
	std::vector<std::string> ids;
	// What is done with the mouse instead of a key: only told, it cannot be changed.
	std::string gesture;
};

std::vector<ControlInfo> ControlsList();
void ControlsSetKey(const std::string &id, bool order, int slot, ControlKey key);
void ControlsResetRow(const std::string &id, bool order);
void ControlsResetAll();
// The way of playing. Modern: the continuous zoom (game/worldzoom.h) on the wheel, and Space goes through the heroes. Classic: the game's own
// view, its big map (game/zoomview.h) and its own keys (Space opens that map, the wheel goes through the heroes).
bool ControlsModern();
// The mod's camera draws the match (game/worldzoom.h): always in the modern way, in the classic one unless its strategic map is the game's own.
bool ControlsLiveMap();
void ControlsSetModern(bool on);
bool ControlsGridMode();
std::string ControlsSetGridMode(bool on);
std::string ControlsGridKeys();
std::string ControlsSnapshot();
void ControlsRestore(const std::string &snapshot);
void ControlsGameTick();
// The key of each button of the bars, on a plate at its bottom centre, in the typeface `face`; on the render thread. Returns what it
// painted over.
struct tagRECT ControlsDrawBarKeys(uint32_t *buf, int w, int h, const wchar_t *face);
bool ControlsBarKeysChanged();
bool ControlsBarLetters();
void ControlsSetBarLetters(bool on);
// The click that marks a position for the allies: with Alt, or none.
enum PingClickMode { kPingClickAlt, kPingClickOff, kPingClickModes };
int ControlsPingClickMode();
void ControlsSetPingClickMode(int mode);
unsigned ControlsPingClickVk();
std::string ControlsExport();
bool ControlsImport(const std::string &text);
void ControlsNoteLayout();
HKL__ *ControlsLayout();
std::string ControlsKeyLabel(ControlKey key);
bool ControlsKeyAllowed(KeyRule rule, ControlKey key, std::string &why);
