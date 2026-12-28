// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <string>
#include <vector>

#include "core/tablelayout.h"

namespace {

std::vector<TableColumn> Spec()
{
	std::vector<TableColumn> s(5);
	const char *ids[] = {"place", "name", "players", "record", "level"};
	for (int i = 0; i < 5; i++) s[i].id = ids[i];
	s[0].width = 50, s[0].minWidth = 40, s[0].fixed = true;
	s[1].width = 200, s[1].minWidth = 120, s[1].grow = 1;
	s[2].descFirst = true;
	s[3].sorts = false;
	s[4].hidden = true;
	return s;
}

int Total(const std::vector<TableCell> &cells) { return cells.empty() ? 0 : cells.back().x + cells.back().w - cells.front().x; }

void Text()
{
	const auto spec = Spec();
	const TablePrefs start = TableDefaults(spec, 0);
	CHECK_EQ(TableText(spec, start), std::string("place,name,players,record,-level;place"));
	const TablePrefs p = TableFrom(spec, "place,players:90,-name,level:300,record;players:d", start);
	CHECK_EQ(TableText(spec, p), std::string("place,players:90,-name,level:300,record;players:d"));
	// Damaged or of another version: always each column once, the fixed one first and shown.
	CHECK_EQ(TableText(spec, TableFrom(spec, "players:9,players,foo:3,-place;foo:d", start)), std::string("place,name,players:60,record,-level;place"));
	CHECK_EQ(TableText(spec, TableFrom(spec, "", start)), TableText(spec, start));
	CHECK_EQ(TableText(spec, TableFrom(spec, ";;,,::", start)), TableText(spec, start));
	// A column that does not sort never does, though a text says so.
	CHECK_EQ(TableFrom(spec, "place;record", start).sort, 0);
}

void Place()
{
	const auto spec = Spec();
	TablePrefs p = TableDefaults(spec);
	auto cells = TablePlace(spec, p, 10, 600, 10);
	CHECK_EQ(cells.size(), size_t(4));
	CHECK_EQ(Total(cells), 600);
	CHECK_EQ(cells[1].w, 600 - 30 - 250);
	// Narrow: together down to their least, and always inside.
	cells = TablePlace(spec, p, 10, 400, 10);
	CHECK_EQ(cells.size(), size_t(4));
	CHECK_EQ(Total(cells), 400);
	for (const TableCell &c : cells) CHECK(c.w >= spec[c.column].minWidth);
	for (int w = 41; w < 1500; w += 7) {
		cells = TablePlace(spec, p, 0, w, 10);
		CHECK_EQ(Total(cells), w);
	}
	CHECK_EQ(TablePlace(spec, p, 0, 200, 10).size(), size_t(2));
}

void Change()
{
	const auto spec = Spec();
	TablePrefs p = TableDefaults(spec);
	auto cells = TablePlace(spec, p, 0, 600, 10);
	const int name = cells[1].w, players = cells[2].w;
	TableResize(spec, p, cells, 1, -50);
	cells = TablePlace(spec, p, 0, 600, 10);
	CHECK_EQ(cells[1].w, name - 50);
	CHECK_EQ(cells[2].w, players + 50);
	// Never past the least of either.
	TableResize(spec, p, cells, 1, 5000);
	cells = TablePlace(spec, p, 0, 600, 10);
	CHECK_EQ(cells[2].w, spec[2].minWidth);
	TableResize(spec, p, cells, 1, -5000);
	CHECK_EQ(TablePlace(spec, p, 0, 600, 10)[1].w, spec[1].minWidth);
	// The last one has no divider.
	const std::string before = TableText(spec, p);
	TableResize(spec, p, cells, 3, 40);
	CHECK_EQ(TableText(spec, p), before);

	p = TableDefaults(spec);
	TableMove(spec, p, 3, 1);
	CHECK_EQ(TableText(spec, p), std::string("place,record,name,players,-level;"));
	TableMove(spec, p, 3, -1);
	TableMove(spec, p, 2, 0);
	CHECK_EQ(TableText(spec, p), std::string("place,players,name,-level,record;"));
	TableMove(spec, p, 0, -1);
	CHECK_EQ(p.columns[0].column, 0);

	TableToggle(spec, p, 0);
	CHECK(TableShown(p, 0));
	for (int c : {1, 2, 3}) TableToggle(spec, p, c);
	CHECK(!TableShown(p, 1) && !TableShown(p, 2) && !TableShown(p, 3));
	TableToggle(spec, p, 4);
	CHECK(TableShown(p, 4));

	TableSort(spec, p, 2);
	CHECK(p.sort == 2 && p.desc);
	TableSort(spec, p, 2);
	CHECK(p.sort == 2 && !p.desc);
	TableSort(spec, p, 3);
	CHECK_EQ(p.sort, 2);
}

}

int main()
{
	Text();
	Place();
	Change();
	return test::Summary("tablelayout");
}
