// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <mutex>
#include <algorithm>
#include <atomic>

#include "ui/textedit.h"
#include "MinHook.h"
#include "core/league.h"
#include "core/names.h"
#include "mods/lang.h"
#include "mods/modoptions.h"

#include "ui/mpui_internal.h"
#include "ui/mpui_tourney.h"
#include "ui/tableview.h"

using namespace mpui_impl;

namespace mpui_impl {
OnMessage_t g_origMainMenu = nullptr;

ThisOnly_t g_origLobbyUpdate = nullptr;

JoinFlowState g_flow;
AutoJoinState g_autoJoin;

std::string SaveLabel(const SaveEntry &e) { return Tr("Load: ") + e.name + (e.online ? Tr(" (online)") : ""); }

ListGeom g_createModsGeomOut;
}

namespace mpui_impl {
namespace {
std::string ModRowText(const ModRow &r)
{
	return r.status.empty() ? r.name : r.name + "  \xC2\xB7  " + r.status;
}
}
}

namespace mpui_impl {
std::vector<ListLine> BuildModLines(const std::vector<ModRow> &rows, const std::string &emptyText)
{
	std::vector<ListLine> lines;
	std::vector<const ModRow *> rules, optional;
	for (const ModRow &r : rows) (r.kind == 2 ? rules : optional).push_back(&r);
	if (rows.empty()) {
		lines.push_back({Tr(emptyText), pal::textDim, false});
		return lines;
	}
	if (!rules.empty()) {
		lines.push_back({Tr("Required content") + " (" + std::to_string(rules.size()) + ")", pal::redText, true});
		for (const ModRow *r : rules) lines.push_back({"\xE2\x80\xA2  " + ModRowText(*r), r->color, false});
	}
	if (!optional.empty()) {
		lines.push_back({Tr("Optional content") + " (" + std::to_string(optional.size()) + ")", pal::textDim, true});
		for (const ModRow *r : optional) {
			const std::string tag = r->kind == 1 ? Tr("Maps and campaigns") : Tr("Cosmetic");
			lines.push_back({"\xE2\x80\xA2  " + r->name + "  \xC2\xB7  " + tag + (r->status.empty() ? "" : "  \xC2\xB7  " + r->status), r->color == pal::text ? pal::textDim : r->color, false});
		}
	}
	return lines;
}

int PaintLinesInline(Painter &p, const std::vector<ListLine> &lines, int x, int y, int w, int rowH)
{
	for (const ListLine &l : lines) {
		p.Font(l.heading ? 4 : 3);
		p.Text(x, y, w, rowH, l.text, l.color, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		y += rowH;
	}
	return y;
}

std::mutex g_lock;
State g_s;
std::atomic<int> g_gameModal{0};

ChatPaneState g_chat;

DetailPaneState g_detail;
void *g_mainMenu = nullptr;
Canvas g_canvas;
}

namespace mpui_impl {
std::string SpectatorCount(int count)
{
	return count == 1 ? Tr("1 spectator") : TrFmt("%s spectators", {std::to_string(count)});
}

std::string SpectatorText(bool enabled, int delay)
{
	// Translated here: with who is watching after it, it is no longer a text the translations know.
	if (!enabled) return Tr("No spectators");
	return delay <= 0 ? Tr("Live") : TrFmt("With a %s s delay", {std::to_string(delay)});
}

bool RoomHasNoSeat(const State &st)
{
	const OnlineLobby &info = st.room.info;
	return st.room.id && info.maxPlayers > 0 && info.players >= info.maxPlayers;
}
}

namespace mpui_impl {
namespace {
bool Contains(const std::string &text, const std::string &part)
{
	std::string a = text, b = part;
	for (char &c : a) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
	for (char &c : b) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
	return a.find(b) != std::string::npos;
}
}
}

namespace mpui_impl {
int RoomGroup(const OnlineLobby &g)
{
	if (g.kickedMe) return 2;
	if (g.playing) return g.specLobby ? 1 : 2;
	return g.players >= g.maxPlayers ? 2 : 0;
}

bool RoomInFilter(const OnlineLobby &g, int filter)
{
	// The rooms of ranked matches, cups and the war of the clans are not for anyone to join: they show once their game can be watched.
	if (!LeagueRoomListed(g.listTag, g.playing, g.specLobby != 0)) return false;
	if (ClanWarLobby(g) && !(g.playing && g.specLobby)) return false;
	const bool friendly = g.friendHost || !g.friendIn.empty();
	if (g.playing && !friendly && !g.specLobby) return false;
	if (filter == 1 && !friendly) return false;
	if (filter == 6 && (g.playing || g.players >= g.maxPlayers)) return false;
	if (filter == 7 && !(g.playing && g.specLobby)) return false;
	if (filter == 8 && !g.lan) return false;
	return true;
}

bool RoomMatchesSearch(const State &st, const OnlineLobby &g)
{
	return st.searchInput.empty() || Contains(g.name, st.searchInput) || Contains(g.host, st.searchInput) || Contains(LobbyMapLabel(g), st.searchInput);
}

bool RoomShown(const State &st, const OnlineLobby &g, int filter)
{
	return RoomInFilter(g, filter) && RoomMatchesSearch(st, g);
}

std::vector<int> Visible(const State &st)
{
	const TablePrefs order = TableOf(kTableRooms).prefs;
	auto key = [&](const OnlineLobby &g) -> std::string {
		char num[16];
		switch (order.sort) {
		case 1: return g.host;
		case 2: sprintf_s(num, "%03d", g.maxPlayers - g.players); return num;
		case 3: return LobbyMapLabel(g);
		case 4: sprintf_s(num, "%03d", static_cast<int>(g.mods.size())); return num;
		case 5: return g.specLobby ? "1" : "0";
		default: return g.name;
		}
	};
	// What the order compares, worked out once per room rather than on every comparison.
	struct Row {
		int index, group;
		int official;
		std::string key;
	};
	std::vector<Row> rows;
	for (size_t i = 0; i < st.lobbies.size(); i++) {
		const OnlineLobby &g = st.lobbies[i];
		if (RoomShown(st, g, st.filter)) rows.push_back({static_cast<int>(i), RoomGroup(g), TourneyLobby(g) ? 3 : ClanWarLobby(g) ? 2 : RankedLobby(g) ? 1 : 0, key(g)});
	}
	std::stable_sort(rows.begin(), rows.end(), [&](const Row &a, const Row &b) {
		// The groups in their order; in each, the tournament matches first, then the battles of the clans and the ranked games, as the matches people come to watch.
		if (a.group != b.group) return a.group < b.group;
		if (a.official != b.official) return a.official > b.official;
		const int c = _stricmp(a.key.c_str(), b.key.c_str());
		if (c != 0) return order.desc ? c > 0 : c < 0;
		return _stricmp(st.lobbies[a.index].name.c_str(), st.lobbies[b.index].name.c_str()) < 0;
	});
	std::vector<int> out;
	out.reserve(rows.size());
	for (const Row &r : rows) out.push_back(r.index);
	return out;
}
}

namespace mpui_impl {
namespace {
const ModInfo *ExactMod(const State &st, const OnlineMod &m)
{
	for (const ModInfo &i : st.mods) {
		if (_stricmp(i.id.c_str(), m.id.c_str()) == 0 && i.version == m.version && ModsCompareRoomCopy(i, m.copyKey) != RoomCopy::kOther &&
			ModsCompareRoomLayer(i, m.layer, m.layerKey) != RoomCopy::kOther) return &i;
	}
	return nullptr;
}

bool OtherCopy(const State &st, const OnlineMod &m)
{
	for (const ModInfo &i : st.mods) {
		if (_stricmp(i.id.c_str(), m.id.c_str()) == 0 && i.version == m.version) return true;
	}
	return false;
}
}
}

namespace mpui_impl {
const ModInfo *OlderInstalled(const State &st, const OnlineMod &m)
{
	const ModInfo *best = nullptr;
	for (const ModInfo &i : st.mods) {
		if (_stricmp(i.id.c_str(), m.id.c_str()) != 0 || ModsCompareVersions(i.version, m.version) >= 0) continue;
		if (!best || ModsCompareVersions(i.version, best->version) > 0) best = &i;
	}
	return best;
}
}

namespace mpui_impl {
namespace {
std::vector<ModRow> OnlineModRows(const State &st, const std::vector<OnlineMod> &mods, bool withStatus)
{
	std::vector<ModRow> rows;
	for (const OnlineMod &m : mods) {
		ModRow r;
		r.name = m.name + (m.version.empty() || m.name.find(m.version) != std::string::npos ? "" : " " + m.version);
		if (!m.layer.empty()) r.name += " \xC2\xB7 " + (m.layerName.empty() ? m.layer : m.layerName);
		r.kind = m.kind;
		if (withStatus) {
			const bool have = ExactMod(st, m) != nullptr;
			const bool other = !have && OtherCopy(st, m);
			const ModInfo *old = have || other ? nullptr : OlderInstalled(st, m);
			r.status = have ? Tr("Installed")
				: other ? Tr("Another copy installed") + " \xC2\xB7 " + HumanBytes(m.bytes)
				: old ? TrFmt("Version %s installed", {old->version}) + " \xC2\xB7 " + HumanBytes(m.bytes)
				: HumanBytes(m.bytes);
			r.color = have ? pal::ok : pal::redText;
		}
		rows.push_back(r);
	}
	return rows;
}
}
}

namespace mpui_impl {
// The game names its random maps "Random map: Continent", in its own language; the list of map types
// already says they are random, so only the part after the colon is shown.
std::string MapTypeLabel(const std::string &item)
{
	const size_t colon = item.find(": ");
	return colon == std::string::npos ? item : item.substr(colon + 2);
}

std::string PresetChoice(const char *key)
{
	return LangGameTextShown(key);
}

std::map<std::string, std::string> ParsePublishedOptions(const std::string &optionsText, std::vector<std::string> *order)
{
	std::map<std::string, std::string> pub;
	std::vector<std::string> keys;
	for (size_t from = 0; from < optionsText.size();) {
		size_t to = optionsText.find('\n', from);
		if (to == std::string::npos) to = optionsText.size();
		const std::string line = optionsText.substr(from, to - from);
		from = to + 1;
		const size_t colon = line.find(": ");
		if (colon == std::string::npos) continue;
		const std::string label = line.substr(0, colon), value = line.substr(colon + 2);
		const size_t suffix = sizeof(kOptionKeySuffix) - 1;
		if (label.size() > suffix && label.compare(label.size() - suffix, suffix, kOptionKeySuffix) == 0) {
			keys.push_back(label.substr(0, label.size() - suffix));
			keys.push_back(value);
			continue;
		}
		if (order && !pub.count(label)) order->push_back(label);
		pub[label] = value;
	}
	const size_t modPrefix = sizeof(kModOptionKeyPrefix) - 1;
	for (size_t i = 0; i + 1 < keys.size(); i += 2) {
		const auto it = pub.find(keys[i]);
		const std::string &key = keys[i + 1];
		if (it == pub.end() || key.empty()) continue;
		if (key.compare(0, modPrefix, kModOptionKeyPrefix) != 0) {
			it->second = LangGameTextShown(key);
			continue;
		}
		for (const ModOption &mo : ModOptions()) {
			if (mo.id != key.substr(modPrefix) || mo.name == keys[i]) continue;
			pub[mo.name] = it->second;
			pub.erase(keys[i]);
			if (order) std::replace(order->begin(), order->end(), keys[i], mo.name);
			break;
		}
	}
	return pub;
}

// The map chosen in the room, from the options the host publishes: the scenario, or the random map type
// without its "Random map: " part. Rooms made outside the room screen only have the name given at creation.
std::string LobbyMapLabel(const OnlineLobby &g)
{
	std::string type;
	for (size_t a = 0; a < g.optionsText.size();) {
		size_t b = g.optionsText.find('\n', a);
		if (b == std::string::npos) b = g.optionsText.size();
		const std::string line = g.optionsText.substr(a, b - a);
		if (line.compare(0, 10, "Scenario: ") == 0 && line.size() > 10) return line.substr(10);
		if (line.compare(0, 10, "Map type: ") == 0) type = line.substr(10);
		a = b + 1;
	}
	if (!type.empty()) return MapTypeLabel(type);
	return g.map.empty() || g.map == "Chosen in the room" ? Tr("In the room") : g.map;
}

uint64_t LobbyPlayerId(const OnlineLobby &g, const std::string &name)
{
	if (g.owner && PlayerNameMatches(name, g.host)) return g.owner;
	for (size_t i = 0; i < g.playerIds.size(); i++) {
		if (PlayerNameMatches(name, g.playerNames[i])) return g.playerIds[i];
	}
	return 0;
}

std::vector<ModRow> OnlineLobbyRows(const State &st, const OnlineLobby &g, bool withStatus)
{
	std::vector<ModRow> rows = OnlineModRows(st, g.mods, withStatus);
	if (g.modsRequiredOnly) {
		for (ModRow &r : rows) r.kind = 2;
	}
	return rows;
}

std::vector<ListLine> OnlineLobbyLines(const State &st, const OnlineLobby &g, bool withStatus)
{
	return BuildModLines(OnlineLobbyRows(st, g, withStatus), "None: the original game");
}

std::vector<OnlineMod> MissingMods(const State &st, const OnlineLobby &g)
{
	std::vector<OnlineMod> out;
	for (const OnlineMod &m : g.mods) {
		if (!ExactMod(st, m)) out.push_back(m);
	}
	return out;
}

std::string g_syncResult;

ListGeom g_pickGeomOut;
}

std::vector<uint32_t> g_bg;
