// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <cstring>

#include "game/animguard.h"

static void EntityTable()
{
	static char entity[kEntityAnimTable + kAnimSlots * sizeof(uintptr_t)];
	memset(entity, 0, sizeof(entity));
	uintptr_t *table = reinterpret_cast<uintptr_t *>(entity + kEntityAnimTable);
	table[0] = 1;
	table[27] = 1;
	CHECK(EntityHasAnim(entity, 0));
	CHECK(EntityHasAnim(entity, 27));
	CHECK(!EntityHasAnim(entity, 1)); // the NULL entry that crashed the game
	CHECK(!EntityHasAnim(entity, -1));
	CHECK(!EntityHasAnim(entity, 28));
	CHECK(!EntityHasAnim(nullptr, 0));
}

static void LogsOncePerPairAndNoMoreThanThirty()
{
	AnimMissLog log;
	CHECK(log.ShouldLog("a.ent.xml|x", 3));
	CHECK(!log.ShouldLog("a.ent.xml|x", 3));
	CHECK(log.ShouldLog("a.ent.xml|x", 4));
	CHECK(log.ShouldLog("b.ent.xml|x", 3));
	int lines = 3;
	for (int i = 10; i < 100; i++)
		if (log.ShouldLog("c.ent.xml|x", i)) lines++;
	CHECK(lines == 30);
}

static std::string g_calls;

static void __fastcall Stop(void *) { g_calls += "stop "; }
static void __fastcall Recalc(void *obj) { g_calls += "recalc" + std::to_string(*reinterpret_cast<int *>(static_cast<char *>(obj) + kObjNextAnim)) + " "; }
static void __fastcall StartThread(void *, void *, int delay) { g_calls += "thread" + std::to_string(delay); }

static std::string Skip(int state, int next)
{
	static char obj[0x200];
	*reinterpret_cast<int *>(obj + kObjAnimState) = state;
	*reinterpret_cast<int *>(obj + kObjNextAnim) = next;
	g_calls.clear();
	CHECK_EQ(SkipAnimation(obj, {&Stop, &Recalc, &StartThread}), 1);
	CHECK_EQ(*reinterpret_cast<int *>(obj + kObjNextAnim), -1);
	return g_calls;
}

static void TheTimerStillRunsAfterASkip()
{
	CHECK(Skip(28, -1) == "recalc-1 thread1");	   // standing
	CHECK(Skip(5, 5) == "stop recalc-1 thread1"); // in the middle of another one
	CHECK(Skip(28, 5) == "recalc-1 thread1");	   // another one about to start
}

int main()
{
	EntityTable();
	LogsOncePerPairAndNoMoreThanThirty();
	TheTimerStillRunsAfterASkip();
	return test::Summary("animguard");
}
