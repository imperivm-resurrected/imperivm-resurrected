// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <string>
#include <vector>

#include "hooks/builtin_data.h"
#include "mods/patchxml.h"

namespace {

void AppliesAnywhere()
{
	int count = 0;
	const BuiltinText *texts = BuiltinPatchTexts(count);
	CHECK(count >= 3);
	int anywhere = 0;
	for (int i = 0; i < count; i++) {
		if (texts[i].gameFileSha256) continue;
		anywhere++;
		// The XML patches are tried on the files they change, below.
		const std::string path = texts[i].path;
		if (path.size() > 4 && path.compare(path.size() - 4, 4, ".xml") == 0) continue;
		std::string data;
		std::vector<std::string> errors;
		CHECK(PatchIniText(data, texts[i].text, errors));
		CHECK(errors.empty());
		std::string again = data;
		errors.clear();
		PatchIniText(again, texts[i].text, errors);
		CHECK(errors.empty());
		CHECK_EQ(again, data);
	}
	CHECK(anywhere >= 2);
}

const BuiltinText *Find(const char *path)
{
	int count = 0;
	const BuiltinText *texts = BuiltinPatchTexts(count);
	for (int i = 0; i < count; i++) {
		if (std::string(texts[i].path) == path) return &texts[i];
	}
	return nullptr;
}

void AwardsWarriorTalesToASurvivingAlly()
{
	const BuiltinText *fix = Find("data/subai/military_ondie.vs");
	CHECK(fix && fix->gameFileSha256);
	if (!fix || !fix->gameFileSha256) return;
	CHECK_EQ(std::string(fix->gameFileSha256), "0e9c43683a81481b063d5f6ad9bff6767ba5727c39775122516659096f8f29de");
	const std::string before = "if (.IsEnemy(u)) continue;\nif (u.AsHero().IsValid())continue;\n";
	const std::string after = "u.SetLevel(u.inherentlevel + exp);\nbreak;\n";
	std::string data = before + "if (.race==Gaul) continue;\n" + after;
	std::vector<std::string> errors;
	CHECK(PatchScriptText(data, fix->text, errors));
	CHECK(errors.empty());
	CHECK_EQ(data, before + "\tif (u == this || !u.IsAlive()) continue;\n" + after);
}

void AddsThePingNotifications()
{
	const BuiltinText *fix = Find("data/vxnotifications.xml");
	CHECK(fix != nullptr);
	if (!fix) return;
	CHECK(fix->gameFileSha256 == nullptr);
	std::string data = "<notifications>\r\n<notification\r\n\t\t\tid=\"location message\"\r\n\t\t\tcategory  = \"none\"\r\n\t\t\t/>\r\n</notifications>\r\n";
	std::vector<std::string> errors;
	CHECK(PatchXmlText(data, fix->text, errors));
	CHECK(errors.empty());
	CHECK(data.find("id=\"location message\"") != std::string::npos);
	for (const char *id : {"mod ping attack", "mod ping danger"}) CHECK(data.find(std::string("id=\"") + id + "\"") != std::string::npos);
	CHECK(data.find("UI/Icons/Notifications/battle.rle") != std::string::npos);
	CHECK(data.find("UI/Icons/Notifications/flag_red.rle") != std::string::npos);
}

void FixesOnlyTheGameGaulTactic()
{
	const BuiltinText *fix = Find("data/ai/ts_gaultactic.vs");
	CHECK(fix != nullptr);
	if (!fix) return;
	CHECK(fix->gameFileSha256 != nullptr);
	if (!fix->gameFileSha256) return;
	const std::string sha = fix->gameFileSha256;
	CHECK_EQ(sha.size(), static_cast<size_t>(64));
	CHECK(sha.find_first_not_of("0123456789abcdef") == std::string::npos);
	std::string data = "\tbool bHorseshoe = false;\r\n\tint nIncPop = 0;\r\n\twhile(!bHorseshoe || olDruids.count<nDruids || nIncPop<2)\r\n\t{\r\n";
	std::vector<std::string> errors;
	CHECK(PatchScriptText(data, fix->text, errors));
	CHECK(errors.empty());
	CHECK_EQ(data, std::string("\tbool bHorseshoe = false;\r\n\tint nIncPop = 0;\r\n\twhile(!bHorseshoe || nIncPop<2)\r\n\t{\r\n"));
}

void GathersEachArmyBeforeMovingItsHero()
{
	CHECK(Find("data/subai/unit_teleport.vs") == nullptr);
	CHECK(Find("data/subai/teleport_force_exit.vs") == nullptr);
	const BuiltinText *fix = Find("data/subai/hero_teleport.vs");
	CHECK(fix && fix->gameFileSha256);
	if (!fix || !fix->gameFileSha256) return;
	CHECK_EQ(std::string(fix->gameFileSha256), "824a22ae4b47eb123d96eacd287dd78c36a412b4d0c03a8086f5c64fa7f5b61a");

	const std::string approach = "while(!.GotoEnter(pt, 0, 1000, false, 2500));\r\n";
	const std::string solo = "// solo\r\n" + approach;
	std::string data = "Hero this;\r\nptGoto.SetLen(len);\r\n.army().SetCommand(\"enter\", tel); //the army enters\r\n" + approach +
		"tel.settlement.AddUnit(this);\r\nbReady = true;\r\n//if (.army()[i].command == \"enter\")\r\nif (!.army()[i].AsUnit.InHolder)\r\n"
		".army().SetCommand(\"enter\", tel);\r\nSleep(500);\r\ntel.destination.settlement.AddUnit(this);\r\n"
		"for(i = 0; i < .army().count; i += 1)\r\ntel.destination.settlement.AddUnit(.army()[i].AsUnit);\r\n" + solo;
	std::vector<std::string> errors;
	PatchPolicy versioned;
	versioned.versionedBuiltin = true;
	CHECK(PatchScriptText(data, fix->text, errors, &versioned));
	CHECK(errors.empty());
	CHECK(data.find("if (soldier.command == \"enter\") continue;") < data.find("soldier.SetCommand("));
	const size_t arrived = data.find("if (!atEntrance.Contains(soldier))");
	const size_t copy = data.find("convoy.AddList(.army())");
	const size_t enter = data.find("tel.settlement.AddUnit(this)");
	const size_t exit = data.find("tel.destination.settlement.AddUnit(this)");
	const size_t troops = data.find("tel.destination.settlement.AddUnit(convoy[i].AsUnit)");
	CHECK(arrived < copy && copy < enter && enter < exit && exit < troops && troops != std::string::npos);
	CHECK(data.find("Sleep(", copy) == std::string::npos);
	CHECK_EQ(data.substr(data.size() - solo.size()), solo);
}

void UsesTheRoomRuleForOriginalAttachment()
{
	const BuiltinText *fix = Find("data/subai/unit_attach.vs");
	CHECK(fix && fix->gameFileSha256);
	if (!fix || !fix->gameFileSha256) return;
	CHECK_EQ(std::string(fix->gameFileSha256), "13383873d42866d0c39abb514b792309e4d5f4ceef295bd503935bab0ec61982");

	std::string source = "if (!hero.IsAlive()) return;\r\n", expected = source;
	for (int i = 0; i < 8; ++i) {
		const std::string restriction = " && unitRestriction" + std::to_string(i) + ") return;\r\n";
		source += "if (EnvReadInt(\"modo\") == 1 && IsMultiplayer()" + restriction;
		expected += "if (EnvReadInt(\"IR_RoomAttachmentLocked\") == 1" + restriction;
	}
	source += "if (IsMultiplayer()) OtherCommand();\r\n";
	expected += "if (IsMultiplayer()) OtherCommand();\r\n";

	std::string data = source;
	std::vector<std::string> errors;
	CHECK(!PatchScriptText(data, fix->text, errors));
	CHECK(!errors.empty());
	CHECK_EQ(data, source);
	errors.clear();
	PatchPolicy versioned;
	versioned.versionedBuiltin = true;
	CHECK(PatchScriptText(data, fix->text, errors, &versioned));
	CHECK(errors.empty());
	CHECK_EQ(data, expected);
}

void FixesPathOfTheDeadInCommunityMod12()
{
	const BuiltinText *fix = Find("data/subai/unit_on_kill.vs");
	CHECK(fix && fix->gameFileSha256);
	if (!fix || !fix->gameFileSha256) return;
	CHECK_EQ(std::string(fix->gameFileSha256), "f9568fb8ef2f21dbd79878827c8945cccde9b52fa2e4c344fb9e9a1654151074");
	const std::string firstTier = "EnvReadString(.player, \"Path of the dead I\") == \"researched\"";
	const std::string higherTiers = "\tif (eligibleForThird) u.SetLevel(12);\n\telse if (eligibleForSecond) u.SetLevel(8);\n";
	std::string data = "if (" + firstTier + ") {\n" + higherTiers + "\telse if(level < 4)\n\t\tu.SetLevel(4);\n}\n";
	std::vector<std::string> errors;
	CHECK(PatchScriptText(data, fix->text, errors));
	CHECK(errors.empty());
	const std::string expected = "if (u.inherentlevel < 12) {\n" + higherTiers +
		"\telse if(level < 4 && " + firstTier + ")\n\t\tu.SetLevel(4);\n}\n";
	CHECK(data.find(expected) != std::string::npos);
	CHECK(data.find(firstTier) == data.rfind(firstTier));
}

void HonorsFandTrainingInCapturedArenas()
{
	const BuiltinText *arena = Find("data/subai/arena_behavior.vs");
	const BuiltinText *finish = Find("data/subai/onfinish_research.vs");
	CHECK(arena && arena->gameFileSha256 && finish && finish->gameFileSha256);
	if (!arena || !arena->gameFileSha256 || !finish || !finish->gameFileSha256) return;
	CHECK_EQ(std::string(arena->gameFileSha256), "2beedbd677309454d1915cc385dc7958d3873fb2e8ce03bf1def130ef2917ac2");
	CHECK_EQ(std::string(finish->gameFileSha256), "38bd73fbc606f19a77abbbe860899d6089bb29d6edcc923baa334bda137dfca0");
	const std::string local = "level = EnvReadInt(.settlement, \"levels/\" + class);";
	const std::string train = "newunit.SetLevel(level);";
	std::string recruitment = local + "\n" + train + "\n";
	std::vector<std::string> errors;
	CHECK(PatchScriptText(recruitment, arena->text, errors));
	CHECK(errors.empty());
	CHECK(recruitment.find(local) == 0);
	const size_t unit = recruitment.find("if (class == \"GTridentWarrior\") {");
	CHECK(unit != std::string::npos);
	for (int tier = 1; tier <= 3; ++tier) {
		const std::string level = std::to_string(6 + tier * 6);
		const std::string check = "level < " + level + " && EnvReadString(.player, \"TridentWarrierExp" +
			std::to_string(tier) + "\") == \"researched\") level = " + level + ";";
		const size_t at = recruitment.find(check);
		CHECK(unit < at && at < recruitment.find(train));
	}
	const std::string write = "EnvWriteString(.settlement, name, value);";
	std::string result = write + "\n";
	CHECK(PatchScriptText(result, finish->text, errors));
	CHECK(errors.empty());
	CHECK_EQ(result, "\t\tif (name == \"levels/GTridentWarrior\" && EnvReadInt(.settlement, name) > Str2Int(value)) continue;\n" + write + "\n");
}

void KeepsTheActiveGamesResearchMenu()
{
	for (const char *path : {"data/subai/antic.vs", "data/subai/verify_research.vs", "data/subai/research.vs", "data/commands/arena.xml"}) {
		CHECK(Find(path) == nullptr);
	}
}

void KeepsAGladiatorAliveInTheArena()
{
	const BuiltinText *fix = Find("data/ai helpers/i1 guard area.vs");
	CHECK(fix && fix->gameFileSha256);
	if (!fix || !fix->gameFileSha256) return;
	CHECK_EQ(std::string(fix->gameFileSha256), "f940f9b3451ad779324e58dc59c7fce0457824b9be23a7c3215f6cc8d0862157");
	const std::string loop = "    n -= 1;\r\n", sleeps = "    if(ol.count/6 != 0)\r\n      if((i%(ol.count/6)) == 0)\r\n";
	std::string data = "int state;\r\nint Attacker, retreat_timeout;\r\n" + loop + sleeps;
	std::vector<std::string> errors;
	PatchPolicy versioned;
	versioned.versionedBuiltin = true;
	CHECK(PatchScriptText(data, fix->text, errors, &versioned));
	CHECK(errors.empty());
	CHECK(data.find("ObjList modGladiators;") < data.find("int Attacker, retreat_timeout;"));
	const size_t only = data.find("if (GroupName == \"M10_Q_DreadWolves\") {");
	CHECK(data.find(loop) < only && only < data.find("modGladiators[modIndex].Heal(1000)"));
	CHECK_EQ(data.substr(data.size() - sleeps.size()), sleeps);
}

void KeepsTheMenuOfAPack()
{
	const BuiltinText *menu = Find("menuini/mainmenu.ini");
	CHECK(menu != nullptr);
	if (!menu) return;
	std::string data = "[MainMenu Objects]\nCaption\nUpdateBtn\nVersion\n\n[UpdateBtn]\nTemplate = %TmplIni%, ImgButton200\nText = News\nId = 0x1041\n\n"
					   "[Version]\nText = Some Mod 1.0\nId = 0x1022\n";
	std::vector<std::string> errors;
	CHECK(PatchIniText(data, menu->text, errors));
	CHECK(errors.empty());
	CHECK(data.find("Text = Additional content") != std::string::npos);
	CHECK(data.find("Text = News") == std::string::npos);
	CHECK(data.find("Text = Some Mod 1.0") != std::string::npos);
	CHECK(data.find("Caption\nUpdateBtn\nVersion") != std::string::npos);
}

}

int main()
{
	AppliesAnywhere();
	FixesOnlyTheGameGaulTactic();
	GathersEachArmyBeforeMovingItsHero();
	UsesTheRoomRuleForOriginalAttachment();
	FixesPathOfTheDeadInCommunityMod12();
	HonorsFandTrainingInCapturedArenas();
	KeepsTheActiveGamesResearchMenu();
	AddsThePingNotifications();
	AwardsWarriorTalesToASurvivingAlly();
	KeepsAGladiatorAliveInTheArena();
	KeepsTheMenuOfAPack();
	return test::Summary("builtin");
}
