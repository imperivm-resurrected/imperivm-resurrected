// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "game/campaignnames.h"
#include "game/campaignraces.h"

int main()
{
	CHECK(CampaignGameOfName("I1Catapult") == 1);
	CHECK(CampaignGameOfName("I2RCatapult") == 2);
	// Great Battles of Rome's own Iberian classes start with an I too.
	CHECK(CampaignGameOfName("ICatapult") == 0);
	CHECK(CampaignGameOfName("IBarracks") == 0);
	CHECK(CampaignGameOfName("I3Catapult") == 0);
	CHECK(CampaignGameOfName("I0Catapult") == 0);
	CHECK(CampaignGameOfName("I1") == 0);
	CHECK(CampaignGameOfName("I") == 0);
	CHECK(CampaignGameOfName("") == 0);
	CHECK(CampaignGameOfName(nullptr) == 0);

	CHECK(CampaignStandsFor("I1TTent", "TTent"));
	CHECK(CampaignStandsFor("I2TTent", "TTent"));
	CHECK(!CampaignStandsFor("TTent", "TTent"));
	CHECK(!CampaignStandsFor("I1FakeTower", "Tower"));
	CHECK(!CampaignStandsFor("I1Catapult", "I1Catapult"));
	CHECK(!CampaignStandsFor("I1Catapult", nullptr));
	CHECK(CampaignCopyName(1, "Trader") == "I1Trader");

	CHECK(CampaignUnitCopy(2, "RHastatus") == "I2RHastatus");
	CHECK(CampaignUnitCopy(2, "TTeutonArcher") == "I2TeutonArcher");
	CHECK(CampaignUnitCopy(1, "TTeutonRider") == "I1TeutonWolf");
	CHECK(CampaignUnitCopy(2, "I2RHastatus").empty());
	CHECK(CampaignUnitCopy(2, nullptr).empty());

	// CCounterUnits keeps names of up to 15 letters.
	for (const auto &race : kCampaignUnitClasses) {
		for (const char *name : race) CHECK(name[0] && strlen(name) <= 15);
	}
	for (const auto &race : kCampaignTrainCommands) {
		for (const char *name : race) CHECK(strncmp(name, "train", 5) == 0);
	}

	CHECK(CampaignHelperName(1, "siege gate") == "i1 siege gate");
	CHECK(CampaignHelperName(2, "guard") == "i2 guard");
	CHECK(CampaignHelperName(1, "i1 siege gate").empty());
	CHECK(CampaignHelperName(0, "siege gate").empty());
	CHECK(CampaignHelperName(1, "").empty());
	return test::Summary("campaignnames");
}
