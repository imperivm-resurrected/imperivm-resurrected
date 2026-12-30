// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "game/noticeunits.h"

namespace {
NoticeUnit At(uint16_t handle, int x, int y, uint16_t leader = kNoUnit)
{
	NoticeUnit u;
	u.handle = handle;
	u.leader = leader;
	u.x = x;
	u.y = y;
	return u;
}
}

int main()
{
	CHECK(!NoticeCarrier({}, kNoUnit));
	// Two groups with nothing between them: a soldier, never the ground in the middle.
	const std::vector<NoticeUnit> split = {At(1, 0, 0), At(2, 40, 0), At(3, 1000, 0)};
	CHECK_EQ(NoticeCarrier(split, kNoUnit)->handle, 2);
	// Of two as near, always the same one, in any order.
	CHECK_EQ(NoticeCarrier({At(7, 0, 0), At(4, 100, 0)}, kNoUnit)->handle, 4);
	CHECK_EQ(NoticeCarrier({At(4, 100, 0), At(7, 0, 0)}, kNoUnit)->handle, 4);
	// It stays with the one that had it while that one is not much further than the best.
	const std::vector<NoticeUnit> army = {At(1, 0, 0), At(2, 100, 0), At(3, 200, 0)};
	CHECK_EQ(NoticeCarrier(army, 3)->handle, 3);
	CHECK_EQ(NoticeCarrier(army, 9)->handle, 2);
	CHECK_EQ(NoticeCarrier(split, 3)->handle, 2);

	// Each hero's army has its own; those without a hero are one.
	const auto armies = NoticeArmies({At(1, 0, 0, 50), At(2, 0, 0), At(3, 0, 0, 60), At(4, 0, 0, 50), At(5, 0, 0)});
	CHECK_EQ(static_cast<int>(armies.size()), 3);
	CHECK_EQ(static_cast<int>(armies[0].size()), 2);
	CHECK_EQ(armies[0][1].handle, 4);
	CHECK_EQ(static_cast<int>(armies[1].size()), 2);
	CHECK_EQ(armies[2][0].leader, 60);
	return test::Summary("noticeunits");
}
