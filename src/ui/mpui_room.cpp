// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <array>

#include "game/roomcolors.h"
#include "ui/colorwheel.h"
#include "ui/textedit.h"
#include "MinHook.h"
#include "core/names.h"
#include "core/teamcolors.h"
#include "ui/modui.h"
#include "mods/savelib.h"

#include "ui/mpui_internal.h"
#include "ui/mpui_league_room.h"
#include "ui/mpui_tourney.h"
#include "game/civs.h"
#include "mods/civsets.h"
#include "core/log.h"
#include "net/leagueclient.h"
#include "net/vnet.h"

using namespace mpui_impl;

namespace mpui_impl {
bool ChatBarDown(POINT pt)
{
	std::lock_guard<std::mutex> lock(g_chat.mx);
	ListState &l = g_s.chat;
	l.scroll = g_s.chatGeom.maxScroll - g_chat.scroll;
	if (!ListDown(l, g_s.chatGeom, pt)) return false;
	g_chat.scroll = std::max(0, g_s.chatGeom.maxScroll - l.scroll);
	return true;
}

void ChatBarMove(POINT pt)
{
	if (!g_s.chat.drag) return;
	std::lock_guard<std::mutex> lock(g_chat.mx);
	ListMove(g_s.chat, g_s.chatGeom, pt);
	g_chat.scroll = std::max(0, g_s.chatGeom.maxScroll - g_s.chat.scroll);
}

RECT g_optRect = {};
ListGeom g_optGeomOut;
}

namespace mpui_impl {
namespace {
bool PresetGameMatches(const Preset &pr, const OptionGetter &get)
{
	if (!pr.game) return true;
	return get(0x1005, "Starting gold") == PresetChoice(pr.gold) && get(0x1004, "Population") == PresetChoice(pr.pop) &&
		get(0x1007, "No fog") == (pr.fog ? "no" : "yes") && get(0x1008, "Map pre-explored") == (pr.explored ? "yes" : "no") &&
		get(0x10a7, "Disable bonuses") == (pr.bonuses ? "no" : "yes");
}
}
}

namespace mpui_impl {
int MatchPreset(unsigned sites, unsigned rules, const OptionGetter &get)
{
	for (int pass = 0; pass < 2; pass++) {
		for (int i = 0; i < kPresetCount; i++) {
			if (kPresets[i].game != (pass == 0)) continue;
			if (kPresets[i].sites == (sites & kSiteMask) && kPresets[i].rules == (rules & kRuleBaseMask) && PresetGameMatches(kPresets[i], get)) return i;
		}
	}
	return -1;
}

OptionGetter HostOptionGetter(const GameRoomSnapshot &g)
{
	return [&g](int id, const char *) {
		for (const GameRoomOption &o : g.options) {
			if (o.id != id) continue;
			if (o.checkbox) return std::string(o.value ? "yes" : "no");
			if (o.sel >= 0 && o.sel < static_cast<int>(o.items.size())) return o.items[o.sel];
		}
		return std::string("—");
	};
}

StartBlock StartBlocker(const State &st, const GameRoomSnapshot &g)
{
	if (!g.active || !g.host || !g.online) return {};
	if (StartBlock ranked = RankedStartBlocker(st, g); !ranked.label.empty() || !ranked.toast.empty()) return ranked;
	auto inRoom = [&](const std::string &name) {
		const std::string want = LowerName(name);
		for (const GameRoomSlot &s : g.slots) {
			if (!s.used || s.type != 3) continue;
			const std::string have = LowerName(s.name);
			if (have == want || (have.size() >= 8 && want.compare(0, have.size(), have) == 0)) return true;
		}
		return false;
	};
	int humans = 0;
	for (const GameRoomSlot &s : g.slots) humans += s.used && s.type == 3 ? 1 : 0;
	// A cup match is played by all of its players: the room's countdown does not start one alone (every player gets ready on entering).
	if (const int needed = TourneyRoomPlayers(st); needed && humans < needed) {
		return {Tr("Waiting for your opponent..."), Tr("A cup match starts when all its players are in the room.")};
	}
	if (TourneyRoomApplying(st) || (TourneyRoomPlayers(st) && !LeagueRoomHeld(g, st.room.id))) {
		return {Tr("Preparing the room..."), Tr("The tournament's map and rules are being set in the room.")};
	}
	const bool missing = humans < static_cast<int>(st.room.members.size());
	for (const OnlineMember &m : st.room.members) {
		if (!missing || m.me || inRoom(m.name)) continue;
		if (m.receiving >= 0) {
			return {Tr("Waiting for ") + m.name + Tr(" (content ") + std::to_string(m.receiving) + " %)...",
				m.name + Tr(" is downloading the content (") +
					std::to_string(m.receiving) + Tr(" %). Wait for them to join or kick them from the room.")};
		}
		return {Tr("Waiting for ") + m.name + "...", m.name + Tr(" is joining the game. Wait for them to join or kick them from the room.")};
	}
	for (const OnlineMember &m : st.room.restarting) {
		return {Tr("Waiting for ") + m.name + "...", m.name + Tr(" is restarting the game with the content and will be right back. Wait or kick them from the room.")};
	}
	for (const std::string &name : SteamMissingScenario()) {
		int pct = -1;
		for (const OnlineMember &m : st.room.members) {
			if (PlayerNameMatches(m.name, name)) pct = m.receiving;
		}
		const std::string modName = SteamScenarioModName();
		if (!modName.empty()) {
			return {TrFmt("Missing the map for %s...", {name}),
				TrFmt("%s does not have the room map (\"%s\"). They must leave and join again to download it, or kick them from the room.", {name, modName})};
		}
		return {pct >= 0 ? TrFmt("Waiting for %s (scenario %d %%)...", {name, std::to_string(pct)}) : TrFmt("Waiting for %s (scenario)...", {name}),
			TrFmt("%s doesn't have the game's scenario yet. Wait until they finish receiving it.", {name})};
	}
	const bool load = !st.hostSave.name.empty() && st.hostSavePublished && st.savePlayersRead;
	if (load && st.saveMapStep < 2) return {"Choosing the map...", "Wait a moment: the map of the saved game is being chosen."};
	const DWORD now = GetTickCount();
	bool seating = load && st.saveSwapTick && now - st.saveSwapTick < 1500;
	for (const auto &p : st.pendingSeat) seating = seating || now - p.second.second < 3000;
	if (seating || g.busy) return {"Placing the players...", "Wait a moment: the room's slots are being changed."};
	if (st.moveFrom >= 0 && st.moveFrom < 8) return {"", "Finish moving the player (or press Cancel) before starting."};
	return {};
}

bool SaveMapPicking(const State &st)
{
	return st.game.host && !st.hostSave.name.empty() && st.hostSavePublished && st.savePlayersRead && st.saveMapStep < 2;
}

std::string SlotLabel(const GameRoomSlot &s)
{
	if (s.type != 1) return s.name;
	const int n = static_cast<int>(s.nameItems.size());
	return s.nameSel >= 0 && s.nameSel < n && !s.nameItems[s.nameSel].empty() ? Tr("AI ") + s.nameItems[s.nameSel] : "AI";
}

std::vector<SlotChoice> SlotChoices(const GameRoomSnapshot &g, const GameRoomSlot &s, int &sel)
{
	std::vector<SlotChoice> out;
	out.push_back({g.online ? "Open" : "Free", 0, -1});
	if (g.online) out.push_back({"Closed", 2, -1});
	if (s.type == 1 && !s.nameItems.empty()) {
		for (size_t k = 0; k < s.nameItems.size(); k++) {
			if (!s.nameItems[k].empty()) out.push_back({Tr("AI ") + s.nameItems[k], 1, static_cast<int>(k)});
		}
	}
	else if (s.aiAllowed || s.type == 1) {
		out.push_back({"AI", 1, -1});
	}
	sel = 0;
	for (size_t k = 0; k < out.size(); k++) {
		const SlotChoice &c = out[k];
		if (c.type == s.type && (c.type != 1 || c.aiItem < 0 || c.aiItem == s.nameSel)) {
			sel = static_cast<int>(k);
			break;
		}
	}
	return out;
}

std::string SavePlayersText(const std::vector<MpSavePlayer> &players)
{
	std::string out;
	for (size_t i = 0; i < players.size() && i < 8; i++) {
		const MpSavePlayer &p = players[i];
		if (!p.used()) continue;
		out += std::to_string(i + 1) + ". " + (p.ai() ? "AI" : p.name) + "\n";
	}
	return out;
}

std::vector<SaveEntry> ListSaves()
{
	char exe[MAX_PATH];
	GetModuleFileNameA(nullptr, exe, MAX_PATH);
	std::string dir = exe;
	dir = dir.substr(0, dir.find_last_of('\\'));
	std::vector<SaveEntry> out;
	WIN32_FIND_DATAA pd;
	HANDLE ph = FindFirstFileA((dir + "\\Profiles\\*").c_str(), &pd);
	if (ph == INVALID_HANDLE_VALUE) return out;
	do {
		const std::string profile = pd.cFileName;
		if (!(pd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || profile == "." || profile == "..") continue;
		for (const SaveRec &r : SaveLibScan(profile)) {
			if (r.kind != kSaveStrategy) continue;
			SaveEntry e;
			e.name = r.baseName;
			e.vfsPath = r.vfsPath;
			e.file = r.diskPath;
			e.time = r.time;
			e.online = r.online;
			out.push_back(e);
		}
	} while (FindNextFileA(ph, &pd));
	FindClose(ph);
	std::sort(out.begin(), out.end(), [](const SaveEntry &a, const SaveEntry &b) { return a.time > b.time; });
	return out;
}

namespace {
// One entry per ruleset of the packages, and one "(original rules)" for each package that has civilizations and no ruleset.
void AddRulesets(const std::vector<std::string> &folders, std::vector<RulesetChoice> &out)
{
	for (const ModRulesetEntry &e : ModsRulesetEntries(folders)) {
		RulesetChoice c;
		c.ruleset = e.ruleset;
		c.label = e.ruleset.id.empty() ? TrFmt("%s (original ruleset)", {e.packName}) : e.layerName + " \xC2\xB7 " + e.packName;
		out.push_back(c);
	}
}
}

ProfileSummary ProfileSummaryFor(const std::string &profile)
{
	ProfileSummary out;
	for (const std::string &folder : ModsLoadProfile(profile).mods) {
		ModInfo m;
		ModRow r;
		if (!ModsFind(folder, m)) {
			r.name = folder;
			r.status = Tr("not installed");
			r.color = pal::bad;
		}
		else {
			r.name = m.name + (m.version.empty() || m.name.find(m.version) != std::string::npos ? "" : " " + m.version);
			r.kind = m.kind;
		}
		out.rows.push_back(r);
	}
	AddRulesets(ModsLoadProfile(profile).mods, out.rulesets);
	return out;
}

// What a profile mounts: the mounted profile has its ruleset already checked; another one is checked here.
ModRuleset ProfileRulesetFor(const std::string &profile)
{
	const ModProfile &mounted = ModsMountedProfile();
	return profile == mounted.name ? ModsMountedChoice() : ModsEffectiveRuleset(ModsLoadProfile(profile));
}

// The rulesets of the packages the game has loaded; it changes only when the mods are scanned again.
const std::vector<RulesetChoice> &MountedRulesets()
{
	static uint64_t serial = ~0ull;
	static std::vector<RulesetChoice> choices;
	if (serial != ModsListSerial()) {
		serial = ModsListSerial();
		choices.clear();
		AddRulesets(ModsMountedProfile().mods, choices);
	}
	return choices;
}

// The skirmish room has no Create screen: its own row picks the ruleset of the content that is loaded.
bool SkirmishRoom(const State &st)
{
	return st.game.active && !st.game.online;
}

bool OpenRoomHost(const State &st)
{
	return st.game.active && st.game.online && st.game.host;
}

bool RulesetNeedsRestart(const State &st, const ModRuleset &ruleset)
{
	if (!OpenRoomHost(st) || ModsSameChoice(ruleset, ModsMountedChoice()) || ModsSameMount(ruleset, ModsMountedProfile().ruleset)) return false;
	return !RoomMayChangeRulesInPlace(st.lan) || !ModsCanSwitchWithoutRestart(ruleset);
}

std::string RulesetRestartWhy(const ModRuleset &ruleset)
{
	return ModUiRestartReason(ruleset);
}

const std::vector<RulesetChoice> &RulesetChoicesShown(const State &st)
{
	return SkirmishRoom(st) || OpenRoomHost(st) ? MountedRulesets() : st.createProfileInfo.rulesets;
}

ModRuleset RulesetShown(const State &st)
{
	return SkirmishRoom(st) || OpenRoomHost(st) ? ModsMountedChoice() : st.createRuleset;
}

std::vector<std::string> DefaultCivSets(const ModRuleset &choice)
{
	std::vector<std::string> known;
	for (const CivSet &s : CivsSets()) known.push_back(s.id);
	return CivSetsDefault(known, ModsRulesetCivSet(choice));
}

std::string RulesetLabel(const std::vector<RulesetChoice> &choices, const ModRuleset &ruleset)
{
	for (const RulesetChoice &c : choices) {
		if (ModsSameChoice(c.ruleset, ruleset)) return c.label;
	}
	return Tr("Original (HD)");
}

void Predict(int kind, int index, int value)
{
	auto &list = g_s.predicted;
	list.erase(std::remove_if(list.begin(), list.end(), [&](const State::Predicted &p) { return p.kind == kind && p.index == index; }),
		list.end());
	list.push_back({kind, index, value, GetTickCount()});
}

bool SeatTakeable(const GameRoomSlot &s)
{
	return (!s.used && s.type == 0) || (s.used && s.type == 1);
}

bool BonusesDisabled(const GameRoomSnapshot &g)
{
	if (g.host) {
		for (const GameRoomOption &o : g.options) {
			if (o.id == 0x10a7) return o.value;
		}
		return false;
	}
	return g_s.room.info.optionsText.find("Disable bonuses: yes") != std::string::npos;
}

void ApplySeatDisplay(GameRoomSnapshot &g)
{
	if (!g.active || !g.host) {
		g_s.pendingSeat.clear();
		return;
	}
	const bool load = g_s.hostSavePublished && g_s.savePlayersRead;
	for (int i = 0; i < 8; i++) {
		const GameRoomSlot &rs = g.slots[i];
		if (!rs.used || rs.type != 3 || rs.name.empty()) continue;
		const std::string who = LowerName(rs.name);
		int target = -1;
		auto it = g_s.pendingSeat.find(who);
		if (it != g_s.pendingSeat.end()) {
			if (it->second.first == i || GetTickCount() - it->second.second > 3000) {
				g_s.pendingSeat.erase(it);
				continue;
			}
			target = it->second.first;
		}
		else if (load && !g_s.savePlaced.count(who)) {
			for (size_t j = 0; j < g_s.savePlayers.size() && j < 8; j++) {
				const MpSavePlayer &sp = g_s.savePlayers[j];
				if (sp.used() && !sp.ai() && LowerName(sp.name) == who) {
					target = static_cast<int>(j);
					break;
				}
			}
		}
		if (target < 0 || target == i || target >= 8 || !SeatTakeable(g.slots[target])) continue;
		std::swap(g.slots[i], g.slots[target]);
		if (g.localSlot == target) g.localSlot = i;
		if (g.localSlot == i) g.localSlot = target;
	}
}

int RaceIdToCombo(int id)
{
	static const int kCombo[9] = {2, 0, 4, 3, 1, 7, 6, 5, 8};
	return id >= 0 && id < 9 ? kCombo[id] : -1;
}

bool RaceEditable(const GameRoomSnapshot &g, const GameRoomSlot &s, bool load)
{
	return !load && (s.local || (g.host && s.type == 1)) && !s.raceNames.empty() && s.fixedRace < 0;
}

bool LocalReady(const GameRoomSnapshot &g)
{
	for (const GameRoomSlot &s : g.slots) {
		if (s.local && s.used && s.ready) return true;
	}
	return false;
}

bool IsReadyUltimatumRoom(const State &st)
{
	if (!st.game.active || !st.game.online || st.inOnlineGame || st.startingCover || st.changingHost || st.leftByUser) return false;
	if (!st.room.id) return st.lan;
	return !st.room.contentSync && !st.room.info.spectate && !st.room.info.playing && st.room.info.leagueTag.empty() && st.room.transfer.key.empty();
}

std::string RoomConfigKey(const OnlineLobby &l)
{
	std::string key = l.optionsText + "|" + std::to_string(l.rules) + "|" + l.map + "|" + l.mode + "|" + (l.teamColors ? "1" : "0") + "|" + l.civSets;
	// The rules of the room count too: a guest who agreed to the game with other rules has to agree again.
	for (const OnlineMod &m : l.mods) key += "|" + m.id + "#" + m.layer + ":" + m.layerKey;
	key += "|@" + l.rulesetPackage;
	for (const OnlineSlot &s : l.slots) {
		if (s.type != 3) key += "|" + std::to_string(s.type) + ":" + s.name;
	}
	return key;
}

bool SlotFrozen(const GameRoomSnapshot &g, const GameRoomSlot &s)
{
	if (!g.online) return false;
	return s.local ? s.ready : g.host && s.type == 1 && LocalReady(g);
}

namespace {
// TeamColorsFor of the last palette, teams and players, which change far less often than the frames.
std::array<int, kTeamColorSlots> CachedTeamColors(const uint32_t (&palette)[kTeamColorPalette], const int (&team)[kTeamColorSlots],
	const bool (&used)[kTeamColorSlots])
{
	static uint32_t lastPalette[kTeamColorPalette] = {};
	static int lastTeam[kTeamColorSlots] = {};
	static bool lastUsed[kTeamColorSlots] = {}, known = false;
	static std::array<int, kTeamColorSlots> last = {};
	if (known && std::equal(palette, palette + kTeamColorPalette, lastPalette) && std::equal(team, team + kTeamColorSlots, lastTeam) &&
		std::equal(used, used + kTeamColorSlots, lastUsed)) {
		return last;
	}
	std::copy(palette, palette + kTeamColorPalette, lastPalette);
	std::copy(team, team + kTeamColorSlots, lastTeam);
	std::copy(used, used + kTeamColorSlots, lastUsed);
	known = true;
	last = TeamColorsFor(palette, team, used);
	return last;
}
}

uint32_t CustomColorOf(const State &st, const GameRoomSnapshot &g, int slot)
{
	if (slot < 0 || slot >= 8) return 0;
	if (g.online && !g.host) return slot < static_cast<int>(st.room.info.customColors.size()) ? st.room.info.customColors[slot] : 0;
	return st.customColors[slot];
}

COLORREF SlotColor(const State &st, const GameRoomSnapshot &g, int slot)
{
	const uint32_t own = CustomColorOf(st, g, slot);
	return own ? colorwheel::Ref(own) : PlayerColor(g, g.slots[slot & 7].color);
}

namespace {
uint32_t RgbOf(COLORREF c)
{
	return static_cast<uint32_t>(GetRValue(c)) << 16 | static_cast<uint32_t>(GetGValue(c)) << 8 | GetBValue(c);
}

// The slot whose colour is too close to `rgb` for `slot` to take it, or -1.
int CloserSlot(const State &st, const GameRoomSnapshot &g, int slot, uint32_t rgb)
{
	for (int i = 0; i < 8; i++) {
		if (i == slot || !g.slots[i].used) continue;
		if (RoomColorsTooClose(rgb, RgbOf(SlotColor(st, g, i)))) return i;
	}
	return -1;
}
}

bool UseCustomColor(State &st, int slot, uint32_t rgb)
{
	const GameRoomSnapshot &g = st.game;
	if (slot < 0 || slot >= 8 || !rgb || IsReservedPlayerColor(rgb)) return false;
	const int other = CloserSlot(st, g, slot, rgb);
	if (other >= 0) {
		ModUiToast(TrFmt("Too close to the colour of %s: pick another one.", {g.slots[other].name.empty() ? Tr("another player") : g.slots[other].name}), true);
		return false;
	}
	if (g.online && !g.host) SteamRequestColor(slot, rgb);
	else st.customColors[slot] = rgb;
	LogI("room", "slot %d takes its own colour #%06x", slot + 1, rgb);
	return true;
}

void ClearCustomColor(State &st, int slot)
{
	const GameRoomSnapshot &g = st.game;
	if (slot < 0 || slot >= 8 || !CustomColorOf(st, g, slot)) return;
	if (g.online && !g.host) SteamRequestColor(slot, 0);
	else st.customColors[slot] = 0;
}

void CustomColorsStep(State &st, const GameRoomSnapshot &g)
{
	if (!g.online || g.host) {
		int slot = -1;
		uint32_t rgb = 0;
		while (SteamTakeColorRequest(slot, rgb)) {
			if (slot < 0 || slot >= 8 || !g.slots[slot].used) continue;
			// Zero restores the preset when a guest clears a custom colour.
			if (rgb && (IsReservedPlayerColor(rgb) || CloserSlot(st, g, slot, rgb) >= 0)) continue;
			st.customColors[slot] = rgb;
		}
		// A slot left empty has the game's colour again; under the team colours each player shows a shade of their team's colour.
		if (TeamColorsOn(st, g)) {
			int team[kTeamColorSlots] = {};
			bool used[kTeamColorSlots] = {};
			for (int i = 0; i < kTeamColorSlots; i++) {
				used[i] = g.slots[i].used && (g.slots[i].type == 1 || g.slots[i].type == 3);
				team[i] = g.slots[i].team >= 1 && g.slots[i].team <= 4 ? g.slots[i].team : 0;
			}
			const std::array<uint32_t, kTeamColorSlots> shades = TeamShadesFor(team, used);
			for (int i = 0; i < kTeamColorSlots; i++) st.customColors[i] = shades[i];
		}
		else {
			for (int i = 0; i < 8; i++) {
				if (!g.slots[i].used) st.customColors[i] = 0;
			}
		}
		if (g.online && st.room.id) {
			std::string text;
			for (int i = 0; i < 8; i++) {
				char one[8] = {};
				if (st.customColors[i]) sprintf_s(one, "%06x", st.customColors[i]);
				text += (i ? "," : "") + std::string(one);
			}
			SteamPublishCustomColors(text);
		}
	}
	uint32_t table[kRoomColorSlots] = {};
	for (int i = 0; i < kRoomColorSlots; i++) table[i] = CustomColorOf(st, g, i);
	RoomColorsSet(table);
}

bool TeamColorsOn(const State &st, const GameRoomSnapshot &g)
{
	if (!g.active) return false;
	const bool load = g.online && (g.host ? !st.hostSave.name.empty() : !st.room.info.saveName.empty());
	if (load) return false;
	// A network game without a Steam room has nowhere to tell its guests.
	if (g.online && !st.room.id) return false;
	return g.online && !g.host ? st.room.info.teamColors : st.teamColors;
}

void TeamColorsStep(State &st, const GameRoomSnapshot &g)
{
	if (!TeamColorsOn(st, g)) {
		for (int &want : st.teamColorWant) want = -1;
		return;
	}
	// Every PC works the colours out from what the room shows them all, and sets only its own slot's (the host the AI's too); the guests'
	// own changes would undo the host's on theirs.
	int team[kTeamColorSlots] = {};
	bool used[kTeamColorSlots] = {};
	for (int i = 0; i < kTeamColorSlots; i++) {
		const GameRoomSlot &s = g.slots[i];
		used[i] = s.used && (s.type == 1 || s.type == 3);
		team[i] = s.team >= 1 && s.team <= 4 ? s.team : 0;
	}
	const std::array<int, kTeamColorSlots> target = CachedTeamColors(g.colors, team, used);
	// A colour, a ready check or a player changing may clear what kept a slot from its colour: every slot gets its tries again.
	std::string seen;
	for (const GameRoomSlot &s : g.slots) seen += std::to_string(s.color) + (s.ready ? "r" : "-") + (s.used ? s.name : std::string()) + "|";
	if (seen != st.teamColorSeen) {
		st.teamColorSeen = seen;
		for (int &tries : st.teamColorTries) tries = 0;
	}
	for (int i = 0; i < kTeamColorSlots; i++) {
		if (target[i] == st.teamColorWant[i]) continue;
		st.teamColorWant[i] = target[i];
		st.teamColorTries[i] = 0;
	}
	if (GetTickCount() - st.teamColorTick < 500) return;
	auto held = [&](int color, int except) {
		for (int j = 0; j < kTeamColorSlots; j++) {
			if (j != except && g.slots[j].used && g.slots[j].color == color) return true;
		}
		return false;
	};
	auto wanted = [&](int color) { return std::find(target.begin(), target.end(), color) != target.end(); };
	auto set = [&](int slot, int color) {
		st.teamColorTick = GetTickCount();
		st.teamColorTries[slot]++;
		GameRoomSetColor(slot, color);
	};
	// The game turns a colour another slot holds into the next free one, which may be a third slot's: a slot waits until its colour is
	// free. When none can move, one whose colour another slot wants (two that swap) steps aside to a colour nobody holds or wants.
	int stepAside = -1;
	for (int i = 0; i < kTeamColorSlots; i++) {
		const GameRoomSlot &s = g.slots[i];
		const bool ours = !g.online || s.local || (g.host && s.type == 1);
		if (!used[i] || !ours || target[i] < 0 || s.color == target[i] || SlotFrozen(g, s) || st.teamColorTries[i] >= 10) continue;
		if (!held(target[i], i)) {
			set(i, target[i]);
			return;
		}
		if (stepAside < 0 && wanted(s.color)) stepAside = i;
	}
	if (stepAside < 0) return;
	for (int c = 0; c < kTeamColorPalette; c++) {
		if (IsReservedPlayerColor(g.colors[c]) || held(c, -1) || wanted(c)) continue;
		set(stepAside, c);
		return;
	}
}

bool RoomActionFrozen(const GameRoomSnapshot &g, int action, int arg)
{
	if (!g.online) return false;
	switch (action) {
	case kGColor: return SlotFrozen(g, g.slots[arg & 7]);
	case kGRuleToggle:
	case kCivSetToggle:
	case kGSiteToggle:
	case kGSpeedSlider:
	case kSetupOpenLoad:
	case kSetupLoad:
	case kGOptToggle: return g.host && LocalReady(g);
	case kGDropOpen: {
		const int kind = arg & kDropKindMask, slot = (arg >> kDropKindBits) & 7;
		if (kind == kDropRace || kind == kDropMod || kind == kDropBonus || kind == kDropColor || kind == kDropTeam) return SlotFrozen(g, g.slots[slot]);
		if (kind == kDropOption || kind == kDropPreset || kind == kDropSites || kind == kDropModOption || kind == kDropSpectators || kind == kDropSlot) {
			return g.host && LocalReady(g);
		}
		return false;
	}
	default: return false;
	}
}

std::vector<int> DisallowedRaceSlots(const GameRoomSnapshot &g)
{
	std::vector<int> races(8, -1);
	for (int i = 0; i < 8; i++) {
		const GameRoomSlot &s = g.slots[i];
		if (!s.used || (s.type != 1 && s.type != 3) || s.fixedRace >= 0 || s.raceNames.empty()) continue;
		races[i] = CivsRaceOfRoomItem(s.race);
	}
	return CivsSlotsToReset(races);
}

void ResetDisallowedRaces(GameRoomSnapshot &g)
{
	// The host resets every slot it owns; a guest only its own, so it can tell the player and does not wait for the host's change.
	if (!g.active || !g.online || g.host || !g_s.room.info.saveName.empty()) return;
	for (const int i : DisallowedRaceSlots(g)) {
		GameRoomSlot &s = g.slots[i];
		if (!s.local) continue;
		const int random = CivsRoomItemOfRace(8);
		LogI("room", "your civilization is no longer allowed in the room; you play Random");
		s.race = random;
		Predict(kPredRace, i, random);
		GameRoomSetRace(i, random);
		ModUiToast("Your civilization is no longer allowed in this room: you play Random now.");
	}
}

void RedirectReplacedRaces(GameRoomSnapshot &g)
{
	if (!g.active) return;
	const bool load = g.online && (g.host ? !g_s.hostSave.name.empty() : !g_s.room.info.saveName.empty());
	for (int i = 0; i < 8; i++) {
		GameRoomSlot &s = g.slots[i];
		if (!s.used || !RaceEditable(g, s, load) || !RaceSeparator(s.raceNames)) continue;
		const int real = CivsRoomReplacement(s.race, static_cast<int>(s.raceNames.size()));
		if (real < 0) continue;
		static int logged = 0;
		if (logged++ < 8) {
			LogI("room", "slot %d had \"%s\", which a content pack replaces in the room; it now plays \"%s\"", i + 1, s.raceNames[s.race].c_str(),
				s.raceNames[real].c_str());
		}
		s.race = real;
		Predict(kPredRace, i, real);
		GameRoomSetRace(i, real);
	}
}

void ApplySaveLook(GameRoomSnapshot &g)
{
	if (!g.active || !g.online) return;
	const bool load = g.host ? !g_s.hostSave.name.empty() : !g_s.room.info.saveName.empty();
	if (!load) return;
	for (int i = 0; i < 8; i++) {
		GameRoomSlot &s = g.slots[i];
		if (!s.used) continue;
		int color = -1, race = -1;
		if (g.host) {
			color = g_s.saveColors[i];
			if (i < static_cast<int>(g_s.savePlayers.size()) && g_s.savePlayers[i].used()) race = RaceIdToCombo(g_s.savePlayers[i].type);
		}
		else {
			if (i < static_cast<int>(g_s.room.info.saveColors.size())) color = g_s.room.info.saveColors[i];
			if (i < static_cast<int>(g_s.room.info.saveRaces.size())) race = g_s.room.info.saveRaces[i];
		}
		if (color >= 0 && color < 12) s.color = color;
		if (race >= 0 && race < static_cast<int>(s.raceNames.size())) s.race = race;
	}
}

void ApplyPredicted(GameRoomSnapshot &g, std::vector<State::Predicted> &list)
{
	for (size_t i = 0; i < list.size();) {
		const State::Predicted &p = list[i];
		int *field = nullptr;
		int boolValue = 0;
		bool *flag = nullptr;
		GameRoomSlot &s = g.slots[p.index & 7];
		switch (p.kind) {
		case kPredTeam: field = &s.team; break;
		case kPredRace: field = &s.race; break;
		case kPredColor: field = &s.color; break;
		case kPredAi: field = &s.nameSel; break;
		case kPredReady: flag = &s.ready; break;
		default:
			for (GameRoomOption &o : g.options) {
				if (o.id != p.index) continue;
				if (p.kind == kPredOptSel) field = &o.sel;
				else flag = &o.value;
			}
		}
		if (flag) {
			boolValue = *flag ? 1 : 0;
			field = &boolValue;
		}
		if (!g.active || !field || *field == p.value || GetTickCount() - p.time > 1500) {
			list.erase(list.begin() + i);
			continue;
		}
		if (flag) *flag = p.value != 0;
		else *field = p.value;
		i++;
	}
}

GameMenuMsg_t g_origGameMenuMsg = nullptr;
UserQuitState g_userQuit;

unsigned __fastcall HookGameMenuMsg(void *dlg, void *edx, int *msg)
{
	if (msg && static_cast<unsigned>(msg[0x10 / 4]) == kMsgButtonClick) {
		void *sender = reinterpret_cast<void *>(msg[0xc / 4]);
		const int id = sender ? reinterpret_cast<GetId_t>((*reinterpret_cast<void ***>(sender))[0x1c / 4])(sender) : 0;
		// Surrender, before the command is queued: every computer runs it, so it can only be stopped here.
		if (id == 0x1005 && LeagueSurrenderLocked()) {
			LogI("league", "ranked: surrender refused before minute 5");
			ModUiToast("You can surrender from minute 5.", true);
			return 0;
		}
		// In a ranked 2v2 it is the team's: the partner is asked first, unless they are no longer in the game.
		if (id == 0x1005) {
			switch (LeagueSurrenderPress()) {
			case LeagueSurrenderAsk::TooEarly: ModUiToast("You can surrender from minute 5.", true); return 0;
			case LeagueSurrenderAsk::Proposed: ModUiToast("Your partner has 30 seconds to agree to surrender."); return 0;
			case LeagueSurrenderAsk::Pending: ModUiToast("The vote to surrender is already open."); return 0;
			default: break;
			}
		}
		if (id == 0x1005 || id == 0x1006) {
			g_userQuit.tick = GetTickCount();
			g_userQuit.id = id;
		}
	}
	return g_origGameMenuMsg(dlg, edx, msg);
}

void LeaveGameRoom()
{
	// Taken now: while the room closes the game reports it as offline for a moment, and an online room would close to the main
	// menu instead of the list.
	g_s.gameWasOnline = g_s.game.online;
	if (RankedRoomLocked(g_s)) RankedRoomLeftByUser();
	g_s.leftByUser = true;
	GameRoomCancel();
	if (g_s.game.online && g_s.room.id) {
		SteamLeaveLobby();
		g_s.room = OnlineRoom();
	}
}

void LeaveRoomForGame()
{
	std::lock_guard<std::mutex> lock(g_lock);
	if (!g_s.game.active || !g_s.game.online) return;
	g_s.gameWasOnline = true;
	g_s.leftByUser = true;
	g_s.roomAway = false;
	if (g_s.room.id) {
		SteamLeaveLobby();
		g_s.room = OnlineRoom();
	}
	ModUiToast("You left your room because you entered a game.");
}

bool SlotChangeBlocked(int slot, int newType)
{
	slot &= 7;
	const GameRoomSlot &s = g_s.game.slots[slot];
	int open = 0, joining = 0;
	for (int j = 0; j < 8; j++) {
		const GameRoomSlot &o = g_s.game.slots[j];
		if (o.exists && !o.used && !o.local && o.type == 0) open++;
		if (g_flow.arrivingIds[j] || o.joining) joining++;
	}
	if (g_flow.arrivingIds[slot] || s.joining) {
		ModUiToast("That slot is being taken by a player who is joining.");
		return true;
	}
	if (s.type == 0 && newType != 0 && open - 1 < joining) {
		ModUiToast("You can't close this slot: a player who is joining needs it.");
		return true;
	}
	return false;
}

void AbortJoin()
{
	CancelHostRoomReconnect(g_s);
	VnetSetLanTarget(0);
	g_autoJoin.active = false;
	g_autoJoin.selected = 0;
	g_s.connecting = false;
	g_s.classicPending = false;
	g_s.autoHost = false;
	g_flow.hostPending = false;
	if (g_flow.inJoin) g_flow.joinAbort = true;
	if (g_flow.inJoin || GetTickCount() - g_flow.lastLobbyUpdate < 1000) g_flow.backToMain = true;
}
}

namespace mpui_impl {
bool AdoptRoomRules(const OnlineLobby &room)
{
	std::vector<RoomPackFact> facts;
	for (const OnlineMod &m : room.mods) facts.push_back({m.id, m.version, m.copyKey, m.layer, m.layerKey});
	ModRuleset want;
	if (!ModsFindRoomRuleset(facts, room.rulesetPackage, want)) return false;
	const ModRuleset before = ModsMountedProfile().ruleset;
	if (ModsSameMount(before, want) || !ModsSwitchRulesetAndRemember(want)) return false;
	if (SteamOwnGameplayKey() != room.gameplayKey) {
		// Not what the host has (something else differs): put the rules back and let the usual check decide.
		const bool back = ModsSwitchRulesetAndRemember(before);
		LogAt(back ? kLogWarn : kLogError, "room", "the room's rules (%s %s) do not give the host's key (mine %s, the host's %s); %s", want.pack.c_str(),
			want.id.c_str(), SteamOwnGameplayKey().c_str(), room.gameplayKey.c_str(), back ? "they were put back" : "they could NOT be put back: leaving the room");
		if (!back) SteamLeaveForContent();
		return false;
	}
	LogI("room", "the room's rules (%s %s) are now mine, without a restart; the game loads them when it starts", want.pack.c_str(), want.id.c_str());
	return true;
}

// A guest checks, about twice a second, that its key is the room's. The host's mods line and key reach it as two updates, so a difference
// is judged only after a few seconds. If the room's rules can be mounted in place they are; otherwise it leaves the room the way a
// guest with other content does when joining (the dialog that downloads what is missing and restarts).
void RoomFollowRules(const GameRoomSnapshot &snap)
{
	static DWORD last = 0, since = 0;
	const DWORD now = GetTickCount();
	if (!ModsHotSwitchAvailable() || !snap.online || snap.host || now - last < 500) return;
	last = now;
	const OnlineLobby &room = g_s.room.info;
	const std::string own = g_s.room.id ? SteamOwnGameplayKey() : std::string();
	if (RoomRulesDecide(room.gameplayKey, own, false, 0) == RoomRulesStep::kInSync) {
		since = 0;
		return;
	}
	if (!since) since = now;
	if (AdoptRoomRules(room)) {
		since = 0;
		ModUiToast("The host changed the ruleset: yours was switched to match without restarting.");
		return;
	}
	const RoomRulesStep step = RoomRulesDecide(room.gameplayKey, own, true, now - since);
	if (step != RoomRulesStep::kLeave) return;
	since = 0;
	LogW("room", "my content differs from the room's and cannot be switched in place; leaving the room");
	SteamLeaveForContent();
}

void ChooseRulesetInRoom(const ModRuleset &picked)
{
	if (ModsSameChoice(picked, ModsMountedChoice())) return;
	if (!RoomMayChangeRulesInPlace(g_s.lan)) {
		LogI("room", "a room of the local network keeps its ruleset: its guests would not follow a change");
		ModUiToast("That change needs a restart: close the room and create it again with that ruleset.");
		return;
	}
	if (!g_s.hostSave.name.empty()) {
		ModUiToast("The room is for a saved game: its ruleset is the one it was saved with.");
		return;
	}
	if (ModsSameMount(picked, ModsMountedProfile().ruleset)) {
		// Another entry that mounts the same files: only the civilizations of the room change.
		ModProfile profile = ModsLoadProfile(ModsMountedProfile().name);
		profile.ruleset = picked;
		if (!ModsSaveProfile(profile)) {
			ModUiToast(Tr("Could not save the ruleset in the content profile."));
			return;
		}
		ModsMountedChoiceSet(picked);
	}
	else if (!ModsSwitchRulesetAndRemember(picked)) {
		ModUiToast("That change needs a restart: close the room and create it again with that ruleset.");
		return;
	}
	CivRoomSetsSet(DefaultCivSets(picked));
	GameRoomCivSetsEdited();
	SteamRepublishContent();
	LogI("room", "the host changed the rules of the open room without a restart; civilization sets: %s", CivSetsJoin(CivRoomSets()).c_str());
}
}
