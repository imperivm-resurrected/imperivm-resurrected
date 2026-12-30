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

void Pages()
{
	// What fits is one page, at its height.
	TablePages one = TablePaged(8, 400, 52, 50);
	CHECK(one.Pages() == 1 && one.rowH == 50 && one.First(0) == 0 && one.End(0) == 8);
	CHECK(TablePaged(0, 400, 52, 50).Pages() == 1);
	// One more and the numbers take their part, with the rows over it.
	const TablePages two = TablePaged(9, 400, 52, 50);
	CHECK(two.Pages() == 2 && two.rowH == 58 && two.First(1) == 6 && two.End(1) == 9);
	CHECK(two.Of(5) == 0 && two.Of(6) == 1 && two.Of(8) == 1);
	CHECK(two.Clamp(7) == 1 && two.Clamp(-1) == 0 && two.First(7) == 6);
	// The rows of a page end on the last pixel over the numbers, and those of the last page are as tall as the ones of the first.
	const TablePages ten = TablePaged(16, 731, 52, 67);
	int whole = 0;
	for (int r = ten.First(0); r < ten.End(0); r++) whole += ten.Tall(r);
	CHECK(ten.Pages() == 2 && ten.End(0) == 10 && whole == 679);
	CHECK(ten.Tall(0) == 68 && ten.Tall(9) == 67 && ten.Tall(10) == 68);
	CHECK_EQ(one.Tall(3), 50);
	// A card with no room for a row still shows one.
	CHECK_EQ(TablePaged(3, 40, 52, 50).Pages(), 3);
	// Groups: a page that goes on with one says it again at its top.
	const auto heads = [](int r) { return r == 0 || r == 2; };
	const TablePages groups = TablePaged(7, 260, 50, 40, 30, heads);
	CHECK(groups.Pages() == 2 && groups.rowH == 40 && groups.First(1) == 3 && groups.End(1) == 7);
	// Their rows share what the headings leave.
	CHECK(groups.Tall(0) == 50 && groups.Tall(2) == 50 && groups.Tall(3) == 45 && groups.Tall(6) == 45);
	CHECK_EQ(TablePaged(3, 40, 52, 50).Tall(1), 50);
	CHECK_EQ(TablePaged(4, 220, 50, 40, 30, heads).Pages(), 1);
	// A page never ends with a heading and no row under it.
	CHECK_EQ(TablePaged(7, 170, 0, 40, 30, heads).First(1), 2);
}

}

int main()
{
	Text();
	Place();
	Change();
	Pages();
	return test::Summary("tablelayout");
}
