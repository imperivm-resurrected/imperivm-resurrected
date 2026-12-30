// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/tableview.h"

#include <algorithm>
#include <cstdlib>
#include <mutex>

#include "core/config.h"
#include "i18n/tr.h"

namespace ui {
namespace {

typedef std::lock_guard<std::recursive_mutex> Lock;
std::recursive_mutex g_mx;

// What a hit does, with the table under it and the column over it.
enum Part { kTitle, kDivider, kTick, kReset };
int ArgOf(TableId id, Part part, int column) { return static_cast<int>(id) | part << 4 | column << 8; }
TableId IdOf(int arg) { return static_cast<TableId>(std::min(arg & 15, kTables - 1)); }
Part PartOf(int arg) { return static_cast<Part>(arg >> 4 & 15); }
int ColumnOf(int arg) { return arg >> 8; }

const int kDragFrom = 6, kGrip = 5;

TableColumn Column(const char *id, const char *title, int width, int minWidth, int grow = 0)
{
	TableColumn c;
	c.id = id;
	c.title = title;
	c.width = width;
	c.minWidth = minWidth;
	c.grow = grow;
	return c;
}

TableColumn Number(const char *id, const char *title, int width, int minWidth)
{
	TableColumn c = Column(id, title, width, minWidth);
	c.right = c.descFirst = true;
	return c;
}

TableColumn Hidden(TableColumn c)
{
	c.hidden = true;
	return c;
}

TableColumn Fixed(TableColumn c)
{
	c.fixed = true;
	return c;
}

TableColumn Unsorted(TableColumn c)
{
	c.sorts = false;
	return c;
}

std::vector<TableColumn> SpecOf(TableId id)
{
	switch (id) {
	case kTableRooms:
		return {Column("room", "Room", 300, 170, 4), Column("host", "Host", 190, 110, 2), Number("players", "Players", 104, 84), Column("map", "Map", 180, 110, 2),
			Column("content", "Content", 200, 130, 2), Hidden(Column("spectators", "Spectators", 120, 90))};
	case kTableClans:
		return {Fixed(Column("place", "#", 52, 44)), Column("clan", "Clan", 300, 190, 1), Number("level", "Level", 86, 72), Number("players", "Players", 110, 92),
			Number("record", "W\xE2\x80\x93L", 96, 78), Number("glory", "Glory", 110, 86), Number("provinces", "Provinces", 118, 96), Hidden(Column("join", "Entry", 150, 120)),
			Hidden(Number("active", "Active", 104, 84))};
	case kTableCups:
		return {Column("cup", "Tournament", 300, 210, 1), Column("format", "Format", 210, 130), Column("places", "Places", 130, 100), Column("content", "Content", 160, 110),
			Column("when", "When", 190, 130)};
	case kTableMembers:
		return {Column("member", "Player", 240, 150, 1), Column("role", "Role", 116, 96), Column("since", "Since", 104, 86), Column("active", "Last played", 140, 116), Number("glory", "Glory", 104, 86)};
	case kTableBoard:
		return {Fixed(Column("player", "Player", 210, 150, 1)), Number("kills", "Kills / Losses", 150, 112), Number("ratio", "Ratio", 78, 62), Number("damage", "Damage caused", 84, 70),
			Number("captures", "Captures", 102, 84), Number("level", "Level", 78, 62), Number("gold", "Gold", 74, 60), Number("food", "Food", 86, 68)};
	default:
		// The league's places are its order: nothing else sorts them.
		return {Fixed(Unsorted(Column("place", "#", 64, 52))), Unsorted(Number("week", "\xC2\xB1" "7 days", 84, 74)), Unsorted(Column("player", "Player", 260, 170, 1)), Unsorted(Column("rank", "Rank", 196, 120)),
			Unsorted(Number("glory", "Glory", 84, 74)), Unsorted(Number("games", "Games", 92, 80)), Unsorted(Number("record", "W\xE2\x80\x93L", 96, 78)),
			Unsorted(Number("rate", "%", 60, 54)), Unsorted(Number("streak", "Streak", 76, 70))};
	}
}

std::string &Kept(TableId id)
{
	Config &c = MutableConfig();
	return id == kTableRooms ? c.tableRooms : id == kTableClans ? c.tableClans : id == kTableCups ? c.tableCups : id == kTableMembers ? c.tableMembers : id == kTableBoard ? c.tableBoard : c.tableLeague;
}

TableView &View(TableId id)
{
	static TableView views[kTables];
	TableView &v = views[id];
	if (v.spec.empty()) {
		v.spec = SpecOf(id);
		// The rooms with places first, the ladder by its places; the cups come in the server's order, and the board with the winners on top.
		v.start = TableDefaults(v.spec, id == kTableRooms ? 2 : id == kTableClans ? 0 : -1, id == kTableRooms);
		v.prefs = TableFrom(v.spec, Kept(id), v.start);
	}
	return v;
}

void Keep(TableId id)
{
	const TableView &v = View(id);
	const std::string text = TableText(v.spec, v.prefs) == TableText(v.spec, v.start) ? std::string() : TableText(v.spec, v.prefs);
	if (Kept(id) == text) return;
	Kept(id) = text;
	SaveConfig();
}

const TableCell *CellOf(TableId id, int column)
{
	for (const TableCell &c : View(id).cells) {
		if (c.column == column) return &c;
	}
	return nullptr;
}

struct Held {
	int arg = -1;
	int from = 0, at = 0;
	bool moved = false;
	TablePrefs before;
	std::vector<TableCell> cells;
};
Held g_held;
unsigned g_serial = 0;
int g_fitTable = -1, g_fitColumn = -1, g_fitWidth = 0;

// Where a column let go at `x` goes: before the one it is over the first half of, or at the end.
int BeforeAt(const std::vector<TableCell> &cells, int x)
{
	for (const TableCell &c : cells) {
		if (x < c.x + c.w / 2) return c.column;
	}
	return -1;
}

}

TableView TableOf(TableId id)
{
	const Lock lock(g_mx);
	return View(id);
}

std::vector<TableCell> TableLayout(TableId id, int x, int w, int gap, int without)
{
	const Lock lock(g_mx);
	TableView &v = View(id);
	TablePrefs shown = v.prefs;
	for (TablePrefs::Column &c : shown.columns) c.hidden = c.hidden || c.column == without;
	return v.cells = TablePlace(v.spec, shown, x, w, gap);
}

unsigned TableSerial()
{
	const Lock lock(g_mx);
	return g_serial;
}

void PaintTableHead(Painter &p, TableId id, int x, int y, int w, int h, int rowsH, int action, int mx, int my)
{
	const Lock lock(g_mx);
	const TableView &v = View(id);
	const bool held = g_held.arg >= 0 && IdOf(g_held.arg) == id && g_held.moved;
	const int moving = held && PartOf(g_held.arg) == kTitle ? ColumnOf(g_held.arg) : -1;
	const bool over = p.Hover(x, y, w, h, mx, my);
	p.Fill(x + 1, y + h - 1, w - 2, 1, pal::lineStrong);
	for (size_t i = 0; i < v.cells.size(); i++) {
		const TableCell &c = v.cells[i];
		const TableColumn &s = v.spec[c.column];
		const bool sorted = v.prefs.sort == c.column && s.sorts, hot = moving < 0 && p.Hover(c.x - 6, y, c.w + 6, h, mx, my);
		const COLORREF ink = c.column == moving ? pal::disabled : sorted ? pal::redText : hot ? pal::text : pal::caption;
		const int arrow = sorted ? 16 : 0;
		p.Font(4);
		const int tw = std::min(c.w - arrow, p.CapsWidth(s.title, 1) + 4), tx = s.right ? c.x + c.w - arrow - tw : c.x;
		p.TextCaps(tx, y, tw, h, s.title, ink, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 1);
		if (sorted && v.prefs.desc) p.ArrowDown(tx + tw + 4, y + h / 2 - 2, 10, 5, ink);
		else if (sorted) p.ArrowUp(tx + tw + 4, y + h / 2 - 3, 10, 5, ink);
		p.AddHit(c.x - 6, y, c.w + 12, h, action, ArgOf(id, kTitle, c.column));
	}
	// The dividers go over the titles; they show with the mouse on the titles, so at rest the table is only its words.
	for (size_t i = 0; i + 1 < v.cells.size(); i++) {
		const TableCell &c = v.cells[i];
		const int dx = (c.x + c.w + v.cells[i + 1].x) / 2, arg = ArgOf(id, kDivider, c.column);
		const bool mine = g_held.arg == arg, hot = mine || (g_held.arg < 0 && p.Hover(dx - kGrip, y, 2 * kGrip, h, mx, my));
		if (hot) p.Fill(dx - 1, y + 6, 2, h - 12, pal::redText);
		else if (over || held) p.Fill(dx, y + 12, 1, h - 24, pal::edge);
		else p.Fill(dx, y + 14, 1, h - 28, pal::hairline);
		if (mine && g_held.moved) p.Fill(dx, y + h, 1, rowsH, pal::edge);
		p.AddHit(dx - kGrip, y, 2 * kGrip, h, action, arg);
	}
	if (moving < 0) return;
	// The title goes with the mouse, and a line says where it would land.
	const int before = BeforeAt(v.cells, g_held.at);
	const TableCell *to = before >= 0 ? CellOf(id, before) : nullptr;
	const int lx = to ? to->x - 8 : v.cells.back().x + v.cells.back().w + 4;
	p.Fill(lx - 1, y + 4, 2, h - 8 + rowsH, pal::red);
	p.Font(4);
	const int gw = p.CapsWidth(v.spec[moving].title, 1) + 28, gx = std::max(x, std::min(x + w - gw, g_held.at - gw / 2));
	p.Fill(gx, y + 4, gw, h - 8, pal::raised);
	p.Frame(gx, y + 4, gw, h - 8, pal::edgeHot);
	p.TextCaps(gx, y + 4, gw, h - 8, v.spec[moving].title, pal::text, DT_CENTER | DT_VCENTER | DT_SINGLELINE, 1);
}

void PaintTableTitles(Painter &p, const std::vector<TableTitle> &titles, int x, int y, int w, int h)
{
	p.Fill(x + 1, y + h - 1, w - 2, 1, pal::lineStrong);
	for (size_t i = 0; i < titles.size(); i++) {
		const TableTitle &t = titles[i];
		p.Font(4);
		p.TextCaps(t.x, y, t.w, h, t.title, pal::caption, (t.centred ? DT_CENTER : t.right ? DT_RIGHT : DT_LEFT) | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 1);
		if (i + 1 < titles.size()) p.Fill((t.x + t.w + titles[i + 1].x) / 2, y + 14, 1, h - 28, pal::hairline);
	}
}

bool TableFitting(TableId id, int column)
{
	const Lock lock(g_mx);
	return g_fitTable == id && g_fitColumn == column;
}

void TableSaw(TableId id, int column, int width)
{
	const Lock lock(g_mx);
	if (TableFitting(id, column)) g_fitWidth = std::max(g_fitWidth, width);
}

void TablePainted(TableId id)
{
	const Lock lock(g_mx);
	if (g_fitTable != id) return;
	TableView &v = View(id);
	const TableCell *c = CellOf(id, g_fitColumn);
	if (c && g_fitWidth > 0) {
		TableResize(v.spec, v.prefs, v.cells, g_fitColumn, g_fitWidth - c->w);
		g_serial++;
		Keep(id);
	}
	g_fitTable = g_fitColumn = -1;
}

void TableDown(int arg, int x, bool twice)
{
	const Lock lock(g_mx);
	const TableId id = IdOf(arg);
	if (twice && PartOf(arg) == kDivider) {
		g_held = Held();
		g_fitTable = id;
		g_fitColumn = ColumnOf(arg);
		g_fitWidth = 0;
		return;
	}
	g_held.arg = arg;
	g_held.from = g_held.at = x;
	g_held.moved = false;
	g_held.before = View(id).prefs;
	g_held.cells = View(id).cells;
}

bool TableHeld()
{
	const Lock lock(g_mx);
	return g_held.arg >= 0;
}

void TableMoved(int x)
{
	const Lock lock(g_mx);
	if (g_held.arg < 0) return;
	TableView &v = View(IdOf(g_held.arg));
	const int column = ColumnOf(g_held.arg);
	g_held.at = x;
	if (!g_held.moved && std::abs(x - g_held.from) < (PartOf(g_held.arg) == kDivider ? 2 : kDragFrom)) return;
	if (PartOf(g_held.arg) == kTitle && v.spec[column].fixed) return;
	g_held.moved = true;
	if (PartOf(g_held.arg) != kDivider) return;
	v.prefs = g_held.before;
	TableResize(v.spec, v.prefs, g_held.cells, column, x - g_held.from);
	g_serial++;
}

int TableUp()
{
	const Lock lock(g_mx);
	const Held h = g_held;
	g_held = Held();
	if (h.arg < 0) return -1;
	const TableId id = IdOf(h.arg);
	if (!h.moved) return TablePress(h.arg);
	TableView &v = View(id);
	if (PartOf(h.arg) == kTitle) TableMove(v.spec, v.prefs, ColumnOf(h.arg), BeforeAt(v.cells, h.at));
	g_serial++;
	Keep(id);
	return -1;
}

int TablePress(int arg)
{
	const Lock lock(g_mx);
	const TableId id = IdOf(arg);
	TableView &v = View(id);
	const int column = ColumnOf(arg);
	if (column < 0 || column >= static_cast<int>(v.spec.size())) return -1;
	g_serial++;
	switch (PartOf(arg)) {
	case kTitle:
		if (!v.spec[column].sorts) return -1;
		// The board has no menu to go back to its own order: the third click on a title does.
		if (id == kTableBoard && v.prefs.sort == column && v.prefs.desc != v.spec[column].descFirst) v.prefs.sort = -1;
		else TableSort(v.spec, v.prefs, column);
		Keep(id);
		return id;
	case kTick:
		TableToggle(v.spec, v.prefs, column);
		Keep(id);
		return -1;
	case kReset:
		v.prefs = v.start;
		Keep(id);
		return id;
	default: return -1;
	}
}

std::vector<MenuLine> TableMenu(TableId id, int action)
{
	const Lock lock(g_mx);
	const TableView &v = View(id);
	std::vector<MenuLine> out;
	MenuLine l;
	l.text = Tr("Columns");
	out.push_back(l);
	for (const TablePrefs::Column &c : v.prefs.columns) {
		if (v.spec[c.column].fixed) continue;
		l = MenuLine();
		l.text = Tr(v.spec[c.column].title);
		l.action = action;
		l.arg = ArgOf(id, kTick, c.column);
		l.ticks = true;
		l.ticked = !c.hidden;
		out.push_back(l);
	}
	out.push_back(MenuLine::Rule());
	l = MenuLine();
	l.text = Tr("Reset");
	l.action = action;
	l.arg = ArgOf(id, kReset, 0);
	l.enabled = TableText(v.spec, v.prefs) != TableText(v.spec, v.start);
	out.push_back(l);
	return out;
}

TableId TableOfArg(int arg) { return IdOf(arg); }

}
