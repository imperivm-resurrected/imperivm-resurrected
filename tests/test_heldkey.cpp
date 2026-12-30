// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <cstdint>

#include "core/heldkey.h"

int main()
{
	const uint16_t forum[] = {40}, tavern[] = {77}, army[] = {5, 6, 7}, survivors[] = {7}, mixed[] = {77, 40};
	HeldKey key;
	key.Down(forum, 1);
	CHECK(!key.Strayed(forum, 1));
	CHECK(key.Strayed(tavern, 1));
	CHECK(!key.Strayed(mixed, 2));
	CHECK(key.Strayed(nullptr, 0));
	// Units that fall while the key is down do not stop it.
	key.Down(army, 3);
	CHECK(!key.Strayed(survivors, 1));
	CHECK(key.Strayed(forum, 1));
	// Pressed with nothing selected, it is not for what is selected later.
	key.Down(nullptr, 0);
	CHECK(key.Strayed(forum, 1));
	return test::Summary("heldkey");
}
