// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/tablelayout.h"

#include <algorithm>
#include <cstdlib>

namespace {

const int kMaxWidth = 2000;

int FindId(const std::vector<TableColumn> &spec, const std::string &id)
{
	for (size_t i = 0; i < spec.size(); i++) {
		if (id == spec[i].id) return static_cast<int>(i);
	}
	return -1;
}

size_t PlaceOf(const TablePrefs &prefs, int column)
{
	size_t i = 0;
	while (i < prefs.columns.size() && prefs.columns[i].column != column) i++;
	return i;
}

// The fixed columns first, whatever a text said.
void FixedFirst(const std::vector<TableColumn> &spec, TablePrefs &prefs)
{
	std::stable_partition(prefs.columns.begin(), prefs.columns.end(), [&](const TablePrefs::Column &c) { return spec[c.column].fixed; });
	for (TablePrefs::Column &c : prefs.columns) {
		if (spec[c.column].fixed) c.hidden = false;
	}
}

std::vector<std::string> Split(const std::string &s, char at)
{
	std::vector<std::string> out;
	size_t from = 0;
	for (;;) {
		const size_t to = s.find(at, from);
		out.push_back(s.substr(from, to == std::string::npos ? std::string::npos : to - from));
		if (to == std::string::npos) return out;
		from = to + 1;
	}
}

}

TablePrefs TableDefaults(const std::vector<TableColumn> &spec, int sort, bool desc)
{
	TablePrefs p;
	for (size_t i = 0; i < spec.size(); i++) p.columns.push_back({static_cast<int>(i), 0, spec[i].hidden});
	p.sort = sort;
	p.desc = desc;
	FixedFirst(spec, p);
	return p;
}

std::string TableText(const std::vector<TableColumn> &spec, const TablePrefs &prefs)
{
	std::string out;
	for (const TablePrefs::Column &c : prefs.columns) {
		if (!out.empty()) out += ',';
		if (c.hidden) out += '-';
		out += spec[c.column].id;
		if (c.width > 0) out += ':' + std::to_string(c.width);
	}
	out += ';';
	if (prefs.sort >= 0) out += std::string(spec[prefs.sort].id) + (prefs.desc ? ":d" : "");
	return out;
}

TablePrefs TableFrom(const std::vector<TableColumn> &spec, const std::string &text, const TablePrefs &fallback)
{
	if (text.empty()) return fallback;
	TablePrefs p;
	const std::vector<std::string> halves = Split(text, ';');
	for (std::string piece : Split(halves[0], ',')) {
		TablePrefs::Column c;
		if (!piece.empty() && piece[0] == '-') {
			c.hidden = true;
			piece.erase(0, 1);
		}
		const size_t colon = piece.find(':');
		c.column = FindId(spec, piece.substr(0, colon));
		if (c.column < 0 || PlaceOf(p, c.column) < p.columns.size()) continue;
		if (colon != std::string::npos) c.width = std::max(0, std::min(kMaxWidth, atoi(piece.c_str() + colon + 1)));
		if (c.width) c.width = std::max(c.width, spec[c.column].minWidth);
		p.columns.push_back(c);
	}
	if (p.columns.empty()) return fallback;
	FixedFirst(spec, p);
	// One the text does not know goes after the column it follows by default.
	for (size_t i = 0; i < spec.size(); i++) {
		const int column = static_cast<int>(i);
		if (PlaceOf(p, column) < p.columns.size()) continue;
		const size_t at = i ? PlaceOf(p, column - 1) + 1 : 0;
		p.columns.insert(p.columns.begin() + at, {column, 0, spec[i].hidden});
	}
	FixedFirst(spec, p);
	if (std::all_of(p.columns.begin(), p.columns.end(), [](const TablePrefs::Column &c) { return c.hidden; })) return fallback;
	p.sort = fallback.sort;
	p.desc = fallback.desc;
	if (halves.size() > 1) {
		const std::vector<std::string> by = Split(halves[1], ':');
		const int column = FindId(spec, by[0]);
		if (column >= 0 && spec[column].sorts) {
			p.sort = column;
			p.desc = by.size() > 1 && by[1] == "d";
		}
	}
	return p;
}

std::vector<TableCell> TablePlace(const std::vector<TableColumn> &spec, const TablePrefs &prefs, int x, int width, int gap)
{
	std::vector<TableCell> cells;
	int least = 0;
	for (const TablePrefs::Column &c : prefs.columns) {
		if (c.hidden) continue;
		const int more = spec[c.column].minWidth + (cells.empty() ? 0 : gap);
		if (!cells.empty() && least + more > width) break;
		least += more;
		cells.push_back({c.column, 0, c.width > 0 ? c.width : spec[c.column].width});
	}
	if (cells.empty()) return cells;
	const int room = width - gap * (static_cast<int>(cells.size()) - 1);
	int asked = 0;
	for (const TableCell &c : cells) asked += c.w;
	if (asked < room) {
		// The room to spare goes to the columns that grow, or to the last one.
		int grow = 0;
		for (const TableCell &c : cells) grow += spec[c.column].grow;
		int spare = room - asked;
		for (TableCell &c : cells) {
			if (!grow) break;
			const int g = spec[c.column].grow, part = static_cast<int>(static_cast<long long>(spare) * g / grow);
			c.w += part;
			spare -= part;
			grow -= g;
		}
		cells.back().w += spare;
	}
	else if (asked > room) {
		// What does not fit is taken from what each has over its least, in proportion.
		int over = 0;
		for (const TableCell &c : cells) over += c.w - std::min(c.w, spec[c.column].minWidth);
		int cut = asked - room;
		for (TableCell &c : cells) {
			if (over <= 0) break;
			const int own = c.w - std::min(c.w, spec[c.column].minWidth), part = static_cast<int>(static_cast<long long>(cut) * own / over);
			c.w -= part;
			cut -= part;
			over -= own;
		}
		cells.back().w = std::max(1, cells.back().w - cut);
	}
	for (TableCell &c : cells) {
		c.x = x;
		x += c.w + gap;
	}
	return cells;
}

void TableResize(const std::vector<TableColumn> &spec, TablePrefs &prefs, const std::vector<TableCell> &cells, int column, int dx)
{
	size_t at = 0;
	while (at < cells.size() && cells[at].column != column) at++;
	if (at + 1 >= cells.size()) return;
	const TableCell &a = cells[at], &b = cells[at + 1];
	// A column narrower than its least on a narrow screen can still grow back.
	const int low = std::min(0, spec[a.column].minWidth - a.w), high = std::max(0, b.w - spec[b.column].minWidth);
	dx = std::max(low, std::min(high, dx));
	// Every width as it shows, so nothing else moves when one does.
	for (const TableCell &c : cells) prefs.columns[PlaceOf(prefs, c.column)].width = c.w + (c.column == a.column ? dx : c.column == b.column ? -dx : 0);
}

void TableMove(const std::vector<TableColumn> &spec, TablePrefs &prefs, int column, int before)
{
	const size_t from = PlaceOf(prefs, column);
	if (from >= prefs.columns.size() || column == before || spec[column].fixed) return;
	const TablePrefs::Column c = prefs.columns[from];
	prefs.columns.erase(prefs.columns.begin() + from);
	prefs.columns.insert(prefs.columns.begin() + (before < 0 ? prefs.columns.size() : PlaceOf(prefs, before)), c);
	FixedFirst(spec, prefs);
}

void TableToggle(const std::vector<TableColumn> &spec, TablePrefs &prefs, int column)
{
	const size_t at = PlaceOf(prefs, column);
	if (at >= prefs.columns.size() || spec[column].fixed) return;
	const auto shown = std::count_if(prefs.columns.begin(), prefs.columns.end(), [](const TablePrefs::Column &c) { return !c.hidden; });
	if (!prefs.columns[at].hidden && shown <= 1) return;
	prefs.columns[at].hidden = !prefs.columns[at].hidden;
}

void TableSort(const std::vector<TableColumn> &spec, TablePrefs &prefs, int column)
{
	if (column < 0 || column >= static_cast<int>(spec.size()) || !spec[column].sorts) return;
	if (prefs.sort == column) prefs.desc = !prefs.desc;
	else {
		prefs.sort = column;
		prefs.desc = spec[column].descFirst;
	}
}

bool TableShown(const TablePrefs &prefs, int column)
{
	const size_t at = PlaceOf(prefs, column);
	return at < prefs.columns.size() && !prefs.columns[at].hidden;
}

int TablePages::Of(int row) const
{
	int page = 0;
	while (page + 1 < Pages() && starts[page + 1] <= row) page++;
	return page;
}

int TableShare(int room, int rows, int i) { return room / rows + (i < room % rows ? 1 : 0); }

int TablePages::Tall(int row) const
{
	if (rooms.empty()) return rowH;
	const int page = Of(row), rows = End(page) - First(page), i = row - First(page), whole = End(0);
	int like = 0;
	for (int k = 0; k < rows; k++) like += TableShare(rooms[0], whole, k);
	const bool last = page + 1 == Pages() && rows <= whole && like <= rooms[page];
	return std::max(rowH, last ? TableShare(rooms[0], whole, i) : TableShare(rooms[page], rows, i));
}

TablePages TablePaged(int count, int room, int foot, int rowH, int headH, const std::function<bool(int)> &heads)
{
	TablePages out;
	out.count = std::max(0, count);
	out.rowH = std::max(1, rowH);
	int whole = out.count * out.rowH;
	if (heads) {
		for (int r = 0; r < out.count; r++) whole += heads(r) ? headH : 0;
	}
	if (whole <= room) return out;
	room -= foot;
	if (!heads) {
		const int per = std::max(1, room / out.rowH);
		out.rowH = std::max(out.rowH, room / per);
		for (int r = per; r < out.count; r += per) out.starts.push_back(r);
		out.rooms.assign(out.starts.size(), std::max(0, room));
		return out;
	}
	int used = 0;
	for (int r = 0; r < out.count; r++) {
		const int first = headH + out.rowH, need = used && !heads(r) ? out.rowH : first;
		if (used && used + need > room) {
			out.starts.push_back(r);
			used = first;
		}
		else used += need;
	}
	for (int page = 0; page < out.Pages(); page++) {
		int left = room;
		for (int r = out.First(page); r < out.End(page); r++) left -= r == out.First(page) || heads(r) ? headH : 0;
		out.rooms.push_back(std::max(0, left));
	}
	return out;
}
