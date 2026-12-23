// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "game/itemuse.h"

int main()
{
	// As the game and the mods write it.
	CHECK(ItemUseOnlyDiscards("owner.RemoveItem(owner.GetItemIndex(GetThis()));"));
	CHECK(ItemUseOnlyDiscards("Item item; int idx; item = GetThis; idx = owner.GetItemIndex(item); if (idx) owner.RemoveItem(idx);"));
	CHECK(ItemUseOnlyDiscards("if (GetUseCount() \\l= 0) owner.RemoveItem(owner.GetItemIndex(GetThis()));"));
	CHECK(ItemUseOnlyDiscards("if (GetUseCount() <= 0) owner.RemoveItem(owner.GetItemIndex(GetThis()));"));
	CHECK(ItemUseOnlyDiscards("// void, Obj owner: heals it\nint a, b;\n/* Damage(3) */ b = 0;\nowner.RemoveItem(b);"));

	CHECK(!ItemUseOnlyDiscards(""));
	CHECK(!ItemUseOnlyDiscards("GetThis();"));
	CHECK(!ItemUseOnlyDiscards("owner.Heal(100); owner.RemoveItem(owner.GetItemIndex(GetThis()));"));
	CHECK(!ItemUseOnlyDiscards("int hp = owner.Heal(100); owner.RemoveItem(0);"));
	CHECK(!ItemUseOnlyDiscards("int a = Max(1, Heal(2)); owner.RemoveItem(0);"));
	CHECK(!ItemUseOnlyDiscards("ClassPlayerExplode; owner.RemoveItem(0);"));
	CHECK(!ItemUseOnlyDiscards("owner.PlayAnim(\"use\"); owner.RemoveItem(0);"));
	CHECK(!ItemUseOnlyDiscards("owner.health = 10; owner.RemoveItem(0);"));
	CHECK(!ItemUseOnlyDiscards("owner.RemoveItem(0); /* owner.RemoveItem(1); */ owner.AddItem(x);"));
	return test::Summary("itemuse");
}
