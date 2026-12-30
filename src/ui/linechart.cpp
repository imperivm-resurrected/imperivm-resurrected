// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/linechart.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "ui/emptystate.h"
#include "ui/widgets.h"

namespace ui {
namespace {

const ChartPoint *PointAt(const std::vector<ChartPoint> &points, int64_t at)
{
	if (points.empty()) return nullptr;
	const auto after = std::upper_bound(points.begin(), points.end(), at, [](int64_t t, const ChartPoint &s) { return t < s.at; });
	return after == points.begin() ? &points.front() : &*(after - 1);
}

// The moment of a point, of any series, nearest to one.
bool NearestAt(const std::vector<ChartSeries> &series, const ChartSpan &shown, int64_t &at)
{
	bool found = false;
	int64_t best = 0;
	for (const ChartSeries &s : series) {
		for (const ChartPoint &point : s.points) {
			if (point.at < shown.from || point.at > shown.to) continue;
			if (found && std::llabs(point.at - at) >= std::llabs(best - at)) continue;
			best = point.at;
			found = true;
		}
	}
	if (found) at = best;
	return found;
}

void Raw(Painter &p, int x, int y, int w, int h, const std::string &text, COLORREF c, UINT fmt)
{
	const bool raw = p.raw;
	p.raw = true;
	p.Text(x, y, w, h, text, c, fmt);
	p.raw = raw;
}

int RawWidth(Painter &p, const std::string &text)
{
	const bool raw = p.raw;
	p.raw = true;
	const int w = p.TextWidth(text);
	p.raw = raw;
	return w;
}

}

COLORREF ChartInk(COLORREF c)
{
	const int light = GetRValue(c) * 3 + GetGValue(c) * 6 + GetBValue(c);
	if (light >= 900) return c;
	const int lift = (900 - light) / 10;
	return RGB(std::min(255, GetRValue(c) + lift), std::min(255, GetGValue(c) + lift), std::min(255, GetBValue(c) + lift));
}

ChartSpan ChartShown(const ChartView &v, const ChartSpan &limits)
{
	ChartSpan s = {std::max(v.zoom.from, limits.from), std::min(v.zoom.to, limits.to)};
	return v.zoom.Set() && s.Set() ? s : limits;
}

void ChartPress(ChartView &v, const RECT &plot, int mouseX)
{
	v.dragX = mouseX;
	v.left = plot.left;
	v.right = plot.right;
}

void ChartRelease(ChartView &v, int mouseX, const ChartSpan &limits, int64_t minSpan)
{
	const int start = v.dragX;
	v.dragX = -1;
	constexpr int kMinDragPixels = 8;
	if (start < 0 || v.right <= v.left || std::abs(mouseX - start) < kMinDragPixels) return;
	const double width = v.right - v.left;
	v.zoom = StatsZoom(ChartShown(v, limits), (start - v.left) / width, (mouseX - v.left) / width, minSpan, limits);
	if (v.zoom.from <= limits.from && v.zoom.to >= limits.to) v.zoom = ChartSpan();
}

void PaintLineChart(Painter &p, const ChartSpec &c, const std::vector<ChartSeries> &series)
{
	const ChartView none;
	const ChartView &view = c.view ? *c.view : none;
	const ChartSpan shown = ChartShown(view, c.limits);
	const int64_t length = std::max<int64_t>(shown.to - shown.from, 1);

	int low = 0, high = 0;
	size_t most = 0;
	bool any = false;
	for (const ChartSeries &s : series) {
		size_t points = 0;
		for (const ChartPoint &point : s.points) {
			if (point.at < shown.from || point.at > shown.to) continue;
			low = any ? std::min(low, point.value) : point.value;
			high = any ? std::max(high, point.value) : point.value;
			any = true;
			points++;
		}
		most = std::max(most, points);
	}
	if (most < 2 || c.w < 120 || c.h < 70) {
		p.Font(0);
		PaintEmptyThing(p, c.x, c.y, c.w, c.h, c.empty, c.emptyArt);
		return;
	}
	const StatsAxis axis = c.fromZero ? StatsNiceAxis(high) : StatsAxisAround(low, high);
	const int span = std::max(1, axis.top - axis.low);

	p.Font(3);
	int labelW = 30;
	for (int value = axis.low; value <= axis.top; value += axis.step) labelW = std::max(labelW, RawWidth(p, c.valueText(value)) + 2);
	// A strip above the plot for its notes, so that no line ever runs under them.
	const int plotX = c.x + labelW + 18, plotW = c.x + c.w - 18 - plotX, plotY = c.y + 36, plotH = c.y + c.h - 32 - plotY, notesY = c.y + 7;
	if (plotW < 60 || plotH < 24) return;
	for (int value = axis.low; value <= axis.top; value += axis.step) {
		const int y = plotY + plotH - static_cast<int>(static_cast<int64_t>(plotH) * (value - axis.low) / span);
		p.Fill(plotX, y, plotW, 1, value == axis.low ? pal::lineStrong : pal::hairline);
		Raw(p, c.x + 6, y - 10, labelW + 4, 20, c.valueText(value), pal::textDim, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
	}
	int textW = 40;
	for (const int64_t at : {shown.from, shown.to}) textW = std::max(textW, RawWidth(p, c.atText(at)) + 4);
	// Those at the ends lie inside the plot, so between them and the next there is half a text more.
	const int labels = std::max(1, std::min(5, plotW / (textW * 3 / 2 + 10)));
	for (int i = 0; i <= labels; i++) {
		const int x = plotX + plotW * i / labels;
		const UINT align = i == 0 ? DT_LEFT : i == labels ? DT_RIGHT : DT_CENTER;
		const int labelX = i == 0 ? x : i == labels ? x - textW : x - textW / 2;
		p.Fill(x, plotY + plotH, 1, 5, pal::lineStrong);
		Raw(p, labelX, plotY + plotH + 6, textW, 20, c.atText(shown.from + (shown.to - shown.from) * i / labels), pal::textDim, align | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
	}

	const auto xOf = [&](int64_t at) { return plotX + static_cast<float>(static_cast<double>(at - shown.from) * plotW / length); };
	const auto yOf = [&](int value) { return plotY + plotH - static_cast<float>(value - axis.low) * plotH / span; };
	if (c.ruled && c.rule >= axis.low && c.rule <= axis.top) {
		const int y = static_cast<int>(yOf(c.rule));
		for (int dx = 0; dx < plotW; dx += 10) p.Fill(plotX + dx, y, std::min(6, plotW - dx), 1, pal::textDim);
	}

	Surface surface;
	const bool direct = surface.Open(p.dc);
	std::vector<const ChartSeries *> ordered;
	for (const ChartSeries &s : series) ordered.push_back(&s);
	std::stable_sort(ordered.begin(), ordered.end(), [](const ChartSeries *a, const ChartSeries *b) { return !a->thick && b->thick; });
	for (const ChartSeries *s : ordered) {
		const COLORREF color = ChartInk(s->color);
		const float width = (s->thick ? 2.6f : 1.8f) * p.s;
		const ChartPoint *previous = nullptr;
		for (const ChartPoint &point : s->points) {
			if (point.at < shown.from || point.at > shown.to) continue;
			if (previous && direct) surface.Segment(xOf(previous->at) * p.s, yOf(previous->value) * p.s, xOf(point.at) * p.s, yOf(point.value) * p.s, width, color);
			previous = &point;
		}
		if (previous && direct) {
			const float px = xOf(previous->at) * p.s, py = yOf(previous->value) * p.s;
			surface.Segment(px, py, px, py, width * 2.2f, color);
		}
	}
	bool anyMark = false;
	for (const ChartSeries &s : series) {
		for (const ChartPoint &mark : s.marks) {
			if (mark.at < shown.from || mark.at > shown.to) continue;
			anyMark = true;
			const int x = static_cast<int>(xOf(mark.at)), y = static_cast<int>(yOf(mark.value));
			p.Diamond(x, y, 7, pal::bg);
			p.Diamond(x, y, 5, ChartInk(s.color));
		}
	}
	p.Font(3);
	int noteW = plotW;
	if (anyMark) {
		const int w = RawWidth(p, c.markName) + 4;
		p.Diamond(plotX + plotW - w - 10, notesY + 10, 5, pal::text);
		Raw(p, plotX + plotW - w, notesY, w, 20, c.markName, pal::textDim, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
		noteW -= w + 30;
	}
	if (c.action) {
		p.Text(plotX, notesY, noteW, 20, "Drag over the chart to zoom in", pal::textDim, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		p.AddHit(plotX, plotY, plotW, plotH, c.action, c.arg);
	}

	const int mouseX = static_cast<int>((c.mx - p.ox) / p.s), mouseY = static_cast<int>((c.my - p.oy) / p.s);
	if (view.Dragging()) {
		const int startX = static_cast<int>((view.dragX - p.ox) / p.s);
		const int left = std::max(plotX, std::min(startX, mouseX)), right = std::min(plotX + plotW, std::max(startX, mouseX));
		if (surface.Open(p.dc)) {
			for (int y = p.S(plotY); y < p.S(plotY + plotH); y++) {
				for (int x = p.S(left); x < p.S(right); x++) surface.Blend(x, y, pal::redText, 0.22f);
			}
		}
		p.Fill(left, plotY, 1, plotH, pal::redText);
		p.Fill(right, plotY, 1, plotH, pal::redText);
		return;
	}
	if (p.noHover || mouseX < plotX || mouseX > plotX + plotW || mouseY < plotY || mouseY > plotY + plotH) return;
	int64_t at = shown.from + length * (mouseX - plotX) / plotW;
	int lineX = mouseX;
	if (!c.holds) {
		if (!NearestAt(series, shown, at)) return;
		lineX = static_cast<int>(xOf(at));
	}
	p.Fill(lineX, plotY, 1, plotH, pal::redText);

	struct Line {
		std::string name, value;
		COLORREF mark, ink;
		int order;
	};
	std::vector<Line> lines;
	std::string head = c.atText(at);
	COLORREF headInk = pal::text;
	if (c.tip) {
		const auto told = c.tip(at);
		if (told.empty()) return;
		head = told.front().first;
		headInk = told.front().second;
		for (size_t i = 1; i < told.size(); i++) lines.push_back({told[i].first, "", CLR_INVALID, told[i].second, 0});
	}
	else {
		for (const ChartSeries &s : series) {
			const ChartPoint *point = PointAt(s.points, at);
			if (point && (c.holds || point->at == at)) lines.push_back({s.name, c.valueText(point->value), s.color, pal::text, point->value});
		}
		std::stable_sort(lines.begin(), lines.end(), [](const Line &a, const Line &b) { return a.order > b.order; });
	}
	if (!c.holds) {
		for (const ChartSeries &s : series) {
			const ChartPoint *point = PointAt(s.points, at);
			if (!point || point->at != at) continue;
			const int y = static_cast<int>(yOf(point->value));
			p.Ellipse(lineX - 6, y - 6, 13, 13, pal::text);
			p.Ellipse(lineX - 4, y - 4, 9, 9, ChartInk(s.color));
		}
	}
	p.Font(3);
	constexpr int kRow = 20, kMark = 17;
	int tipW = RawWidth(p, head) + 24;
	for (const Line &line : lines) {
		tipW = std::max(tipW, 24 + (line.mark == CLR_INVALID ? 0 : kMark) + RawWidth(p, line.name) + (line.value.empty() ? 0 : 20 + RawWidth(p, line.value)));
	}
	tipW = std::min(std::max(tipW, c.tip ? 0 : 200), std::max(160, plotW * 3 / 5));
	const int tipH = 30 + static_cast<int>(lines.size()) * kRow + 6;
	const int tipX = lineX + 14 + tipW > plotX + plotW ? std::max(c.x + 4, lineX - 14 - tipW) : lineX + 14;
	const int tipY = std::max(c.tipTop ? c.tipTop : c.y, std::min(mouseY - tipH / 2, plotY + plotH - tipH));
	p.Fill(tipX, tipY, tipW, tipH, pal::panel);
	p.Frame(tipX, tipY, tipW, tipH, pal::lineStrong);
	Raw(p, tipX + 10, tipY + 5, tipW - 20, 20, head, headInk, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	int rowY = tipY + 28;
	for (const Line &line : lines) {
		const int mark = line.mark == CLR_INVALID ? 0 : kMark, valueW = line.value.empty() ? 0 : RawWidth(p, line.value) + 4;
		if (mark) p.Fill(tipX + 10, rowY + 4, 11, 11, line.mark);
		Raw(p, tipX + 10 + mark, rowY, tipW - 20 - mark - valueW, kRow, line.name, line.ink, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		if (valueW) Raw(p, tipX + tipW - 10 - valueW, rowY, valueW, kRow, line.value, line.ink, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
		rowY += kRow;
	}
}

}
