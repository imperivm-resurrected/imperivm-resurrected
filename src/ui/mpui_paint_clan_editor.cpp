// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "core/clanemblem_data.h"
#include "i18n/tr.h"
#include "net/leagueclient.h"
#include "net/steamnet.h"
#include "ui/clanemblemart.h"
#include "ui/colorwheel.h"
#include "ui/hovertip.h"
#include "ui/leagueui.h"
#include "ui/mpui_clans.h"
#include "ui/mpui_clans_kit.h"
#include "ui/mpui_internal.h"
#include "ui/mpui_ranked_kit.h"
#include "ui/mpui_tourney_kit.h"

using namespace mpui_impl;
using namespace mpui_impl::clans_kit;

namespace mpui_impl {
namespace {

void Title(Painter &p, int x, int y, int w, const char *text) { Caps(p, x, y, w, 20, text, pal::redText); }

// A square to pick a piece in; lit when it is the one in use.
void Tile(Painter &p, const State &st, int x, int y, int w, int h, int arg, bool on)
{
	const bool hot = p.Hover(x, y, w, h, st.mouseX, st.mouseY);
	p.Fill(x, y, w, h, hot && !on ? pal::wellHover : pal::field);
	p.Frame(x, y, w, h, on ? pal::red : hot ? pal::edgeHot : pal::hairline);
	if (on) p.Frame(x + 1, y + 1, w - 2, h - 2, pal::red);
	p.AddHit(x, y, w, h, kClanAct, arg);
}

// The icons of the tools, in a box 20 wide.
struct Tool {
	int click;
	const char *label;
	ControlKey keys;
	std::vector<Stroke> strokes;
};

const std::vector<Tool> &Tools()
{
	static const std::vector<Tool> tools = {
		{kClFlip, "Flip", {}, {{10, 2, 10, 5}, {10, 8.5f, 10, 11.5f}, {10, 15, 10, 18}, {7, 5, 1.5f, 15}, {1.5f, 15, 7, 15}, {7, 5, 7, 15}, {13, 5, 18.5f, 15}, {18.5f, 15, 13, 15}, {13, 5, 13, 15}}},
		{kClCentre, "Centre", {}, {{10, 1.5f, 10, 6}, {10, 14, 10, 18.5f}, {1.5f, 10, 6, 10}, {14, 10, 18.5f, 10}, {10, 9.7f, 10, 10.3f}}},
		{kClCopy, "Duplicate", {}, {{2, 2, 13, 2}, {2, 2, 2, 13}, {13, 2, 13, 4}, {2, 13, 4, 13}, {7, 7, 18, 7}, {18, 7, 18, 18}, {18, 18, 7, 18}, {7, 18, 7, 7}}},
		{kClMirror, "Duplicate on the other side", {}, {{10, 2, 10, 5}, {10, 8.5f, 10, 11.5f}, {10, 15, 10, 18}, {1.5f, 6, 7, 6}, {7, 6, 7, 14}, {7, 14, 1.5f, 14}, {1.5f, 14, 1.5f, 6}, {13, 6, 18.5f, 6}, {18.5f, 6, 18.5f, 14}, {18.5f, 14, 13, 14}, {13, 14, 13, 6}, {15.75f, 8.2f, 15.75f, 11.8f}, {14.4f, 10, 17.1f, 10}}},
		{kClShadow, "Shadow", {}, {{2, 2, 13, 2}, {2, 2, 2, 13}, {13, 2, 13, 13}, {2, 13, 13, 13}, {6, 17, 17, 17}, {17, 17, 17, 6}, {6, 15.4f, 15.4f, 15.4f}, {15.4f, 15.4f, 15.4f, 6}}},
		{kClCut, "Cut out", {}, {{2, 2, 18, 2}, {18, 2, 18, 18}, {18, 18, 2, 18}, {2, 18, 2, 2}, {10, 6, 12.8f, 7.2f}, {12.8f, 7.2f, 14, 10}, {14, 10, 12.8f, 12.8f}, {12.8f, 12.8f, 10, 14}, {10, 14, 7.2f, 12.8f}, {7.2f, 12.8f, 6, 10}, {6, 10, 7.2f, 7.2f}, {7.2f, 7.2f, 10, 6}}},
		{kClUp, "Bring forward", {}, {{10, 3, 10, 13}, {5.5f, 7.5f, 10, 3}, {10, 3, 14.5f, 7.5f}, {3, 17, 17, 17}}},
		{kClDown, "Send back", {}, {{10, 7, 10, 17}, {5.5f, 12.5f, 10, 17}, {10, 17, 14.5f, 12.5f}, {3, 3, 17, 3}}},
		{kClDrop, "Remove", {VK_DELETE, 0}, {{3, 5, 17, 5}, {8, 5, 8, 2.5f}, {8, 2.5f, 12, 2.5f}, {12, 2.5f, 12, 5}, {5, 5, 6, 17.5f}, {6, 17.5f, 14, 17.5f}, {14, 17.5f, 15, 5}, {8.5f, 8.5f, 8.8f, 14}, {11.5f, 8.5f, 11.2f, 14}}},
		{kClUndo, "Undo", {'Z', kKeyCtrl}, clans_kit::TurnBackStrokes(false)},
		{kClRedo, "Redo", {'Y', kKeyCtrl}, clans_kit::TurnBackStrokes(true)},
	};
	return tools;
}

// The emblem being made, large, with the layer in hand marked.
void PaintStage(Painter &p, const State &st, int x, int y, int w, int h)
{
	const ClansScreen &c = st.clans;
	const int ew = ClanEmblemWidth(h), ex = x + (w - ew) / 2;
	DrawClanGlow(p, x + w / 2, y + h / 2, std::min(w / 2, h * 3 / 5));
	DrawClanEmblem(p, ex, y, h, c.ed.emblem, c.drag >= 0);
	p.AddHit(x, y, w, h, kClanAct, kClStage);
	const int at = c.ed.selected;
	if (at < 0 || at >= static_cast<int>(c.ed.emblem.layers.size())) return;
	const ClanLayer &l = c.ed.emblem.layers[at];
	const float unit = h / static_cast<float>(kClanBoxH);
	const auto line = [&](double x0, double y0, double x1, double y1, float dash, COLORREF ink) {
		const double len = std::hypot(x1 - x0, y1 - y0);
		const int n = std::max(1, static_cast<int>(len / dash));
		HPEN pen = CreatePen(PS_SOLID, std::max(1, p.S(1)), ink);
		const HGDIOBJ old = SelectObject(p.dc, pen);
		for (int i = 0; i < n; i += 2) {
			const double a = static_cast<double>(i) / n, b = std::min(1.0, static_cast<double>(i + 1) / n);
			MoveToEx(p.dc, static_cast<int>((ex + (x0 + (x1 - x0) * a) * unit) * p.s), static_cast<int>((y + (y0 + (y1 - y0) * a) * unit) * p.s), nullptr);
			LineTo(p.dc, static_cast<int>((ex + (x0 + (x1 - x0) * b) * unit) * p.s), static_cast<int>((y + (y0 + (y1 - y0) * b) * unit) * p.s));
		}
		SelectObject(p.dc, old);
		DeleteObject(pen);
	};
	// Held on the middle, the axis it is on.
	const double middle = kClanShapes[c.ed.emblem.shape].middle;
	if (c.drag == kClStage && c.dragMoved) {
		if (!l.x) line(kClanBoxW / 2.0, 0, kClanBoxW / 2.0, kClanBoxH, 3, pal::redText);
		if (!l.y) line(0, middle, kClanBoxW, middle, 3, pal::redText);
	}
	if (!p.Hover(x, y, w, h, st.mouseX, st.mouseY) && (c.drag < 0 || c.drag == kClWheel || c.drag == kClStrip)) return;
	ClanSpot q[kClanHandles];
	ClanLayerHandles(c.ed.emblem, l, q);
	for (int i = 0; i < 4; i++) line(q[i].x, q[i].y, q[(i + 1) % 4].x, q[(i + 1) % 4].y, 2.4f, pal::text);
	line(q[kClanSide].x, q[kClanSide].y, q[kClanKnob].x, q[kClanKnob].y, 100, pal::text);
	const int size = 10, grab = 18;
	for (int i = 0; i < kClanHandles; i++) {
		// One that would be out of the stage waits at its edge.
		const int cx = std::max(x + size, std::min(x + w - size, static_cast<int>(ex + q[i].x * unit))), cy = std::max(y - 12, std::min(y + h + 12, static_cast<int>(y + q[i].y * unit)));
		const bool on = c.drag == kClHandle ? c.handle == i : c.drag < 0 && p.Hover(cx - grab / 2, cy - grab / 2, grab, grab, st.mouseX, st.mouseY);
		if (i == kClanKnob) {
			p.Ellipse(cx - size / 2 - 1, cy - size / 2 - 1, size + 2, size + 2, pal::field);
			p.Ellipse(cx - size / 2, cy - size / 2, size, size, on ? pal::red : pal::text);
		}
		else {
			p.Fill(cx - size / 2, cy - size / 2, size, size, on ? pal::red : pal::text);
			p.Frame(cx - size / 2, cy - size / 2, size, size, pal::field);
		}
		p.AddHit(cx - grab / 2, cy - grab / 2, grab, grab, kClanAct, ClanArg(kClHandle, i));
	}
}

// The tools of the row under the bars, and the two that undo, beside the emblem.
void PaintTool(Painter &p, const State &st, const Tool &t, int x, int y, int w, bool enabled, bool on)
{
	const bool hot = enabled && p.Hover(x, y, w, 38, st.mouseX, st.mouseY);
	p.Well(x, y, w, 38, hot);
	if (on) p.Frame(x, y, w, 38, pal::red);
	PaintStrokes(p, x + (w - 20) / 2, y + 9, 20, t.strokes, 1.8f, !enabled ? pal::disabled : hot || on ? pal::text : pal::textDim);
	if (enabled) p.AddHit(x, y, w, 38, kClanAct, t.click);
	HoverTip(p, x, y, w, 38, st.mouseX, st.mouseY, Tr(t.label), t.keys);
}

void PaintBar(Painter &p, const State &st, int x, int y, int w, const char *label, const std::string &value, double part, int click, bool enabled, bool middle)
{
	Caps(p, x, y, w - 60, 18, label, enabled ? pal::caption : pal::disabled, DT_LEFT | DT_VCENTER | DT_SINGLELINE, 1);
	p.Font(3);
	RawText(p, x + w - 60, y, 60, 18, enabled ? value : std::string(), pal::textDim, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
	const bool hot = enabled && (st.clans.drag == click || p.Hover(x, y + 16, w, 26, st.mouseX, st.mouseY));
	const int cy = y + 30;
	p.Fill(x, cy - 2, w, 5, pal::field);
	p.Frame(x, cy - 2, w, 5, pal::edge);
	if (enabled) {
		// The turn fills from the middle, where it is none.
		const int at = static_cast<int>(w * part + 0.5), from = middle ? w / 2 : 0;
		p.Fill(x + std::min(at, from), cy - 2, std::abs(at - from), 5, pal::red);
		p.Fill(x + std::max(0, std::min(w - 6, at - 3)), cy - 8, 6, 17, hot ? pal::onRed : pal::text);
		p.AddHit(x, y + 16, w, 26, kClanAct, click);
	}
}

void PaintStageCard(Painter &p, const State &st, int x, int y, int w, int h)
{
	const ClansScreen &c = st.clans;
	const ClanEmblem &e = c.ed.emblem;
	const int mx = st.mouseX, my = st.mouseY, ix = x + 22, iw = w - 44, count = static_cast<int>(e.layers.size());
	PaintGlassCard(p, x, y, w, h);
	const bool any = c.ed.selected >= 0 && c.ed.selected < count;
	const ClanLayer l = any ? e.layers[c.ed.selected] : ClanLayer();
	// As large as they fit in the strip, in as many rows as that takes.
	const int stripH = 74, slots = std::max(count, std::min(kClanLayers, count + 1));
	int tile = 0, rows = 1;
	for (int r = 1; r <= 3; r++) {
		const int each = (slots + r - 1) / r, fits = std::min(46, std::min((iw + 4) / each, (stripH + 4) / r) - 4);
		if (fits <= tile) continue;
		tile = fits;
		rows = r;
	}
	const int below = stripH + 14 + 46 + 48 + 50 + 44 + 22;
	const int eh = std::max(180, std::min(std::min(420, (w - 60) * kClanBoxH / kClanBoxW), h - below - 34));
	const int pad = std::max(0, (h - below - 34 - eh) / 2);
	PaintStage(p, st, x + 1, y + 22 + pad, w - 2, eh);
	for (const Tool &t : Tools()) {
		if (t.click == kClUndo) PaintTool(p, st, t, x + 14, y + 14, 38, c.ed.CanUndo(), false);
		if (t.click == kClRedo) PaintTool(p, st, t, x + 56, y + 14, 38, c.ed.CanRedo(), false);
	}
	Body(p, 14, true);
	RawText(p, x + w - 114, y + 14, 92, 38, std::to_string(count) + " / " + std::to_string(kClanLayers), count < kClanLayers ? pal::caption : pal::redText, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
	HoverTip(p, x + w - 94, y + 14, 80, 38, mx, my, std::string(), Tr("Symbols of the emblem"));
	int cy = y + h - below;

	// The layers, the first at the bottom; the last tile adds one.
	const int each = (slots + rows - 1) / rows, top = cy + (stripH - rows * (tile + 4) + 4) / 2;
	for (int i = 0; i < slots; i++) {
		const int inRow = std::min(each, slots - i / each * each), tx = ix + (iw - inRow * (tile + 4) + 4) / 2 + i % each * (tile + 4), ty = top + i / each * (tile + 4);
		if (i == count) {
			const int plus = std::min(20, tile - 6);
			Tile(p, st, tx, ty, tile, tile, kClAdd, false);
			PaintStrokes(p, tx + (tile - plus) / 2, ty + (tile - plus) / 2, plus, {{10, 4, 10, 16}, {4, 10, 16, 10}}, 2.2f, pal::textDim);
			HoverTip(p, tx, ty, tile, tile, mx, my, std::string(), Tr("Add a symbol"));
			continue;
		}
		const ClanLayer &o = e.layers[i];
		const bool on = i == c.ed.selected, hot = !on && p.Hover(tx, ty, tile, tile, mx, my), cut = o.style == ClanStyle::Cut;
		const uint32_t under = cut ? ClanContrast(0xf1eee8, e.a) > 2 ? 0xf1eee8 : 0x171514 : e.a;
		const int inset = tile / 9;
		p.Fill(tx, ty, tile, tile, colorwheel::Ref(under));
		DrawClanSymbol(p, tx + inset, ty + inset, tile - 2 * inset, o.symbol, cut ? e.a : o.ink, under);
		p.Frame(tx, ty, tile, tile, on ? pal::text : hot ? pal::edgeHot : pal::edge);
		if (on) p.Frame(tx + 1, ty + 1, tile - 2, tile - 2, pal::text);
		p.AddHit(tx, ty, tile, tile, kClanAct, ClanArg(kClLayer, i));
		HoverTip(p, tx, ty, tile, tile, mx, my, std::string(), Tr(kClanSymbols[o.symbol].label));
	}
	cy += stripH + 14;
	const int half = (iw - 24) / 2, second = ix + iw - half;
	const auto percent = [](int v) { return std::to_string(v) + " %"; };
	PaintBar(p, st, ix, cy, half, "Width", percent(l.wide), ClanSizePart(l.wide), kClWideBar, any, false);
	PaintBar(p, st, second, cy, half, "Height", percent(l.high), ClanSizePart(l.high), kClHighBar, any, false);
	cy += 46;
	PaintBar(p, st, ix, cy, half, "Rotation", std::to_string(l.turn) + "\xC2\xB0", (l.turn + kClanMaxTurn) / (2.0 * kClanMaxTurn), kClTurnBar, any, true);
	PaintBar(p, st, second, cy, half, "Opacity", percent(l.opacity), (l.opacity - kClanMinOpacity) / (100.0 - kClanMinOpacity), kClOpacityBar, any && l.style != ClanStyle::Cut, false);
	cy += 48;
	const std::vector<Tool> &tools = Tools();
	const int n = static_cast<int>(tools.size()) - 2, bw = std::min(46, (iw - (n - 1) * 4) / n), bx0 = ix + (iw - (n * bw + (n - 1) * 4)) / 2;
	for (int i = 0; i < n; i++) {
		const Tool &t = tools[i];
		const bool enabled = any && ((t.click != kClCopy && t.click != kClMirror) || count < kClanLayers) && (t.click != kClUp || c.ed.selected + 1 < count) &&
			(t.click != kClDown || c.ed.selected > 0) && (t.click != kClShadow || l.style != ClanStyle::Cut);
		const bool on = any && ((t.click == kClShadow && l.style == ClanStyle::Raised) || (t.click == kClCut && l.style == ClanStyle::Cut));
		PaintTool(p, st, t, bx0 + i * (bw + 4), cy, bw, enabled, on);
	}
	cy += 50;
	p.Button(ix, cy, iw, 44, "Surprise me", kClanAct, kClRandom, mx, my, true, false, 4);
}

int PaintColors(Painter &p, const State &st, int x, int y, int w)
{
	const ClansScreen &c = st.clans;
	const int mx = st.mouseX, my = st.mouseY;
	const char *const names[kClanColors] = {"Symbol", "Background", "Pattern", "Rim"};
	int labelW = 0;
	p.Font(0);
	for (const char *n : names) labelW = std::max(labelW, p.TextWidth(n));
	labelW += 18;
	const int size = std::max(20, std::min(34, (w - labelW + 6) / 15 - 6)), rowH = size + 12;
	const int top = y;
	for (int which = 0; which < kClanColors; which++) {
		const uint32_t now = ClansColorOf(c, which);
		const bool rim = which == kClanRim, enabled = which != kClanInk || (c.ed.selected >= 0 && c.ed.emblem.layers[c.ed.selected].style != ClanStyle::Cut);
		const int n = rim ? 4 : 14;
		p.Font(0);
		p.Text(x, y, labelW, size, names[which], enabled ? pal::body : pal::disabled);
		bool listed = false;
		for (int i = 0; i <= n; i++) {
			const int sx = x + labelW + i * (size + 6);
			const bool free = i == n;
			const uint32_t rgb = free ? now : rim ? kClanRims[i] : kClanInks[i];
			const bool on = free ? !listed : rgb == now;
			listed = listed || (!free && rgb == now);
			const bool hot = enabled && p.Hover(sx, y, size, size, mx, my);
			if (enabled && (on || hot)) p.Frame(sx - 3, y - 3, size + 6, size + 6, on ? pal::text : pal::edgeHot);
			if (enabled && on) p.Frame(sx - 2, y - 2, size + 4, size + 4, pal::text);
			if (free) {
				// Any colour: the wheel in small, with the one picked in its middle.
				static const uint32_t hues[] = {0xd8403c, 0xd9a03a, 0xb8c23e, 0x4fae52, 0x3fa8a8, 0x3f6fc4, 0x7a4fc0, 0xc04f9c};
				for (int k = 0; k < 8; k++) p.Fill(sx + k * size / 8, y, (k + 1) * size / 8 - k * size / 8, size, colorwheel::Ref(hues[k]));
				if (on) p.Fill(sx + size / 4, y + size / 4, size - 2 * (size / 4), size - 2 * (size / 4), colorwheel::Ref(now));
			}
			else p.Fill(sx, y, size, size, colorwheel::Ref(rgb));
			p.Frame(sx, y, size, size, pal::edge);
			if (enabled) p.AddHit(sx, y, size, size, kClanAct, free ? ClanArg(kClFree, which) : ClanArg(kClInk, which | i << 3));
			if (free && enabled) HoverTip(p, sx, y, size, size, mx, my, std::string(), Tr("Another colour"));
		}
		y += rowH;
	}
	return y - top;
}

// The pieces to choose from; returns its height.
int PaintPieces(Painter &p, const State &st, int x, int y, int w)
{
	const ClansScreen &c = st.clans;
	const ClanEmblem &e = c.ed.emblem;
	const int top = y, mx = st.mouseX, my = st.mouseY, gap = 7;
	const int per = std::max(6, (w + gap) / (62 + gap)), tw = (w + gap) / per - gap;
	const int symbol = c.ed.selected >= 0 ? e.layers[c.ed.selected].symbol : -1;
	const auto grid = [&](const char *title, int count, int th, auto draw, int click, int on, const ClanPiece *pieces) {
		Title(p, x, y, w, title);
		y += 30;
		for (int i = 0; i < count; i++) {
			const int tx = x + i % per * (tw + gap), ty = y + i / per * (th + gap);
			Tile(p, st, tx, ty, tw, th, ClanArg(click, i), i == on);
			draw(i, tx, ty, th);
			HoverTip(p, tx, ty, tw, th, mx, my, std::string(), Tr(pieces[i].label));
		}
		y += (count + per - 1) / per * (th + gap) + 15;
	};
	const char *const groups[kClanGroups] = {"Animals", "Figures", "Shapes", "Letters"};
	const int sw = std::min(118, (w - 110) / kClanGroups);
	for (int i = 0; i < kClanGroups; i++) {
		const int sx = x + w - (kClanGroups - i) * (sw + 2) + 2;
		const bool on = i == c.group, hot = !on && p.Hover(sx, y - 6, sw, 32, mx, my);
		p.WellSegment(sx, y - 6, sw, 32, on, hot);
		p.Font(0);
		p.Text(sx + 4, y - 6, sw - 8, 32, groups[i], on || hot ? pal::text : pal::textDim, kMiddle);
		if (!on) p.AddHit(sx, y - 6, sw, 32, kClanAct, ClanArg(kClGroup, i));
	}
	Title(p, x, y, w, "Symbol");
	y += 36;
	int shown = 0;
	for (int i = 0; i < kClanSymbolCount; i++) {
		if (kClanSymbols[i].group != c.group) continue;
		const int tx = x + shown % per * (tw + gap), ty = y + shown / per * (tw + gap);
		Tile(p, st, tx, ty, tw, tw, ClanArg(kClSymbol, i), i == symbol);
		DrawClanSymbol(p, tx + 8, ty + 8, tw - 16, i, 0xf1eee8, 0x1f1b19);
		if (c.group != kClanLetters) HoverTip(p, tx, ty, tw, tw, mx, my, std::string(), Tr(kClanSymbols[i].label));
		shown++;
	}
	y += (shown + per - 1) / per * (tw + gap) + 15;
	Title(p, x, y, w, "Colours");
	y += 32;
	y += PaintColors(p, st, x + 2, y, w - 4) + 12;
	const auto plain = [&](int shape, int field, int tx, int ty, int th) {
		ClanEmblem o = e;
		o.shape = shape;
		o.field = field;
		o.layers.clear();
		// Two equal colours hide the patterns: they still show what each is.
		if (ClanContrast(o.a, o.b) < 1.25) o.b = ClanContrast(o.a, 0xffffff) > 4 ? ClanTint(o.a, 0.35) : ClanShade(o.a, 0.35);
		const int eh = th - 14;
		DrawClanEmblem(p, tx + (tw - ClanEmblemWidth(eh)) / 2, ty + 7, eh, ClanEmblemCode(o));
	};
	grid("Shape", kClanShapeCount, tw + 10, [&](int i, int tx, int ty, int th) { plain(i, e.field, tx, ty, th); }, kClShape, e.shape, kClanShapes);
	grid("Pattern", kClanFieldCount, tw + 10, [&](int i, int tx, int ty, int th) { plain(e.shape, i, tx, ty, th); }, kClField, e.field, kClanFields);
	return y - top;
}

void PaintData(Painter &p, const State &st, int x, int y, int w, int h)
{
	const ClansScreen &c = st.clans;
	const ClansView &v = *c.view;
	const int mx = st.mouseX, my = st.mouseY, ix = x + 22, iw = w - 44;
	PaintGlassCard(p, x, y, w, h);
	const std::string code = ClanEmblemCode(c.ed.emblem);
	int cy = y + 20;
	const bool roomy = h >= 700;
	if (roomy) {
		// As the others will see it: in the ladder and beside a name.
		Title(p, ix, cy, iw, "In the game");
		cy += 34;
		p.Fill(ix, cy, iw, 72, pal::raised);
		p.Frame(ix, cy, iw, 72, pal::hairline);
		const int eh = 54, ew = ClanEmblemWidth(eh);
		DrawClanEmblem(p, ix + 12, cy + 9, eh, code);
		Body(p, 18, true);
		RawText(p, ix + 12 + ew + 12, cy + 10, iw - ew - 34, 26, c.name.empty() ? Tr("Name of the clan") : c.name, c.name.empty() ? pal::caption : pal::text);
		Body(p, 15, true);
		RawText(p, ix + 12 + ew + 12, cy + 36, iw - ew - 34, 22, "[" + (c.tag.empty() ? std::string("\xE2\x80\xA6") : c.tag) + "]", pal::caption);
		cy += 82;
		p.Fill(ix, cy, iw, 44, pal::raised);
		p.Frame(ix, cy, iw, 44, pal::hairline);
		Avatar(p, ix + 10, cy + 7, 30, SteamOwnId(), st.player);
		ClanMark mark;
		mark.id = 1;
		mark.tag = c.tag.empty() ? "\xE2\x80\xA6" : c.tag;
		mark.emblem = code;
		mark.showTag = true;
		p.Font(1);
		p.raw = true;
		const int nx = ix + 50, room = DrawClanTag(p, nx, cy, iw - 60, 44, mark, p.TextWidth(st.player), -1, -1);
		p.Font(1);
		p.Text(nx + room, cy, iw - 60 - room, 44, st.player, pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		p.raw = false;
		cy += 68;
	}
	const int64_t left = c.founding ? 0 : v.mine.renameAt - LeagueServerNowMs();
	const bool renames = left <= 0;
	const auto field = [&](const char *label, const std::string &text, const char *hint, int id, int action, bool good) {
		Caps(p, ix, cy, iw, 18, label, pal::caption, DT_LEFT | DT_VCENTER | DT_SINGLELINE, 1);
		cy += 24;
		if (renames) {
			UseSharedFonts(p);
			PaintField(p, st, ix, cy, iw, 42, text, hint, st.focus == id, action);
			UseScreenFonts(p);
			// A name that can't be yet, once it was left.
			if (!text.empty() && !good && st.focus != id) p.Frame(ix, cy, iw, 42, pal::warn);
		}
		else {
			p.Fill(ix, cy, iw, 42, pal::field);
			p.Font(0);
			RawText(p, ix + 12, cy, iw - 24, 42, text, pal::caption);
			HoverTip(p, ix, cy, iw, 42, mx, my, Tr(label), TrFmt("The name and the tag change once every 30 days: in %s.", {ClanTimeText(left)}));
		}
		cy += 58;
	};
	field("Name", c.name, "3 to 20 letters", kClanNameField, kFieldClanName, ClanNameOk(c.name));
	field("Tag", c.tag, "2 to 4 letters", kClanTagField, kFieldClanTag, ClanTagOk(c.tag));
	Caps(p, ix, cy, iw, 18, "Who can join", pal::caption, DT_LEFT | DT_VCENTER | DT_SINGLELINE, 1);
	cy += 24;
	const std::pair<const char *, const char *> modes[] = {{"Anyone", "Whoever presses Join is in."}, {"Whoever you accept", "They ask, and the leader or an officer answers."},
		{"Only by invitation", "Nobody can ask: you invite them."}};
	for (int i = 0; i < 3; i++) {
		const bool on = static_cast<int>(c.join) == i, hot = !on && p.Hover(ix, cy, iw, 38, mx, my);
		p.WellSegment(ix, cy, iw, 38, on, hot);
		p.Ellipse(ix + 13, cy + 12, 14, 14, on ? pal::text : pal::edgeHot);
		p.Ellipse(ix + 15, cy + 14, 10, 10, on ? pal::red : pal::field);
		p.Font(0);
		p.Text(ix + 38, cy, iw - 46, 38, modes[i].first, on || hot ? pal::text : pal::textDim, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		if (!on) p.AddHit(ix, cy, iw, 38, kClanAct, ClanArg(kClJoinMode, i));
		HoverTip(p, ix, cy, iw, 38, mx, my, Tr(modes[i].first), Tr(modes[i].second));
		cy += 40;
	}
	if (!c.founding && v.mine.defence >= 0 && v.mine.defenceAt) {
		// The hours the attacks on its provinces can come at, by the player's own clock.
		cy += 18;
		Caps(p, ix, cy, iw, 18, "Defends its provinces", pal::caption, DT_LEFT | DT_VCENTER | DT_SINGLELINE, 1);
		cy += 24;
		for (const int side : {-1, 1}) {
			const int bx = side < 0 ? ix : ix + iw - 42;
			p.Well(bx, cy, 42, 42, p.Hover(bx, cy, 42, 42, mx, my));
			if (side < 0) PaintStrokes(p, bx + 11, cy + 11, 20, {{12.5f, 4, 6.5f, 10}, {6.5f, 10, 12.5f, 16}}, 2, pal::text);
			else PaintStrokes(p, bx + 11, cy + 11, 20, {{7.5f, 4, 13.5f, 10}, {13.5f, 10, 7.5f, 16}}, 2, pal::text);
			p.AddHit(bx, cy, 42, 42, kClanAct, ClanArg(kClDefence, (c.defence + side + 24) % 24));
		}
		const int64_t from = v.mine.DefenceFrom(c.defence);
		p.Fill(ix + 42, cy, iw - 84, 42, pal::well);
		Body(p, 18, true);
		RawText(p, ix + 42, cy, iw - 84, 42, mpui_tourney_impl::HourText(from) + " \xE2\x80\x93 " + mpui_tourney_impl::HourText(from + kWarDefence), pal::text, kMiddle);
		HoverTip(p, ix, cy, iw, 42, mx, my, Tr("Defends its provinces"), Tr("The attacks on your provinces are fought within these hours. The ones already agreed do not change."));
		cy += 42;
	}
	if (!c.founding) return;
	const int by = y + h - 22 - 44;
	p.Button(ix, by - 56, iw, 48, "Found the clan", kClanAct, kClSave, mx, my, ClansDataGood(c) && !v.busy, true, 1);
	const bool hot = p.Hover(ix, by, iw, 44, mx, my);
	p.Well(ix, by, iw, 44, hot);
	Caps(p, ix, by, iw, 44, "Cancel", hot ? pal::text : pal::textDim, kMiddle, 1);
	p.AddHit(ix, by, iw, 44, kClanAct, kClCancel);
}

// The wheel of any colour, over the swatch that opened it.
void PaintWheel(Painter &p, const State &st)
{
	const ClansScreen &c = st.clans;
	if (c.wheel < 0) return;
	const uint32_t rgb = ClansColorOf(c, c.wheel);
	const int pad = 16, w = colorwheel::kWidth + 2 * pad, h = colorwheel::kWheel + 2 * pad + 50;
	const int ax = static_cast<int>((c.wheelAt.left + c.wheelAt.right) / 2 / p.s), ay = static_cast<int>(c.wheelAt.top / p.s);
	const int x = std::max(8, std::min(st.viewW - w - 8, ax - w / 2));
	const int y = ay - h - 12 >= 8 ? ay - h - 12 : std::min(st.viewH - h - 8, static_cast<int>(c.wheelAt.bottom / p.s) + 12);
	p.hits->clear();
	p.AddHit(0, 0, st.viewW, st.viewH, kClanAct, kClWheelClose);
	p.Fill(x + 4, y + 4, w, h, pal::shadow);
	p.Fill(x, y, w, h, pal::panel);
	p.Frame(x, y, w, h, pal::edgeHot);
	p.AddHit(x, y, w, h, kNone);
	colorwheel::Paint(p, x + pad, y + pad, rgb, pal::panel, kClanAct, kClanAct, kClWheel);
	// Both of its parts are hits of the same action: the brightness is the last.
	for (auto it = p.hits->rbegin(); it != p.hits->rend(); ++it) {
		if (it->action != kClanAct || it->arg != kClWheel) continue;
		it->arg = kClStrip;
		break;
	}
	const int sy = y + pad + colorwheel::kWheel + 12;
	const int swatch = 74, fx = x + pad + swatch + 34, fw = colorwheel::kWidth - swatch - 34;
	p.Fill(x + pad, sy, swatch, 38, colorwheel::Ref(rgb));
	p.Frame(x + pad, sy, swatch, 38, pal::edge);
	Body(p, 20);
	RawText(p, x + pad + swatch, sy, 34, 38, "#", pal::textDim, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	const bool typing = st.focus == kClanHexField;
	UseSharedFonts(p);
	PaintField(p, st, fx, sy, fw, 38, typing ? c.hex : ClanHexText(rgb), "", typing, kFieldClanHex);
	UseScreenFonts(p);
}

}

namespace {
// Over both halves of the player's own clan: which is on show, and saving or leaving what was changed in either.
void PaintEditorBar(Painter &p, const State &st, int x, int y, int w)
{
	const ClansScreen &c = st.clans;
	if (c.view->mine.role == ClanRole::Leader) {
		int bx = x;
		for (const bool front : {false, true}) {
			const std::string label = Tr(front ? "Front page" : "Emblem and details");
			const int bw = LabelWidth(p, label, 150, 48);
			const bool on = c.front == front, hot = !on && p.Hover(bx, y, bw, kBarH, st.mouseX, st.mouseY);
			p.WellSegment(bx, y, bw, kBarH, on, hot);
			Caps(p, bx, y, bw, kBarH, label, on || hot ? pal::text : pal::caption, kMiddle);
			if (!on) p.AddHit(bx, y, bw, kBarH, kClanAct, ClanArg(kClHalf, front));
			bx += bw + 1;
		}
	}
	else {
		Display(p, 30);
		p.TextCaps(x, y, w / 2, kBarH, "Front page", pal::text, kLeft, 1);
	}
	const bool good = ClansDataGood(c);
	const int saveW = LabelWidth(p, Tr("Save"), 180, 48), cancelW = LabelWidth(p, Tr("Cancel"), 140, 48), sx = x + w - saveW;
	Click(p, st, sx, y, saveW, kBarH, "Save", kClSave, good && !c.view->busy && (ClansDataChanged(c) || ClansFrontChanged(c)), true);
	if (!ClanNameOk(c.name)) HoverTip(p, sx, y, saveW, kBarH, st.mouseX, st.mouseY, Tr("Name"), Tr("3 to 20 letters"));
	else if (!good) HoverTip(p, sx, y, saveW, kBarH, st.mouseX, st.mouseY, Tr("Tag"), Tr("2 to 4 letters"));
	Quiet(p, st, sx - 10 - cancelW, y, cancelW, kBarH, "Cancel", kClCancel);
}
}

void PaintClanEditor(Painter &p, const State &st)
{
	const ScreenLayout l = ScreenLayoutFor(st.viewW, st.viewH, false);
	const bool own = !st.clans.founding;
	const int m = l.margin, inner = l.w - 2 * m, y = l.top + (own ? kBarH + 16 : 0), h = l.h - m - y;
	if (own) PaintEditorBar(p, st, m, l.top, inner);
	if (st.clans.Writing()) {
		PaintClanWriting(p, st, m, y, inner, h);
		return;
	}
	const int stageW = std::min(500, std::max(350, inner * 500 / 1792)), dataW = std::min(380, std::max(290, inner * 380 / 1792));
	const int midX = m + stageW + kGap, midW = inner - stageW - dataW - 2 * kGap;
	PaintStageCard(p, st, m, y, stageW, h);
	PaintGlassCard(p, midX, y, midW, h);
	{
		const int pad = 22, w = midW - 2 * pad;
		PaneSpec spec;
		spec.id = kPaneClanPieces;
		spec.x = midX + 1;
		spec.y = y + 1;
		spec.w = midW - 2;
		spec.h = h - 2;
		// Painted out of sight to be measured, and it only depends on these.
		static int measured = 0, forGroup = -1, forW = 0;
		static float forS = 0;
		if (forGroup != st.clans.group || forW != w || forS != p.s) {
			measured = MeasuredHeight(p, [&] { return PaintPieces(p, st, midX + pad, 0, w); });
			forGroup = st.clans.group;
			forW = w;
			forS = p.s;
		}
		spec.contentH = measured + 2 * 18;
		spec.drag = &st.dropBar;
		spec.mx = st.mouseX;
		spec.my = st.mouseY;
		ScrollPane pane(p, spec, st.scrolls.Of(kPaneClanPieces));
		PaintPieces(p, st, midX + pad, pane.Top() + 18, w);
	}
	PaintData(p, st, midX + midW + kGap, y, dataW, h);
	PaintWheel(p, st);
}

}
