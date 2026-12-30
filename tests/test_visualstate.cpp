// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Liga Steam contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "game/visualstate.h"

namespace {

struct Visual {
	int calls = 0, state = -1, direction = -1;
	const int *point = nullptr;
};

void __fastcall Set(void *visual, void *, int state, int direction, const int *point)
{
	Visual &v = *static_cast<Visual *>(visual);
	v = {v.calls + 1, state, direction, point};
}

}

int main()
{
	Visual v;
	const int point[2] = {50, 75};
	for (int animation = 0; animation < 0x1c; animation++) SetStillState(&Set, &v, animation - 0x1c, 2, point);
	CHECK_EQ(v.calls, 0);
	SetStillState(&Set, &v, 0, 2, nullptr);
	CHECK(v.calls == 1 && v.state == 0 && v.direction == 2 && !v.point);
	SetStillState(&Set, &v, 3, 5, point);
	CHECK(v.calls == 2 && v.state == 3 && v.direction == 5 && v.point == point);
	return test::Summary("visualstate");
}
