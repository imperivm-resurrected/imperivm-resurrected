// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "game/supplyflow.h"

int main()
{
	SupplyFlow f;
	// Set, and nothing to send.
	CHECK(!SupplyFlows(f));
	// Just loaded: by what it has, and only until the mules can tell.
	f.stock = kSupplyLeastLoad;
	CHECK(!SupplyFlows(f));
	f.stock = 500;
	CHECK(SupplyFlows(f));
	f.sinceSeen = kSupplyIdleMs;
	CHECK(!SupplyFlows(f));
	// A mule left: on between one and the next, and as long as it takes to arrive.
	f.sent = true;
	f.sinceSent = 20000;
	CHECK(SupplyFlows(f));
	f.sinceSent = kSupplyIdleMs;
	CHECK(!SupplyFlows(f));
	f.onRoad = true;
	CHECK(SupplyFlows(f));
	// One that never arrives.
	f.sinceSent = kSupplyLongestTripMs;
	CHECK(!SupplyFlows(f));
	return test::Summary("supplyflow");
}
