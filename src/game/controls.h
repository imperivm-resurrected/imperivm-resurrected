// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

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
};
bool ControlsModKeyPressed(int id, unsigned vk);
bool ControlsMouseButton(unsigned msg, unsigned wp, unsigned &vk, bool &down);
bool ControlsEatChar(unsigned msg, unsigned wp);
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

enum KeyRule {
	kRuleAny,
	kRulePlain,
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
	ControlKey key2;
	std::vector<std::string> ids;
};

std::vector<ControlInfo> ControlsList();
void ControlsSetKey(const std::string &id, bool order, int slot, ControlKey key);
void ControlsResetRow(const std::string &id, bool order);
void ControlsResetAll();
bool ControlsGridMode();
std::string ControlsSetGridMode(bool on);
std::string ControlsGridKeys();
std::string ControlsSnapshot();
void ControlsRestore(const std::string &snapshot);
void ControlsGameTick();
// The key of each button of the bars, on a plate at its bottom centre, in the typeface `face`; on the render thread.
void ControlsDrawBarKeys(uint32_t *buf, int w, int h, const wchar_t *face);
bool ControlsBarKeysChanged();
bool ControlsBarLetters();
void ControlsSetBarLetters(bool on);
enum ZoomBoxMode { kZoomBoxCtrl, kZoomBoxAlt, kZoomBoxShift, kZoomBoxOff, kZoomBoxModes };
int ControlsZoomBoxMode();
void ControlsSetZoomBoxMode(int mode);
unsigned ControlsZoomBoxVk();
unsigned ControlsZoomBoxAddVk();
// The click that marks a position for the allies. Ctrl and Shift mark only on the big map: on the battlefield they select.
enum PingClickMode { kPingClickAlt, kPingClickCtrl, kPingClickShift, kPingClickOff, kPingClickModes };
int ControlsPingClickMode();
void ControlsSetPingClickMode(int mode);
unsigned ControlsPingClickVk();
std::string ControlsExport();
bool ControlsImport(const std::string &text);
void ControlsNoteLayout();
HKL__ *ControlsLayout();
std::string ControlsKeyLabel(ControlKey key);
bool ControlsKeyAllowed(KeyRule rule, ControlKey key, std::string &why);
