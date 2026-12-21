// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <climits>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "MinHook.h"
#include "hooks/hookcount.h"
#include "core/log.h"
#include "ui/modui.h"
#include "mods/hotswap.h"
#include "game/autosave.h"
#include "game/battlelist.h"
#include "mods/mods_campaign.h"
#include "mods/mods.h"
#include "net/mpsave.h"
#include "ui/mpui.h"
#include "mods/rootrules.h"
#include "mods/savelib.h"
#include "ui/savesui.h"
#include "ui/fullscreen.h"
#include "ui/hovertip.h"
#include "ui/scrollpane.h"
#include "ui/textedit.h"
#include "ui/widgets.h"
#include "i18n/tr.h"
#include "addr/engine.h"
#include "addr/state.h"
#include "addr/ui.h"
#include "addr/world.h"

using namespace ui;

namespace {
const int kDesignW = 1000, kDesignH = 640;
const int kTabCount = 5;

// Where the parts of the screen go. Over a running game it stays the window of kDesignW x kDesignH; over the menus it fills the screen,
// in the units of ScreenView.
struct Layout {
	bool full = false;
	int w = kDesignW, h = kDesignH;
	ScreenLayout screen;
	int tabsY = 56, toolY = 100, toolH = 28;
	int lx = 16, ly = 140, lw = 580, lh = 436;
	int dx = 612, dy = 140, dw = 372, dh = 436;
	int rowSingle = 46, rowHeader = 34, rowChild = 32;
	int buttonY = 590, buttonH = 36, buttonW = 120;
	// The detail card's thumbnail width, and the step and box of its lines of text.
	int thumbW = 256, line = 19, lineH = 18;
};

const int kScreenTabH = 52;
const int kPaneDetail = kPaneIdBase;

Layout LayoutFor(bool full, int w, int h)
{
	Layout l;
	if (!full) return l;
	l.full = true;
	l.w = w;
	l.h = h;
	l.screen = ScreenLayoutFor(w, h);
	const int m = l.screen.margin, inner = w - 2 * m, gap = l.screen.roomy ? 24 : 18;
	l.tabsY = l.screen.top;
	l.toolY = l.tabsY + kScreenTabH + gap;
	l.toolH = 40;
	l.buttonH = 48;
	l.buttonW = 170;
	l.buttonY = h - m - l.buttonH;
	l.ly = l.dy = l.toolY + l.toolH + gap;
	l.lh = l.dh = l.buttonY - gap - l.ly;
	l.dw = std::max(420, std::min(560, inner * 32 / 100));
	l.lx = m;
	l.lw = inner - l.dw - 32;
	l.dx = l.lx + l.lw + 32;
	l.rowSingle = 62;
	l.rowHeader = 46;
	l.rowChild = 42;
	l.thumbW = std::min({384, l.dw - 48, l.dh * 45 / 100 * 4 / 3});
	l.line = 25;
	l.lineH = 24;
	return l;
}
const char *const kTabNames[kTabCount] = {"Single player", "Adventure", "Conquest", "Replays", "Multiplayer"};

typedef void *(__fastcall *GetChild_t)(void *dlg, void *edx, int id, const char *cls);
typedef unsigned(__fastcall *GetText_t)(void *self, void *edx, char *buf, unsigned size);
typedef const char *(__fastcall *SetText_t)(void *self, void *edx, const char *text, int flag);
typedef const char *(__fastcall *DoSave_t)(void *dlg);
typedef void(__fastcall *Close_t)(void *dlg, void *edx, int arg);
typedef const char *(__cdecl *ShowSave_t)(int, int);
typedef void *(__fastcall *Assign_t)(void *self, void *edx, const char *text, unsigned len);

enum Action {
	kNone = 0,
	kClose,
	kTab,
	kRow,
	kHeader,
	kSortOpen,
	kSortPick,
	kSortClose,
	kShowAuto,
	kLoad,
	kRename,
	kDelete,
	kRenameOk,
	kRenameCancel,
	kDelOne,
	kHeaderToggle,
	kBlank,
	kDelNo,
	kSearchField,
	kRenameField,
	kClearSearch,
	kSave,
	kSaveOver,
	kNameField,
};

const char *const kSortNames[] = {"Date", "Name"};

enum Focus { kFocusNone = 0, kFocusSearch = 1, kFocusRename = 2, kFocusName = 3 };

struct ModCheck {
	std::vector<std::string> missing;
	std::vector<std::string> other;
	std::vector<std::string> inactive;
	std::vector<std::string> extra;
	bool differs = false;
	bool blocked = false;
	std::vector<std::string> rulesFolders;
	ModRuleset ruleset;
	bool needsActivation = false;
	// Every package the game needs is enabled and only the ruleset is not the one it was saved with.
	bool rulesetOnly = true;
	// The ruleset is another one but the game switches it in place when loading (no restart): `inactive` then only names it.
	bool inPlace = false;
	bool warn = false;
};

struct State {
	bool open = false;
	int tab = 0;
	bool showAuto = false;
	int sort = 0;
	bool sortOpen = false;
	std::vector<SaveRec> recs;
	std::string selPath;
	std::string selGroup;
	std::set<std::string> sel;
	std::string anchor;
	std::vector<SaveRec> delList;
	int delRows = 0;
	std::string delTitle;
	std::set<std::string> collapsed;
	ListState list;
	ListGeom listGeom;
	bool mouseDown = false;
	std::string search, renameText;
	int focus = kFocusNone;
	EditState edit;
	bool renaming = false;
	bool renameGroup = false;
	std::map<std::string, std::string> gameNames;
	// Bumped wherever recs or gameNames are read again, so the painted list knows to group them again.
	unsigned savesGen = 0;
	int confirm = 0;
	std::string pendingOnlineRoom;
	int mode = 0;
	void *dlg = nullptr;
	uintptr_t dlgGlobal = 0;
	std::vector<SaveRec> pendingDelete;
	bool busy = false;
	std::string nameText, pendingSave;
	bool pendingSaveOnline = false;
	bool escArmed = false, escFire = false;
	bool pendingCancel = false;
	int mouseX = 0, mouseY = 0;
	MpSaveInfo info;
	std::string activeHash, activeProfile;
	// Each opening of the screen: the checks of a frame are kept only for the one that computed them.
	unsigned session = 0;
	mutable std::map<std::string, ModCheck> modChecks;
	mutable DWORD modChecksTick = 0;
	int tabAction = -1, tabArg = 0;
	std::vector<Hit> hits;
	std::vector<std::string> rowPaths, hdrKeys, hdrPaths;
	std::string pendingLoad;
	DWORD closeAt = 0;
	ListState modList;
	ListGeom modGeom;
	std::string modListKey;
	// The layout of the last frame: the rows and the list's height depend on it.
	Layout lay;
	// The detail card scrolls when the save has more to show than the card holds; it starts at the top for each save.
	PaneScrolls detailScroll;
	std::string detailKey;
	ScrollDrag paneDrag;
	std::vector<PaneArea> panes;
	// The selection was chosen before a full-screen frame laid the list out: the first frame scrolls to it again with its own rows.
	bool revealSelection = false;
};

std::mutex g_lock;
State g_s;
Canvas g_canvas;
unsigned g_sessions = 0;

std::string Lower(std::string s)
{
	for (char &c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
	return s;
}

std::string ModLabel(const SaveMod &m)
{
	std::string s = !m.name.empty() ? m.name : !m.id.empty() ? m.id : m.folder;
	if (!m.version.empty() && Lower(s).find(Lower(m.version)) == std::string::npos) s += " " + m.version;
	return s;
}

ModCheck ComputeModCheck(const State &st, const SaveRec &r)
{
	ModCheck c;
	const bool sameSchema = r.modSchema == ModsRulesSchema();
	c.differs = sameSchema && !r.modHash.empty() && !st.activeHash.empty() && r.modHash != st.activeHash;
	const std::vector<ModInfo> installed = ModsSummaries();
	const ModProfile &mounted = ModsMountedProfile();
	if (c.differs) {
		for (const std::string &f : mounted.mods) {
			const ModInfo *on = nullptr;
			for (const ModInfo &i : installed) {
				if (_stricmp(i.folder.c_str(), f.c_str()) == 0) on = &i;
			}
			if (!on || !(on->gameplay || !ModsRulesetOf(mounted.ruleset, on->folder).empty())) continue;
			bool inSave = false;
			for (const SaveMod &m : r.mods) {
				inSave = inSave || (!m.id.empty() && _stricmp(on->id.c_str(), m.id.c_str()) == 0) ||
					(!m.folder.empty() && _stricmp(on->folder.c_str(), m.folder.c_str()) == 0);
			}
			if (!inSave) c.extra.push_back(on->name + (on->version.empty() ? "" : " " + on->version));
		}
	}
	if (r.mods.empty()) {
		c.warn = c.differs || !c.extra.empty();
		return c;
	}
	for (const SaveMod &m : r.mods) {
		const ModInfo *found = nullptr;
		for (const ModInfo &i : installed) {
			if ((!m.id.empty() && _stricmp(i.id.c_str(), m.id.c_str()) == 0) || (!m.folder.empty() && _stricmp(i.folder.c_str(), m.folder.c_str()) == 0)) {
				found = &i;
				break;
			}
		}
		const bool rules = !m.ruleset.empty() || m.rulesetPackage || (m.kind >= 0 ? m.kind == kModRules : m.oldGameplay);
		if (!found) {
			if (rules) c.missing.push_back(ModLabel(m));
			continue;
		}
		// The package itself as the ruleset (no layer): valid while the package still has root files that replace the game's and no layers.
		const bool savedEntry = m.rulesetPackage && m.ruleset.empty() && found->layers.empty() && ModsHasGlobalRoot(*found);
		const bool mountedEntry = mods_impl::RootEntryMounted(found->folder, mounted.ruleset.pack, mounted.ruleset.id, ModsHasGlobalRoot(*found), !found->layers.empty());
		if (!found->gameplay && m.ruleset.empty() && !savedEntry && ModsRulesetOf(mounted.ruleset, found->folder).empty() && !mountedEntry) continue;
		c.rulesFolders.push_back(found->folder);
		const ModLayer *savedLayer = ModsFindLayer(*found, m.ruleset);
		if (savedLayer || savedEntry) {
			c.ruleset.pack = found->folder;
			c.ruleset.id = savedLayer ? savedLayer->id : std::string();
		}
		bool active = false;
		for (const std::string &f : mounted.mods) active = active || _stricmp(f.c_str(), found->folder.c_str()) == 0;
		// Loaded with the ruleset it was saved with, or with none if it was saved with none.
		const bool sameRuleset = _stricmp(ModsRulesetOf(mounted.ruleset, found->folder).c_str(), m.ruleset.c_str()) == 0 && mountedEntry == savedEntry;
		const bool otherVersion = !m.version.empty() && !found->version.empty() && ModsCompareVersions(m.version, found->version) != 0;
		const bool otherFiles = sameSchema && !m.hash.empty() && !found->gameplayHash.empty() && m.hash != found->gameplayHash;
		const bool otherLayerFiles = sameSchema && savedLayer && !m.rulesetHash.empty() && !savedLayer->gameplayHash.empty() && m.rulesetHash != savedLayer->gameplayHash;
		if (otherVersion) c.other.push_back(ModLabel(m) + Tr(" (you have ") + found->version + ")");
		else if ((!m.ruleset.empty() && !savedLayer) || (m.rulesetPackage && !savedEntry && m.ruleset.empty())) c.other.push_back(ModLabel(m) + Tr(" (without its ruleset)"));
		else if (otherFiles || otherLayerFiles) c.other.push_back(ModLabel(m) + Tr(" (different files)"));
		else if (!active || !sameRuleset) {
			std::string label = ModLabel(m);
			if (!sameRuleset) label += " \xC2\xB7 " + (savedLayer ? savedLayer->name : savedEntry ? TrFmt("%s (original ruleset)", {found->name}) : Tr("Original (HD)"));
			if (!active) c.rulesetOnly = false;
			c.inactive.push_back(label);
		}
	}
	c.blocked = !c.missing.empty();
	c.needsActivation = c.missing.empty() && !c.inactive.empty();
	c.inPlace = SaveSwitchesInPlace(SaveKindSwitchesInPlace(r.kind), c.needsActivation, c.rulesetOnly, !c.extra.empty(), c.needsActivation && ModsCanSwitchWithoutRestart(c.ruleset));
	if (c.inPlace) c.needsActivation = false;
	// The saved hash differs from the active one because of the ruleset alone: that is not a warning when the switch is made for you.
	c.warn = (c.differs && !c.inPlace) || c.needsActivation || !c.other.empty() || !c.extra.empty();
	return c;
}

ModCheck CheckFor(const State &st, const SaveRec &r)
{
	const DWORD now = GetTickCount();
	if (now - st.modChecksTick > 2000) {
		st.modChecks.clear();
		st.modChecksTick = now;
	}
	auto it = st.modChecks.find(r.vfsPath);
	if (it == st.modChecks.end()) it = st.modChecks.emplace(r.vfsPath, ComputeModCheck(st, r)).first;
	return it->second;
}

std::string Join(const std::vector<std::string> &v, const char *sep = ", ")
{
	std::string s;
	for (const std::string &x : v) s += (s.empty() ? "" : sep) + x;
	return s;
}

std::string CampaignOf(const State &st, const SaveRec &rec)
{
	if (!rec.campaign.empty() || (rec.kind != kSaveAdventure && rec.kind != kSaveConquest)) return rec.campaign;
	const std::string key = SaveLibGroupKey(rec);
	for (const SaveRec &r : st.recs) {
		if (r.kind == rec.kind && !r.campaign.empty() && SaveLibGroupKey(r) == key) return r.campaign;
	}
	return "";
}

std::string TimeText(uint64_t ft)
{
	FILETIME f = {static_cast<DWORD>(ft), static_cast<DWORD>(ft >> 32)}, l;
	SYSTEMTIME s;
	if (!FileTimeToLocalFileTime(&f, &l) || !FileTimeToSystemTime(&l, &s)) return "";
	char buf[48];
	sprintf_s(buf, "%02d/%02d/%04d %02d:%02d", s.wDay, s.wMonth, s.wYear, s.wHour, s.wMinute);
	return buf;
}

bool TabMatches(const SaveRec &r, int tab)
{
	switch (tab) {
	case 0: return r.kind == kSaveStrategy && !r.online;
	case 1: return r.kind == kSaveAdventure;
	case 2: return r.kind == kSaveConquest;
	case 3: return r.kind == kSaveReplay;
	default: return r.kind == kSaveStrategy && r.online;
	}
}

std::string SaveName(const State &st)
{
	std::string name = st.nameText;
	while (!name.empty() && name.back() == ' ') name.pop_back();
	while (!name.empty() && name.front() == ' ') name.erase(0, 1);
	return name;
}

bool SaveExists(const State &st, const std::string &name)
{
	for (const SaveRec &r : st.recs) {
		if (TabMatches(r, st.tab) && _stricmp(r.baseName.c_str(), name.c_str()) == 0) return true;
	}
	return false;
}

const SaveRec *FindRec(const State &st, const std::string &path)
{
	const std::string want = Lower(path);
	for (const SaveRec &r : st.recs) {
		if (Lower(r.vfsPath) == want) return &r;
	}
	return nullptr;
}

struct Row {
	int kind = 0;
	int rec = -1;
	std::string key;
	std::string title;
	int count = 0;
	bool collapsed = false;
	int y = 0, h = 0;
};

struct View {
	std::vector<Row> rows;
	int total = 0;
	int counts[kTabCount] = {};
};

std::string PartidaTitle(const State &st, const std::string &key, int kind)
{
	const auto it = st.gameNames.find(key);
	if (it != st.gameNames.end()) return it->second;
	for (auto r = st.recs.rbegin(); r != st.recs.rend(); ++r) {
		if (r->kind == kind && SaveLibGroupKey(*r) == key) return Tr("Game from ") + TimeText(r->time);
	}
	return "";
}

View BuildView(const State &st)
{
	View v;
	for (const SaveRec &r : st.recs) {
		if (!st.showAuto && r.autosave) continue;
		for (int t = 0; t < kTabCount; t++) {
			if (TabMatches(r, t)) v.counts[t]++;
		}
	}
	struct Group {
		std::string key, title;
		std::vector<int> recs;
	};
	std::vector<Group> groups;
	std::map<std::string, size_t> index;
	const std::string needle = Lower(st.search);
	for (size_t i = 0; i < st.recs.size(); i++) {
		const SaveRec &r = st.recs[i];
		if (!TabMatches(r, st.tab) || (!st.showAuto && r.autosave)) continue;
		if (!needle.empty() && Lower(r.name).find(needle) == std::string::npos && Lower(r.campaign).find(needle) == std::string::npos) continue;
		const std::string key = SaveLibGroupKey(r);
		auto it = index.find(key);
		if (it == index.end()) {
			index[key] = groups.size();
			groups.push_back({key, "", {}});
			it = index.find(key);
		}
		groups[it->second].recs.push_back(static_cast<int>(i));
	}
	for (Group &g : groups) g.title = PartidaTitle(st, g.key, st.recs[g.recs[0]].kind);
	if (st.sort == 1) {
		std::stable_sort(groups.begin(), groups.end(), [](const Group &a, const Group &b) { return Lower(a.title) < Lower(b.title); });
	}
	int y = 0;
	auto add = [&](Row r, int h) {
		r.y = y;
		r.h = h;
		y += h;
		v.rows.push_back(r);
	};
	for (const Group &g : groups) {
		Row r;
		r.key = g.key;
		r.count = static_cast<int>(g.recs.size());
		const bool legacy = g.key.compare(0, 2, "l:") == 0;
		if (g.recs.size() == 1 && legacy) {
			r.kind = 0;
			r.rec = g.recs[0];
			add(r, st.lay.rowSingle);
			continue;
		}
		r.kind = 1;
		r.title = g.title;
		r.rec = g.recs[0];
		r.collapsed = st.collapsed.count(g.key) != 0;
		add(r, st.lay.rowHeader);
		if (r.collapsed) continue;
		for (int i : g.recs) {
			Row c;
			c.kind = 2;
			c.rec = i;
			c.key = g.key;
			add(c, st.lay.rowChild);
		}
	}
	v.total = y;
	return v;
}

// Everything BuildView reads: what it starts to read must be added here, or the painted list stays stale.
struct ViewKey {
	unsigned session = 0, savesGen = 0;
	size_t saves = 0;
	int tab = 0, sort = 0;
	bool showAuto = false;
	std::string search;
	std::set<std::string> collapsed;
	int rowSingle = 0, rowHeader = 0, rowChild = 0;
	bool operator==(const ViewKey &o) const
	{
		return session == o.session && savesGen == o.savesGen && saves == o.saves && tab == o.tab && sort == o.sort && showAuto == o.showAuto &&
			search == o.search && collapsed == o.collapsed && rowSingle == o.rowSingle && rowHeader == o.rowHeader && rowChild == o.rowChild;
	}
};

ViewKey ViewKeyOf(const State &st)
{
	ViewKey k;
	k.session = st.session;
	k.savesGen = st.savesGen;
	k.saves = st.recs.size();
	k.tab = st.tab;
	k.sort = st.sort;
	k.showAuto = st.showAuto;
	k.search = st.search;
	k.collapsed = st.collapsed;
	k.rowSingle = st.lay.rowSingle;
	k.rowHeader = st.lay.rowHeader;
	k.rowChild = st.lay.rowChild;
	return k;
}

// The list as last painted, kept while nothing it is built from changes: grouping the saves looks up each game's title through all of
// them, too slow for every frame. Only the drawing uses it, on its own thread.
struct PaintedView {
	bool built = false;
	ViewKey key;
	View view;
};
PaintedView g_painted;

const View &PaintedViewOf(const State &st)
{
	const ViewKey key = ViewKeyOf(st);
	if (!g_painted.built || !(g_painted.key == key)) {
		g_painted.view = BuildView(st);
		g_painted.key = key;
		g_painted.built = true;
	}
	return g_painted.view;
}

std::string RowId(const State &st, const Row &r)
{
	return r.kind == 1 ? "g:" + r.key : "p:" + Lower(st.recs[r.rec].vfsPath);
}

std::string PrimaryId(const State &st)
{
	if (!st.selGroup.empty()) return "g:" + st.selGroup;
	return st.selPath.empty() ? "" : "p:" + st.selPath;
}

bool RowSelected(const State &st, const Row &r)
{
	return r.rec >= 0 && st.sel.count(RowId(st, r)) != 0;
}

void FixSelection(State &st)
{
	const View v = BuildView(st);
	std::set<std::string> visible;
	for (const Row &r : v.rows) visible.insert(RowId(st, r));
	for (auto it = st.sel.begin(); it != st.sel.end();) it = visible.count(*it) ? std::next(it) : st.sel.erase(it);
	if (!visible.count(st.anchor)) st.anchor.clear();
	const std::string prim = PrimaryId(st);
	if (visible.count(prim)) {
		if (st.sel.empty()) st.sel.insert(prim);
		if (st.sel.count(prim)) return;
	}
	st.selPath.clear();
	st.selGroup.clear();
	st.info = MpSaveInfo();
	if (st.mode == 1 && st.sel.empty()) {
		st.anchor.clear();
		return;
	}
	for (const Row &r : v.rows) {
		if (!st.sel.empty() && !RowSelected(st, r)) continue;
		st.selPath = Lower(st.recs[r.rec].vfsPath);
		if (r.kind == 1) st.selGroup = r.key;
		st.sel.insert(RowId(st, r));
		break;
	}
	if (st.anchor.empty()) st.anchor = PrimaryId(st);
	st.renaming = false;
}

void ClearSelection(State &st)
{
	st.selPath.clear();
	st.selGroup.clear();
	st.sel.clear();
	st.anchor.clear();
	st.info = MpSaveInfo();
}

void UpdatePlayers(State &st)
{
	st.info = MpSaveInfo();
	const SaveRec *r = FindRec(st, st.selPath);
	if (!r || r->kind != kSaveStrategy) return;
	st.info = MpSaveReadInfo(r->vfsPath);
	// A replay is no save the game can read: its players are the ones the mod noted beside it when it was written.
	if ((!st.info.valid || st.info.players.empty()) && !r->players.empty()) {
		st.info = MpSaveInfo();
		st.info.valid = true;
		for (const SavePlayer &sp : r->players) {
			MpSavePlayer p;
			p.name = sp.name;
			p.color555 = sp.color555;
			p.type = sp.ai ? 1 : 3;
			st.info.players.push_back(p);
		}
	}
}

void SetPrimary(State &st, const std::string &path, const std::string &group)
{
	const std::string want = Lower(path);
	st.selGroup = group;
	if (want == st.selPath) return;
	st.selPath = want;
	st.renaming = false;
	if (st.focus == kFocusRename) st.focus = kFocusNone;
	UpdatePlayers(st);
}

void Select(State &st, const std::string &path)
{
	SetPrimary(st, path, "");
	st.sel = {"p:" + st.selPath};
	st.anchor = "p:" + st.selPath;
}

void SelectGroup(State &st, const std::string &key, const std::string &latestPath)
{
	SetPrimary(st, latestPath, key);
	st.sel = {"g:" + key};
	st.anchor = "g:" + key;
	st.renaming = false;
}

void SelectRow(State &st, const Row &r)
{
	if (r.kind == 1) SelectGroup(st, r.key, st.recs[r.rec].vfsPath);
	else Select(st, st.recs[r.rec].vfsPath);
}

void SetPrimaryRow(State &st, const Row &r)
{
	SetPrimary(st, st.recs[r.rec].vfsPath, r.kind == 1 ? r.key : "");
}

void SelectRange(State &st, const View &v, int a, int b, bool keepOthers)
{
	if (!keepOthers) st.sel.clear();
	for (int i = std::min(a, b); i <= std::max(a, b); i++) st.sel.insert(RowId(st, v.rows[i]));
}

int RowIndexOf(const State &st, const View &v, const std::string &id)
{
	for (size_t i = 0; i < v.rows.size(); i++) {
		if (RowId(st, v.rows[i]) == id) return static_cast<int>(i);
	}
	return -1;
}

void ClickRow(State &st, const Row &r, bool ctrl, bool shift)
{
	const View v = BuildView(st);
	const std::string id = RowId(st, r);
	const int anchor = RowIndexOf(st, v, st.anchor);
	const int at = RowIndexOf(st, v, id);
	if (shift && anchor >= 0 && at >= 0) {
		SelectRange(st, v, anchor, at, ctrl);
		SetPrimaryRow(st, r);
		return;
	}
	if (ctrl) {
		if (st.sel.count(id) && st.sel.size() > 1) {
			st.sel.erase(id);
			if (PrimaryId(st) == id) {
				for (const Row &o : v.rows) {
					if (RowSelected(st, o)) {
						SetPrimaryRow(st, o);
						break;
					}
				}
			}
		}
		else {
			st.sel.insert(id);
			SetPrimaryRow(st, r);
		}
		st.anchor = id;
		return;
	}
	SelectRow(st, r);
}

void ScrollToSelection(State &st)
{
	const View v = BuildView(st);
	const std::string prim = PrimaryId(st);
	for (const Row &r : v.rows) {
		if (RowId(st, r) != prim) continue;
		if (r.y < st.list.scroll) st.list.scroll = r.y;
		else if (r.y + r.h > st.list.scroll + st.lay.lh - 2) st.list.scroll = r.y + r.h - (st.lay.lh - 2);
		break;
	}
	st.list.scroll = std::max(0, std::min(st.list.scroll, std::max(0, v.total - (st.lay.lh - 2))));
}

void MoveSelection(State &st, int delta, bool toEnd = false, bool extend = false)
{
	const View v = BuildView(st);
	if (v.rows.empty()) return;
	const int count = static_cast<int>(v.rows.size());
	const int found = RowIndexOf(st, v, PrimaryId(st));
	const int cur = found < 0 ? 0 : found;
	int next = toEnd ? (delta < 0 ? 0 : count - 1) : cur + delta;
	next = std::max(0, std::min(count - 1, next));
	const Row &row = v.rows[next];
	const int anchor = RowIndexOf(st, v, st.anchor);
	if (extend && anchor >= 0) {
		SelectRange(st, v, anchor, next, false);
		SetPrimaryRow(st, row);
	}
	else {
		SelectRow(st, row);
	}
	ScrollToSelection(st);
}

void SelectAll(State &st)
{
	const View v = BuildView(st);
	if (v.rows.empty()) return;
	SelectRange(st, v, 0, static_cast<int>(v.rows.size()) - 1, false);
	if (st.anchor.empty()) st.anchor = RowId(st, v.rows[0]);
}

bool InGame() { return *reinterpret_cast<void **>(addr::kGame) != nullptr; }

void ExecuteLoad(const SaveRec &rec)
{
	LogI("saves", "load \"%s\"%s", rec.vfsPath.c_str(), rec.online ? " (online)" : "");
	if (rec.online && rec.kind == kSaveStrategy && !InGame() && MpUiHostSave(rec.vfsPath)) return;
	const std::string &path = rec.vfsPath;
	reinterpret_cast<Assign_t>(addr::kStringAssign)(reinterpret_cast<void *>(addr::kSaveName), nullptr, path.c_str(), static_cast<unsigned>(path.size()));
	*reinterpret_cast<int *>(rec.kind == kSaveReplay ? addr::kReplayRequest : addr::kLoadRequest) = 1;
	if (char *frame = *reinterpret_cast<char **>(addr::kMenuFrame)) *reinterpret_cast<int *>(frame + 0x6c) = 1;
}

bool DialogAlive(void *dlg, uintptr_t global) { return dlg && *reinterpret_cast<void **>(global) == dlg; }

void CallClose(void *dlg)
{
	void **vt = *reinterpret_cast<void ***>(dlg);
	reinterpret_cast<Close_t>(vt[0x6c / 4])(dlg, nullptr, 0);
}

void CloseDialog(void *dlg, uintptr_t global)
{
	if (DialogAlive(dlg, global)) CallClose(dlg);
}

void CloseDialogDone(void *dlg)
{
	*reinterpret_cast<int *>(static_cast<char *>(dlg) + 0x80) = 0;
	CallClose(dlg);
}

void ExecuteCancel(void *dlg, uintptr_t global)
{
	LogW("saves", "cancelled");
	CloseDialog(dlg, global);
}

void ExecuteSave(void *dlg, const std::string &name, bool online)
{
	if (!DialogAlive(dlg, addr::kSaveDlg)) {
		ModUiToast("The save window no longer exists", true);
		return;
	}
	void **vt = *reinterpret_cast<void ***>(dlg);
	void *ctrl = reinterpret_cast<GetChild_t>(vt[0x7c / 4])(dlg, nullptr, 0x1004, *reinterpret_cast<const char **>(addr::kClassNameCUITextW));
	if (!ctrl) {
		LogW("saves", "the save dialog has no name box");
		ModUiToast("Couldn't save the game", true);
		CloseDialog(dlg, addr::kSaveDlg);
		return;
	}
	if (online) {
		char *folderStr = static_cast<char *>(dlg) + 0x60;
		const unsigned size = *reinterpret_cast<unsigned *>(folderStr + 0x14);
		const unsigned cap = *reinterpret_cast<unsigned *>(folderStr + 0x18);
		const char *text = cap < 0x10 ? folderStr + 4 : *reinterpret_cast<const char *const *>(folderStr + 4);
		const std::string folder = text && size < 1024 ? std::string(text, size) : std::string();
		const std::string sub = std::string(kSaveOnlineFolder) + "/";
		std::string profile = folder.empty() ? "" : folder.substr(0, folder.size() - 1);
		profile = profile.substr(profile.find_last_of("/\\") + 1);
		if (folder.empty() || (folder.back() != '/' && folder.back() != '\\')) {
			LogW("saves", "unexpected save dialog folder (\"%s\"); saving to the profile's", folder.c_str());
		}
		else if (folder.size() < sub.size() || _stricmp(folder.c_str() + folder.size() - sub.size(), sub.c_str()) != 0) {
			if (SaveLibEnsureOnlineDir(profile)) {
				const std::string online = folder + sub;
				reinterpret_cast<Assign_t>(addr::kStringAssign)(folderStr, nullptr, online.c_str(), static_cast<unsigned>(online.size()));
			}
			else {
				LogW("saves", "could not create folder %s of profile \"%s\"; saving to the profile's", kSaveOnlineFolder, profile.c_str());
			}
		}
	}
	LogI("saves", "save \"%s\"%s", name.c_str(), online ? " (online)" : "");
	reinterpret_cast<SetText_t>(addr::kSetTextUtf8)(ctrl, nullptr, name.c_str(), 1);
	const char *err = reinterpret_cast<DoSave_t>(vt[0xa0 / 4])(dlg);
	if (!err) {
		CloseDialogDone(dlg);
		return;
	}
	LogW("saves", "the game could not save: %s", err);
	ModUiToast("Couldn't save the game", true);
	std::lock_guard<std::mutex> lock(g_lock);
	g_s.busy = false;
	g_s.closeAt = 0;
	g_s.open = DialogAlive(dlg, addr::kSaveDlg);
}

std::vector<SaveRec> GroupRecs(const State &st, const SaveRec &rec)
{
	std::vector<SaveRec> out;
	const std::string key = SaveLibGroupKey(rec);
	for (const SaveRec &r : st.recs) {
		if (r.kind == rec.kind && SaveLibGroupKey(r) == key) out.push_back(r);
	}
	return out;
}

std::string CountsText(const std::vector<SaveRec> &list)
{
	int autos = 0;
	for (const SaveRec &r : list) autos += r.autosave ? 1 : 0;
	const int manual = static_cast<int>(list.size()) - autos;
	return (manual ? std::to_string(manual) + Tr(manual == 1 ? " save" : " saves") + (autos ? Tr(" and ") : "") : std::string()) +
		(autos ? std::to_string(autos) + Tr(autos == 1 ? " autosave" : " autosaves") : std::string());
}

struct DelPlan {
	std::vector<SaveRec> list;
	int rows = 0;
	std::string title;
};

DelPlan PlanDelete(const State &st, const View &v)
{
	DelPlan plan;
	std::set<std::string> seen;
	auto add = [&](const SaveRec &r) {
		if (seen.insert(Lower(r.vfsPath)).second) plan.list.push_back(r);
	};
	for (const Row &r : v.rows) {
		if (!RowSelected(st, r)) continue;
		plan.rows++;
		const SaveRec &rec = st.recs[r.rec];
		if (r.kind == 2) {
			add(rec);
			continue;
		}
		const std::vector<SaveRec> all = GroupRecs(st, rec);
		if (r.kind == 1 || all.size() > 1) {
			for (const SaveRec &g : all) add(g);
			plan.title = PartidaTitle(st, SaveLibGroupKey(rec), rec.kind);
		}
		else {
			add(rec);
		}
	}
	return plan;
}

void DoAction(State &st, int action, int arg)
{
	if (action != kSortOpen) st.sortOpen = false;
	if (st.renaming && action != kRenameField && action != kRenameOk && action != kRenameCancel) {
		if (action == kRow || action == kHeader || action == kBlank) {
			DoAction(st, kRenameOk, 0);
			if (st.renaming) DoAction(st, kRenameCancel, 0);
			return;
		}
		DoAction(st, kRenameCancel, 0);
	}
	const SaveRec *sel = FindRec(st, st.selPath);
	switch (action) {
	case kClose:
		if (st.dlg) {
			st.pendingCancel = true;
			st.busy = true;
			st.closeAt = GetTickCount();
		}
		else {
			st.open = false;
		}
		break;
	case kTab:
		if (arg >= 0 && arg < kTabCount && arg != st.tab) {
			st.tab = arg;
			st.list.scroll = 0;
			st.renaming = false;
			st.focus = kFocusNone;
			FixSelection(st);
			UpdatePlayers(st);
		}
		break;
	case kRow:
	case kHeader: {
		const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0, shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
		const bool header = action == kHeader;
		const std::vector<std::string> &ids = header ? st.hdrKeys : st.rowPaths;
		if (arg < 0 || arg >= static_cast<int>(ids.size())) break;
		const View v = BuildView(st);
		const int at = RowIndexOf(st, v, header ? "g:" + st.hdrKeys[arg] : "p:" + Lower(st.rowPaths[arg]));
		if (at >= 0) ClickRow(st, v.rows[at], ctrl, shift);
		else if (header) SelectGroup(st, st.hdrKeys[arg], st.hdrPaths[arg]);
		else Select(st, st.rowPaths[arg]);
		if (st.mode == 1 && !header && st.sel.size() == 1) {
			if (const SaveRec *r = FindRec(st, st.selPath)) st.nameText = r->baseName;
		}
		break;
	}
	case kHeaderToggle:
		if (arg >= 0 && arg < static_cast<int>(st.hdrKeys.size())) {
			const std::string key = st.hdrKeys[arg];
			if (st.collapsed.erase(key) == 0) {
				st.collapsed.insert(key);
				if (sel && st.selGroup.empty() && SaveLibGroupKey(*sel) == key) SelectGroup(st, key, st.hdrPaths[arg]);
			}
		}
		break;
	case kBlank:
		if ((GetKeyState(VK_CONTROL) & 0x8000) || (GetKeyState(VK_SHIFT) & 0x8000)) break;
		ClearSelection(st);
		st.renaming = false;
		if (st.mode == 1) {
			st.nameText.clear();
			st.focus = kFocusName;
			EditSelectAll(st.nameText, st.edit);
		}
		break;
	case kSortOpen:
		st.sortOpen = !st.sortOpen;
		break;
	case kSortPick:
		st.tabAction = -1;
		st.sort = std::max(0, std::min(static_cast<int>(std::size(kSortNames)) - 1, arg));
		st.list.scroll = 0;
		break;
	case kShowAuto:
		st.showAuto = !st.showAuto;
		st.list.scroll = 0;
		FixSelection(st);
		UpdatePlayers(st);
		break;
	case kNameField:
		st.focus = kFocusName;
		break;
	case kSave:
	case kSaveOver: {
		if (st.mode != 1) break;
		const std::string name = SaveName(st);
		if (!SaveLibValidName(name) || name.find('-') != std::string::npos) {
			ModUiToast("That name is not valid (no - < > : \" / \\ | ? *)", true);
			break;
		}
		if (SaveExists(st, name) && action == kSave) {
			st.confirm = 2;
			break;
		}
		st.confirm = 0;
		st.pendingSave = name;
		st.pendingSaveOnline = st.tab == 4;
		st.busy = true;
		st.closeAt = GetTickCount();
		break;
	}
	case kLoad:
		if (st.mode == 1) break;
		if (sel && st.sel.size() == 1) {
			ModCheck mc = CheckFor(st, *sel);
			// A campaign of Imperivm I or II is loaded with its own content, and anything else without it.
			std::vector<std::string> ids;
			for (const SaveMod &m : sel->mods) ids.push_back(m.id);
			int campaign = CampaignGameOfMods(ids);
			// Those of the first conversions do not name the content with the classes.
			if (!campaign) campaign = BattleGameOf(CampaignOf(st, *sel));
			if (campaign != ModsCampaignSession() && mc.missing.empty()) {
				const std::string path = sel->vfsPath;
				LogI("saves", "\"%s\" is played with other content (campaign %d), asking to restart", path.c_str(), campaign);
				ModUiAsk("Restart the game", campaign ? "The campaign is loaded on its own, without touching your content." : "The campaign is closed and your content comes back.",
					"Restart", [campaign, path] {
						CampaignResume resume;
						resume.save = path;
						if (!ModsRestartForCampaign(campaign, resume)) ModUiToast("This campaign is not fully installed: download it from its card first.", true);
					});
				break;
			}
			if (mc.blocked) {
				LogW("saves", "\"%s\" not loaded: missing mods (%s)", sel->vfsPath.c_str(), Join(mc.missing).c_str());
				ModUiToast(TrFmt("You can't load this game: you are missing content (%s). See the list in the game's details.", {ShortList(mc.missing)}), true);
				break;
			}
			// Only the ruleset differs and it can be mounted in place: no restart (the game reads its data again when the game loads). An online
			// save opened from a running game is hosted in a room after the game is left: the room does its own switch, in the menu.
			if (mc.inPlace && !(sel->online && sel->kind == kSaveStrategy && InGame())) {
				if (ModsSwitchRulesetAndRemember(mc.ruleset)) {
					LogI("saves", "\"%s\" needs other rules; switched in place without a restart", sel->vfsPath.c_str());
					st.modChecks.clear();
				}
				else {
					// The screen said it would switch and it could not: the way it was before.
					LogW("saves", "\"%s\": the rules could not be switched in place; asking to restart", sel->vfsPath.c_str());
					mc.needsActivation = true;
				}
			}
			if (mc.needsActivation) {
				const ModProfile loose = ModsLooseProfileWith(mc.rulesFolders, mc.ruleset);
				if (!ModsSaveProfile(loose)) {
					ModUiToast("The content of the game could not be enabled.", true);
					break;
				}
				ModsSetActiveProfileName(loose.name);
				LogI("saves", "\"%s\" needs %s enabled; profile \"%s\" ready, asking to restart", sel->vfsPath.c_str(), Join(mc.inactive).c_str(), loose.name.c_str());
				std::vector<std::string> items;
				std::vector<std::string> off;
				for (const std::string &f : ModsMountedProfile().mods) {
					ModInfo m;
					if (!ModsFind(f, m) || !ModsIsRulesPack(m)) continue;
					if (std::find_if(mc.rulesFolders.begin(), mc.rulesFolders.end(), [&](const std::string &r) { return _stricmp(r.c_str(), f.c_str()) == 0; }) != mc.rulesFolders.end()) continue;
					off.push_back(m.name + (m.version.empty() || m.name.find(m.version) != std::string::npos ? "" : " " + m.version));
				}
				if (off.empty()) {
					items = mc.inactive;
				}
				else {
					items.push_back("##" + Tr("Will be enabled:"));
					items.insert(items.end(), mc.inactive.begin(), mc.inactive.end());
					items.push_back("##" + Tr("Will be disabled (this game does not use them):"));
					items.insert(items.end(), off.begin(), off.end());
				}
				// The package is enabled in the mounted profile and only the ruleset differs: say why that ruleset is not switched in place.
				const std::string why = mc.rulesetOnly ? ModUiRestartReason(mc.ruleset) : std::string();
				ModUiAskRestart(Tr("This game needs content that is not enabled. The game will restart to enable it; afterwards, load it again.") + why, -1,
					items, off.empty() ? "Content that will be enabled:" : "");
				break;
			}
			if (sel->online && sel->kind == kSaveStrategy && InGame()) {
				if (MpSaveInMultiplayer()) {
					ModUiToast("You are in an online game: leave it to load another one.");
					break;
				}
				st.pendingOnlineRoom = sel->vfsPath;
				if (st.dlg) {
					st.busy = true;
					st.closeAt = GetTickCount();
				}
				else {
					st.open = false;
				}
				break;
			}
			st.pendingLoad = sel->vfsPath;
			if (st.dlg) {
				st.busy = true;
				st.closeAt = GetTickCount();
			}
			else {
				st.open = false;
			}
		}
		break;
	case kRename:
		if (sel && st.sel.size() == 1) {
			st.renameGroup = !st.selGroup.empty();
			st.renaming = true;
			st.renameText = st.renameGroup ? PartidaTitle(st, st.selGroup, sel->kind) : sel->name;
			st.focus = kFocusRename;
			EditSelectAll(st.renameText, st.edit);
			ScrollToSelection(st);
		}
		break;
	case kRenameField:
		if (st.renaming) st.focus = kFocusRename;
		break;
	case kRenameCancel:
		st.renaming = false;
		if (st.focus == kFocusRename) st.focus = kFocusNone;
		break;
	case kRenameOk:
		if (sel && st.renaming && st.renameGroup) {
			std::string name = st.renameText;
			while (!name.empty() && name.back() == ' ') name.pop_back();
			while (!name.empty() && name.front() == ' ') name.erase(0, 1);
			if (name != PartidaTitle(st, SaveLibGroupKey(*sel), sel->kind)) {
				SaveLibSetGameName(sel->profile, SaveLibGroupKey(*sel), name);
				st.gameNames = SaveLibLoadGameNames(sel->profile);
				st.savesGen++;
			}
			st.renaming = false;
			st.renameGroup = false;
			if (st.focus == kFocusRename) st.focus = kFocusNone;
			break;
		}
		if (sel && st.renaming) {
			SaveRec rec = *sel;
			std::string name = st.renameText;
			while (!name.empty() && name.back() == ' ') name.pop_back();
			const std::string err = SaveLibRename(rec, name);
			if (!err.empty()) {
				ModUiToast(err, true);
				break;
			}
			const std::string ext = rec.vfsPath.substr(rec.vfsPath.size() - 4);
			const std::string newPath = rec.vfsPath.substr(0, rec.vfsPath.find_last_of('/') + 1) + name + (rec.campaign.empty() ? "" : "-" + rec.campaign) + ext;
			st.renaming = false;
			if (st.focus == kFocusRename) st.focus = kFocusNone;
			st.recs = SaveLibScan();
			st.savesGen++;
			st.selPath = Lower(newPath);
			FixSelection(st);
			if (st.mode == 1) st.nameText = name + (rec.campaign.empty() ? "" : "-" + rec.campaign);
			ScrollToSelection(st);
		}
		break;
	case kDelete:
		if (sel) {
			const DelPlan plan = PlanDelete(st, BuildView(st));
			if (plan.list.empty()) break;
			st.delList = plan.list;
			st.delRows = plan.rows;
			st.delTitle = plan.title;
			st.confirm = plan.rows == 1 && plan.list.size() == 1 ? 1 : 3;
		}
		break;
	case kDelNo:
		st.confirm = 0;
		break;

	case kDelOne:
		st.confirm = 0;
		if (!st.delList.empty()) {
			st.pendingDelete = std::move(st.delList);
			st.busy = true;
		}
		st.delList.clear();
		break;
	case kSearchField:
		st.focus = kFocusSearch;
		break;
	case kClearSearch:
		st.search.clear();
		st.edit = EditState();
		st.list.scroll = 0;
		FixSelection(st);
		UpdatePlayers(st);
		break;
	}
}

std::string &FieldText(State &st) { return st.focus == kFocusRename ? st.renameText : st.focus == kFocusName ? st.nameText : st.search; }
int FieldAction(int focus) { return focus == kFocusRename ? kRenameField : focus == kFocusName ? kNameField : kSearchField; }

void FieldKey(State &st, UINT msg, WPARAM wp)
{
	std::string &text = FieldText(st);
	bool changed = false;
	if (msg == WM_CHAR) {
		changed = EditChar(text, st.edit, wp, 60);
	}
	else if (wp == VK_RETURN) {
		if (st.focus == kFocusRename) DoAction(st, kRenameOk, 0);
		else if (st.focus == kFocusName) DoAction(st, kSave, 0);
		else st.focus = kFocusNone;
		return;
	}
	else if (wp == VK_ESCAPE) {
		if (st.focus == kFocusRename) DoAction(st, kRenameCancel, 0);
		else if (st.focus == kFocusName) DoAction(st, kClose, 0);
		else if (!st.search.empty()) DoAction(st, kClearSearch, 0);
		else st.focus = kFocusNone;
		return;
	}
	else if (st.focus == kFocusSearch && (wp == VK_DOWN || wp == VK_UP)) {
		st.focus = kFocusNone;
		MoveSelection(st, wp == VK_DOWN ? 1 : -1);
		return;
	}
	else {
		changed = EditKey(text, st.edit, wp, 60) == 2;
	}
	if (changed && st.focus == kFocusSearch) {
		st.list.scroll = 0;
		FixSelection(st);
		UpdatePlayers(st);
	}
}

// The order menu by keyboard: it opens with Enter on its button, the arrows move along it and Enter chooses.
bool SortKey(State &st, WPARAM wp)
{
	const int count = static_cast<int>(std::size(kSortNames));
	const int at = st.tabAction == kSortPick ? st.tabArg : st.sort;
	if (wp == VK_ESCAPE) {
		st.sortOpen = false;
		return true;
	}
	if (wp != VK_UP && wp != VK_DOWN) return false;
	st.tabAction = kSortPick;
	st.tabArg = std::max(0, std::min(count - 1, at + (wp == VK_DOWN ? 1 : -1)));
	return true;
}

bool TabSkip(int action)
{
	return action == kRow || action == kHeader || action == kHeaderToggle || action == kBlank || action == kNone || action == kSortClose;
}

void TabStep(State &st, bool back)
{
	FocusItem cur = {st.tabAction, st.tabArg};
	if (st.focus != kFocusNone) cur = {FieldAction(st.focus), 0};
	const FocusItem next = FocusStep(FocusOrder(st.hits, TabSkip), cur, back);
	if (next.action < 0) return;
	st.focus = kFocusNone;
	st.tabAction = next.action;
	st.tabArg = next.arg;
	if (next.action == kSearchField || next.action == kRenameField || next.action == kNameField) {
		st.focus = next.action == kRenameField ? kFocusRename : next.action == kNameField ? kFocusName : kFocusSearch;
		EditSelectAll(FieldText(st), st.edit);
	}
}

void PaintRowText(Painter &p, const State &st, const SaveRec &r, int x, int y, int w, int h, bool child, const std::string &title = "", bool editing = false)
{
	const ModCheck mc = st.mode == 0 ? CheckFor(st, r) : ModCheck();
	const bool warn = mc.warn || mc.blocked;
	const std::string &nm = !title.empty() ? title : r.name;
	const bool full = st.lay.full;
	if (child) {
		const int timeW = full ? 190 : 150;
		p.Font(0);
		if (!editing) p.Text(x + 30, y, w - timeW - 40 - (warn ? 26 : 0), h, nm, r.autosave ? pal::textDim : pal::text);
		p.Font(3);
		const std::string when = TimeText(r.time);
		p.Text(x + w - timeW - 10, y, timeW, h, when, pal::textDim, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
		if (warn) PaintAlertIcon(p, x + w - 10 - p.TextWidth(when) - 24, y + (h - 16) / 2, mc.blocked);
		return;
	}
	const int nameY = full ? 8 : 4, nameH = full ? 26 : 22, subY = full ? 36 : 25, subH = full ? 22 : 18, sizeW = full ? 134 : 104;
	p.Font(1);
	if (!editing) p.Text(x + 12, y + nameY, w - sizeW - 26, nameH, nm, r.autosave ? pal::textDim : pal::text);
	p.Font(3);
	std::string sub = TimeText(r.time);
	if (r.autosave) sub += "  ·  Autosave";
	if (const std::string camp = CampaignOf(st, r); !camp.empty()) sub += "  ·  " + camp;
	if (mc.blocked) sub += "  ·  missing content";
	else if (warn) sub += "  ·  different content";
	p.Text(x + 12, y + subY, w - 24, subH, sub, warn ? pal::bad : pal::textDim);
	p.Text(x + w - 12 - sizeW, y + nameY, sizeW, nameH, HumanBytes(r.size), pal::textDim, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
	if (warn) PaintAlertIcon(p, x + w - 12 - p.TextWidth(HumanBytes(r.size)) - 24, y + nameY + (nameH - 16) / 2, mc.blocked);
}

void PaintList(Painter &p, State &st, const View &v)
{
	const int mx = st.mouseX, my = st.mouseY;
	const Layout &l = st.lay;
	const int lx = l.lx, ly = l.ly, lw = l.lw, lh = l.lh;
	PaintGlassCard(p, lx, ly, lw, lh);
	p.AddHit(lx, ly, lw, lh, kBlank, 0);
	st.rowPaths.clear();
	st.hdrKeys.clear();
	st.hdrPaths.clear();
	if (v.rows.empty()) {
		p.Font(0);
		const bool filtered = !st.search.empty();
		const std::string text = filtered ? "No games match the search." : "There are no saved games.";
		p.Text(lx + 10, ly + 14, lw - 20, l.full ? 30 : 24, text, pal::textDim, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		st.listGeom = ListGeom();
		return;
	}
	const int innerH = lh - 2;
	const int maxScroll = ListMaxScroll(v.total, innerH);
	st.list.scroll = std::max(0, std::min(st.list.scroll, maxScroll));
	const bool bar = maxScroll > 0;
	const int rx = lx + 1, rw = lw - 2 - (bar ? 14 : 0);
	// The rename field clips itself and adds its own hit: inside the area both stay within the list when its row is half scrolled out.
	ClipArea area(p, lx + 1, ly + 1, lw - 2, innerH);
	for (const Row &r : v.rows) {
		const int ry = ly + 1 + r.y - st.list.scroll;
		if (ry + r.h < ly + 1 || ry > ly + lh - 1) continue;
		const SaveRec &rec = st.recs[r.rec];
		const bool selected = RowSelected(st, r);
		const bool editing = st.renaming && st.sel.size() == 1 && RowId(st, r) == PrimaryId(st);
		const int top = std::max(ry, ly + 1), bottom = std::min(ry + r.h, ly + lh - 1);
		if (r.kind == 1) {
			const bool hovH = p.Hover(rx, top, rw, std::max(0, bottom - top), mx, my);
			p.Fill(rx, ry, rw, r.h, selected ? pal::lineStrong : hovH ? pal::hairline : pal::field);
			if (selected) p.Frame(rx, ry, rw, r.h, pal::redText);
			else p.Fill(rx, ry + r.h - 1, rw, 1, pal::hairline);
			p.Font(1);
			const COLORREF arrow = p.Hover(rx, top, 30, std::max(0, bottom - top), mx, my) ? pal::text : pal::redText;
			if (r.collapsed) p.ArrowRight(rx + 12, ry + r.h / 2 - 5, 7, 10, arrow);
			else p.ArrowDown(rx + 10, ry + r.h / 2 - 3, 10, 6, arrow);
			const int countW = l.full ? 320 : 250;
			if (!editing) p.Text(rx + 28, ry, rw - countW - 50, r.h, r.title, pal::redText);
			p.Font(3);
			if (!editing) p.Text(rx + rw - countW - 10, ry, countW, r.h, std::to_string(r.count) + (r.count == 1 ? Tr(" save  ·  ") : Tr(" saves  ·  ")) + TimeText(rec.time), pal::textDim, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
			if (bottom > top) {
				st.hdrKeys.push_back(r.key);
				st.hdrPaths.push_back(rec.vfsPath);
				const int idx = static_cast<int>(st.hdrKeys.size()) - 1;
				p.AddHit(rx, top, rw, bottom - top, kHeader, idx);
				p.AddHit(rx, top, 30, bottom - top, kHeaderToggle, idx);
			}
			if (editing) {
				PaintEditField(p, rx + 26, ry + 3, rw - 34, r.h - 6, st.renameText, "Game name", st.focus == kFocusRename, false, st.edit, kRenameField);
			}
			continue;
		}
		const bool hov = p.Hover(rx, top, rw, std::max(0, bottom - top), mx, my);
		// The card's see-through colour stays under the rows that are neither chosen nor under the mouse.
		if (selected || hov) p.Fill(rx, ry, rw, r.h, selected ? pal::lineStrong : pal::hairline);
		if (selected) p.Frame(rx, ry, rw, r.h, pal::redText);
		else p.Fill(rx, ry + r.h - 1, rw, 1, pal::selected);
		PaintRowText(p, st, rec, rx, ry, rw, r.h, r.kind == 2, r.title, editing);
		if (bottom > top) {
			st.rowPaths.push_back(rec.vfsPath);
			p.AddHit(rx, top, rw, bottom - top, kRow, static_cast<int>(st.rowPaths.size()) - 1);
		}
		if (editing) {
			const int fx = r.kind == 2 ? rx + 26 : rx + 8, fw = r.kind == 2 ? rw - 26 - (l.full ? 210 : 170) : rw - 8 - (l.full ? 160 : 130);
			PaintEditField(p, fx, ry + 3, fw, r.kind == 2 ? r.h - 6 : l.full ? 32 : 24, st.renameText, "Name", st.focus == kFocusRename, false, st.edit, kRenameField);
		}
	}
	area.End();
	ScrollbarPaint(p, lx + lw - 10, ly + 3, lh - 6, v.total, innerH, st.list, st.listGeom, mx, my);
}

struct Thumb {
	std::string path;
	uint64_t time = 0;
	std::vector<uint32_t> px;
	int w = 0, h = 0;
} g_thumb;

std::string PlayTimeText(int secs)
{
	const int h = secs / 3600, m = secs % 3600 / 60;
	if (h > 0) return std::to_string(h) + " h " + (m < 10 ? "0" : "") + std::to_string(m) + Tr(" min");
	return m > 0 ? std::to_string(m) + Tr(" min") : Tr("less than 1 min");
}

std::string MapLabel(const MpSaveInfo &info, const SaveRec &rec)
{
	if (!info.valid) return "";
	std::string name = Tr("random");
	if (!info.random) {
		name = info.map;
		const size_t slash = name.find_last_of("/\\");
		if (slash != std::string::npos) name.erase(0, slash + 1);
		const size_t dot = name.find_last_of('.');
		if (dot != std::string::npos && dot > 0) name.erase(dot);
		if (_stricmp(name.c_str(), rec.baseName.c_str()) == 0) name.clear();
	}
	const bool size = info.sizeX > 0 && info.sizeY > 0 && info.sizeX < 4096 && info.sizeY < 4096;
	const std::string dim = size ? std::to_string(info.sizeX) + "×" + std::to_string(info.sizeY) : "";
	if (name.empty()) return dim;
	return dim.empty() ? name : name + " (" + dim + ")";
}

// The players of the save in rows `w` wide, up to `maxH`; returns the height they take. Without `draw` it only measures them.
int PaintPlayers(Painter &p, const MpSaveInfo &info, const std::vector<int> &states, int x, int y, int w, int maxH, int rowH, bool draw)
{
	p.Font(3);
	int cx = x, cy = y;
	bool any = false;
	for (size_t i = 0; i < info.players.size() && i < 8; i++) {
		const MpSavePlayer &pl = info.players[i];
		if (!pl.used()) continue;
		const int tw = p.TextWidth(pl.name);
		if (cx > x && cx + 15 + tw > x + w) {
			cx = x;
			cy += rowH;
		}
		if (cy + rowH > y + maxH) break;
		cx += 15 + tw + 16;
		any = true;
		if (!draw) continue;
		const int px = cx - (15 + tw + 16);
		const int c = pl.color555;
		const bool defeated = i < states.size() && states[i] == 2;
		const int r = ((c >> 10) & 31) * 255 / 31, g = ((c >> 5) & 31) * 255 / 31, b = (c & 31) * 255 / 31;
		p.Fill(px, cy + (rowH - 10) / 2, 10, 10, defeated ? RGB(r / 3 + 30, g / 3 + 30, b / 3 + 30) : RGB(r, g, b));
		p.Frame(px, cy + (rowH - 10) / 2, 10, 10, pal::panel);
		p.Text(px + 15, cy, tw + 4, rowH, pl.name, defeated ? pal::textDim : pal::text);
		if (defeated) p.Fill(px + 13, cy + rowH / 2, tw + 4, 1, pal::textDim);
	}
	return any ? cy + rowH - y : 0;
}

// What a single save's detail lists, worked out before it is painted so the card can fit it.
struct DetailLines {
	std::vector<std::pair<std::string, COLORREF>> info;
	std::vector<ListLine> mods;
};

DetailLines DetailLinesOf(State &st, const SaveRec &rec)
{
	DetailLines d;
	const bool group = !st.selGroup.empty();
	d.info.push_back({(group ? Tr("Last saved: ") : "") + TimeText(rec.time) + "  ·  " + HumanBytes(rec.size), pal::textDim});
	if (const std::string camp = CampaignOf(st, rec); !camp.empty()) d.info.push_back({(rec.kind == kSaveAdventure ? Tr("Adventure: ") : Tr("Conquest: ")) + camp, pal::text});
	if (const std::string map = MapLabel(st.info, rec); !map.empty()) d.info.push_back({Tr("Map: ") + map, pal::text});
	if (rec.playSeconds >= 0) d.info.push_back({Tr("Play time: ") + PlayTimeText(rec.playSeconds), pal::text});
	if (rec.online) d.info.push_back({Tr("Online game"), pal::ok});
	if (st.mode != 0) return d;
	const ModCheck mc = CheckFor(st, rec);
	auto add = [&](const std::string &title, const std::vector<std::string> &names, COLORREF col) {
		if (names.empty()) return;
		d.mods.push_back({title, col, true});
		for (const std::string &n : names) d.mods.push_back({"\xE2\x80\xA2  " + n, col, false});
	};
	const std::string many = std::to_string(mc.missing.size());
	add(mc.missing.size() == 1 ? "You are missing 1 content pack (it cannot be loaded):" : Tr("You are missing ") + many + Tr(" content packs (they cannot be loaded):"), mc.missing, pal::bad);
	if (mc.inPlace) add("Switches the ruleset, no restart:", mc.inactive, pal::ok);
	else add(mc.inactive.size() == 1 ? "You need to enable 1 content pack:" : Tr("You need to enable ") + std::to_string(mc.inactive.size()) + Tr(" content packs:"), mc.inactive, pal::redText);
	// The ruleset is the only difference and it is not switched in place: the list says why, like the dialog does.
	if (!mc.inPlace && mc.needsActivation && mc.rulesetOnly && !mc.blocked) {
		const std::string why = ModUiRestartReason(mc.ruleset);
		if (!why.empty()) d.mods.push_back({why.substr(1), pal::redText, false});
	}
	add("Another version or different files:", mc.other, pal::redText);
	add(rec.mods.empty() ? "It was saved without additional content. You have enabled:" : "It was saved without this content you have enabled:", mc.extra, pal::redText);
	// Nothing missing, nothing else enabled, the same versions: the rules differ because an update of the mod changed them since.
	if (d.mods.empty() && mc.warn) {
		d.mods.push_back({"It was saved with an earlier version of Imperivm Resurrected: it loads, but some rules may play differently.", pal::warn, false});
	}
	return d;
}

void PaintDetailBody(Painter &p, State &st, const View &v)
{
	const Layout &l = st.lay;
	const int dx = l.dx, dy = l.dy, dw = l.dw, dh = l.dh, titleH = l.full ? 28 : 24;
	PaintGlassCard(p, dx, dy, dw, dh);
	ClipArea card(p, dx, dy, dw, dh);
	if (st.sel.size() > 1) {
		const DelPlan plan = PlanDelete(st, v);
		uint64_t bytes = 0;
		for (const SaveRec &r : plan.list) bytes += r.size;
		const int x = dx + 12, w = dw - 24;
		p.Font(1);
		p.Text(x, dy + 16, w, titleH, std::to_string(plan.rows) + Tr(" items selected"), pal::redText);
		p.Font(3);
		p.Text(x, dy + 24 + titleH, w, l.lineH, CountsText(plan.list) + "  ·  " + HumanBytes(bytes), pal::textDim);
		return;
	}
	const SaveRec *rec = FindRec(st, st.selPath);
	if (!rec) {
		p.Font(0);
		p.Text(dx + 10, dy + 10, dw - 20, 24, "Select a game", pal::textDim, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		return;
	}
	if (st.detailKey != rec->vfsPath) {
		st.detailKey = rec->vfsPath;
		st.detailScroll.Reset();
	}
	if (st.modListKey != rec->vfsPath) {
		st.modListKey = rec->vfsPath;
		st.modList = ListState();
	}
	st.modGeom = ListGeom();
	DetailLines lines = DetailLinesOf(st, *rec);
	const int x = dx + 12, w = dw - 24, playerRowH = l.full ? 24 : 20, modRowH = l.line;
	lines.mods = ListWrap(p, lines.mods, w - 12, 3);
	const int playersH = st.info.valid ? PaintPlayers(p, st.info, rec->playerStates, x, 0, w, INT_MAX, playerRowH, false) : 0;
	// Everything under the thumbnail, then the thumbnail: on a short card it gives up height (down to about a quarter of the card) before
	// the rest has to scroll.
	const int below = 10 + titleH + 2 + static_cast<int>(lines.info.size()) * l.line + (playersH ? playersH + 4 : 0) +
		(lines.mods.empty() ? 0 : 8 + static_cast<int>(lines.mods.size()) * modRowH + 4) + 8;
	const int fullTh = l.thumbW * 3 / 4, minTh = std::min(fullTh, std::max(l.full ? 120 : 90, dh * 28 / 100));
	const int th = std::max(minTh, std::min(fullTh, dh - 12 - below)), tw = th * 4 / 3;
	PaneSpec spec;
	spec.id = kPaneDetail;
	spec.x = dx;
	spec.y = dy;
	spec.w = dw;
	spec.h = dh;
	spec.contentH = 12 + th + below;
	spec.barX = dx + dw - 8;
	spec.drag = &st.paneDrag;
	spec.mx = st.mouseX;
	spec.my = st.mouseY;
	ScrollPane pane(p, spec, st.detailScroll.Of(kPaneDetail));
	const int tx = dx + (dw - tw) / 2, ty = pane.Top() + 12;
	p.Fill(tx, ty, tw, th, pal::bg);
	if (g_thumb.path != st.selPath || g_thumb.time != rec->time) {
		g_thumb.path = st.selPath;
		g_thumb.time = rec->time;
		g_thumb.px.clear();
		g_thumb.w = g_thumb.h = 0;
		if (rec->hasThumb) SaveLibLoadThumb(*rec, g_thumb.px, g_thumb.w, g_thumb.h);
	}
	if (!g_thumb.px.empty()) {
		p.Image(tx, ty, tw, th, g_thumb.px.data(), g_thumb.w, g_thumb.h);
	}
	else {
		p.Font(3);
		p.Text(tx, ty, tw, th, rec->kind == kSaveReplay ? "Replay" : "No thumbnail", pal::textDim, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	}
	p.Frame(tx, ty, tw, th, pal::lineStrong);
	int y = ty + th + 10;
	const bool group = !st.selGroup.empty();
	p.Font(1);
	p.Text(x, y, w, titleH, group ? PartidaTitle(st, SaveLibGroupKey(*rec), rec->kind) : rec->name, pal::redText);
	y += titleH + 2;
	p.Font(3);
	p.raw = true;
	for (const auto &line : lines.info) {
		p.Text(x, y, w, l.lineH, line.first, line.second);
		y += l.line;
	}
	p.raw = false;
	if (playersH) y += PaintPlayers(p, st.info, rec->playerStates, x, y + 2, w, playersH, playerRowH, true) + 4;
	if (!lines.mods.empty()) {
		p.Fill(x, y + 2, w, 1, pal::hairline);
		y += 8;
		ListPaint(p, x, y, w, static_cast<int>(lines.mods.size()) * modRowH + 4, lines.mods, st.modList, st.modGeom, 3, modRowH);
	}
}

void PaintDetail(Painter &p, State &st, const View &v)
{
	PaintDetailBody(p, st, v);
}

void PaintConfirm(Painter &p, State &st)
{
	if (!st.confirm) return;
	const int mx = st.mouseX, my = st.mouseY;
	UseSharedFonts(p);
	if (st.confirm == 2) {
		const std::string name = SaveName(st);
		const Dialog d = DialogBegin(p, st.lay.w, st.lay.h, 560, 210, "Overwrite game");
		DialogText(p, d, 60, Tr("A save named \"") + name + Tr("\" already exists. Overwrite it?"));
		DialogButtons(p, d, {{"Overwrite", kSaveOver, 0, true}, {"Cancel", kDelNo}}, mx, my);
		return;
	}
	const SaveRec *rec = FindRec(st, st.selPath);
	if (!rec || st.delList.empty()) return;
	const bool whole = st.confirm == 3;
	const bool several = whole && st.delRows > 1;
	std::string question;
	if (several) {
		question = TrFmt("Delete the %s selected items? This will delete %s.", {std::to_string(st.delRows), CountsText(st.delList)});
	}
	else if (whole) {
		question = TrFmt("Delete the game \"%s\"? This will delete %s.", {st.delTitle, CountsText(st.delList)});
	}
	else {
		question = TrFmt("Delete \"%s\"?", {rec->name});
	}
	const Dialog d = DialogBegin(p, st.lay.w, st.lay.h, 560, 210, several ? "Delete selection" : whole ? "Delete game" : "Delete save");
	DialogText(p, d, 60, question);
	DialogButtons(p, d, {{whole ? "Delete all" : "Delete", kDelOne, 0, true}, {"Cancel", kDelNo}}, mx, my);
}

// The header of the screen over the menus: the title, a line on what the list holds, Back at the top right and the tabs in a row of their
// own, as five of them don't fit on the title's line at 720p.
void PaintScreenHeader(Painter &p, const State &st, const View &v)
{
	const int mx = st.mouseX, my = st.mouseY;
	const Layout &l = st.lay;
	const ScreenLayout &sl = l.screen;
	const int right = PaintHeaderActions(p, sl, {{"Back", kClose, true, true}}, mx, my);
	PaintScreenTitle(p, sl, "Load game", {}, right, mx, my);
	std::string kind = Tr(kTabNames[st.tab]);
	for (char &c : kind) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
	PaintScreenInfo(p, sl, Tr("Saved ") + kind + Tr(" games") + (v.counts[st.tab] ? " (" + std::to_string(v.counts[st.tab]) + ")" : "") + "  \xC2\xB7  " +
			Tr("Content profile: ") + ModsProfileLabel(st.activeProfile));
	p.Fill(sl.margin, l.tabsY + kScreenTabH - 1, l.w - 2 * sl.margin, 1, pal::hairline);
	int x = sl.margin;
	for (int t = 0; t < kTabCount; t++) {
		const std::string label = Tr(kTabNames[t]) + (v.counts[t] ? " (" + std::to_string(v.counts[t]) + ")" : "");
		p.Font(2);
		const int tabW = p.CapsWidth(label, 1) + 40;
		PaintTabs(p, x, l.tabsY, {{label, kTab, t, st.tab == t, true}}, mx, my, tabW, kScreenTabH, 2);
		x += tabW + 6;
	}
}

void PaintSearch(Painter &p, const State &st, int x, int y, int w, int h, int clearW, int clearH, int inset)
{
	PaintEditField(p, x, y, w, h, st.search, "Search...", st.focus == kFocusSearch, false, st.edit, kSearchField);
	if (st.search.empty()) return;
	p.Font(1);
	p.Button(x + w - clearW - inset, y + (h - clearH) / 2, clearW, clearH, "\xC3\x97", kClearSearch, 0, st.mouseX, st.mouseY, true, false, 1);
}

// Where the order menu hangs from, in this frame.
RECT g_sortAnchor = {};

void PaintSortCombo(Painter &p, const State &st, int x, int y, int w, int h)
{
	PaintCombo(p, x, y, w, h, Tr("Order: ") + Tr(kSortNames[st.sort]), st.sortOpen, true, st.mouseX, st.mouseY, kSortOpen, 0, &g_sortAnchor);
}

// Over everything else, with the rest of the screen out of the mouse's reach.
void PaintSortMenu(Painter &p, const State &st, int canvasW, int canvasH)
{
	if (!st.sortOpen) return;
	ClearHoverTip();
	p.noHover = false;
	PaintDropMenu(p, g_sortAnchor, ToDropItems({kSortNames[0], kSortNames[1]}), st.sort, 0, canvasW, canvasH, kSortPick, kSortClose, st.mouseX, st.mouseY, 100);
}

void PaintPanel(Painter &p, State &st)
{
	const int mx = st.mouseX, my = st.mouseY;
	const Layout &l = st.lay;
	p.noHover = st.confirm != 0 || st.sortOpen;
	const View &v = PaintedViewOf(st);
	const bool save = st.mode == 1;
	if (l.full) {
		UseScreenFonts(p);
		PaintScreenHeader(p, st, v);
		const int ty = l.toolY, th = l.toolH, searchW = 340, sortW = 200, clearW = 26, clearH = 24;
		PaintSearch(p, st, l.lx, ty, searchW, th, clearW, clearH, 6);
		const int sortX = l.lx + searchW + 16;
		PaintSortCombo(p, st, sortX, ty, sortW, th);
		PaintSwitch(p, sortX + sortW + 24, ty + (th - 24) / 2, st.showAuto, "Show autosaves", true, kShowAuto, 0, mx, my);
		HoverTip(p, sortX + sortW + 24, ty, p.TextWidth("Show autosaves") + 40, th, mx, my, "Show autosaves", "Also lists the games the game saved on its own.");
		PaintList(p, st, v);
		PaintDetail(p, st, v);
		const SaveRec *rec = FindRec(st, st.selPath);
		const bool room = rec && rec->online && rec->kind == kSaveStrategy && !InGame();
		const ModCheck loadCheck = rec ? CheckFor(st, *rec) : ModCheck();
		const bool one = st.sel.size() <= 1;
		const char *loadLabel = loadCheck.needsActivation ? "Enable and restart" : room ? "Load in a room" : "Load";
		p.Font(1);
		const int loadW = std::max(l.buttonW + 50, p.CapsWidth(loadLabel, 1) + 48), gap = 12;
		p.Button(l.lx, l.buttonY, loadW, l.buttonH, loadLabel, kLoad, 0, mx, my, rec != nullptr && !st.renaming && !loadCheck.blocked && one, true);
		int bx = l.lx + loadW + gap;
		p.Button(bx, l.buttonY, l.buttonW, l.buttonH, "Rename", kRename, 0, mx, my, rec != nullptr && !st.renaming && one);
		bx += l.buttonW + gap;
		p.Button(bx, l.buttonY, l.buttonW, l.buttonH, "Delete", kDelete, 0, mx, my, rec != nullptr && !st.renaming);
		PaintConfirm(p, st);
		PaintSortMenu(p, st, l.w, l.h);
		PaintHoverTip(p, l.w, l.h);
		return;
	}
	PaintWindowCard(p, kDesignW, kDesignH);
	PaintWindowTitle(p, 20, 6, 600, 44, save ? "Save game" : "Load game", 38);
	PaintRule(p, 52, kDesignW);

	if (save) {
		std::string kind = Tr(kTabNames[st.tab]);
		for (char &c : kind) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
		p.Font(0);
		p.Text(18, 66, 300, 26, "Save name", pal::textDim);
		p.Text(330, 66, 600, 26, Tr("Saved ") + kind + Tr(" games") + (v.counts[st.tab] ? " (" + std::to_string(v.counts[st.tab]) + ")" : ""), pal::textDim);
		p.Font(3);
	}
	else {
		const int room = kDesignW - 32;
		std::vector<std::string> labels;
		std::vector<int> widths;
		int total = 0;
		p.Font(1);
		for (int t = 0; t < kTabCount; t++) {
			labels.push_back(Tr(kTabNames[t]) + (v.counts[t] ? " (" + std::to_string(v.counts[t]) + ")" : ""));
			widths.push_back(std::max(120, p.CapsWidth(labels.back(), 1) + 28));
			total += widths.back() + 6;
		}
		if (total - 6 > room) widths.assign(kTabCount, (room + 6) / kTabCount - 6);
		p.Fill(16, kTabsY + kTabsH - 1, kDesignW - 32, 1, pal::hairline);
		int tx = 16;
		for (int t = 0; t < kTabCount; t++) {
			p.Font(1);
			const int font = p.CapsWidth(labels[t], 1) > widths[t] - 8 ? 4 : 1;
			PaintTabs(p, tx, kTabsY, {{labels[t], kTab, t, st.tab == t, true}}, mx, my, widths[t], kTabsH, font);
			tx += widths[t] + 6;
		}
	}

	if (save) {
		PaintEditField(p, 16, 100, 300, 28, st.nameText, "E.g.: Before the siege", st.focus == kFocusName, false, st.edit, kNameField);
		PaintSearch(p, st, 328, 100, 200, 28, 22, 20, 4);
		PaintSortCombo(p, st, 540, 100, 150, 28);
		PaintSwitch(p, 706, 102, st.showAuto, "Show autosaves", true, kShowAuto, 0, mx, my);
	}
	else {
		PaintSearch(p, st, 16, 100, 250, 28, 22, 20, 4);
		PaintSortCombo(p, st, 278, 100, 150, 28);
		PaintSwitch(p, 446, 102, st.showAuto, "Show autosaves", true, kShowAuto, 0, mx, my);
	}

	PaintList(p, st, v);
	PaintDetail(p, st, v);

	const SaveRec *rec = FindRec(st, st.selPath);
	if (save) {
		const std::string name = SaveName(st);
		p.Button(16, 590, 170, 36, SaveExists(st, name) ? "Overwrite" : "Save", kSave, 0, mx, my, !name.empty(), true);
		p.Button(196, 590, 120, 36, "Rename", kRename, 0, mx, my, rec != nullptr && !st.renaming && st.sel.size() <= 1);
		p.Button(326, 590, 120, 36, "Delete", kDelete, 0, mx, my, rec != nullptr && !st.renaming);
		p.Button(kDesignW - 16 - 120, 590, 120, 36, "Back", kClose, 0, mx, my);
		PaintConfirm(p, st);
		PaintSortMenu(p, st, kDesignW, kDesignH);
		return;
	}
	const bool room = rec && rec->online && rec->kind == kSaveStrategy && !InGame();
	const ModCheck loadCheck = rec ? CheckFor(st, *rec) : ModCheck();
	const bool blocked = loadCheck.blocked;
	const bool one = st.sel.size() <= 1;
	p.Button(16, 590, room ? 190 : 170, 36, loadCheck.needsActivation ? "Enable and restart" : room ? "Load in a room" : "Load", kLoad, 0, mx, my,
		rec != nullptr && !st.renaming && !blocked && one, true);
	int bx = 16 + (room ? 190 : 170) + 10;
	p.Button(bx, 590, 120, 36, "Rename", kRename, 0, mx, my, rec != nullptr && !st.renaming && one);
	bx += 130;
	p.Button(bx, 590, 120, 36, "Delete", kDelete, 0, mx, my, rec != nullptr && !st.renaming);
	p.Button(kDesignW - 16 - 120, 590, 120, 36, "Back", kClose, 0, mx, my);

	PaintConfirm(p, st);
	PaintSortMenu(p, st, kDesignW, kDesignH);
}

}

namespace {
void OpenImpl(void *dlg);
bool HandleImpl(UINT msg, WPARAM wp, LPARAM lp);
void DrawImpl(uint32_t *buf, int w, int h);

// Opens the load screen on one game and presses its Load button, so that the game loads with every check of that button (missing or
// disabled content, the restart to enable it). The game is shown first: an autosave would be hidden, and a load must never fall on
// another row. If it cannot be selected, or the checks stop the load, the screen stays open on it; otherwise it closes and the game
// loads, as when the button is pressed on the screen opened from the main menu (no game dialog behind it).
void LoadSaveImpl(const std::string &vfsPath)
{
	OpenImpl(nullptr);
	SaveRec load;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		State &st = g_s;
		const SaveRec *rec = FindRec(st, vfsPath);
		if (!rec) {
			LogW("saves", "\"%s\" to continue is no longer there", vfsPath.c_str());
			return;
		}
		if (rec->autosave) st.showAuto = true;
		for (int t = 0; t < kTabCount; t++) {
			if (TabMatches(*rec, t)) {
				st.tab = t;
				break;
			}
		}
		const std::string want = Lower(rec->vfsPath);
		Select(st, rec->vfsPath);
		FixSelection(st);
		ScrollToSelection(st);
		st.revealSelection = true;
		if (st.selPath != want || st.sel.size() != 1 || !st.selGroup.empty()) {
			LogW("saves", "\"%s\" to continue could not be selected", vfsPath.c_str());
			return;
		}
		DoAction(st, kLoad, 0);
		// As after a press of the button: a load the checks let through is left pending, and the screen closed.
		if (!st.pendingLoad.empty()) {
			if (const SaveRec *r = FindRec(st, st.pendingLoad)) load = *r;
			st.pendingLoad.clear();
		}
	}
	if (!load.vfsPath.empty()) ExecuteLoad(load);
}

int ExcFilter(EXCEPTION_POINTERS *e, const char *where)
{
	HMODULE m = nullptr;
	GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		static_cast<LPCSTR>(e->ExceptionRecord->ExceptionAddress), &m);
	LogE("crash", "EXCEPTION %08lx in %s, address %p (module %p, offset %lx), access to %p", e->ExceptionRecord->ExceptionCode, where,
		e->ExceptionRecord->ExceptionAddress, static_cast<void *>(m),
		static_cast<unsigned long>(reinterpret_cast<uintptr_t>(e->ExceptionRecord->ExceptionAddress) - reinterpret_cast<uintptr_t>(m)),
		e->ExceptionRecord->NumberParameters > 1 ? reinterpret_cast<void *>(e->ExceptionRecord->ExceptionInformation[1]) : nullptr);
	return EXCEPTION_CONTINUE_SEARCH;
}
}

void SavesUiOpen()
{
	__try {
		OpenImpl(nullptr);
	}
	__except (ExcFilter(GetExceptionInformation(), "open")) {
	}
}

void SavesUiLoadSave(const std::string &vfsPath)
{
	__try {
		LoadSaveImpl(vfsPath);
	}
	__except (ExcFilter(GetExceptionInformation(), "load save")) {
	}
}

void SavesUiOpenLoad(void *dlg)
{
	__try {
		OpenImpl(dlg);
	}
	__except (ExcFilter(GetExceptionInformation(), "open load")) {
	}
}

bool SavesUiHandleMessage(UINT msg, WPARAM wp, LPARAM lp)
{
	if (ModUiIsOpen()) return false;
	__try {
		return HandleImpl(msg, wp, lp);
	}
	__except (ExcFilter(GetExceptionInformation(), "message")) {
		return false;
	}
}

bool SavesUiIsOpen()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_s.open;
}

void SavesUiClose()
{
	std::lock_guard<std::mutex> lock(g_lock);
	if (g_s.open && !g_s.closeAt) DoAction(g_s, kClose, 0);
}

bool SavesUiNeedsDraw()
{
	std::lock_guard<std::mutex> lock(g_lock);
	if (g_s.open && g_s.dlg && !DialogAlive(g_s.dlg, g_s.dlgGlobal)) g_s.open = false;
	if (g_s.open && g_s.closeAt && GetTickCount() - g_s.closeAt > 2000) g_s.open = false;
	return g_s.open;
}

namespace {
void OpenSaveImpl(void *dlg)
{
	const int type = *reinterpret_cast<int *>(static_cast<char *>(dlg) + 0x7c);
	const int kind = type == 1 ? kSaveConquest : type == 2 ? kSaveAdventure : type == 4 ? kSaveReplay : kSaveStrategy;
	std::string def;
	void **vt = *reinterpret_cast<void ***>(dlg);
	if (void *ctrl = reinterpret_cast<GetChild_t>(vt[0x7c / 4])(dlg, nullptr, 0x1004, *reinterpret_cast<const char **>(addr::kClassNameCUITextW))) {
		static char buf[0x800];
		buf[0] = 0;
		if (reinterpret_cast<GetText_t>(addr::kGetTextUtf8)(ctrl, nullptr, buf, sizeof(buf)) == 0) def = buf;
	}
	std::lock_guard<std::mutex> lock(g_lock);
	g_s = State();
	g_s.session = ++g_sessions;
	g_s.open = true;
	g_s.mode = 1;
	g_s.dlg = dlg;
	g_s.dlgGlobal = addr::kSaveDlg;
	g_s.tab = kind == kSaveAdventure ? 1 : kind == kSaveConquest ? 2 : kind == kSaveReplay ? 3 : (MpSaveInMultiplayer() ? 4 : 0);
	SaveLibCleanOrphans(SaveLibActiveProfile());
	g_s.recs = SaveLibScan();
	g_s.gameNames = SaveLibLoadGameNames(SaveLibActiveProfile());
	g_s.nameText.clear();
	g_s.focus = kFocusName;
	EditSelectAll(g_s.nameText, g_s.edit);
	g_s.activeProfile = ModsMountedProfile().name;
	g_s.activeHash = ModsProfileGameplayHash(ModsMountedProfile());
	FixSelection(g_s);
	ClearSelection(g_s);
	LogD("saves", "save screen open (type %d, name \"%s\")", type, def.c_str());
}

ShowSave_t g_origShowSave = nullptr;

const char *__cdecl HookShowSave(int a, int b)
{
	const char *r = g_origShowSave(a, b);
	void *dlg = *reinterpret_cast<void **>(addr::kSaveDlg);
	if (!r && dlg) SavesUiOpenSave(dlg);
	return r;
}

ShowSave_t g_origShowLoad = nullptr;

const char *__cdecl HookShowLoad(int a, int b)
{
	const char *r = g_origShowLoad(a, b);
	void *dlg = *reinterpret_cast<void **>(addr::kLoadDlg);
	if (!r && dlg) SavesUiOpenLoad(dlg);
	return r;
}
}

void SavesUiOpenSave(void *dlg)
{
	__try {
		OpenSaveImpl(dlg);
	}
	__except (ExcFilter(GetExceptionInformation(), "open save")) {
	}
}

void InstallSavesUi(bool knownExe)
{
	if (!knownExe) return;
	void *target = reinterpret_cast<void *>(addr::kShowSaveDialog);
	if (HookCreate(target, reinterpret_cast<void *>(&HookShowSave), reinterpret_cast<void **>(&g_origShowSave)) == MH_OK &&
		HookEnable(target) == MH_OK) {
		LogI("saves", "save screen ready");
		void *load = reinterpret_cast<void *>(addr::kShowLoadDialog);
		if (HookCreate(load, reinterpret_cast<void *>(&HookShowLoad), reinterpret_cast<void **>(&g_origShowLoad)) == MH_OK &&
			HookEnable(load) == MH_OK) {
			LogI("saves", "game load screen ready");
		}
	}
	else {
		g_origShowSave = nullptr;
		LogE("saves", "could not hook the save dialog");
	}
}

void SavesUiDraw(uint32_t *buf, int w, int h)
{
	__try {
		DrawImpl(buf, w, h);
	}
	__except (ExcFilter(GetExceptionInformation(), "drawing")) {
	}
}

namespace {
void OpenImpl(void *dlg)
{
	std::lock_guard<std::mutex> lock(g_lock);
	g_s = State();
	g_s.session = ++g_sessions;
	g_s.open = true;
	g_s.dlg = dlg;
	g_s.dlgGlobal = addr::kLoadDlg;
	SaveLibCleanOrphans(SaveLibActiveProfile());
	g_s.recs = SaveLibScan();
	g_s.gameNames = SaveLibLoadGameNames(SaveLibActiveProfile());
	g_s.activeProfile = ModsMountedProfile().name;
	g_s.activeHash = ModsProfileGameplayHash(ModsMountedProfile());
	if (!g_s.recs.empty()) {
		for (int t = 0; t < kTabCount; t++) {
			if (TabMatches(g_s.recs[0], t)) {
				g_s.tab = t;
				break;
			}
		}
	}
	FixSelection(g_s);
	UpdatePlayers(g_s);
	LogD("saves", "load screen open (%d games)", static_cast<int>(g_s.recs.size()));
}

bool HandleImpl(UINT msg, WPARAM wp, LPARAM lp)
{
	std::unique_lock<std::mutex> lock(g_lock);
	if (!g_s.open) return false;
	State &st = g_s;
	if (st.busy) return msg != WM_MOUSEMOVE && ((msg >= WM_KEYFIRST && msg <= WM_KEYLAST) || (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST));
	bool consumed = true;
	switch (msg) {
	case WM_MOUSEMOVE:
		st.mouseX = static_cast<short>(LOWORD(lp));
		st.mouseY = static_cast<short>(HIWORD(lp));
		{
			const POINT at = {st.mouseX, st.mouseY};
			ListMove(st.list, st.listGeom, at);
			ListMove(st.modList, st.modGeom, at);
			ScrollTo to;
			if (ScrollbarMouse(st.paneDrag, st.hits, msg, wp, at, to)) st.detailScroll.Apply(st.panes, to);
		}
		if (st.edit.dragging && st.focus != kFocusNone) {
			FieldGeom geom;
			if (FieldGet(FieldAction(st.focus), geom)) st.edit.caret = EditIndexAt(geom, FieldText(st), st.mouseX);
		}
		return false;
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK: {
		st.mouseX = static_cast<short>(LOWORD(lp));
		st.mouseY = static_cast<short>(HIWORD(lp));
		st.mouseDown = true;
		st.tabAction = -1;
		const POINT pt = {st.mouseX, st.mouseY};
		if (!st.confirm && !st.sortOpen && (ListDown(st.modList, st.modGeom, pt) || ListDown(st.list, st.listGeom, pt))) break;
		if (!st.confirm) {
			ScrollTo to;
			if (ScrollbarMouse(st.paneDrag, st.hits, msg, wp, pt, to)) {
				st.detailScroll.Apply(st.panes, to);
				break;
			}
		}
		bool hitSomething = false;
		for (auto it = st.hits.rbegin(); it != st.hits.rend(); ++it) {
			if (!PtInRect(&it->r, pt)) continue;
			const Hit hit = *it;
			hitSomething = true;
			if (!(msg == WM_LBUTTONDBLCLK && hit.action == kHeaderToggle)) DoAction(st, hit.action, hit.arg);
			if (msg == WM_LBUTTONDBLCLK && hit.action == kRow && !(GetKeyState(VK_CONTROL) & 0x8000) && !(GetKeyState(VK_SHIFT) & 0x8000)) DoAction(st, st.mode == 1 ? kSave : kLoad, 0);
			if (msg == WM_LBUTTONDBLCLK && hit.action == kHeader) DoAction(st, kHeaderToggle, hit.arg);
			break;
		}
		if (!hitSomething) st.focus = kFocusNone;
		else if (st.focus != kFocusNone) {
			FieldGeom geom;
			if (FieldGet(FieldAction(st.focus), geom) && PtInRect(&geom.r, pt)) {
				std::string &text = FieldText(st);
				st.edit.caret = EditIndexAt(geom, text, st.mouseX);
				if (!(GetKeyState(VK_SHIFT) & 0x8000)) st.edit.anchor = st.edit.caret;
				if (msg == WM_LBUTTONDBLCLK) EditSelectWord(text, st.edit);
				else st.edit.dragging = true;
			}
		}
		break;
	}
	case WM_LBUTTONUP:
		st.mouseDown = false;
		ListUp(st.list);
		ListUp(st.modList);
		st.paneDrag = ScrollDrag();
		st.edit.dragging = false;
		break;
	case WM_RBUTTONDOWN:
	case WM_RBUTTONUP:
	case WM_RBUTTONDBLCLK:
	case WM_MBUTTONDOWN:
	case WM_MBUTTONUP:
		break;
	case WM_MOUSEWHEEL:
		if (!st.confirm && !st.sortOpen && !st.detailScroll.Wheel(st.panes, POINT{st.mouseX, st.mouseY}, GET_WHEEL_DELTA_WPARAM(wp)) &&
			!ListWheel(st.modList, st.modGeom, POINT{st.mouseX, st.mouseY}, GET_WHEEL_DELTA_WPARAM(wp))) {
			st.list.scroll -= GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA * 60;
			st.list.scroll = std::max(0, std::min(st.list.scroll, st.listGeom.maxScroll));
		}
		break;
	case WM_CHAR:
		if (st.focus != kFocusNone && !st.confirm) FieldKey(st, msg, wp);
		break;
	case WM_KEYDOWN: {
		if (wp == VK_ESCAPE && !st.escFire) {
			st.escArmed = true;
			break;
		}
		st.escFire = false;
		if (st.confirm) {
			if (wp == VK_ESCAPE) DoAction(st, kDelNo, 0);
			else if (wp == VK_RETURN) DoAction(st, st.confirm == 2 ? kSaveOver : kDelOne, 0);
			break;
		}
		if (st.sortOpen && SortKey(st, wp)) break;
		if (wp == VK_TAB) {
			TabStep(st, (GetKeyState(VK_SHIFT) & 0x8000) != 0);
			break;
		}
		if (st.focus != kFocusNone) {
			FieldKey(st, msg, wp);
			break;
		}
		if (st.tabAction >= 0 && (wp == VK_RETURN || wp == VK_SPACE)) {
			DoAction(st, st.tabAction, st.tabArg);
			break;
		}
		const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
		switch (wp) {
		case VK_ESCAPE:
			if (st.renaming) DoAction(st, kRenameCancel, 0);
			else DoAction(st, kClose, 0);
			break;
		case VK_RETURN: DoAction(st, st.mode == 1 ? kSave : kLoad, 0); break;
		case VK_UP: MoveSelection(st, -1, false, shift); break;
		case VK_DOWN: MoveSelection(st, 1, false, shift); break;
		case VK_PRIOR: MoveSelection(st, -8, false, shift); break;
		case VK_NEXT: MoveSelection(st, 8, false, shift); break;
		case VK_HOME: MoveSelection(st, -1, true, shift); break;
		case VK_END: MoveSelection(st, 1, true, shift); break;
		case 'A':
			if (GetKeyState(VK_CONTROL) & 0x8000) SelectAll(st);
			break;
		case VK_DELETE: DoAction(st, kDelete, 0); break;
		case VK_F2: DoAction(st, kRename, 0); break;
		case VK_LEFT: case VK_RIGHT: {
			const int next = st.tab + (wp == VK_RIGHT ? 1 : -1);
			if (next >= 0 && next < kTabCount) DoAction(st, kTab, next);
			break;
		}
		case 'F':
			if (GetKeyState(VK_CONTROL) & 0x8000) {
				st.focus = kFocusSearch;
				EditSelectAll(st.search, st.edit);
			}
			break;
		}
		break;
	}
	case WM_KEYUP:
	case WM_SYSKEYUP:
		if (wp == VK_ESCAPE && st.escArmed) {
			st.escArmed = false;
			st.escFire = true;
			lock.unlock();
			return HandleImpl(WM_KEYDOWN, VK_ESCAPE, 0);
		}
		break;
	default:
		consumed = false;
	}
	if (!st.pendingDelete.empty()) {
		const std::vector<SaveRec> list = std::move(st.pendingDelete);
		st.pendingDelete.clear();
		lock.unlock();
		bool ok = true;
		for (const SaveRec &r : list) ok = SaveLibDelete(r) && ok;
		ModUiToast(ok ? (list.size() == 1 ? "Save deleted" : Tr("Game deleted (") + std::to_string(list.size()) + Tr(" saves)")) : "Couldn't delete", !ok);
		lock.lock();
		st.busy = false;
		st.recs = SaveLibScan();
		st.savesGen++;
		FixSelection(st);
		UpdatePlayers(st);
		ScrollToSelection(st);
		return true;
	}
	if (!st.pendingSave.empty() || st.pendingCancel) {
		void *dlg = st.dlg;
		const uintptr_t global = st.dlgGlobal;
		const std::string name = st.pendingSave;
		const bool online = st.pendingSaveOnline;
		const bool cancel = st.pendingCancel;
		st.pendingSave.clear();
		st.pendingCancel = false;
		lock.unlock();
		if (cancel) ExecuteCancel(dlg, global);
		else ExecuteSave(dlg, name, online);
		return true;
	}
	if (!st.pendingOnlineRoom.empty()) {
		const std::string path = st.pendingOnlineRoom;
		void *dlg = st.dlg;
		const uintptr_t global = st.dlgGlobal;
		st.pendingOnlineRoom.clear();
		lock.unlock();
		LogI("saves", "\"%s\" is online: leaving the game to open a room with it", path.c_str());
		if (DialogAlive(dlg, global)) CloseDialogDone(dlg);
		MpUiHostSaveAfterGame(path);
		typedef void(__cdecl * RequestQuitToMenu_t)();
		reinterpret_cast<RequestQuitToMenu_t>(addr::kRequestQuitToMenu)();
		return true;
	}
	if (!st.pendingLoad.empty()) {
		const SaveRec *rec = FindRec(st, st.pendingLoad);
		const SaveRec copy = rec ? *rec : SaveRec();
		void *dlg = st.dlg;
		const uintptr_t global = st.dlgGlobal;
		st.pendingLoad.clear();
		lock.unlock();
		if (!copy.vfsPath.empty()) {
			ExecuteLoad(copy);
			if (DialogAlive(dlg, global)) CloseDialogDone(dlg);
		}
		return true;
	}
	return consumed;
}

void DrawImpl(uint32_t *buf, int w, int h)
{
	State st;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_s.open) return;
		st = g_s;
	}
	const DWORD checksTick = st.modChecksTick;
	PanelRender r(g_canvas, buf, w, h);
	// Over the menus the screen fills the screen; over a running game, and to save, it stays a window so the game shows around it.
	const bool full = !InGame() && st.mode == 0;
	if (full) {
		const ScreenView view = ScreenViewFor(w, h);
		if (!BeginFullScreen(r, view, "saves")) return;
		st.lay = LayoutFor(true, view.w, view.h);
	}
	else {
		if (!BeginWindow(r, kDesignW, kDesignH)) return;
		st.lay = LayoutFor(false, kDesignW, kDesignH);
	}
	r.Focus(st.tabAction, st.tabArg);
	r.Press(st.hits, st.mouseDown, POINT{st.mouseX, st.mouseY});
	st.modGeom = ListGeom();
	const bool reveal = st.revealSelection;
	if (reveal) ScrollToSelection(st);
	PaintPanel(r.p, st);
	r.End();
	std::lock_guard<std::mutex> lock(g_lock);
	if (!g_s.open) return;
	g_s.hits = std::move(r.hits);
	g_s.panes = std::move(r.panes);
	if (reveal && g_s.revealSelection) {
		g_s.revealSelection = false;
		g_s.list.scroll = st.list.scroll;
	}
	if (g_s.detailKey != st.detailKey) {
		g_s.detailKey = st.detailKey;
		g_s.detailScroll.Reset();
	}
	g_s.rowPaths = std::move(st.rowPaths);
	g_s.hdrKeys = std::move(st.hdrKeys);
	g_s.hdrPaths = std::move(st.hdrPaths);
	g_s.listGeom = st.listGeom;
	g_s.modGeom = st.modGeom;
	g_s.lay = st.lay;
	// The frame painted on a copy: its content checks go back unless the screen reopened or dropped them meanwhile.
	if (g_s.session == st.session && g_s.modChecksTick == checksTick) {
		g_s.modChecks = std::move(st.modChecks);
		g_s.modChecksTick = st.modChecksTick;
	}
	if (g_s.modListKey != st.modListKey) {
		g_s.modListKey = st.modListKey;
		g_s.modList = ListState();
	}
	g_s.list.scroll = std::max(0, std::min(g_s.list.scroll, g_s.listGeom.maxScroll));
}
}
