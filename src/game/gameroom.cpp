// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <algorithm>
#include <atomic>

#include "game/civs.h"
#include "game/civroom.h"
#include "core/crashlog.h"
#include "game/gameroom.h"
#include "game/diplomacyrules.h"
#include "game/gamelayout.h"
#include "game/gamemodes.h"
#include "hooks/gamefiles.h"
#include "mods/civsets.h"
#include "hooks/gamestate.h"
#include "mods/mods.h"
#include "mods/lang.h"
#include "mods/modoptions.h"
#include "mods/modvars.h"
#include "mods/vfs.h"
#include "game/netlink.h"
#include "game/roomprefs.h"
#include "game/roomcountdown.h"
#include "game/roomreadyultimatum.h"
#include "hooks/alerts.h"
#include "game/roomname.h"
#include "game/gamehook.h"
#include "game/mappreview.h"
#include "core/leaguemaps.h"
#include "core/log.h"
#include "core/names.h"
#include "addr/engine.h"
#include "addr/state.h"
#include "addr/net.h"
#include "addr/ui.h"
#include "addr/world.h"
#include "core/uiport.h"
#include "core/winpath.h"

void GameRoomChatClear();
#include "i18n/tr.h"

namespace {
const unsigned kMsgClick = 0x12345604;

typedef void(__fastcall *ThisOnly_t)(void *self);
typedef int(__fastcall *IntThis_t)(void *self);
typedef int(__fastcall *GetSlotInfo_t)(void *dlg, void *edx, int slot, const char **name, int *type, int *color, int *ready,
	int *race, int *team, int *field30);
typedef void *(__fastcall *GetChild_t)(void *dlg, void *edx, int id, const char *cls);
typedef int(__fastcall *ComboGetSelected_t)(void *combo);
typedef void(__fastcall *ComboSetSelected_t)(void *combo, void *edx, int index, int notify);
typedef void(__fastcall *SendNotify_t)(void *ctrl, void *edx, int target, unsigned msg, int id, int value, int extra);
typedef void(__fastcall *SetValue_t)(void *ctrl, void *edx, int value, int notify);
typedef void(__fastcall *GetTextA_t)(void *text, void *edx, char *buf, int size);
typedef void(__fastcall *SelectExclusive_t)(void *list, void *edx, unsigned index, int notify, int redraw);
typedef int(__fastcall *PickerOnShow_t)(void *picker);

ThisOnly_t g_origOnShow = nullptr;
typedef int(__cdecl *ClickSound_t)(void *msg);
ClickSound_t g_origClickSound = nullptr;
std::atomic<bool> g_quietClicks{false};

int __cdecl HookClickSound(void *msg)
{
	if (g_quietClicks.load()) return 1;
	return g_origClickSound(msg);
}
ThisOnly_t g_origDtor = nullptr;

void *g_dlg = nullptr;
CivResetGate g_civResetGate;
uint64_t g_roomEpoch = 0;
RoomGuestSessions g_guestSessions;
typedef int(__cdecl *NetUiCallback_t)(void *, int, int, int);
NetUiCallback_t g_origNetUiCallback = nullptr;
bool g_trackGuestSessions = false;
thread_local int g_nativeChatSender = -1;
void *g_picker = nullptr;
int g_scenarioRace[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
typedef void(__fastcall *UpdateRow_t)(void *, void *, unsigned);
unsigned g_siteFlags = 0;
unsigned g_ruleFlags = 0;

// A ranked or cup room (GameRoomKeepPlayerPrefs, GameRoomLockOptions): asked by the interface, done on the game thread.
std::atomic<bool> g_keepAsked{false};
bool g_prefsKept = false;
bool g_lockOn = false;
unsigned g_lockRules = 0, g_lockSites = 0;
// The locked room's game speed: a pace, or -1 for the game's normal one.
int g_lockSpeed = -1;
// CPlayerProfile +0xc8: the last room's TVXMultiGameOptions (0xec bytes of ints and char arrays), which the next room starts from.
// SaveLocalPlayerPrefs (006dabc0) overwrites it with the room's, and saves player.ini, when the game starts and when the player leaves.
const size_t kProfileRoomOffset = 0xc8, kProfileRoomSize = 0xec;
const size_t kOptGameSpeed = 0x5c;

// GamePlay/NormalSpeed of the game's data: the pace of a match whose room leaves its speed at -1 (CVXGame::CreateWorldCore, 00526833).
int NormalSpeed()
{
	typedef const char *(__fastcall *IniGetInt_t)(void *ini, void *edx, const char *section, const char *key, int *out);
	void *ini = *reinterpret_cast<void **>(addr::kConstIni);
	int pace = 0;
	if (ini) {
		__try {
			if (reinterpret_cast<IniGetInt_t>(addr::kHashIniGetInt)(ini, nullptr, "GamePlay", "NormalSpeed", &pace) != nullptr) pace = 0;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			pace = 0;
		}
	}
	return pace >= kRoomSpeedMin && pace <= kRoomSpeedMax ? pace : 1400;
}
char g_keptProfileRoom[kProfileRoomSize];
void *g_keptProfileOf = nullptr;
typedef void *(__fastcall *ProfileSave_t)(void *profile, void *edx, const char *path);

void KeepProfileRoom()
{
	void *profile = *reinterpret_cast<void **>(addr::kPlayerProfile);
	if (!profile || g_keptProfileOf) return;
	__try {
		memcpy(g_keptProfileRoom, static_cast<char *>(profile) + kProfileRoomOffset, kProfileRoomSize);
		g_keptProfileOf = profile;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		g_keptProfileOf = nullptr;
	}
}

// 1 put back and saved, 0 nothing had changed, -1 the profile could not be read.
int PutBackProfileRoom(void *profile)
{
	__try {
		char *block = static_cast<char *>(profile) + kProfileRoomOffset;
		if (memcmp(block, g_keptProfileRoom, kProfileRoomSize) == 0) return 0;
		memcpy(block, g_keptProfileRoom, kProfileRoomSize);
		reinterpret_cast<ProfileSave_t>(addr::kProfileSave)(profile, nullptr, nullptr);
		return 1;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return -1;
	}
}

void RestoreProfileRoom()
{
	void *kept = g_keptProfileOf;
	g_keptProfileOf = nullptr;
	if (!kept) return;
	void *profile = *reinterpret_cast<void **>(addr::kPlayerProfile);
	if (profile != kept) {
		LogW("room", "another profile is in use: its options for normal rooms are left as they are");
		return;
	}
	const int r = PutBackProfileRoom(profile);
	if (r > 0) LogI("room", "the profile's options for normal rooms are put back as they were before the ranked or cup room, and saved");
	else if (r < 0) LogE("room", "the profile's options for normal rooms could not be put back");
}

std::string RoomIniPath()
{
	return winpath::GameDir() + "\\imperivm-mod.ini";
}

unsigned LoadRoomFlags(const char *key, unsigned def)
{
	const UINT v = GetPrivateProfileIntA("Room", key, -1, RoomIniPath().c_str());
	return v == 0xFFFFFFFFu ? def : v;
}

void SaveRoomFlags(const char *key, unsigned value)
{
	WritePrivateProfileStringA("Room", key, std::to_string(value).c_str(), RoomIniPath().c_str());
}

const char kModOptionsSection[] = "RoomModOptions";
const char kOptionsSection[] = "RoomOptions";

unsigned LoadRoomRules()
{
	const std::string ini = RoomIniPath();
	std::map<std::string, int> values;
	for (const ModOption &o : ModOptions()) {
		const int value = static_cast<int>(GetPrivateProfileIntA(kModOptionsSection, o.id.c_str(), -1, ini.c_str()));
		if (value >= 0) values[o.id] = value;
	}
	const UINT saved = GetPrivateProfileIntA("Room", "Rules", -1, ini.c_str());
	return RoomRulesFromSaved(ModOptions(), saved != 0xFFFFFFFFu, saved, kRuleBaseMask, values);
}

void SaveRoomRules(unsigned rules)
{
	SaveRoomFlags("Rules", rules);
	const std::string ini = RoomIniPath();
	for (const ModOption &o : ModOptions()) {
		WritePrivateProfileStringA(kModOptionsSection, o.id.c_str(), std::to_string(ModOptionGet(o, rules)).c_str(), ini.c_str());
	}
}
typedef int(__fastcall *GetGameOptions_t)(void *dlg);
PickerOnShow_t g_origPickerOnShow = nullptr;
typedef void(__fastcall *PickerFill_t)(void *picker);
typedef const char *(__cdecl *LoadGameInfo_t)(const char *path, void *info, void *players, void *extra);
PickerFill_t g_origPickerFill = nullptr;
LoadGameInfo_t g_origLoadGameInfo = nullptr;
// While the selector fills its list (game thread): the file stem it may read, empty for none.
bool g_filling = false;
std::string g_fillOnly;
bool g_loggedFillPath = false;
// The selector's OK, pressed on the tick after an offer selected its file.
bool g_acceptOffer = false;
std::string g_pickerRefused;
ThisOnly_t g_origPickerDtor = nullptr;
std::mutex g_lock;
GameRoomSnapshot g_snap;
std::deque<std::function<void()>> g_actions;

// The player of a preset map behind each row of the room, and that player's colour. The game gives its rows to the players a person
// may take (control Human or Both in the map) in their order, while the civilizations it reads come per player: a map whose second
// human is its fourth player has that player in the second row, with the fourth player's colour. The players the scenario keeps follow,
// in their order. Until the map's file has been read, or when its players do not match the room's positions, row i is player i.
struct RowMap {
	int player[8] = {0, 1, 2, 3, 4, 5, 6, 7};
	uint32_t color[8] = {};
	bool known = false;
};

RowMap RowPlayers(const std::string &scenario, unsigned positions)
{
	RowMap m;
	const std::shared_ptr<const MapPreviewData> d = scenario.empty() ? nullptr : MapPreviewGet(scenario);
	if (!d || d->failed) return m;
	std::vector<const MapPlayer *> people, others;
	for (const MapPlayer &p : d->info.players) {
		if (p.slot >= 0 && p.slot < 8) (p.human ? people : others).push_back(&p);
	}
	if (people.size() != positions) return m;
	int row = 0;
	for (const std::vector<const MapPlayer *> *group : {&people, &others}) {
		for (const MapPlayer *p : *group) {
			m.player[row] = p->slot;
			m.color[row] = p->color;
			row++;
		}
	}
	for (; row < 8; row++) m.player[row] = -1;
	m.known = true;
	return m;
}

unsigned RoomPositions(void *dlg)
{
	const unsigned raw = *reinterpret_cast<unsigned short *>(static_cast<char *>(dlg) + 0xcc);
	return raw && raw <= 8 ? raw : 8;
}

struct CountdownState {
	std::mutex mx;
	RoomCountdown clock;
	std::atomic<bool> autoStart{false};
	std::atomic<bool (*)()> startBlocked{nullptr};
};
CountdownState g_countdown;

void *Child(void *dlg, int id, uintptr_t className)
{
	if (!dlg) return nullptr;
	void **vt = *reinterpret_cast<void ***>(dlg);
	return reinterpret_cast<GetChild_t>(vt[0x7c / 4])(dlg, nullptr, id, *reinterpret_cast<const char **>(className));
}

void *Combo(void *dlg, int id) { return Child(dlg, id, addr::kClassNameCUIComboBox); }
void *Button(void *dlg, int id) { return Child(dlg, id, addr::kClassNameCUIButton); }

std::vector<std::string> ListItems(void *list)
{
	std::vector<std::string> out;
	if (!list) return out;
	const char *l = static_cast<const char *>(list);
	const unsigned count = *reinterpret_cast<const unsigned *>(l + 0x58);
	const char *items = *reinterpret_cast<char *const *>(l + 0x94);
	for (unsigned i = 0; items && i < count && i < 512; i++) {
		const char *text = *reinterpret_cast<const char *const *>(items + i * 0x14);
		out.push_back(text ? text : "");
	}
	return out;
}

std::string ScenarioName(const std::string &path)
{
	const size_t slash = path.find_last_of("/\\");
	return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::vector<std::string> ComboItems(void *combo)
{
	std::vector<std::string> out;
	if (!combo) return out;
	char *list = *reinterpret_cast<char **>(static_cast<char *>(combo) + 0x64);
	if (!list) return out;
	const unsigned count = *reinterpret_cast<unsigned *>(list + 0x58);
	char *items = *reinterpret_cast<char **>(list + 0x94);
	// A guard against a broken count. The civilization list is the longest: the game's 9, a separator, up to 118 mod civilizations and a "Random" per mod.
	for (unsigned i = 0; items && i < count && i < 512; i++) {
		const char *text = *reinterpret_cast<const char **>(items + i * 0x14);
		out.push_back(text ? text : "");
	}
	return out;
}

int ComboSel(void *combo)
{
	return combo ? reinterpret_cast<ComboGetSelected_t>(addr::kComboGetSelected)(combo) : -1;
}

bool Checked(void *button)
{
	return button && *reinterpret_cast<short *>(static_cast<char *>(button) + 0x7e) == 1;
}

const int kDefaultTeamChoices = 5;

int TeamChoices(void *teamButton)
{
	const short rows = teamButton ? *reinterpret_cast<short *>(static_cast<char *>(teamButton) + 0x7c) : 0;
	return rows > 1 && rows <= 16 ? rows : kDefaultTeamChoices;
}

void Click(void *button)
{
	if (!button) return;
	char *b = static_cast<char *>(button);
	void **vt = *reinterpret_cast<void ***>(button);
	reinterpret_cast<SendNotify_t>(vt[0x6c / 4])(button, nullptr, *reinterpret_cast<int *>(b + 0x34), kMsgClick,
		*reinterpret_cast<int *>(b + 0x30), *reinterpret_cast<short *>(b + 0x7e), 0);
}

void ToggleCheck(void *button)
{
	if (!button) return;
	void **vt = *reinterpret_cast<void ***>(button);
	reinterpret_cast<SetValue_t>(vt[0x70 / 4])(button, nullptr, Checked(button) ? 0 : 1, 0);
	Click(button);
}

void SelectCombo(void *combo, int index)
{
	if (combo) reinterpret_cast<ComboSetSelected_t>(addr::kComboSetSelected)(combo, nullptr, index, 1);
}

const int kMapSizeCombo = 0x01000008;
const int kMapSizes = 3;
const size_t kTemplateEntrySize = 0x44;
const size_t kTemplateSizeField = 0x38;
const size_t kTemplateName = 0x1c;

const char *TemplateName(const char *entry)
{
	return layout::StringChars(entry + kTemplateName);
}

// The template behind item `index` of the map type list: the item's data is its entry in the options' template list, whose
// entries (RandomMapEntry) hold the file's path at +0x00 (a std::string), the template's name at +0x1c and its size at +0x38.
// The path is copied into `out`; false for the predefined map (item 0) or when it can't be read.
bool TemplatePathOf(void *options, void *typeCombo, unsigned index, char *out, size_t size)
{
	__try {
		const char *list = *reinterpret_cast<char *const *>(static_cast<char *>(typeCombo) + 0x64);
		const unsigned count = *reinterpret_cast<const unsigned *>(list + 0x58);
		if (index == 0 || index >= count) return false;
		const char *items = *reinterpret_cast<const char *const *>(list + 0x94);
		const unsigned entry = *reinterpret_cast<const unsigned *>(items + index * 0x14 + 0xc);
		const char *begin = *reinterpret_cast<char *const *>(static_cast<char *>(options) + 0x6c);
		const char *end = *reinterpret_cast<char *const *>(static_cast<char *>(options) + 0x70);
		if (!begin || end <= begin || entry >= static_cast<unsigned>((end - begin) / kTemplateEntrySize)) return false;
		const char *path = layout::StringChars(begin + entry * kTemplateEntrySize);
		return path && strncpy_s(out, size, path, _TRUNCATE) == 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

// The league's ids of the items of the map type list (their template files) or of the size list (their order); empty where unknown.
std::vector<std::string> MapKeys(void *options, void *combo, int id, const std::vector<int> &order)
{
	std::vector<std::string> keys;
	for (int real : order) {
		char path[MAX_PATH] = {};
		if (id == kMapSizeCombo) keys.push_back(order.size() == static_cast<size_t>(kMapSizes) ? LeagueMapSizeIdAt(real) : std::string());
		else keys.push_back(TemplatePathOf(options, combo, static_cast<unsigned>(real), path, sizeof(path)) ? LeagueMapIdOfTemplate(path) : std::string());
	}
	return keys;
}

bool SizesOfMapType(void *options, void *typeCombo, int selected, bool fits[kMapSizes])
{
	for (int i = 0; i < kMapSizes; i++) fits[i] = false;
	__try {
		const char *list = *reinterpret_cast<char *const *>(static_cast<char *>(typeCombo) + 0x64);
		const unsigned count = *reinterpret_cast<const unsigned *>(list + 0x58);
		if (selected <= 0 || static_cast<unsigned>(selected) >= count) return false;
		const char *items = *reinterpret_cast<const char *const *>(list + 0x94);
		const unsigned chosen = *reinterpret_cast<const unsigned *>(items + selected * 0x14 + 0xc);
		const char *begin = *reinterpret_cast<char *const *>(static_cast<char *>(options) + 0x6c);
		const char *end = *reinterpret_cast<char *const *>(static_cast<char *>(options) + 0x70);
		if (!begin || end <= begin) return false;
		const unsigned total = static_cast<unsigned>((end - begin) / kTemplateEntrySize);
		if (chosen >= total) return false;
		const char *want = TemplateName(begin + chosen * kTemplateEntrySize);
		for (unsigned i = 0; i < total; i++) {
			const char *entry = begin + i * kTemplateEntrySize;
			if (_stricmp(TemplateName(entry), want) != 0) continue;
			const int size = *reinterpret_cast<const int *>(entry + kTemplateSizeField);
			if (size >= 0 && size < kMapSizes) fits[size] = true;
		}
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}


struct OptionDef {
	int id;
	const char *label;
	bool checkbox;
};
const OptionDef kOptions[] = {
	{0x1000, "Map type", false}, {0x01000008, "Map size", false}, {0x1002, "Game type", false},
	{0x1003, "Limit", false}, {0x1004, "Population", false}, {0x1005, "Starting gold", false},
	{0x1007, "No fog", true}, {0x1008, "Map pre-explored", true}, {0x1009, "Shared support", true},
	{0x100a, "Shared control", true}, {0x10a7, "Disable bonuses", true},
};

// The choice of a list as the game's key of its text, which each player shows in their own language (mods/lang.h). The random map
// types are "Random map: Continent"; only the type travels.
std::string OptionKey(int id, const std::string &item)
{
	const char *context = id == 0x1005 ? "gold" : id == 0x1004 ? "population" : id == kMapSizeCombo ? "mapsize" : "";
	const size_t colon = id == 0x1000 ? item.find(": ") : std::string::npos;
	return LangGameTextKey(colon == std::string::npos ? item : item.substr(colon + 2), context);
}

int AlternativeItem(const std::vector<std::string> &items)
{
	for (size_t i = 1; i < items.size(); i++) {
		if (_stricmp(items[i].c_str(), "Alternative") == 0) return static_cast<int>(i);
	}
	return -1;
}

std::vector<int> DisplayOrder(int id, const std::vector<std::string> &items)
{
	std::vector<int> order;
	for (size_t i = 0; i < items.size(); i++) order.push_back(static_cast<int>(i));
	if (id == 0x1002) {
		const int alt = AlternativeItem(items);
		if (alt > 0) {
			order.clear();
			order.push_back(alt);
			for (size_t i = 1; i < items.size(); i++) {
				if (static_cast<int>(i) != alt) order.push_back(static_cast<int>(i));
			}
		}
	}
	if (id == 0x1005) {
		for (size_t i = 1; i < items.size(); i++) {
			if (_stricmp(items[i].c_str(), "Por defecto") == 0 || _stricmp(items[i].c_str(), "Default") == 0) {
				std::rotate(order.begin(), order.begin() + i, order.begin() + i + 1);
				break;
			}
		}
	}
	return order;
}

bool g_optionsLogged = false;
void *g_optionsSeenFor = nullptr;
void *g_optionsRestoredFor = nullptr;
std::map<int, std::string> g_savedOptions;
void *g_scenarioSeenFor = nullptr;
void *g_scenarioCheckedFor = nullptr;
std::string g_replacedScenario;

// The same check as the game's when it starts a match: CVXUIMultiplayerGame::StartGame gives up if the file is not there.
bool ScenarioFileMissing(const std::string &scenario)
{
	typedef int(__cdecl *VfsFileExists_t)(const char *path);
	static std::string lastScenario;
	static DWORD lastCheck = 0;
	static bool lastMissing = false;
	const DWORD now = GetTickCount();
	if (scenario != lastScenario || now - lastCheck > 500) {
		lastScenario = scenario;
		lastCheck = now;
		lastMissing = reinterpret_cast<VfsFileExists_t>(addr::kVfsFileExists)((scenario + ".bfhp").c_str()) == 0;
	}
	return lastMissing;
}

int PickerCount(void *picker)
{
	__try {
		const char *first = *reinterpret_cast<char *const *>(static_cast<char *>(picker) + 0x64);
		const char *last = *reinterpret_cast<char *const *>(static_cast<char *>(picker) + 0x68);
		if (!first || last < first || (last - first) % 0x1a0 != 0 || (last - first) / 0x1a0 > 4096) return 0;
		return static_cast<int>((last - first) / 0x1a0);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return 0;
	}
}

bool PickerPath(void *picker, int i, char *buf, unsigned bufSize)
{
	__try {
		const char *e = *reinterpret_cast<char *const *>(static_cast<char *>(picker) + 0x64) + i * 0x1a0;
		const unsigned size = layout::StringSize(e);
		const char *text = layout::StringChars(e);
		unsigned k = 0;
		for (; text && k < size && k + 1 < bufSize; k++) buf[k] = text[k];
		buf[k] = 0;
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		buf[0] = 0;
		return false;
	}
}

std::vector<std::string> PickerPaths(void *picker)
{
	std::vector<std::string> out;
	const int n = PickerCount(picker);
	for (int i = 0; i < n; i++) {
		char buf[264];
		PickerPath(picker, i, buf, sizeof(buf));
		out.emplace_back(buf);
	}
	return out;
}

const int kBonusEntrySize = 0x200, kBonusMax = 64;

int BonusCount(void *dlg)
{
	__try {
		const char *begin = *reinterpret_cast<char *const *>(static_cast<char *>(dlg) + 0x68);
		const char *end = *reinterpret_cast<char *const *>(static_cast<char *>(dlg) + 0x6c);
		if (!begin || end < begin) return 0;
		const size_t bytes = static_cast<size_t>(end - begin);
		if (bytes % kBonusEntrySize || bytes / kBonusEntrySize > kBonusMax) return 0;
		return static_cast<int>(bytes / kBonusEntrySize);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return 0;
	}
}

bool BonusEntry(void *dlg, int index, char *name, char *path)
{
	__try {
		const char *entry = *reinterpret_cast<char *const *>(static_cast<char *>(dlg) + 0x68) + index * kBonusEntrySize;
		strncpy_s(name, 256, entry, _TRUNCATE);
		strncpy_s(path, 256, entry + 0x100, _TRUNCATE);
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		name[0] = path[0] = 0;
		return false;
	}
}

std::string BonusLanguageCode()
{
	const std::string &language = ModsLanguage();
	if (language == "italian") return "it";
	if (language == "spanish" || language.empty()) return "es";
	return "en";
}

std::vector<BonusDef> g_bonusDefs;
void *g_bonusFor = nullptr;
int g_bonusCount = 0;
std::string g_bonusLanguage;

const std::vector<BonusDef> &RoomBonuses(void *dlg)
{
	const int count = BonusCount(dlg);
	const std::string language = BonusLanguageCode();
	if (dlg == g_bonusFor && count == g_bonusCount && language == g_bonusLanguage) return g_bonusDefs;
	g_bonusFor = dlg;
	g_bonusCount = count;
	g_bonusLanguage = language;
	g_bonusDefs.clear();
	std::vector<int> numbers;
	for (int i = 0; i < count; i++) {
		char name[256], path[256];
		if (!BonusEntry(dlg, i, name, path)) break;
		const int number = BonusFileNumber(path);
		if (number < 0 || number >= kBonusRoomLimit) break;
		std::vector<char> bytes;
		std::string script;
		if (path[0] && ReadGameFile(path, 1, bytes)) script.assign(bytes.begin(), bytes.end());
		g_bonusDefs.push_back(BonusDefine(name, path, script, language));
		numbers.push_back(number);
	}
	for (size_t i = 0; i < g_bonusDefs.size(); i++) {
		bool repeated = false;
		for (size_t k = 0; k < g_bonusDefs.size(); k++) repeated = repeated || (k != i && g_bonusDefs[k].name == g_bonusDefs[i].name);
		if (repeated) g_bonusDefs[i].name += " (" + std::to_string(numbers[i]) + ")";
	}
	LogD("room", "bonuses: %d", static_cast<int>(g_bonusDefs.size()));
	return g_bonusDefs;
}

// CNGameShell+0x10 points to the description a host sends to the LAN browsers; it starts with the game name, char[0x40]
// copied with Utf8CopyTruncated in CNGameShell::CNGameShell_Host (0064d1a0). Only read on the host, whose shell built it.
const size_t kLanDescName = 0x40;

bool LanNameRead(void *shell, char *buf)
{
	buf[0] = 0;
	__try {
		const char *desc = *reinterpret_cast<const char *const *>(static_cast<char *>(shell) + 0x10);
		if (!desc) return false;
		size_t n = 0;
		while (n + 1 < kLanDescName && desc[n]) {
			buf[n] = desc[n];
			n++;
		}
		buf[n] = 0;
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		buf[0] = 0;
		return false;
	}
}

bool LanNameWrite(void *shell, const char *name)
{
	__try {
		char *desc = *reinterpret_cast<char **>(static_cast<char *>(shell) + 0x10);
		if (!desc) return false;
		size_t n = strnlen(name, kLanDescName - 1);
		memset(desc, 0, kLanDescName);
		memcpy(desc, name, n);
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

bool SlotHandshaking(int row)
{
	if (!g_dlg || row < 0 || row > 7) return false;
	char *shell = *reinterpret_cast<char **>(static_cast<char *>(g_dlg) + 0x8228);
	if (!shell) return false;
	const int id = *(static_cast<char *>(g_dlg) + 0xa0 + row);
	char *record = *reinterpret_cast<char **>(shell + 8) + id * 0x21;
	return *reinterpret_cast<void **>(record + 0x1d) != nullptr && *reinterpret_cast<int *>(record + 8) == 0;
}

uint64_t GuestSession(void *shell, int slot)
{
	if (!shell || !g_trackGuestSessions) return 0;
	const int player = *(static_cast<signed char *>(g_dlg) + 0xa0 + slot);
	if (player < 0 || player >= 8) return 0;
	const char *players = *reinterpret_cast<char **>(static_cast<char *>(shell) + 8);
	if (!players) return 0;
	const char *record = players + player * 0x21;
	const uintptr_t connection = *reinterpret_cast<const uintptr_t *>(record + 0x1d);
	return g_guestSessions.Observe(player, connection);
}

int __cdecl HookNetUiCallback(void *shell, int event, int from, int player)
{
	// CNGameShell reports a new player (1), a removal (10) and a lost connection (13) even between two snapshots.
	const bool current = g_dlg && shell == *reinterpret_cast<void **>(static_cast<char *>(g_dlg) + 0x8228);
	if (current && (event == 1 || event == 10 || event == 13)) g_guestSessions.Forget(player);
	// Event 5 carries the actual sender. The game's lookup of a visible seat returns zero for an unknown player.
	const int previous = g_nativeChatSender;
	g_nativeChatSender = current && event == 5 ? from : -1;
	const int result = g_origNetUiCallback(shell, event, from, player);
	g_nativeChatSender = previous;
	return result;
}

// The players' twelve colours of the last room, kept (and saved once they change) for when no room is open.
std::mutex g_paletteLock;
uint32_t g_palette[12] = {};
bool g_paletteKnown = false;

void KeepPalette(const uint32_t colors[12])
{
	bool any = false;
	for (int i = 0; i < 12; i++) any = any || colors[i] != 0;
	if (!any) return;
	std::lock_guard<std::mutex> lock(g_paletteLock);
	if (g_paletteKnown && memcmp(g_palette, colors, sizeof(g_palette)) == 0) return;
	memcpy(g_palette, colors, sizeof(g_palette));
	g_paletteKnown = true;
	for (int i = 0; i < 12; i++) {
		char key[16];
		sprintf_s(key, "Palette%d", i);
		GameRoomSaveSetting(key, static_cast<int>(colors[i] & 0xffffff));
	}
}

void TakeSnapshot()
{
	GameRoomSnapshot s;
	if (g_dlg) {
		s.active = true;
		s.roomEpoch = g_roomEpoch;
		s.host = reinterpret_cast<IntThis_t>(addr::kIsHostOrOffline)(g_dlg) != 0;
		{
			static void *defaultsFor = nullptr;
			if (s.host && g_dlg != defaultsFor) {
				defaultsFor = g_dlg;
				if (ModOptionsDefaults()) GameRoomSetRules(g_ruleFlags);
				GameRoomRefreshChoices();
			}
		}
		void *shell = *reinterpret_cast<void **>(static_cast<char *>(g_dlg) + 0x8228);
		s.online = shell != nullptr;
		s.roomName = s.online ? NetRoomName() : std::string();
		if (s.online && s.host && s.roomName.empty()) {
			char lan[kLanDescName];
			if (LanNameRead(*reinterpret_cast<void **>(static_cast<char *>(g_dlg) + 0x8228), lan)) s.roomName = lan;
		}
		s.bonuses = RoomBonuses(g_dlg);
		s.localSlot = reinterpret_cast<IntThis_t>(addr::kGetLocalSlot)(g_dlg);
		s.teamChoices = TeamChoices(Button(g_dlg, (((s.localSlot & 7) + 1) << 12) | 0x32));
		memcpy(s.colors, reinterpret_cast<const void *>(addr::kPlayerColorTable), sizeof(s.colors));
		KeepPalette(s.colors);
		std::string lastScenario;
		{
			std::lock_guard<std::mutex> lock(g_lock);
			lastScenario = g_snap.scenario;
		}
		const RowMap rows = RowPlayers(lastScenario, RoomPositions(g_dlg));
		for (int i = 0; i < 8; i++) {
			GameRoomSlot &slot = s.slots[i];
			const char *name = nullptr;
			int type = 0, color = 0, ready = 0, race = 0, team = 0xff, extra = 0;
			slot.used = reinterpret_cast<GetSlotInfo_t>(addr::kGetSlotInfo)(g_dlg, nullptr, i, &name, &type, &color, &ready, &race,
							&team, &extra) != 0 && (type == 1 || type == 3);
			slot.name = name ? name : "";
			slot.joining = s.host && SlotHandshaking(i);
			slot.type = type;
			slot.color = color;
			slot.ready = ready != 0;
			slot.team = team;
			slot.bonus = extra;
			slot.local = i == s.localSlot;
			if (s.host && slot.used && type == 3 && !slot.local && !slot.joining) slot.session = GuestSession(shell, i);
			const int base = (i + 1) << 12;
			void *raceCombo = Combo(g_dlg, base | 0x22);
			slot.raceNames = ComboItems(raceCombo);
			slot.race = ComboSel(raceCombo);
			if (raceCombo && slot.used && (slot.race < 0 || slot.race >= static_cast<int>(slot.raceNames.size())) && race >= 0 &&
				race < static_cast<int>(slot.raceNames.size())) {
				static int fixed = 0;
				if (fixed++ < 5) LogD("room", "the civilization of slot %d (%d) was not selected in the dropdown (%d); setting it again", i, race, slot.race);
				reinterpret_cast<ComboSetSelected_t>(addr::kComboSetSelected)(raceCombo, nullptr, race, 0);
				slot.race = ComboSel(raceCombo);
			}
			if (raceCombo && slot.used && !slot.raceNames.empty() && (slot.race < 0 || slot.race >= static_cast<int>(slot.raceNames.size())) &&
				race >= 10 && !CivByIndex(race)) {
				static int reset = 0;
				if (reset++ < 5) LogW("room", "the civilization of slot %d (%d) no longer exists (mod disabled?); setting \"%s\"", i, slot.race, slot.raceNames[0].c_str());
				reinterpret_cast<ComboSetSelected_t>(addr::kComboSetSelected)(raceCombo, nullptr, 0, 0);
				slot.race = ComboSel(raceCombo);
			}
			const int mapPlayer = rows.player[i];
			slot.fixedRace = *reinterpret_cast<int *>(static_cast<char *>(g_dlg) + 0x9c) == 0 && mapPlayer >= 0 ? g_scenarioRace[mapPlayer] : -1;
			if (slot.fixedRace >= 0 && slot.fixedRace < static_cast<int>(slot.raceNames.size())) slot.race = slot.fixedRace;
			void *nameCombo = Combo(g_dlg, base | 0x02);
			slot.nameItems = ComboItems(nameCombo);
			slot.nameSel = ComboSel(nameCombo);
			const unsigned raw = *reinterpret_cast<unsigned short *>(static_cast<char *>(g_dlg) + 0xcc);
			const unsigned positions = raw && raw <= 8 ? raw : 8;
			const unsigned char mark = *(static_cast<unsigned char *>(g_dlg) + 0x84 + 0x2c + i);
			slot.exists = static_cast<unsigned>(i) < positions && mark != 1;
			slot.aiAllowed = slot.exists && mark == 2;
			slot.scenario = !slot.exists && mark == 1 && slot.fixedRace >= 0;
			if (slot.scenario && rows.known) slot.scenarioColor = rows.color[i];
		}
		void *opts = *reinterpret_cast<void **>(addr::kGameOptionsDialog);
		if (s.host && opts) {
			for (const OptionDef &d : kOptions) {
				GameRoomOption o;
				o.id = d.id;
				o.label = d.label;
				o.checkbox = d.checkbox;
				if (d.checkbox) {
					void *b = Button(opts, d.id);
					if (!b) continue;
					o.value = Checked(b);
					s.optionsText += std::string(d.label) + ": " + (o.value ? "yes" : "no") + "\n";
				}
				else {
					void *c = Combo(opts, d.id);
					if (!c) continue;
					const std::vector<std::string> real = ComboItems(c);
					const int realSel = ComboSel(c);
					const std::vector<int> order = DisplayOrder(d.id, real);
					for (size_t k = 0; k < order.size(); k++) {
						const bool eliminationWithStats = d.id == 0x1002 && order[k] != 0 && order[k] == AlternativeItem(real);
						o.items.push_back(eliminationWithStats ? real[0] : real[order[k]]);
						if (order[k] == realSel) o.sel = static_cast<int>(k);
					}
					if (o.sel < 0 && d.id == 0x1002 && realSel == 0 && AlternativeItem(real) > 0) o.sel = 0;
					if (o.sel >= 0 && o.sel < static_cast<int>(o.items.size())) {
						s.optionsText += std::string(d.label) + ": " + o.items[o.sel] + "\n";
						s.optionsText += std::string(d.label) + kOptionKeySuffix + ": " + OptionKey(d.id, o.items[o.sel]) + "\n";
					}
					if (d.id == 0x1000 || d.id == kMapSizeCombo) o.keys = MapKeys(opts, c, d.id, order);
				}
				if (d.id == kMapSizeCombo && !d.checkbox) {
					void *typeCombo = Combo(opts, 0x1000);
					bool fits[kMapSizes];
					if (typeCombo && SizesOfMapType(opts, typeCombo, ComboSel(typeCombo), fits)) {
						o.itemDisabled.assign(o.items.size(), 0);
						for (size_t k = 0; k < o.items.size() && k < kMapSizes; k++) o.itemDisabled[k] = fits[k] ? 0 : 1;
					}
				}
				s.options.push_back(o);
			}
			if (!g_optionsLogged && !s.options.empty()) {
				g_optionsLogged = true;
				for (const GameRoomOption &o : s.options) {
					if (o.checkbox) {
						LogI("room", "options: 0x%x %s = %s", o.id, o.label.c_str(), o.value ? "yes" : "no");
						continue;
					}
					std::string list;
					for (size_t i = 0; i < o.items.size(); i++) {
						list += (i ? " | " : "") + std::to_string(i) + "=\"" + o.items[i] + "\"";
						if (i < o.keys.size() && !o.keys[i].empty()) list += " (" + o.keys[i] + ")";
					}
					LogI("room", "options: 0x%x %s, chosen %d of %d: %s", o.id, o.label.c_str(), o.sel, static_cast<int>(o.items.size()), list.c_str());
				}
			}
		}
		{
			const char *ro = reinterpret_cast<const char *>(reinterpret_cast<GetGameOptions_t>(addr::kGetGameOptions)(g_dlg));
			const unsigned bits = ro ? *reinterpret_cast<const unsigned *>(ro + 0x34) : 0;
			s.siteFlags = bits & kSiteMask;
			s.rules = (s.host ? g_ruleFlags : bits) & kRuleMask;
			s.gameSpeed = ro ? *reinterpret_cast<const int *>(ro + kOptGameSpeed) : -1;
			s.normalSpeed = NormalSpeed();
			s.optionsLocked = g_lockOn;
			s.randomMap = ro ? *reinterpret_cast<const int *>(ro + 0x18) != 0 : *reinterpret_cast<int *>(static_cast<char *>(g_dlg) + 0x9c) != 0;
			if (ro) s.mode.assign(ro + 0x60, strnlen(ro + 0x60, 0x20));
			if (const GameMode *mode = GameModeFor(s.mode.c_str())) {
				if (mode->bonus >= 0) {
					for (GameRoomSlot &slot : s.slots) slot.bonus = mode->bonus;
				}
			}
		}
		if (s.host && s.randomMap) {
			static const struct {
				unsigned bit;
				const char *label;
			} kSites[] = {{kSiteRuins, "No ruins"}, {kSiteCaves, "No caves"}, {kSiteItems, "No item sites"},
				{kSiteStrongholds, "No neutral strongholds"}};
			for (const auto &site : kSites) s.optionsText += std::string(site.label) + ": " + ((s.siteFlags & site.bit) ? "yes" : "no") + "\n";
		}
		if (s.host) {
			s.optionsText += std::string("Hidden civilizations: ") + ((s.rules & kRuleBlindPick) ? "yes" : "no") + "\n";
			s.optionsText += std::string("Free unit attachment: ") + ((s.rules & kRuleFreeAttach) ? "yes" : "no") + "\n";
			s.optionsText += std::string("Diplomacy locked: ") + ((s.rules & kRuleLockDiplomacy) ? "yes" : "no") + "\n";
			s.optionsText += std::string("Cheats: ") + ((s.rules & kRuleCheats) ? "yes" : "no") + "\n";
			s.optionsText += std::string("Respawn timers: ") + ((s.rules & kRuleNoTimers) ? "no" : "yes") + "\n";
			s.optionsText += std::string("Fixed speed: ") + ((s.rules & kRuleFixedSpeed) ? "yes" : "no") + "\n";
			for (const ModOption &o : ModOptions()) {
				if (o.id == kSeasonOptionId && !s.randomMap) continue;
				const int v = ModOptionGet(o, s.rules);
				if (o.values.empty()) {
					s.optionsText += o.name + (v ? ": yes\n" : ": no\n");
				}
				else s.optionsText += o.name + ": " + o.values[v < static_cast<int>(o.values.size()) ? v : 0] + "\n";
				s.optionsText += o.name + kOptionKeySuffix + ": " + kModOptionKeyPrefix + o.id + "\n";
			}
		}
		if (*reinterpret_cast<int *>(static_cast<char *>(g_dlg) + 0x9c) == 0) {
			const char *path = static_cast<const char *>(g_dlg) + 0x114;
			s.scenario.assign(path, strnlen(path, 260));
			if (!s.scenario.empty()) s.optionsText += "Scenario: " + ScenarioName(s.scenario) + "\n";
			s.scenarioMissing = s.host && ScenarioFileMissing(s.scenario);
		}
		if (g_picker) {
			s.picker = true;
			s.pickerItems = ListItems(Child(g_picker, 0xa105, addr::kClassNameCUISList));
			void *desc = Child(g_picker, 0xa100, addr::kClassNameCUITextW);
			if (desc) {
				char buf[2048] = {};
				reinterpret_cast<GetTextA_t>(addr::kTextGetTextA)(desc, nullptr, buf, sizeof(buf) - 1);
				s.pickerDescription = winpath::Utf8(winpath::Widen(buf, CP_ACP));
			}
			s.pickerPaths = PickerPaths(g_picker);
			s.pickerRefused = g_pickerRefused;
		}
	}
	std::lock_guard<std::mutex> lock(g_lock);
	g_snap = std::move(s);
}


void Queue(std::function<void()> fn)
{
	std::lock_guard<std::mutex> lock(g_lock);
	g_actions.push_back(std::move(fn));
}

uint32_t Mix(uint32_t h, uint32_t v)
{
	for (int i = 0; i < 4; i++) h = (h ^ ((v >> (i * 8)) & 0xff)) * 16777619u;
	return h;
}

uint32_t MixText(uint32_t h, const std::string &text)
{
	for (char c : text) h = (h ^ static_cast<unsigned char>(c)) * 16777619u;
	return Mix(h, static_cast<uint32_t>(text.size()));
}

const uint32_t kFnvBasis = 2166136261u;
const int kOptionsPart = 8;

// What the countdown watches: one part per slot and one for the options, so that the log can say what changed.
RoomCountdownInput CountdownInput(const GameRoomSnapshot &s)
{
	RoomCountdownInput in;
	in.allReady = true;
	int humans = 0;
	for (const GameRoomSlot &slot : s.slots) {
		uint32_t h = kFnvBasis;
		h = Mix(h, slot.used);
		h = Mix(h, static_cast<uint32_t>(slot.type));
		h = MixText(h, slot.name);
		h = Mix(h, static_cast<uint32_t>(slot.color));
		h = Mix(h, static_cast<uint32_t>(slot.team));
		h = Mix(h, static_cast<uint32_t>(slot.race));
		h = Mix(h, static_cast<uint32_t>(slot.bonus));
		h = Mix(h, static_cast<uint32_t>(slot.nameSel));
		h = Mix(h, slot.exists);
		in.parts.push_back(h);
		if (slot.joining) in.blocked = true;
		if (!slot.used || slot.type != 3) continue;
		humans++;
		if (!slot.ready) in.allReady = false;
		if (!slot.exists) in.blocked = true;
	}
	if (!humans) in.allReady = false;
	uint32_t o = kFnvBasis;
	for (const GameRoomOption &opt : s.options) {
		o = Mix(o, static_cast<uint32_t>(opt.id));
		o = Mix(o, opt.value);
		o = Mix(o, static_cast<uint32_t>(opt.sel));
	}
	o = Mix(o, s.siteFlags);
	o = Mix(o, s.rules);
	o = Mix(o, s.randomMap);
	o = MixText(o, s.scenario);
	o = MixText(o, s.mode);
	in.parts.push_back(o);
	if (s.busy || s.picker) in.blocked = true;
	return in;
}

std::string CountdownReasonText(const CountdownStep &step)
{
	switch (step.reason) {
	case CountdownReason::NotReady: return "a player is not ready";
	case CountdownReason::Blocked: return "the game cannot start yet (a player is joining or the slots are changing)";
	case CountdownReason::Changed:
		return step.part >= 0 && step.part < kOptionsPart ? "slot " + std::to_string(step.part + 1) + " changed" : std::string("the game options changed");
	case CountdownReason::Host: return "the host stopped it";
	case CountdownReason::Remote: return "the game did not start";
	default: return "?";
	}
}

void CountdownSend(uint32_t seq, int ms)
{
	const bool shared = NetSendRoomCountdown(seq, ms);
	LogD("room", "countdown %u: %s %s", seq, ms >= 0 ? "start" : "cancel",
		shared ? "sent to the room" : "not sent (no channel of the mod in this room: only the host counts)");
}

void CountdownRoomClosed(bool host)
{
	bool cancel = false;
	uint32_t seq = 0;
	{
		std::lock_guard<std::mutex> lock(g_countdown.mx);
		cancel = host && g_countdown.clock.Counting();
		if (cancel) g_countdown.clock.HostCancel();
		seq = g_countdown.clock.Seq();
		g_countdown.clock.Reset();
	}
	if (cancel) {
		LogI("room", "countdown cancelled: the room closed");
		CountdownSend(seq, -1);
	}
}

void CountdownTick()
{
	GameRoomSnapshot s;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		s = g_snap;
	}
	const uint32_t now = GetTickCount();
	if (!g_dlg || !s.active || !s.online) {
		std::lock_guard<std::mutex> lock(g_countdown.mx);
		if (g_countdown.clock.Counting()) LogI("room", "countdown stopped: not in a network room");
		g_countdown.clock.Reset();
		return;
	}
	if (!s.host) {
		CountdownStep step;
		{
			std::lock_guard<std::mutex> lock(g_countdown.mx);
			step = g_countdown.clock.GuestStep(s.slots[s.localSlot & 7].ready, now);
		}
		if (step.event == CountdownEvent::Cancel) LogI("room", "countdown stopped here: %s", CountdownReasonText(step).c_str());
		return;
	}
	RoomCountdownInput in = CountdownInput(s);
	if (bool (*blocked)() = g_countdown.startBlocked.load()) {
		if (blocked()) in.blocked = true;
	}
	CountdownStep step;
	uint32_t seq = 0;
	{
		std::lock_guard<std::mutex> lock(g_countdown.mx);
		step = g_countdown.clock.HostStep(in, now, g_countdown.autoStart.load());
		seq = g_countdown.clock.Seq();
	}
	switch (step.event) {
	case CountdownEvent::Start:
		LogI("room", "countdown: everyone is ready; the game starts in %d s", kRoomCountdownMs / 1000);
		CountdownSend(seq, kRoomCountdownMs);
		AlertPlayerCountdown(reinterpret_cast<uintptr_t>(g_dlg));
		break;
	case CountdownEvent::Cancel:
		LogI("room", "countdown cancelled: %s", CountdownReasonText(step).c_str());
		CountdownSend(seq, -1);
		break;
	case CountdownEvent::Fire:
		LogI("room", "countdown finished: starting the game");
		Click(Button(g_dlg, 0x9006));
		break;
	default: break;
	}
}

void __fastcall HookOnShow(void *dlg)
{
	g_origOnShow(dlg);
	CivsOnRoomShown(dlg);
	{
		std::lock_guard<std::mutex> lock(g_countdown.mx);
		g_countdown.clock.Reset();
	}
	g_dlg = dlg;
	++g_roomEpoch;
	g_guestSessions = {};
	GameRoomChatClear();
	g_civResetGate = CivResetGate();
	g_optionsLogged = false;
	g_optionsSeenFor = nullptr;
	g_optionsRestoredFor = nullptr;
	g_scenarioSeenFor = nullptr;
	g_scenarioCheckedFor = nullptr;
	g_siteFlags = LoadRoomFlags("Sites", 0) & kSiteMask;
	g_ruleFlags = LoadRoomRules();
	g_keepAsked = false;
	g_prefsKept = false;
	g_lockOn = false;
	LogI("room", "open (managed by the mod's interface)");
}

void __fastcall HookDtor(void *dlg)
{
	bool restore = false;
	if (dlg == g_dlg) {
		restore = g_prefsKept;
		g_prefsKept = false;
		g_lockOn = false;
		g_keepAsked = false;
		g_dlg = nullptr;
		bool host = false;
		{
			std::lock_guard<std::mutex> lock(g_lock);
			host = g_snap.host;
		}
		CountdownRoomClosed(host);
		std::lock_guard<std::mutex> lock(g_lock);
		g_snap = GameRoomSnapshot();
		g_actions.clear();
		LogI("room", "closed");
	}
	g_origDtor(dlg);
	if (restore) RestoreProfileRoom();
}

std::string FileStemOf(const char *path)
{
	std::string s = path ? path : "";
	for (char &c : s) c = c == '\\' ? '/' : static_cast<char>(tolower(static_cast<unsigned char>(c)));
	const size_t slash = s.find_last_of('/');
	if (slash != std::string::npos) s = s.substr(slash + 1);
	if (s.size() > 5 && s.compare(s.size() - 5, 5, ".bfhp") == 0) s.resize(s.size() - 5);
	return s;
}

// LoadGameInfoFromFile mounts each scenario and reads its game.xml, map.xml and the 16 player files: for every file of Scenarios, in
// CVXUIScenarioPicker::FillScenarioList (006f9b30), the room stopped until all were read. While it fills, a file other than the one
// offered is refused at once (a non-null result is an error: FillScenarioList leaves it out); its other callers are left alone.
const char *__cdecl HookLoadGameInfo(const char *path, void *info, void *players, void *extra)
{
	if (g_filling) {
		if (!g_loggedFillPath) {
			g_loggedFillPath = true;
			LogD("room", "scenario selector: the game names its files as \"%s\"", path ? path : "");
		}
		if (g_fillOnly.empty() || FileStemOf(path) != g_fillOnly) return "skipped by the mod's selector";
	}
	return g_origLoadGameInfo(path, info, players, extra);
}

void __fastcall HookPickerFill(void *picker)
{
	g_filling = true;
	g_origPickerFill(picker);
	g_filling = false;
}

int __fastcall HookPickerOnShow(void *picker)
{
	g_fillOnly.clear();
	g_pickerRefused.clear();
	const int r = g_origPickerOnShow(picker);
	g_picker = picker;
	LogI("room", "scenario selector open");
	return r;
}

void __fastcall HookPickerDtor(void *picker)
{
	if (picker == g_picker) g_picker = nullptr;
	g_origPickerDtor(picker);
}

typedef int(__fastcall *ApplyToGame_t)(void *self, void *edx, char *opts);
typedef unsigned(__cdecl *AskYesNo_t)(const char *text);
ApplyToGame_t g_origApplyToGame = nullptr;
AskYesNo_t g_origAskYesNo = nullptr;
char *g_applyOpts = nullptr;

typedef void(__fastcall *SetSlotInfo_t)(void *room, void *edx, unsigned slot, const char *name, int *type, unsigned *color, int *ready, int *race, int *team, int *extra);
SetSlotInfo_t g_origSetSlotInfo = nullptr;
int g_keptRaces = 0;

void __fastcall HookSetSlotInfo(void *room, void *edx, unsigned slot, const char *name, int *type, unsigned *color, int *ready, int *race, int *team, int *extra)
{
	if (g_applyOpts && race && slot < 8 && !strcmp(static_cast<char *>(room) + 0x114, g_applyOpts + 0x90)) {
		const char *currentName = nullptr;
		int currentType = 0, currentColor = 0, currentReady = 0, currentRace = 0, currentTeam = 0, currentExtra = 0;
		if (reinterpret_cast<GetSlotInfo_t>(addr::kGetSlotInfo)(room, nullptr, static_cast<int>(slot), &currentName, &currentType, &currentColor, &currentReady, &currentRace, &currentTeam,
				&currentExtra) &&
			currentRace != *race) {
			g_keptRaces++;
			*race = currentRace;
		}
	}
	g_origSetSlotInfo(room, edx, slot, name, type, color, ready, race, team, extra);
}

void LogApplied(const char *opts)
{
	const bool random = *reinterpret_cast<const int *>(opts + 0x18) != 0;
	const unsigned positions = *reinterpret_cast<const unsigned short *>(opts + 0x48);
	char mapName[0x20] = {};
	if (random) strncpy_s(mapName, opts + 0x24, _TRUNCATE);
	char mode[0x21] = {};
	strncpy_s(mode, opts + 0x60, _TRUNCATE);
	void *dialog = *reinterpret_cast<void **>(addr::kGameOptionsDialog);
	void *sizeCombo = dialog ? Combo(dialog, kMapSizeCombo) : nullptr;
	const int size = sizeCombo ? ComboSel(sizeCombo) : -1;
	char line[300];
	sprintf_s(line, "%s%s, size %d, %u positions, mode \"%s\", flags 0x%x, speed %d, %u mods loaded", random ? "random map " : "scenario", random ? mapName : "", size,
		positions, mode, *reinterpret_cast<const unsigned *>(opts + 0x34), *reinterpret_cast<const int *>(opts + kOptGameSpeed),
		static_cast<unsigned>(ModsMountedProfile().mods.size()));
	static std::string last;
	if (last == line) return;
	last = line;
	LogI("room", "options applied: %s", line);
}

int __fastcall HookApplyToGame(void *self, void *edx, char *opts)
{
	char *prev = g_applyOpts;
	g_applyOpts = opts;
	g_keptRaces = 0;
	const int r = g_origApplyToGame(self, edx, opts);
	g_applyOpts = prev;
	if (g_keptRaces) LogD("room", "applying the options kept the civilization of %d slots instead of the map's default", g_keptRaces);
	if (r && opts) {
		unsigned &flags = *reinterpret_cast<unsigned *>(opts + 0x34);
		const bool random = *reinterpret_cast<int *>(opts + 0x18) != 0;
		const unsigned rules = g_lockOn ? g_lockRules : g_ruleFlags, sites = g_lockOn ? g_lockSites : g_siteFlags;
		flags = (flags & ~(kSiteMask | kRuleMask)) | (random ? sites : 0) | (rules & (random ? ~0u : ~kSeasonBits));
		// OnApply (006f6320) publishes this block after ApplyToGame; its +0x5c becomes the game's speed (TVXGameSettings +0xd98).
		int &speed = *reinterpret_cast<int *>(opts + kOptGameSpeed);
		if (g_lockOn && speed != g_lockSpeed) {
			LogI("room", "the room had the game speed %d; it is played at the league's, %d", speed, g_lockSpeed);
			speed = g_lockSpeed;
		}
		else if (!g_lockOn && GameRoomSpeed() != kRoomSpeedProfile) speed = GameRoomSpeed();
		// Builds of 2026-11-28 saved the options' slider (1 to 100) in the profile, which the game would take as the pace.
		if (speed != -1 && (speed < kRoomSpeedMin || speed > kRoomSpeedMax)) {
			LogW("room", "the room had the game speed %d, not a pace: it is played at the normal speed", speed);
			speed = -1;
		}
		if (!NetMultiplayerSaveLoading()) GameModeApplyOptions(opts);
		LogApplied(opts);
	}
	return r;
}

unsigned g_pendingRules = 0;
DWORD g_pendingRulesTick = 0;
bool g_gameRunning = false;
// The game being played came from the room.
bool g_roomGame = false;

unsigned PeekGameRules()
{
	unsigned savedRules = 0;
	unsigned long savedTick = 0;
	const bool haveSaved = ModRulesFromSavePeek(savedRules, savedTick) && static_cast<int>(GetTickCount() - savedTick) < 120000;
	if (haveSaved && (!g_pendingRulesTick || static_cast<int>(savedTick - g_pendingRulesTick) > 0)) return savedRules & kRuleMask;
	if (g_pendingRulesTick && static_cast<int>(GetTickCount() - g_pendingRulesTick) < 120000) return g_pendingRules;
	if (NetRejoinLoading()) return NetRoomRules() & kRuleMask;
	return 0;
}

typedef void *(__fastcall *CreateWorldCore_t)(void *game, void *edx, void *helper, unsigned a, int b, unsigned c, unsigned d);
CreateWorldCore_t g_origCreateWorldCore = nullptr;

void *__fastcall HookCreateWorldCore(void *game, void *edx, void *helper, unsigned a, int b, unsigned c, unsigned d)
{
	if (!ModRulesActive()) {
		const unsigned late = PeekGameRules();
		if (late) {
			unsigned consumed = 0;
			unsigned long tick = 0;
			ModRulesFromSaveTake(consumed, tick);
			ModRulesSetActive(late);
			LogI("room", "game rules: 0x%x (the saved game, read after the game started)", late);
		}
	}
	for (const ModOption &o : ModOptions()) {
		if (o.id != kSeasonOptionId) continue;
		const unsigned active = ModRulesActive();
		int choice = ModOptionGet(o, active ? active : PeekGameRules());
		if (choice < 0 || choice > 2) choice = 0;
		LogD("room", "world creation: season option %d, season of the game %d", choice, *reinterpret_cast<int *>(static_cast<char *>(game) + 0x174));
		if (choice > 0) {
			*reinterpret_cast<int *>(static_cast<char *>(game) + 0x174) = choice + 1;
			LogI("room", "season of the game: %s", choice == 1 ? "autumn" : "winter");
		}
		break;
	}
	return g_origCreateWorldCore(game, edx, helper, a, b, c, d);
}

typedef void(__fastcall *BuildSettings_t)(void *dlg, void *edx, void *settings);
BuildSettings_t g_origBuildSettings = nullptr;

// The first profile the room offers for an AI (FillAIProfileCombo skips "_..." and "default"), or -1.
int FirstOfferedAiProfile(const char *begin, int count)
{
	for (int i = 0; i < count && i < 127; ++i) {
		const char *s = begin + i * 0x1c;
		const unsigned size = *reinterpret_cast<const unsigned *>(s + 0x14), capacity = *reinterpret_cast<const unsigned *>(s + 0x18);
		const char *name = capacity < 16 ? s + 4 : *reinterpret_cast<const char *const *>(s + 4);
		if (!name || !size || size > 64 || name[0] == '_' || (size == 7 && _strnicmp(name, "default", 7) == 0)) continue;
		return i;
	}
	return -1;
}

// BuildGameSettings copies, for every AI row, the name of the profile its index points to in g_aiProfileList; an index outside the
// list reads freed memory and crashes the start. Seen after the room's options were applied again in a scenario room (8 positions).
void GuardAiProfiles(void *dlg)
{
	__try {
		const char *begin = *reinterpret_cast<const char *const *>(addr::kAiProfilesBegin);
		const char *end = *reinterpret_cast<const char *const *>(addr::kAiProfilesEnd);
		const int count = begin && end > begin ? static_cast<int>((end - begin) / 0x1c) : 0;
		// CVXUIMultiplayerGame +0xd8: per row, char[8], the index of its AI profile.
		signed char *profiles = static_cast<signed char *>(dlg) + 0xd8;
		LogD("room", "start: AI profile per row %d %d %d %d %d %d %d %d of %d", profiles[0], profiles[1], profiles[2], profiles[3], profiles[4], profiles[5], profiles[6], profiles[7], count);
		int fallback = -2;
		for (int row = 0; row < 8; ++row) {
			if (profiles[row] >= 0 && profiles[row] < count) continue;
			if (fallback == -2) fallback = FirstOfferedAiProfile(begin, count);
			if (fallback < 0) {
				LogE("room", "start: row %d has AI profile %d but the game lists %d profiles, and none can stand in for it", row, profiles[row], count);
				continue;
			}
			LogW("room", "start: row %d had AI profile %d, outside the %d profiles of the game; it plays with profile %d", row, profiles[row], count, fallback);
			profiles[row] = static_cast<signed char>(fallback);
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		LogE("room", "start: the AI profiles of the rows could not be read");
	}
}

void __fastcall HookBuildSettings(void *dlg, void *edx, void *settings)
{
	GuardAiProfiles(dlg);
	CivsBuildBegin();
	g_origBuildSettings(dlg, edx, settings);
	CivsBuildEnd(settings);
	if (!NetMultiplayerSaveLoading()) GameModeApplySettings(static_cast<char *>(settings));
	// Only a room with a network session has the addresses.
	if (settings && *reinterpret_cast<void **>(static_cast<char *>(dlg) + 0x8228)) NetFixSeatAddresses(*static_cast<char **>(settings));
	const char *opts = reinterpret_cast<const char *>(reinterpret_cast<GetGameOptions_t>(addr::kGetGameOptions)(dlg));
	const unsigned rules = opts ? *reinterpret_cast<const unsigned *>(opts + 0x34) & kRuleMask : 0;
	g_pendingRules = rules;
	g_pendingRulesTick = GetTickCount() | 1;
	if (g_gameRunning) ModRulesSetActive(rules);
	LogI("room", "game rules: (room) 0x%x%s", rules, g_gameRunning ? " (a game was in progress)" : "");
}

typedef long(__fastcall *EnvGetInt_t)(void *env, void *edx, const char *key);
EnvGetInt_t g_origEnvGetInt = nullptr;

long __fastcall HookEnvGetInt(void *env, void *edx, const char *key)
{
	if (key) {
		// The stock script's IsMultiplayer() tests for remote peers, which can disappear mid-match.
		const bool stockLock = strcmp(key, "IR_RoomAttachmentLocked") == 0;
		const bool lock = stockLock || strcmp(key, "GM_LockedAttachment") == 0 || strcmp(key, "modo") == 0;
		if (lock || strcmp(key, "GM_FreeAttachment") == 0) {
			const std::optional<bool> freeAttach = GameIsMultiplayer() ?
				std::optional<bool>((ModRulesActive() & kRuleFreeAttach) != 0) : GameReplayRules().freeAttach;
			if (freeAttach.has_value()) return lock ? !*freeAttach : *freeAttach;
			if (stockLock) return 0;
		}
	}
	return g_origEnvGetInt(env, edx, key);
}

typedef void(__fastcall *ThisVoid_t)(void *self);
ThisVoid_t g_origDiplomacyExecute = nullptr, g_origDiplomacyApply = nullptr;

// CVXDiplomacyChange (004e5f80): +0xc the player who grants, +0x10 the one granted (-1: allied victory, +0x18), +0x14 the permissions.
// Locked, the diplomacy keeps only its ceasefire: changing it mid-game was the exploit (training a hero on a stronger ally, a forum
// saved by a sudden peace), while shared control, supplies and vision stay each player's to give. Every computer runs the command
// with the same rule, so all of them keep the same ceasefire.
void __fastcall HookDiplomacyExecute(void *cmd)
{
	char *c = static_cast<char *>(cmd);
	const int from = *reinterpret_cast<int *>(c + 0xc), to = *reinterpret_cast<int *>(c + 0x10);
	char *game = *reinterpret_cast<char **>(addr::kGame);
	if ((ModRulesActive() & kRuleLockDiplomacy) && game && from >= 0 && from < 16 && to >= 0 && to < 16) {
		const unsigned now = Field<unsigned>(layout::PlayerAt(game, from), layout::kPlayerDiplomacy + to * 4);
		unsigned &asked = *reinterpret_cast<unsigned *>(c + 0x14);
		const unsigned kept = (asked & ~diplomacy::kCeasefire) | (now & diplomacy::kCeasefire);
		if (kept != asked) {
			LogW("room", "rules: player %d's ceasefire towards player %d kept as it was (ceasefire locked)", from, to);
			asked = kept;
		}
	}
	g_origDiplomacyExecute(cmd);
}

void __fastcall HookDiplomacyApply(void *dlg)
{
	g_origDiplomacyApply(dlg);
}

unsigned __cdecl HookAskYesNo(const char *text)
{
	if (g_dlg && g_applyOpts && text && strstr(text, "does not support that number of players")) {
		const unsigned positions = *reinterpret_cast<unsigned short *>(g_applyOpts + 0x48);
		std::vector<std::string> names;
		for (int i = 0; i < 8; i++) {
			const char *name = nullptr;
			int type = 0, color = 0, ready = 0, race = 0, team = 0xff, extra = 0;
			if (!reinterpret_cast<GetSlotInfo_t>(addr::kGetSlotInfo)(g_dlg, nullptr, i, &name, &type, &color, &ready, &race, &team, &extra)) continue;
			const unsigned char mark = *reinterpret_cast<unsigned char *>(g_applyOpts + 0x2c + i);
			if (type == 3 && (mark == 1 || static_cast<unsigned>(i) >= positions)) names.push_back(name ? name : "");
		}
		LogW("room", "the new map is for %u players; %u do not fit", positions, static_cast<unsigned>(names.size()));
		const bool yes = UiAskDropPlayers(names, static_cast<int>(positions));
		LogI("room", "new map with fewer places: %s", yes ? "those who do not fit are removed and the map is used" : "the map is left as it was");
		return yes ? 1 : 0;
	}
	return g_origAskYesNo(text);
}

typedef void(__fastcall *RefreshOptions_t)(void *room);
typedef void *(__cdecl *CreateSettings_t)(int *path, int *out, int type, void *xml);
RefreshOptions_t g_origRefreshOptions = nullptr;
CreateSettings_t g_origCreateSettings = nullptr;
DWORD g_refreshThread = 0;

int RaceIdToSlotChoice(int id)
{
	static const int kChoice[10] = {2, 0, 4, 3, 1, 7, 6, 5, 8, 9};
	return id >= 0 && id < 10 ? kChoice[id] : id;
}

const GameMode *CurrentMode()
{
	if (!g_dlg) return nullptr;
	const char *ro = reinterpret_cast<const char *>(reinterpret_cast<GetGameOptions_t>(addr::kGetGameOptions)(g_dlg));
	if (!ro) return nullptr;
	char key[0x21] = {};
	memcpy(key, ro + 0x60, 0x20);
	return GameModeFor(key);
}

bool LockedByMode(int id)
{
	const GameMode *mode = CurrentMode();
	if (!GameModeLocksOption(mode, id)) return false;
	LogD("room", "option 0x%x is fixed by the mode \"%s\"; not changed", id, mode->key.c_str());
	return true;
}

const int kSharedSupportOption = 0x1009;
const int kMapTypeOption = 0x1000;
const int kStartingGoldOption = 0x1005;

std::string OptionKey(int id)
{
	char key[16];
	sprintf_s(key, "%x", id);
	return key;
}

std::string LoadRoomOption(int id)
{
	char value[1024] = {};
	GetPrivateProfileStringA(kOptionsSection, OptionKey(id).c_str(), "", value, sizeof(value), RoomIniPath().c_str());
	return RoomPrefDecode(value);
}

void SelectDefaultGold(void *gold)
{
	const std::vector<std::string> items = ComboItems(gold);
	for (size_t i = 0; i < items.size(); i++) {
		if (_stricmp(items[i].c_str(), "Por defecto") != 0 && _stricmp(items[i].c_str(), "Default") != 0) continue;
		if (ComboSel(gold) != static_cast<int>(i)) SelectCombo(gold, static_cast<int>(i));
		return;
	}
}

void RestoreRoomOption(void *opts, const OptionDef &d)
{
	const std::string saved = LoadRoomOption(d.id);
	if (d.checkbox) {
		void *button = Button(opts, d.id);
		if (button && !saved.empty() && Checked(button) != (saved == "1")) ToggleCheck(button);
		return;
	}
	void *combo = Combo(opts, d.id);
	if (!combo) return;
	if (saved.empty()) {
		if (d.id == kStartingGoldOption) SelectDefaultGold(combo);
		return;
	}
	// Item 0 of the map type is the predefined map, which depends on the scenario the game is still holding from this session.
	if (d.id == kMapTypeOption && ComboSel(combo) == 0) return;
	const int index = RoomPrefItemIndex(ComboItems(combo), saved);
	if (index < 0 || index == ComboSel(combo)) return;
	if (d.id == kMapSizeCombo) {
		void *typeCombo = Combo(opts, kMapTypeOption);
		bool fits[kMapSizes];
		if (!typeCombo || !SizesOfMapType(opts, typeCombo, ComboSel(typeCombo), fits) || index >= kMapSizes || !fits[index]) return;
	}
	SelectCombo(combo, index);
}

void SaveRoomOption(void *opts, const OptionDef &d)
{
	std::string value;
	if (d.checkbox) {
		void *button = Button(opts, d.id);
		if (!button) return;
		value = Checked(button) ? "1" : "0";
	}
	else {
		void *combo = Combo(opts, d.id);
		const std::vector<std::string> items = ComboItems(combo);
		const int selected = ComboSel(combo);
		if (selected < 0 || selected >= static_cast<int>(items.size())) return;
		if (d.id == kMapTypeOption && selected == 0) return;
		value = items[selected];
	}
	std::string &last = g_savedOptions[d.id];
	if (last == value) return;
	last = value;
	WritePrivateProfileStringA(kOptionsSection, OptionKey(d.id).c_str(), RoomPrefEncode(value).c_str(), RoomIniPath().c_str());
}

// Waits one tick after the room opens: a room for a saved game only says so after the first one, and its options are not the player's.
void RoomOptionsTick()
{
	void *opts = *reinterpret_cast<void **>(addr::kGameOptionsDialog);
	if (!g_dlg || !opts || g_prefsKept || !reinterpret_cast<IntThis_t>(addr::kIsHostOrOffline)(g_dlg) || NetMultiplayerSaveLoading() || NetRejoinLoading()) return;
	if (g_optionsSeenFor != g_dlg) {
		g_optionsSeenFor = g_dlg;
		return;
	}
	const bool restore = g_optionsRestoredFor != g_dlg;
	g_optionsRestoredFor = g_dlg;
	for (const OptionDef &d : kOptions) {
		if (d.id == kSharedSupportOption || GameModeLocksOption(CurrentMode(), d.id)) continue;
		if (restore) RestoreRoomOption(opts, d);
		else SaveRoomOption(opts, d);
	}
}

// The game keeps the scenario chosen in an earlier room of this session, even if a content pack that brought it is gone by now.
// Waits one tick after the room opens: a room for a saved game only says so after the first one, and it chooses its own map.
void ReplaceMissingScenario()
{
	if (!g_dlg || g_scenarioCheckedFor == g_dlg || NetMultiplayerSaveLoading() || NetRejoinLoading()) return;
	if (g_scenarioSeenFor != g_dlg) {
		g_scenarioSeenFor = g_dlg;
		return;
	}
	g_scenarioCheckedFor = g_dlg;
	std::string scenario;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_snap.scenarioMissing || g_snap.scenario.empty()) return;
		scenario = g_snap.scenario;
	}
	void *opts = *reinterpret_cast<void **>(addr::kGameOptionsDialog);
	void *mapType = Combo(opts, 0x1000);
	if (!opts || !mapType || ComboItems(mapType).size() < 2) {
		LogW("room", "the chosen scenario \"%s\" no longer exists and there is no random map to use instead", scenario.c_str());
		return;
	}
	SelectCombo(mapType, 1);
	LogI("room", "the chosen scenario \"%s\" no longer exists; a random map is chosen instead", scenario.c_str());
	std::lock_guard<std::mutex> lock(g_lock);
	g_replacedScenario = ScenarioName(scenario);
}

void EnforceModeRaces()
{
	if (!g_dlg || NetMultiplayerSaveLoading()) return;
	if (!reinterpret_cast<IntThis_t>(addr::kIsHostOrOffline)(g_dlg)) return;
	const GameMode *mode = CurrentMode();
	if (mode && mode->civs.empty()) mode = nullptr;
	const bool sets = !CivRoomSets().empty();
	if (!mode && !sets) return;
	char *choice = static_cast<char *>(g_dlg) + 0xa8;
	const int kRandomRace = 8;
	std::vector<int> races(8, -1);
	void *combos[8] = {};
	for (int i = 0; i < 8; i++) {
		const char *name = nullptr;
		int type = 0, color = 0, ready = 0, race = 0, team = 0xff, extra = 0;
		if (!reinterpret_cast<GetSlotInfo_t>(addr::kGetSlotInfo)(g_dlg, nullptr, i, &name, &type, &color, &ready, &race, &team, &extra) || (type != 1 && type != 3)) continue;
		// A scenario map fixes the civilization of its slots (EnforceFixedRaces); the others follow the room's sets and mode.
		if (*reinterpret_cast<int *>(static_cast<char *>(g_dlg) + 0x9c) == 0 && g_scenarioRace[i] >= 0) continue;
		// The stored choice only follows the game's own civilizations: for a mod's it stays at 0 while the dropdown holds the real item.
		combos[i] = Combo(g_dlg, ((i + 1) << 12) | 0x22);
		const int shownItem = ComboSel(combos[i]);
		races[i] = CivsRaceOfRoomItem(shownItem >= 0 ? shownItem : static_cast<unsigned char>(choice[i]));
	}
	const bool tell = g_civResetGate.Look(static_cast<size_t>(std::count_if(races.begin(), races.end(), [](int r) { return r >= 0; })));
	// A civilization the sets no longer allow goes back to Random (a player or an AI alike); one the mode does not allow, to the first the mode does.
	const std::vector<int> leaving = sets ? CivsSlotsToReset(races) : std::vector<int>();
	std::string told;
	for (int i = 0; i < 8; i++) {
		const int now = races[i];
		const bool outOfSets = std::find(leaving.begin(), leaving.end(), i) != leaving.end();
		if (now < 0 || (!outOfSets && (!mode || GameModeAllows(*mode, now)))) continue;
		int item = -1;
		if (outOfSets) {
			item = CivsRoomItemOfRace(kRandomRace);
		}
		else {
			for (int shown : CivsRoomOrder(10 + static_cast<int>(CivsList().size()))) {
				const int race = CivsRaceOfRoomItem(shown);
				if (race >= 0 && (!mode || GameModeAllows(*mode, race)) && CivsRoomAllows(race)) {
					item = shown;
					break;
				}
			}
			if (item < 0 && mode) item = CivsRoomItemOfRace(GameModeFirstAllowed(*mode, false));
		}
		if (item < 0) continue;
		LogI("room", "slot %d: the room does not allow civilization %d; it is changed to %d", i + 1, now, CivsRaceOfRoomItem(item));
		choice[i] = static_cast<char>(item);
		reinterpret_cast<UpdateRow_t>(addr::kUpdateSlotRow)(g_dlg, nullptr, static_cast<unsigned>(i));
		// The dropdown is what the room shows and sends; changing the stored choice alone does not move it.
		SelectCombo(combos[i], item);
		if (outOfSets) told += (told.empty() ? "" : ", ") + std::to_string(i + 1);
	}
	if (!told.empty() && !tell) LogI("room", "new room: slot(s) %s start on a civilization the room's sets do not allow; they are set to Random", told.c_str());
	static DWORD toldAt = 0;
	if (!told.empty() && tell && GetTickCount() - toldAt > 2000) {
		toldAt = GetTickCount();
		UiToast(TrFmt("Slots set back to Random, their civilization is no longer allowed in the room: %s", {told}));
	}
}

void EnforceFixedRaces()
{
	if (!g_dlg || *reinterpret_cast<int *>(static_cast<char *>(g_dlg) + 0x9c) != 0) return;
	char *choice = static_cast<char *>(g_dlg) + 0xa8;
	const unsigned positions = RoomPositions(g_dlg);
	std::string scenario;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		scenario = g_snap.scenario;
	}
	const RowMap rows = RowPlayers(scenario, positions);
	for (int i = 0; i < static_cast<int>(positions); i++) {
		const int player = rows.player[i];
		const int want = player >= 0 ? g_scenarioRace[player] : -1;
		if (want < 0 || choice[i] == want) continue;
		static int logged = 0;
		if (logged++ < 12) LogD("room", "slot %d has the map's fixed civilization (%d); setting it again (was %d)", i + 1, want, static_cast<int>(choice[i]));
		choice[i] = static_cast<char>(want);
		reinterpret_cast<UpdateRow_t>(addr::kUpdateSlotRow)(g_dlg, nullptr, static_cast<unsigned>(i));
	}
}

void *__cdecl HookCreateSettings(int *path, int *out, int type, void *xml)
{
	void *result = g_origCreateSettings(path, out, type, xml);
	if (!result && out && *out && g_refreshThread == GetCurrentThreadId()) {
		char *settings = reinterpret_cast<char *>(*out);
		char line[128] = "";
		for (int i = 0; i < 8; i++) {
			int *race = &At<int>(layout::SettingsEntry(settings, i), layout::kEntryRace);
			const int id = *race;
			*race = RaceIdToSlotChoice(id);
			g_scenarioRace[i] = *race >= 0 && *race < 8 ? *race : -1;
			sprintf_s(line + strlen(line), sizeof(line) - strlen(line), "%s%d>%d", i ? " " : "", id, *race);
		}
		static int logged = 0;
		if (logged++ < 8) LogD("room", "scenario civilizations per slot (identifier>dropdown): %s", line);
	}
	return result;
}

void __fastcall HookRefreshOptions(void *room)
{
	for (int &fixed : g_scenarioRace) fixed = -1;
	g_refreshThread = GetCurrentThreadId();
	g_origRefreshOptions(room);
	g_refreshThread = 0;
	if (room && *reinterpret_cast<int *>(static_cast<char *>(room) + 0x9c) == 0) {
		const unsigned char *marks = reinterpret_cast<const unsigned char *>(static_cast<char *>(room) + 0x84 + 0x2c);
		const unsigned positions = *reinterpret_cast<unsigned short *>(static_cast<char *>(room) + 0xcc);
		char line[192];
		sprintf_s(line, "positions %u; control per slot %u %u %u %u %u %u %u %u; fixed civilization per slot %d %d %d %d %d %d %d %d", positions,
			marks[0], marks[1], marks[2], marks[3], marks[4], marks[5], marks[6], marks[7], g_scenarioRace[0], g_scenarioRace[1], g_scenarioRace[2],
			g_scenarioRace[3], g_scenarioRace[4], g_scenarioRace[5], g_scenarioRace[6], g_scenarioRace[7]);
		static std::string last;
		if (last != line) {
			last = line;
			LogD("room", "preset map: %s", line);
		}
	}
}

}

namespace {
// A local network room has no Steam lobby: its chat is the game's own, which CNGameShell sends to the other players and the
// network callback shows with PostChatAsSlot (CNGameShellUiCallback, event 5), in a chat the mod's interface hides.
typedef void *(__fastcall *ShellSendChat_t)(void *shell, void *edx, const char *text, int to, int length);
typedef void(__fastcall *PostChatAsSlot_t)(void *dlg, void *edx, int slot, const char *text);
PostChatAsSlot_t g_origPostChat = nullptr;
std::mutex g_chatLock;
std::vector<GameRoomChatLine> g_chatLines;
uint32_t g_chatSerial = 0;
std::deque<std::pair<std::string, DWORD>> g_chatSent;
LanReadyNotice g_lanReadyNotice;
uint64_t g_lanReadySent = 0;
const size_t kChatMax = 200;

int LocalMinute()
{
	SYSTEMTIME t;
	GetLocalTime(&t);
	return t.wHour * 60 + t.wMinute;
}

void AddChatLine(const std::string &who, const std::string &text)
{
	std::lock_guard<std::mutex> lock(g_chatLock);
	g_chatLines.push_back({who, text, LocalMinute(), GetTickCount()});
	g_chatSerial++;
	if (g_chatLines.size() > 300) g_chatLines.erase(g_chatLines.begin());
}

// The name of the slot's player, as PostChatAsSlot reads it: the shell's player record of the slot's id (0x21 bytes each).
const char *ChatSlotName(void *dlg, int slot)
{
	__try {
		char *shell = *reinterpret_cast<char **>(static_cast<char *>(dlg) + 0x8228);
		if (!shell || slot < 0 || slot > 7) return nullptr;
		const int id = *(static_cast<char *>(dlg) + 0xa0 + slot);
		char *record = *reinterpret_cast<char **>(shell + 8) + id * 0x21;
		if (!*reinterpret_cast<int *>(record + 4)) return nullptr;
		return *reinterpret_cast<const char **>(record);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return nullptr;
	}
}

void __fastcall HookPostChat(void *dlg, void *edx, int slot, const char *text)
{
	g_origPostChat(dlg, edx, slot, text);
	if (dlg != g_dlg || !text || !*text) return;
	const char *name = ChatSlotName(dlg, slot);
	std::string line(text, strnlen(text, kChatMax));
	{
		std::lock_guard<std::mutex> lock(g_chatLock);
		const DWORD now = GetTickCount();
		if (g_lanReadyNotice.Read(g_roomEpoch, g_nativeChatSender, line, now) &&
			(line.empty() || slot == reinterpret_cast<IntThis_t>(addr::kGetLocalSlot)(dlg))) return;
		while (!g_chatSent.empty() && now - g_chatSent.front().second > 5000) g_chatSent.pop_front();
		for (auto it = g_chatSent.begin(); it != g_chatSent.end(); ++it) {
			if (it->first != line) continue;
			g_chatSent.erase(it);
			return;
		}
	}
	AddChatLine(name ? name : "?", line);
}

void RememberSentChat(const std::string &who, const std::string &line)
{
	AddChatLine(who, line);
	std::lock_guard<std::mutex> lock(g_chatLock);
	g_chatSent.push_back({line, GetTickCount()});
}

bool SendChatNow(void *shell, const std::string &line)
{
	// CNGameShell broadcasts as the local player, counts the bytes and returns null when every send succeeded.
	return reinterpret_cast<ShellSendChat_t>(addr::kShellSendChat)(shell, nullptr, line.c_str(), 0xffff, 0xffff) == nullptr;
}

void *ReadyRequestShell(uint64_t roomEpoch)
{
	if (!g_dlg || g_roomEpoch != roomEpoch || g_gameRunning || g_prefsKept || g_keepAsked || g_lockOn ||
		!reinterpret_cast<IntThis_t>(addr::kIsHostOrOffline)(g_dlg)) return nullptr;
	return *reinterpret_cast<void **>(static_cast<char *>(g_dlg) + 0x8228);
}
}

void GameRoomSendChat(const std::string &who, const std::string &text)
{
	if (text.empty()) return;
	const std::string line = text.substr(0, kChatMax);
	RememberSentChat(who, line);
	Queue([line] {
		if (!g_dlg) return;
		void *shell = *reinterpret_cast<void **>(static_cast<char *>(g_dlg) + 0x8228);
		if (!shell) {
			LogW("room", "chat: no network game to send it through");
			return;
		}
		SendChatNow(shell, line);
	});
}

bool GameRoomSendReadyWarningNow(uint64_t roomEpoch, const std::string &text)
{
	void *shell = ReadyRequestShell(roomEpoch);
	const std::string line = kLanReadyStart + text;
	if (!shell || text.empty() || line.size() > kChatMax) return false;
	g_lanReadySent = roomEpoch;
	if (!SendChatNow(shell, line)) return false;
	const int local = reinterpret_cast<IntThis_t>(addr::kGetLocalSlot)(g_dlg);
	const char *name = ChatSlotName(g_dlg, local);
	AddChatLine(name ? name : "?", text);
	return true;
}

void GameRoomEndReadyWarningNow(uint64_t roomEpoch)
{
	if (!roomEpoch || g_lanReadySent != roomEpoch) return;
	g_lanReadySent = 0;
	if (void *shell = ReadyRequestShell(roomEpoch)) SendChatNow(shell, kLanReadyEnd);
}

int GameRoomLanReadyLeftMs(uint64_t roomEpoch)
{
	std::lock_guard<std::mutex> lock(g_chatLock);
	return g_lanReadyNotice.LeftMs(roomEpoch, GetTickCount());
}

void GameRoomChatClear()
{
	std::lock_guard<std::mutex> lock(g_chatLock);
	g_chatLines.clear();
	g_chatSent.clear();
	g_lanReadyNotice = {};
	g_lanReadySent = 0;
	g_chatSerial++;
}

std::vector<GameRoomChatLine> GameRoomChat(uint32_t &serial)
{
	std::lock_guard<std::mutex> lock(g_chatLock);
	serial = g_chatSerial;
	return g_chatLines;
}

void GameRoomInstall(bool knownExe)
{
	if (!knownExe) return;
	g_trackGuestSessions = HookFunction(addr::kNetUiCallback, &HookNetUiCallback, &g_origNetUiCallback);
	if (!g_trackGuestSessions) {
		LogW("room", "ready requests disabled: cannot track room connections");
	}
	if (!HookFunction(addr::kPostChatAsSlot, &HookPostChat, &g_origPostChat)) LogW("room", "chat: local network rooms cannot show the chat");
	const bool ok = HookFunction(addr::kMpGameOnShow, &HookOnShow, &g_origOnShow) &&
		HookFunction(addr::kMpGameDtor, &HookDtor, &g_origDtor) &&
		HookFunction(addr::kPickerOnShow, &HookPickerOnShow, &g_origPickerOnShow) &&
		HookFunction(addr::kPickerFillList, &HookPickerFill, &g_origPickerFill) &&
		HookFunction(addr::kLoadGameInfoFromFile, &HookLoadGameInfo, &g_origLoadGameInfo) &&
		HookFunction(addr::kPickerDtor, &HookPickerDtor, &g_origPickerDtor) &&
		HookFunction(addr::kSetSlotInfo, &HookSetSlotInfo, &g_origSetSlotInfo) &&
		HookFunction(addr::kApplyToGame, &HookApplyToGame, &g_origApplyToGame) &&
		HookFunction(addr::kAskYesNo, &HookAskYesNo, &g_origAskYesNo) &&
		HookFunction(addr::kBuildSettings, &HookBuildSettings, &g_origBuildSettings) &&
		HookFunction(addr::kEnvGetInt, &HookEnvGetInt, &g_origEnvGetInt) &&
		HookFunction(addr::kDiplomacyExecute, &HookDiplomacyExecute, &g_origDiplomacyExecute) &&
		HookFunction(addr::kDiplomacyApply, &HookDiplomacyApply, &g_origDiplomacyApply) &&
		HookFunction(addr::kCreateSettings, &HookCreateSettings, &g_origCreateSettings) &&
		HookFunction(addr::kRefreshOptions, &HookRefreshOptions, &g_origRefreshOptions);
	if (ok) HookFunction(addr::kCreateWorldCore, &HookCreateWorldCore, &g_origCreateWorldCore);
	if (!HookFunction(addr::kUiClickSound, &HookClickSound, &g_origClickSound)) LogW("room", "the league rooms keep the click of their buttons");
	LogAt(ok ? kLogInfo : kLogError, "room", "interface: %s", ok ? "connected to the mod's interface" : "could NOT hook");
}

int g_typeTarget[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
int g_typeTries[8] = {};
int g_typeClicked[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
DWORD g_typeClickTime[8] = {};

int SlotType(int slot)
{
	const char *name = nullptr;
	int type = 0, color = 0, ready = 0, race = 0, team = 0xff, extra = 0;
	if (!reinterpret_cast<GetSlotInfo_t>(addr::kGetSlotInfo)(g_dlg, nullptr, slot, &name, &type, &color, &ready, &race, &team, &extra)) {
		return 0;
	}
	return type;
}

void StepSlotTypes()
{
	for (int i = 0; i < 8; i++) {
		if (g_typeTarget[i] < 0) continue;
		if (SlotHandshaking(i)) {
			LogD("room", "slot %d was taken by a joining player; the type change is left", i + 1);
			g_typeTarget[i] = -1;
			continue;
		}
		const int type = SlotType(i);
		if (g_typeClicked[i] >= 0 && type == g_typeClicked[i] && GetTickCount() - g_typeClickTime[i] < 1500) continue;
		g_typeClicked[i] = -1;
		if (type == g_typeTarget[i] || type == 3 || type == 4 || g_typeTries[i] >= 4) {
			if (type != g_typeTarget[i]) LogD("room", "slot %d stays at type %d (%d was requested)", i + 1, type, g_typeTarget[i]);
			g_typeTarget[i] = -1;
			continue;
		}
		g_typeTries[i]++;
		g_typeClicked[i] = type;
		g_typeClickTime[i] = GetTickCount();
		LogD("room", "slot %d, type %d -> clicking (%d requested)", i + 1, type, g_typeTarget[i]);
		Click(Child(g_dlg, ((i + 1) << 12) | 0x12, addr::kClassNameCUIImgButton));
	}
}

// The game reads its players' twelve colours ([PlayerColors] of its settings, LoadPlayerColorTable 006081b0) only when a room or a
// game needs them: a match page shows them before any room.
bool g_paletteLoaded = false;

bool ReadPaletteTable(uint32_t out[12])
{
	__try {
		memcpy(out, reinterpret_cast<const void *>(addr::kPlayerColorTable), 12 * sizeof(uint32_t));
		for (int i = 0; i < 12; i++) {
			if (out[i]) return true;
		}
		return false;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

bool LoadPaletteTable()
{
	__try {
		reinterpret_cast<int(__cdecl *)()>(addr::kLoadPlayerColorTable)();
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

void GameRoomTick()
{
	static DWORD paletteAt = 0;
	if (!g_paletteLoaded && GetTickCount() - paletteAt >= 2000) {
		// Its settings may not be read yet so early: tried again every two seconds until it has them.
		paletteAt = GetTickCount();
		uint32_t now[12];
		if (ReadPaletteTable(now) || (LoadPaletteTable() && ReadPaletteTable(now))) {
			g_paletteLoaded = true;
			KeepPalette(now);
			LogI("room", "players' colours read from the game's settings");
		}
	}
	if (g_acceptOffer) {
		g_acceptOffer = false;
		if (g_dlg && g_picker) Click(Child(g_picker, 0xa001, addr::kClassNameCUIButton));
	}
	for (;;) {
		std::function<void()> fn;
		{
			std::lock_guard<std::mutex> lock(g_lock);
			if (g_actions.empty()) break;
			fn = std::move(g_actions.front());
			g_actions.pop_front();
		}
		if (g_dlg) fn();
	}
	if (g_dlg) {
		StepSlotTypes();
		EnforceFixedRaces();
		EnforceModeRaces();
	}
	else {
		for (int &t : g_typeTarget) t = -1;
	}
	TakeSnapshot();
	ReplaceMissingScenario();
	RoomOptionsTick();
	bool busy = false;
	for (int t : g_typeTarget) busy = busy || t >= 0;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		g_snap.busy = busy || !g_actions.empty();
	}
	CountdownTick();
}

void GameRoomRename(const std::string &name)
{
	Queue([name] {
		if (!reinterpret_cast<IntThis_t>(addr::kIsHostOrOffline)(g_dlg)) {
			LogW("room", "not renamed: only the host can rename the room");
			return;
		}
		void *shell = *reinterpret_cast<void **>(static_cast<char *>(g_dlg) + 0x8228);
		if (!shell) {
			LogD("room", "not renamed: a game without network has no room name");
			return;
		}
		const std::string online = RoomNameClean(name, kRoomNameMaxBytes);
		if (online.empty()) {
			LogW("room", "not renamed: the name is empty");
			return;
		}
		if (NetRenameRoom(online)) {
			LogI("room", "renaming the Steam room to \"%s\"", online.c_str());
			return;
		}
		const std::string lan = RoomNameClean(name, kLanRoomNameMaxBytes);
		if (LanNameWrite(shell, lan.c_str())) LogI("room", "local network game renamed to \"%s\"", lan.c_str());
		else LogW("room", "the local network game could not be renamed");
	});
}

int GameRoomCountdownLeftMs()
{
	std::lock_guard<std::mutex> lock(g_countdown.mx);
	return g_countdown.clock.LeftMs(GetTickCount());
}

void GameRoomSetQuietClicks(bool on)
{
	if (g_quietClicks.exchange(on) != on) LogD("room", "buttons' click sound %s", on ? "off (a league room)" : "on");
}

void GameRoomSetAutoStart(bool on)
{
	if (g_countdown.autoStart.exchange(on) != on) LogI("room", "start countdown when everyone is ready: %s", on ? "on" : "off");
}

void GameRoomSetStartGate(bool (*blocked)())
{
	g_countdown.startBlocked.store(blocked);
}

void GameRoomCountdownReceived(unsigned seq, int ms)
{
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_snap.active || g_snap.host) return;
	}
	const uint32_t now = GetTickCount();
	bool changed = false;
	{
		std::lock_guard<std::mutex> lock(g_countdown.mx);
		changed = ms >= 0 ? g_countdown.clock.RemoteStart(seq, ms, now) : g_countdown.clock.RemoteCancel(seq);
	}
	if (!changed) return;
	if (ms >= 0) {
		LogI("room", "countdown from the host: the game starts in %d ms", ms);
		AlertPlayerCountdown(reinterpret_cast<uintptr_t>(g_dlg));
	}
	else LogI("room", "countdown cancelled by the host");
}

GameRoomSnapshot GameRoomGet()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_snap;
}

bool GameRoomActive()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_snap.active;
}

void GameRoomCivSetsEdited()
{
	Queue([] { g_civResetGate.Edited(); });
}

void *GameRoomDialog()
{
	return g_dlg;
}

std::string GameRoomTakeReplacedScenario()
{
	std::lock_guard<std::mutex> lock(g_lock);
	std::string name;
	name.swap(g_replacedScenario);
	return name;
}

void GameRoomSetRace(int slot, int index)
{
	Queue([slot, index] { SelectCombo(Combo(g_dlg, ((slot + 1) << 12) | 0x22), index); });
}

void GameRoomSetSlotItem(int slot, int index)
{
	Queue([slot, index] {
		if (SlotType(slot) == 1) SelectCombo(Combo(g_dlg, ((slot + 1) << 12) | 0x02), index);
	});
}

void GameRoomSetSlotType(int slot, int type)
{
	Queue([slot, type] {
		if (g_typeTarget[slot & 7] >= 0) return;
		if (SlotHandshaking(slot & 7)) {
			LogW("room", "slot %d is being taken by a joining player; not changed", (slot & 7) + 1);
			return;
		}
		g_typeTarget[slot & 7] = type;
		g_typeTries[slot & 7] = 0;
		g_typeClicked[slot & 7] = -1;
	});
}

// The native team button of a row (id row<<12 | 0x32) is a CUIButton whose frame is the team: CUIButton::SetFrame
// (vtable +0x70, 00661020, ret 8) keeps frame % rows (+0x7c) in +0x7e. Its click handler in
// CVXUIMultiplayerGame::OnMessage (006dd6f0) stores that frame in the row (+0x2c of the local array, or +0x68 of the
// CNGameShell player with +8 set), sends SendPlayerInfo and redraws; GameRoomSetTeam does the same with the chosen frame.
void GameRoomSetTeam(int slot, int team)
{
	Queue([slot, team] {
		typedef void(__fastcall * SendPlayerInfo_t)(void *, void *, int, unsigned, int);
		typedef void(__fastcall * UpdateSlotRow_t)(void *, void *, unsigned);
		if (!g_dlg || slot < 0 || slot > 7) return;
		const char *name = nullptr;
		int type = 0, color = 0, ready = 0, race = 0, current = 0, extra = 0;
		if (!reinterpret_cast<GetSlotInfo_t>(addr::kGetSlotInfo)(g_dlg, nullptr, slot, &name, &type, &color, &ready, &race, &current, &extra) ||
			(type != 1 && type != 3)) {
			LogD("room", "team of slot %d not changed: the slot is empty", slot + 1);
			return;
		}
		char *d = static_cast<char *>(g_dlg);
		char *shell = *reinterpret_cast<char **>(d + 0x8228);
		const bool host = reinterpret_cast<IntThis_t>(addr::kIsHostOrOffline)(g_dlg) != 0;
		const bool local = slot == reinterpret_cast<IntThis_t>(addr::kGetLocalSlot)(g_dlg);
		if (!local && !(host && type == 1)) {
			LogW("room", "team of slot %d not changed: only its player, or the host for an AI, can change it", slot + 1);
			return;
		}
		// The native rows lock while the local player is ready; an AI's seat the host keeps for the league (a practice bot's team) is set
		// anyway, or a host ready before it was would leave the bot with no team and the room would never start.
		if (shell && *reinterpret_cast<int *>(d + 0x78) && !(host && type == 1 && !local)) {
			LogD("room", "team of slot %d not changed: the rows are locked while you are ready", slot + 1);
			return;
		}
		if (SlotHandshaking(slot)) {
			LogW("room", "team of slot %d not changed: a player is joining it", slot + 1);
			return;
		}
		void *button = Button(g_dlg, ((slot + 1) << 12) | 0x32);
		const int choices = TeamChoices(button);
		if (team < 0 || team >= choices) {
			LogW("room", "team %d for slot %d is out of range (0 = none, 1..%d)", team, slot + 1, choices - 1);
			return;
		}
		if (team == current) return;
		const int player = static_cast<int>(*reinterpret_cast<signed char *>(d + 0xa0 + slot));
		if (shell) {
			char *rec = *reinterpret_cast<char **>(shell + 8) + player * 0x21;
			if (!*reinterpret_cast<int *>(rec + 4)) return;
		}
		if (button) {
			void **vt = *reinterpret_cast<void ***>(button);
			reinterpret_cast<SetValue_t>(vt[0x70 / 4])(button, nullptr, team, 1);
		}
		if (!shell) {
			*reinterpret_cast<int *>(player * 0x34 + *reinterpret_cast<char **>(d + 0x174) + 0x2c) = team;
		}
		else {
			char *rec = *reinterpret_cast<char **>(shell + 8) + player * 0x21;
			*reinterpret_cast<int *>(rec + 8) = 1;
			*reinterpret_cast<int *>(*reinterpret_cast<char **>(rec) + 0x68) = team;
			reinterpret_cast<SendPlayerInfo_t>(addr::kSendPlayerInfo)(shell, nullptr, player, 0xffff, 0);
		}
		reinterpret_cast<ThisOnly_t>(addr::kUpdatePlayerCounts)(g_dlg);
		reinterpret_cast<UpdateSlotRow_t>(addr::kUpdateSlotRow)(g_dlg, nullptr, static_cast<unsigned>(slot));
		LogI("room", "slot %d: team %d -> %d", slot + 1, current, team);
	});
}

namespace {
// Gives a slot's player the bonus `index` of the room's list (0: none); on the game thread.
void SetSlotBonus(int slot, int index)
{
	typedef void(__fastcall * SendPlayerInfo_t)(void *, void *, int, unsigned, int);
	typedef void(__fastcall * UpdateSlotRow_t)(void *, void *, unsigned);
	if (!g_dlg || slot < 0 || slot > 7) return;
	if (index < 0 || index >= static_cast<int>(RoomBonuses(g_dlg).size())) return;
	const char *name = nullptr;
	int type = 0, color = 0, ready = 0, race = 0, current = 0, extra = 0;
	if (!reinterpret_cast<GetSlotInfo_t>(addr::kGetSlotInfo)(g_dlg, nullptr, slot, &name, &type, &color, &ready, &race, &current, &extra) ||
		(type != 1 && type != 3) || SlotHandshaking(slot)) {
		LogD("room", "bonus of slot %d not changed: the slot is empty or a player is joining it", slot + 1);
		return;
	}
	if (extra == index) return;
	char *d = static_cast<char *>(g_dlg);
	const int player = static_cast<int>(*reinterpret_cast<signed char *>(d + 0xa0 + slot));
	if (player < 0 || player > 7) return;
	char *shell = *reinterpret_cast<char **>(d + 0x8228);
	if (!shell) {
		*reinterpret_cast<int *>(player * 0x34 + *reinterpret_cast<char **>(d + 0x174) + 0x30) = index;
	}
	else {
		char *rec = *reinterpret_cast<char **>(shell + 8) + player * 0x21;
		if (!*reinterpret_cast<int *>(rec + 4) || !*reinterpret_cast<char **>(rec)) return;
		*reinterpret_cast<int *>(rec + 8) = 1;
		*reinterpret_cast<int *>(*reinterpret_cast<char **>(rec) + 0x6c) = index;
		reinterpret_cast<SendPlayerInfo_t>(addr::kSendPlayerInfo)(shell, nullptr, player, 0xffff, 0);
	}
	reinterpret_cast<ThisOnly_t>(addr::kUpdatePlayerCounts)(g_dlg);
	reinterpret_cast<UpdateSlotRow_t>(addr::kUpdateSlotRow)(g_dlg, nullptr, static_cast<unsigned>(slot));
}
}

void GameRoomSetBonus(int slot, int index)
{
	Queue([slot, index] {
		if (!LockedByMode(0x10a7)) SetSlotBonus(slot, index);
	});
}

void GameRoomToggleReady(const char *why)
{
	LogI("room", "ready button pressed (%s)", why);
	Queue([] { Click(Button(g_dlg, 0x9008)); });
}

void GameRoomStart()
{
	Queue([] { Click(Button(g_dlg, 0x9006)); });
}

void GameRoomCancel()
{
	Queue([] { Click(Button(g_dlg, 0x9007)); });
}

void GameRoomRefreshChoices()
{
	Queue([] {
		void *opts = *reinterpret_cast<void **>(addr::kGameOptionsDialog);
		if (!opts) return;
		static const int kIds[] = {0x1000, 0x1002};
		for (int id : kIds) {
			void *combo = Combo(opts, id);
			if (!combo) continue;
			const int sel = ComboSel(combo);
			const int count = static_cast<int>(ComboItems(combo).size());
			if (count <= 0) continue;
			int use = sel >= 0 && sel < count ? sel : 0;
			if (id == 0x1000 && use == 0) continue;
			if (id == 0x1002 && use == 0 && !NetMultiplayerSaveLoading()) {
				const int alt = AlternativeItem(ComboItems(combo));
				if (alt > 0) use = alt;
			}
			LogD("room", "option 0x%x (%d of %d) is chosen again so it applies at start", id, use, count);
			SelectCombo(combo, use);
		}
	});
}

void GameRoomSetOption(int id, int index)
{
	Queue([id, index] {
		if (LockedByMode(id)) return;
		void *opts = *reinterpret_cast<void **>(addr::kGameOptionsDialog);
		void *combo = Combo(opts, id);
		const std::vector<std::string> items = ComboItems(combo);
		const std::vector<int> order = DisplayOrder(id, items);
		SelectCombo(combo, index >= 0 && index < static_cast<int>(order.size()) ? order[index] : index);
	});
}

int GameRoomLoadSetting(const char *key, int def)
{
	return static_cast<int>(LoadRoomFlags(key, static_cast<unsigned>(def)));
}

void GameRoomSaveSetting(const char *key, int value)
{
	SaveRoomFlags(key, static_cast<unsigned>(value));
}

void GameRoomSetSiteFlags(unsigned bits)
{
	Queue([bits] {
		if (g_lockOn) {
			LogD("room", "neutral sites 0x%x not taken: the league's are locked in this room", bits & kSiteMask);
			return;
		}
		g_siteFlags = bits & kSiteMask;
		if (!g_prefsKept) SaveRoomFlags("Sites", g_siteFlags);
		void *opts = *reinterpret_cast<void **>(addr::kGameOptionsDialog);
		typedef void(__fastcall *OnApply_t)(void *opts);
		if (opts) reinterpret_cast<OnApply_t>(addr::kOnApplyOptions)(opts);
		LogD("room", "neutral sites removed 0x%x", g_siteFlags);
	});
}

namespace {
// Read from the settings the first time it is asked.
int g_roomSpeed = -3;
}

int GameRoomSpeed()
{
	if (g_roomSpeed == -3) {
		const int saved = GameRoomLoadSetting("GameSpeed", kRoomSpeedProfile);
		g_roomSpeed = saved == -1 || (saved >= kRoomSpeedMin && saved <= kRoomSpeedMax) ? saved : kRoomSpeedProfile;
	}
	return g_roomSpeed;
}

void GameRoomSetSpeed(int value)
{
	Queue([value] {
		if (g_lockOn) return;
		g_roomSpeed = value == -1 || (value >= kRoomSpeedMin && value <= kRoomSpeedMax) ? value : kRoomSpeedProfile;
		if (!g_prefsKept) GameRoomSaveSetting("GameSpeed", g_roomSpeed);
		void *opts = *reinterpret_cast<void **>(addr::kGameOptionsDialog);
		typedef void(__fastcall *OnApply_t)(void *opts);
		if (opts) reinterpret_cast<OnApply_t>(addr::kOnApplyOptions)(opts);
		LogI("room", "game speed %d", g_roomSpeed);
	});
}

void GameRoomSetRules(unsigned bits)
{
	Queue([bits] {
		if (g_lockOn) {
			LogD("room", "rules 0x%x not taken: the league's are locked in this room", bits & kRuleMask);
			return;
		}
		g_ruleFlags = bits & kRuleMask;
		if (!NetMultiplayerSaveLoading() && !g_prefsKept) SaveRoomRules(g_ruleFlags);
		void *opts = *reinterpret_cast<void **>(addr::kGameOptionsDialog);
		typedef void(__fastcall *OnApply_t)(void *opts);
		if (opts) reinterpret_cast<OnApply_t>(addr::kOnApplyOptions)(opts);
		LogI("room", "rules 0x%x", g_ruleFlags);
	});
}

namespace {
void KeepPrefsNow()
{
	if (!g_dlg || g_prefsKept) return;
	g_prefsKept = true;
	KeepProfileRoom();
	LogI("room", "a ranked or cup room: the player's options for normal rooms are kept aside%s", g_keptProfileOf ? "" : " (the profile could not be read)");
}
}

void GameRoomKeepPlayerPrefs()
{
	if (g_keepAsked.exchange(true)) return;
	Queue([] { KeepPrefsNow(); });
}

void GameRoomLockOptions(unsigned rules, unsigned sites, int speed)
{
	const int pace = speed >= kRoomSpeedMin && speed <= kRoomSpeedMax ? speed : -1;
	Queue([rules, sites, pace] {
		KeepPrefsNow();
		if (!reinterpret_cast<IntThis_t>(addr::kIsHostOrOffline)(g_dlg)) return;
		const unsigned r = rules & kRuleMask, s = sites & kSiteMask;
		const char *ro = reinterpret_cast<const char *>(reinterpret_cast<GetGameOptions_t>(addr::kGetGameOptions)(g_dlg));
		const int speed = ro ? *reinterpret_cast<const int *>(ro + kOptGameSpeed) : -1;
		const bool same = g_lockOn && g_lockRules == r && g_lockSites == s && g_lockSpeed == pace && speed == pace;
		g_lockOn = true;
		g_lockSpeed = pace;
		g_lockRules = g_ruleFlags = r;
		g_lockSites = g_siteFlags = s;
		if (same) return;
		void *opts = *reinterpret_cast<void **>(addr::kGameOptionsDialog);
		typedef void(__fastcall *OnApply_t)(void *opts);
		if (opts) reinterpret_cast<OnApply_t>(addr::kOnApplyOptions)(opts);
		LogI("room", "the league's rules 0x%x, removed sites 0x%x and game speed %d are locked in the room", r, s, pace);
	});
}


unsigned GameRuleMask() { return kRuleBaseMask | ModOptionsMask(); }

void GameRulesOnGameStart()
{
	CrashLogLoadingBegin();
	g_gameRunning = true;
	const char *source = "none";
	unsigned rules = 0;
	unsigned savedRules = 0;
	unsigned long savedTick = 0;
	const bool haveSaved = ModRulesFromSaveTake(savedRules, savedTick) && static_cast<int>(GetTickCount() - savedTick) < 120000;
	if (haveSaved && (!g_pendingRulesTick || static_cast<int>(savedTick - g_pendingRulesTick) > 0)) {
		rules = savedRules & kRuleMask;
		source = "the saved game";
	}
	else if (g_pendingRulesTick && static_cast<int>(GetTickCount() - g_pendingRulesTick) < 120000) {
		rules = g_pendingRules;
		source = "room";
	}
	else if (NetRejoinLoading()) {
		rules = NetRoomRules() & kRuleMask;
		source = "Steam lobby (rejoining the game)";
	}
	g_pendingRulesTick = 0;
	g_roomGame = strcmp(source, "none") != 0;
	ModRulesSetActive(rules);
	LogI("room", "game rules: 0x%x (%s)", rules, source);
}

bool GameRoomGameRunning()
{
	return g_gameRunning && g_roomGame;
}

void GameRulesOnGameEnd()
{
	CrashLogLoadingEnd();
	VfsLayerDiagSummary("the game has ended");
	g_gameRunning = false;
	g_roomGame = false;
	ModRulesSetActive(0);
	if (!g_pendingRulesTick || static_cast<int>(GetTickCount() - g_pendingRulesTick) > 5000) g_pendingRulesTick = 0;
}

void GameRoomToggleOption(int id)
{
	Queue([id] {
		if (LockedByMode(id)) return;
		void *opts = *reinterpret_cast<void **>(addr::kGameOptionsDialog);
		ToggleCheck(Button(opts, id));
		// Bonuses turned off: the ones already picked go too, or the game would still give them.
		if (id == 0x10a7 && Checked(Button(opts, id))) {
			for (int slot = 0; slot < 8; slot++) SetSlotBonus(slot, 0);
		}
	});
}

static void ApplyColor(int slot, int start)
{
	Queue([slot, start] {
		typedef unsigned(__fastcall * FindFreeColor_t)(void *, void *, unsigned, int);
		typedef void(__fastcall * SendPlayerInfo_t)(void *, void *, int, unsigned, int);
		typedef void(__fastcall * UpdateSlotRow_t)(void *, void *, unsigned);
		if (slot < 0 || slot > 7) return;
		char *d = static_cast<char *>(g_dlg);
		const int player = static_cast<int>(*reinterpret_cast<signed char *>(d + 0xa0 + slot));
		if (player < 0 || player > 7) return;
		char *shell = *reinterpret_cast<char **>(d + 0x8228);
		unsigned color = 0;
		if (!shell) {
			color = *reinterpret_cast<unsigned *>(player * 0x34 + *reinterpret_cast<char **>(d + 0x174) + 0x20);
		}
		else {
			char *rec = *reinterpret_cast<char **>(shell + 8) + player * 0x21;
			if (!*reinterpret_cast<int *>(rec + 4) || !*reinterpret_cast<char **>(rec)) return;
			color = *reinterpret_cast<unsigned *>(*reinterpret_cast<char **>(rec) + 0x60);
		}
		const unsigned from = static_cast<unsigned>(start) % 12;
		if (from == color) return;
		color = reinterpret_cast<FindFreeColor_t>(addr::kFindFreeColor)(g_dlg, nullptr, from, 1);
		if (!shell) {
			*reinterpret_cast<unsigned *>(player * 0x34 + *reinterpret_cast<char **>(d + 0x174) + 0x20) = color;
		}
		else {
			char *rec = *reinterpret_cast<char **>(shell + 8) + player * 0x21;
			*reinterpret_cast<int *>(rec + 8) = 1;
			*reinterpret_cast<unsigned *>(*reinterpret_cast<char **>(rec) + 0x60) = color;
			reinterpret_cast<SendPlayerInfo_t>(addr::kSendPlayerInfo)(shell, nullptr, player, 0xffff, 0);
		}
		reinterpret_cast<ThisOnly_t>(addr::kUpdatePlayerCounts)(g_dlg);
		reinterpret_cast<UpdateSlotRow_t>(addr::kUpdateSlotRow)(g_dlg, nullptr, static_cast<unsigned>(slot));
	});
}

void GameRoomSwapSlots(int a, int b)
{
	typedef void(__fastcall * SwapSlots_t)(void *dlg, void *edx, unsigned a, unsigned b);
	Queue([a, b] {
		if (a < 0 || a >= 8 || b < 0 || b >= 8 || a == b) return;
		if (SlotHandshaking(a) || SlotHandshaking(b)) {
			LogW("room", "slots %d and %d are not swapped: one is being taken by a joining player", a + 1, b + 1);
			return;
		}
		reinterpret_cast<SwapSlots_t>(addr::kSwapSlots)(g_dlg, nullptr, a, b);
	});
}

void GameRoomSetColor(int slot, int color)
{
	ApplyColor(slot, color);
}

namespace {
std::string g_savedProfileName;
bool g_profileNameSwapped = false;
}

static void SetProfileName(const std::string &name)
{
	typedef void *(__fastcall * Assign_t)(void *, void *, const char *, unsigned);
	void *profile = *reinterpret_cast<void **>(addr::kPlayerProfile);
	if (!profile) return;
	reinterpret_cast<Assign_t>(addr::kStringAssign)(profile, nullptr, name.c_str(), static_cast<unsigned>(name.size()));
}

static std::string ProfileName()
{
	const char *p = *reinterpret_cast<const char **>(addr::kPlayerProfile);
	return p ? layout::StringValue(p, 256) : "";
}

void GameRoomUseOnlineName(const std::string &name)
{
	if (name.empty() || !*reinterpret_cast<void **>(addr::kPlayerProfile)) return;
	if (!g_profileNameSwapped) {
		g_savedProfileName = ProfileName();
		g_profileNameSwapped = true;
	}
	SetProfileName(name);
	LogD("room", "player name \"%s\" (Steam) instead of \"%s\"", name.c_str(), g_savedProfileName.c_str());
}

void GameRoomRestoreProfileName()
{
	if (!g_profileNameSwapped) return;
	g_profileNameSwapped = false;
	SetProfileName(g_savedProfileName);
	LogD("room", "profile name restored (\"%s\")", g_savedProfileName.c_str());
}

bool GameRoomOnlineNameActive()
{
	return g_profileNameSwapped;
}

void GameRoomPickerSelect(int index)
{
	Queue([index] {
		void *list = g_picker ? Child(g_picker, 0xa105, addr::kClassNameCUISList) : nullptr;
		if (list) reinterpret_cast<SelectExclusive_t>(addr::kListSelectExclusive)(list, nullptr, static_cast<unsigned>(index), 1, 1);
	});
}

void GameRoomPickerOffer(const std::string &scenarioPath, bool accept)
{
	Queue([scenarioPath, accept] {
		if (!g_picker) return;
		// Through the hook: only with g_filling set does HookLoadGameInfo refuse the other files, so row 0 is the one offered.
		g_fillOnly = FileStemOf(scenarioPath.c_str());
		HookPickerFill(g_picker);
		g_fillOnly.clear();
		void *list = Child(g_picker, 0xa105, addr::kClassNameCUISList);
		const unsigned count = list ? *reinterpret_cast<const unsigned *>(static_cast<const char *>(list) + 0x58) : 0;
		if (!count) {
			g_pickerRefused = scenarioPath;
			LogW("room", "scenario selector: the game did not take \"%s\" (not for multiplayer, or unreadable)", scenarioPath.c_str());
			return;
		}
		g_pickerRefused.clear();
		if (count > 1) LogW("room", "scenario selector: %u files are named like \"%s\"; the first is offered", count, scenarioPath.c_str());
		reinterpret_cast<SelectExclusive_t>(addr::kListSelectExclusive)(list, nullptr, 0, 1, 1);
		g_acceptOffer = accept;
		LogI("room", "scenario selector: \"%s\" offered%s", scenarioPath.c_str(), accept ? " and taken" : "");
	});
}

void GameRoomPalette(uint32_t out[12])
{
	if (ReadPaletteTable(out)) return;
	// Not loaded yet (GameRoomTick loads it on the game thread): the twelve of the last room, if one was seen.
	std::lock_guard<std::mutex> lock(g_paletteLock);
	if (!g_paletteKnown) {
		bool all = true;
		for (int i = 0; i < 12; i++) {
			char key[16];
			sprintf_s(key, "Palette%d", i);
			const int v = GameRoomLoadSetting(key, -1);
			all = all && v >= 0;
			g_palette[i] = v >= 0 ? static_cast<uint32_t>(v) & 0xffffff : 0;
		}
		if (!all) memset(g_palette, 0, sizeof(g_palette));
		g_paletteKnown = all;
	}
	memcpy(out, g_palette, 12 * sizeof(uint32_t));
}

void GameRoomPickerAccept()
{
	Queue([] {
		if (g_picker) Click(Child(g_picker, 0xa001, addr::kClassNameCUIButton));
	});
}

void GameRoomPickerCancel()
{
	Queue([] {
		if (g_picker) Click(Child(g_picker, 0xa002, addr::kClassNameCUIButton));
	});
}

namespace {
void RemoveHumanFromSlot(int slot)
{
	void *shell = *reinterpret_cast<void **>(static_cast<char *>(g_dlg) + 0x8228);
	if (!shell) return;
	const int id = *(static_cast<char *>(g_dlg) + 0xa0 + slot);
	reinterpret_cast<void *(__fastcall *)(void *, void *, unsigned)>(addr::kShellRemovePlayer)(shell, nullptr, static_cast<unsigned>(id));
	reinterpret_cast<int(__cdecl *)(void *, int, int, int)>(addr::kNetUiCallback)(shell, 10, id, id);
}
}

void GameRoomKick(int slot)
{
	Queue([slot] {
		if (slot < 0 || slot > 7 || SlotType(slot) != 3) return;
		LogD("room", "kicking the player in slot %d", slot + 1);
		RemoveHumanFromSlot(slot);
	});
}

bool GameRoomKickUnreadyNow(uint64_t roomEpoch, uint64_t session)
{
	void *shell = ReadyRequestShell(roomEpoch);
	if (!shell || !session) return false;
	const int local = reinterpret_cast<IntThis_t>(addr::kGetLocalSlot)(g_dlg);
	for (int slot = 0; slot < 8; ++slot) {
		if (slot == local || GuestSession(shell, slot) != session) continue;
		const char *name = nullptr;
		int type = 0, color = 0, ready = 0, race = 0, team = 0, extra = 0;
		if (!reinterpret_cast<GetSlotInfo_t>(addr::kGetSlotInfo)(g_dlg, nullptr, slot, &name, &type, &color, &ready, &race, &team, &extra) ||
			type != 3 || ready || SlotHandshaking(slot)) return false;
		LogI("room", "ready deadline expired: removing the unready player from slot %d", slot + 1);
		RemoveHumanFromSlot(slot);
		return true;
	}
	return false;
}

void GameRoomPlayerLeft(const std::string &name)
{
	Queue([name] {
		const int local = reinterpret_cast<IntThis_t>(addr::kGetLocalSlot)(g_dlg);
		for (int pass = 0; pass < 2; pass++) {
			for (int i = 0; i < 8; i++) {
				const char *slotName = nullptr;
				int type = 0, color = 0, ready = 0, race = 0, team = 0xff, extra = 0;
				if (!reinterpret_cast<GetSlotInfo_t>(addr::kGetSlotInfo)(g_dlg, nullptr, i, &slotName, &type, &color, &ready, &race, &team, &extra) ||
					type != 3 || i == local || !slotName) {
					continue;
				}
				if (!(pass == 0 ? SamePlayerName(slotName, name) : PlayerNameMatches(slotName, name))) continue;
				LogD("room", "%s is no longer in the Steam lobby; freeing slot %d", name.c_str(), i + 1);
				RemoveHumanFromSlot(i);
				return;
			}
		}
	});
}

int GameRoomNormalSpeed()
{
	return NormalSpeed();
}
