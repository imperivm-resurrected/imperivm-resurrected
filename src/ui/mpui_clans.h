// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#define NOMINMAX
#include <windows.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/clanlife.h"
#include "core/clans.h"
#include "core/tablelayout.h"
#include "net/leagueclient_clans.h"
#include "ui/textedit.h"

namespace ui {
struct Painter;
struct Hit;
}

// The Clans tab of the multiplayer: the ladder, a clan's page and the editor of an emblem (mpui_paint_clans.cpp, mpui_paint_clan_editor.cpp).
namespace mpui_impl {
struct State;

// What a click on it does, as the argument of kClanAct: one of these and, over it, the clan, the row or the piece it is about.
enum ClanClick {
	kClShow, kClMine, kClLadder, kClOpen, kClRetry, kClSearchClear,
	kClJoin, kClUnask, kClAccept, kClDecline, kClFound, kClEdit,
	kClInviteOpen, kClInvite, kClAskYes, kClAskNo, kClPlayer, kClMember,
	// The dialogs: of a member, one that asks first (its button is kClDo), a report and a challenge.
	kClRole, kClHandOver, kClRemove, kClLeave, kClDisband, kClReport, kClReason, kClChallenge, kClSize, kClBest, kClDo, kClClose,
	kClBattleYes, kClBattleNo,
	// One of a clan's last battles, by its number in the league.
	kClBattle,
	// The editor.
	kClSymbol, kClShape, kClField, kClInk, kClFree, kClWheel, kClStrip, kClWheelClose, kClLayer, kClAdd, kClFlip, kClCentre, kClCopy, kClUp, kClDown,
	kClDrop, kClUndo, kClRedo, kClRandom, kClStage, kClHandle, kClWideBar, kClHighBar, kClTurnBar, kClOpacityBar, kClGroup, kClMirror, kClShadow, kClCut,
	kClJoinMode, kClHalf, kClSave, kClCancel,
	kClGuide, kClCard,
	// The page of a clan: its tabs, its text to read or to write with the tools of that, and a link of it.
	kClTab, kClText, kClWrite, kClTool, kClWriteEmojis, kClEditDrop, kClDiscord, kClLinkOpen, kClLinkCopy,
	// A prize of the clan's levels, to wear or to try on.
	kClPrize,
	// The war: the map, a province of it, taking it or attacking it, the hours offered, a month of the past, and the hour of an attack.
	kClWar, kClProvince, kClClaim, kClAttack, kClAttackDay, kClAttackHour, kClAttackDo, kClPast, kClPick, kClCede, kClGoing, kClNotGoing, kClReady, kClUnready, kClDefence, kClWarMods,
	// The errands of the player's clan, from beside the ladder.
	kClErrands,
	// The page being written: its panels of colours and of pictures, a pick of each, and a page to begin with.
	kClWriteColours, kClWritePictures, kClWriteClose, kClHue, kClPicture, kClTemplate,
};
static_assert(kClTemplate < 256, "a click has the low 8 bits of its argument");
constexpr int ClanArg(int click, int value = 0) { return value << 8 | click; }

enum ClanDialog { kClanNoDialog, kClanInviteDialog, kClanMemberDialog, kClanAskDialog, kClanReportDialog, kClanChallengeDialog, kClanLinkDialog, kClanDropDialog, kClanAttackDialog };
// What the middle of a clan's page shows.
enum ClanTab { kTabFront, kTabMembers, kTabBattles, kTabErrands, kTabLevels, kTabHistory };
// Who asked for the mods of a clan's battle to be made ready (ui/leaguemodsprep.h).
constexpr const char *kClanWarModsOwner = "clanwar";
// After the prizes of the levels, the frame of the war.
constexpr int kClanWarPrize = kClanPrizes + 1;
// The buttons over the page being written.
enum ClanTool { kClanTitle, kClanSubtitle, kClanBold, kClanItalic, kClanUnder, kClanStruck, kClanList, kClanNumbers, kClanQuote, kClanCentre, kClanRule, kClanLink, kClanUndoText, kClanRedoText, kClanTools };
// What is open over it, under its button.
enum class ClanPanel { None, Emojis, Colours, Pictures };
// The pages to begin with.
constexpr int kClanTemplates = 4;

// The front page being written.
struct ClanDraft {
	std::string text;
	struct Step {
		std::string text;
		ui::EditState edit;
	};
	std::vector<Step> undo, redo;
	// When a letter was last typed: those of a run are one step to undo.
	DWORD typedAt = 0;
	// Frames until the caret is brought into view.
	int reveal = 0;
	ClanPanel panel = ClanPanel::None;
};
// Which colour a swatch gives: the chosen symbol's, the two of the field and the rim's.
enum ClanColor { kClanInk, kClanA, kClanB, kClanRim, kClanColors };

struct ClansScreen {
	std::shared_ptr<const ClansView> view;
	// The ladder, which the tab opens in, or the player's clan; and the clan whose page is open over either, 0 for none.
	bool ladder = true;
	int page = 0;
	// The clan looked at over a room.
	ClanMark card;
	// Its tab; -1 for the one that suits it: the text, or the members of a clan that wrote none.
	int tab = -1;
	// The prize of its levels tried on, 0 for none: only this player sees it.
	int trying = 0;
	ClanDraft draft;
	// What is chosen of the text being read, of which clan and what it said then, and the link the player is asked about.
	ui::EditState read;
	int readOf = 0;
	std::string readText, link;
	// The war is on show, with the province chosen on its map (-1 for none) and the month of the past looked at (0 for the one being fought).
	bool war = false;
	int province = -1;
	int64_t past = 0;
	// Which of the three hours of an attack is being changed.
	int hour = 0;
	// "How it works" over any of them.
	bool guide = false;
	std::string search;
	DWORD searchAt = 0;
	int dialog = kClanNoDialog;
	// What the dialog is about: the player, and what its button asks of the server.
	std::string who, whoName, friendSearch;
	ClanRole whoRole = ClanRole::None;
	ClanAsk ask;
	// The editor: of a new clan or of the player's.
	bool editing = false, founding = false;
	// The half on show is the front page and not the emblem and the details, and the page is still to be saved after them.
	bool front = false, saving = false;
	bool Writing() const { return editing && front; }
	ClanEditor ed;
	std::string name, tag;
	ClanJoin join = ClanJoin::Request;
	// The hour its defence begins at (ClanMine::defence).
	int defence = -1;
	// The colour whose wheel is open, -1 for none, and where its swatch was.
	int wheel = -1;
	RECT wheelAt = {};
	// Its colour as it is being typed.
	std::string hex;
	// The pieces on show: a ClanGroup.
	int group = 0;
	// What the mouse holds (kClStage, kClHandle, a bar, kClWheel or kClStrip, -1 for nothing), from where, the layer as it was, and whether it
	// moved yet.
	int drag = -1, handle = 0;
	RECT dragRect = {};
	POINT dragFrom = {};
	ClanLayer dragLayer;
	bool dragMoved = false;
	DWORD wheelTick = 0;
	uint32_t seed = 0;
};

// Under g_lock.
void ClansAction(int arg);
// Before each frame: what the server says, the search once it rests, and the dialogs whose change was answered.
void ClansFrame();
// "Back" within the tab; false when it is on its first screen.
bool ClansBack();
bool ClansOwnField(int field);
std::string &ClansFieldText(int field);
void ClansFieldEdited(int field);
void ClansFieldEnter(int field);
bool ClansKey(WPARAM key, bool ctrl);
// The mouse in the editor and on a clan's text. ClansMouseDown is told of the hit pressed, in pixels, and has the keyboard where it goes.
bool ClansMouseDown(const ui::Hit &hit, POINT at, bool twice);
void ClansMouseMove(POINT at);
void ClansMouseUp();
bool ClansWheel(POINT at, int delta, bool turn, const std::vector<ui::Hit> &hits);
void ClansGameThreadTick();
// Opens the tab on a clan's page (0: on the player's).
void ClansOpen(int id);

// Asks a player into the clan of whoever is playing.
void ClansInvite(uint64_t id, const std::string &name);

size_t ClansFieldBytes(int field);
// Whether the field with the keyboard keeps it when this is pressed.
bool ClansKeepsField(int arg);
// What is open over the page being written, and whether it is the emojis.
ClanPanel ClansPanel(const State &st);
bool ClansEmojis(const State &st);

// The clan the page on screen shows: the player's own as it is now, or the one read; not present until it is.
const ClanPage &ClansPageShown(const ClansScreen &c);
// A clan as it is known on screen; its id alone when it is not.
ClanRow ClansRowOf(const ClansScreen &c, int id);
int ClansTabShown(const ClansScreen &c);
// Whether a clan wears the prize of a level, or that of the war.
bool ClanWears(const ClanRow &r, int level);
// The player's clan with what is being tried on; any other as it is.
ClanRow ClanTrying(const State &st, const ClanRow &r);
// Whether the editor has something the clan is not yet: the emblem and the details, or the front page.
bool ClansDataChanged(const ClansScreen &c);
bool ClansFrontChanged(const ClansScreen &c);
bool ClansDataGood(const ClansScreen &c);
uint32_t ClansColorOf(const ClansScreen &c, int which);
// Where a size is on its bar, 0 to 1: the small ones, where one more shows, have more of it.
double ClanSizePart(int size);

void PaintClans(ui::Painter &p, const State &st);
// The ladder's pages, with those that fit in each (State::pages, kPagesClans).
TablePages ClanLadderPagesFor(const State &st);
// The clan of ClansScreen::card over the room, to look at (State::setupDialog, kSetupOpenClan).
void PaintClanCardDialog(ui::Painter &p, const State &st);
void PaintClanEditor(ui::Painter &p, const State &st);
}
