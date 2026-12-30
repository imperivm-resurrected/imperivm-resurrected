// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/mpui_menus.h"

#include "ui/mpui_internal.h"
#include "net/patrons.h"
#include "net/voice.h"
#include "ui/leagueui.h"
#include "ui/mpui_clans_kit.h"
#include "ui/mpui_ranked_kit.h"
#include "ui/mpui_tourney.h"
#include "ui/profileui.h"
#include "ui/tableview.h"

namespace mpui_impl {
namespace {

enum MenuDoing { kDoLeague, kDoSteam, kDoClan, kDoInvite, kDoMute, kDoRoom, kDoKick, kDoCopy, kDoMembers, kDoHistory, kDoJoin, kDoWatch, kDoAsk, kDoChallenge, kDoDuo, kDoChat };

uint64_t IdOf(const std::string &steamId) { return _strtoui64(steamId.c_str(), nullptr, 10); }

bool InRoom() { return g_s.room.id && !RoomAway(g_s); }

int SlotOf(uint64_t id)
{
	for (int i = 0; i < 8; i++) {
		const GameRoomSlot &s = g_s.game.slots[i];
		if (s.type == 3 && !s.local && MemberIdByName(g_s, s.name, true) == id) return i;
	}
	return -1;
}

const OnlineLobby *RoomWith(uint64_t player)
{
	for (const OnlineLobby &g : g_s.lobbies) {
		if (std::find(g.playerIds.begin(), g.playerIds.end(), player) != g.playerIds.end()) return &g;
	}
	return nullptr;
}

// What a player is called in whatever is on screen.
std::string NameOf(uint64_t id)
{
	for (const OnlineMember &m : g_s.room.members) {
		if (m.id == id) return m.name;
	}
	for (const OnlineLobby &g : g_s.lobbies) {
		for (size_t i = 0; i < g.playerIds.size() && i < g.playerNames.size(); i++) {
			if (g.playerIds[i] == id) return g.playerNames[i];
		}
	}
	const std::string sid = std::to_string(id);
	const LeagueRankedView &v = g_s.ranked.view;
	const LeagueBoardRow *row = LeagueBoardFind(v.page, sid);
	if (!row) row = LeagueBoardFind(v.around, sid);
	if (!row) row = LeagueBoardFind(v.top, sid);
	if (row) return row->name;
	if (g_s.clans.view) {
		for (const ClanPage *page : {&g_s.clans.view->page, &g_s.clans.view->mine.clan}) {
			for (const ClanMember &m : page->members) {
				if (m.steamId == sid) return m.name;
			}
		}
		for (const ClanAsker &a : g_s.clans.view->mine.requests) {
			if (a.steamId == sid) return a.name;
		}
	}
	for (const SteamFriendInfo &f : SteamFriendsInfo()) {
		if (f.id == id) return f.name;
	}
	return std::string();
}

MenuSubject Player(uint64_t id, const std::string &name = std::string())
{
	MenuSubject s;
	// An individual account in the public universe, not a test player.
	if ((id >> 32) != 0x01100001ULL) return s;
	s.kind = MenuSubject::Player;
	s.id = id;
	s.name = name.empty() ? NameOf(id) : name;
	return s;
}

MenuSubject OfClanId(int id)
{
	MenuSubject s;
	if (id <= 0) return s;
	s.kind = MenuSubject::Clan;
	s.clan = id;
	return s;
}

MenuSubject RankedSubject(int arg)
{
	const RankedScreen &r = g_s.ranked;
	const auto row = [](const std::vector<LeagueBoardRow> &rows, int i) {
		return i >= 0 && i < static_cast<int>(rows.size()) ? Player(IdOf(rows[i].steamId), rows[i].name) : MenuSubject();
	};
	if (arg == kRkProfileMe) return Player(SteamOwnId());
	if (arg == kRkProfile) return Player(r.boardPick.empty() ? SteamOwnId() : IdOf(r.boardPick));
	if (arg >= kRkBadgeProfile && arg < kRkProfileArgEnd) return Player(LeagueBadgeClickedId(arg));
	if (arg >= kRkProfileTop && arg < kRkBadgeProfile) return row(r.view.top.rows, arg - kRkProfileTop);
	if (arg >= kRkRow && arg < kRkDisputeHistory) return row(r.view.page.rows, arg - kRkRow);
	return MenuSubject();
}

MenuSubject ClanSubject(int arg)
{
	const int click = arg & 0xff;
	const size_t at = static_cast<size_t>(arg >> 8);
	if (!g_s.clans.view) return MenuSubject();
	const ClansView &v = *g_s.clans.view;
	if (click == kClOpen || click == kClCard) return OfClanId(arg >> 8);
	if (click == kClBattle) {
		for (const ClanBattle &b : ClansPageShown(g_s.clans).battles) {
			if (b.id == arg >> 8) return OfClanId(b.rival.id);
		}
	}
	if (click == kClMine && g_s.clans.ladder) return OfClanId(v.mine.clan.row.id);
	const std::vector<ClanMember> &members = click == kClMember ? v.mine.clan.members : ClansPageShown(g_s.clans).members;
	if ((click == kClPlayer || click == kClMember) && at < members.size()) return Player(IdOf(members[at].steamId), members[at].name);
	return MenuSubject();
}

MenuSubject SubjectOf(const Hit &h)
{
	switch (h.action) {
	case kSteamProfile: return Player(0x0110000100000000ULL | static_cast<uint32_t>(h.arg));
	case kVoiceMute: return Player(0x0110000100000000ULL | static_cast<uint32_t>(h.arg));
	case kProfile: return Player(PlayerOfProfile(h.arg));
	case kRankedAct: return RankedSubject(h.arg);
	case kClanAct: return ClanSubject(h.arg);
	case kSelect: {
		const std::vector<int> vis = Visible(g_s);
		MenuSubject s;
		if (h.arg < 0 || h.arg >= static_cast<int>(vis.size())) return s;
		s.kind = MenuSubject::Room;
		s.id = g_s.lobbies[vis[h.arg]].id;
		s.name = g_s.lobbies[vis[h.arg]].name;
		return s;
	}
	}
	return MenuSubject();
}

MenuLine Do(const char *text, int what, bool enabled = true, bool bad = false)
{
	MenuLine l;
	l.text = Tr(text);
	l.action = kMenuDo;
	l.arg = what;
	l.enabled = enabled;
	l.bad = bad;
	return l;
}

bool DuoQueue()
{
	const std::vector<std::string> &q = LeagueMeShared()->me.queues;
	return std::find(q.begin(), q.end(), "2v2") != q.end();
}

// The clan the player can ask people into has room for another, and they run it.
bool CanInvite(uint64_t id)
{
	const auto v = ClansState();
	const ClanMine &m = v->mine;
	return m.clan.Present() && m.Runs() && m.clan.row.members < kClanMembers && !v->busy && !PlayerClanOf(id).Shown();
}

void PlayerLines(ContextMenu &menu, const MenuSubject &on)
{
	const bool me = on.id == SteamOwnId();
	const ClanMark clan = PlayerClanOf(on.id);
	menu.lines.push_back(Do("League profile", kDoLeague));
	menu.lines.push_back(Do("Steam profile", kDoSteam));
	if (clan.Shown()) menu.lines.push_back(Do("Their clan", kDoClan));
	const OnlineLobby *room = InRoom() || me ? nullptr : RoomWith(on.id);
	if (room) menu.lines.push_back(Do("Go to their room", kDoRoom));
	const bool here = std::any_of(g_s.room.members.begin(), g_s.room.members.end(), [&](const OnlineMember &m) { return m.id == on.id; });
	const bool kick = !me && g_s.game.host && g_s.game.online && !RankedRoomLocked(g_s) && SlotOf(on.id) >= 0;
	if (!me && CanInvite(on.id)) menu.lines.push_back(Do("Invite to the clan", kDoInvite));
	const std::vector<uint64_t> friends = SteamFriendIds();
	const bool isFriend = std::find(friends.begin(), friends.end(), on.id) != friends.end();
	if (!me && isFriend) menu.lines.push_back(Do("Send a message", kDoChat));
	if (!me && isFriend && !InRoom() && LeagueLinked() && LeagueDuoOwnRole() == LeagueDuoRole::Solo && DuoQueue()) menu.lines.push_back(Do("Invite to a duo", kDoDuo));
	if (!me && here) menu.lines.push_back(Do(VoiceMuted(on.id) ? "Hear them again" : "Mute", kDoMute));
	menu.lines.push_back(MenuLine::Rule());
	if (!on.name.empty()) menu.lines.push_back(Do("Copy the name", kDoCopy));
	if (kick) menu.lines.push_back(Do("Kick", kDoKick, true, true));
	if (menu.lines.back().action < 0) menu.lines.pop_back();
	const std::string name = on.name.empty() ? Tr("Player") : on.name;
	const uint64_t id = on.id;
	menu.headH = 58;
	menu.head = [=](Painter &p, int x, int y, int w) {
		PaintPlayerAvatar(p, x, y + 4, 40, id, name);
		Body(p, 16, true);
		RawText(p, x + 52, y + (clan.Shown() ? 4 : 12), w - 52, 22, name, pal::text);
		if (!clan.Shown()) return;
		p.Font(3);
		RawText(p, x + 52, y + 26, w - 52, 18, clan.name.empty() ? "[" + clan.tag + "]" : clan.name, pal::textDim);
	};
}

void ClanLines(ContextMenu &menu, MenuSubject &on)
{
	const auto v = ClansState();
	const ClanRow row = ClansRowOf(g_s.clans, on.clan);
	on.name = row.name;
	menu.lines.push_back(Do("See the clan", kDoClan));
	if (!InRoom()) {
		menu.lines.push_back(Do("Members", kDoMembers));
		menu.lines.push_back(Do("History", kDoHistory));
		if (clans_kit::ChallengeOffered(*v, row)) menu.lines.push_back(Do("Challenge", kDoChallenge, !v->busy && clans_kit::ChallengeSize(*v, row) > 0));
		// Whether it takes players is only known of those of the ladder or its page.
		const clans_kit::Offer offer = row.members ? clans_kit::OfferOf(*v, row) : clans_kit::Offer();
		if (offer.arg >= 0 && !offer.label.empty()) {
			MenuLine l = Do("Join", kDoAsk, !v->busy);
			l.text = offer.label;
			menu.lines.push_back(l);
		}
	}
	if (!row.name.empty()) {
		menu.lines.push_back(MenuLine::Rule());
		menu.lines.push_back(Do("Copy the name", kDoCopy));
	}
	if (!row.Shown()) return;
	menu.headH = 58;
	menu.head = [row](Painter &p, int x, int y, int w) {
		DrawClanEmblem(p, x + (40 - ClanEmblemWidth(44)) / 2, y + 2, 44, row.emblem);
		Body(p, 16, true);
		RawText(p, x + 52, y + 4, w - 52, 22, row.name, pal::text);
		p.Font(3);
		RawText(p, x + 52, y + 26, w - 52, 18, "[" + row.tag + "]" + (row.level ? "  \xC2\xB7  " + TrFmt("Level %s", {std::to_string(row.level)}) : std::string()), pal::textDim);
	};
}

void RoomLines(ContextMenu &menu, const MenuSubject &on)
{
	const auto room = std::find_if(g_s.lobbies.begin(), g_s.lobbies.end(), [&](const OnlineLobby &g) { return g.id == on.id; });
	if (room == g_s.lobbies.end()) return;
	const OnlineLobby &g = *room;
	menu.lines.push_back({g.name});
	const bool away = RoomAway(g_s), watchOnly = TourneyLobbyWatchOnly(g) || g.specOnly;
	if (g.playing) menu.lines.push_back(Do("Watch the game", kDoWatch, !away && g.specLobby && g_s.ready));
	else menu.lines.push_back(Do("Join", kDoJoin, !away && !watchOnly && !g.kickedMe && g.players < g.maxPlayers && (g_s.ready || g.lan)));
	menu.lines.push_back(Do("Copy the name", kDoCopy));
	if ((g.owner >> 32) != 0x01100001ULL) return;
	menu.lines.push_back({TrFmt("Host: %s", {g.host})});
	menu.lines.push_back(Do("League profile", kDoLeague));
	menu.lines.push_back(Do("Steam profile", kDoSteam));
	if (PlayerClanOf(g.owner).Shown()) menu.lines.push_back(Do("Their clan", kDoClan));
}

void MenuAct(int what)
{
	const MenuSubject on = g_s.menuOn;
	uint64_t who = on.id;
	if (on.kind == MenuSubject::Room) {
		for (const OnlineLobby &g : g_s.lobbies) {
			if (g.id == on.id) who = g.owner;
		}
	}
	const int clan = on.kind == MenuSubject::Clan ? on.clan : PlayerClanOf(who).id;
	switch (what) {
	case kDoLeague: ProfileUiOpenPublic(who, on.kind == MenuSubject::Room ? NameOf(who) : on.name); break;
	case kDoSteam: SteamOpenProfile(who); break;
	case kDoClan:
		if (InRoom()) ClansAction(ClanArg(kClCard, clan));
		else if (clan) ClansOpen(clan);
		break;
	case kDoMembers:
	case kDoHistory:
		ClansOpen(clan);
		g_s.clans.tab = what == kDoMembers ? kTabMembers : kTabHistory;
		break;
	case kDoInvite: ClansInvite(who, on.name); break;
	case kDoChat: SteamOpenChat(who); break;
	case kDoDuo:
		LeagueDuoInvite(std::to_string(who), on.name);
		DoAction(kRanked, 0);
		RankedAction(kRkQueueTeam);
		break;
	case kDoMute: VoiceSetMuted(who, !VoiceMuted(who)); break;
	case kDoRoom:
		if (const OnlineLobby *g = RoomWith(who)) MenuShowRoom(g->id);
		break;
	case kDoKick: {
		// The seat as it is now: somebody else can be in the one they had.
		const int slot = SlotOf(who);
		if (slot >= 0 && g_s.game.host) DoAction(kGKick, slot);
		break;
	}
	case kDoCopy: ClipboardSet(on.name); break;
	case kDoJoin:
	case kDoWatch:
		if (MenuShowRoom(on.id)) DoAction(what == kDoJoin ? kJoin : kSpectate, 0);
		break;
	case kDoChallenge: ClansAction(ClanArg(kClChallenge, clan)); break;
	case kDoAsk: {
		const clans_kit::Offer offer = clans_kit::OfferOf(*ClansState(), ClansRowOf(g_s.clans, clan));
		if (offer.arg >= 0) ClansAction(offer.arg);
		break;
	}
	}
}

}

bool MenuShowRoom(uint64_t id)
{
	const auto pick = [&]() {
		const std::vector<int> vis = Visible(g_s);
		for (size_t i = 0; i < vis.size(); i++) {
			if (g_s.lobbies[vis[i]].id != id) continue;
			SelectRoom(static_cast<int>(i));
			g_s.detail.scroll = 0;
			g_s.lobbyReveal = true;
			return true;
		}
		return false;
	};
	g_s.view = kViewList;
	if (pick()) return true;
	g_s.filter = 0;
	g_s.searchInput.clear();
	return pick();
}

void TableOrdered(int table)
{
	if (table == kTableRooms) {
		SelectRoom(0);
		g_s.detail.scroll = 0;
		g_s.pages[kPagesRooms] = 0;
	}
	else if (table == kTableClans) g_s.pages[kPagesClans] = 0;
	else if (table == kTableMembers) g_s.pages[kPagesMembers] = 0;
	else if (table == kTableCups) g_s.pages[kPagesCups] = 0;
}

bool MenuOpenAt(POINT at)
{
	ContextMenu &menu = g_s.menu;
	menu = ContextMenu();
	g_s.menuOn = MenuSubject();
	const Hit *hit = TopHitAt(g_s.hits, at);
	if (!hit) return false;
	if (hit->action == kTable) menu.lines = TableMenu(TableOfArg(hit->arg), kTable);
	// From the top one down: a name over its row, and the row for whatever is not the name. What a dialog covers is not looked at.
	for (auto h = g_s.hits.rbegin(); h != g_s.hits.rend() && menu.lines.empty(); ++h) {
		if (!PtInRect(&h->r, at)) continue;
		if (h->action < 0 || h->r.right - h->r.left >= g_s.viewW * g_s.uiScale * 0.98) break;
		g_s.menuOn = SubjectOf(*h);
		if (g_s.menuOn.kind == MenuSubject::Player) PlayerLines(menu, g_s.menuOn);
		else if (g_s.menuOn.kind == MenuSubject::Clan) ClanLines(menu, g_s.menuOn);
		else if (g_s.menuOn.kind == MenuSubject::Room) RoomLines(menu, g_s.menuOn);
	}
	if (menu.lines.empty()) return false;
	menu.open = true;
	menu.at = {static_cast<LONG>(at.x / g_s.uiScale), static_cast<LONG>(at.y / g_s.uiScale)};
	g_s.dropOpen = false;
	g_s.focus = kNoField;
	return true;
}

void MenuPick(int line)
{
	ContextMenu &menu = g_s.menu;
	if (!menu.open || line < 0 || line >= static_cast<int>(menu.lines.size())) return;
	const MenuLine l = menu.lines[line];
	if (l.action < 0 || !l.enabled) return;
	if (l.action == kTable) {
		// The columns are chosen with the menu open.
		TableOrdered(TablePress(l.arg));
		menu.lines = TableMenu(TableOfArg(l.arg), kTable);
		return;
	}
	menu.open = false;
	if (l.action == kMenuDo) MenuAct(l.arg);
	else DoAction(l.action, l.arg);
}

void MenuKey(WPARAM key)
{
	if (key == VK_ESCAPE) g_s.menu.open = false;
	else if (key == VK_RETURN || key == VK_SPACE) MenuPick(g_s.menu.key);
	else ContextMenuKey(g_s.menu, key);
}

}
