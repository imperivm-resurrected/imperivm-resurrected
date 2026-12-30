// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <atomic>
#include <mutex>

#include "ui/textedit.h"
#include "MinHook.h"
#include "core/teamcolors.h"
#include "core/log.h"
#include "core/names.h"
#include "game/mappreview.h"
#include "game/roomhold.h"
#include "ui/modui.h"
#include "mods/civsets.h"
#include "mods/mods_campaign.h"
#include "mods/modoptions.h"
#include "game/civs.h"
#include "net/rejoin.h"
#include "net/vnet.h"
#include "net/voice.h"

#include "ui/mainmenuui.h"
#include "ui/mpui_clan_page.h"
#include "ui/mpui_internal.h"
#include "ui/mpui_menus.h"
#include "ui/mpui_tourney.h"
#include "ui/tableview.h"
#include "ui/patronui.h"

using namespace mpui_impl;

namespace {
std::atomic<int> g_openSection{-1};

// The room's chat, Steam's or the local network's.
bool SendToRoom(const std::string &text)
{
	if (text.find_first_not_of(' ') == std::string::npos) return false;
	const bool lan = !g_s.room.id && g_s.lan && GameRoomActive();
	if (!g_s.room.id && !lan) return false;
	if (lan) GameRoomSendChat(g_s.player, text);
	else if (g_s.chatScope == kChatAll) SteamSendChat(text);
	else {
		// Whoever it was for is gone: the line stays in the field, and is never sent to everyone instead.
		if (ChatRecipientChosen(g_s, ChatRecipients(g_s)) < 0) {
			ModUiToast(g_s.chatScope == kChatPrivate ? TrFmt("%s is no longer in the room", {g_s.chatToName}) : Tr("You have no allies in the room"));
			g_s.chatScope = kChatAll;
			return false;
		}
		const bool one = g_s.chatScope == kChatPrivate;
		SteamSendChatTo(one ? std::vector<uint64_t>{g_s.chatTo} : RoomAllies(g_s), g_s.chatScope, one ? g_s.chatToName : std::string(), text);
	}
	return true;
}
}

namespace mpui_impl {
void ApplyOpenSection()
{
	const int section = g_openSection.exchange(-1);
	if (section == static_cast<int>(MpSection::Ranked)) DoAction(kRanked, 0);
	else if (section == static_cast<int>(MpSection::Tournaments)) DoAction(kTourney, kTourneyShowArg);
	else if (section == static_cast<int>(MpSection::Clans)) DoAction(kClanAct, kClShow);
	else g_s.view = kViewList;
}

uint64_t PlayerOfProfile(int arg)
{
	if (arg >= kProfileRoomSlot) {
		const GameRoomSlot &s = g_s.game.slots[(arg - kProfileRoomSlot) & 7];
		return s.local ? SteamOwnId() : MemberIdByName(g_s, s.name);
	}
	const std::vector<int> vis = Visible(g_s);
	if (g_s.selected < 0 || g_s.selected >= static_cast<int>(vis.size())) return 0;
	const OnlineLobby &g = g_s.lobbies[vis[g_s.selected]];
	const int i = arg >= kProfileLobbyName ? arg - kProfileLobbyName : arg - kProfileLobbySlot;
	if (arg >= kProfileLobbyName) return i < static_cast<int>(g.playerNames.size()) ? LobbyPlayerId(g, g.playerNames[i]) : 0;
	return i < static_cast<int>(g.slots.size()) ? LobbyPlayerId(g, g.slots[i].name) : 0;
}

void DoAction(int action, int arg)
{
	if (g_s.changingHost && action != kHostGame && !(g_s.room.transfer.retry && (action == kTransferRetry || action == kLeave))) return;
	if (g_s.game.active && RankedRoomAction(action, arg)) {
		ModUiToast(g_s.room.info.mode == kClanWarRoomMode ? "This is the room of a clan battle: the league sets its options and its players." : "This is a ranked room: the league sets its options and its players.");
		return;
	}
	if (g_s.game.active && RoomActionFrozen(g_s.game, action, arg)) {
		ModUiToast("You are ready: press \"Not ready\" to change this.");
		return;
	}
	if (TourneyBlocksAction(action, arg)) return;
	if (RoomAway(g_s) && (action == kJoin || action == kSpectate || action == kCreate || action == kCreateOk ||
		(action == kRankedAct && (arg == kRkSearch || arg == kRkPracticeBot)))) {
		ModUiToast("Leave your room first.");
		return;
	}
	if (action != kChatFocus && action != kEmojiOpen && action != kEmojiClose && action != kEmojiTab && action != kEmojiPick && action != kEmojiForget && action != kFieldName && action != kFieldPass && action != kChatSend &&
		action != kFieldJoinPass && action != kJoin && action != kFieldSearch && action != kPassShow && action != kFieldRoomName && action != kFieldTourney &&
		action != kFieldCupName && action != kFieldCupDescription && action != kFieldCupCode && action != kFieldRanked && action != kFieldTeamName &&
		action != kFieldTeamSearch && action != kFieldCupTime && action != kFieldClanSearch && action != kFieldClanFriend && action != kFieldClanName &&
		action != kFieldClanTag && action != kFieldClanHex && action != kFieldClanAbout && !(action == kClanAct && ClansKeepsField(arg))) {
		g_s.focus = kNoField;
	}
	switch (action) {
	case kRanked:
		g_s.view = kViewRanked;
		OfferLink();
		break;
	case kRankedAct: RankedAction(arg); break;
	case kLeagueLink: LeagueLinkStart(); break;
	case kLeagueOpen: LeagueOpenLinkPage(); break;
	case kLeagueCancel: LeagueLinkCancel(); break;
	case kLeagueUnlink: LeagueUnlink(); break;
	case kLinkOfferYes:
		g_s.linkOffer = false;
		LeagueLinkStart();
		break;
	case kLinkOfferNo:
		g_s.linkOffer = false;
		LeagueDeclineLinkOffer();
		break;
	case kTourney:
		TourneyAction(arg);
		if (arg == kTourneyShowArg) OfferLink();
		break;
	case kFieldTourney: FocusField(kTourneyField); break;
	case kFieldCupName: FocusField(kCupNameField); break;
	case kFieldCupDescription: FocusField(kCupDescriptionField); break;
	case kFieldCupCode: FocusField(kCupCodeField); break;
	case kFieldTeamName: FocusField(kTeamNameField); break;
	case kFieldTeamSearch: FocusField(kTeamSearchField); break;
	case kFieldCupTime:
		TourneyCupTimeFocus();
		FocusField(kCupTimeField);
		break;
	case kFieldRanked: FocusField(kRankedField); break;
	case kQuickAct: QuickAction(arg); break;
	case kFieldQuick: FocusField(kQuickField); break;
	case kClanAct:
		ClansAction(arg);
		if (arg == kClShow) OfferLink();
		break;
	case kFieldClanSearch:
	case kFieldClanFriend:
	case kFieldClanName:
	case kFieldClanTag:
	case kFieldClanHex:
	case kFieldClanAbout: FocusField(FieldOfAction(action)); break;
	case kCreate:
		if (g_s.nameInput.empty()) g_s.nameInput = Tr("Game of ") + g_s.player;
		g_s.view = kViewCreate;
		break;
	case kListView: g_s.view = kViewList; break;
	case kBack:
		if (g_s.view == kViewRanked && g_s.ranked.disputeMatch) {
			RankedAction(kRkDisputeCancel);
			break;
		}
		if (g_s.view == kViewRanked && g_s.ranked.contentOpen) {
			RankedAction(kRkContentClose);
			break;
		}
		if (g_s.view == kViewRanked && g_s.ranked.inviteOpen) {
			RankedAction(kRkDuoInviteClose);
			break;
		}
		if (g_s.view == kViewRanked && !g_s.ranked.masteryCiv.empty()) {
			RankedAction(kRkMasteryClose);
			break;
		}
		if (g_s.recoverAsk) {
			DoAction(kRecoverNo, 0);
			break;
		}
		if (g_s.passPrompt) {
			DoAction(kPassCancel, 0);
			break;
		}
		if (g_s.setupDialog) {
			DoAction(kSetupCancel, 0);
			break;
		}
		if (g_s.syncConfirm) {
			g_s.syncConfirm = false;
			break;
		}
		if (g_s.view == kViewClans && (!g_s.room.id || RoomAway(g_s)) && ClansBack()) break;
		// Away from the room the list is the main menu's Multiplayer: back goes to the main menu, the room kept.
		if (RoomAway(g_s)) {
			if (g_s.view == kViewList) {
				g_s.open = false;
				MainMenuUiOpenMultiplayerGroup();
			}
			else if (g_s.view != kViewTournaments || !TourneyBack()) g_s.view = kViewList;
			break;
		}
		// Under a cup match's page its room stays: back moves within the tournaments' screens, the room is left only from itself.
		if (g_s.game.active && TourneyRoomHiddenHeld(g_s)) TourneyBack();
		else if (g_s.game.active && RankedRoomLocked(g_s)) {
			// A ranked match's room is not left: it starts, or the match is called off and closes it.
		}
		else if (g_s.game.active) LeaveGameRoom();
		else if (g_s.connecting || (g_s.room.id && !g_s.game.active)) {
			DoAction(kLeave, 0);
		}
		else if (g_s.view != kViewList) {
			if (g_s.view != kViewTournaments || !TourneyBack()) g_s.view = kViewList;
		}
		else {
			g_s.open = false;
			LogI("lobby", "menu closed (Back)");
			MainMenuUiOpenMultiplayerGroup();
			if (g_s.room.id) SteamLeaveLobby();
			g_s.autoHost = false;
			g_flow.backToMain = true;
		}
		break;
	case kBackToRoom: BackToRoom(); break;
	case kRoomAway: {
		if (!g_s.game.active || !g_s.game.online || RankedRoomLocked(g_s) || TourneyMatchOfTag(g_s.room.info.leagueTag)) break;
		g_s.dropOpen = false;
		// Out of the room the player is not ready: the countdown cannot start without them.
		const int me = g_s.game.localSlot;
		if (me >= 0 && me < 8 && g_s.game.slots[me].ready) GameRoomToggleReady("out to the main menu");
		RoomHoldLeave();
		break;
	}
	case kRefresh:
		g_s.lastRefresh = GetTickCount();
		SteamRefreshLobbies();
		break;
	case kTable: TableOrdered(TablePress(arg)); break;
	case kMenuPick: MenuPick(arg); break;
	case kMenuClose: g_s.menu.open = false; break;
	case kSelect:
		SelectRoom(arg);
		g_s.detail.scroll = 0;
		g_s.joinPassInput.clear();
		break;
	case kPassOk:
		if (g_s.joinPassInput.empty()) {
			ModUiToast("Enter the room password");
			FocusField(kJoinPassField);
			break;
		}
		g_s.passPrompt = false;
		g_s.passShow = false;
		TryJoin(g_s.passLobby, g_s.joinPassInput, g_s.passWatch);
		g_s.joinPassInput.clear();
		break;
	case kPassCancel:
		g_s.passPrompt = false;
		g_s.passShow = false;
		g_s.joinPassInput.clear();
		g_s.focus = kNoField;
		break;
	case kSetupOpenSave: {
		const int current = MatchRoomSetup(g_s);
		g_s.setupInput = current >= 0 ? g_s.setups[current].name : std::string();
		g_s.setupDialog = kSetupOpenSave;
		FocusField(kSetupNameField);
		break;
	}
	case kSetupOpenLoad:
		g_s.setupDialog = kSetupOpenLoad;
		g_s.setupScroll = 0;
		g_s.setupDeleteAsk = -1;
		break;
	case kFieldSetupName: FocusField(kSetupNameField); break;
	case kSetupSave: {
		const std::string name = SetupName(g_s.setupInput);
		if (name.empty()) {
			FocusField(kSetupNameField);
			break;
		}
		SaveRoomSetup(g_s, name);
		g_s.setupDialog = 0;
		g_s.setupInput.clear();
		g_s.focus = kNoField;
		break;
	}
	case kSetupLoad:
		if (arg >= 0 && arg < static_cast<int>(g_s.setups.size())) StartRoomSetup(g_s, g_s.setups[arg]);
		g_s.setupDialog = 0;
		break;
	// The first click asks again on the same button.
	case kSetupDelete:
		if (g_s.setupDeleteAsk != arg) {
			g_s.setupDeleteAsk = arg;
			break;
		}
		g_s.setupDeleteAsk = -1;
		if (arg >= 0 && arg < static_cast<int>(g_s.setups.size())) DeleteRoomSetup(g_s, g_s.setups[arg].name);
		g_s.setupScroll = std::max(0, std::min(g_s.setupScroll, static_cast<int>(g_s.setups.size()) - kSetupRows));
		if (g_s.setups.empty()) g_s.setupDialog = 0;
		break;
	case kSetupCancel:
		g_s.setupDialog = 0;
		g_s.setupDeleteAsk = -1;
		g_s.setupInput.clear();
		if (g_s.focus == kSetupNameField) g_s.focus = kNoField;
		break;
	// Not blocked by the room: the drag is the slider's (mpui_input).
	case kGSpeedSlider: g_s.speedDrag = true; break;
	case kJoin: {
		const std::vector<int> vis = Visible(g_s);
		if (g_s.selected >= 0 && g_s.selected < static_cast<int>(vis.size())) {
			const OnlineLobby &g = g_s.lobbies[vis[g_s.selected]];
			if (g.lan) LanJoin(g);
			else TryJoin(g, g_s.joinPassInput);
		}
		break;
	}
	case kSpectate: {
		const std::vector<int> vis = Visible(g_s);
		if (g_s.selected >= 0 && g_s.selected < static_cast<int>(vis.size())) {
			TrySpectate(g_s.lobbies[vis[g_s.selected]], g_s.joinPassInput);
		}
		break;
	}
	case kChatFocus: FocusField(kChatField); break;
	case kChatBottom: {
		std::lock_guard<std::mutex> lock(g_chat.mx);
		g_chat.scroll = 0;
		g_chat.unread = 0;
		break;
	}
	case kFieldName: FocusField(kNameField); break;
	case kFieldPass: FocusField(kPassField); break;
	case kPassShow: g_s.passShow = !g_s.passShow; break;
	case kFieldJoinPass: FocusField(kJoinPassField); break;
	case kFieldSearch: FocusField(kSearchField); break;
	case kChatSend:
		g_s.emojis.open = false;
		if (SendToRoom(g_s.chatInput)) g_s.chatInput.clear();
		break;
	case kEmojiOpen:
		EmojiPanelOpen(g_s.emojis);
		g_s.dropOpen = false;
		g_s.scrolls.pos.erase(kPaneEmojis);
		if (g_s.focus != kChatField) FocusField(kChatField);
		break;
	case kEmojiClose:
		g_s.emojis.open = false;
		g_s.clans.draft.panel = ClanPanel::None;
		break;
	case kEmojiPick:
		if (ClansEmojis(g_s)) {
			ClanWriteEmoji(arg);
			break;
		}
		if (g_s.focus != kChatField) FocusField(kChatField);
		EmojiPanelPick(g_s.emojis, arg, g_s.chatInput, g_s.edit, kRoomChatBytes);
		break;
	case kEmojiForget: EmojiPanelForget(g_s.emojis, arg); break;
	case kEmojiTab:
		g_s.emojis.tab = arg;
		g_s.scrolls.pos.erase(kPaneEmojis);
		break;
	case kInvite:
		if (RoomHasNoSeat(g_s)) {
			ModUiToast("No free slots left: open one to be able to invite.");
			break;
		}
		SteamInviteFriends();
		break;
	case kLeave:
		if (g_s.changingHost && GameRoomActive()) LeaveGameRoom();
		else SteamLeaveLobby();
		AbortJoin();
		break;
	case kTransferOpen:
		if (!CanTransferHost(g_s)) break;
		g_s.hostCandidates.clear();
		for (const OnlineMember &m : g_s.room.members) {
			if (!m.me && m.number) g_s.hostCandidates.push_back(m.id);
		}
		g_s.setupDialog = kTransferOpen;
		break;
	case kTransferRetry:
		if (g_s.room.transfer.retry && g_s.room.owner) SteamRetryHostTransfer(g_s.room.id, g_s.room.transfer.key);
		break;
	case kTransferChoose:
		ChooseHost(g_s, arg);
		break;
	case kHostGame:
		g_s.connecting = true;
		g_s.connectStart = GetTickCount();
		g_s.classicPending = !g_s.changingHost || GetTickCount() - g_flow.lastLobbyUpdate >= 1000;
		g_s.classicPendingAt = GetTickCount();
		g_flow.backToMain = false;
		g_flow.hostPending = true;
		g_flow.nameSwapPending = true;
		if (!g_s.changingHost) SteamSetHosting(true);
		break;
	case kEnterGame:
		g_autoJoin.handoffMembership = HostRoomReconnecting(g_s) ? SteamMembership() : 0;
		g_s.connecting = true;
		g_s.connectStart = GetTickCount();
		g_s.classicPending = GetTickCount() - g_flow.lastLobbyUpdate >= 1000;
		g_s.classicPendingAt = GetTickCount();
		g_flow.backToMain = false;
		g_autoJoin.active = true;
		g_autoJoin.start = GetTickCount();
		g_autoJoin.refresh = 0;
		g_autoJoin.lan = false;
		g_autoJoin.selected = 0;
		g_autoJoin.clickedAt = 0;
		g_autoJoin.clicks = 0;
		g_autoJoin.items = nullptr;
		g_autoJoin.itemCount = 0;
		g_autoJoin.saidOutside = false;
		g_flow.nameSwapPending = true;
		break;
	case kGDropOpen:
		g_s.dropOpen = true;
		g_s.dropKind = arg & kDropKindMask;
		g_s.dropIndex = arg >> kDropKindBits;
		{
			int sel = -1;
			const int count = static_cast<int>(DropItems(g_s, sel).size());
			g_s.dropScroll = ClampDropScroll(sel - kDropRows / 2, count);
		}
		break;
	case kGDropClose: g_s.dropOpen = false; break;
	case kGDropPick: {
		g_s.dropOpen = false;
		const int idx = g_s.dropIndex;
		if (g_s.dropKind == kDropPickSort) {
			g_s.pickSort = std::max(0, std::min(2, arg));
			g_s.pick.scroll = 0;
		}
		else if (g_s.dropKind == kDropChatTo) {
			const std::vector<ChatRecipient> all = ChatRecipients(g_s);
			if (arg >= 0 && arg < static_cast<int>(all.size())) {
				const ChatRecipient &to = all[static_cast<size_t>(arg)];
				g_s.chatScope = to.scope;
				g_s.chatTo = to.id;
				g_s.chatToName = to.name;
			}
			if (g_s.focus != kChatField) FocusField(kChatField);
		}
		else if (g_s.dropKind == kDropSaveGame) {
			g_s.createSave = arg - 1;
		}
		else if (g_s.dropKind == kDropVisibility) {
			g_s.createVisibility = std::max(0, std::min(3, arg));
		}
		else if (g_s.dropKind == kDropTourney) {
			TourneyDropPick(idx, arg);
		}
		else if (g_s.dropKind == kDropRankedSeason) {
			RankedSeasonPick(arg);
		}
		else if (g_s.dropKind == kDropPlayers) {
			g_s.createPlayers = std::max(2, std::min(8, arg + 2));
		}
		else if (g_s.dropKind == kDropSpectators) {
			// The list shows 300 s before Live; the stored index keeps Live at 4, as before 300 s came.
			static const int kStoredOfRow[] = {0, 1, 2, 3, 5, 4};
			g_s.createSpec = kStoredOfRow[std::max(0, std::min(5, arg))];
			GameRoomSaveSetting("Spectators", g_s.createSpec);
			if (g_s.room.id && g_s.room.owner) {
				static const int kDelays[] = {0, 30, 60, 120, 0, 300};
				SteamSetSpectators(g_s.createSpec != 0, kDelays[g_s.createSpec]);
			}
		}
		else if (g_s.dropKind == kDropProfile && idx == 1) {
			ChooseRuleset(arg);
		}
		else if (g_s.dropKind == kDropProfile) {
			if (arg >= 0 && arg < static_cast<int>(g_s.profiles.size())) {
				g_s.createProfile = g_s.profiles[arg];
				g_s.createProfileInfo = ProfileSummaryFor(g_s.createProfile), g_s.createModsList = ListState();
				g_s.createRuleset = ProfileRulesetFor(g_s.createProfile);
				const std::string chosen = g_s.createSave >= 0 && g_s.createSave < static_cast<int>(g_s.saves.size()) ? g_s.saves[g_s.createSave].vfsPath : "";
				g_s.saves = ListSaves();
				g_s.createSave = -1;
				for (size_t i = 0; i < g_s.saves.size() && !chosen.empty(); i++) {
					if (_stricmp(g_s.saves[i].vfsPath.c_str(), chosen.c_str()) == 0) g_s.createSave = static_cast<int>(i);
				}
			}
		}
		else if (g_s.dropKind == kDropColor) {
			if (arg < 0 || arg >= 12 || IsReservedPlayerColor(g_s.game.colors[arg])) break;
			g_s.game.slots[idx & 7].color = arg;
			Predict(kPredColor, idx & 7, arg);
			GameRoomSetColor(idx & 7, arg);
			ClearCustomColor(g_s, idx & 7);
		}
		else if (g_s.dropKind == kDropTeam) {
			if (arg >= 0 && arg <= kRoomTeams) {
				SetTeamTo(idx & 7, arg);
				g_s.game.slots[idx & 7].team = arg;
				Predict(kPredTeam, idx & 7, arg);
			}
		}
		else if (g_s.dropKind == kDropBonus) {
			g_s.game.slots[idx & 7].bonus = arg;
			GameRoomSetBonus(idx & 7, arg);
		}
		else if (g_s.dropKind == kDropRace || g_s.dropKind == kDropMod) {
			GameRoomSlot &s = g_s.game.slots[idx & 7];
			const int real = g_s.dropKind == kDropMod ? ModPickedItem(s, arg) : RacePickedItem(s, arg);
			if (real == s.race) break;
			s.race = real;
			Predict(kPredRace, idx & 7, real);
			GameRoomSetRace(idx & 7, real);
		}
		else if (g_s.dropKind == kDropSites) {
			if (arg >= 0 && arg < static_cast<int>(sizeof(kSiteChoices) / sizeof(kSiteChoices[0]))) {
				g_s.game.siteFlags ^= kSiteChoices[arg].bit;
				GameRoomSetSiteFlags(g_s.game.siteFlags);
				g_s.dropOpen = true;
			}
		}
		else if (g_s.dropKind == kDropModOption) {
			const std::vector<ModOption> &mods = ModOptions();
			if (idx >= 0 && idx < static_cast<int>(mods.size()) && arg >= 0 && arg < static_cast<int>(mods[idx].values.size())) {
				g_s.game.rules = ModOptionSet(mods[idx], g_s.game.rules, arg);
				GameRoomSetRules(g_s.game.rules);
			}
		}
		else if (g_s.dropKind == kDropPreset) {
			if (arg >= 0 && arg < kPresetCount) {
				const Preset &pr = kPresets[arg];
				g_s.game.siteFlags = pr.sites;
				g_s.game.rules = pr.rules | (g_s.game.rules & ModOptionsMask());
				GameRoomSetSiteFlags(pr.sites);
				GameRoomSetRules(g_s.game.rules);
				if (pr.game) {
					auto setCombo = [&](int id, const std::string &text) {
						for (GameRoomOption &o : g_s.game.options) {
							if (o.id != id) continue;
							for (size_t k = 0; k < o.items.size(); k++) {
								if (o.items[k] != text || o.sel == static_cast<int>(k)) continue;
								o.sel = static_cast<int>(k);
								Predict(kPredOptSel, o.id, static_cast<int>(k));
								GameRoomSetOption(o.id, static_cast<int>(k));
							}
						}
					};
					auto setCheck = [&](int id, bool value) {
						for (GameRoomOption &o : g_s.game.options) {
							if (o.id != id || o.value == value) continue;
							o.value = value;
							Predict(kPredOptVal, o.id, o.value);
							GameRoomToggleOption(o.id);
						}
					};
					setCombo(0x1005, PresetChoice(pr.gold));
					setCombo(0x1004, PresetChoice(pr.pop));
					setCheck(0x1007, !pr.fog);
					setCheck(0x1008, pr.explored);
					setCheck(0x10a7, !pr.bonuses);
					setCheck(0x100a, pr.sharedControl);
				}
				LogI("room", "preset %s", pr.name);
			}
		}
		else if (g_s.dropKind == kDropSlot) {
			GameRoomSlot &s = g_s.game.slots[idx & 7];
			int cur = 0;
			const std::vector<SlotChoice> choices = SlotChoices(g_s.game, s, cur);
			if (arg >= 0 && arg < static_cast<int>(choices.size()) && arg != cur) {
				const SlotChoice &c = choices[arg];
				if (c.type != s.type) {
					if (!SlotChangeBlocked(idx, c.type)) GameRoomSetSlotType(idx & 7, c.type);
				}
				else if (c.type == 1 && c.aiItem >= 0) {
					s.nameSel = c.aiItem;
					Predict(kPredAi, idx & 7, c.aiItem);
					GameRoomSetSlotItem(idx & 7, c.aiItem);
				}
			}
		}
		else if (idx >= 0 && idx < static_cast<int>(g_s.game.options.size())) {
			GameRoomOption &o = g_s.game.options[idx];
			if (arg >= 0 && arg < static_cast<int>(o.itemDisabled.size()) && o.itemDisabled[arg]) {
				ModUiToast("This map type does not exist in that size");
				break;
			}
			o.sel = arg;
			Predict(kPredOptSel, o.id, arg);
			GameRoomSetOption(o.id, arg);
		}
		break;
	}
	case kGReady: {
		GameRoomSlot &me = g_s.game.slots[g_s.game.localSlot & 7];
		me.ready = !me.ready;
		Predict(kPredReady, g_s.game.localSlot & 7, me.ready);
		GameRoomToggleReady("the room screen");
		RankedReadyPressed();
		break;
	}
	case kGRequestReady: RequestRoomReady(g_s); break;
	case kGStart: {
		const GameRoomSnapshot snap = GameRoomGet();
		if (snap.scenarioMissing) {
			LogW("room", "not starting: the chosen scenario \"%s\" no longer exists", snap.scenario.c_str());
			ModUiToast("That map is no longer installed: choose another one.");
			break;
		}
		{
			std::string without;
			int positions = 0;
			for (const GameRoomSlot &s : snap.slots) {
				if (s.exists) positions++;
				if (s.used && s.type == 3 && !s.exists) without += (without.empty() ? "" : ", ") + s.name;
			}
			if (!without.empty()) {
				ModUiToast(Tr("This map is for ") + std::to_string(positions) + Tr(" players: move or kick ") + without + Tr(" before starting."));
				break;
			}
		}
		// The room resets a civilization the sets left out on its own; this is the last look, so that one can never start.
		if (!g_s.hostSavePublished) {
			const std::vector<int> disallowed = DisallowedRaceSlots(snap);
			if (!disallowed.empty()) {
				for (const int i : disallowed) GameRoomSetRace(i, CivsRoomItemOfRace(8));
				LogI("room", "not starting: %d slot(s) had a civilization the room does not allow; they are set to Random", static_cast<int>(disallowed.size()));
				ModUiToast("Some players had a civilization the room does not allow and now play Random. Press Start again.");
				break;
			}
		}
		if (const StartBlock block = StartBlocker(g_s, snap); !block.toast.empty()) {
			LogI("room", "not starting yet: %s", block.toast.c_str());
			ModUiToast(block.toast);
			break;
		}
		GameRoomStart();
		break;
	}
	case kGCancel: LeaveGameRoom(); break;
	case kFieldRoomName:
		if (!g_s.game.host || !g_s.room.id) break;
		if (g_s.focus != kRoomNameField) g_s.roomNameInput = g_s.room.info.name;
		FocusField(kRoomNameField);
		break;
	case kGTab:
		g_s.roomTab = arg == 1 ? 1 : 0;
		g_s.dropOpen = false;
		break;
	case kGResync:
		LogI("lobby", "leaving the room to download the content of its map and come back");
		g_s.forcePackLobby = g_s.room.id;
		g_s.leftByUser = true;
		GameRoomCancel();
		SteamLeaveForContent(true);
		break;
	case kRoomFilter:
		g_s.filter = arg;
		SelectRoom(0);
		g_s.detail.scroll = 0;
		g_s.pages[kPagesRooms] = 0;
		break;
	case kTurnPage: {
		const int table = arg >> 16, page = arg & 0xffff;
		if (table == kPagesBoard) RankedBoardAsk(page * RankedBoardRows(), false);
		else if (table == kPagesHistory) RankedHistoryTurn(page);
		else if (table >= 0 && table < kPagedTables) g_s.pages[table] = page;
		break;
	}
	case kGRuleToggle:
		g_s.game.rules ^= static_cast<unsigned>(arg);
		GameRoomSetRules(g_s.game.rules);
		break;
	case kGSiteToggle:
		g_s.game.siteFlags ^= static_cast<unsigned>(arg);
		GameRoomSetSiteFlags(g_s.game.siteFlags);
		break;
	case kGOptToggle:
		for (GameRoomOption &o : g_s.game.options) {
			if (o.id != arg) continue;
			o.value = !o.value;
			Predict(kPredOptVal, o.id, o.value);
		}
		GameRoomToggleOption(arg);
		break;
	case kGColor:
		g_s.colorWheel = false;
		DoAction(kGDropOpen, DropArg(kDropColor, arg & 7));
		break;
	case kGColorCustom: {
		const int slot = g_s.dropIndex & 7;
		const COLORREF now = SlotColor(g_s, g_s.game, slot);
		g_s.colorTry = static_cast<uint32_t>(GetRValue(now)) << 16 | static_cast<uint32_t>(GetGValue(now)) << 8 | GetBValue(now);
		g_s.colorWheel = true;
		break;
	}
	case kGColorBack: g_s.colorWheel = false; break;
	case kGColorUse:
		if (UseCustomColor(g_s, g_s.dropIndex & 7, g_s.colorTry)) {
			g_s.colorWheel = false;
			g_s.dropOpen = false;
		}
		break;
	case kGKickJoining:
		if (arg >= 0 && arg < 8 && g_flow.arrivingIds[arg]) SteamKick(g_flow.arrivingIds[arg]);
		break;
	case kGMove:
		g_s.moveFrom = g_s.moveFrom == arg ? -1 : arg;
		break;
	case kGMoveTo: {
		const GameRoomSnapshot snap = GameRoomGet();
		const int from = g_s.moveFrom;
		g_s.moveFrom = -1;
		if (!snap.host || from < 0 || from >= 8 || arg < 0 || arg >= 8 || arg == from || !snap.slots[arg].exists) break;
		const GameRoomSlot &a = snap.slots[from], &b = snap.slots[arg];
		LogD("room", "the host swaps slot %d (%s) with %d (%s)", from + 1, a.name.c_str(), arg + 1, b.used ? b.name.c_str() : "empty");
		if (a.used && a.type == 3) {
			g_s.savePlaced.insert(LowerName(a.name));
			g_s.pendingSeat[LowerName(a.name)] = {arg, GetTickCount()};
		}
		if (b.used && b.type == 3) {
			g_s.savePlaced.insert(LowerName(b.name));
			g_s.pendingSeat[LowerName(b.name)] = {from, GetTickCount()};
		}
		GameRoomSwapSlots(from, arg);
		break;
	}
	case kGSwapAsk: {
		const GameRoomSnapshot snap = GameRoomGet();
		if (arg < 0 || arg >= 8 || !snap.slots[arg].used || snap.slots[arg].type != 3 || snap.slots[arg].local) break;
		const uint64_t id = MemberIdByName(g_s, snap.slots[arg].name);
		if (!id) break;
		g_s.swapPendingTo = id;
		g_s.swapPendingName = snap.slots[arg].name;
		g_s.swapPendingTime = GetTickCount();
		SteamSendSwap(id, "ask");
		{
			uint64_t hostId = 0;
			for (const OnlineMember &m : g_s.room.members) {
				if (m.owner) hostId = m.id;
			}
			if (hostId) SteamSendSwap(hostId, "intent " + std::to_string(id));
		}
		ModUiToast(Tr("You sent a swap request to ") + snap.slots[arg].name + Tr(". They must accept it."));
		break;
	}
	case kSwapAccept: {
		uint64_t owner = 0;
		for (const OnlineMember &m : g_s.room.members) {
			if (m.owner) owner = m.id;
		}
		if (owner && g_s.swapAskFrom) SteamSendSwap(owner, "ok " + std::to_string(g_s.swapAskFrom));
		g_s.swapAskFrom = 0;
		break;
	}
	case kDropYes: g_s.dropAnswer = 1; break;
	case kDropNo: g_s.dropAnswer = 0; break;
	case kSwapDecline:
		if (g_s.swapAskFrom) SteamSendSwap(g_s.swapAskFrom, "no");
		g_s.swapAskFrom = 0;
		break;
	case kGSeat: {
		const GameRoomSnapshot snap = GameRoomGet();
		if (arg < 0 || arg >= 8 || arg == snap.localSlot || !SeatTakeable(snap.slots[arg])) break;
		if (snap.host && (g_flow.arrivingIds[arg] || snap.slots[arg].joining)) {
			ModUiToast("That slot is being taken by a player who is joining.");
			break;
		}
		if (snap.host) {
			if (snap.localSlot >= 0 && snap.localSlot < 8) {
				g_s.savePlaced.insert(LowerName(snap.slots[snap.localSlot].name));
				g_s.pendingSeat[LowerName(snap.slots[snap.localSlot].name)] = {arg, GetTickCount()};
				GameRoomSwapSlots(snap.localSlot, arg);
			}
		}
		else {
			SteamRequestSeat(arg);
		}
		break;
	}
	case kSteamProfile: SteamOpenProfile(0x0110000100000000ULL | static_cast<uint32_t>(arg)); break;
	case kPatronLink:
		OpenPatronPage();
		break;
	case kProfile: SteamOpenProfile(PlayerOfProfile(arg)); break;
	case kVoiceMute:
		// Its argument is the account's number, the low half of the SteamID.
		for (const OnlineMember &m : g_s.room.members) {
			if (static_cast<uint32_t>(m.id) == static_cast<uint32_t>(arg)) VoiceSetMuted(m.id, !VoiceMuted(m.id));
		}
		break;
	case kGKick: {
		const std::string name = g_s.game.slots[arg & 7].name;
		const uint64_t victim = MemberIdByName(g_s, name, true);
		if (victim) SteamKick(victim);
		GameRoomKick(arg & 7);
		break;
	}
	case kGSlotType:
		if (!SlotChangeBlocked(arg, arg >> 4)) GameRoomSetSlotType(arg & 7, arg >> 4);
		break;
	case kRecoverYes: {
		const RecoverInfo r = g_s.recover;
		g_s.recoverAsk = false;
		ClearOnlineGame();
		RecordOnlineGameRaw(r);
		std::vector<std::pair<uint64_t, std::string>> others;
		std::vector<std::string> names;
		for (size_t p = 0; !r.others.empty();) {
			const size_t q = r.others.find(", ", p);
			names.push_back(r.others.substr(p, q == std::string::npos ? std::string::npos : q - p));
			if (q == std::string::npos) break;
			p = q + 2;
		}
		size_t k = 0;
		for (size_t p = 0; !r.otherIds.empty(); k++) {
			const size_t q = r.otherIds.find(',', p);
			const uint64_t id = _strtoui64(r.otherIds.substr(p, q == std::string::npos ? std::string::npos : q - p).c_str(), nullptr, 10);
			if (id) others.push_back({id, k < names.size() ? names[k] : std::string("another player")});
			if (q == std::string::npos) break;
			p = q + 1;
		}
		RejoinRequest(r.hostId, r.hostName, others);
		break;
	}
	case kReturnGame: {
		const std::vector<int> vis = Visible(g_s);
		if (g_s.selected >= 0 && g_s.selected < static_cast<int>(vis.size())) {
			const OnlineLobby &g = g_s.lobbies[vis[g_s.selected]];
			if (CanReturnToGame(g_s, g) && !RejoinBusy()) {
				RecoverInfo r;
				r.start = UnixNow();
				r.hostId = g.owner;
				r.hostName = g.host;
				r.room = g.leagueTag.empty() ? g.mode : g.leagueTag;
				g_s.recover = r;
				g_s.recoverAt = GetTickCount() | 1;
				LogI("lobby", "returning to the game of %s from the list", g.host.c_str());
				DoAction(kRecoverYes, 0);
			}
		}
		break;
	}
	case kRejoinCancel:
		RejoinCancel();
		break;
	case kRejoinClose:
		// Nobody has it any more: it is not offered again the next time either.
		if (RejoinClientOver()) {
			g_s.recoverAt = 0;
			ClearOnlineGame();
		}
		RejoinClientDismiss();
		break;
	case kRecoverNo:
		g_s.recoverAsk = false;
		ClearOnlineGame();
		break;
	case kPickRow: {
		const DWORD now = GetTickCount();
		const bool twice = arg == g_s.pickLastIndex && now - g_s.pickLastClick < 450;
		g_s.pickSel = arg;
		g_s.pickLastIndex = arg;
		g_s.pickLastClick = now;
		g_s.focus = kNoField;
		if (twice) {
			const std::vector<CupScenario> list = PickScenarios();
			if (arg >= 0 && arg < static_cast<int>(list.size())) GameRoomPickerOffer(list[arg].path, true);
		}
		break;
	}
	case kFieldPickSearch: FocusField(kPickSearchField); break;
	case kPickDelete:
		if (g_s.pickSel >= 0 && g_s.pickSel < static_cast<int>(PickScenarios().size()) && !PickInUse(g_s, g_s.pickSel)) g_s.pickDelete = g_s.pickSel;
		break;
	case kPickDeleteNo: g_s.pickDelete = -1; break;
	case kPickDeleteYes: {
		const int index = g_s.pickDelete;
		g_s.pickDelete = -1;
		const std::vector<CupScenario> list = PickScenarios();
		if (index < 0 || index >= static_cast<int>(list.size())) break;
		std::string message;
		const bool ok = ModsDeleteMap(list[index].path, message);
		if (ok) {
			CupScenariosRescan();
			std::string key = list[index].path;
			for (char &c : key) c = c == '\\' ? '/' : static_cast<char>(tolower(static_cast<unsigned char>(c)));
			if (key.size() > 5 && key.compare(key.size() - 5, 5, ".bfhp") == 0) key.resize(key.size() - 5);
			g_s.pickGone.insert(key);
			g_s.pickSel = -1;
			MapPreviewReset();
		}
		g_s.pickNote = message;
		g_s.pickNoteUntil = GetTickCount() + 6000;
		break;
	}
	case kPickOk: {
		const std::vector<CupScenario> list = PickScenarios();
		if (g_s.pickSel >= 0 && g_s.pickSel < static_cast<int>(list.size())) GameRoomPickerOffer(list[g_s.pickSel].path, true);
		break;
	}
	case kPickCancel: GameRoomPickerCancel(); break;
	case kSyncAccept:
	case kSyncUpdate:
		g_s.syncUpdate = action == kSyncUpdate;
		g_s.syncConfirm = false;
		g_s.syncPhase = 1;
		g_s.syncStage = 0;
		g_s.syncStart = GetTickCount();
		g_s.syncError.clear();
		SteamResetModDownload();
		SteamJoinLobby(g_s.syncLobby.id, g_s.syncPass, true);
		break;
	case kSyncCancel:
		if (g_s.syncStage == 1) RoomModsCancel();
		g_s.syncStage = 0;
		if (g_s.syncPhase && g_s.room.id) SteamLeaveLobby();
		g_s.syncConfirm = false;
		g_s.syncPhase = 0;
		break;
	case kCivSetToggle: {
		const std::vector<CivSet> sets = CivsSets();
		if (arg < 0 || arg >= static_cast<int>(sets.size())) break;
		// Only the host of a room (skirmish or online) edits the sets the game reads; the tick publishes them to the guests.
		if (!g_s.game.active || !g_s.game.host) break;
		const std::vector<std::string> now = CivRoomSets();
		std::vector<std::string> known;
		for (const CivSet &s : sets) known.push_back(s.id);
		const std::vector<std::string> chosen = CivSetsToggle(known, now, known[arg]);
		if (chosen == now) break;
		CivRoomSetsSet(chosen);
		GameRoomCivSetsEdited();
		LogI("room", "civilization sets: %s", chosen.empty() ? "all" : CivSetsJoin(chosen).c_str());
		break;
	}
	case kCivSetsEdit: g_s.civEdit = !g_s.civEdit; break;
	case kCreateOk: {
		// A room of the local network is a new game: a saved one goes through Steam.
		if (g_s.createVisibility == 3) g_s.createSave = -1;
		if (g_s.createSave >= 0 && g_s.createSave < static_cast<int>(g_s.saves.size())) {
			const SaveEntry &save = g_s.saves[g_s.createSave];
			ModNeeds needs = ModsNeededFor(save.vfsPath, g_s.createProfile);
			// Only the ruleset differs and it can be mounted in place: the room is for the saved game's rules, with no restart.
			if (!needs.Satisfied() && g_s.createProfile == ModsMountedProfile().name && ModsSwitchForNeeds(needs)) {
				g_s.createRuleset = ModsMountedChoice();
				needs = ModsNeededFor(save.vfsPath, g_s.createProfile);
				LogI("lobby", "the saved game \"%s\" needs other rules; switched in place without a restart", save.name.c_str());
			}
			if (!needs.Satisfied()) {
				if (!needs.AllInstalled()) {
					ModUiToast(Tr("The game \"") + save.name + Tr("\" needs content you don't have: ") + ShortList(needs.Names(true)) +
						". Download it in Options > Content > Browse content.");
					break;
				}
				const std::string profile = ModsActivateProfileFor(needs, save.name);
				if (profile.empty()) {
					ModUiToast(Tr("Could not prepare the content profile for the game \"") + save.name + "\".");
					break;
				}
				g_s.open = false;
				ModUiAskRestart("This game needs content that is not enabled. The game will restart to enable it; afterwards, create the room again.", -1,
					needs.Names(true), "Content that will be enabled:");
				break;
			}
		}
		const bool otherProfile = g_s.createProfile != ModsMountedProfile().name;
		// A ruleset the game can read again between matches (see mods/hotswap.h) is mounted now and the match reads it: no restart.
		const bool rulesInPlace = !otherProfile && !ModsSameMount(g_s.createRuleset, ModsMountedProfile().ruleset) && ModsSwitchRulesetWithoutRestart(g_s.createRuleset);
		if (!rulesInPlace && (otherProfile || !ModsSameMount(g_s.createRuleset, ModsMountedProfile().ruleset))) {
			// The ruleset is part of the profile, so the profile that will be loaded keeps it.
			ModProfile chosen = ModsLoadProfile(g_s.createProfile);
			if (!ModsSameChoice(chosen.ruleset, g_s.createRuleset)) {
				chosen.ruleset = g_s.createRuleset;
				if (!ModsSaveProfile(chosen) && !chosen.ruleset.pack.empty()) {
					ModUiToast(Tr("Could not save the ruleset in the content profile."));
					break;
				}
			}
			ModsSetActiveProfileName(g_s.createProfile);
			g_s.open = false;
			std::vector<std::string> profileMods;
			for (const ModRow &row : g_s.createProfileInfo.rows) profileMods.push_back(row.name);
			if (!otherProfile) {
				ModUiAskRestart(Tr("The game will restart with the ruleset you chose. Afterwards, create the room again.") + RulesetRestartWhy(g_s.createRuleset), -1,
					{RulesetLabel(g_s.createProfileInfo.rulesets, g_s.createRuleset)}, "Ruleset that will be loaded:");
				break;
			}
			ModUiAskRestart(profileMods.empty() ? "The game will restart without additional content. Afterwards, create the room again."
												: "The game will restart to load the room's content. Afterwards, create the room again.",
				-1, profileMods, "Content that will be loaded:");
			break;
		}
		if (!ModsSameChoice(g_s.createRuleset, ModsMountedChoice())) {
			// Another Rules entry that mounts the same files (a package without a layer, or the game's rules): nothing to reload, it is
			// only kept in the profile so it is still the choice after a restart.
			ModProfile chosen = ModsLoadProfile(g_s.createProfile);
			chosen.ruleset = g_s.createRuleset;
			if (!ModsSaveProfile(chosen)) {
				ModUiToast(Tr("Could not save the ruleset in the content profile."));
				break;
			}
			ModsMountedChoiceSet(g_s.createRuleset);
		}
		if (g_s.createSave >= 0 && g_s.createSave < static_cast<int>(g_s.saves.size())) {
			const std::string problem = ModsCheckCivIndices(g_s.saves[g_s.createSave].vfsPath);
			if (!problem.empty()) {
				ModUiToast(problem);
				break;
			}
		}
		// The game's own local network: no Steam room. Its old screen hosts behind the mod's, as it does for a Steam room once the lobby exists.
		if (g_s.createVisibility == 3) {
			g_s.lan = true;
			g_s.lanRoomName = g_s.nameInput.empty() ? Tr("Game of ") + g_s.player : g_s.nameInput;
			g_s.lanAnnouncedAt = 0;
			g_s.hostSave = SaveEntry();
			g_s.hostSavePublished = false;
			g_s.roomLimit = g_s.createPlayers;
			g_s.view = kViewList;
			g_s.connecting = true;
			g_s.connectStart = GetTickCount();
			g_s.classicPending = GetTickCount() - g_flow.lastLobbyUpdate >= 1000;
			g_s.classicPendingAt = GetTickCount();
			g_flow.backToMain = false;
			g_flow.hostPending = true;
			CivRoomSetsSet(DefaultCivSets(g_s.createRuleset));
			LogI("lobby", "creating a room of the local network: \"%s\" for %d players", g_s.lanRoomName.c_str(), g_s.createPlayers);
			break;
		}
		if (!g_s.ready) {
			ModUiToast(Tr("Online is not available: ") + g_s.status);
			break;
		}
		g_s.lan = false;
		OnlineCreateSettings s;
		s.name = g_s.nameInput.empty() ? Tr("Game of ") + g_s.player : g_s.nameInput;
		s.map = "Chosen in the room";
		s.mode = "Elimination";
		// A new room starts with the civilizations of its Rules entry (the host adds others in the room); a saved game brings its own sets.
		const bool fromSave = g_s.createSave >= 0 && g_s.createSave < static_cast<int>(g_s.saves.size());
		const std::vector<std::string> defaultSets = fromSave ? std::vector<std::string>() : DefaultCivSets(g_s.createRuleset);
		s.civSets = CivSetsJoin(defaultSets);
		CivRoomSetsSet(defaultSets);
		if (g_s.createVisibility == 1 && g_s.passInput.empty()) {
			ModUiToast("Enter the room password.");
			FocusField(kPassField);
			break;
		}
		s.password = g_s.createVisibility == 1 ? g_s.passInput : "";
		s.maxPlayers = g_s.createPlayers;
		s.visibility = g_s.createVisibility == 2 ? 1 : 0;
		{
			static const int kSpecDelays[] = {0, 30, 60, 120, 0, 300};
			s.spectators = g_s.createSpec != 0;
			s.specDelay = kSpecDelays[std::max(0, std::min(5, g_s.createSpec))];
		}
		g_s.hostSave = g_s.createSave >= 0 && g_s.createSave < static_cast<int>(g_s.saves.size()) ? g_s.saves[g_s.createSave] : SaveEntry();
		g_s.hostSavePublished = false;
		g_s.savePlayersRead = false;
		g_s.savePlayers.clear();
		g_s.savePlaced.clear();
		SteamCreateLobby(s);
		g_s.roomLimit = g_s.hostSave.name.empty() ? g_s.createPlayers : 0;
		g_s.autoHost = true;
		g_s.view = kViewList;
		g_s.connecting = true;
		g_s.connectStart = GetTickCount();
		g_s.view = kViewList;
		break;
	}
	}
}

void SelectRoom(int row)
{
	const std::vector<int> vis = Visible(g_s);
	g_s.selected = std::max(0, std::min(row, static_cast<int>(vis.size()) - 1));
	const uint64_t id = vis.empty() ? 0 : g_s.lobbies[vis[g_s.selected]].id;
	if (id != g_s.selectedId) g_s.detail.scroll = 0;
	g_s.selectedId = id;
}

void FollowSelectedRoom()
{
	const std::vector<int> vis = Visible(g_s);
	for (size_t r = 0; r < vis.size(); r++) {
		if (g_s.lobbies[vis[r]].id != g_s.selectedId) continue;
		g_s.selected = static_cast<int>(r);
		return;
	}
	SelectRoom(g_s.selected);
}

void OfferLink()
{
	const LeagueLinkPhase phase = LeagueLinkState().phase;
	const bool linking = phase == LeagueLinkPhase::Starting || phase == LeagueLinkPhase::Waiting || phase == LeagueLinkPhase::Unlinking;
	if (!LeagueOfferLinkNow(phase == LeagueLinkPhase::Linked, linking, SteamOwnId() != 0, g_s.linkOffered, LeagueLinkOfferDeclined())) return;
	g_s.linkOffered = true;
	g_s.linkOffer = true;
}

// Item 0 is the game's own rules; item k is the k-th ruleset of the list shown. In a room that is being created it only
// marks the choice; in the skirmish room the choice is saved in the profile and the game restarts.
void ChooseRuleset(int item)
{
	const std::vector<RulesetChoice> &choices = RulesetChoicesShown(g_s);
	if (item < 0 || item > static_cast<int>(choices.size())) return;
	const ModRuleset picked = item == 0 ? ModRuleset() : choices[item - 1].ruleset;
	if (OpenRoomHost(g_s)) {
		ChooseRulesetInRoom(picked);
		return;
	}
	if (!SkirmishRoom(g_s)) {
		g_s.createRuleset = picked;
		return;
	}
	if (ModsSameChoice(picked, ModsMountedChoice())) return;
	ModProfile profile = ModsLoadProfile(ModsMountedProfile().name);
	profile.ruleset = picked;
	if (!ModsSaveProfile(profile)) {
		ModUiToast(Tr("Could not save the ruleset in the content profile."));
		return;
	}
	if (ModsSameMount(picked, ModsMountedProfile().ruleset) || ModsSwitchRulesetWithoutRestart(picked)) {
		// The same files stay mounted, or the ruleset is one the game reads again when the match starts: no restart. The room takes
		// the civilizations of the new entry at once.
		ModsMountedChoiceSet(picked);
		CivRoomSetsSet(DefaultCivSets(picked));
		GameRoomCivSetsEdited();
		LogI("room", "rules entry changed without a restart; civilization sets: %s", CivSetsJoin(CivRoomSets()).c_str());
		return;
	}
	ModsSetActiveProfileName(profile.name);
	ModUiAskRestart(Tr("The game will restart with the ruleset you chose.") + RulesetRestartWhy(picked), -1, {RulesetLabel(choices, picked)}, "Ruleset that will be loaded:");
}

std::string &FocusedText()
{
	switch (g_s.focus) {
	case kChatField: return g_s.chatInput;
	case kNameField: return g_s.nameInput;
	case kJoinPassField: return g_s.joinPassInput;
	case kSearchField: return g_s.searchInput;
	case kPickSearchField: return g_s.pickSearch;
	case kRoomNameField: return g_s.roomNameInput;
	case kSetupNameField: return g_s.setupInput;
	case kQuickField: return g_s.quick.text;
	case kTourneyField:
	case kCupNameField:
	case kCupDescriptionField:
	case kCupCodeField:
	case kTeamNameField:
	case kTeamSearchField:
	case kCupTimeField: return TourneyFieldText(g_s.focus);
	case kRankedField: return RankedFieldText();
	case kClanSearchField:
	case kClanFriendField:
	case kClanNameField:
	case kClanTagField:
	case kClanHexField:
	case kClanAboutField: return ClansFieldText(g_s.focus);
	default: return g_s.passInput;
	}
}

int FieldOfAction(int action)
{
	return action == kChatFocus ? kChatField : action == kFieldName ? kNameField : action == kFieldPass ? kPassField
		: action == kFieldJoinPass ? kJoinPassField : action == kFieldSearch ? kSearchField
		: action == kFieldPickSearch ? kPickSearchField : action == kFieldRoomName ? kRoomNameField : action == kFieldTourney ? kTourneyField : action == kFieldCupName ? kCupNameField
		: action == kFieldCupDescription ? kCupDescriptionField : action == kFieldCupCode ? kCupCodeField : action == kFieldRanked ? kRankedField
		: action == kFieldTeamName ? kTeamNameField : action == kFieldTeamSearch ? kTeamSearchField : action == kFieldCupTime ? kCupTimeField
		: action == kFieldClanSearch ? kClanSearchField : action == kFieldClanFriend ? kClanFriendField : action == kFieldClanName ? kClanNameField
		: action == kFieldClanTag ? kClanTagField : action == kFieldClanHex ? kClanHexField : action == kFieldClanAbout ? kClanAboutField : action == kFieldSetupName ? kSetupNameField : action == kFieldQuick ? kQuickField : kNoField;
}

int ActionOfField(int field)
{
	return field == kChatField ? kChatFocus : field == kNameField ? kFieldName : field == kPassField ? kFieldPass
		: field == kJoinPassField ? kFieldJoinPass : field == kSearchField ? kFieldSearch
		: field == kPickSearchField ? kFieldPickSearch : field == kRoomNameField ? kFieldRoomName : field == kTourneyField ? kFieldTourney : field == kCupNameField ? kFieldCupName
		: field == kCupDescriptionField ? kFieldCupDescription : field == kCupCodeField ? kFieldCupCode : field == kRankedField ? kFieldRanked
		: field == kTeamNameField ? kFieldTeamName : field == kTeamSearchField ? kFieldTeamSearch : field == kCupTimeField ? kFieldCupTime
		: field == kClanSearchField ? kFieldClanSearch : field == kClanFriendField ? kFieldClanFriend : field == kClanNameField ? kFieldClanName
		: field == kClanTagField ? kFieldClanTag : field == kClanHexField ? kFieldClanHex : field == kClanAboutField ? kFieldClanAbout : field == kSetupNameField ? kFieldSetupName : field == kQuickField ? kFieldQuick : -1;
}

void FocusField(int field)
{
	g_s.focus = field;
	g_s.tabAction = -1;
	if (field == kClanHexField) {
		// Whole, to type or paste another over it.
		g_s.clans.hex = ClanHexText(ClansColorOf(g_s.clans, g_s.clans.wheel));
		EditSelectAll(g_s.clans.hex, g_s.edit);
		return;
	}
	if (field != kNoField) EditToEnd(FocusedText(), g_s.edit);
}
}

namespace mpui_impl {
namespace {
// Another search shows other rooms: the selection goes back to the first one.
void SearchChanged()
{
	SelectRoom(0);
	g_s.detail.scroll = 0;
	g_s.pages[kPagesRooms] = 0;
}

bool TabSkip(int a)
{
	return a == kNone || a == kSelect || a == kPickRow || a == kTable ||
		a == kGDropClose || a == kEmojiClose || a == kMenuClose;
}
}
}

namespace mpui_impl {
void TabStep(bool back)
{
	FocusItem cur = {g_s.tabAction, g_s.tabArg};
	if (g_s.focus != kNoField) cur = {ActionOfField(g_s.focus), 0};
	const FocusItem next = FocusStep(FocusOrder(g_s.hits, TabSkip), cur, back);
	if (next.action < 0) return;
	g_s.focus = kNoField;
	g_s.tabAction = next.action;
	g_s.tabArg = next.arg;
	if (FieldOfAction(next.action) != kNoField) {
		DoAction(next.action, next.arg);
		g_s.tabAction = next.action;
		g_s.tabArg = 0;
	}
}

void FieldKey(UINT msg, WPARAM wp)
{
	std::string &text = FocusedText();
	const int field = g_s.focus;
	const size_t limit = TourneyOwnsField(field) ? TourneyFieldBytes(field) : field == kSetupNameField ? 48 : ClansOwnField(field) ? ClansFieldBytes(field) : 200;
	if (field == kClanAboutField && ClanWriteKey(msg, wp)) return;
	if (msg == WM_CHAR) {
		const bool typed = EditChar(text, g_s.edit, wp, limit);
		if (typed && g_s.focus == kPickSearchField) g_s.pick.scroll = 0;
		if (typed && g_s.focus == kSearchField) SearchChanged();
		if (typed && field == kQuickField) QuickEdited();
		if (typed && TourneyOwnsField(field)) TourneyFieldEdited(field);
		if (typed && ClansOwnField(field)) ClansFieldEdited(field);
	}
	else if (g_s.focus == kPickSearchField && (wp == VK_UP || wp == VK_DOWN || wp == VK_PRIOR || wp == VK_NEXT)) {
		// The cup's map chooser shares the field: the room selector's list is not on screen.
		if (!TourneyChooserOpen()) PickMove(wp);
	}
	else if (wp == VK_RETURN) {
		if (g_s.focus == kPickSearchField && TourneyChooserOpen()) g_s.focus = kNoField;
		else if (g_s.focus == kPickSearchField) DoAction(kPickOk, 0);
		else if (g_s.focus == kChatField) DoAction(kChatSend, 0);
		else if (g_s.focus == kJoinPassField) DoAction(kPassOk, 0);
		else if (g_s.focus == kSetupNameField) DoAction(kSetupSave, 0);
		else if (TourneyOwnsField(g_s.focus)) TourneyFieldEnter(g_s.focus);
		else if (g_s.focus == kRankedField) RankedFieldEnter();
		else if (ClansOwnField(g_s.focus)) ClansFieldEnter(g_s.focus);
		else if (g_s.focus == kRoomNameField) {
			if (!g_s.roomNameInput.empty() && g_s.roomNameInput != g_s.room.info.name) RenameRoom(g_s.roomNameInput);
			g_s.focus = kNoField;
		}
		else g_s.focus = kNoField;
	}
	else if (wp == VK_ESCAPE) {
		if (g_s.focus == kSetupNameField) DoAction(kSetupCancel, 0);
		else if (g_s.focus == kPickSearchField && !g_s.pickSearch.empty()) {
			g_s.pickSearch.clear();
			g_s.edit = EditState();
		}
		else {
			g_s.focus = kNoField;
		}
	}
	else {
		const int edited = EditKey(text, g_s.edit, wp, limit);
		if (edited == 2 && g_s.focus == kPickSearchField) g_s.pick.scroll = 0;
		if (edited == 2 && g_s.focus == kSearchField) SearchChanged();
		if (edited == 2 && field == kQuickField) QuickEdited();
		if (edited == 2 && TourneyOwnsField(field)) TourneyFieldEdited(field);
		if (edited == 2 && ClansOwnField(field)) ClansFieldEdited(field);
	}
}

void BackToRoom()
{
	if (!RoomAway(g_s)) return;
	g_s.roomAway = false;
	g_s.roomReturnAt = GetTickCount();
	g_s.dropOpen = false;
	g_s.view = kViewList;
	g_s.open = true;
	g_closeScreens = true;
	RoomHoldReturn();
}

void OpenMpMenu(bool checkRecover)
{
	g_s.open = true;
	g_s.lan = false;
	VnetSetLanTarget(0);
	g_s.skirmishCivs = false;
	g_s.view = kViewList;
	g_s.mods = ModsList();
	g_s.profiles = ModsProfileNames();
	g_s.createProfile = ModsOwnProfileName();
	g_s.createRuleset = ModsMountedChoice();
	g_s.createProfileInfo = ProfileSummaryFor(g_s.createProfile), g_s.createModsList = ListState();
	g_s.saves = ListSaves();
	g_s.createSave = -1;
	g_s.createSpec = std::max(0, std::min(5, GameRoomLoadSetting("Spectators", g_s.createSpec)));
	if (checkRecover) CheckRecover();
	else LoadRecover();
	g_s.ownKey = SteamOwnGameplayKey();
	g_s.lastRefresh = 0;
	LogI("lobby", "new menu open");
}
}

void MpUiOpenSection(MpSection section)
{
	g_openSection = static_cast<int>(section);
}
