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

#include "core/clans.h"
#include "net/leagueclient_clans.h"

namespace ui {
struct Painter;
struct Hit;
}

// The Clans tab of the multiplayer: the ladder, a clan's page and the editor of an emblem (mpui_paint_clans.cpp, mpui_paint_clan_editor.cpp).
namespace mpui_impl {
struct State;

// What a click on it does, as the argument of kClanAct: one of these and, over it, the clan, the row or the piece it is about.
enum ClanClick {
	kClShow, kClMine, kClLadder, kClOpen, kClMore, kClRetry, kClSearchClear,
	kClJoin, kClUnask, kClAccept, kClDecline, kClFound, kClEdit,
	kClInviteOpen, kClInvite, kClAskYes, kClAskNo, kClPlayer, kClMember,
	// The dialogs: of a member, one that asks first (its button is kClDo), a report and a challenge.
	kClRole, kClHandOver, kClRemove, kClLeave, kClDisband, kClReport, kClReason, kClChallenge, kClSize, kClBest, kClDo, kClClose,
	kClBattleYes, kClBattleNo,
	// The editor.
	kClSymbol, kClShape, kClField, kClInk, kClFree, kClWheel, kClStrip, kClWheelClose, kClLayer, kClAdd, kClFlip, kClCentre, kClCopy, kClUp, kClDown,
	kClDrop, kClUndo, kClRedo, kClRandom, kClStage, kClHandle, kClWideBar, kClHighBar, kClTurnBar, kClOpacityBar, kClGroup, kClMirror, kClShadow, kClCut,
	kClJoinMode, kClSave, kClCancel,
	kClGuide, kClCard,
};
constexpr int ClanArg(int click, int value = 0) { return value << 8 | click; }

enum ClanDialog { kClanNoDialog, kClanInviteDialog, kClanMemberDialog, kClanAskDialog, kClanReportDialog, kClanChallengeDialog };
// Which colour a swatch gives: the chosen symbol's, the two of the field and the rim's.
enum ClanColor { kClanInk, kClanA, kClanB, kClanRim, kClanColors };

struct ClansScreen {
	std::shared_ptr<const ClansView> view;
	// The ladder, which the tab opens in, or the player's clan; and the clan whose page is open over either, 0 for none.
	bool ladder = true;
	int page = 0;
	// The clan looked at over a room.
	ClanMark card;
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
	ClanEditor ed;
	std::string name, tag;
	ClanJoin join = ClanJoin::Request;
	// The colour whose wheel is open, -1 for none, and where its swatch was.
	int wheel = -1;
	RECT wheelAt = {};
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
// The mouse in the editor. ClansMouseDown is told of the hit pressed, in pixels.
bool ClansMouseDown(const ui::Hit &hit, POINT at);
void ClansMouseMove(POINT at);
void ClansMouseUp();
bool ClansWheel(POINT at, int delta, bool turn, const std::vector<ui::Hit> &hits);
void ClansGameThreadTick();
// Opens the tab on a clan's page (0: on the player's).
void ClansOpen(int id);

// The clan the page on screen shows: the player's own as it is now, or the one read; not present until it is.
const ClanPage &ClansPageShown(const ClansScreen &c);
uint32_t ClansColorOf(const ClansScreen &c, int which);
// Where a size is on its bar, 0 to 1: the small ones, where one more shows, have more of it.
double ClanSizePart(int size);

void PaintClans(ui::Painter &p, const State &st);
// The clan of ClansScreen::card over the room, to look at (State::setupDialog, kSetupOpenClan).
void PaintClanCardDialog(ui::Painter &p, const State &st);
void PaintClanEditor(ui::Painter &p, const State &st);
}
