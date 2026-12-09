// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/theme.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cwchar>
#include <mutex>
#include <string>
#include <vector>

#include "core/config.h"
#include "core/log.h"
#include "mods/mods.h"
#include "mods/themes.h"
#include "ui/uikit.h"

namespace ui {
namespace theme {
namespace {

using mods_impl::kThemeBackdrops;
using mods_impl::kThemeFile;
using mods_impl::kThemeFileMax;
using mods_impl::kThemeImageMax;
using mods_impl::kThemeIsotype;
using mods_impl::kThemeLogo;
using mods_impl::kThemeScrolls;

const DWORD kRecheckMs = 1000;

// What is in use. Written by Apply (the render thread) under the lock; read by any thread under it.
struct Applied {
	std::string key, name;
	std::wstring logo, isotype, backdrop, scroll;
	// theme.json "scroll": the speed of the strip (core/scroll.h); the strip itself is `scroll`, empty when the theme asks for none or has no file for it.
	double scrollSpeed = 0;
	// theme.json "scroll"."rect": where in the backdrop picture the strip moves (core/scroll.h Rect); the whole window when not set.
	bool hasScrollRect = false;
	scroll::Rect scrollRect;
	// The theme's red (0xRRGGBB): its accent, or the `red` it names. Not set when the theme leaves the brand red.
	bool hasAccent = false;
	uint32_t accent = 0;
	// The font files loaded for this process, taken out again when the look changes.
	std::vector<std::wstring> fontFiles;
	uint64_t listSerial = 0;
};

std::mutex g_lock;
Applied g_applied;
// The choice, and whether Apply has taken it. The first Apply reads it from the settings.
std::string g_chosen;
bool g_chosenSet = false;
std::atomic<bool> g_dirty{true};
std::atomic<unsigned> g_serial{0};
// Only the render thread.
DWORD g_checkedAt = 0;
std::string g_reported;

std::wstring Wide(const std::string &s)
{
	return W(s);
}

bool FileOk(const std::wstring &path, uint64_t cap)
{
	WIN32_FILE_ATTRIBUTE_DATA info = {};
	if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info) || (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return false;
	return ((static_cast<uint64_t>(info.nFileSizeHigh) << 32) | info.nFileSizeLow) <= cap;
}

bool Exists(const std::wstring &path)
{
	const DWORD a = GetFileAttributesW(path.c_str());
	return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

std::string ReadText(const std::wstring &path, size_t cap)
{
	std::string text;
	HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
	if (h == INVALID_HANDLE_VALUE) return text;
	LARGE_INTEGER size = {};
	if (GetFileSizeEx(h, &size) && size.QuadPart > 0 && static_cast<uint64_t>(size.QuadPart) <= cap) {
		text.resize(static_cast<size_t>(size.QuadPart));
		DWORD got = 0;
		if (!ReadFile(h, &text[0], static_cast<DWORD>(text.size()), &got, nullptr)) got = 0;
		text.resize(got);
	}
	CloseHandle(h);
	return text;
}

// Strings the typeface names point at are never freed: a painter on another thread may still hold the pointer.
const wchar_t *KeepName(const std::string &family)
{
	return (new std::wstring(Wide(family)))->c_str();
}

void TakeOutFonts(std::vector<std::wstring> &files)
{
	for (const std::wstring &f : files) RemoveFontResourceExW(f.c_str(), FR_PRIVATE, nullptr);
	files.clear();
}

struct Loaded {
	Applied applied;
	std::wstring dir;
	std::vector<std::pair<std::string, uint32_t>> colors;
	mods_impl::ThemeFonts fonts;
};

// Reads the theme's folder. Whatever is wrong in it is logged and left as the default look; nothing here can fail the screen.
Loaded Load(const ModsThemeEntry &e)
{
	Loaded out;
	out.applied.key = e.key;
	out.applied.name = e.theme.name;
	out.dir = Wide(e.dir) + L"\\";
	const std::wstring file = out.dir + Wide(kThemeFile);
	bool wantsScroll = false;
	if (Exists(file)) {
		const std::string text = ReadText(file, kThemeFileMax);
		const mods_impl::ThemeSpec spec = mods_impl::ThemeParse(text);
		if (!spec.readable) LogW("ui", "theme %s: %s is empty, over %u KB or not a JSON object; the colours stay the default", e.key.c_str(), kThemeFile, static_cast<unsigned>(kThemeFileMax / 1024));
		for (const std::string &w : spec.warnings) LogW("ui", "theme %s: %s: %s", e.key.c_str(), kThemeFile, w.c_str());
		out.colors = spec.colors;
		out.fonts = spec.fonts;
		wantsScroll = spec.hasScroll;
		out.applied.scrollSpeed = spec.scrollSpeed;
		out.applied.hasScrollRect = spec.hasScrollRect;
		out.applied.scrollRect = spec.scrollRect;
		for (const auto &c : spec.colors) {
			if (c.first == "red") {
				out.applied.hasAccent = true;
				out.applied.accent = c.second;
			}
		}
	}
	auto picture = [&](const char *name, std::wstring &into) {
		const std::wstring path = out.dir + Wide(name);
		if (!Exists(path)) return false;
		if (!FileOk(path, kThemeImageMax)) {
			LogW("ui", "theme %s: %s is over %u MB; the default is used", e.key.c_str(), name, static_cast<unsigned>(kThemeImageMax >> 20));
			return false;
		}
		into = path;
		return true;
	};
	picture(kThemeLogo, out.applied.logo);
	picture(kThemeIsotype, out.applied.isotype);
	for (const char *name : kThemeBackdrops) {
		if (picture(name, out.applied.backdrop)) break;
	}
	// The strip is read only when theme.json asks for it ("scroll"): a picture that happens to be in the folder does not start moving.
	if (wantsScroll) {
		for (const char *name : kThemeScrolls) {
			if (picture(name, out.applied.scroll)) break;
		}
		if (out.applied.scroll.empty()) LogW("ui", "theme %s: theme.json has \"scroll\" but the folder has no %s or %s of up to %u MB; the backdrop is used", e.key.c_str(), kThemeScrolls[0], kThemeScrolls[1], static_cast<unsigned>(kThemeImageMax >> 20));
	}
	return out;
}

// Loads the font files of a theme for this process. All or none: a theme whose typefaces do not all load keeps the default ones.
bool LoadFontFiles(const Loaded &l, std::vector<std::wstring> &loadedFiles)
{
	for (const std::string &rel : l.fonts.files) {
		std::wstring path = l.dir + Wide(rel);
		std::replace(path.begin(), path.end(), L'/', L'\\');
		if (!FileOk(path, kThemeImageMax) || AddFontResourceExW(path.c_str(), FR_PRIVATE, nullptr) == 0) {
			LogW("ui", "theme %s: the typeface file %s is missing or is not a font; the default typefaces are used", l.applied.key.c_str(), rel.c_str());
			TakeOutFonts(loadedFiles);
			return false;
		}
		loadedFiles.push_back(path);
	}
	return true;
}

// Puts a loaded theme in use, or the default look (loaded == nullptr). The render thread, between frames: the new values are worked out first and then
// stored one by one, so a reader never sees the default in between.
void Install(const Loaded *loaded)
{
	Applied old;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		old = g_applied;
	}
	Applied now;
	const std::vector<pal::Token> &tokens = pal::Tokens();
	std::vector<COLORREF> colors;
	for (const pal::Token &t : tokens) colors.push_back(t.fallback);
	const wchar_t *body = L"Archivo", *ui = L"Archivo", *uiStrong = L"Archivo SemiBold", *display = L"League Gothic";
	int uiStrongWeight = FW_NORMAL;
	if (loaded) {
		now = loaded->applied;
		for (const auto &c : loaded->colors) {
			for (size_t i = 0; i < tokens.size(); i++) {
				// A COLORREF is 0x00BBGGRR; the theme says 0xRRGGBB.
				if (c.first == tokens[i].name) colors[i] = RGB((c.second >> 16) & 0xff, (c.second >> 8) & 0xff, c.second & 0xff);
			}
		}
		const mods_impl::ThemeFonts &f = loaded->fonts;
		const bool wantsFonts = !(f.body.empty() && f.ui.empty() && f.uiStrong.empty() && f.display.empty());
		if (wantsFonts && LoadFontFiles(*loaded, now.fontFiles)) {
			if (!f.body.empty()) body = KeepName(f.body);
			if (!f.ui.empty()) {
				ui = KeepName(f.ui);
				// Only a UI family: the strong text is that family, semibold, as the default's is a family of its own.
				if (f.uiStrong.empty()) {
					uiStrong = ui;
					uiStrongWeight = FW_SEMIBOLD;
				}
			}
			if (!f.uiStrong.empty()) uiStrong = KeepName(f.uiStrong);
			if (!f.display.empty()) display = KeepName(f.display);
		}
	}
	const bool fontsChanged = wcscmp(body, pal::kFontBody) || wcscmp(ui, pal::kFontUi) || wcscmp(uiStrong, pal::kFontUiStrong) ||
		wcscmp(display, pal::kFontDisplay) || uiStrongWeight != pal::kFontUiStrongWeight;
	for (size_t i = 0; i < tokens.size(); i++) *tokens[i].value = colors[i];
	pal::kFontBody = body;
	pal::kFontUi = ui;
	pal::kFontUiStrong = uiStrong;
	pal::kFontDisplay = display;
	pal::kFontUiStrongWeight = uiStrongWeight;
	if (fontsChanged) FontsChanged();
	// The old theme's font files go after the painters have the new names: their fonts already made are kept (FontsChanged), and Windows keeps a file a font
	// still uses.
	TakeOutFonts(old.fontFiles);
	{
		std::lock_guard<std::mutex> lock(g_lock);
		g_applied = now;
	}
	g_serial++;
}

}

std::vector<Option> Options()
{
	std::vector<Option> out;
	const std::vector<ModsThemeEntry> entries = ModsThemes();
	for (const ModsThemeEntry &e : entries) {
		Option o;
		o.key = e.key;
		o.label = e.theme.name;
		o.pack = e.modName;
		o.description = e.theme.description;
		const bool twice = std::count_if(entries.begin(), entries.end(), [&](const ModsThemeEntry &x) { return x.theme.name == e.theme.name; }) > 1;
		if (twice) o.label += " (" + e.modName + ")";
		out.push_back(o);
	}
	return out;
}

void Choose(const std::string &key)
{
	{
		std::lock_guard<std::mutex> lock(g_lock);
		g_chosen = key;
		g_chosenSet = true;
	}
	g_dirty = true;
}

void Apply()
{
	const DWORD now = GetTickCount();
	if (!g_dirty.exchange(false) && now - g_checkedAt < kRecheckMs) return;
	g_checkedAt = now;
	std::string wanted;
	uint64_t listSerial = ModsListSerial();
	std::string active;
	uint64_t appliedSerial = 0;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_chosenSet) {
			g_chosen = GetConfig().theme;
			g_chosenSet = true;
		}
		wanted = g_chosen;
		active = g_applied.key;
		appliedSerial = g_applied.listSerial;
	}
	const ModsThemeEntry *found = nullptr;
	std::vector<ModsThemeEntry> entries;
	if (!wanted.empty()) {
		entries = ModsThemes();
		for (const ModsThemeEntry &e : entries) {
			if (e.key == wanted) found = &e;
		}
		if (!found && g_reported != wanted) {
			LogI("ui", "theme %s is not loaded (its package is not in the mounted profile, or has no such theme): the default look is used", wanted.c_str());
			g_reported = wanted;
		}
	}
	const std::string target = found ? found->key : std::string();
	// The same theme from the same list of packages: nothing to do. A package that was rescanned (an update) is read again.
	if (target == active && (target.empty() || appliedSerial == listSerial)) return;
	if (found) {
		const Loaded loaded = Load(*found);
		Install(&loaded);
		LogI("ui", "theme: %s (%s)", found->key.c_str(), found->theme.name.c_str());
		g_reported.clear();
	}
	else {
		Install(nullptr);
		if (!active.empty()) LogI("ui", "theme: the default look");
	}
	std::lock_guard<std::mutex> lock(g_lock);
	g_applied.listSerial = listSerial;
}

std::string Active()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_applied.key;
}

std::string Name()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_applied.name;
}

unsigned Serial()
{
	return g_serial.load();
}

bool Accent(uint32_t &rgb)
{
	std::lock_guard<std::mutex> lock(g_lock);
	rgb = g_applied.accent;
	return g_applied.hasAccent;
}

std::wstring LogoFile()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_applied.logo;
}

std::wstring IsotypeFile()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_applied.isotype;
}

std::wstring BackdropFile()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_applied.backdrop;
}

std::wstring ScrollFile(double &speed)
{
	std::lock_guard<std::mutex> lock(g_lock);
	speed = g_applied.scrollSpeed;
	return g_applied.scroll;
}

bool ScrollRect(scroll::Rect &rect)
{
	std::lock_guard<std::mutex> lock(g_lock);
	rect = g_applied.scrollRect;
	return g_applied.hasScrollRect && !g_applied.scroll.empty();
}

}
}
