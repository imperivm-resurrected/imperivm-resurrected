// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include "ui/profileui_view.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <initializer_list>
#include <utility>
#include <vector>

#include "i18n/tr.h"
#include "core/leagueranked.h"
#include "core/leagueseasons.h"
#include "net/leagueclient.h"
#include "ui/emptystate.h"
#include "ui/fullscreen.h"
#include "ui/gameart.h"
#include "ui/hovertip.h"
#include "ui/leaguemastery.h"
#include "ui/leaguerewards.h"
#include "ui/leagueui.h"
#include "ui/loading.h"
#include "ui/pager.h"
#include "ui/patronui.h"
#include "ui/scrollpane.h"
#include "ui/tableview.h"
#include "ui/widgets.h"

using namespace ui;

namespace profileui {
namespace {

constexpr int kListW = 340, kListHead = 56, kListHint = 48, kRowH = 64, kRowGap = 8;
constexpr int kIdentityH = 128, kAvatar = 96, kTileGap = 12;
constexpr int kCardPad = 20, kCardHead = 48, kGap = 16;
constexpr int kSegH = 28, kSegPad = 10;

const COLORREF kWonColor = RGB(126, 170, 92);
const COLORREF &kLostColor = pal::redText, &kAbandonedColor = pal::disabled, &kMuted = pal::caption;
const COLORREF &kRowBody = pal::panel, &kRowHot = pal::hairline;
const char kDash[] = "\xE2\x80\x94";

struct Box {
	int x = 0, y = 0, w = 0, h = 0;
};

struct Area {
	int x = 0, w = 0;
	bool wide = false;
};

// Where the parts of the screen go, in the units of ScreenView: the content runs from under the header to the bottom margin.
struct Frame {
	ScreenLayout head;
	int top = 0, bottom = 0, rows = 1, tileH = 88, tilesY = 0, lowerY = 0;
};

Frame FrameOf(const View &v)
{
	Frame f;
	f.head = ScreenLayoutFor(v.screenW, v.screenH, false);
	f.top = f.head.top;
	f.bottom = v.screenH - f.head.margin;
	f.rows = std::max(1, (f.bottom - kListHint - f.top - kListHead + kRowGap) / (kRowH + kRowGap));
	f.tileH = f.head.roomy ? 104 : 88;
	f.tilesY = f.top + kIdentityH + kGap;
	f.lowerY = f.tilesY + f.tileH + kGap;
	return f;
}

COLORREF Mix(COLORREF a, COLORREF b, float t)
{
	auto ch = [t](int x, int y) { return static_cast<BYTE>(x + (y - x) * t + 0.5f); };
	return RGB(ch(GetRValue(a), GetRValue(b)), ch(GetGValue(a), GetGValue(b)), ch(GetBValue(a), GetBValue(b)));
}

// From dull bronze for the lowest rank through silver and gold to crimson and a regal purple for the highest, spread over
// however many ranks the game's constants define.
COLORREF RankColor(int rank, int count)
{
	static const COLORREF stops[] = {RGB(164, 108, 64), RGB(206, 140, 70), RGB(184, 198, 222), RGB(244, 196, 80), RGB(230, 90, 80), RGB(196, 128, 244)};
	constexpr int last = sizeof(stops) / sizeof(stops[0]) - 1;
	if (rank < 0 || count <= 0) return pal::redText;
	const float t = count > 1 ? std::min(1.0f, static_cast<float>(rank) / (count - 1)) * last : 0.0f;
	const int i = std::min(last - 1, static_cast<int>(t));
	return Mix(stops[i], stops[i + 1], t - i);
}

void PaintRankBar(Painter &p, int x, int y, int w, int h, float fraction, COLORREF c)
{
	p.Fill(x, y, w, h, pal::bg);
	const int filled = static_cast<int>(w * std::max(0.0f, std::min(1.0f, fraction)));
	if (filled > 0) p.Fill(x, y, filled, h, Mix(c, RGB(255, 255, 255), 0.2f));
}

Area DetailArea(const View &v)
{
	const int m = FrameOf(v).head.margin;
	if (ShowsList(v)) return {m + kListW + 24, v.screenW - 2 * m - kListW - 24, false};
	return {m, v.screenW - 2 * m, true};
}

int RawWidth(Painter &p, const std::string &t)
{
	p.raw = true;
	const int w = p.TextWidth(t);
	p.raw = false;
	return w;
}

std::string Grouped(uint64_t n)
{
	std::string s = std::to_string(n);
	// A no-break space: neither a comma nor a dot reads as a decimal point in any of the three languages.
	for (int i = static_cast<int>(s.size()) - 3; i > 0; i -= 3) s.insert(i, "\xC2\xA0");
	return s;
}

std::string Percent(int value) { return std::to_string(value) + "\xC2\xA0%"; }

std::string Initials(const std::string &name)
{
	const std::wstring w = W(name);
	std::wstring out;
	bool start = true;
	for (wchar_t c : w) {
		if (c == L' ' || c == L'_' || c == L'-' || c == L'.') {
			start = true;
			continue;
		}
		if (start && out.size() < 2) out += c;
		start = false;
	}
	if (out.empty()) return "?";
	if (out.size() == 1 && w.size() > 1 && w[1] != L' ') out += w[1];
	CharUpperBuffW(&out[0], static_cast<DWORD>(out.size()));
	const int n = WideCharToMultiByte(CP_UTF8, 0, out.c_str(), static_cast<int>(out.size()), nullptr, 0, nullptr, nullptr);
	std::string s(n > 0 ? n : 0, '\0');
	if (n > 0) WideCharToMultiByte(CP_UTF8, 0, out.c_str(), static_cast<int>(out.size()), &s[0], n, nullptr, nullptr);
	return s;
}

std::string GamesText(int games)
{
	if (games == 0) return Tr("No games yet");
	return games == 1 ? Tr("1 game") : TrFmt("%s games", {Grouped(games)});
}

std::string Duration(uint32_t ms)
{
	const uint32_t minutes = ms / 60000;
	char buf[32];
	if (minutes == 0) return "<1 min";
	if (minutes < 60) sprintf_s(buf, "%u min", minutes);
	else sprintf_s(buf, "%u h %02u", minutes / 60, minutes % 60);
	return buf;
}

std::string GamesAndWins(int games, int wins)
{
	if (!games) return kDash;
	return TrFmt("%s \xC2\xB7 %s won", {Grouped(games), Percent(PercentOf(wins, games))});
}

void PaintMonogram(Painter &p, int x, int y, int size, const std::string &name, bool strong)
{
	p.Fill(x, y, size, size, strong ? pal::selected : pal::raised);
	p.Frame(x, y, size, size, strong ? pal::redText : pal::caption);
	p.Font(size >= 60 ? 5 : 1);
	TextAsIs(p, x, y, size, size, Initials(name), strong ? pal::text : pal::redText, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

void PaintListRow(Painter &p, const Card &c, int rankCount, int index, bool selected, int x, int y, int w, int mx, int my)
{
	const bool hot = !selected && p.Hover(x, y, w, kRowH, mx, my);
	if (selected) {
		p.Fill(x, y, w, kRowH, pal::selected);
		p.Fill(x, y, 3, kRowH, pal::red);
	}
	else {
		p.Fill(x, y, w, kRowH, hot ? kRowHot : kRowBody);
		p.Frame(x, y, w, kRowH, pal::hairline);
	}
	PaintMonogram(p, x + 12, y + 10, 44, c.name, selected);
	const int tx = x + 68;
	int nameW = w - 80;
	if (c.active) {
		p.Font(3);
		const int bw = p.TextWidth("In use") + 14;
		PaintBadge(p, x + w - bw - 10, y + 11, bw, 21, "In use", pal::hairline, pal::redText);
		nameW -= bw + 8;
	}
	p.Font(1);
	TextAsIs(p, tx, y + 9, nameW, 25, c.name, pal::text);
	p.Font(3);
	const std::string games = GamesText(c.summary.games);
	const COLORREF dim = pal::textDim;
	if (c.rankName.empty() || !c.readable) {
		TextAsIs(p, tx, y + 35, w - 80, 21, games, dim);
	}
	else {
		const int rankW = std::min(w - 80, RawWidth(p, c.rankName));
		TextAsIs(p, tx, y + 35, rankW, 21, c.rankName, RankColor(c.summary.rank, rankCount));
		TextAsIs(p, tx + rankW, y + 35, w - 80 - rankW, 21, "  \xC2\xB7  " + games, dim);
	}
	p.AddHit(x, y, w, kRowH, kActPick, index);
}

void PaintList(Painter &p, const View &v, const Frame &f)
{
	const int cardX = f.head.margin, x = cardX + 14, w = kListW - 28, rowsTop = f.top + kListHead, rows = f.rows;
	PaintGlassCard(p, cardX, f.top, kListW, f.bottom - f.top);
	p.Font(4);
	p.Text(x, f.top + 18, w, 22, "Players", pal::redText);
	p.Font(3);
	TextAsIs(p, x, f.top + 18, w, 22, std::to_string(v.cards.size()), pal::textDim, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
	const int count = static_cast<int>(v.cards.size());
	const int maxScroll = std::max(0, count - rows);
	const int scroll = std::max(0, std::min(v.scroll, maxScroll));
	const int rowW = maxScroll > 0 ? w - 12 : w;
	for (int r = 0; r < rows && scroll + r < count; r++) {
		const int i = scroll + r;
		PaintListRow(p, v.cards[i], v.rankCount, i, i == v.selected, x, rowsTop + r * (kRowH + kRowGap), rowW, v.mouseX, v.mouseY);
	}
	if (maxScroll > 0) {
		ScrollbarLook look;
		look.minThumb = 24;
		PaintScrollbar(p, kBarList, x + w - 6, rowsTop, rows * (kRowH + kRowGap) - kRowGap, {scroll, maxScroll, rows}, v.bar, v.mouseX, v.mouseY, look);
	}
	p.Font(3);
	p.TextWrapped(x + 2, f.bottom - kListHint + 4, w - 4, kListHint - 12, "Double-click a player to use it.", kMuted);
}

// "Frame and title" with its arrow, right-aligned at `right`: it opens the league account, where both are chosen.
void PaintFrameLink(Painter &p, const View &v, int right, int y, int maxW)
{
	p.Font(4);
	const int lw = std::min(maxW, p.CapsWidth("Frame and title", 1) + 22), lx = right - lw;
	const bool hot = p.Hover(lx, y - 6, lw, 32, v.mouseX, v.mouseY);
	p.TextCaps(lx, y, lw - 18, 22, "Frame and title", hot ? pal::text : pal::redText, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 1);
	p.ArrowRight(lx + lw - 10, y + 5, 7, 12, hot ? pal::text : pal::redText);
	p.AddHit(lx, y - 6, lw, 32, kActLeague, 0);
}

// The league's showcase at the right of the identity card: what the player can show beside their name, one click to wear it or take it off.
void PaintShowcase(Painter &p, const View &v, int x, int y, int w)
{
	p.Fill(x - 20, y + 16, 1, kIdentityH - 32, pal::hairline);
	PaintSectionLabel(p, x, y + 14, w / 2, 22, "Showcase");
	if (!v.pub.on) PaintFrameLink(p, v, x + w, y + 14, w / 2);
	if (!v.meLoaded) {
		// The row of vexilla and phalerae the showcase will hold.
		for (int k = 0; k < 6 && k * 66 + 56 <= w; k++) PaintSkeleton(p, x + k * 66, y + 44, 56, 56);
		return;
	}
	// Another player's showcase is only looked at.
	const int shown = PaintLeagueShowcase(p, x, y + 44, w, 56, v.me, v.marks, v.pub.on ? -1 : kActLeagueBadge, kActLeagueMark, v.mouseX, v.mouseY);
	p.Font(3);
	if (!shown && !v.pub.on) {
		// The kinds of reward there are, to be won.
		const char *const kinds[] = {"medal", "standard", "cup", "victory"};
		for (int k = 0; k < 4 && k * 66 + 56 <= w; k++) {
			p.Frame(x + k * 66, y + 44, 56, 56, pal::hairline);
			DrawGameArtAt(p, x + k * 66 + 28, y + 72, 46, kinds[k], GameArtLook::Faded);
		}
		p.Text(x, y + 102, w, 20, "No rewards yet.", kMuted, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		return;
	}
	// The titles of calendar cups held now (the Crown of the month, Champion of a season) take the hint's line, in gold.
	if (!v.me.cupTitles.empty()) {
		std::string titles;
		for (const LeagueCupTitle &t : v.me.cupTitles) titles += (titles.empty() ? "" : "  ·  ") + t.name;
		p.raw = true;
		p.Text(x, y + 104, w, 18, titles, RGB(0xd8, 0xae, 0x46), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		p.raw = false;
		return;
	}
	if (!v.pub.on) p.Text(x, y + 104, w, 18, "Click one to wear it next to your name or to take it off.", kMuted, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}

bool PublicShowcase(const View &v)
{
	return std::any_of(v.me.badges.begin(), v.me.badges.end(), [](const LeagueBadge &b) { return b.kind == LeagueBadgeKind::Trophy; }) ||
		!v.me.cupTitles.empty();
}

// Under another player's name, where the player's own military rank goes: their rank in each queue of the season, and what the figures
// come from.
void PaintPublicStanding(Painter &p, const View &v, int x, int rankY, int w, int labelY)
{
	int cx = x;
	p.Font(1);
	for (const LeagueRanked *rk : {&v.me.ranked, &v.me.ranked2v2}) {
		if (!rk->present || rk->tier == LeagueTier::None || rk->placementLeft > 0) continue;
		std::string text = LeagueTierHasDivisions(rk->tier) ? LeagueRankLabel(rk->tier, rk->division) : LeagueTierPlaced(rk->tier, rk->position);
		const std::string queue = Tr(rk->queue == "2v2" ? "2 vs 2" : "1 vs 1");
		if (cx > x) {
			const std::string dot = "  \xC2\xB7  ";
			TextAsIs(p, cx, rankY, std::max(0, x + w - cx), 26, dot, pal::textDim);
			cx += RawWidth(p, dot);
		}
		const int tw = std::min(std::max(0, x + w - cx), RawWidth(p, text));
		TextAsIs(p, cx, rankY, tw, 26, text, LeagueTierInk(rk->tier));
		cx += tw;
		p.Font(3);
		const std::string tail = " (" + queue + ")";
		TextAsIs(p, cx, rankY, std::max(0, x + w - cx), 26, tail, pal::textDim);
		cx += RawWidth(p, tail);
		p.Font(1);
	}
	p.Font(3);
	p.Text(x, labelY, w, 22, "League and cup games", kMuted, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}

void PaintIdentity(Painter &p, const View &v, const Card &c, const Area &a, const Frame &f)
{
	const int x = a.x, y = f.top, w = a.w;
	PaintGlassCard(p, x, y, w, kIdentityH);
	DrawCivLandscape(p, x + 1, y + 1, w - 2, kIdentityH - 2, c.favoriteCivId, LandscapeLook::Faces);
	// Darker, for the names over it.
	PaintTint(p, x + 1, y + 1, w - 2, kIdentityH - 2, pal::bg, 90);
	const int ax = x + 16, ay = y + 14;
	// The Steam user's picture, laurel and badge: on the player in use, or on the player the public profile is of.
	const bool pub = v.pub.on, own = c.active || pub;
	const bool steam = own && v.avatar && !v.avatar->bgra.empty();
	// The season's frame and title go with the league account, which is the Steam user's: only on the player in use.
	const bool league = c.active && v.linked && v.meLoaded;
	const LeagueFrame frame = pub ? v.pub.frame : league ? LeagueOwnCosmetic(v.me, v.me.equippedFrame) : LeagueFrame();
	const LeagueFrame title = pub ? v.pub.title : league ? LeagueOwnCosmetic(v.me, v.me.equippedTitle) : LeagueFrame();
	if (steam) {
		const int in = frame.Shown() ? kLeagueFrameInset : 0;
		p.Image(ax + in, ay + in, kAvatar - 2 * in, kAvatar - 2 * in, v.avatar->bgra.data(), v.avatar->width, v.avatar->height);
		if (frame.Shown()) PaintLeagueFrame(p, ax, ay, kAvatar, frame);
		else p.Frame(ax, ay, kAvatar, kAvatar, pal::redText);
	}
	else {
		PaintMonogram(p, ax, ay, kAvatar, c.name, true);
		if (frame.Shown()) PaintLeagueFrame(p, ax, ay, kAvatar, frame);
	}
	const int tx = ax + kAvatar + 22;
	int right = x + w - 18;
	// The showcase takes the right of the card where the screen is wide enough for it.
	const int showcaseW = a.wide && ((c.active && v.linked) || (pub && PublicShowcase(v))) ? std::min(600, w * 36 / 100) : 0;
	if (showcaseW >= 300) {
		PaintShowcase(p, v, x + w - 18 - showcaseW, y, showcaseW);
		right -= showcaseW + 40;
	}
	// With a title the name moves up and the title goes under it; the military rank follows a little lower.
	const bool titled = !LeagueTitleLabel(title).empty();
	const int nameY = titled ? y + 4 : y + 12, nameH = titled ? 40 : 42;
	const int rankY = titled ? y + 64 : y + 58, barY = titled ? y + 92 : y + 88, labelY = titled ? y + 103 : y + 100;
	if (c.active && ShowsList(v)) {
		p.Font(3);
		const int bw = p.TextWidth("In use") + 16;
		PaintBadge(p, right - bw, y + 18, bw, 22, "In use", pal::hairline, pal::redText);
		right -= bw + 12;
	}
	p.Font(2);
	const PatronTier tier = own ? v.patron.tier : PatronTier::None;
	const LeagueBadge badge = own ? v.badge : LeagueBadge();
	const int laurel = NameLaurelSize(nameH), laurelRoom = tier != PatronTier::None ? laurel + 6 : 0;
	p.raw = true;
	const int laurelX = tx + (own ? DrawClanTag(p, tx, nameY, right - tx, nameH, v.clan, p.TextWidth(c.name) + laurelRoom + LeagueBadgeRoom(badge), v.mouseX, v.mouseY) : 0);
	const int nameX = laurelX + laurelRoom;
	p.raw = false;
	const int nameW = right - nameX - LeagueBadgeRoom(badge);
	if (tier != PatronTier::None) {
		p.raw = true;
		DrawPatron(p, laurelX, nameY + (nameH - laurel) / 2, laurel, nameX, nameY, nameW, nameH, c.name, tier, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		p.raw = false;
		PatronHotspot(p, laurelX, nameY + (nameH - laurel) / 2, laurel, v.patron, v.mouseX, v.mouseY, kActPatron);
	}
	else {
		TextAsIs(p, nameX, nameY, nameW, nameH, c.name, pal::text);
	}
	p.raw = true;
	DrawBadgeAfterName(p, nameX, nameY, nameW, nameH, c.name, badge, v.mouseX, v.mouseY);
	p.raw = false;
	if (titled) {
		p.Font(4);
		p.raw = true;
		p.TextCaps(tx, y + 44, right - tx, 20, LeagueTitleLabel(title), LeagueFrameInk(title), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 2);
		p.raw = false;
	}
	if (pub) {
		PaintPublicStanding(p, v, tx, rankY, right - tx, labelY);
		return;
	}
	if (!c.readable) {
		p.Font(3);
		p.Text(tx, rankY + 2, right - tx, 24, "Couldn't read this player's statistics.", pal::bad);
		return;
	}
	const ProfileSummary &s = c.summary;
	if (c.rankName.empty()) {
		p.Font(1);
		TextAsIs(p, tx, rankY, right - tx, 26, kDash, pal::redText);
		return;
	}
	const int barW = a.wide ? right - tx : std::min(520, right - tx);
	const std::string rating = Grouped(static_cast<uint64_t>(std::max<int64_t>(0, s.rating)));
	float fraction = 1.0f;
	std::string label;
	const std::string ahead = Tr(s.nextRank >= 0 ? "Next:" : "Highest rank");
	if (s.nextRank >= 0) {
		const int span = std::max(1, s.nextPoints - s.rankPoints);
		fraction = static_cast<float>(s.rating - s.rankPoints) / span;
		label = TrFmt("Military rating %s / %s", {rating, Grouped(static_cast<uint64_t>(std::max(0, s.nextPoints)))});
	}
	else {
		label = TrFmt("Military rating %s", {rating});
	}
	// The rank reached goes over the start of the bar and the one ahead over its end.
	const int barRight = tx + barW;
	p.Font(4);
	const int nextW = s.nextRank >= 0 ? std::min(barW / 2, RawWidth(p, c.nextRankName)) : 0;
	if (nextW) {
		TextAsIs(p, barRight - nextW, rankY, nextW, 26, c.nextRankName, RankColor(s.nextRank, v.rankCount), DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	}
	p.Font(3);
	const int aheadW = RawWidth(p, ahead);
	const int aheadX = barRight - nextW - (nextW ? 6 : 0) - aheadW;
	TextAsIs(p, aheadX, rankY, aheadW + 2, 26, ahead, pal::textDim);
	p.Font(1);
	TextAsIs(p, tx, rankY, std::max(0, aheadX - 16 - tx), 26, c.rankName, RankColor(s.rank, v.rankCount));
	PaintRankBar(p, tx, barY, barW, 8, fraction, RankColor(s.rank, v.rankCount));
	p.Frame(tx - 1, barY - 1, barW + 2, 10, pal::hairline);
	p.Font(3);
	TextAsIs(p, tx, labelY, right - tx, 22, label, pal::textDim);
}

// What is told of a player at a glance: a painted picture, the figure and what it is.
struct Tile {
	const char *art;
	bool hero;
	std::string value;
	const char *label;
};

std::string OneDecimal(double value);
MatchCivRecord RecordOf(const View &v, const std::vector<MatchFacts> &facts, int race);
std::vector<MatchFacts> FactsOfCard(const Card &c);

void PaintTiles(Painter &p, const View &v, const Card &c, const Area &a, const Frame &f)
{
	const ProfileSummary &s = c.summary;
	const bool any = c.readable && s.games > 0;
	const uint64_t h = s.playedMs / 3600000;
	const MatchCivRecord all = RecordOf(v, FactsOfCard(c), kCivAll);
	std::vector<Tile> tiles = {
		{"battle", false, c.readable ? Grouped(s.games) : std::string(kDash), "Games"},
		{"victory", false, any ? Percent(PercentOf(s.singleWins + s.multiWins, s.games)) : std::string(kDash), "Wins"},
		{"days", false, any ? (h ? Grouped(h) : std::string("<1")) : std::string(kDash), "Hours played"},
		{"skull", false, any ? Grouped(s.kills) : std::string(kDash), "Kills"},
		{"assault", false, all.kills || all.deaths ? OneDecimal(all.killRatio) : std::string(kDash), "Kills per loss"},
	};
	if (!c.favoriteCivId.empty()) tiles.push_back({CivPortrait(c.favoriteCivId), true, LeagueCivName(c.favoriteCivId), "Favourite civilization"});
	if (a.w < 1200) tiles.erase(tiles.begin() + 2, tiles.begin() + 3);
	const int n = static_cast<int>(tiles.size()), tileW = (a.w - (n - 1) * kTileGap) / n;
	for (int i = 0; i < n; i++) {
		const Tile &t = tiles[i];
		const int x = a.x + i * (tileW + kTileGap), w = i == n - 1 ? a.x + a.w - x : tileW, y = f.tilesY;
		PaintGlassCard(p, x, y, w, f.tileH);
		const int art = f.tileH - 28, aw = GameArtWidth(art, t.hero ? GameArtLook::Tile : GameArtLook::Coin), tx = x + 14 + aw + 14, tw = x + w - 10 - tx;
		DrawGameArt(p, x + 14, y + 14, art, t.art, t.hero ? GameArtLook::Tile : GameArtLook::Coin);
		int size = f.head.roomy ? 42 : 36;
		SelectObject(p.dc, BrandFont(BrandFace::Display, size, p.s));
		while (size > 20 && RawWidth(p, t.value) > tw) SelectObject(p.dc, BrandFont(BrandFace::Display, size -= 2, p.s));
		TextAsIs(p, tx, y + 10, tw, f.tileH - 46, t.value, pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		p.Font(3);
		p.Text(tx, y + f.tileH - 36, tw, 22, t.label, pal::textDim, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	}
}

// The league tab: the ranks of the season's two queues over the tournaments' phalerae and the seasons' rewards. It is laid out the same
// from the first frame, each card saying it reads until the account's data arrives, so nothing moves when it does.
constexpr int kLeaguePad = 24, kLeagueRowH = 52;

const UINT kLine = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;

std::string SeasonText(int season)
{
	return TrFmt("Season %s", {LeagueRoman(season)});
}

std::string QueueText(const std::string &queue)
{
	return Tr(queue == "2v2" ? "2 vs 2" : "1 vs 1");
}

// How a stat label fits its cell: 0 in the caption type, 1 in the small type, 2 in two lines of it.
int StatLabelFit(Painter &p, int w, const char *label)
{
	p.Font(3);
	if (p.TextWidth(label) <= w - 8) return 0;
	p.Font(4);
	return p.TextWidth(label) <= w - 8 ? 1 : 2;
}

constexpr int kStatLabelH = 22, kStatLabel2H = 36;

void PaintStatCell(Painter &p, int x, int y, int w, int h, const std::string &value, const char *label, COLORREF ink)
{
	const int fit = StatLabelFit(p, w, label), labelH = fit == 2 ? kStatLabel2H : kStatLabelH;
	p.Font(1);
	TextAsIs(p, x + 4, y, w - 8, h - labelH, value, ink, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	p.Font(fit ? 4 : 3);
	const UINT fmt = fit == 2 ? DT_CENTER | DT_TOP | DT_WORDBREAK | DT_END_ELLIPSIS : DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
	p.Text(x + 4, y + h - labelH, w - 8, labelH - 2, label, pal::caption, fmt);
}

const char *const kStatLabels[4] = {"Record", "Win rate", "Streak", "Season peak"};

// A caption under the rank: in one line, or two when it is longer and the card has room for them.
void PaintRankCaption(Painter &p, int x, int y, int w, int room, const char *text)
{
	p.Font(3);
	if (p.TextWidth(text) > w && room >= 40) p.TextWrapped(x, y, w, std::min(room, 42), text, pal::caption);
	else p.Text(x, y, w, 22, text, pal::caption, kLine);
}

// One queue's standing: the emblem and the rank, the Glory and how far the next division is (or the placement games), and under them the
// record, the win rate, the streak and the season's peak.
void PaintLeagueRank(Painter &p, const View &v, const char *title, const LeagueRanked &rk, bool played, int x, int y, int w, int h)
{
	PaintGlassCard(p, x, y, w, h);
	const int ix = x + kLeaguePad, iw = w - 2 * kLeaguePad;
	PaintSectionLabel(p, ix, y + 16, iw * 2 / 3, 22, title);
	const bool loaded = v.meLoaded;
	if (loaded && played && rk.present) {
		p.Font(3);
		TextAsIs(p, ix + iw / 3, y + 16, iw - iw / 3, 22, SeasonText(rk.season), pal::caption, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	}
	const bool strip = loaded && played;
	// The league keeps no streak of another player's: their place in the leaderboard takes its cell.
	const bool pub = v.pub.on;
	const char *const labels4[4] = {kStatLabels[0], kStatLabels[1], pub ? "Position" : kStatLabels[2], kStatLabels[3]};
	bool twoLines = false;
	for (int i = 0; i < 4; i++) twoLines = twoLines || StatLabelFit(p, iw / 4, labels4[i]) == 2;
	const int stripH = twoLines ? 62 + kStatLabel2H - kStatLabelH : 62, stripY = y + h - stripH - 12;
	const int zoneTop = y + 52, zoneBottom = strip ? stripY - 12 : y + h - 20;
	const int emblem = std::max(48, std::min({128, zoneBottom - zoneTop, iw * 30 / 100}));
	const int ey = zoneTop + (zoneBottom - zoneTop - emblem) / 2;
	const bool placed = loaded && played && rk.present && rk.placementLeft <= 0 && rk.tier != LeagueTier::None;
	const bool placing = loaded && played && !placed;
	if (!loaded) {
		// The emblem, the rank and the bar the card will show.
		const int tx = ix + emblem + 28, tw = ix + iw - tx;
		const int blockH = std::min(zoneBottom - zoneTop, 128), by = zoneTop + (zoneBottom - zoneTop - blockH) / 2;
		PaintSkeleton(p, ix, ey, emblem, emblem);
		PaintSkeleton(p, tx, by + 10, tw * 55 / 100, 24);
		PaintSkeleton(p, tx, by + 52, tw * 35 / 100, 12);
		if (blockH >= 96) PaintSkeleton(p, tx, by + 82, tw, 10);
		return;
	}
	DrawLeagueEmblem(p, ix, ey, emblem, placed ? rk.tier : LeagueTier::None, played ? 255 : 110);
	const int tx = ix + emblem + 28, tw = ix + iw - tx;
	// The text block: the rank, a line under it and the bar with its labels, as much of it as the card's height lets in.
	const int blockH = std::min(zoneBottom - zoneTop, 128), by = zoneTop + (zoneBottom - zoneTop - blockH) / 2;
	const bool bar = blockH >= 96, labels = blockH >= 120;
	const int captionRoom = zoneBottom - (by + 102);
	std::string headline;
	COLORREF ink = pal::text;
	if (!played) headline = Tr("Not played this season");
	else if (placed) {
		headline = LeagueRankLabel(rk.tier, rk.division);
		ink = LeagueTierInk(rk.tier);
	}
	else headline = Tr(rk.present ? "Placement" : "Not played");
	// The rank in the display type, a little smaller when the card is too narrow for it.
	int headSize = 30;
	SelectObject(p.dc, BrandFont(BrandFace::Display, headSize, p.s));
	while (headSize > 22 && RawWidth(p, headline) > tw) SelectObject(p.dc, BrandFont(BrandFace::Display, headSize -= 2, p.s));
	TextAsIs(p, tx, by, tw, 44, headline, played ? ink : pal::textDim);
	if (!played) {
		p.Font(3);
		p.TextWrapped(tx, by + 50, tw, 44, pub ? "No ranked games in this queue this season." : "This queue is not part of the season being played.", pal::caption);
		return;
	}
	p.Font(0);
	if (placing) {
		const int left = rk.present ? std::max(1, rk.placementLeft) : 5, played5 = std::max(0, 5 - left);
		TextAsIs(p, tx, by + 48, tw, 24, left == 1 ? Tr("1 placement game left") : TrFmt("%s placement games left", {std::to_string(left)}), pal::textDim);
		if (bar) {
			// One box a game, green for a win and red for a loss, in the order they were played.
			const int gap = 10, box = std::min(56, (tw - 4 * gap) / 5);
			for (int i = 0; i < 5; i++) {
				COLORREF fill = i < played5 ? pal::textDim : pal::bg;
				if (i < static_cast<int>(rk.placement.size())) {
					const LeaguePlacementMark mark = rk.placement[i];
					fill = mark == LeaguePlacementMark::Win ? pal::ok : mark == LeaguePlacementMark::Loss ? pal::bad : pal::disabled;
				}
				p.Fill(tx + i * (box + gap), by + 84, box, 10, fill);
				p.Frame(tx + i * (box + gap), by + 84, box, 10, pal::hairline);
			}
		}
	}
	else {
		std::string line = TrFmt("%s Glory", {Grouped(static_cast<uint64_t>(std::max(0, rk.glory)))});
		if (rk.position > 0) line += "  \xC2\xB7  #" + std::to_string(rk.position);
		TextAsIs(p, tx, by + 48, tw, 24, line, pal::textDim);
		const LeagueGloryPlace gp = LeagueGloryPlaceOf(rk.glory);
		const bool elite = !LeagueTierHasDivisions(rk.tier);
		if (bar) {
			const float frac = gp.capped && !elite ? gp.into / 100.0f : 1.0f;
			PaintRankBar(p, tx, by + 86, tw, 8, frac, LeagueTierInk(rk.tier));
			p.Frame(tx - 1, by + 85, tw + 2, 10, pal::hairline);
		}
		if (labels) {
			p.Font(3);
			if (!elite && gp.capped) {
				const std::string into = std::to_string(gp.into) + " / 100 " + Tr("Glory");
				const int intoW = std::min(tw / 2, RawWidth(p, into) + 4);
				TextAsIs(p, tx, by + 102, intoW, 22, into, pal::caption);
				LeagueTier nt = LeagueTier::None;
				int nd = 0;
				LeagueNextDivision(gp.tier, gp.division, nt, nd);
				if (nt != LeagueTier::None) {
					const int wins = LeagueWinsToNext(rk.glory);
					TextAsIs(p, tx + intoW + 12, by + 102, tw - intoW - 12, 22,
						wins == 1 ? TrFmt("~1 win to %s", {LeagueRankLabel(nt, nd)}) : TrFmt("~%s wins to %s", {std::to_string(wins), LeagueRankLabel(nt, nd)}),
						LeagueTierInk(nt), DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
				}
			}
		}
	}
	// Record, win rate, streak and the season's peak.
	p.Fill(ix, stripY, iw, 1, pal::hairline);
	const int cellW = iw / 4;
	const bool games = rk.present && rk.wins + rk.losses > 0;
	std::string peak = kDash;
	if (rk.peak.present && rk.peak.tier != LeagueTier::None) peak = LeagueRankLabel(rk.peak.tier, rk.peak.division);
	else if (rk.peak.present && rk.peak.place > 0) peak = "#" + std::to_string(rk.peak.place);
	PaintStatCell(p, ix, stripY + 8, cellW, stripH - 8, games ? std::to_string(rk.wins) + "\xE2\x80\x93" + std::to_string(rk.losses) : std::string(kDash), labels4[0],
		pal::text);
	PaintStatCell(p, ix + cellW, stripY + 8, cellW, stripH - 8, games ? Percent(LeagueWinRate(rk.wins, rk.losses)) : std::string(kDash), labels4[1], pal::text);
	if (pub) PaintStatCell(p, ix + 2 * cellW, stripY + 8, cellW, stripH - 8, rk.position > 0 ? "#" + std::to_string(rk.position) : std::string(kDash), labels4[2], pal::text);
	else {
		PaintStatCell(p, ix + 2 * cellW, stripY + 8, cellW, stripH - 8, games ? LeagueStreakText(rk.streak) : std::string(kDash), labels4[2],
			rk.streak > 0 ? pal::ok : rk.streak < 0 ? pal::bad : pal::text);
	}
	PaintStatCell(p, ix + 3 * cellW, stripY + 8, iw - 3 * cellW, stripH - 8, peak, labels4[3],
		rk.peak.present && rk.peak.tier != LeagueTier::None ? LeagueTierInk(rk.peak.tier) : pal::text);
	for (int i = 1; i < 4; i++) p.Fill(ix + i * cellW, stripY + 14, 1, stripH - 22, pal::hairline);
}

// What an empty list says, under a picture of the game.
void PaintNothing(Painter &p, int x, int y, int w, int h, const char *art, const char *text)
{
	PaintEmptyThing(p, x, y, w, h, Tr(text), art);
}

// The page shown of a list of `count` rows with `room` for them: the pager takes its own from it only when they don't all fit.
struct ListPage {
	int first = 0, last = 0;
	Pager pager;
};

ListPage PageOf(const View &v, PagedList list, int count, int room, int rowH)
{
	ListPage l;
	int rows = std::max(1, room / rowH);
	if (count > rows) rows = std::max(1, (room - kPagerH) / rowH);
	l.pager.pages = std::max(1, (count + rows - 1) / rows);
	l.pager.page = std::max(0, std::min(v.pages[list], l.pager.pages - 1));
	l.first = l.pager.page * rows;
	l.last = std::min(count, l.first + rows);
	return l;
}

// The places a short list leaves, every other one a little lighter: the table goes on to the foot of its card.
void PaintFreeRows(Painter &p, int x, int top, int w, int bottom, int rowH, int used, int pages)
{
	for (int i = used; pages < 2 && top + (i + 1) * rowH <= bottom; i++) {
		if (i % 2) PaintTint(p, x, top + i * rowH, w, rowH, pal::text, 6);
	}
}

// The pages at the foot of the card (x, y, w, h).
void PaintListPager(Painter &p, const View &v, PagedList list, const ListPage &l, int x, int y, int w, int h)
{
	PaintPager(p, x, y + h - kPagerH, w, l.pager, kActPage, [list](int page) { return list * kPagesOf + page; }, v.mouseX, v.mouseY, h - kPagerH);
}

const char *MetalText(LeagueMetal m)
{
	switch (m) {
	case LeagueMetal::Silver: return "Silver phalera";
	case LeagueMetal::Bronze: return "Bronze phalera";
	case LeagueMetal::Season: return "Season phalera";
	default: return "Gold phalera";
	}
}

// The tournaments: how many phalerae of each metal, and every cup played, official or of the community, with the place reached. A server
// before the list of cups gives only the phalerae, which are listed instead.
void PaintLeagueTrophies(Painter &p, const View &v, int x, int y, int w, int h)
{
	PaintGlassCard(p, x, y, w, h);
	const int ix = x + kLeaguePad, iw = w - 2 * kLeaguePad;
	PaintSectionLabel(p, ix, y + 16, iw / 2, 22, "Tournaments");
	if (!v.meLoaded) {
		const int listY = y + 52;
		for (int i = 0; listY + (i + 1) * kLeagueRowH <= y + h - 12 && i < 4; i++) {
			const int ry = listY + i * kLeagueRowH;
			if (i) p.Fill(ix, ry, iw, 1, pal::hairline);
			PaintSkeleton(p, ix, ry + 10, 32, 32);
			PaintSkeleton(p, ix + 48, ry + 14, (iw - 48) * (60 - i * 8) / 100, 12);
			PaintSkeleton(p, ix + 48, ry + 32, (iw - 48) * 30 / 100, 10);
		}
		return;
	}
	std::vector<const LeagueBadge *> trophies;
	int counts[3] = {};
	for (const LeagueBadge &b : v.me.badges) {
		if (b.kind != LeagueBadgeKind::Trophy) continue;
		trophies.push_back(&b);
		const LeagueMetal m = b.metal == LeagueMetal::None ? LeagueMetal::Gold : b.metal;
		if (m == LeagueMetal::Gold || m == LeagueMetal::Season) counts[0]++;
		else if (m == LeagueMetal::Silver) counts[1]++;
		else if (m == LeagueMetal::Bronze) counts[2]++;
	}
	// The three metals at the right of the title, gold first.
	const LeagueMetal order[3] = {LeagueMetal::Gold, LeagueMetal::Silver, LeagueMetal::Bronze};
	int right = ix + iw;
	p.Font(4);
	for (int i = 2; i >= 0; i--) {
		const std::string n = std::to_string(counts[i]);
		const int nw = RawWidth(p, n) + 2;
		TextAsIs(p, right - nw, y + 14, nw, 26, n, counts[i] ? pal::text : pal::caption, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
		DrawLeaguePhalera(p, right - nw - 30, y + 14, 26, order[i]);
		right -= nw + 30 + 18;
	}
	const int listY = y + 52;
	const int count = v.me.cupsKnown ? static_cast<int>(v.me.cups.size()) : static_cast<int>(trophies.size());
	if (!count && v.pub.on) {
		PaintNothing(p, x, listY, w, y + h - listY, "cup", "No podium in an official cup yet.");
		return;
	}
	if (!count) {
		PaintNothing(p, x, listY, w, y + h - listY, "cup", "No cups played yet.");
		return;
	}
	const ListPage page = PageOf(v, kListCups, count, y + h - listY, kLeagueRowH);
	PaintFreeRows(p, x + 1, listY, w - 2, y + h - 4, kLeagueRowH, page.last - page.first, page.pager.pages);
	PaintListPager(p, v, kListCups, page, x, y, w, h);
	for (int i = page.first; i < page.last; i++) {
		const int ry = listY + (i - page.first) * kLeagueRowH;
		if (i > page.first) p.Fill(ix, ry, iw, 1, pal::hairline);
		if (!v.me.cupsKnown) {
			const LeagueBadge &b = *trophies[i];
			DrawLeaguePhalera(p, ix, ry + 10, 32, b.metal == LeagueMetal::None ? LeagueMetal::Gold : b.metal);
			p.Font(4);
			TextAsIs(p, ix + 46, ry + 5, iw - 46, 22, b.title.empty() ? Tr("Tournament") : b.title, pal::text);
			p.Font(3);
			TextAsIs(p, ix + 46, ry + 27, iw - 46, 20, Tr(MetalText(b.metal)) + "  \xC2\xB7  " + SeasonText(b.season), pal::caption);
			continue;
		}
		const LeagueCup &cup = v.me.cups[i];
		// The podium's metal: the phalera itself in an official cup, its colour on the place in any cup.
		const LeagueMetal metal = cup.placement == 1 ? LeagueMetal::Gold : cup.placement == 2 ? LeagueMetal::Silver : cup.placement == 3 ? LeagueMetal::Bronze
																																	 : LeagueMetal::None;
		if (cup.official && metal != LeagueMetal::None) DrawLeaguePhalera(p, ix, ry + 10, 32, metal);
		else {
			p.Frame(ix, ry + 10, 32, 32, pal::edge);
			p.Font(4);
			TextAsIs(p, ix, ry + 10, 32, 32, cup.placement > 0 ? std::to_string(cup.placement) : std::string(kDash), metal != LeagueMetal::None ? LeagueMetalInk(metal) : pal::textDim,
				DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		}
		const std::string place = cup.placement > 0 ? TrFmt("Place %s of %s", {std::to_string(cup.placement), std::to_string(std::max(cup.placement, cup.entries))})
													: std::string(kDash);
		p.Font(4);
		const int placeW = std::min(iw / 3, RawWidth(p, place) + 4);
		TextAsIs(p, ix + iw - placeW, ry + 5, placeW, 22, place, metal != LeagueMetal::None ? LeagueMetalInk(metal) : pal::textDim, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		TextAsIs(p, ix + 46, ry + 5, iw - 46 - placeW - 12, 22, cup.name, pal::text);
		std::string line = Tr(cup.official ? "Official cup" : "Community cup") + "  \xC2\xB7  " + QueueText(cup.mode);
		if (cup.season >= 0) line += "  \xC2\xB7  " + SeasonText(cup.season);
		p.Font(3);
		TextAsIs(p, ix + 46, ry + 27, iw - 46, 20, line, pal::caption);
	}
}

// What each closed season left: its vexillum, the rank reached in which queue, and whether it gave the frame and the title.
void PaintLeagueSeasons(Painter &p, const View &v, int x, int y, int w, int h)
{
	PaintGlassCard(p, x, y, w, h);
	const int ix = x + kLeaguePad, iw = w - 2 * kLeaguePad;
	PaintSectionLabel(p, ix, y + 16, iw / 2, 22, "Seasons");
	PaintFrameLink(p, v, ix + iw, y + 16, iw / 2);
	const int listY = y + 52;
	if (!v.meLoaded) {
		for (int i = 0; listY + (i + 1) * kLeagueRowH <= y + h - 12 && i < 4; i++) {
			const int ry = listY + i * kLeagueRowH;
			if (i) p.Fill(ix, ry, iw, 1, pal::hairline);
			PaintSkeleton(p, ix, ry + 10, 32, 32);
			PaintSkeleton(p, ix + 48, ry + 14, (iw - 48) * (55 - i * 8) / 100, 12);
			PaintSkeleton(p, ix + 48, ry + 32, (iw - 48) * 25 / 100, 10);
		}
		return;
	}
	if (v.me.rewards.empty()) {
		PaintNothing(p, x, listY, w, y + h - listY, "standard", "No rewards yet.");
		return;
	}
	const int count = static_cast<int>(v.me.rewards.size());
	const ListPage page = PageOf(v, kListSeasons, count, y + h - listY, kLeagueRowH);
	PaintFreeRows(p, x + 1, listY, w - 2, y + h - 4, kLeagueRowH, page.last - page.first, page.pager.pages);
	PaintListPager(p, v, kListSeasons, page, x, y, w, h);
	for (int i = page.first; i < page.last; i++) {
		const LeagueReward &r = v.me.rewards[i];
		const int ry = listY + (i - page.first) * kLeagueRowH;
		if (i > page.first) p.Fill(ix, ry, iw, 1, pal::hairline);
		DrawLeagueBadge(p, ix, ry + 10, 32, LeagueVexillumBadge(r.tier, r.founder, r.season));
		const std::string rank = r.founder ? Tr("Founder") : Tr(LeagueTierName(r.tier));
		p.Font(4);
		const int rankW = std::min(iw / 3, RawWidth(p, rank) + 4);
		TextAsIs(p, ix + iw - rankW, ry + 5, rankW, 22, rank, r.founder ? pal::redText : LeagueTierInk(r.tier), DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		TextAsIs(p, ix + 46, ry + 5, iw - 46 - rankW - 12, 22, (r.seasonName.empty() ? SeasonText(r.season) : r.seasonName) + "  \xC2\xB7  " + QueueText(r.queue), pal::text);
		std::string line = GamesText(r.games);
		if (r.place > 0) line += "  \xC2\xB7  #" + std::to_string(r.place);
		if (r.frame) line += "  \xC2\xB7  " + Tr("Frame and title");
		p.Font(3);
		TextAsIs(p, ix + 46, ry + 27, iw - 46, 20, line, pal::caption);
	}
}

// Who another player has met the most, and how it goes between them. A row opens the profile of that rival.
void PaintRivals(Painter &p, const View &v, int x, int y, int w, int h)
{
	PaintGlassCard(p, x, y, w, h);
	const int ix = x + kLeaguePad, iw = w - 2 * kLeaguePad, listY = y + 52, count = static_cast<int>(v.rivals.size());
	PaintSectionLabel(p, ix, y + 16, iw, 22, "Rivals");
	if (!count) {
		PaintNothing(p, x, listY, w, y + h - listY, "battle", v.pub.on ? "They have not met anybody yet." : "No rivals yet.");
		return;
	}
	const ListPage page = PageOf(v, kListRivals, count, y + h - listY, kLeagueRowH);
	PaintFreeRows(p, x + 1, listY, w - 2, y + h - 4, kLeagueRowH, page.last - page.first, page.pager.pages);
	PaintListPager(p, v, kListRivals, page, x, y, w, h);
	for (int i = page.first; i < page.last; i++) {
		const LeagueProfileRival &r = v.rivals[static_cast<size_t>(i)];
		const int ry = listY + (i - page.first) * kLeagueRowH, games = r.wins + r.losses;
		const bool me = v.rivalMe && !i;
		if (me) p.Fill(x + 1, ry, w - 2, kLeagueRowH, pal::selected);
		if (p.Hover(x + 1, ry, w - 2, kLeagueRowH, v.mouseX, v.mouseY)) p.Fill(x + 1, ry, w - 2, kLeagueRowH, pal::raised);
		if (me) p.Fill(x + 1, ry, 3, kLeagueRowH, pal::red);
		if (i > page.first) p.Fill(ix, ry, iw, 1, pal::hairline);
		p.AddHit(x + 1, ry, w - 2, kLeagueRowH, kActRival, i);
		const std::string name = me ? Tr("Against you") : r.name.empty() ? Tr("Player") : r.name, score = std::to_string(r.wins) + "\xE2\x80\x93" + std::to_string(r.losses);
		p.Font(1);
		const int sw = RawWidth(p, score) + 4;
		TextAsIs(p, ix + iw - sw, ry + 6, sw, 24, score, r.wins > r.losses ? pal::ok : r.wins < r.losses ? pal::redText : pal::text, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
		p.Font(4);
		const uint64_t id = _strtoui64(r.steamId.c_str(), nullptr, 10);
		PaintFramedAvatar(p, ix, ry + 8, 36, id, r.name, PlayerFrameOf(id));
		const int nx = ix + 48, nw = iw - 48;
		TextAsIs(p, nx, ry + 6, nw - sw - 12, 24, name, pal::text);
		const int bw = games ? std::max(r.wins ? 3 : 0, nw * r.wins / games) : 0;
		p.Fill(nx, ry + 36, nw, 5, pal::red);
		p.Fill(nx, ry + 36, bw, 5, pal::ok);
		if (bw && bw < nw) p.Fill(nx + bw - 1, ry + 36, 2, 5, pal::panel);
	}
}

void PaintGloryChart(Painter &p, const View &v, int x, int y, int w, int h);

void PaintLeagueTab(Painter &p, const View &v, const Area &a, const Frame &f)
{
	const int top = f.tilesY, bottom = f.bottom;
	if (!v.linked && !v.pub.on) {
		const int h = std::min(bottom - top, 240);
		PaintGlassCard(p, a.x, top, a.w, h);
		const int ix = a.x + kLeaguePad, iw = std::min(a.w - 2 * kLeaguePad, 900);
		PaintSectionLabel(p, ix, top + 16, iw, 22, "League");
		p.Font(0);
		p.TextWrapped(ix, top + 54, iw, 80,
			"Link your Steam account to play ranked and tournaments.",
			pal::textDim);
		PaintSteamButton(p, ix, top + h - 72, 300, 48, "Link with Steam", kActLeague, 0, v.mouseX, v.mouseY, true, true);
		return;
	}
	const std::vector<std::string> &q = v.me.queues;
	// Another player's queue they have not played this season is said so, whatever the season plays.
	const bool plays1 = v.pub.on ? v.me.ranked.present : q.empty() || std::find(q.begin(), q.end(), "1v1") != q.end() || v.me.ranked.present;
	const bool plays2 = v.pub.on ? v.me.ranked2v2.present : std::find(q.begin(), q.end(), "2v2") != q.end() || v.me.ranked2v2.present;
	const int half = (a.w - kGap) / 2, rightX = a.x + half + kGap, rightW = a.w - half - kGap;
	const int rankH = std::max(200, std::min(300, (bottom - top - kGap) * 48 / 100));
	PaintLeagueRank(p, v, "Ranked 1 vs 1", v.me.ranked, plays1, a.x, top, half, rankH);
	PaintLeagueRank(p, v, "Ranked 2 vs 2", v.me.ranked2v2, plays2, rightX, top, rightW, rankH);
	// Under the ranks, the season's Glory beside the tournaments and the seasons.
	const int lowY = top + rankH + kGap, lowH = bottom - lowY;
	// The Glory, who they meet, the cups and, of the player's own, the seasons: those there is room for, side by side.
	const bool rivals = v.rivalsKnown && (v.pub.on || a.w >= 1500), seasons = !v.pub.on;
	const int lists = 1 + rivals + seasons, chartW = (a.w - lists * kGap) * (lists == 1 ? 60 : lists == 2 ? 42 : 34) / 100, listW = (a.w - lists * kGap - chartW) / lists;
	PaintGloryChart(p, v, a.x, lowY, chartW, lowH);
	int x = a.x + chartW + kGap;
	if (rivals) {
		PaintRivals(p, v, x, lowY, listW, lowH);
		x += listW + kGap;
	}
	PaintLeagueTrophies(p, v, x, lowY, seasons ? listW : a.x + a.w - x, lowH);
	x += listW + kGap;
	if (seasons) PaintLeagueSeasons(p, v, x, lowY, a.x + a.w - x, lowH);
}

void PaintCardTitle(Painter &p, int x, int y, int w, const std::string &title) { PaintSectionLabel(p, x + kCardPad, y + 14, w - kCardPad * 2, 22, title); }

using SummaryRows = std::vector<std::pair<const char *, std::string>>;
SummaryRows PublicSummaryRows(const View &v);

// A label and its value in each row, as many as there is room for.
void PaintRows(Painter &p, const SummaryRows &rows, int x, int y, int w, int h, int most = 40)
{
	const int n = static_cast<int>(rows.size());
	if (!n) return;
	const int rowH = std::max(26, std::min(most, h / n)), shown = std::min(n, h / rowH);
	for (int i = 0; i < shown; i++) {
		const int ry = y + i * rowH;
		if (i) p.Fill(x, ry, w, 1, pal::hairline);
		p.Font(4);
		const int vw = std::min(w * 3 / 5, RawWidth(p, rows[i].second) + 2);
		TextAsIs(p, x + w - vw, ry, vw, rowH, rows[i].second, pal::text, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		p.Font(3);
		p.Text(x, ry, w - vw - 10, rowH, rows[i].first, pal::textDim, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	}
}

void PaintSummary(Painter &p, const View &v, const Card &c, int x, int y, int w, int h)
{
	PaintGlassCard(p, x, y, w, h);
	PaintCardTitle(p, x, y, w, "Summary");
	const ProfileSummary &s = c.summary;
	const bool ok = c.readable;
	const std::string best = ok && !c.bestUnit.empty() ? TrFmt("%s \xC2\xB7 level %s", {c.bestUnit, std::to_string(s.bestLevel)}) : std::string(kDash);
	const std::string army = ok && s.largestArmy ? TrFmt("%s units", {Grouped(s.largestArmy)}) : std::string(kDash);
	const SummaryRows rows = v.pub.on ? PublicSummaryRows(v)
									  : SummaryRows{
											{"Single player", ok ? GamesAndWins(s.singleGames, s.singleWins) : std::string(kDash)},
											{"Multiplayer", ok ? GamesAndWins(s.multiGames, s.multiWins) : std::string(kDash)},
											{"Best unit", best},
											{"Favourite unit", ok && !c.favoriteUnit.empty() ? c.favoriteUnit : std::string(kDash)},
											{"Largest army", army},
										};
	if (rows.empty()) PaintNothing(p, x, y + kCardHead, w, h - kCardHead, "scroll", "No games yet");
	PaintRows(p, rows, x + kCardPad, y + kCardHead, w - 2 * kCardPad, h - kCardHead - 10);
}

// One queue of the season in a few words: the emblem, the rank, the Glory with the place, and the record.
void PaintRankShort(Painter &p, const View &v, const char *title, const LeagueRanked &rk, int x, int y, int w, int h)
{
	PaintGlassCard(p, x, y, w, h);
	const int emblem = std::min(96, h - 28), ex = x + kCardPad, ey = y + (h - emblem) / 2, tx = ex + emblem + 20, tw = x + w - kCardPad - tx;
	const bool placed = v.meLoaded && rk.present && rk.placementLeft <= 0 && rk.tier != LeagueTier::None;
	if (!v.meLoaded) {
		PaintSkeleton(p, ex, ey, emblem, emblem);
		PaintSkeleton(p, tx, y + 20, tw / 2, 14);
		PaintSkeleton(p, tx, y + h / 2 - 10, tw * 2 / 3, 22);
		return;
	}
	DrawLeagueEmblem(p, ex, ey, emblem, placed ? rk.tier : LeagueTier::None);
	const int top = y + (h - 98) / 2;
	PaintSectionLabel(p, tx, top, tw, 22, title);
	const std::string name = placed ? (LeagueTierHasDivisions(rk.tier) ? LeagueRankLabel(rk.tier, rk.division) : LeagueTierPlaced(rk.tier, rk.position)) : Tr(rk.present ? "Placement" : "Not played");
	int size = 28;
	SelectObject(p.dc, BrandFont(BrandFace::Display, size, p.s));
	while (size > 20 && RawWidth(p, name) > tw) SelectObject(p.dc, BrandFont(BrandFace::Display, size -= 2, p.s));
	TextAsIs(p, tx, top + 24, tw, 34, name, placed ? LeagueTierInk(rk.tier) : pal::textDim);
	p.Font(3);
	std::string line;
	if (placed) line = TrFmt("%s Glory", {Grouped(static_cast<uint64_t>(std::max(0, rk.glory)))}) + (rk.position > 0 ? "  \xC2\xB7  #" + std::to_string(rk.position) : "");
	else if (rk.present) line = rk.placementLeft == 1 ? Tr("1 placement game left") : TrFmt("%s placement games left", {std::to_string(std::max(1, rk.placementLeft))});
	TextAsIs(p, tx, top + 58, tw, 20, line, pal::text);
	if (rk.present && rk.wins + rk.losses > 0) {
		TextAsIs(p, tx, top + 78, tw, 20, std::to_string(rk.wins) + "\xE2\x80\x93" + std::to_string(rk.losses) + "  \xC2\xB7  " + Percent(LeagueWinRate(rk.wins, rk.losses)), pal::textDim);
	}
}

// The last games, one line each: a click opens its page with every number of it.
constexpr int kLineGap = 8, kLinesPad = 12, kLineLeast = 62;

void PaintLastGames(Painter &p, const View &v, const Card &c, int x, int y, int w, int h)
{
	PaintGlassCard(p, x, y, w, h);
	PaintCardTitle(p, x, y, w, "Last games");
	const int top = y + kCardHead, room = h - kCardHead - kLinesPad;
	if (v.recent.empty()) {
		PaintNothing(p, x, top, w, room, "battle", c.readable ? "No games recorded yet." : kDash);
		return;
	}
	const int all = static_cast<int>(kGamesKept);
	int gap = kLineGap, lineH = std::min(kGameLineH, (room - (all - 1) * gap) / all);
	if (lineH < kLineLeast) {
		gap = 4;
		lineH = std::max(kLineLeast, (room - (all - 1) * gap) / all);
	}
	const int rows = std::min(static_cast<int>(v.recent.size()), (room + gap) / (lineH + gap));
	for (int i = rows; i < all && (i + 1) * (lineH + gap) - gap <= room; i++) PaintTint(p, x + kLinesPad, top + i * (lineH + gap), w - 2 * kLinesPad, lineH, pal::text, 6);
	for (int i = 0; i < rows; i++) PaintGameLine(p, x + kLinesPad, top + i * (lineH + gap), w - 2 * kLinesPad, lineH, v.recent[i].line, kActGame, v.recent[i].row, v.mouseX, v.mouseY);
}

// The tiles leave their room to the last games on a short screen.
constexpr int kLinesLeast = kCardHead + kLinesPad + static_cast<int>(kGamesKept) * (kGameLineMinH + 4);

void PaintGeneralTab(Painter &p, const View &v, const Card &c, const Area &a, const Frame &f)
{
	const bool tiles = f.bottom - f.lowerY >= kLinesLeast;
	if (tiles) PaintTiles(p, v, c, a, f);
	const int y = tiles ? f.lowerY : f.tilesY, h = f.bottom - y, side = a.wide ? std::max(340, std::min(480, a.w * 27 / 100)) : 0;
	PaintLastGames(p, v, c, a.x, y, side ? a.w - side - kGap : a.w, h);
	if (!side) return;
	const int x = a.x + a.w - side;
	int top = y;
	if (v.linked || v.pub.on) {
		const int rankH = std::min(140, (h - kGap) / 2);
		PaintRankShort(p, v, "Ranked 1 vs 1", v.me.ranked, x, top, side, rankH);
		PaintRankShort(p, v, "Ranked 2 vs 2", v.me.ranked2v2, x, top + rankH + kGap, side, rankH);
		top += 2 * (rankH + kGap);
	}
	if (y + h - top >= 130) PaintSummary(p, v, c, x, top, side, y + h - top);
}

std::string DateText(const GameRow &g)
{
	char buf[32];
	sprintf_s(buf, "%02d/%02d/%04d %02d:%02d", g.day, g.month, g.year, g.hour, g.minute);
	return buf;
}

std::string AgeText(const View &v, const GameRow &g)
{
	if (!v.todayYear) return DateText(g).substr(0, 10);
	return MatchAgeText(MatchAgeOf(g.year, g.month, g.day, v.todayYear, v.todayMonth, v.todayDay));
}

std::string OneDecimal(double value)
{
	const long long tenths = static_cast<long long>(std::max(0.0, value) * 10 + 0.5);
	// The decimal mark of the player's language.
	return TrFmt("%s.%s", {Grouped(static_cast<uint64_t>(tenths / 10)), std::to_string(tenths % 10)});
}

std::string MetricText(int metric, double value)
{
	switch (metric) {
	case kMetricKillsPerLoss: return OneDecimal(value);
	case kMetricDuration: return Duration(static_cast<uint32_t>(std::max(0.0, value) * 60000 + 0.5));
	default: return Grouped(static_cast<uint64_t>(std::max(0.0, value) + 0.5));
	}
}

const char *const kMetricShort[kMetricCount] = {"Kills", "Losses", "K/L ratio", "Army", "Gold", "Duration"};
const char *const kMetricLong[kMetricCount] = {"Kills", "Losses", "Kills per loss", "Largest army", "Gold", "Duration"};

COLORREF ResultColor(MatchResult r) { return r == kMatchWon ? kWonColor : r == kMatchLost ? kLostColor : kAbandonedColor; }
const char *ResultText(MatchResult r) { return r == kMatchWon ? "Victory" : r == kMatchLost ? "Defeat" : "Abandoned"; }

std::string CivText(const GameRow &g) { return g.civ.empty() ? Tr("Unknown") : g.civ; }
std::string ModeText(const GameRow &g) { return GameModeText(g); }

std::vector<MatchFacts> FactsOfCard(const Card &c)
{
	std::vector<MatchFacts> out;
	out.reserve(c.games.size());
	for (const GameRow &g : c.games) out.push_back(FactsOf(g));
	return out;
}

// The civilization whose games the chart and the history show: the one chosen in the civilizations tab, every one elsewhere.
int ShownCiv(const View &v)
{
	if (ShownTab(v) != kTabCivs || v.civ == kCivAll) return kCivAll;
	return CivKnown(v, v.civ) ? v.civ : kCivAll;
}

int SegmentsWidth(Painter &p, const std::vector<std::string> &labels)
{
	p.Font(3);
	int w = 0;
	for (const std::string &l : labels) w += p.TextWidth(l) + 2 * kSegPad;
	return w;
}

// Translated labels side by side in a row as wide as `w`, the room left over shared between them. A click gives the label's position, or
// its value in `args`.
void PaintSegments(Painter &p, int x, int y, int w, const std::vector<std::string> &labels, int selected, int action, int mx, int my,
	const std::vector<int> *args = nullptr)
{
	const int n = static_cast<int>(labels.size());
	if (!n) return;
	p.Font(3);
	std::vector<int> widths;
	int natural = 0;
	for (const std::string &l : labels) {
		widths.push_back(p.TextWidth(l) + 2 * kSegPad);
		natural += widths.back();
	}
	const int extra = std::max(0, w - natural);
	int bx = x;
	for (int i = 0; i < n; i++) {
		const int bw = i == n - 1 ? x + w - bx : widths[i] + extra / n;
		const bool on = i == selected;
		const bool hot = !on && p.Hover(bx, y, bw, kSegH, mx, my);
		p.WellSegment(bx, y, bw, kSegH, on, hot);
		p.Text(bx + 2, y, bw - 4, kSegH, labels[i], on || hot ? pal::text : pal::textDim, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		if (!on) p.AddHit(bx, y, bw, kSegH, action, args && i < static_cast<int>(args->size()) ? (*args)[i] : i);
		bx += bw - 1;
	}
}

std::vector<std::string> Translated(std::initializer_list<const char *> keys)
{
	std::vector<std::string> out;
	for (const char *k : keys) out.push_back(Tr(k));
	return out;
}

// The games of the evolution, newest first, and its limits: their order, the oldest at 0.
std::vector<size_t> EvolutionGames(const View &v, const std::vector<MatchFacts> &facts)
{
	const size_t limit = v.chartRange == kRange20 ? 20 : v.chartRange == kRange50 ? 50 : 0;
	const std::vector<int> modes = ChartModes(v);
	const bool known = std::find(modes.begin(), modes.end(), v.chartMode) != modes.end();
	return MatchSelect(facts, known ? static_cast<MatchMode>(v.chartMode) : kModeAll, kOutcomeAll, limit, ShownCiv(v));
}

void PaintEvolution(Painter &p, const View &v, const Card &c, const Box &b)
{
	PaintGlassCard(p, b.x, b.y, b.w, b.h);
	const int x0 = b.x + kCardPad, inner = b.w - kCardPad * 2, right = x0 + inner;
	if (c.games.empty()) {
		PaintCardTitle(p, b.x, b.y, b.w, "Evolution");
		PaintNothing(p, b.x, b.y + kCardHead, b.w, b.h - kCardHead, "scroll", c.readable ? "No games yet" : kDash);
		return;
	}
	// The mode follows the title, and the metrics and how many games take the row under it.
	static const char *const kModeLabels[] = {"All games", "Single player", "Multiplayer", "Ranked", "Tournament"};
	const std::vector<int> modeArgs = ChartModes(v), metricArgs = ChartMetrics(v);
	std::vector<std::string> modes, metrics;
	for (int m : modeArgs) modes.push_back(Tr(kModeLabels[m]));
	for (int m : metricArgs) metrics.push_back(Tr(kMetricShort[m]));
	const auto at = [](const std::vector<int> &list, int value) {
		const auto it = std::find(list.begin(), list.end(), value);
		return it == list.end() ? 0 : static_cast<int>(it - list.begin());
	};
	const int metricAt = at(metricArgs, v.metric), modeW = std::min(inner, SegmentsWidth(p, modes));
	if (modeW + 130 <= inner) PaintCardTitle(p, b.x, b.y, b.w - modeW - 10, "Evolution");
	PaintSegments(p, right - modeW, b.y + 11, modeW, modes, at(modeArgs, v.chartMode), kActChartMode, v.mouseX, v.mouseY, &modeArgs);
	const std::vector<std::string> ranges = Translated({"Last 20", "Last 50", "All games"});
	const int rangeW = SegmentsWidth(p, ranges), metricsW = SegmentsWidth(p, metrics), segY = b.y + kCardHead;
	const bool oneRow = metricsW + rangeW + 20 <= inner;
	PaintSegments(p, x0, segY, oneRow ? metricsW : inner, metrics, metricAt, kActMetric, v.mouseX, v.mouseY, &metricArgs);
	const int rangeY = oneRow ? segY : segY + kSegH + 6;
	PaintSegments(p, right - rangeW, rangeY, rangeW, ranges, v.evolution.zoom.Set() ? -1 : v.chartRange, kActChartRange, v.mouseX, v.mouseY);

	const std::vector<MatchFacts> facts = FactsOfCard(c);
	const std::vector<size_t> shown = EvolutionGames(v, facts);
	const int n = static_cast<int>(shown.size());
	const MatchMetric metric = static_cast<MatchMetric>(metricArgs[metricAt]);
	// Whole numbers for the axis: the ratio by hundredths, the duration by minutes.
	const double scale = metric == kMetricKillsPerLoss ? 100 : 1;
	ChartSeries line;
	line.color = RGB(0xe8, 0xa4, 0x5c);
	line.thick = true;
	std::vector<double> values;
	const auto gameAt = [&](int64_t i) { return shown[static_cast<size_t>(std::max<int64_t>(0, std::min<int64_t>(n - 1, n - 1 - i)))]; };
	for (int i = 0; i < n; i++) {
		const size_t game = gameAt(i);
		values.push_back(MatchMetricValue(facts[game], metric));
		line.points.push_back({i, static_cast<int>(values.back() * scale + 0.5)});
	}
	const ChartSpan limits = EvolutionLimits(v), part = ChartShown(v.evolution, limits);
	// The victories, while there are few enough games to tell them apart.
	if (part.to - part.from < 60) {
		for (int i = 0; i < n; i++) {
			if (MatchResultOf(facts[gameAt(i)]) == kMatchWon) line.marks.push_back(line.points[i]);
		}
	}
	ChartSpec spec;
	spec.x = b.x + 6;
	spec.y = rangeY + kSegH + 4;
	spec.w = b.w - 12;
	spec.h = b.y + b.h - 6 - spec.y;
	spec.limits = limits;
	spec.minSpan = 2;
	spec.view = &v.evolution;
	spec.action = kActPlot;
	spec.atText = [&](int64_t i) { return n ? DateText(c.games[gameAt(i)]).substr(0, 10) : std::string(); };
	spec.valueText = [&](int value) { return MetricText(metric, value / scale); };
	spec.holds = false;
	spec.ruled = n > 0;
	spec.rule = static_cast<int>(MatchAverage(values) * scale + 0.5);
	spec.markName = Tr("Victories") + "  \xC2\xB7  " + TrFmt("Average %s", {MetricText(metric, spec.rule / scale)});
	spec.empty = Tr(n == 1 ? "One more game and your evolution shows here." : "No games in this filter.");
	spec.emptyArt = "standard";
	spec.tip = [&](int64_t i) {
		std::vector<std::pair<std::string, COLORREF>> told;
		if (!n) return told;
		const size_t game = gameAt(i);
		const GameRow &g = c.games[game];
		const MatchResult r = MatchResultOf(facts[game]);
		told.push_back({DateText(g) + "  \xC2\xB7  " + Tr(ResultText(r)), r == kMatchAbandoned ? pal::textDim : Mix(ResultColor(r), RGB(255, 255, 255), 0.35f)});
		told.push_back({CivText(g) + " \xC2\xB7 " + ModeText(g), pal::text});
		told.push_back({Tr(kMetricLong[metric]) + ": " + MetricText(metric, MatchMetricValue(facts[game], metric)), pal::text});
		told.push_back({TrFmt("Kills %s \xC2\xB7 Losses %s", {Grouped(g.kills), Grouped(g.losses)}) + " \xC2\xB7 " + Duration(g.durationMs), pal::textDim});
		return told;
	};
	spec.mx = v.mouseX;
	spec.my = v.mouseY;
	PaintLineChart(p, spec, {line});
}

int ChipWidth(Painter &p)
{
	p.Font(3);
	int w = 0;
	for (MatchResult r : {kMatchWon, kMatchLost, kMatchAbandoned}) w = std::max(w, p.TextWidth(Tr(ResultText(r))));
	return w + 14;
}

void PaintChip(Painter &p, int x, int y, int w, int h, MatchResult r)
{
	const COLORREF bg = r == kMatchWon ? RGB(46, 70, 34) : r == kMatchLost ? pal::redPressed : pal::button;
	const COLORREF fg = r == kMatchWon ? RGB(170, 220, 140) : r == kMatchLost ? pal::onRed : pal::textDim;
	PaintBadge(p, x, y, w, h, ResultText(r), bg, fg);
}

// The columns of a table of the statistics, from (x, w): the first with what the rest leave, the numbers at the right of theirs.
constexpr int kTableHeadH = 40, kTableRowH = 48;

struct Column {
	const char *title;
	int w;
	bool number;
	// Which of the row's values it shows, for a table that leaves columns out.
	int value = 0;
};

std::vector<TableTitle> ColumnsOf(const std::vector<Column> &columns, size_t first, int x, int w)
{
	int taken = 0;
	for (const Column &c : columns) taken += c.w + kTableGap;
	std::vector<TableTitle> out;
	for (size_t i = 0; i < columns.size(); i++) {
		const int cw = i == first ? std::max(60, w - taken + kTableGap + columns[i].w) : columns[i].w;
		out.push_back({Tr(columns[i].title), x, cw, columns[i].number});
		x += cw + kTableGap;
	}
	return out;
}

void PaintHero(Painter &p, const std::string &civ, int x, int y, int rowH) { DrawGameArt(p, x, y + 4, rowH - 8, CivPortrait(civ)); }

// Every game of the player, by pages.
void PaintHistory(Painter &p, const View &v, const Card &c, const Box &b)
{
	PaintGlassCard(p, b.x, b.y, b.w, b.h);
	PaintCardTitle(p, b.x, b.y, b.w, "Match history");
	const int x0 = b.x + kCardPad, inner = b.w - kCardPad * 2;
	if (c.games.empty()) {
		PaintNothing(p, b.x, b.y + kCardHead, b.w, b.h - kCardHead, "battle", c.readable ? "No games recorded yet." : kDash);
		return;
	}
	const std::vector<std::string> outcomes = Translated({"All games", "Victories", "Defeats"});
	const int segW = SegmentsWidth(p, outcomes);
	PaintSegments(p, x0 + inner - segW, b.y + 11, segW, outcomes, v.outcome, kActOutcome, v.mouseX, v.mouseY);
	const std::vector<MatchFacts> facts = FactsOfCard(c);
	const std::vector<size_t> rows = MatchSelect(facts, kModeAll, static_cast<MatchOutcome>(v.outcome), 0, kCivAll);
	const int headY = b.y + kCardHead, listY = headY + kTableHeadH;
	const ListPage page = PageOf(v, kListHistory, static_cast<int>(rows.size()), b.y + b.h - listY, kTableRowH);
	const int chipW = ChipWidth(p);
	const int wordW = inner < 760 ? 100 : 130;
	std::vector<Column> columns = {{"Result", chipW, false}, {"Civilization", 0, false}, {"Mode", wordW, false, 0}, {"Date", wordW, false, 1}, {"Duration", 80, true, 2}, {"Kills", 70, true, 3}, {"Losses", 70, true, 4}, {"Largest army", 120, true, 5}, {"Gold", 90, true, 6}};
	// The civilization keeps room for its name: these leave the table first.
	for (const char *less : {"Gold", "Largest army", "Losses", "Mode"}) {
		if (ColumnsOf(columns, 1, x0, inner)[1].w >= 170) break;
		columns.erase(std::find_if(columns.begin(), columns.end(), [&](const Column &c) { return !std::strcmp(c.title, less); }));
	}
	const std::vector<TableTitle> cells = ColumnsOf(columns, 1, x0, inner);
	PaintTableTitles(p, cells, b.x, headY, b.w, kTableHeadH);
	if (rows.empty()) PaintNothing(p, b.x, listY, b.w, b.y + b.h - listY, "battle", "No games in this filter.");
	for (int i = page.first; i < page.last; i++) {
		const int game = static_cast<int>(rows[i]), y = listY + (i - page.first) * kTableRowH;
		const GameRow &g = c.games[game];
		if (p.Hover(b.x + 1, y, b.w - 2, kTableRowH, v.mouseX, v.mouseY)) p.Fill(b.x + 1, y, b.w - 2, kTableRowH, pal::raised);
		if (i > page.first) p.Fill(x0, y, inner, 1, pal::hairline);
		PaintChip(p, cells[0].x, y + 11, chipW, kTableRowH - 22, MatchResultOf(facts[game]));
		PaintHero(p, g.civId, cells[1].x, y, kTableRowH);
		const int heroW = GameArtWidth(kTableRowH - 8) + 12;
		p.Font(1);
		TextAsIs(p, cells[1].x + heroW, y, cells[1].w - heroW, kTableRowH, CivText(g), g.civ.empty() ? kMuted : pal::text);
		p.Font(3);
		const std::string values[] = {ModeText(g), AgeText(v, g), Duration(g.durationMs), Grouped(g.kills), Grouped(g.losses), Grouped(g.armyMax), Grouped(g.gold)};
		for (size_t k = 2; k < cells.size(); k++) {
			TextAsIs(p, cells[k].x, y, cells[k].w, kTableRowH, values[columns[k].value], columns[k].value == 3 ? pal::text : pal::textDim, (cells[k].right ? DT_RIGHT : DT_LEFT) | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		}
		const size_t date = columns[2].value == 1 ? 2 : 3;
		HoverTip(p, cells[date].x, y, cells[date].w, kTableRowH, v.mouseX, v.mouseY, DateText(g), "");
		p.AddHit(b.x + 1, y, b.w - 2, kTableRowH, kActGame, game);
	}
	PaintFreeRows(p, b.x + 1, listY, b.w - 2, b.y + b.h - 4, kTableRowH, page.last - page.first, page.pager.pages);
	PaintListPager(p, v, kListHistory, page, b.x, b.y, b.w, b.h);
}

void PaintHistoryTab(Painter &p, const View &v, const Card &c, const Area &a, const Frame &f)
{
	const int top = f.tilesY, h = f.bottom - top;
	if (a.w >= 1500 || h < 560) {
		// Side by side, for more rows on a wide or a short screen.
		const int chart = a.w * 40 / 100;
		PaintEvolution(p, v, c, {a.x, top, chart, h});
		PaintHistory(p, v, c, {a.x + chart + kGap, top, a.w - chart - kGap, h});
		return;
	}
	const int chart = std::max(236, h * 42 / 100);
	PaintEvolution(p, v, c, {a.x, top, a.w, chart});
	PaintHistory(p, v, c, {a.x, top + chart + kGap, a.w, h - chart - kGap});
}

// The civilizations tab: every one played side by side, and at the right the one chosen, or all of them: what a game with it averages and
// how those games have gone.
std::string CivNameOf(const View &v, const Card &c, int race)
{
	if (race == kCivAll) return Tr("All civilizations");
	for (const PublicCiv &pc : v.pub.civs) {
		if (pc.race == race && !pc.name.empty()) return pc.name;
	}
	for (const GameRow &g : c.games) {
		if (g.race == race && !g.civ.empty()) return g.civ;
	}
	return Tr("Unknown");
}

// The league's id of one, for its picture.
std::string CivIdOf(const View &v, const Card &c, int race)
{
	for (const PublicCiv &pc : v.pub.civs) {
		if (pc.race == race) return pc.id;
	}
	for (const GameRow &g : c.games) {
		if (g.race == race) return g.civId;
	}
	return std::string();
}

// The civilizations of the tab: those of the player's own games, or those the league has figures of.
std::vector<int> CivsOf(const View &v, const std::vector<MatchFacts> &facts)
{
	if (!v.pub.on) return MatchCivsPlayed(facts);
	std::vector<int> out;
	for (const PublicCiv &pc : v.pub.civs) out.push_back(pc.race);
	return out;
}

MatchCivRecord RecordOf(const View &v, const std::vector<MatchFacts> &facts, int race)
{
	if (!v.pub.on) return MatchCivRecordOf(facts, race);
	if (race == kCivAll) return v.pub.all;
	for (const PublicCiv &pc : v.pub.civs) {
		if (pc.race == race) return pc.record;
	}
	return MatchCivRecord();
}

std::string Rounded(double value) { return Grouped(static_cast<uint64_t>(std::max(0.0, value) + 0.5)); }

SummaryRows PublicSummaryRows(const View &v)
{
	const MatchCivRecord &all = v.pub.all;
	SummaryRows rows;
	if (all.games > 0) rows.push_back({"Average duration", Duration(static_cast<uint32_t>(all.minutes * 60000 + 0.5))});
	if (all.ran > 0) {
		rows.push_back({"Kills per game", Rounded(all.kills1)});
		rows.push_back({"Average damage", Rounded(all.damageDealt)});
		rows.push_back({"Gold per game", Rounded(all.gold)});
	}
	return rows;
}

std::string CivFiguresNote(const View &v, const MatchCivRecord &r)
{
	// The league's figures come from the games whose report had them.
	if (v.pub.on) {
		if (r.ran >= r.games) return std::string();
		return r.ran == 1 ? TrFmt("The averages come from 1 of the %s games.", {Grouped(r.games)})
						  : TrFmt("The averages come from %s of the %s games.", {Grouped(r.ran), Grouped(r.games)});
	}
	std::string note = Tr("The averages leave out the abandoned games.");
	if (r.scriptGames) {
		note += " " + (r.scriptGames == 1 ? Tr("In 1 game the map's script counted the kills and deaths.")
										  : TrFmt("In %s games the map's script counted the kills and deaths.", {Grouped(r.scriptGames)}));
	}
	return note;
}

// The figures of a game with the civilization. The league keeps neither the food nor the gold spent nor the best unit, and another
// player's figures that it has none of are left out.
SummaryRows CivFigureRows(const View &v, const Card &c, const MatchCivRecord &r)
{
	auto average = [&](double value) { return r.ran ? Rounded(value) : std::string(kDash); };
	if (v.pub.on) {
		SummaryRows rows;
		if (r.ran) {
			rows = {{"Kills", average(r.kills1)}, {"Losses", average(r.deaths1)}, {"Damage dealt", average(r.damageDealt)},
				{"Damage taken", average(r.damageTaken)}, {"Gold gathered", average(r.gold)}, {"Units produced", average(r.produced)}};
			if (r.army > 0) rows.push_back({"Largest army", average(r.army)});
		}
		if (r.games) rows.push_back({"Duration", Duration(static_cast<uint32_t>(r.minutes * 60000 + 0.5))});
		return rows;
	}
	std::string best = kDash;
	if (r.bestGame >= 0 && !c.games[r.bestGame].bestUnit.empty()) {
		best = TrFmt("%s \xC2\xB7 level %s", {c.games[r.bestGame].bestUnit, std::to_string(r.bestLevel)});
	}
	return {
		{"Kills", average(r.kills1)},
		{"Losses", average(r.deaths1)},
		{"Damage dealt", average(r.damageDealt)},
		{"Damage taken", average(r.damageTaken)},
		{"Gold gathered", average(r.gold)},
		{"Food", average(r.food)},
		{"Units produced", average(r.produced)},
		{"Largest army", average(r.army)},
		{"Duration", r.ran ? Duration(static_cast<uint32_t>(r.minutes * 60000 + 0.5)) : std::string(kDash)},
		{"Best unit", best},
	};
}

// The one chosen: its hero over its land, how many games it has won, and what one of them averages.
void PaintCivCard(Painter &p, const View &v, const Card &c, const MatchCivRecord &r, int shown, const Box &b)
{
	PaintGlassCard(p, b.x, b.y, b.w, b.h);
	const std::string id = shown == kCivAll ? c.favoriteCivId : CivIdOf(v, c, shown);
	const int heroH = std::min(170, b.h * 42 / 100), art = heroH - 32, aw = GameArtWidth(art), tx = b.x + kCardPad + aw + 22, tw = b.x + b.w - kCardPad - tx;
	DrawCivLandscape(p, b.x + 1, b.y + 1, b.w - 2, heroH, id, LandscapeLook::Hall);
	DrawGameArt(p, b.x + kCardPad, b.y + 16, art, shown == kCivAll ? "standard" : CivPortrait(id));
	const int ty = b.y + (heroH - 92) / 2;
	int size = 34;
	const std::string name = CivNameOf(v, c, shown);
	SelectObject(p.dc, BrandFont(BrandFace::Display, size, p.s));
	while (size > 22 && RawWidth(p, name) > tw) SelectObject(p.dc, BrandFont(BrandFace::Display, size -= 2, p.s));
	TextAsIs(p, tx, ty, tw, 42, name, pal::text);
	p.Font(1);
	const std::string score = r.games ? std::to_string(r.wins) + "\xE2\x80\x93" + std::to_string(r.games - r.wins) + "  \xC2\xB7  " + Percent(r.winPercent) : std::string(kDash);
	TextAsIs(p, tx, ty + 44, tw, 26, score, pal::text);
	if (r.games) {
		const int bw = tw * r.wins / r.games;
		p.Fill(tx, ty + 78, tw, 7, pal::red);
		p.Fill(tx, ty + 78, bw, 7, pal::ok);
	}
	const std::string note = CivFiguresNote(v, r);
	if (!note.empty()) HoverTip(p, b.x, b.y, b.w, b.h, v.mouseX, v.mouseY, Tr("Per game"), note);
	const SummaryRows rows = CivFigureRows(v, c, r);
	const int top = b.y + heroH + 10, h = b.y + b.h - 8 - top, x0 = b.x + kCardPad, inner = b.w - 2 * kCardPad, half = static_cast<int>(rows.size() + 1) / 2;
	if (inner < 480) {
		PaintRows(p, rows, x0, top, inner, h);
		return;
	}
	const int colW = (inner - 30) / 2, rowH = std::min(40, h / std::max(1, half));
	PaintRows(p, {rows.begin(), rows.begin() + half}, x0, top, colW, half * rowH);
	PaintRows(p, {rows.begin() + half, rows.end()}, x0 + colW + 30, top, colW, static_cast<int>(rows.size() - half) * rowH);
}

// Every civilization played, under all of them together; a row chooses it.
void PaintCivTable(Painter &p, const View &v, const Card &c, const std::vector<MatchFacts> &facts, const std::vector<int> &civs, int shown, const Box &b)
{
	PaintGlassCard(p, b.x, b.y, b.w, b.h);
	PaintCardTitle(p, b.x, b.y, b.w, "By civilization");
	if (civs.empty()) {
		PaintNothing(p, b.x, b.y + kCardHead, b.w, b.h - kCardHead, "standard", c.readable ? "No games recorded yet." : kDash);
		return;
	}
	std::vector<int> rows = {kCivAll};
	rows.insert(rows.end(), civs.begin(), civs.end());
	const int x0 = b.x + kCardPad, inner = b.w - kCardPad * 2, headY = b.y + kCardHead, listY = headY + kTableHeadH;
	const ListPage page = PageOf(v, kListCivs, static_cast<int>(rows.size()), b.y + b.h - listY, kTableRowH);
	std::vector<Column> columns = {{"Civilization", 0, false}, {"Games", 80, true}, {"Wins", 70, true}, {"K/D", 60, true}};
	if (inner >= 700) columns.push_back({"Average damage", 140, true});
	if (inner >= 860) columns.push_back({"Average duration", 140, true});
	const std::vector<TableTitle> cells = ColumnsOf(columns, 0, x0, inner);
	PaintTableTitles(p, cells, b.x, headY, b.w, kTableHeadH);
	for (int i = page.first; i < page.last; i++) {
		const int race = rows[i], y = listY + (i - page.first) * kTableRowH;
		const MatchCivRecord r = RecordOf(v, facts, race);
		const bool on = race == shown;
		if (on) p.Fill(b.x + 1, y, b.w - 2, kTableRowH, pal::selected);
		else if (p.Hover(b.x + 1, y, b.w - 2, kTableRowH, v.mouseX, v.mouseY)) p.Fill(b.x + 1, y, b.w - 2, kTableRowH, pal::raised);
		if (on) p.Fill(b.x + 1, y, 3, kTableRowH, pal::red);
		if (i > page.first) p.Fill(x0, y, inner, 1, pal::hairline);
		const int heroW = GameArtWidth(kTableRowH - 8) + 12;
		if (race == kCivAll) DrawGameArt(p, cells[0].x, y + 4, kTableRowH - 8, "standard");
		else PaintHero(p, CivIdOf(v, c, race), cells[0].x, y, kTableRowH);
		p.Font(1);
		TextAsIs(p, cells[0].x + heroW, y, cells[0].w - heroW, kTableRowH, CivNameOf(v, c, race), race == kCivUnknown ? kMuted : pal::text);
		// The league has the duration of every game, and the kills of those with figures.
		const bool timed = v.pub.on ? r.games > 0 : r.ran > 0;
		const std::string values[5] = {Grouped(r.games), Percent(r.winPercent), !v.pub.on || r.ran ? OneDecimal(r.killRatio) : std::string(kDash),
			r.ran ? Rounded(r.damageDealt) : std::string(kDash), timed ? Duration(static_cast<uint32_t>(r.minutes * 60000 + 0.5)) : std::string(kDash)};
		p.Font(3);
		for (size_t k = 1; k < cells.size(); k++) {
			TextAsIs(p, cells[k].x, y, cells[k].w, kTableRowH, values[k - 1], k == 2 ? pal::text : pal::textDim, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		}
		p.AddHit(b.x + 1, y, b.w - 2, kTableRowH, kActCiv, race);
	}
	PaintFreeRows(p, b.x + 1, listY, b.w - 2, b.y + b.h - 4, kTableRowH, page.last - page.first, page.pager.pages);
	PaintListPager(p, v, kListCivs, page, b.x, b.y, b.w, b.h);
}

void PaintCivsTab(Painter &p, const View &v, const Card &c, const Area &a, const Frame &f)
{
	const std::vector<MatchFacts> facts = FactsOfCard(c);
	const std::vector<int> civs = CivsOf(v, facts);
	const int shown = ShownCiv(v), top = f.tilesY, h = f.bottom - top, left = (a.w - kGap) * 54 / 100, x = a.x + left + kGap, w = a.w - left - kGap;
	PaintCivTable(p, v, c, facts, civs, shown, {a.x, top, left, h});
	const int chart = std::max(230, h * 46 / 100), card = h - chart - kGap;
	PaintCivCard(p, v, c, RecordOf(v, facts, shown), shown, {x, top, w, card});
	PaintEvolution(p, v, c, {x, top + card + kGap, w, chart});
}

std::string DayText(int64_t atMs)
{
	const time_t t = static_cast<time_t>(atMs / 1000);
	tm local = {};
	if (atMs <= 0 || localtime_s(&local, &t) != 0) return std::string();
	char buf[32];
	sprintf_s(buf, "%02d/%02d/%04d", local.tm_mday, local.tm_mon + 1, local.tm_year + 1900);
	return buf;
}

std::string SignedText(int value) { return (value > 0 ? "+" : value < 0 ? "\xE2\x88\x92" : "") + Grouped(static_cast<uint64_t>(value < 0 ? -value : value)); }

// The Glory after each game of the season once placed, each queue a line of its own.
const COLORREF kGloryInk[2] = {RGB(0xe8, 0xa4, 0x5c), RGB(0xd9, 0x4a, 0x4a)};

struct GloryLines {
	bool has[2] = {}, shown[2] = {};
	// By their day, so that both queues share the line of time; a server that sent no days leaves only their order.
	bool dated = true;
	ChartSpan limits;
	// Those in the limits, from the one the player came into them with.
	std::vector<ChartPoint> points[2];
};

GloryLines GloryLinesOf(const View &v)
{
	GloryLines g;
	const LeagueRanked *ranks[2] = {&v.me.ranked, &v.me.ranked2v2};
	for (int q = 0; q < 2; q++) {
		g.has[q] = !ranks[q]->gloryHistory.empty();
		g.shown[q] = g.has[q] && !(v.gloryHidden & (1 << q));
	}
	// A queue stays hidden only while the other one shows.
	if (!g.shown[0] && !g.shown[1]) g.shown[g.has[0] ? 0 : 1] = g.has[0] || g.has[1];
	int64_t first = INT64_MAX, last = 0;
	size_t most = 0;
	for (int q = 0; q < 2; q++) {
		if (!g.shown[q]) continue;
		for (const LeagueGloryPoint &pt : ranks[q]->gloryHistory) g.dated = g.dated && pt.at > 0;
		first = std::min(first, ranks[q]->gloryHistory.front().at);
		last = std::max(last, ranks[q]->gloryHistory.back().at);
		most = std::max(most, ranks[q]->gloryHistory.size());
	}
	if (!most) return g;
	if (!g.dated) g.limits = {0, static_cast<int64_t>(most) - 1};
	else {
		g.limits = {first, last};
		if (v.gloryRange < 2) {
			g.limits.to = std::max(last, static_cast<int64_t>(std::time(nullptr)) * 1000);
			g.limits.from = std::max(first, g.limits.to - (v.gloryRange == 0 ? 7 : 30) * int64_t{86400000});
		}
	}
	for (int q = 0; q < 2; q++) {
		if (!g.shown[q]) continue;
		const std::vector<LeagueGloryPoint> &all = ranks[q]->gloryHistory;
		for (size_t i = 0; i < all.size(); i++) {
			const int64_t at = g.dated ? all[i].at : static_cast<int64_t>(i);
			if (at >= g.limits.from) g.points[q].push_back({at, all[i].glory});
			else if (i + 1 < all.size() && all[i + 1].at >= g.limits.from) g.points[q].push_back({g.limits.from, all[i].glory});
		}
	}
	return g;
}

void PaintGloryChart(Painter &p, const View &v, int x, int y, int w, int h)
{
	PaintGlassCard(p, x, y, w, h);
	const int ix = x + kLeaguePad, iw = w - 2 * kLeaguePad;
	if (!v.meLoaded) {
		PaintSectionLabel(p, ix, y + 16, iw, 22, "Glory over time");
		PaintSkeleton(p, ix, y + 64, iw, std::max(0, h - 110));
		return;
	}
	static const char *const kQueueNames[2] = {"1 vs 1", "2 vs 2"};
	const GloryLines g = GloryLinesOf(v);
	if (!g.has[0] && !g.has[1]) {
		// A server before the history sends nothing to tell.
		PaintSectionLabel(p, ix, y + 16, iw, 22, "Glory over time");
		PaintNothing(p, x, y + 52, w, h - 52, "medal", v.me.ranked.gloryKnown ? "No ranked games this season yet." : kDash);
		return;
	}
	int titleW = iw;
	if (g.dated) {
		const std::vector<std::string> ranges = Translated({"7 days", "30 days", "Whole season"});
		const int segW = SegmentsWidth(p, ranges);
		titleW = iw - segW - 10;
		PaintSegments(p, ix + iw - segW, y + 12, segW, ranges, v.glory.zoom.Set() ? -1 : v.gloryRange, kActGloryRange, v.mouseX, v.mouseY);
	}
	PaintSectionLabel(p, ix, y + 16, titleW, 22, titleW >= 220 ? "Glory over time" : "Glory");
	// Which line is which queue and what each won or lost; a click hides or shows one.
	p.Font(3);
	int lx = ix;
	const int legendY = y + 46;
	std::vector<ChartSeries> series;
	for (int q = 0; q < 2; q++) {
		if (!g.has[q]) continue;
		const std::string name = Tr(kQueueNames[q]);
		const int delta = g.points[q].size() > 1 ? g.points[q].back().value - g.points[q].front().value : 0;
		const std::string change = g.points[q].size() > 1 ? SignedText(delta) : std::string();
		const int nameW = p.TextWidth(name), changeW = change.empty() ? 0 : RawWidth(p, change) + 8, itemW = 22 + nameW + changeW;
		const bool toggles = g.has[0] && g.has[1], hot = toggles && p.Hover(lx - 4, legendY - 2, itemW + 8, 22, v.mouseX, v.mouseY);
		if (g.shown[q]) p.Fill(lx, legendY + 8, 14, 3, kGloryInk[q]);
		else p.Frame(lx, legendY + 7, 14, 5, kGloryInk[q]);
		p.Text(lx + 22, legendY - 2, nameW + 2, 22, kQueueNames[q], g.shown[q] || hot ? pal::text : kMuted, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
		if (changeW) TextAsIs(p, lx + 22 + nameW + 8, legendY - 2, changeW, 22, change, delta > 0 ? pal::ok : delta < 0 ? pal::bad : kMuted, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
		if (toggles) p.AddHit(lx - 4, legendY - 2, itemW + 8, 22, kActGloryQueue, q);
		lx += itemW + 24;
		if (!g.shown[q]) continue;
		ChartSeries line;
		line.name = name;
		line.color = kGloryInk[q];
		line.thick = true;
		line.points = g.points[q];
		series.push_back(line);
	}
	ChartSpec spec;
	spec.x = x + 6;
	spec.y = y + 70;
	spec.w = w - 12;
	spec.h = y + h - 6 - spec.y;
	spec.limits = g.limits;
	spec.minSpan = g.dated ? kGloryMinSpan : 2;
	spec.view = &v.glory;
	spec.action = kActPlot;
	spec.arg = 1;
	spec.atText = [&](int64_t at) { return g.dated ? DayText(at) : TrFmt("Game %s", {std::to_string(at + 1)}); };
	spec.valueText = [](int value) { return Grouped(static_cast<uint64_t>(std::max(0, value))); };
	spec.holds = false;
	spec.fromZero = false;
	spec.empty = kDash;
	spec.mx = v.mouseX;
	spec.my = v.mouseY;
	PaintLineChart(p, spec, series);
}

void PaintDetail(Painter &p, const View &v, const Card &c, const Frame &f)
{
	const Area a = DetailArea(v);
	PaintIdentity(p, v, c, a, f);
	switch (ShownTab(v)) {
	case kTabLeague: PaintLeagueTab(p, v, a, f); break;
	case kTabCivs: PaintCivsTab(p, v, c, a, f); break;
	case kTabHistory: PaintHistoryTab(p, v, c, a, f); break;
	default: PaintGeneralTab(p, v, c, a, f); break;
	}
}

// Another player's profile while the league answers, or when it has nothing of them.
void PaintPublicPending(Painter &p, const View &v, const Card &c, const Frame &f)
{
	const Area a = DetailArea(v);
	PaintIdentity(p, v, c, a, f);
	const LeagueProfileState state = v.pub.state;
	if (state == LeagueProfileState::Loading || state == LeagueProfileState::None) {
		const bool tiles = f.bottom - f.lowerY >= kLinesLeast;
		const int tileW = (a.w - 5 * kTileGap) / 6, y = tiles ? f.lowerY : f.tilesY, side = std::max(340, std::min(480, a.w * 27 / 100));
		for (int i = 0; tiles && i < 6; i++) PaintSkeleton(p, a.x + i * (tileW + kTileGap), f.tilesY, tileW, f.tileH);
		PaintGlassCard(p, a.x, y, a.w - side - kGap, f.bottom - y);
		PaintGameLineBones(p, a.x + kLinesPad, y + kCardHead, a.w - side - kGap - 2 * kLinesPad, std::min(kGameLineH, (f.bottom - y - kCardHead - kLinesPad - 32) / 5), 5);
		for (int i = 0; i < 2; i++) PaintSkeleton(p, a.x + a.w - side, y + i * (140 + kGap), side, 140);
		return;
	}
	const int h = std::min(f.bottom - f.tilesY, 160);
	PaintGlassCard(p, a.x, f.tilesY, a.w, h);
	p.Font(0);
	p.TextWrapped(a.x + kLeaguePad, f.tilesY + 40, a.w - 2 * kLeaguePad, h - 60,
		state == LeagueProfileState::Missing ? "This player has no league games yet." : "Couldn't reach the league server. Check your connection and try again.",
		pal::textDim);
}

// The title with the way back at the top right and, for another player than the one in use, the button that changes to it. Another
// player's profile has only the way back, and says whose it is.
void PaintHeader(Painter &p, const View &v, const Frame &f)
{
	if (v.pub.on) {
		const int right = PaintHeaderActions(p, f.head, {{"Back", kActBack, true, true}}, v.mouseX, v.mouseY);
		const Card *c = SelectedCard(v);
		const bool ready = v.pub.state == LeagueProfileState::Ready;
		const int tab = ShownTab(v);
		p.raw = true;
		PaintScreenTitle(p, f.head, TrFmt("Profile of %s", {c && !c->name.empty() ? c->name : Tr("Player")}),
			{{Tr("Summary"), kActTab, kTabGeneral, tab == kTabGeneral, ready}, {Tr("Civilizations"), kActTab, kTabCivs, tab == kTabCivs, ready},
				{Tr("League"), kActTab, kTabLeague, tab == kTabLeague, ready}},
			right, v.mouseX, v.mouseY);
		p.raw = false;
		return;
	}
	const int count = static_cast<int>(v.cards.size());
	const bool other = v.selected >= 0 && v.selected < count && !v.cards[v.selected].active;
	int right = PaintHeaderActions(p, f.head, {{"League account", kActLeague, false, true}, {"Back", kActBack, true, true}}, v.mouseX, v.mouseY);
	if (other) {
		p.Font(1);
		const int bw = p.CapsWidth("Use this player", 1) + 56;
		right -= 12 + bw;
		p.Button(right, f.head.margin, bw, kHeaderButtonH, "Use this player", kActUse, 0, v.mouseX, v.mouseY, true, true);
	}
	const int tab = ShownTab(v);
	PaintScreenTitle(p, f.head, "STATISTICS",
		{{"Summary", kActTab, kTabGeneral, tab == kTabGeneral, true}, {"Games", kActTab, kTabHistory, tab == kTabHistory, true},
			{"Civilizations", kActTab, kTabCivs, tab == kTabCivs, true},
			{"League", kActTab, kTabLeague, tab == kTabLeague, SelectedIsActive(v)}},
		right, v.mouseX, v.mouseY);
}

}

MatchFacts FactsOf(const GameRow &g)
{
	MatchFacts m;
	m.year = g.year;
	m.month = g.month;
	m.day = g.day;
	m.durationMs = g.durationMs;
	m.multi = g.multi;
	m.league = g.league;
	m.lost = !g.won;
	m.kills = g.kills;
	m.losses = g.losses;
	m.armyMax = g.armyMax;
	m.gold = g.gold;
	m.race = g.race;
	m.food = g.food;
	m.produced = g.produced;
	m.damageDealt = g.damageDealt;
	m.damageTaken = g.damageTaken;
	m.bestLevel = g.bestLevel;
	m.goldSpent = g.goldSpent;
	m.scriptKills = g.scriptKills;
	m.scriptDeaths = g.scriptDeaths;
	return m;
}

const Card *SelectedCard(const View &v)
{
	return v.selected >= 0 && v.selected < static_cast<int>(v.cards.size()) ? &v.cards[v.selected] : nullptr;
}

ChartSpan EvolutionLimits(const View &v)
{
	const Card *c = SelectedCard(v);
	const int64_t n = c ? static_cast<int64_t>(EvolutionGames(v, FactsOfCard(*c)).size()) : 0;
	return {0, std::max<int64_t>(1, n - 1)};
}

ChartSpan GloryLimits(const View &v) { return GloryLinesOf(v).limits; }

std::string GameModeText(const GameRow &g)
{
	if (g.league == kMatchLeague) return Tr("Ranked");
	if (g.league == kMatchCup) return Tr("Tournament");
	return Tr(g.multi ? "Multiplayer" : "Single player");
}

std::vector<GameSheet::Fact> GameFacts(const GameRow &g)
{
	std::vector<GameSheet::Fact> out;
	const auto add = [&](const char *art, const char *label, const std::string &value) { out.push_back({art, Tr(label), value}); };
	add("skull", "Kills", Grouped(g.kills));
	add("gladiator", "Losses", Grouped(g.losses));
	add("assault", "Kills per loss", OneDecimal(MatchMetricValue(FactsOf(g), kMetricKillsPerLoss)));
	if (g.remote) return out;
	add("barracks", "Units produced", Grouped(g.produced));
	add("standard", "Largest army", Grouped(g.armyMax));
	if (g.damageDealt) add("trident", "Damage dealt", Grouped(g.damageDealt));
	if (g.damageTaken) add("defence", "Damage taken", Grouped(g.damageTaken));
	add("townhall", "Gold", Grouped(g.gold));
	add("tavern", "Food", Grouped(g.food));
	if (!g.bestUnit.empty()) add("praetorian", "Best unit", TrFmt("%s \xC2\xB7 level %s", {g.bestUnit, std::to_string(g.bestLevel)}));
	return out;
}

int ListRows(const View &v)
{
	return FrameOf(v).rows;
}

std::vector<int> ChartModes(const View &v)
{
	if (v.pub.on) return {kModeAll, kModeLeague, kModeCup};
	return {kModeAll, kModeSkirmish, kModeMultiplayer, kModeLeague, kModeCup};
}

std::vector<int> ChartMetrics(const View &v)
{
	if (v.pub.on) return {kMetricKills, kMetricLosses, kMetricKillsPerLoss, kMetricDuration};
	return {kMetricKills, kMetricLosses, kMetricKillsPerLoss, kMetricArmy, kMetricGold, kMetricDuration};
}

bool CivKnown(const View &v, int race)
{
	if (v.pub.on) return std::any_of(v.pub.civs.begin(), v.pub.civs.end(), [&](const PublicCiv &pc) { return pc.race == race; });
	const Card *c = SelectedCard(v);
	return c && std::any_of(c->games.begin(), c->games.end(), [&](const GameRow &g) { return g.race == race; });
}

void PaintProfileScreen(Painter &p, const View &v)
{
	const Frame f = FrameOf(v);
	UseScreenFonts(p);
	p.noHover = v.leagueOpen;
	// The figures of the tiles and the big monogram: the screen's largest display size would not fit the tiles.
	p.fonts[5] = BrandFont(BrandFace::Display, f.head.roomy ? 46 : 40, p.s);
	PaintHeader(p, v, f);
	const bool list = ShowsList(v);
	if (list) PaintList(p, v, f);
	const Card *c = SelectedCard(v);
	if (c && v.pub.on && v.pub.state != LeagueProfileState::Ready) {
		PaintPublicPending(p, v, *c, f);
	}
	else if (c) {
		PaintDetail(p, v, *c, f);
	}
	else if (list) {
		const Area a = DetailArea(v);
		p.Font(0);
		p.Text(a.x, f.top + 120, a.w, 26, "Choose a player.", pal::textDim, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	}
	PaintPatronTip(p, v.screenW, v.screenH);
	PaintLeagueBadgeTip(p, v.screenW, v.screenH);
	PaintHoverTip(p, v.screenW, v.screenH);
	if (!v.leagueOpen) return;
	// Linked, the account and the badge on the left and the season's frame and title on the right.
	const bool linked = LeagueLinked();
	const Dialog d = DialogBegin(p, v.screenW, v.screenH, linked ? std::min(v.screenW - 40, 1080) : 640, std::min(v.screenH - 40, linked ? 840 : 520), "League");
	const int colGap = 40, leftW = linked ? (d.BodyW() - colGap) / 2 : d.BodyW(), rx = d.BodyX() + leftW + colGap, rw = d.BodyW() - leftW - colGap;
	const int bodyTop = d.BodyTop() + 6, bodyH = d.FooterTop() - 12 - bodyTop;
	const LeagueLinkActions actions{kActLeagueLink, kActLeagueOpen, kActLeagueCancel, kActLeagueUnlink, kActLeagueBadge};
	auto left = [&](int y) { return PaintLeagueAccount(p, d.BodyX(), y, leftW, actions, v.mouseX, v.mouseY); };
	auto right = [&](int y) {
		if (v.meLoaded) {
			const int h = PaintLeagueMarkChoices(p, rx, y, rw, v.marks, kActLeagueMark, v.mouseX, v.mouseY);
			return h + PaintLeagueCosmeticChoices(p, rx, y + h, rw, v.me, kActLeagueFrame, kActLeagueTitle, v.mouseX, v.mouseY);
		}
		p.Font(3);
		p.Text(rx, y, rw, 24, "Reading your season rewards...", pal::caption);
		return 24;
	};
	if (linked) p.Fill(rx - colGap / 2, bodyTop, 1, bodyH - 4, pal::hairline);
	PaneSpec spec;
	spec.id = kPaneLeagueDialog;
	spec.x = d.BodyX();
	spec.y = bodyTop;
	spec.w = d.BodyW() + d.pad / 2;
	spec.h = bodyH;
	spec.contentH = std::max(MeasuredHeight(p, [&] { return left(bodyTop); }), linked ? MeasuredHeight(p, [&] { return right(bodyTop); }) : 0);
	spec.barX = d.x + d.w - d.pad / 2 - 3;
	spec.drag = &v.bar;
	spec.mx = v.mouseX;
	spec.my = v.mouseY;
	{
		ScrollPane pane(p, spec, v.panes.Of(kPaneLeagueDialog));
		left(pane.Top());
		if (linked) right(pane.Top());
	}
	DialogButtons(p, d, {{"Close", kActLeagueClose}}, v.mouseX, v.mouseY);
	PaintLeagueBadgeTip(p, v.screenW, v.screenH);
}

}
