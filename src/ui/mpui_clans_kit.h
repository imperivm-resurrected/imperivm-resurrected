// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#define NOMINMAX
#include <windows.h>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "ui/keycaps.h"
#include "ui/mpui_clans.h"
#include "ui/mpui_internal.h"

// What the painters of the Clans tab share.
namespace mpui_impl {
namespace clans_kit {

const int kGap = 20, kBarH = 44;
const UINT kLeft = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, kMiddle = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS,
		   kRight = DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;

uint64_t IdOf(const std::string &steamId);
std::string Dash(int won, int lost);
// "8 410": thousands apart, as the numbers of a ladder read best.
std::string Thousands(int v);
// The mark of a member's role, which tells its name under the mouse.
void PaintRole(Painter &p, const State &st, int x, int y, int size, ClanRole role);
void Click(Painter &p, const State &st, int x, int y, int w, int h, const std::string &label, int arg, bool enabled = true, bool strong = false);
void Quiet(Painter &p, const State &st, int x, int y, int w, int h, const std::string &label, int arg, bool enabled = true);
// A link in capitals, centred.
void Link(Painter &p, const State &st, int x, int y, int w, int h, const std::string &label, int arg);
int LabelWidth(Painter &p, const std::string &label, int minW, int pad = 32);
// The clan's name in the big type, smaller when it does not fit.
void BigName(Painter &p, int x, int y, int w, int h, const std::string &name, int size, UINT fmt = kLeft, COLORREF ink = pal::text);
void Empty(Painter &p, int x, int y, int w, int h, const char *text);
// Nothing read and nothing being read: why, and a button to ask again.
void Failed(Painter &p, const State &st, int x, int y, int w, int h, const char *text);
void BackButton(Painter &p, const State &st, int x, int y, const std::string &label, int arg);
// The pieces of a line, with a dot between them: the last ones go when they do not fit, and then it is false.
bool PaintPiecesLine(Painter &p, int x, int y, int w, int h, const std::vector<std::string> &pieces, COLORREF c = pal::caption);
// The same in the middle, as many as fit.
void PaintPiecesMiddle(Painter &p, int x, int y, int w, int h, const std::vector<std::string> &pieces, COLORREF c = pal::caption);
const char *SizeText(int size);
// "2 h", "3 days": how long ago, short.
std::string Ago(int64_t at);
// What the player can do about a clan that is not theirs, in the button's words; `arg` is -1 when there is nothing to press.
struct Offer {
	std::string label;
	int arg = -1;
	bool strong = false;
};
Offer OfferOf(const ClansView &v, const ClanRow &row);
// The ink of a place: gold, silver and bronze, as in the tournaments.
COLORREF PlaceInk(int place);
// The player runs a clan and this is another one: it can be challenged, or it says why not.
bool ChallengeOffered(const ClansView &v, const ClanRow &rival);
// Why the two clans cannot have a challenge now (one of them is too few, or they have one already), empty when they can.
std::string ChallengeBar(const ClansView &v, const ClanRow &rival);
// The most players a side the two clans can put in a challenge, 0 when there can be none.
int ChallengeSize(const ClansView &v, const ClanRow &rival);

// The player's clan: before the server has told of it, what is known from beside their name.
ClanMark OwnClan(const ClansView &v);
// Nothing is known yet: neither a clan nor the lack of one is shown, which the answer would change a moment later.
bool OwnClanUnknown(const ClansView &v);

const int kClanStatH = 66;
// Its place, its Glory, its battles and its provinces, in two rows of two from `y`.
void PaintClanStats(Painter &p, const State &st, const ClanRow &r, int x, int y, int w);
// "1 840 / 2 500" over a bar, or a full bar when there is no more to climb; returns its height, 0 for a clan without a level.
int PaintClanLevel(Painter &p, const State &st, const ClanPage &page, int x, int y, int w);
// The level in large, how far the next one is and what it gives; and under it what every level gives.
const int kLevelStripH = 104;
int PaintLevelStrip(Painter &p, const State &st, const ClanPage &page, int x, int y, int w);
void PaintLevels(Painter &p, const State &st, const ClanPage &page, int x, int y, int w, int h);
// What an errand asks, "Win 10 league or cup games with Carthage", and its picture.
std::string ErrandAsked(const ClanErrand &e);
const char *ErrandArt(const ClanErrand &e);
// The heading of a part of a card, 50 tall with its line; what is at its right.
void Heading(Painter &p, int x, int y, int w, const std::string &text, const std::string &right = std::string());
// An icon of a bar of tools, 38 tall, with its name and its keys under the mouse.
void PaintIcon(Painter &p, const State &st, int x, int y, int w, const std::vector<Stroke> &strokes, const std::string &label, ControlKey keys, int arg, bool enabled = true, bool on = false);
const std::vector<Stroke> &TurnBackStrokes(bool forward);
// Choices side by side, one lit.
void Choices(Painter &p, const State &st, int x, int y, int w, const std::vector<std::pair<std::string, int>> &options, int on);

}

// Beside the ladder (mpui_paint_clan_side.cpp): the player's clan, its errands and the war, or how to have a clan.
void PaintClanSide(Painter &p, const State &st, int x, int y, int w, int h);
// The page of a clan under the bar of the tab (mpui_paint_clan_page.cpp), and the war (mpui_paint_clan_war.cpp).
void PaintClanPage(Painter &p, const State &st, int x, int y, int w, int h);
// The front page being written, between the clan and the pictures to put in it.
void PaintClanWriting(Painter &p, const State &st, int x, int y, int w, int h);
void PaintClanDraftEmojis(Painter &p, const State &st);
// Its colours or its pictures.
void PaintClanDraftPanel(Painter &p, const State &st);
void PaintClanWar(Painter &p, const State &st, int x, int y, int w, int h);
// The rules of the war in a column, each with its symbol, spread over `tall` when it is more than they need; returns their height.
int PaintWarRules(Painter &p, int x, int y, int w, int tall);
// No campaign yet: the war shows its rules, with the button of "How it works" under them.
bool ClanWarRulesShown(const ClansScreen &c);
void PaintAttackDialog(Painter &p, const State &st);
void PaintLinkDialog(Painter &p, const State &st);
void PaintDropDialog(Painter &p, const State &st);
}
