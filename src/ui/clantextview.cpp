// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/clantextview.h"

#include <algorithm>

#include "ui/emoji.h"
#include "ui/gameart.h"

namespace ui {

namespace {

const int kBodySize = 18, kTitleSize = 32, kSubtitleSize = 24, kIndent = 26, kRuleH = 34;
// A picture among words, and one with a line of its own.
const int kPictureH = 36, kLargePictureH = 108;
const COLORREF kLinkInk = RGB(0x8f, 0xb8, 0xde);

COLORREF Mix(COLORREF a, COLORREF b, int part)
{
	const auto of = [part](int x, int y) { return x + (y - x) * part / 100; };
	return RGB(of(GetRValue(a), GetRValue(b)), of(GetGValue(a), GetGValue(b)), of(GetBValue(a), GetBValue(b)));
}

HFONT FontOf(const ClanTextRun &r, ClanLine kind, float s)
{
	if (kind == ClanLine::Title || kind == ClanLine::Subtitle) return BrandFont(BrandFace::Display, kind == ClanLine::Title ? kTitleSize : kSubtitleSize, s);
	const bool italic = r.italic != (kind == ClanLine::Quote);
	return BrandFont(r.bold ? (italic ? BrandFace::BodyBoldItalic : BrandFace::BodyBold) : italic ? BrandFace::BodyItalic : BrandFace::Body, kBodySize, s);
}

// A character of a line about to be set: what it is, its place in the text, how wide it is and the run it belongs to.
struct Cell {
	wchar_t c;
	int place, w;
	size_t run;
};

// The characters of a stretch of the text with the place each comes from.
void Widen(const std::string &t, size_t from, size_t to, std::wstring &out, std::vector<int> &places)
{
	for (size_t i = from; i < to;) {
		const size_t next = std::min(to, static_cast<size_t>(NextCp(t, static_cast<int>(i))));
		const std::wstring w = W(t.substr(i, next - i));
		out += w;
		places.insert(places.end(), w.size(), static_cast<int>(i));
		i = next;
	}
}

}

COLORREF ClanTextView::Ink(ClanHue hue, COLORREF clan)
{
	switch (hue) {
	case ClanHue::Gold: return RGB(0xe0, 0xb6, 0x52);
	case ClanHue::Red: return RGB(0xf0, 0x5f, 0x58);
	case ClanHue::Orange: return RGB(0xe8, 0x92, 0x4a);
	case ClanHue::Green: return RGB(0x93, 0xc4, 0x72);
	case ClanHue::Blue: return RGB(0x74, 0xad, 0xe8);
	case ClanHue::Purple: return RGB(0xb9, 0x94, 0xe6);
	case ClanHue::Clan: return clan;
	default: return pal::body;
	}
}

int ClanTextView::Layout(Painter &p, const std::string &text, int w, bool writing, COLORREF clan, int caretAt)
{
	int open = -1;
	if (caretAt == kAsItWas) open = m_open;
	else if (writing && caretAt >= 0) open = static_cast<int>(std::count(text.begin(), text.begin() + std::min(static_cast<size_t>(caretAt), text.size()), '\n'));
	if (m_done && m_open == open && m_clan == clan && m_text == text && m_w == w && m_scale == p.s && m_writing == writing) return m_h;
	m_done = true;
	m_text = text;
	m_w = w;
	m_scale = p.s;
	m_writing = writing;
	m_clan = clan;
	m_open = open;
	m_rows.clear();
	m_goal = -1;
	const HGDIOBJ kept = GetCurrentObject(p.dc, OBJ_FONT);
	const int width = std::max(1, p.S(w));
	int y = 0;
	const std::vector<ClanTextLine> lines = ParseClanText(text);
	for (size_t n = 0; n < lines.size(); n++) {
		const ClanTextLine &line = lines[n];
		const bool title = line.kind == ClanLine::Title || line.kind == ClanLine::Subtitle, large = line.kind == ClanLine::Title;
		const int pictureH = line.pictures ? kLargePictureH : kPictureH, pictureW = p.S(GameArtWidth(pictureH)), pictureGap = p.S(line.pictures ? 12 : 2);
		const bool opened = static_cast<int>(n) == open;
		const int indent = line.kind == ClanLine::Number && ClanNumberSize(text, line.from) > 3 ? p.S(kIndent + 9) : line.kind == ClanLine::Item || line.kind == ClanLine::Number || line.kind == ClanLine::Quote ? p.S(kIndent) : 0;
		std::vector<Cell> cells;
		std::vector<HFONT> fonts;
		for (size_t r = 0; r < line.runs.size(); r++) {
			const ClanTextRun &run = line.runs[r];
			fonts.push_back(FontOf(run, line.kind, p.s));
			if (run.mark && !opened) continue;
			std::wstring wide;
			std::vector<int> places;
			Widen(text, run.from, run.from + run.size, wide, places);
			if (wide.empty()) continue;
			SelectObject(p.dc, fonts.back());
			const std::vector<int> edges = LineEdges(p.dc, wide);
			if (run.picture >= 0) cells.push_back({wide[0], places[0], pictureW + pictureGap, r});
			else for (size_t i = 0; i < wide.size(); i++) cells.push_back({wide[i], places[i], edges[i] - (i ? edges[i - 1] : 0), r});
		}
		SelectObject(p.dc, FontOf(ClanTextRun(), title ? line.kind : ClanLine::Text, p.s));
		TEXTMETRICW tm = {};
		GetTextMetricsW(p.dc, &tm);
		const int rowH = std::max<int>(tm.tmHeight, line.kind == ClanLine::Rule ? p.S(kRuleH) : p.S(large ? 38 : title ? 31 : 26));
		if (title && n) y += p.S(8);
		// The markup an item or a quote starts with hangs before its words, which stay where they are read.
		int lead = indent;
		if (opened && indent) {
			for (const Cell &c : cells) {
				if (!line.runs[c.run].mark || c.run) break;
				lead -= c.w;
			}
		}
		size_t at = 0;
		bool first = true;
		do {
			// As many as fit, back to the last space; a word wider than the text is cut where it reaches the edge.
			const int left = first ? std::max(0, lead) : indent;
			size_t end = at, space = 0;
			for (int x = left; end < cells.size(); end++) {
				if (cells[end].c == L' ') {
					space = end + 1;
					x += cells[end].w;
					continue;
				}
				if (x + cells[end].w > width && end > at) break;
				x += cells[end].w;
			}
			if (end < cells.size() && space > at) end = space;
			while (end < cells.size() && !cells[end].w) end++;
			Row row;
			row.y = y;
			row.h = rowH;
			row.x = left;
			row.kind = line.kind;
			row.first = first;
			if (first && line.kind == ClanLine::Number) row.number = W(text.substr(line.from, ClanNumberSize(text, line.from) - 1));
			row.open = opened;
			row.from = first ? static_cast<int>(line.from) : cells[at].place;
			row.to = end < cells.size() ? cells[end].place : static_cast<int>(line.to);
			for (size_t i = at, x = static_cast<size_t>(left); i < end;) {
				const ClanTextRun &run = line.runs[cells[i].run];
				Piece piece;
				piece.x = static_cast<int>(x);
				piece.font = fonts[cells[i].run];
				piece.picture = run.picture;
				piece.link = run.mark && !opened ? std::string() : run.link;
				piece.under = !run.mark && (run.under || !run.link.empty());
				piece.struck = !run.mark && run.struck;
				piece.ink = run.mark ? pal::disabled : run.hue != ClanHue::None ? Ink(run.hue, clan) : !run.link.empty() ? kLinkInk : title ? pal::text : line.kind == ClanLine::Quote ? pal::textDim : run.bold ? pal::text : pal::body;
				const size_t runAt = cells[i].run;
				for (; i < end && cells[i].run == runAt; i++) {
					piece.text += cells[i].c;
					piece.places.push_back(cells[i].place);
					piece.w += cells[i].w;
					piece.edges.push_back(piece.w);
				}
				piece.places.push_back(i < end ? cells[i].place : row.to);
				// In reading, what is hidden after a piece belongs to neither side of it.
				if (i < end && line.runs[runAt].from + line.runs[runAt].size != line.runs[cells[i].run].from) piece.places.back() = static_cast<int>(run.from + run.size);
				x += static_cast<size_t>(piece.w);
				row.pieces.push_back(piece);
				if (piece.picture >= 0) row.h = std::max(row.h, p.S(pictureH + 6));
			}
			if (line.centred) {
				// Its own words in the middle: the markup before them hangs on the left, and the space the line was cut at counts for nothing.
				int before = 0, last = left;
				for (const Piece &piece : row.pieces) {
					if (piece.ink == pal::disabled && last == left) before = piece.x + piece.w;
					else last = piece.x + piece.w;
				}
				if (last > left && !row.pieces.empty()) {
					const Piece &tail = row.pieces.back();
					if (tail.picture >= 0) last -= pictureGap;
					else if (end < cells.size() && tail.text.back() == L' ') last -= tail.w - (tail.edges.size() > 1 ? tail.edges[tail.edges.size() - 2] : 0);
				}
				const int shift = std::max(0, (width - std::max(0, last - before)) / 2 - before);
				row.x += shift;
				for (Piece &piece : row.pieces) piece.x += shift;
			}
			const int took = row.h;
			m_rows.push_back(row);
			y += took;
			at = end;
			first = false;
		} while (at < cells.size());
		y += p.S(title || line.pictures ? 6 : line.kind == ClanLine::Item || line.kind == ClanLine::Number ? 3 : 2);
	}
	SelectObject(p.dc, kept);
	m_h = static_cast<int>(y / p.s + 0.99f);
	return m_h;
}

void ClanTextView::Paint(Painter &p, int x, int y, const EditState *chosen, bool caret, int mx, int my)
{
	const HGDIOBJ kept = GetCurrentObject(p.dc, OBJ_FONT);
	const int left = p.S(x), top = p.S(y);
	m_left = left + p.ox;
	m_top = top + p.oy;
	m_shown = p.R(x, y, m_w, m_h);
	if (p.bounded && !IntersectRect(&m_shown, &m_shown, &p.bounds)) m_shown = RECT{};
	OffsetRect(&m_shown, p.ox, p.oy);
	const POINT mouse = {mx, my};
	const std::string over = !m_writing && !p.noHover && PtInRect(&m_shown, mouse) ? LinkAt(mouse) : std::string();
	const auto fill = [&](int x0, int y0, int x1, int y1, COLORREF c) {
		const RECT r = {x0, y0, x1, y1};
		SetDCBrushColor(p.dc, c);
		FillRect(p.dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
	};
	for (size_t i = 0; i < m_rows.size(); i++) {
		const Row &row = m_rows[i];
		const int ry = top + row.y;
		if (p.bounded && (ry + row.h < p.bounds.top || ry > p.bounds.bottom)) continue;
		if (row.kind == ClanLine::Quote) {
			// One bar for the whole quote.
			const bool on = i + 1 < m_rows.size() && m_rows[i + 1].kind == ClanLine::Quote;
			fill(left + p.S(6), ry, left + p.S(6) + std::max(2, p.S(3)), on ? top + m_rows[i + 1].y : ry + row.h, pal::red);
		}
		if (row.kind == ClanLine::Rule) {
			const int from = row.open ? static_cast<int>(XOf(row, row.to) / p.s) + 10 : 0, mid = m_w / 2, cy = static_cast<int>((ry + row.h / 2) / p.s), hx = static_cast<int>(left / p.s);
			const COLORREF gold = RGB(0x8f, 0x6b, 0x2c);
			for (int half = 0; half < 2; half++) {
				// Fading towards the edges.
				const int a = half ? mid + 26 : from, b = half ? m_w : mid - 26, steps = 12;
				for (int k = 0; k < steps && b > a; k++) {
					const int x0 = a + (b - a) * k / steps, x1 = a + (b - a) * (k + 1) / steps, lit = half ? steps - k : k + 1;
					p.Fill(hx + x0, cy, x1 - x0, 1, Mix(pal::panel, gold, lit * 100 / steps));
				}
			}
			p.Diamond(hx + mid - 14, cy, 3, gold);
			p.Diamond(hx + mid, cy, 6, pal::red);
			p.Diamond(hx + mid + 14, cy, 3, gold);
		}
		if (row.kind == ClanLine::Item && row.first && !row.open) {
			const int cx = static_cast<int>((left + p.S(12)) / p.s), cy = static_cast<int>((ry + row.h / 2) / p.s);
			p.Diamond(cx, cy, 4, pal::redText);
		}
		if (!row.number.empty() && !row.open) {
			SelectObject(p.dc, BrandFont(BrandFace::BodyBold, kBodySize, p.s));
			const int tall = LineTall(p.dc, row.number), py = ry + (row.h - tall) / 2;
			DrawLine(p.dc, {left, py, left + p.S(kIndent + 12), py + tall}, row.number, pal::redText);
		}
		if (chosen && HasSel(*chosen)) {
			const int a = std::max(row.from, SelLo(*chosen)), b = std::min(row.to, SelHi(*chosen));
			// The end of a line inside what is chosen shows as a space more.
			const bool goesOn = SelHi(*chosen) > row.to && SelLo(*chosen) <= row.to;
			if (a < b || goesOn) fill(left + XOf(row, a), ry, left + XOf(row, std::max(a, b)) + (goesOn ? p.S(6) : 0), ry + row.h, RGB(0x7a, 0x20, 0x24));
		}
		for (const Piece &piece : row.pieces) {
			if (piece.picture >= 0) {
				const int tall = piece.w > p.S(GameArtWidth(kPictureH) + 8) ? kLargePictureH : kPictureH;
				DrawGameArt(p, static_cast<int>((left + piece.x) / p.s + 0.5f), static_cast<int>((ry + row.h / 2) / p.s) - tall / 2, tall, ClanPictureName(piece.picture));
				continue;
			}
			SelectObject(p.dc, piece.font);
			const int tall = LineTall(p.dc, piece.text), px = left + piece.x, py = ry + (row.h - tall) / 2;
			const bool hot = !piece.link.empty() && piece.link == over;
			const COLORREF ink = hot ? pal::text : piece.ink;
			DrawLine(p.dc, {px, py, px + piece.w + p.S(40), py + tall}, piece.text, ink);
			if (piece.under) fill(px, py + tall - std::max(1, p.S(2)), px + piece.w, py + tall - std::max(1, p.S(2)) + std::max(1, p.S(1)), ink);
			if (piece.struck) fill(px, py + tall * 55 / 100, px + piece.w, py + tall * 55 / 100 + std::max(1, p.S(1)), ink);
		}
	}
	if (caret && chosen && !HasSel(*chosen) && (GetTickCount() / 530) % 2 == 0) {
		if (const Row *row = RowOf(chosen->caret)) {
			const int cx = left + XOf(*row, chosen->caret);
			fill(cx, top + row->y + p.S(2), cx + std::max(1, p.S(2)), top + row->y + row->h - p.S(2), pal::text);
		}
	}
	SelectObject(p.dc, kept);
}

const ClanTextView::Row *ClanTextView::RowOf(int at) const
{
	const Row *best = nullptr;
	for (const Row &r : m_rows) {
		if (r.from > at) break;
		best = &r;
	}
	return best;
}

int ClanTextView::XOf(const Row &row, int at) const
{
	int x = row.x;
	for (const Piece &piece : row.pieces) {
		if (at < piece.places.front()) return piece.x;
		for (size_t i = 0; i < piece.text.size(); i++) {
			if (piece.places[i] >= at) return piece.x + (i ? piece.edges[i - 1] : 0);
		}
		x = piece.x + piece.w;
		if (at <= piece.places.back()) return x;
	}
	return x;
}

int ClanTextView::PlaceAt(const Row &row, int x) const
{
	int best = row.pieces.empty() ? row.from : row.pieces.front().places.front(), away = 1 << 30;
	const auto closer = [&](int at, int place) {
		const int d = std::abs(at - x);
		if (d < away || (d == away && !row.open)) away = d, best = place;
	};
	for (const Piece &piece : row.pieces) {
		for (size_t i = 0; i < piece.text.size(); i++) {
			const int from = i ? piece.edges[i - 1] : 0;
			// Not inside an emoji, which is several characters of which only the first has a width.
			if (piece.edges[i] > from) closer(piece.x + from, piece.places[i]);
		}
		closer(piece.x + piece.w, piece.places.back());
	}
	return best;
}

int ClanTextView::At(POINT at) const
{
	if (m_rows.empty()) return 0;
	const int x = at.x - m_left, y = at.y - m_top;
	if (y < 0 && !m_writing) return 0;
	const Row *row = &m_rows.front();
	for (const Row &r : m_rows) {
		if (r.y > y) break;
		row = &r;
	}
	if (row == &m_rows.back() && y > row->y + row->h) return static_cast<int>(m_text.size());
	const int place = PlaceAt(*row, x);
	// The end of a line that goes on below is the start of the next one: on this line it is before its last space.
	const bool cut = row != &m_rows.back() && place == row->to && (row + 1)->from == row->to;
	return cut ? std::max(row->from, PrevCp(m_text, place)) : place;
}

std::string ClanTextView::LinkAt(POINT at) const
{
	const int x = at.x - m_left, y = at.y - m_top;
	for (const Row &r : m_rows) {
		if (y < r.y || y >= r.y + r.h) continue;
		for (const Piece &piece : r.pieces) {
			if (x >= piece.x && x < piece.x + piece.w) return piece.link;
		}
	}
	return std::string();
}

int ClanTextView::Moved(int from, int lines)
{
	const Row *row = RowOf(from);
	if (!row) return from;
	if (m_goal < 0 || m_goalAt != from) m_goal = XOf(*row, from);
	const int to = static_cast<int>(row - m_rows.data()) + lines;
	int place;
	if (to < 0) place = 0;
	else if (to >= static_cast<int>(m_rows.size())) place = static_cast<int>(m_text.size());
	else {
		const Row &r = m_rows[static_cast<size_t>(to)];
		place = PlaceAt(r, m_goal);
		if (place == r.to && static_cast<size_t>(to) + 1 < m_rows.size() && m_rows[static_cast<size_t>(to) + 1].from == r.to) place = std::max(r.from, PrevCp(m_text, place));
	}
	m_goalAt = place;
	return place;
}

int ClanTextView::Edge(int from, bool end) const
{
	const Row *row = RowOf(from);
	if (!row) return from;
	if (!end) return row->from;
	const bool cut = row != &m_rows.back() && (row + 1)->from == row->to;
	return cut ? std::max(row->from, PrevCp(m_text, row->to)) : row->to;
}

void ClanTextView::CaretSpan(int at, int &top, int &h) const
{
	const Row *row = RowOf(at);
	top = row && m_scale > 0 ? static_cast<int>(row->y / m_scale) : 0;
	h = row && m_scale > 0 ? static_cast<int>(row->h / m_scale) + 1 : 0;
}

}
