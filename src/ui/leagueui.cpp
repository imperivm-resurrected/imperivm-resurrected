// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/leagueui.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <tuple>
#include <cstdint>
#include <vector>

#include "core/clanemblem_data.h"
#include "core/clanlife.h"
#include "core/leaguemaps.h"
#include "core/leagueseasons.h"
#include "i18n/tr.h"
#include "mods/mods.h"
#include "net/leagueclient.h"
#include "net/leagueclient_tourney.h"
#include "net/patrons.h"
#include "net/steamnet.h"
#include "ui/clanemblemart.h"
#include "ui/clanframeart.h"
#include "ui/clanroleart.h"
#include "ui/fullscreen.h"
#include "ui/leagueemblem.h"
#include "ui/leaguerankart.h"
#include "ui/widgets.h"

using namespace ui;

namespace {

enum Art { kArtBadge, kArtVexillum, kArtTrophy, kArtEmblem, kArtPhalera, kArtFounder, kArtRank, kArtRankTight };

std::mutex g_cacheMx;

// Premultiplied 32-bit bitmaps for AlphaBlend, one per picture and size; there are only a handful. `variant` is the tier, or the metal of
// a phalera. kArtRank (the PNG emblem of a rank) is null for the unranked and when its PNG cannot be read.
HBITMAP Bitmap(Art art, int variant, int size)
{
	std::lock_guard<std::mutex> lock(g_cacheMx);
	static std::map<std::tuple<int, int, int>, HBITMAP> cache;
	const auto key = std::make_tuple(static_cast<int>(art), variant, size);
	auto it = cache.find(key);
	if (it != cache.end()) return it->second;
	const LeagueTier tier = static_cast<LeagueTier>(variant);
	const LeagueMetal metal = static_cast<LeagueMetal>(variant);
	LeagueImage img;
	switch (art) {
	case kArtBadge: img = LeagueBadgePixels(tier, size); break;
	case kArtVexillum: img = LeagueVexillumPixels(tier, size); break;
	case kArtTrophy: img = LeagueTrophyImage(metal, size); break;
	case kArtPhalera: img = LeaguePhaleraImage(metal, size); break;
	case kArtFounder: img = LeagueFounderPixels(size); break;
	case kArtRank: img = LeagueRankArt(tier, size); break;
	case kArtRankTight: img = LeagueRankArtTight(tier, size); break;
	default: img = LeagueEmblemImage(tier, size); break;
	}
	BITMAPINFO bi = {};
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = img.w;
	bi.bmiHeader.biHeight = -img.h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bi.bmiHeader.biCompression = BI_RGB;
	void *bits = nullptr;
	HBITMAP bmp = img.w > 0 ? CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
	if (bmp && bits) std::copy(img.px.begin(), img.px.end(), static_cast<uint32_t *>(bits));
	cache[key] = bmp;
	return bmp;
}

void Blit(Painter &p, HBITMAP bmp, int left, int top, int w, int h, int alpha = 255)
{
	if (!bmp || alpha <= 0) return;
	HDC mem = CreateCompatibleDC(p.dc);
	HGDIOBJ old = SelectObject(mem, bmp);
	BLENDFUNCTION blend = {AC_SRC_OVER, 0, static_cast<BYTE>(std::min(255, alpha)), AC_SRC_ALPHA};
	GdiAlphaBlend(p.dc, left, top, w, h, mem, 0, 0, w, h, blend);
	SelectObject(mem, old);
	DeleteDC(mem);
}

HBITMAP NewDib(int w, int h, uint32_t *&bits)
{
	BITMAPINFO bi = {};
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = w;
	bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bi.bmiHeader.biCompression = BI_RGB;
	void *raw = nullptr;
	HBITMAP bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &raw, nullptr, 0);
	bits = static_cast<uint32_t *>(raw);
	return bits ? bmp : nullptr;
}

uint32_t Premultiplied(COLORREF c, uint32_t a)
{
	return (a << 24) | ((GetRValue(c) * a / 255) << 16) | ((GetGValue(c) * a / 255) << 8) | (GetBValue(c) * a / 255);
}

// A per-pixel picture of `size` square from a coverage function of the pixel's centre (relative to the middle, in pixels).
template <class F> void PaintCoverage(Painter &p, int left, int top, int size, COLORREF c, int alpha, F coverage)
{
	if (size <= 0 || alpha <= 0) return;
	uint32_t *bits = nullptr;
	HBITMAP bmp = NewDib(size, size, bits);
	if (!bmp) return;
	const float mid = size / 2.0f;
	for (int y = 0; y < size; y++) {
		for (int x = 0; x < size; x++) {
			const float a = coverage(x + 0.5f - mid, y + 0.5f - mid);
			bits[static_cast<size_t>(y) * size + x] = Premultiplied(c, static_cast<uint32_t>(255 * std::max(0.0f, std::min(1.0f, a))));
		}
	}
	GdiFlush();
	Blit(p, bmp, left, top, size, size, alpha);
	DeleteObject(bmp);
}

struct Tip {
	bool show = false, clickable = false;
	// What a click on it does, for Tr().
	const char *hint = nullptr;
	int x = 0, y = 0;
	LeagueBadge badge;
	// Whose: their Glory goes with it, and their name where there is no badge.
	uint64_t id = 0;
	std::string name;
};
Tip g_tip;

// The players whose badges take clicks: those of the frame being painted, and those of the last one, which the clicks are about.
struct BadgeClicks {
	std::mutex mx;
	int action = -1, first = 0, count = 0;
	const char *hint = nullptr;
	std::vector<uint64_t> painting, shown;
	int shownFirst = 0;
};
BadgeClicks g_clicks;

// A click on the badge just drawn, when the frame takes them; true when it does.
bool BadgeClick(Painter &p, int x, int y, int size, uint64_t id)
{
	if (!id) return false;
	std::lock_guard<std::mutex> lock(g_clicks.mx);
	if (g_clicks.action < 0 || static_cast<int>(g_clicks.painting.size()) >= g_clicks.count) return false;
	p.AddHit(x - 3, y - 3, size + 6, size + 6, g_clicks.action, g_clicks.first + static_cast<int>(g_clicks.painting.size()));
	g_clicks.painting.push_back(id);
	return true;
}

int64_t EpochMs()
{
	FILETIME ft;
	GetSystemTimeAsFileTime(&ft);
	const unsigned long long t = (static_cast<unsigned long long>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
	return static_cast<int64_t>((t - 116444736000000000ULL) / 10000ULL);
}

COLORREF Ref(uint32_t rgb)
{
	return RGB((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255);
}

// The painter's display font at a size of the full screens, for the big code.
struct BigFont {
	Painter &p;
	HFONT saved;
	BigFont(Painter &painter, int size) : p(painter), saved(painter.fonts[5])
	{
		p.fonts[5] = BrandFont(BrandFace::Display, size, p.s);
		p.Font(5);
	}
	~BigFont() { p.fonts[5] = saved; }
	BigFont(const BigFont &) = delete;
	BigFont &operator=(const BigFont &) = delete;
};

int Wrapped(Painter &p, int x, int y, int w, const std::string &text, COLORREF c)
{
	const int h = p.Measure(w, text);
	p.TextWrapped(x, y, w, h + 2, text, c);
	return h;
}

void Busy(Painter &p, int x, int y, int w, const std::string &text)
{
	p.Spinner(x + 11, y + 12, 9, 4, GetTickCount());
	p.Font(3);
	p.Text(x + 32, y, w - 32, 24, text, pal::textDim);
}

// What a badge of the list is called next to its picture.
std::string ChoiceLabel(const LeagueBadgeChoice &c)
{
	if (c.kind == "rank") {
		if (c.id == "2v2") return TrFmt("2v2 rank: %s", {LeagueRankText(Tr(LeagueTierName(c.look.tier)), c.look.division)});
		return c.look.tier != LeagueTier::None ? TrFmt("Current rank: %s", {LeagueRankText(Tr(LeagueTierName(c.look.tier)), c.look.division)})
											   : Tr("Current rank (none yet)");
	}
	if (c.kind == "season") {
		const std::string season = TrFmt("Season %s", {LeagueRoman(atoi(c.id.c_str()))});
		if (c.look.founder) return season + ": " + Tr("League Founder");
		return c.look.tier != LeagueTier::None ? season + ": " + Tr(LeagueTierName(c.look.tier)) : season;
	}
	if (c.kind == "trophy") {
		const char *metal = c.look.metal == LeagueMetal::Silver ? "Silver phalera"
			: c.look.metal == LeagueMetal::Bronze				 ? "Bronze phalera"
			: c.look.metal == LeagueMetal::Season				 ? "Season phalera"
																 : "Gold phalera";
		return Tr(metal) + (c.look.count >= 2 ? "  \xC3\x97" + std::to_string(c.look.count) : std::string());
	}
	return Tr("None");
}

// How far (x, y) is from the line between two points.
double ToLine(double x, double y, double ax, double ay, double bx, double by)
{
	const double dx = bx - ax, dy = by - ay, t = std::max(0.0, std::min(1.0, ((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy)));
	return std::hypot(x - ax - dx * t, y - ay - dy * t);
}

bool InTick(double x, double y) { return std::min(ToLine(x, y, 0.12, 0.54, 0.38, 0.8), ToLine(x, y, 0.38, 0.8, 0.88, 0.24)) <= 0.09; }

// The badge shown to the right of the name, one row per badge of the player's. Returns how tall it came out.
int PaintBadgeChoice(Painter &p, int x, int y, int w, const LeagueMe &me, int action, int mx, int my)
{
	const LeagueRankedView ranked = LeagueRankedState();
	int cy = y;
	PaintSectionLabel(p, x, cy, w, 22, "Badge next to your name");
	cy += 30;
	const std::vector<LeagueBadgeChoice> choices = LeagueBadgeChoices(me);
	const int rowH = 34;
	for (size_t i = 0; i < choices.size(); i++) {
		const LeagueBadgeChoice &c = choices[i];
		const bool hot = !c.chosen && p.Hover(x, cy, w, rowH, mx, my);
		if (c.chosen || hot) p.Fill(x, cy, w, rowH, c.chosen ? pal::selected : pal::raised);
		if (c.chosen) p.Fill(x, cy, 3, rowH, pal::red);
		PaintChoiceBox(p, x + 14, cy, rowH, c.chosen, hot);
		const int tx = x + (c.look.Shown() ? 76 : 46);
		if (c.look.Shown()) DrawLeagueBadge(p, x + 46, cy + (rowH - kLeagueBadgeSize) / 2, kLeagueBadgeSize, c.look);
		p.Font(c.chosen ? 1 : 0);
		TextAsIs(p, tx, cy, x + w - 8 - tx, rowH, ChoiceLabel(c), c.chosen ? pal::text : pal::body);
		if (!c.chosen) p.AddHit(x, cy, w, rowH, action, static_cast<int>(i));
		cy += rowH + 2;
	}
	p.Font(3);
	if (!ranked.badgeError.empty()) Wrapped(p, x, cy + 4, w, ranked.badgeError, pal::bad);
	else Wrapped(p, x, cy + 4, w, "Others see it in rooms, in the list of games and in the chat.", pal::caption);
	cy += 28;
	return cy - y;
}

std::string Clock(int64_t ms)
{
	const int64_t s = std::max<int64_t>(0, ms / 1000);
	char buf[32];
	sprintf_s(buf, "%lld:%02lld", static_cast<long long>(s / 60), static_cast<long long>(s % 60));
	return buf;
}

}

void DrawLeagueBadge(Painter &p, int x, int y, int size, const LeagueBadge &badge)
{
	if (!badge.Shown()) return;
	const RECT r = p.R(x, y, size, size);
	const int px = std::max(1, static_cast<int>(r.right - r.left));
	const int scale = std::max(1, static_cast<int>(std::lround(px / static_cast<double>(kLeagueBadgeGrid))));
	const Art art = badge.kind == LeagueBadgeKind::Trophy ? kArtTrophy
		: badge.kind == LeagueBadgeKind::Season		  ? (badge.founder ? kArtFounder : kArtVexillum)
													  : kArtBadge;
	if (art == kArtBadge) {
		if (HBITMAP rank = Bitmap(kArtRankTight, static_cast<int>(badge.tier), px)) {
			Blit(p, rank, r.left, r.top + (static_cast<int>(r.bottom - r.top) - px) / 2, px, px);
			return;
		}
	}
	const int side = kLeagueBadgeGrid * scale;
	// The phalera is drawn from its shapes at the size it is shown; the shields are pixels repeated `scale` times.
	const int variant = art == kArtTrophy ? static_cast<int>(badge.metal) : static_cast<int>(badge.tier);
	Blit(p, Bitmap(art, variant, art == kArtTrophy ? side : scale), r.left + (px - side) / 2, r.top + (static_cast<int>(r.bottom - r.top) - side) / 2, side,
		side);
}

void DrawLeaguePhalera(Painter &p, int x, int y, int size, LeagueMetal metal)
{
	const RECT r = p.R(x, y, size, size);
	const int px = std::max(8, static_cast<int>(r.right - r.left));
	Blit(p, Bitmap(px >= 48 ? kArtPhalera : kArtTrophy, static_cast<int>(metal), px), r.left, r.top, px, px);
}

COLORREF LeagueMetalInk(LeagueMetal metal)
{
	return Ref(LeagueMetalColors(metal).text);
}

void DrawLeagueEmblem(Painter &p, int x, int y, int size, LeagueTier tier, int alpha)
{
	// The unranked card sits low in its square (its box spans 51.5 to 140.5 of the 160 units): raised by those 16 units it is centred,
	// as the ranks' shields are, in the search ring and wherever it stands in for one.
	if (tier == LeagueTier::None) y -= size * 16 / 160;
	const RECT r = p.R(x, y, size, size);
	const int px = std::max(8, static_cast<int>(r.right - r.left));
	HBITMAP rank = Bitmap(kArtRank, static_cast<int>(tier), px);
	Blit(p, rank ? rank : Bitmap(kArtEmblem, static_cast<int>(tier), px), r.left, r.top, px, px, alpha);
	if (tier != LeagueTier::None || alpha < 128) return;
	// The unranked card carries a question mark, as on the website, centred on the card: its box spans 51.5 to 140.5 of the 160 units, so
	// its middle is 16 below the square's; 14 makes up for the room the font keeps above its capitals, for accents.
	BigFont font(p, std::max(12, size * 56 / 160));
	p.raw = true;
	p.Text(x, y + size * 14 / 160, size, size, "?", pal::caption, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	p.raw = false;
}

void PaintTint(Painter &p, int x, int y, int w, int h, COLORREF c, int alpha)
{
	if (w <= 0 || h <= 0 || alpha <= 0) return;
	if (alpha >= 255) {
		p.Fill(x, y, w, h, c);
		return;
	}
	static uint32_t *bits = nullptr;
	static HBITMAP dot = NewDib(1, 1, bits);
	if (!dot) return;
	GdiFlush();
	*bits = Premultiplied(c, 255);
	const RECT r = p.R(x, y, w, h);
	HDC mem = CreateCompatibleDC(p.dc);
	HGDIOBJ old = SelectObject(mem, dot);
	BLENDFUNCTION blend = {AC_SRC_OVER, 0, static_cast<BYTE>(alpha), 0};
	GdiAlphaBlend(p.dc, r.left, r.top, r.right - r.left, r.bottom - r.top, mem, 0, 0, 1, 1, blend);
	SelectObject(mem, old);
	DeleteDC(mem);
}

void PaintArc(Painter &p, int cx, int cy, int radius, int width, COLORREF c, float fraction)
{
	if (fraction <= 0) return;
	const float outer = (radius + width / 2.0f + 1) * p.s, r = radius * p.s, half = width * p.s / 2;
	const int size = static_cast<int>(std::ceil(outer * 2));
	const float end = std::min(1.0f, fraction) * 6.2831853f;
	PaintCoverage(p, p.S(cx) - size / 2, p.S(cy) - size / 2, size, c, 255, [=](float dx, float dy) {
		float d = half - std::fabs(std::hypot(dx, dy) - r) + 0.5f;
		if (fraction < 1.0f) {
			float a = std::atan2(dx, -dy);
			if (a < 0) a += 6.2831853f;
			d = std::min(d, std::min(a, end - a) * r + 0.5f);
		}
		return d;
	});
}

void PaintRays(Painter &p, int cx, int cy, int radius, COLORREF c, int alpha)
{
	if (alpha <= 0) return;
	const float R = radius * p.s;
	const int size = static_cast<int>(std::ceil(R * 2));
	PaintCoverage(p, p.S(cx) - size / 2, p.S(cy) - size / 2, size, c, alpha, [=](float dx, float dy) {
		const float d = std::hypot(dx, dy);
		if (d >= R) return 0.0f;
		// Eighteen rays, wider towards the edge, that fade out before it.
		const float wave = std::cos(std::atan2(dy, dx) * 18.0f);
		const float ray = std::max(0.0f, std::min(1.0f, (wave - 0.55f) * 4.0f));
		const float fade = 1.0f - d / R;
		return ray * fade * fade * 0.9f;
	});
}

void PaintChoiceBox(Painter &p, int x, int y, int h, bool chosen, bool hot)
{
	const int cy = y + (h - 18) / 2;
	p.Fill(x, cy, 18, 18, chosen ? pal::red : pal::field);
	p.Frame(x, cy, 18, 18, chosen ? pal::redText : hot ? pal::edgeHot : pal::edge);
	if (chosen) p.Shape(x + 2, cy + 2, 14, 14, InTick, pal::onRed);
}

void LeagueChooseBadgeAt(int index)
{
	const LeagueMeView me = LeagueMeState();
	if (!me.loaded) return;
	const std::vector<LeagueBadgeChoice> choices = LeagueBadgeChoices(me.me);
	if (index < 0 || index >= static_cast<int>(choices.size()) || choices[index].chosen) return;
	LeagueBadgeChoose(choices[index].kind, choices[index].id);
}

int LeagueBadgeRoom(const LeagueBadge &badge)
{
	return badge.Shown() ? kLeagueBadgeSize + kLeagueBadgeGap : 0;
}

void DrawLeagueBadgeCount(Painter &p, int x, int y, int size, const LeagueBadge &badge)
{
	if (badge.kind != LeagueBadgeKind::Trophy || badge.count < 2) return;
	const std::string n = std::to_string(std::min(badge.count, 99));
	const COLORREF ink = LeagueMetalInk(badge.metal);
	const int fontSize = size >= 40 ? 13 : 10, th = size >= 40 ? 16 : 12, inset = size >= 40 ? 0 : 4;
	HGDIOBJ old = SelectObject(p.dc, BrandFont(BrandFace::Ui, fontSize, p.s));
	p.raw = true;
	const int tw = p.TextWidth(n) + 5, cx = x + size - tw + inset, cy = y + size - th + inset;
	p.Fill(cx, cy, tw, th, pal::bg);
	p.Frame(cx, cy, tw, th, ink);
	p.Text(cx, cy, tw, th, n, ink, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
	p.raw = false;
	SelectObject(p.dc, old);
}

void DrawBadgeAfterName(Painter &p, int nameX, int y, int nameW, int h, const std::string &name, const LeagueBadge &badge, int mx, int my, uint64_t id)
{
	if (!badge.Shown()) return;
	const int textW = std::min(std::max(0, nameW), p.TextWidth(name));
	const int bx = nameX + textW + kLeagueBadgeGap, by = y + (h - kLeagueBadgeSize) / 2;
	DrawLeagueBadge(p, bx, by, kLeagueBadgeSize, badge);
	DrawLeagueBadgeCount(p, bx, by, kLeagueBadgeSize, badge);
	const bool clickable = BadgeClick(p, bx, by, kLeagueBadgeSize, id);
	if (!p.Hover(bx, by, kLeagueBadgeSize, kLeagueBadgeSize, mx, my)) return;
	g_tip.show = true;
	g_tip.clickable = clickable;
	if (clickable) {
		std::lock_guard<std::mutex> lock(g_clicks.mx);
		g_tip.hint = g_clicks.hint;
	}
	g_tip.x = bx;
	g_tip.y = by + kLeagueBadgeSize + 6;
	g_tip.badge = badge;
	g_tip.id = id;
}

void HoverLeagueBadge(Painter &p, int x, int y, int size, const LeagueBadge &badge, int mx, int my)
{
	if (!badge.Shown() || !p.Hover(x, y, size, size, mx, my)) return;
	g_tip.show = true;
	g_tip.clickable = false;
	g_tip.x = x;
	g_tip.y = y + size + 6;
	g_tip.badge = badge;
	g_tip.id = 0;
}

void HoverPlayerRank(Painter &p, int x, int y, int w, int h, uint64_t id, const std::string &name, int mx, int my)
{
	if (!id || !p.Hover(x, y, w, h, mx, my)) return;
	const LeagueBadge badge = PlayerBadgeOf(id);
	if (!badge.Shown() && !PlayerGloryOf(id).Any()) return;
	g_tip.show = true;
	g_tip.clickable = false;
	g_tip.x = x;
	g_tip.y = y + h + 4;
	g_tip.badge = badge;
	g_tip.id = id;
	g_tip.name = name;
}

void LeagueBadgeClicksBegin(int action, int firstArg, int count, const char *hint)
{
	std::lock_guard<std::mutex> lock(g_clicks.mx);
	g_clicks.action = action;
	g_clicks.hint = hint;
	g_clicks.first = firstArg;
	g_clicks.count = count;
	g_clicks.painting.clear();
}

void LeagueBadgeClicksEnd()
{
	std::lock_guard<std::mutex> lock(g_clicks.mx);
	if (g_clicks.action < 0) return;
	g_clicks.shown = g_clicks.painting;
	g_clicks.shownFirst = g_clicks.first;
	g_clicks.action = -1;
}

uint64_t LeagueBadgeClickedId(int arg)
{
	std::lock_guard<std::mutex> lock(g_clicks.mx);
	const int i = arg - g_clicks.shownFirst;
	return i >= 0 && i < static_cast<int>(g_clicks.shown.size()) ? g_clicks.shown[i] : 0;
}

int ClanEmblemWidth(int h)
{
	return (h * kClanBoxW + kClanBoxH / 2) / kClanBoxH;
}

namespace {

struct ClanTip {
	bool show = false;
	int x = 0, y = 0, over = 0;
	ClanMark clan;
};
ClanTip g_clanTip;
// The emblem in the editor, sharp and as it is while something is held, and the last one drawn at each of the small sizes.
ClanEmblemSheet g_edited[2];
std::map<int, ClanEmblemSheet> g_smallEmblems;
const int kSmallEmblem = 96;
int g_clanAction = -1, g_clanArg = 0;

// The canvas pixels of an emblem `h` tall, and its picture there.
void PaintEmblemPixels(Painter &p, int x, int y, int h, const std::vector<uint32_t> &px, int pw, int ph)
{
	const int left = p.S(x), top = p.S(y) + (p.S(h) - ph) / 2;
	const RECT at = {left, top, left + pw, top + ph};
	// Scrolled out of sight, or painted only to be measured.
	if (!RectVisible(p.dc, &at) || BlendPixels(p.dc, left, top, px.data(), pw, ph)) return;
	uint32_t *bits = nullptr;
	HBITMAP bmp = NewDib(pw, ph, bits);
	if (!bmp) return;
	std::copy(px.begin(), px.end(), bits);
	Blit(p, bmp, left, top, pw, ph);
	DeleteObject(bmp);
}

int ClanTagFont(int h) { return h >= 30 ? 15 : h >= 24 ? 14 : 12; }
int ClanTagEmblem(int h) { return std::max(14, std::min(30, h - 4)); }

int ClanTextWidth(Painter &p, int h, const ClanMark &clan)
{
	const HGDIOBJ old = SelectObject(p.dc, BrandFont(BrandFace::UiStrong, ClanTagFont(h), p.s));
	const bool raw = p.raw;
	p.raw = true;
	const int w = p.TextWidth("[" + clan.tag + "]");
	p.raw = raw;
	SelectObject(p.dc, old);
	return w;
}

}

void DrawClanEmblem(Painter &p, int x, int y, int h, const ClanEmblem &emblem, bool quick)
{
	const int ph = std::max(8, p.S(h)), pw = std::max(7, ClanEmblemWidth(ph));
	std::lock_guard<std::mutex> lock(g_cacheMx);
	PaintEmblemPixels(p, x, y, h, g_edited[quick].Paint(emblem, pw, ph, quick), pw, ph);
	// Ready for the next time something is held, which else would start with everything to draw.
	if (!quick) g_edited[1].Paint(emblem, pw, ph, true);
}

void DropEditedEmblem()
{
	std::lock_guard<std::mutex> lock(g_cacheMx);
	for (ClanEmblemSheet &s : g_edited) s.Drop();
	g_smallEmblems.clear();
}

void DrawClanSymbol(Painter &p, int x, int y, int size, int symbol, uint32_t ink, uint32_t under)
{
	static std::map<std::tuple<int, uint32_t, uint32_t, int>, std::vector<uint32_t>> kept;
	const int n = std::max(8, p.S(size));
	std::lock_guard<std::mutex> lock(g_cacheMx);
	if (kept.size() > 400) kept.clear();
	std::vector<uint32_t> &px = kept[std::make_tuple(symbol, ink, under, n)];
	if (px.empty()) px = ClanSymbolPixels(symbol, ink, under, n);
	PaintEmblemPixels(p, x, y, size, px, n, n);
}

void DrawClanSymbol(Painter &p, int x, int y, int size, const char *symbol, uint32_t ink, uint32_t under)
{
	for (int i = 0; i < kClanSymbolCount; i++) {
		if (!std::strcmp(kClanSymbols[i].id, symbol)) {
			DrawClanSymbol(p, x, y, size, i, ink, under);
			return;
		}
	}
}

const char *ClanRoleName(ClanRole role) { return role == ClanRole::Leader ? "Leader" : role == ClanRole::Officer ? "Officer" : "Member"; }

void DrawClanRole(Painter &p, int x, int y, int size, ClanRole role)
{
	if (role != ClanRole::Leader && role != ClanRole::Officer) return;
	static std::map<std::pair<ClanRole, int>, std::vector<uint32_t>> kept;
	const int n = std::max(8, p.S(size));
	std::lock_guard<std::mutex> lock(g_cacheMx);
	std::vector<uint32_t> &px = kept[std::make_pair(role, n)];
	if (px.empty()) px = ClanRolePixels(role, n);
	PaintEmblemPixels(p, x, y, size, px, n, n);
}

void DrawClanGlow(Painter &p, int cx, int cy, int r)
{
	static std::vector<uint32_t> px;
	static int made = 0;
	const int n = std::max(8, p.S(2 * r));
	std::lock_guard<std::mutex> lock(g_cacheMx);
	if (made != n) {
		made = n;
		px.assign(static_cast<size_t>(n) * n, 0);
		for (int y = 0; y < n; y++) {
			for (int x = 0; x < n; x++) {
				const double dx = (x + 0.5) / n * 2 - 1, dy = (y + 0.5) / n * 2 - 1, d = std::sqrt(dx * dx + dy * dy);
				if (d >= 1) continue;
				const uint32_t a = static_cast<uint32_t>((1 - d) * (1 - d) * (1 + 2 * d) * 46);
				px[static_cast<size_t>(y) * n + x] = a << 24 | (0xf0 * a / 255) << 16 | (0xd0 * a / 255) << 8 | (0xa8 * a / 255);
			}
		}
	}
	PaintEmblemPixels(p, cx - r, cy - r, 2 * r, px, n, n);
}

void DrawClanEmblem(Painter &p, int x, int y, int h, const std::string &code)
{
	struct Kept {
		std::vector<uint32_t> px;
		unsigned used = 0;
	};
	static std::map<std::pair<std::string, int>, Kept> kept;
	static unsigned clock = 0;
	const int ph = std::max(8, p.S(h)), pw = std::max(7, ClanEmblemWidth(ph));
	std::vector<uint32_t> px;
	{
		std::lock_guard<std::mutex> lock(g_cacheMx);
		const auto key = std::make_pair(code, ph);
		auto it = kept.find(key);
		if (it == kept.end()) {
			if (kept.size() >= 128) {
				kept.erase(std::min_element(kept.begin(), kept.end(), [](const auto &a, const auto &b) { return a.second.used < b.second.used; }));
			}
			ClanEmblem e;
			ParseClanEmblem(code, e);
			// The small ones beside the editor change with it, a little each time.
			it = kept.emplace(key, Kept{ph <= kSmallEmblem ? g_smallEmblems[ph].Paint(e, pw, ph) : ClanEmblemPixels(e, pw, ph), 0}).first;
		}
		it->second.used = ++clock;
		px = it->second.px;
	}
	PaintEmblemPixels(p, x, y, h, px, pw, ph);
}

void DrawClanBanner(Painter &p, int x, int y, int w, int h, const std::string &code)
{
	static std::string keptCode;
	static int keptW = 0, keptH = 0;
	static std::vector<uint32_t> kept;
	const RECT r = p.R(x, y, w, h);
	const int pw = r.right - r.left, ph = r.bottom - r.top;
	if (pw <= 0 || ph <= 0 || !RectVisible(p.dc, &r)) return;
	std::vector<uint32_t> px;
	{
		std::lock_guard<std::mutex> lock(g_cacheMx);
		if (keptCode != code || keptW != pw || keptH != ph) {
			ClanEmblem e;
			if (!ParseClanEmblem(code, e)) return;
			kept.assign(static_cast<size_t>(pw) * ph, 0);
			for (int py = 0; py < ph; py++) {
				const double down = static_cast<double>(py) / ph;
				for (int qx = 0; qx < pw; qx++) {
					// The first colour in the middle and the second at the sides, as the light of the emblem falls.
					const double side = std::fabs(2.0 * qx / pw - 1), part = side * side, alpha = 0.62 * (1 - down) * (1 - down * 0.4);
					uint32_t out = static_cast<uint32_t>(alpha * 255 + 0.5) << 24;
					for (int shift = 16; shift >= 0; shift -= 8) {
						const double a = (e.a >> shift) & 0xff, b = (e.b >> shift) & 0xff;
						out |= static_cast<uint32_t>((a + (b - a) * part) * 0.8 * alpha + 0.5) << shift;
					}
					kept[static_cast<size_t>(py) * pw + qx] = out;
				}
			}
			keptCode = code;
			keptW = pw;
			keptH = ph;
		}
		px = kept;
	}
	BlendPixels(p.dc, r.left, r.top, px.data(), pw, ph);
}

std::string ClanDressed(const ClanRow &r) { return ClanEmblemIn(r.emblem, ClanMetalOf(r.metal)); }

COLORREF ClanInkOf(int level)
{
	const uint32_t ink = ClanNameInk(level);
	return RGB(ink >> 16 & 0xff, ink >> 8 & 0xff, ink & 0xff);
}

Landscape ClanLandscape(int level)
{
	const std::pair<const char *, Landscape> lands[] = {{"britannia", Landscape::Britannia}, {"egypt", Landscape::Egypt}, {"germania", Landscape::Germania}, {"carthage", Landscape::Carthage}};
	for (const auto &l : lands) {
		if (ClanPrizeLevel(ClanLook::Backdrop, l.first) == level) return l.second;
	}
	return Landscape::Hispania;
}

void DrawClanBehind(Painter &p, int x, int y, int w, int h, const ClanRow &r, bool beside)
{
	if (r.backdrop) DrawLandscape(p, x, y, w, h, ClanLandscape(r.backdrop), beside ? LandscapeLook::Beside : LandscapeLook::Card);
	else DrawClanBanner(p, x, y, w, h, r.emblem);
}

int ClanFramedWidth(int h) { return h * kClanFrameW / kClanFrameH; }

void DrawClanFramed(Painter &p, int x, int y, int h, const std::string &code, ClanFrame frame, int level)
{
	static std::map<std::tuple<int, ClanFrame, int>, std::vector<uint32_t>> kept;
	DrawClanEmblem(p, x + h * kClanFrameX / kClanFrameH, y + h * kClanFrameY / kClanFrameH, h * kClanBoxH / kClanFrameH, code);
	if (frame == ClanFrame::None) return;
	const int ph = std::max(8, p.S(h)), pw = ClanFramedWidth(ph);
	ClanEmblem e;
	ParseClanEmblem(code, e);
	std::vector<uint32_t> px;
	{
		std::lock_guard<std::mutex> lock(g_cacheMx);
		if (kept.size() > 48) kept.clear();
		std::vector<uint32_t> &one = kept[std::make_tuple(e.shape, frame, ph)];
		if (one.empty()) one = ClanFramePixels(e.shape, frame, pw, ph);
		px = one;
	}
	PaintEmblemPixels(p, x, y, h, px, pw, ph);
	if (level <= 0) return;
	const HGDIOBJ old = SelectObject(p.dc, BrandFont(BrandFace::Display, h * 18 / kClanFrameH, p.s));
	const bool raw = p.raw;
	p.raw = true;
	const uint32_t ink = ClanPlateInk(frame);
	const int mid = y + static_cast<int>(h * ClanPlateY(e.shape) / kClanFrameH + 0.5), lh = h * 24 / kClanFrameH;
	p.Text(x, mid - lh / 2, ClanFramedWidth(h), lh, std::to_string(level), RGB(ink >> 16 & 0xff, ink >> 8 & 0xff, ink & 0xff), DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
	p.raw = raw;
	SelectObject(p.dc, old);
}

// Its leaves do not reach the edges of its square.
int NameLaurelSize(int h) { return ClanTagEmblem(h) * 9 / 8 + 1; }

int ClanTagRoom(Painter &p, int w, int h, const ClanMark &clan, int need)
{
	if (!clan.Shown()) return 0;
	const int emblem = ClanEmblemWidth(ClanTagEmblem(h)) + 6;
	if (!clan.showTag) return need + emblem <= w || w >= 120 ? emblem : 0;
	const int full = emblem + ClanTextWidth(p, h, clan) + 6;
	if (need + full <= w || w >= 220) return full;
	return need + emblem <= w || w >= 120 ? emblem : 0;
}

int DrawClanTag(Painter &p, int x, int y, int w, int h, const ClanMark &clan, int need, int mx, int my)
{
	const int room = ClanTagRoom(p, w, h, clan, need);
	if (!room) return 0;
	const int eh = ClanTagEmblem(h), ew = ClanEmblemWidth(eh), ey = y + (h - eh) / 2;
	const bool hot = p.Hover(x, ey, room - 4, eh, mx, my);
	DrawClanEmblem(p, x, ey, eh, clan.emblem);
	if (room > ew + 6) {
		const HGDIOBJ old = SelectObject(p.dc, BrandFont(BrandFace::UiStrong, ClanTagFont(h), p.s));
		const bool raw = p.raw;
		p.raw = true;
		p.Text(x + ew + 6, y, room - ew - 6, h, "[" + clan.tag + "]", hot && g_clanAction >= 0 ? pal::text : pal::caption, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
		p.raw = raw;
		SelectObject(p.dc, old);
	}
	if (g_clanAction >= 0) p.AddHit(x, ey, room - 4, eh, g_clanAction, clan.id << 8 | g_clanArg);
	if (hot) {
		g_clanTip.show = true;
		g_clanTip.x = x;
		g_clanTip.y = ey + eh + 6;
		g_clanTip.over = eh + 12;
		g_clanTip.clan = clan;
	}
	return room;
}

void ClanTagClicks(int action, int click)
{
	g_clanAction = action;
	g_clanArg = click;
}

std::string LeagueRankLabel(LeagueTier tier, int division)
{
	return LeagueRankText(Tr(LeagueTierName(tier)), division);
}

std::string LeagueMapText(const std::string &id)
{
	if (const char *name = LeagueMapName(id)) return Tr(name);
	// A mod's type: its name in the player's language, as the league has it (any player sees it) or else as this computer's mod has it.
	const std::string &lang = ModsLanguage();
	const auto pick = [&lang](const std::string &en, const std::string &es, const std::string &it) {
		const std::string &own = lang == "spanish" ? es : lang == "italian" ? it : en;
		return own.empty() ? en : own;
	};
	for (const TourneyMapType &t : LeagueTourneyMapTypes()) {
		if (t.id == id && !t.nameEn.empty()) return pick(t.nameEn, t.nameEs, t.nameIt);
	}
	LeagueContentMapType mine;
	if (LeagueMapContentType(id, mine) && !mine.nameEn.empty()) return pick(mine.nameEn, mine.nameEs, mine.nameIt);
	// Else by its words: "m03_continent_arena" is "Continent Arena".
	size_t from = 0;
	if (id.size() > 2 && id[0] == 'm' && isdigit(static_cast<unsigned char>(id[1]))) {
		const size_t bar = id.find('_');
		if (bar != std::string::npos && std::all_of(id.begin() + 1, id.begin() + bar, [](char ch) { return isdigit(static_cast<unsigned char>(ch)) != 0; })) from = bar + 1;
	}
	std::string out;
	bool start = true;
	for (size_t i = from; i < id.size(); i++) {
		const char ch = id[i] == '_' ? ' ' : id[i];
		out += start && ch != ' ' ? static_cast<char>(toupper(static_cast<unsigned char>(ch))) : ch;
		start = ch == ' ';
	}
	return out;
}

COLORREF LeagueTierInk(LeagueTier tier)
{
	return Ref(LeagueTierColors(tier).text);
}

namespace {
void PaintClanTip(Painter &p, int screenW, int screenH)
{
	if (!g_clanTip.show) return;
	g_clanTip.show = false;
	const ClanMark &c = g_clanTip.clan;
	const int eh = 76, ew = ClanEmblemWidth(eh), mark = 24;
	const std::string tag = "[" + c.tag + "]", role = c.role == ClanRole::None ? std::string() : Tr(ClanRoleName(c.role));
	p.raw = true;
	p.Font(3);
	const int tagW = p.TextWidth(tag) + 2, markW = c.role == ClanRole::Leader || c.role == ClanRole::Officer ? mark + 6 : 0;
	const int under = tagW + (role.empty() ? 0 : 12 + markW + p.TextWidth(role) + 2);
	p.Font(1);
	const int tw = std::max(p.TextWidth(c.name) + 4, under);
	const int w = 12 + ew + 14 + tw + 16, h = eh + 24;
	const int x = std::max(4, std::min(g_clanTip.x, screenW - w - 4));
	int y = g_clanTip.y;
	if (y + h > screenH - 4) y = std::max(4, y - g_clanTip.over - h);
	p.Fill(x, y, w, h, pal::panel);
	p.Frame(x, y, w, h, pal::edgeHot);
	DrawClanEmblem(p, x + 12, y + 12, eh, c.emblem);
	const int tx = x + 12 + ew + 14, ty = y + (h - 50) / 2;
	p.Text(tx, ty, tw, 24, c.name, pal::text);
	p.Font(3);
	p.Text(tx, ty + 27, tagW, 22, tag, pal::caption);
	DrawClanRole(p, tx + tagW + 12, ty + 27 + (22 - mark) / 2, mark, c.role);
	if (!role.empty()) p.Text(tx + tagW + 12 + markW, ty + 27, tw - tagW - 12 - markW, 22, role, pal::textDim);
	p.raw = false;
}
}

void PaintLeagueBadgeTip(Painter &p, int screenW, int screenH)
{
	PaintClanTip(p, screenW, screenH);
	if (!g_tip.show) return;
	g_tip.show = false;
	const LeagueBadge &b = g_tip.badge;
	const LeagueQueuesGlory glory = g_tip.id ? PlayerGloryOf(g_tip.id) : LeagueQueuesGlory();
	const COLORREF ink = !b.Shown() ? pal::text : b.kind == LeagueBadgeKind::Trophy ? LeagueMetalInk(b.metal) : b.founder ? Ref(LeagueFounderColors().text) : LeagueTierInk(b.tier);
	std::string title, line;
	switch (b.kind) {
	case LeagueBadgeKind::None:
		title = g_tip.name;
		break;
	case LeagueBadgeKind::Rank:
		title = LeagueRankLabel(b.tier, b.division);
		// Its Glory says which queue it is of.
		if ((b.id == "2v2" ? glory.duo : glory.solo) >= 0) break;
		if (b.id == "2v2") line = Tr(LeagueTierHasDivisions(b.tier) ? "Ranked 2 vs 2 league" : "Ranked 2 vs 2 league, by place in the leaderboard");
		else line = Tr(LeagueTierHasDivisions(b.tier) ? "Ranked 1 vs 1 league" : "Ranked 1 vs 1 league, by place in the leaderboard");
		break;
	case LeagueBadgeKind::Season:
		if (b.founder) {
			title = Tr("League Founder");
			line = Tr("Played the league's test season");
			break;
		}
		title = TrFmt("Season %s", {LeagueRoman(b.season ? b.season : atoi(b.id.c_str()))});
		line = b.tier != LeagueTier::None ? TrFmt("Reached %s", {LeagueRankLabel(b.tier, b.division)}) : Tr("Emblem of a past season");
		break;
	default:
		title = Tr(b.metal == LeagueMetal::Silver ? "Silver phalera" : b.metal == LeagueMetal::Bronze ? "Bronze phalera" : b.metal == LeagueMetal::Season ? "Season phalera" : "Gold phalera");
		line = Tr(b.metal == LeagueMetal::Silver ? "Finalist of an official tournament"
				: b.metal == LeagueMetal::Bronze ? "Semifinalist of an official tournament"
				: b.metal == LeagueMetal::Season ? "Champion of a season's final"
												 : "Champion of an official tournament");
		break;
	}
	if (b.kind == LeagueBadgeKind::Trophy && b.count >= 2) title += "  \xC3\x97" + std::to_string(b.count);
	const std::string click = g_tip.clickable && g_tip.hint ? Tr(g_tip.hint) : std::string();
	p.raw = true;
	std::vector<TipLine> lines;
	if (!line.empty()) lines.push_back({line, pal::caption});
	const auto add = [&](const char *queue, int points) {
		if (points >= 0) lines.push_back({std::string(Tr(queue)) + ": " + TrFmt("%s Glory", {std::to_string(points)}), pal::body});
	};
	add("Ranked 1 vs 1", glory.solo);
	add("Ranked 2 vs 2", glory.duo);
	if (!click.empty()) lines.push_back({click, pal::textDim});
	PaintTipBox(p, g_tip.x, g_tip.y, 40, title, ink, lines, screenW, screenH);
	p.raw = false;
}

void DrawSteamMark(Painter &p, int x, int y, int size, COLORREF ink) { PaintOrnament(p, kOrnamentSteam, x, y, size, size, ink); }

void PaintSteamButton(Painter &p, int x, int y, int w, int h, const std::string &label, int action, int arg, int mx, int my, bool enabled, bool strong)
{
	const bool hot = enabled && p.Hover(x, y, w, h, mx, my);
	const bool down = enabled && action == p.pressAction && arg == p.pressArg;
	const COLORREF fill = !enabled ? pal::field : strong ? (hot || down ? pal::redPressed : pal::red) : (hot || down ? pal::buttonHover : pal::button);
	const COLORREF ink = !enabled ? pal::disabled : strong ? pal::onRed : pal::text;
	p.Fill(x, y, w, h, fill);
	p.Font(1);
	const int mark = std::min(24, h - 16), gap = 10;
	const int textW = std::min(p.CapsWidth(label, 1), std::max(0, w - mark - gap - 24));
	const int left = x + std::max(12, (w - mark - gap - textW) / 2);
	DrawSteamMark(p, left, y + (h - mark) / 2, mark, ink);
	p.TextCaps(left + mark + gap, y, textW + 4, h, label, ink, DT_LEFT | DT_VCENTER | DT_SINGLELINE, 1);
	if (enabled) p.AddHit(x, y, w, h, action, arg);
}

int PaintLeagueAccount(Painter &p, int x, int y, int w, const LeagueLinkActions &actions, int mx, int my)
{
	const LeagueLinkView link = LeagueLinkState();
	int cy = y;
	PaintSectionLabel(p, x, cy, w, 22, "League account");
	cy += 34;
	auto error = [&]() {
		if (link.error.empty()) return;
		p.Font(3);
		cy += Wrapped(p, x, cy, w, link.error, pal::bad) + 14;
	};
	switch (link.phase) {
	case LeagueLinkPhase::Starting:
		Busy(p, x, cy, w, "Asking the league for a code...");
		cy += 40;
		break;
	case LeagueLinkPhase::Waiting: {
		if (!link.steamUrl.empty()) {
			p.Spinner(x + 11, cy + 12, 9, 4, GetTickCount());
			p.Font(0);
			cy += std::max(24, Wrapped(p, x + 32, cy, w - 32, "Sign in to Steam in the window that opened...", pal::body)) + 4;
			const int64_t left = link.expiresAt ? link.expiresAt - EpochMs() : 0;
			if (left > 0) {
				p.Font(3);
				p.raw = true;
				p.Text(x + 32, cy, w - 32, 22, TrFmt("The link is valid for %s.", {Clock(left)}), pal::caption);
				p.raw = false;
				cy += 24;
			}
			cy += 14;
			const int openW = std::min({w, 240, std::max(160, w - 112)}), cancelW = std::min(160, std::max(0, w - openW - 12));
			PaintSteamButton(p, x, cy, openW, 44, "Open again", actions.open, 0, mx, my, true, false);
			if (cancelW >= 100) PaintGhostButton(p, x + openW + 12, cy, cancelW, 44, "Cancel", actions.cancel, false, true, mx, my);
			cy += 44 + 18;
			p.Fill(x, cy, w, 1, pal::hairline);
			cy += 12;
			p.Font(3);
			p.raw = true;
			cy += Wrapped(p, x, cy, w, TrFmt("Not opening? Type this code at %s: %s", {LeagueUrlDisplay(link.url), LeagueCodeDisplay(link.code)}), pal::caption);
			p.raw = false;
			break;
		}
		p.Font(0);
		cy += Wrapped(p, x, cy, w, "Open this page, sign in with Steam and enter the code:", pal::body) + 8;
		p.Font(1);
		TextAsIs(p, x, cy, w, 26, LeagueUrlDisplay(link.url), pal::text);
		cy += 34;
		{
			BigFont font(p, 72);
			p.raw = true;
			p.TextCaps(x - 2, cy, w, 84, LeagueCodeDisplay(link.code), pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE, 6);
			p.raw = false;
		}
		cy += 92;
		const int64_t left = link.expiresAt ? link.expiresAt - EpochMs() : 0;
		Busy(p, x, cy, w, left > 0 ? TrFmt("Waiting for the website. The code is valid for %s.", {Clock(left)}) : Tr("Waiting for the website..."));
		cy += 44;
		const int openW = std::min(w, 280), cancelW = std::min(160, std::max(0, w - openW - 12));
		p.Button(x, cy, openW, 48, "Open the page", actions.open, 0, mx, my, true, true);
		if (cancelW >= 100) PaintGhostButton(p, x + openW + 12, cy, cancelW, 48, "Cancel", actions.cancel, false, true, mx, my);
		cy += 48;
		break;
	}
	case LeagueLinkPhase::Linked: {
		const LeagueBadge badge = PlayerBadgeOf(SteamOwnId());
		const LeagueMeView me = LeagueMeState();
		const std::string name = !link.name.empty() ? link.name : SteamOnlinePlayerName();
		const int av = 62, tx = x + av + 14, tw = std::max(0, w - av - 14);
		const std::shared_ptr<const OnlineAvatar> avatar = SteamAvatar(SteamOwnId());
		if (avatar) p.Image(x, cy, av, av, avatar->bgra.data(), avatar->width, avatar->height);
		else p.Fill(x, cy, av, av, pal::raised);
		p.Frame(x, cy, av, av, pal::edge);
		p.Font(3);
		p.Text(tx, cy + 4, tw, 22, "Linked as", pal::caption);
		p.Font(2);
		p.raw = true;
		const int nameW = tw - LeagueBadgeRoom(badge);
		p.Text(tx, cy + 24, nameW, 38, name, pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		DrawBadgeAfterName(p, tx, cy + 24, nameW, 38, name, badge, mx, my);
		p.raw = false;
		cy += av + 12;
		const LeagueRanked &rk = me.me.ranked;
		p.Font(0);
		if (!me.loaded) p.Text(x, cy, w, 26, me.loading ? "Reading your rank..." : "Your rank will show here.", pal::caption);
		else if (rk.present && rk.placementLeft > 0) p.Text(x, cy, w, 26, TrFmt("Placement: %s games left", {std::to_string(rk.placementLeft)}), pal::textDim);
		else if (rk.present && rk.tier != LeagueTier::None) {
			p.raw = true;
			p.Text(x, cy, w, 26, LeagueRankLabel(rk.tier, rk.division) + "  \xC2\xB7  " + TrFmt("%s Glory", {std::to_string(rk.glory)}), LeagueTierInk(rk.tier));
			p.raw = false;
		}
		else p.Text(x, cy, w, 26, "Unranked: you have not played ranked yet.", pal::textDim);
		cy += 34;
		p.Font(3);
			if (actions.badge && me.loaded) cy += PaintBadgeChoice(p, x, cy, w, me.me, actions.badge, mx, my) + 12;
		error();
		PaintGhostButton(p, x, cy, std::min(w, 200), 44, "Unlink", actions.unlink, false, true, mx, my);
		cy += 44;
		break;
	}
	case LeagueLinkPhase::Unlinking:
		Busy(p, x, cy, w, "Unlinking...");
		cy += 40;
		break;
	default: {
		p.Font(0);
		cy += Wrapped(p, x, cy, w,
				  "Link your Steam account to the Imperivm Resurrected league. From then on every online game you play is recorded, and ranked "
				  "play will use it.",
				  pal::body) +
			16;
		p.Font(3);
		if (link.otherAccount) cy += Wrapped(p, x, cy, w, "This computer was linked by another Steam user. Link it again for yours.", pal::caption) + 12;
		if (!link.steamReady) cy += Wrapped(p, x, cy, w, "Steam is not available. Open Steam to link your account.", pal::warn) + 12;
		error();
		PaintSteamButton(p, x, cy, std::min(w, 300), 48, "Link with Steam", actions.start, 0, mx, my, link.steamReady, true);
		cy += 48;
		break;
	}
	}
	return cy - y;
}
