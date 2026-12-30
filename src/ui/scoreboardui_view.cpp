// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/scoreboardui_view.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

#include "core/keypixel.h"
#include "core/teamcolors.h"
#include "ui/leagueui.h"
#include "ui/patronui.h"
#include "ui/screenscale.h"
#include "ui/widgets.h"

using namespace ui;

namespace {
constexpr int kHead = 24, kRow = 20, kGap = 7, kBetween = 8, kBarW = 4, kBarH = 15, kDot = 9, kStripeW = 3, kStripeGap = 6, kBadge = 18, kBadgeGap = 4, kNamesMin = 90, kNamesMax = 172;
constexpr COLORREF kOwn = RGB(0x7f, 0xb4, 0xf0), kRival = RGB(0xff, 0x6f, 0x6d);
// Room for the rim of what touches the edges.
constexpr int kRim = 2;

// The texts have a black rim to be read over the map; the colours of the players and the badges have none.
enum class Layer { Rimmed, Plain };

Canvas g_canvas;

COLORREF ColorOf(uint32_t rgb) { return RGB(rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255); }

struct Sizes {
	std::vector<int> names, values;
	int w = 0, h = 0;
};

class Board {
public:
	explicit Board(const ScoreboardView &view) : view_(view), pair_(ScoreFaceToFace(view.teams)), alone_(ScoreFreeForAll(view.teams)),
		stripe_(!pair_ && std::any_of(view.teams.begin(), view.teams.end(), [](const ScoreTeam &t) { return t.color > 0; }) ? kStripeW + kStripeGap : 0) {}

	void Measure(Painter &p)
	{
		s_ = Sizes();
		if (pair_) {
			for (const ScoreTeam &t : view_.teams) {
				s_.names.push_back(NamesWidth(p, t.players));
				s_.values.push_back(ValuesWidth(p, t.players));
			}
			// The title and the total of the player's own team share a line.
			Head(p);
			const int need = p.TextWidth(Title()) + 12 + p.TextWidth(Text(view_.teams[0].total));
			s_.names[0] = std::max(s_.names[0], need - s_.values[0] - 2 * kGap - kBarW);
			s_.w = Column(0) + kBetween + Column(1);
			s_.h = kHead + kRow * static_cast<int>(std::max(view_.teams[0].players.size(), view_.teams[1].players.size()));
		}
		else {
			std::vector<ScorePlayer> all;
			for (const ScoreTeam &t : view_.teams) all.insert(all.end(), t.players.begin(), t.players.end());
			s_.names.push_back(NamesWidth(p, all));
			s_.values.push_back(ValuesWidth(p, all));
			Head(p);
			int head = p.TextWidth(Title());
			for (const ScoreTeam &t : view_.teams) head += t.color ? 10 + p.TextWidth(Text(t.total)) : 0;
			s_.names[0] = std::max(s_.names[0], head - stripe_ - kDot - 2 * kGap - s_.values[0]);
			s_.w = stripe_ + kDot + kGap + s_.names[0] + kGap + s_.values[0];
			s_.h = kHead + kRow * static_cast<int>(all.size()) + (alone_ || view_.teams.empty() ? 0 : kGap * static_cast<int>(view_.teams.size() - 1));
		}
		s_.w += 2 * kRim;
		s_.h += 2 * kRim;
	}
	int Width() const { return s_.w; }
	int Height() const { return s_.h; }

	void Paint(Painter &p, Layer layer) const
	{
		if (pair_) PaintPair(p, layer);
		else PaintList(p, layer);
	}
	std::vector<ScoreShine> Shines(Painter &p) const
	{
		std::vector<ScoreShine> out;
		Rows([&](const ScorePlayer &who, int x, int y, int w, int side) {
			const ScoreLook &look = Look(who);
			if (who.out || !PatronShines(look.patron)) return;
			const NamePlace at = PlaceOf(p, who, pair_ ? side ? x + w - s_.names[side] : x : x + kDot + kGap, s_.names[side], pair_ && side);
			const RECT laurel = p.R(at.x + at.clan, y, at.laurel, kRow), name = p.R(at.x + at.clan + at.laurel, y, at.nameW, kRow);
			out.push_back({static_cast<int>(laurel.left), static_cast<int>(name.left), static_cast<int>(name.right), static_cast<int>(name.top),
				static_cast<int>(name.bottom), look.patron});
		});
		return out;
	}
	// Those out of the match are darker, and struck through: where their rows are.
	std::vector<RECT> Faded(const Painter &p) const
	{
		std::vector<RECT> out;
		Rows([&](const ScorePlayer &who, int x, int y, int w, int) {
			if (who.out) out.push_back(p.R(x, y, w, kRow));
		});
		return out;
	}

private:
	std::string Title() const
	{
		return Tr(view_.figure == ScoreFigure::Combat ? "Combat" : view_.figure == ScoreFigure::Economy ? "Economy" : "General");
	}
	std::string Text(int value) const { return std::to_string(value) + (view_.figure == ScoreFigure::Combat ? "%" : ""); }
	const ScoreLook &Look(const ScorePlayer &who) const
	{
		static const ScoreLook kPlain;
		return who.index >= 0 && who.index < static_cast<int>(view_.looks.size()) ? view_.looks[who.index] : kPlain;
	}
	static void Head(Painter &p) { SelectObject(p.dc, BrandFont(BrandFace::Display, 22, p.s)); }
	static void Name(Painter &p) { SelectObject(p.dc, BrandFont(BrandFace::UiStrong, 13, p.s)); }

	static int LaurelRoom(const ScoreLook &look) { return look.patron == PatronTier::None ? 0 : NameLaurelSize(kRow) + kNameLaurelGap; }
	static int BadgeRoom(const ScoreLook &look) { return look.badge.Shown() ? kBadge + kBadgeGap : 0; }
	int NamesWidth(Painter &p, const std::vector<ScorePlayer> &players) const
	{
		int w = kNamesMin;
		Name(p);
		for (const ScorePlayer &who : players) {
			const ScoreLook &look = Look(who);
			const int rest = LaurelRoom(look) + p.TextWidth(who.name) + 1 + BadgeRoom(look);
			w = std::max(w, rest + ClanTagRoom(p, kNamesMax, kRow, look.clan, rest));
		}
		return std::min(w, kNamesMax);
	}
	int ValuesWidth(Painter &p, const std::vector<ScorePlayer> &players) const
	{
		int w = 0;
		Name(p);
		for (const ScorePlayer &who : players) w = std::max(w, who.out ? 0 : p.TextWidth(Text(who.value)) + 1);
		return w;
	}
	int Column(int side) const { return s_.names[side] + kGap + s_.values[side] + kGap + kBarW; }

	// Each player's row: work(who, x, y, w, side).
	template <class Work> void Rows(const Work &work) const
	{
		int y = kRim + kHead;
		for (size_t t = 0; t < view_.teams.size(); t++) {
			if (pair_) y = kRim + kHead;
			for (const ScorePlayer &who : view_.teams[t].players) {
				if (pair_) work(who, t ? kRim + Column(0) + kBetween : kRim, y, Column(static_cast<int>(t)), static_cast<int>(t));
				else work(who, kRim + stripe_, y, s_.w - 2 * kRim - stripe_, 0);
				y += kRow;
			}
			if (!alone_) y += kGap;
		}
	}

	// `right`: against the right of its room.
	struct NamePlace {
		int x = 0, clan = 0, laurel = 0, nameW = 0, badge = 0;
	};
	static NamePlace PlaceOf(Painter &p, const ScorePlayer &who, const ScoreLook &look, int x, int w, bool right)
	{
		NamePlace at;
		at.laurel = LaurelRoom(look);
		at.badge = BadgeRoom(look);
		Name(p);
		at.nameW = p.TextWidth(who.name) + 1;
		at.clan = ClanTagRoom(p, w, kRow, look.clan, at.laurel + at.nameW + at.badge);
		at.nameW = std::min(at.nameW, w - at.clan - at.laurel - at.badge);
		at.x = right ? x + w - at.clan - at.laurel - at.nameW - at.badge : x;
		return at;
	}
	NamePlace PlaceOf(Painter &p, const ScorePlayer &who, int x, int w, bool right) const { return PlaceOf(p, who, Look(who), x, w, right); }
	// In the order of the rooms: the clan, the laurel, the name in the colour of the patron and the badge of the league.
	void PaintName(Painter &p, const ScorePlayer &who, int x, int y, int w, bool right, Layer layer) const
	{
		const ScoreLook &look = Look(who);
		const NamePlace at = PlaceOf(p, who, x, w, right);
		const int clan = at.clan, laurel = at.laurel, nameW = at.nameW, badge = at.badge;
		x = at.x;
		if (layer == Layer::Plain) {
			if (!look.badge.Shown()) return;
			const int bx = x + clan + laurel + nameW + kBadgeGap, by = y + (kRow - kBadge) / 2;
			DrawLeagueBadge(p, bx, by, kBadge, look.badge);
			DrawLeagueBadgeCount(p, bx, by, kBadge, look.badge);
			return;
		}
		if (clan) DrawClanTag(p, x, y, w, kRow, look.clan, laurel + nameW + badge, -1000, -1000);
		x += clan;
		COLORREF ink = pal::text;
		if (laurel) {
			const PatronColors colors = PatronColorsOf(look.patron);
			const int size = NameLaurelSize(kRow);
			PaintWreath(p, x, y + (kRow - size) / 2, size, colors.laurel);
			ink = colors.name;
		}
		Name(p);
		p.Text(x + laurel, y, nameW, kRow, who.name, ink, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		if (who.out) p.Fill(x + laurel - 1, y + kRow / 2 + 1, nameW + 1, 1, ink);
	}
	void PaintValue(Painter &p, const ScorePlayer &who, int x, int y, int w, UINT align) const
	{
		if (who.out) return;
		Name(p);
		p.Text(x, y, w, kRow, Text(who.value), pal::text, align | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
	}

	COLORREF PairInk(int side) const { return view_.teams[side].color ? ColorOf(RoomTeamColor(view_.teams[side].color)) : side ? kRival : kOwn; }
	void PaintPair(Painter &p, Layer layer) const
	{
		const UINT line = DT_VCENTER | DT_SINGLELINE | DT_NOCLIP;
		if (layer == Layer::Rimmed) {
			Head(p);
			p.Text(kRim, kRim, Column(0), kHead, Title(), pal::text, DT_LEFT | line);
			p.Text(kRim, kRim, Column(0), kHead, Text(view_.teams[0].total), PairInk(0), DT_RIGHT | line);
			p.Text(kRim + Column(0) + kBetween, kRim, Column(1), kHead, Text(view_.teams[1].total), PairInk(1), DT_LEFT | line);
		}
		Rows([&](const ScorePlayer &who, int x, int y, int w, int side) {
			const int names = s_.names[side], values = s_.values[side];
			PaintName(p, who, side ? x + w - names : x, y, names, side != 0, layer);
			if (layer == Layer::Rimmed) PaintValue(p, who, side ? x + kBarW + kGap : x + names + kGap, y, values, side ? DT_LEFT : DT_RIGHT);
			else p.Fill(side ? x : x + w - kBarW, y + (kRow - kBarH) / 2, kBarW, kBarH, ColorOf(who.rgb));
		});
	}
	void PaintList(Painter &p, Layer layer) const
	{
		if (layer == Layer::Rimmed) {
			Head(p);
			p.Text(kRim, kRim, s_.w - 2 * kRim, kHead, Title(), pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
			int right = s_.w - kRim;
			// Only the teams: whoever plays alone has the same figure in their row.
			for (size_t i = view_.teams.size(); i-- > 0;) {
				if (!view_.teams[i].color) continue;
				const std::string total = Text(view_.teams[i].total);
				const int w = p.TextWidth(total);
				p.Text(right - w, kRim, w, kHead, total, ColorOf(RoomTeamColor(view_.teams[i].color)), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
				right -= w + 10;
			}
		}
		else if (stripe_) {
			int y = kRim + kHead;
			for (const ScoreTeam &t : view_.teams) {
				const int h = kRow * static_cast<int>(t.players.size());
				if (t.color) p.Fill(kRim, y + 2, kStripeW, h - 4, ColorOf(RoomTeamColor(t.color)));
				y += h + kGap;
			}
		}
		Rows([&](const ScorePlayer &who, int x, int y, int w, int) {
			PaintName(p, who, x + kDot + kGap, y, s_.names[0], false, layer);
			if (layer == Layer::Rimmed) PaintValue(p, who, x + w - s_.values[0], y, s_.values[0], DT_RIGHT);
			else p.Ellipse(x, y + (kRow - kDot) / 2, kDot, kDot, ColorOf(who.rgb));
		});
	}

	const ScoreboardView &view_;
	const bool pair_, alone_;
	// The room of the line beside each team, in its colour.
	const int stripe_;
	Sizes s_;
};

uint32_t Over(uint32_t under, uint32_t top)
{
	const uint32_t left = 255 - (top >> 24);
	uint32_t out = 0;
	for (int shift = 0; shift < 32; shift += 8) out |= std::min(255u, (top >> shift & 255) + ((under >> shift & 255) * left + 127) / 255) << shift;
	return out;
}

// What a layer has, with its opacity: from what it leaves over black and over white.
bool Take(const Board &board, Layer layer, float s, std::vector<uint32_t> &out)
{
	for (const bool white : {false, true}) {
		PanelRender r(g_canvas, nullptr, 0, 0);
		if (!r.Begin(board.Width(), board.Height(), 0, false, s)) return false;
		r.p.raw = true;
		const size_t count = static_cast<size_t>(g_canvas.w) * g_canvas.h;
		GdiFlush();
		std::fill(g_canvas.bits, g_canvas.bits + count, white ? 0xffffffu : 0u);
		board.Paint(r.p, layer);
		GdiFlush();
		if (!white) {
			out.assign(g_canvas.bits, g_canvas.bits + count);
			continue;
		}
		for (size_t i = 0; i < count; i++) {
			out[i] = SeeThroughArgb(out[i], g_canvas.bits[i]);
		}
	}
	return true;
}

// Black around what is there, `reach` pixels far.
void Rim(std::vector<uint32_t> &px, int w, int h, int reach)
{
	const std::vector<uint32_t> was = px;
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			uint32_t a = 0;
			for (int v = std::max(0, y - reach); v <= std::min(h - 1, y + reach); v++) {
				for (int u = std::max(0, x - reach); u <= std::min(w - 1, x + reach); u++) a = std::max(a, was[static_cast<size_t>(v) * w + u] >> 24);
			}
			uint32_t &to = px[static_cast<size_t>(y) * w + x];
			to = Over(a << 24, to);
		}
	}
}
}

PaintedScoreboard PaintScoreboard(const ScoreboardView &view, int screenW, int screenH)
{
	if (view.teams.empty()) return {};
	const float s = std::max(1.0f, ScreenViewFor(screenW, screenH).s);
	Board board(view);
	{
		PanelRender r(g_canvas, nullptr, 0, 0);
		if (!r.Begin(8, 8, 0, false, s)) return {};
		r.p.raw = true;
		board.Measure(r.p);
	}
	std::vector<uint32_t> art;
	auto out = std::make_shared<ScoreboardPicture>();
	if (!Take(board, Layer::Rimmed, s, out->px) || !Take(board, Layer::Plain, s, art)) return {};
	out->w = g_canvas.w;
	out->h = g_canvas.h;
	out->figure = view.figure;
	Rim(out->px, out->w, out->h, std::max(1, static_cast<int>(s * 0.8f)));
	for (size_t i = 0; i < art.size(); i++) out->px[i] = Over(out->px[i], art[i]);
	Painter p{g_canvas.dc, s, 0, 0, nullptr};
	for (const RECT &r : board.Faded(p)) {
		for (int y = r.top; y < std::min<int>(r.bottom, out->h); y++) {
			for (int x = std::max<int>(0, r.left - kRim); x < std::min<int>(r.right + kRim, out->w); x++) {
				uint32_t &px = out->px[static_cast<size_t>(y) * out->w + x];
				// As solid as the rest: see-through, a name looks like a shadow over the map.
				uint32_t faded = px & 0xff000000;
				for (int shift = 0; shift < 24; shift += 8) faded |= (px >> shift & 255) * 13 / 20 << shift;
				px = faded;
			}
		}
	}
	return {out, board.Shines(p), s};
}

std::shared_ptr<const ScoreboardPicture> ShineScoreboard(const PaintedScoreboard &painted, uint32_t now)
{
	std::shared_ptr<ScoreboardPicture> lit;
	const float s = painted.scale;
	for (const ScoreShine &at : painted.shines) {
		const int h = at.bottom - at.top, slant = static_cast<int>(h / s) / 2;
		int centre = 0;
		if (!PatronLight(static_cast<int>(at.left / s), static_cast<int>(at.right / s), slant, now, centre)) continue;
		if (!lit) lit = std::make_shared<ScoreboardPicture>(*painted.picture);
		const PatronColors colors = PatronColorsOf(at.tier);
		for (int y = std::max(0, at.top); y < std::min(at.bottom, lit->h); y++) {
			const float middle = (centre + slant * static_cast<float>(at.bottom - y) / h) * s, reach = kPatronLightSoft / 2 * s;
			for (int x = std::max({0, at.left, static_cast<int>(middle - reach)}); x < std::min({at.right, lit->w, static_cast<int>(middle + reach) + 1}); x++) {
				const float close = 1 - std::abs(x - middle) / reach;
				if (close <= 0) continue;
				// What there is of the ink in the pixel, over its black rim: the light takes it to its own colour.
				const COLORREF ink = x < at.name ? colors.laurel : colors.name;
				uint32_t &px = lit->px[static_cast<size_t>(y) * lit->w + x];
				const int most = std::max({px >> 16 & 255, px >> 8 & 255, px & 255}), full = std::max({GetRValue(ink), GetGValue(ink), GetBValue(ink)});
				const float part = std::min(1.0f, static_cast<float>(most) / full) * std::min(1.0f, close * 1.5f);
				auto toward = [&](int shift, int from, int to) {
					const int value = static_cast<int>(px >> shift & 255) + static_cast<int>((to - from) * part);
					return static_cast<uint32_t>(std::clamp(value, 0, static_cast<int>(px >> 24))) << shift;
				};
				px = (px & 0xff000000) | toward(16, GetRValue(ink), GetRValue(colors.light)) | toward(8, GetGValue(ink), GetGValue(colors.light)) |
					toward(0, GetBValue(ink), GetBValue(colors.light));
			}
		}
	}
	return lit ? lit : painted.picture;
}
