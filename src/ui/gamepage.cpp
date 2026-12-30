// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include "ui/gamepage.h"

#include <algorithm>
#include <memory>
#include <mutex>
#include <vector>

#include "core/log.h"
#include "game/profiles.h"
#include "i18n/tr.h"
#include "net/leagueclient.h"
#include "net/patrons.h"
#include "net/steamnet.h"
#include "ui/coverart.h"
#include "ui/emptystate.h"
#include "ui/fullscreen.h"
#include "ui/gameart.h"
#include "ui/leaguemapthumb.h"
#include "ui/leaguemastery.h"
#include "ui/leaguerewards.h"
#include "ui/leagueui.h"
#include "ui/loading.h"
#include "ui/modui.h"
#include "ui/mpui.h"
#include "ui/patronui.h"
#include "ui/playername.h"
#include "ui/profileui.h"
#include "ui/statsview.h"
#include "ui/tableview.h"
#include "ui/widgets.h"

using namespace ui;

namespace {

enum Action { kActNone, kActBack, kActStats, kActPlayer, kActSteam, kActTable };

struct Page {
	bool open = false;
	// By the league's number, until its answer is here; a sheet given is ready at once.
	bool asked = false;
	LeagueGameKind kind = LeagueGameKind::Match;
	int64_t id = 0;
	unsigned builtSerial = 0;
	std::string error;
	std::shared_ptr<const GameSheet> sheet;
	StatsFilters filters;
	std::vector<Hit> hits;
	bool mouseDown = false;
	int mouseX = -10000, mouseY = -10000;
	int left = 0;
	float scale = 1;
	// The matches found when it opened: one found closes it, so the call to accept it shows.
	bool serialKnown = false;
	unsigned foundSerial = 0;
};

std::mutex g_lock;
Page g_page;
Canvas g_canvas;

void Open(Page page)
{
	page.open = true;
	std::lock_guard<std::mutex> lock(g_lock);
	page.mouseX = g_page.mouseX;
	page.mouseY = g_page.mouseY;
	g_page = std::move(page);
}

void OpenAsked(LeagueGameKind kind, int64_t id)
{
	if (id <= 0) return;
	Page page;
	page.asked = true;
	page.kind = kind;
	page.id = id;
	Open(std::move(page));
	LeagueGameDetailRequest(kind, id);
	LogI("profile", "page of a finished game opened");
}

const UINT kFit = DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;

void Raw(Painter &p, int x, int y, int w, int h, const std::string &text, COLORREF c, UINT fmt)
{
	p.raw = true;
	p.Text(x, y, w, h, text, c, fmt | kFit);
	p.raw = false;
}

// One player: the picture, the hero of the civilization, and the name over it; mirrored on the right side.
void PaintPerson(Painter &p, const GameSheet::Person &q, int x, int y, int w, int face, bool right, int arg, int mx, int my)
{
	// Without room for a name beside both, the hero stays.
	const bool narrow = w < 2 * face + 100;
	const int hero = GameArtWidth(face), own = narrow ? 0 : face + 6, faces = own + hero, fx = right ? x + w - face : x, hx = right ? x + w - own - hero : x + own;
	const int tx = right ? x : x + faces + 14, tw = w - faces - 14;
	const bool hot = q.id && p.Hover(x, y, w, face + 4, mx, my);
	if (!narrow) PaintFramedAvatar(p, fx, y, face, q.id, q.name, q.id ? PlayerFrameOf(q.id) : LeagueFrame());
	p.Fill(narrow ? hx : fx, y + face, narrow ? hero : face, 4, q.color);
	DrawGameArt(p, hx, y, face, CivPortrait(q.civ));
	const UINT side = right ? DT_RIGHT : DT_LEFT;
	const bool large = face >= 90;
	const int nameH = large ? 34 : 24, lineH = large ? 24 : 20, block = nameH + lineH + (q.hasDelta && large ? lineH : 0), ty = y + (face - block) / 2;
	if (large) SelectObject(p.dc, BrandFont(BrandFace::UiStrong, 24, p.s));
	else p.Font(1);
	Raw(p, tx, ty, tw, nameH, q.name, hot ? pal::redText : pal::text, side);
	std::string line = LeagueCivName(q.civ);
	p.Font(3);
	const std::string delta = q.hasDelta ? TrFmt("%s Glory", {GameDeltaText(q.delta)}) : std::string();
	const COLORREF ink = q.delta > 0 ? pal::ok : q.delta < 0 ? pal::redText : pal::textDim;
	if (large) {
		p.Font(0);
		Raw(p, tx, ty + nameH, tw, lineH, line, pal::textDim, side);
		if (q.hasDelta) Raw(p, tx, ty + nameH + lineH, tw, lineH, delta, ink, side);
	}
	else {
		p.raw = true;
		const int dw = q.hasDelta ? p.TextWidth(delta) + 14 : 0;
		p.raw = false;
		Raw(p, right ? tx : tx, ty + nameH, tw - dw, lineH, line, pal::textDim, side);
		if (dw) Raw(p, tx, ty + nameH, tw, lineH, delta, ink, right ? DT_LEFT : DT_RIGHT);
	}
	if (q.id) p.AddHit(x, y, w, face + 4, kActPlayer, arg);
}

constexpr int kBannerH = 192, kCenterW = 300;

// Who against whom, over the land of the first one's civilization: the side looked from on the left, and where it was in the middle.
void PaintBanner(Painter &p, const GameSheet &g, int x, int y, int w, int mx, int my)
{
	PaintGlassCard(p, x, y, w, kBannerH);
	const std::string &civ = g.sides[0].empty() ? std::string() : g.sides[0].front().civ;
	DrawCivLandscape(p, x + 1, y + 1, w - 2, kBannerH - 2, civ, LandscapeLook::Faces);
	const int pad = 24, half = (w - kCenterW) / 2 - pad;
	for (int side = 0; side < 2; side++) {
		const bool right = side == 1;
		const std::vector<GameSheet::Person> &people = g.sides[side];
		int sx = right ? x + w - pad - half : x + pad, sw = half, top = y + 14;
		if (people.empty()) continue;
		if (g.clans[side].Shown()) {
			const int eh = 128, ew = ClanEmblemWidth(eh);
			DrawClanEmblem(p, right ? sx + sw - ew : sx, y + (kBannerH - eh) / 2, eh, g.clans[side].emblem);
			if (!right) sx += ew + 20;
			sw -= ew + 20;
		}
		SelectObject(p.dc, BrandFont(BrandFace::Display, 30, p.s));
		std::string word = g.winner < 0 ? std::string() : Tr(g.winner == side ? "Victory" : "Defeat");
		if (g.clans[side].Shown()) word = (g.clans[side].name.empty() ? g.clans[side].tag : g.clans[side].name) + (word.empty() ? "" : "  \xC2\xB7  " + word);
		p.raw = true;
		p.TextCaps(sx, top, sw, 34, word, g.winner == side ? pal::ok : pal::redText, (right ? DT_RIGHT : DT_LEFT) | kFit, 1);
		p.raw = false;
		top += 38;
		const int room = y + kBannerH - 14 - top, n = static_cast<int>(people.size());
		const int columns = n > 2 ? 2 : 1, rows = (n + columns - 1) / columns, gap = 10, cw = (sw - (columns - 1) * 16) / columns;
		const int face = std::max(24, std::min(110, (room - (rows - 1) * gap) / rows - 4));
		for (int i = 0; i < n; i++) PaintPerson(p, people[i], sx + (i % columns) * (cw + 16), top + (i / columns) * (face + 4 + gap), cw, face, right, side * 100 + i, mx, my);
	}
	const int cx = x + (w - kCenterW) / 2, thumb = 96;
	if (!g.mapType.empty()) PaintLeagueMapThumb(p, cx + (kCenterW - thumb) / 2, y + 14, thumb, g.mapType);
	else if (!g.sides[1].empty()) {
		SelectObject(p.dc, BrandFont(BrandFace::Display, 72, p.s));
		p.TextCaps(cx, y + 14, kCenterW, thumb, "VS", pal::redText, DT_CENTER | DT_VCENTER | DT_SINGLELINE, 1);
	}
	int ty = y + 14 + thumb + 8;
	p.Font(3);
	const std::string lines[] = {g.map, g.durationMs ? GameLengthText(g.durationMs) : std::string(), GameDateText(g.at)};
	for (const std::string &line : lines) {
		if (line.empty()) continue;
		Raw(p, cx, ty, kCenterW, 21, line, &line == &lines[2] ? pal::textDim : pal::text, DT_CENTER);
		ty += 22;
	}
}

void PaintPage(Painter &p, const Page &page, const ScreenView &screen)
{
	const ScreenLayout l = ScreenLayoutFor(screen.w, screen.h, false);
	const std::vector<GhostButton> buttons = {{"Back", kActBack, true, true}};
	const int right = PaintHeaderActions(p, l, buttons, page.mouseX, page.mouseY);
	const int x = l.margin, w = screen.w - 2 * l.margin, top = l.top, bottom = screen.h - l.margin;
	p.raw = true;
	PaintScreenTitle(p, l, page.sheet ? page.sheet->kind : Tr("Game"), {}, right, page.mouseX, page.mouseY);
	p.raw = false;
	const int statsY = top + kBannerH + 20;
	if (!page.sheet) {
		PaintGlassCard(p, x, top, w, page.error.empty() ? kBannerH : bottom - top);
		if (!page.error.empty()) {
			PaintEmptyState(p, x, top, w, bottom - top, Tr(page.error));
			return;
		}
		for (int side = 0; side < 2; side++) PaintSkeleton(p, side ? x + w - 24 - 110 : x + 24, top + 50, 110, 110);
		PaintSkeleton(p, x + (w - 96) / 2, top + 14, 96, 96);
		PaintSkeleton(p, x, statsY, 260, bottom - statsY);
		PaintSkeleton(p, x + 270, statsY, w - 270, bottom - statsY);
		return;
	}
	const GameSheet &g = *page.sheet;
	PaintBanner(p, g, x, top, w, page.mouseX, page.mouseY);
	if (!g.stats && !g.facts.empty()) {
		// An older game: what the player's record still says of it.
		const int n = static_cast<int>(g.facts.size()), most = w >= 1500 ? 5 : w >= 1100 ? 4 : 3, gap = 12;
		// As many to a row as leave the last one full, or the fullest.
		int columns = most;
		for (int k = most; k >= 3 && n % columns; k--) {
			if (n % k == 0 || n % k > n % columns) columns = k;
		}
		const int rows = (n + columns - 1) / columns;
		const int tw = (w - (columns - 1) * gap) / columns, th = std::min(120, (bottom - statsY - (rows - 1) * gap) / rows);
		for (int i = 0; i < n; i++) {
			const int tx = x + (i % columns) * (tw + gap), ty = statsY + (i / columns) * (th + gap);
			PaintGlassCard(p, tx, ty, tw, th);
			int size = std::min(38, th / 2);
			SelectObject(p.dc, BrandFont(BrandFace::Display, size, p.s));
			p.raw = true;
			const int art = th - 28, lx = tx + 14 + GameArtWidth(art, GameArtLook::Coin) + 16, lw = tx + tw - 12 - lx;
			while (size > 20 && p.TextWidth(g.facts[i].value) > lw) SelectObject(p.dc, BrandFont(BrandFace::Display, size -= 2, p.s));
			p.raw = false;
			DrawGameArt(p, tx + 14, ty + 14, art, g.facts[i].art, GameArtLook::Coin);
			Raw(p, lx, ty + 10, lw, th - 50, g.facts[i].value, pal::text, DT_LEFT);
			p.Font(3);
			Raw(p, lx, ty + th - 38, lw, 22, g.facts[i].label, pal::textDim, DT_LEFT);
		}
		const int restY = statsY + rows * (th + gap), restH = bottom - restY;
		if (restH >= 90) {
			PaintGlassCard(p, x, restY, w, restH);
			PaintEmptyThing(p, x, restY, w, restH, Tr("The charts of this game were not kept."), "scroll");
		}
		return;
	}
	if (!g.stats) {
		PaintGlassCard(p, x, statsY, w, bottom - statsY);
		PaintEmptyThing(p, x, statsY, w, bottom - statsY, Tr("The numbers of this game are no longer kept."), "scroll");
		return;
	}
	StatsPane pane;
	pane.x = x;
	pane.y = statsY;
	pane.w = w;
	pane.h = bottom - statsY;
	pane.data = g.stats.get();
	pane.ids = &g.ids;
	pane.steam = kActSteam;
	pane.table = kActTable;
	pane.filters = &page.filters;
	pane.action = kActStats;
	pane.mx = page.mouseX;
	pane.my = page.mouseY;
	pane.screen = true;
	pane.card = 200;
	PaintStatsView(p, pane);
}

void Close()
{
	std::lock_guard<std::mutex> lock(g_lock);
	g_page.open = false;
	g_page.sheet = nullptr;
	g_page.hits.clear();
}

}

void GamePageOpenMatch(int64_t matchId) { OpenAsked(LeagueGameKind::Match, matchId); }
void GamePageOpenBattle(int64_t battleId) { OpenAsked(LeagueGameKind::Battle, battleId); }
void GamePageOpenGame(int64_t gameId) { OpenAsked(LeagueGameKind::Game, gameId); }

void GamePageShow(const GameSheet &sheet)
{
	Page page;
	page.sheet = std::make_shared<const GameSheet>(sheet);
	Open(std::move(page));
}

bool GamePageIsOpen()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_page.open;
}

void GamePageGameTick()
{
	bool asked = false, serialKnown = false;
	unsigned found = 0, built = 0;
	LeagueGameKind kind = LeagueGameKind::Match;
	int64_t id = 0;
	std::vector<uint64_t> people;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_page.open) return;
		asked = g_page.asked;
		kind = g_page.kind;
		id = g_page.id;
		built = g_page.builtSerial;
		serialKnown = g_page.serialKnown;
		found = g_page.foundSerial;
		if (g_page.sheet) {
			for (const auto &side : g_page.sheet->sides) {
				for (const GameSheet::Person &q : side) {
					if (q.id) people.push_back(q.id);
				}
			}
		}
	}
	const unsigned now = LeagueRankedState().foundSerial;
	if ((!MpUiIsOpen() && !ProfileDialogOpen()) || (serialKnown && now != found)) {
		Close();
		return;
	}
	if (!people.empty()) PatronsWatch(people);
	std::shared_ptr<const GameSheet> sheet;
	std::string error;
	unsigned serial = built;
	if (asked) {
		const LeagueGameDetailView v = LeagueGameDetailState();
		const bool ours = v.kind == kind && v.id == id;
		if (!ours) LeagueGameDetailRequest(kind, id);
		else if (v.serial != built && !v.loading) {
			serial = v.serial;
			if (v.loaded && v.detail) sheet = std::make_shared<const GameSheet>(GameSheetOf(*v.detail, SteamOwnId()));
			else error = v.error;
		}
	}
	std::lock_guard<std::mutex> lock(g_lock);
	if (!g_page.open || g_page.id != id || g_page.kind != kind) return;
	if (!g_page.serialKnown) {
		g_page.serialKnown = true;
		g_page.foundSerial = now;
	}
	g_page.builtSerial = serial;
	if (sheet) g_page.sheet = sheet;
	if (!error.empty()) g_page.error = error;
}

bool GamePageNeedsDraw()
{
	return GamePageIsOpen() && (MpUiNeedsDraw() || ProfileUiNeedsDraw());
}

void GamePageDraw(uint32_t *buf, int w, int h)
{
	Page page;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_page.open) return;
		page = g_page;
	}
	const ScreenView screen = ScreenViewFor(w, h);
	PanelRender r(g_canvas, buf, w, h);
	if (!BeginFullScreen(r, screen, "game page")) return;
	r.Press(page.hits, page.mouseDown, {page.mouseX, page.mouseY});
	UseScreenFonts(r.p);
	PaintPage(r.p, page, screen);
	TablePainted(kTableBoard);
	PaintPlayerNameTips(r.p, screen.w, screen.h);
	r.End();
	std::lock_guard<std::mutex> lock(g_lock);
	if (g_page.open && g_page.id == page.id && g_page.sheet == page.sheet) {
		g_page.hits = std::move(r.hits);
		g_page.left = r.ox;
		g_page.scale = r.s;
	}
}

bool GamePageHandleMessage(UINT msg, WPARAM wp, LPARAM lp)
{
	// The release of the press that closed it: the screen under it acts on releases, and its own Back sits in the same corner.
	static bool swallowRelease = false;
	if (msg == WM_LBUTTONUP && swallowRelease) {
		swallowRelease = false;
		return true;
	}
	if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) swallowRelease = false;
	if (ModUiIsOpen() || !GamePageNeedsDraw()) return false;
	const POINT at = {static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
	bool back = false, consumed = true;
	GameSheet::Person person;
	uint64_t steam = 0;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		switch (msg) {
		case WM_MOUSEMOVE:
			g_page.mouseX = at.x;
			g_page.mouseY = at.y;
			if (TableHeld()) TableMoved(static_cast<int>((at.x - g_page.left) / g_page.scale));
			consumed = false;
			break;
		case WM_LBUTTONDOWN:
		case WM_LBUTTONDBLCLK: {
			g_page.mouseDown = true;
			const Hit *hit = TopHitAt(g_page.hits, at);
			if (!hit) break;
			if (hit->action == kActBack) back = true;
			else if (hit->action == kActTable) TableDown(hit->arg, static_cast<int>((at.x - g_page.left) / g_page.scale), msg == WM_LBUTTONDBLCLK);
			else if (hit->action == kActStats) StatsViewPress(g_page.filters, hit->arg, hit->r, at.x);
			else if (hit->action == kActSteam && g_page.sheet) {
				const auto id = g_page.sheet->ids.find(hit->arg);
				if (id != g_page.sheet->ids.end()) steam = id->second;
			}
			else if (hit->action == kActPlayer && g_page.sheet) {
				const auto &side = g_page.sheet->sides[hit->arg / 100];
				if (hit->arg % 100 < static_cast<int>(side.size())) person = side[hit->arg % 100];
			}
			break;
		}
		case WM_LBUTTONUP:
			// The release of the press that opened it is still the screen's under it.
			consumed = g_page.mouseDown;
			g_page.mouseDown = false;
			if (TableHeld()) TableUp();
			StatsViewRelease(g_page.filters, g_page.sheet ? g_page.sheet->stats.get() : nullptr, {}, at.x);
			break;
		case WM_RBUTTONDOWN: g_page.filters.chart.zoom = ChartSpan(); break;
		case WM_KEYDOWN: back = wp == VK_ESCAPE; break;
		case WM_KEYUP:
		case WM_CHAR: break;
		default: consumed = msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST; break;
		}
	}
	if (back || person.id) {
		Close();
		swallowRelease = msg != WM_KEYDOWN;
	}
	if (steam) SteamOpenProfile(steam);
	if (person.id) ProfileUiOpenPublic(person.id, person.name);
	return consumed;
}
