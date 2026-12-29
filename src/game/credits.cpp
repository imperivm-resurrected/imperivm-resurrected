// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/credits.h"

#include <windows.h>

#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "addr/ui.h"
#include "core/log.h"
#include "game/civs.h"
#include "game/creditspack.h"
#include "game/gamehook.h"
#include "i18n/tr.h"
#include "mods/mods.h"
#include "mods/vfs.h"

namespace {

// menuini/CreditsMenu.ini: the Close button.
const int kIdBack = 0x1001;
const unsigned kMsgButtonClick = 0x12345604;
// CVXUICreditsMenu: +0x64 PixPerSec, +0x6c the scrolling text (null when InitCredits failed), +0x70 1 while its scrolling is paused.
const int kDlgSpeed = 0x64, kDlgText = 0x6c, kDlgPaused = 0x70;
const int kDefaultSpeed = 100, kMinSpeed = 20, kMaxSpeed = 400;

typedef void(__fastcall *OnShow_t)(void *dlg);
typedef void *(__fastcall *DeletingDtor_t)(void *self, void *edx, unsigned flags);
typedef void *(__fastcall *GetChild_t)(void *dlg, void *edx, int id, const char *cls);
typedef void(__fastcall *SendNotify_t)(void *ctrl, void *edx, int target, unsigned msg, int id, int value, int extra);

std::atomic<void *> g_dialog{nullptr};
OnShow_t g_origOnShow = nullptr;
DeletingDtor_t g_origDtor = nullptr;

void __fastcall HookOnShow(void *dlg)
{
	g_origOnShow(dlg);
	char *d = static_cast<char *>(dlg);
	// Without its text the game goes back to the main menu by itself.
	if (!*reinterpret_cast<void **>(d + kDlgText)) {
		LogW("ui", "the game's credits screen has no text");
		return;
	}
	// As a click on its text does: the mod's screen covers it, and a still menu does not repaint under it.
	*reinterpret_cast<int *>(d + kDlgPaused) = 1;
	if (g_dialog.exchange(dlg) != dlg) LogI("ui", "the credits screen opens");
}

// CVXUIMenu's deleting destructor, which the credits screen shares with the other menus.
void *__fastcall HookDeletingDtor(void *self, void *edx, unsigned flags)
{
	void *expected = self;
	g_dialog.compare_exchange_strong(expected, nullptr);
	return g_origDtor(self, edx, flags);
}

// Everything the packages add together: past this the rest is left out, so that many packages cannot make the screen heavy.
const size_t kPacksTotalMax = 2 * 1024 * 1024;

// The text of the credits/ file of a package's folder that suits the language (CreditsPackPick); empty when there is none or it cannot be used.
std::string ReadPackCredits(const std::string &dir, const std::string &pack, const std::string &language)
{
	std::vector<std::string> names;
	std::vector<DWORD> sizes;
	WIN32_FIND_DATAA fd;
	HANDLE h = FindFirstFileA((dir + "\\credits\\*.txt").c_str(), &fd);
	if (h == INVALID_HANDLE_VALUE) return "";
	do {
		if (fd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) continue;
		names.push_back(fd.cFileName);
		sizes.push_back(fd.nFileSizeHigh ? MAXDWORD : fd.nFileSizeLow);
	} while (FindNextFileA(h, &fd));
	FindClose(h);
	const int at = CreditsPackPick(names, language);
	if (at < 0) return "";
	if (sizes[at] > kCreditsPackMax) {
		LogW("ui", "credits: %s's credits/%s is %lu bytes, over the limit of %u; skipped", pack.c_str(), names[at].c_str(), static_cast<unsigned long>(sizes[at]),
			static_cast<unsigned>(kCreditsPackMax));
		return "";
	}
	std::ifstream in(dir + "\\credits\\" + names[at], std::ios::binary);
	std::ostringstream all;
	all << in.rdbuf();
	const std::string text = CreditsPackClean(all.str());
	if (text.empty()) LogW("ui", "credits: %s's credits/%s is empty or not UTF-8; skipped", pack.c_str(), names[at].c_str());
	return text;
}

bool HookAt(uintptr_t at, void *detour, void **orig, const char *what)
{
	if (HookFunction(at, detour, orig)) return true;
	LogE("ui", "could not hook %s", what);
	return false;
}

}

void *CreditsDialogOpen()
{
	return g_dialog;
}

int CreditsDialogSpeed()
{
	void *dlg = g_dialog;
	const int speed = dlg ? *reinterpret_cast<int *>(static_cast<char *>(dlg) + kDlgSpeed) : 0;
	return speed >= kMinSpeed && speed <= kMaxSpeed ? speed : kDefaultSpeed;
}

bool CreditsGameText(std::string &out)
{
	const bool ok = VfsReadUnpatched("currentlang/credits.txt", out);
	if (!ok) LogW("ui", "could not read the game's credits text");
	return ok;
}

CreditsDoc CreditsPackSections()
{
	CreditsDoc doc;
	const std::string &language = ModsLanguage();
	const std::vector<Civ> civs = CivsList();
	std::set<std::string> done;
	size_t total = 0;
	for (const std::string &dir : ModsMountedDirs()) {
		// The package's own folder, once: a ruleset's folder has no credits of its own.
		if (ModsDirVfsName(dir).find('/') != std::string::npos) continue;
		const std::string pack = ModsPackFolder(dir);
		std::string key = pack;
		for (char &c : key) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
		if (!done.insert(key).second) continue;
		ModInfo info;
		const bool known = ModsFind(pack, info);
		CreditsPackSource src;
		src.name = known && !info.name.empty() ? info.name : pack;
		if (known) {
			src.version = info.version;
			src.authors = info.authors;
		}
		for (const Civ &c : civs) src.civs = src.civs || _stricmp(c.modFolder.c_str(), pack.c_str()) == 0;
		src.text = ReadPackCredits(dir, pack, language);
		if (!CreditsPackWanted(src)) continue;
		if (total + src.text.size() > kPacksTotalMax) {
			LogW("ui", "credits: the text of %s would pass the %u bytes the packages may add in all; left out", pack.c_str(), static_cast<unsigned>(kPacksTotalMax));
			src.text.clear();
		}
		total += src.text.size();
		CreditsPackAppend(doc, src, Tr("Version ") + src.version, Tr("Created by"));
	}
	return doc;
}

bool CreditsDialogClose()
{
	void *dlg = g_dialog;
	if (!dlg) return false;
	void **vt = *reinterpret_cast<void ***>(dlg);
	char *button = static_cast<char *>(reinterpret_cast<GetChild_t>(vt[0x7c / 4])(dlg, nullptr, kIdBack, *reinterpret_cast<const char **>(addr::kClassNameCUIButton)));
	if (!button) {
		LogW("ui", "the credits screen has no Close button");
		return false;
	}
	reinterpret_cast<SendNotify_t>((*reinterpret_cast<void ***>(button))[0x6c / 4])(button, nullptr, *reinterpret_cast<int *>(button + 0x34), kMsgButtonClick,
		*reinterpret_cast<int *>(button + 0x30), *reinterpret_cast<short *>(button + 0x7e), 0);
	LogI("ui", "the credits screen closes");
	return true;
}

void InstallCreditsHooks(bool knownExe)
{
	if (!knownExe) return;
	// The destructor first: without it the mod's screen would not know when to go.
	const bool ok = HookAt(addr::kMenuDeletingDtor, reinterpret_cast<void *>(&HookDeletingDtor), reinterpret_cast<void **>(&g_origDtor), "CVXUIMenu deleting destructor") &&
		HookAt(addr::kCreditsOnShow, reinterpret_cast<void *>(&HookOnShow), reinterpret_cast<void **>(&g_origOnShow), "CVXUICreditsMenu::OnShow");
	LogAt(ok ? kLogInfo : kLogError, "ui", "credits screen %s", ok ? "connected to the mod's" : "not connected");
}
