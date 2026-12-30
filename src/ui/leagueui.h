// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>

#include "core/clanemblem.h"
#include "core/clans.h"
#include "core/league.h"
#include "ui/coverart.h"
#include "ui/uikit.h"

// The league next to names and on the screens: a player's badge to the right of their name (the patron's laurel stays on the left,
// and the name keeps its colour), the big emblems and the card to link the account.

constexpr int kLeagueBadgeSize = 20, kLeagueBadgeGap = 6;

// The badge in a square of `size`. It is a pixel drawing, so it is drawn at the whole scale nearest the screen's and centred.
void DrawLeagueBadge(ui::Painter &p, int x, int y, int size, const LeagueBadge &badge);
// How many phalerae of its metal the player holds, on the corner of a trophy worn, when two or more.
void DrawLeagueBadgeCount(ui::Painter &p, int x, int y, int size, const LeagueBadge &badge);
// The emblem of a rank drawn from its shapes, for 48 px and up; None is the unranked outline with its question mark. `alpha` (0-255)
// fades it, for the result's animation.
void DrawLeagueEmblem(ui::Painter &p, int x, int y, int size, LeagueTier tier, int alpha = 255);
// A colour laid over what is there at `alpha` (0-255): glows, flashes and the faint part of a bar.
void PaintTint(ui::Painter &p, int x, int y, int w, int h, COLORREF c, int alpha);
// A ring `width` thick around (cx, cy) that runs clockwise from the top over `fraction` of the turn.
void PaintArc(ui::Painter &p, int cx, int cy, int radius, int width, COLORREF c, float fraction);
// The rays behind a new rank's emblem, `radius` long, at `alpha`.
void PaintRays(ui::Painter &p, int cx, int cy, int radius, COLORREF c, int alpha);
// A tournament's phalera in a square of `size`: the plain one up to 47 px, the champion's one with rivets from 48.
void DrawLeaguePhalera(ui::Painter &p, int x, int y, int size, LeagueMetal metal);
COLORREF LeagueMetalInk(LeagueMetal metal);
// What a badge takes after a name, gap included; 0 without one. Take it off the name's box before drawing the name.
int LeagueBadgeRoom(const LeagueBadge &badge);
// The badge 6 px after a name drawn in the box (nameX, y, nameW, h) with the painter's current font, centred on the box's height,
// with its tooltip under the mouse. With the player's SteamID, and while a screen takes the clicks on badges, a click on it opens
// their row in the leaderboard.
void DrawBadgeAfterName(ui::Painter &p, int nameX, int y, int nameW, int h, const std::string &name, const LeagueBadge &badge, int mx, int my,
	uint64_t id = 0);
// A clan's emblem `h` tall (and h * 100 / 120 wide) from its code, kept once drawn; and one being edited, drawn each time (`quick`
// while something of it is held).
int ClanEmblemWidth(int h);
void DrawClanEmblem(ui::Painter &p, int x, int y, int h, const std::string &code);
void DrawClanEmblem(ui::Painter &p, int x, int y, int h, const ClanEmblem &emblem, bool quick);
// The emblem in the frame its clan earned, with its level on the plate at its foot: `h` is the whole of it, of which the emblem is two
// thirds. Without a frame only the emblem, in the same place.
int ClanFramedWidth(int h);
void DrawClanFramed(ui::Painter &p, int x, int y, int h, const std::string &code, ClanFrame frame, int level);
// The colours of an emblem behind it, fading downwards into the card.
void DrawClanBanner(ui::Painter &p, int x, int y, int w, int h, const std::string &code);
// What a clan wears: its emblem in the metal of its symbols, the colour of its name, and what goes behind them in the same way: the
// landscape of its card, dark towards the right when something is written beside the emblem, or else the colours of the emblem.
std::string ClanDressed(const ClanRow &r);
COLORREF ClanInkOf(int level);
Landscape ClanLandscape(int level);
void DrawClanBehind(ui::Painter &p, int x, int y, int w, int h, const ClanRow &r, bool beside = false);
// Frees what the last one keeps, once the editor is closed.
void DropEditedEmblem();
// A light around (cx, cy) for an emblem to stand out of a dark card.
void DrawClanGlow(ui::Painter &p, int cx, int cy, int r);
// One symbol of the emblems alone in a box `size` wide, over something of the colour `under` (0xRRGGBB both).
void DrawClanSymbol(ui::Painter &p, int x, int y, int size, int symbol, uint32_t ink, uint32_t under);
// The same by the symbol's name; nothing when there is none.
void DrawClanSymbol(ui::Painter &p, int x, int y, int size, const char *symbol, uint32_t ink, uint32_t under);
// The crown of who leads a clan or the helmet of an officer, in a box `size` wide; nothing for the rest.
void DrawClanRole(ui::Painter &p, int x, int y, int size, ClanRole role);
const char *ClanRoleName(ClanRole role);
// The clan of a player before their name, in a box w x h for both: the emblem and, where they show it, "[TAG]"; or the emblem alone where
// the name would be cut for them, or nothing in a very narrow box. `need` is what the name and its badge take. Returns the room it takes, gap included, which
// ClanTagRoom tells beforehand. Under the mouse it shows the emblem large and the clan's name.
int ClanTagRoom(ui::Painter &p, int w, int h, const ClanMark &clan, int need);
// The patron's laurel between the clan and the name, in a row `h` tall: it looks as large as the emblem, and leaves a gap after it.
int NameLaurelSize(int h);
constexpr int kNameLaurelGap = 4;
int DrawClanTag(ui::Painter &p, int x, int y, int w, int h, const ClanMark &clan, int need, int mx, int my);
// While `action` is not -1, a click on a clan before a name is that action, with `click` and the clan's id 8 bits above it.
void ClanTagClicks(int action, int click = 0);
// The tooltip of a badge drawn anywhere else in a square of `size`, when the mouse is over it.
void HoverLeagueBadge(ui::Painter &p, int x, int y, int size, const LeagueBadge &badge, int mx, int my);
// The same tooltip under a player's name in the box given, when the mouse is over it: their rank and their Glory in each queue.
void HoverPlayerRank(ui::Painter &p, int x, int y, int w, int h, uint64_t id, const std::string &name, int mx, int my);
// The tooltip of the badge under the mouse, drawn after everything else.
void PaintLeagueBadgeTip(ui::Painter &p, int screenW, int screenH);
// The clicks on the badges of a frame: between Begin and End, every badge drawn with a SteamID takes a click with `action` and an
// argument from `firstArg` (at most `count` of them), and its tooltip says what the click does (`hint`, for Tr()); LeagueBadgeClickedId
// gives the player of an argument of the last frame.
void LeagueBadgeClicksBegin(int action, int firstArg, int count, const char *hint = "Click: see their row in the leaderboard");
void LeagueBadgeClicksEnd();
uint64_t LeagueBadgeClickedId(int arg);
// "Centurion II", translated.
std::string LeagueRankLabel(LeagueTier tier, int division);
// A map type or size of the league by its id ("mountain_passes" -> "Montañoso"), translated; an id it doesn't know, as words.
std::string LeagueMapText(const std::string &id);
COLORREF LeagueTierInk(LeagueTier tier);

// The Steam logo in a square of `size`, in `ink`: what is cut out of the disc shows what is behind.
void DrawSteamMark(ui::Painter &p, int x, int y, int size, COLORREF ink);
// A button with the Steam mark before its label, for linking the account.
void PaintSteamButton(ui::Painter &p, int x, int y, int w, int h, const std::string &label, int action, int arg, int mx, int my, bool enabled,
	bool strong);

// The actions of the screen that shows the account card. With `badge`, the linked account also offers the badge next to the name;
// its argument is the position in LeagueBadgeChoices.
struct LeagueLinkActions {
	int start = 0, open = 0, cancel = 0, unlink = 0, badge = 0;
};
// The badge next to the name, picked among the player's own (the choice at `index` of LeagueBadgeChoices).
void LeagueChooseBadgeAt(int index);
// The box of a row of choices in the 18 from x, ticked on the chosen one.
void PaintChoiceBox(ui::Painter &p, int x, int y, int h, bool chosen, bool hot);
// The league account from (x, y), `w` wide: what linking is for and the button; while it waits, the Steam sign-in that opened (with
// the code for the website as the way out) or, from a server without it, the code and the website's address; or the linked
// account with its Steam picture and rank. Returns how tall it came out.
int PaintLeagueAccount(ui::Painter &p, int x, int y, int w, const LeagueLinkActions &actions, int mx, int my);
