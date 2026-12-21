// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <set>
#include <string>
#include <map>

#include "mods/vfs.h"
#include "mods/vfsstats.h"
#include "MinHook.h"
#include "hooks/hookcount.h"
#include "hooks/builtinfixes.h"
#include "hooks/displaymode.h"
#include "core/config.h"
#include "core/imagefit.h"
#include "core/uiport.h"
#include "core/sha256.h"
#include "mods/lang.h"
#include "mods/layerdiag.h"
#include "mods/menuart.h"
#include "core/log.h"
#include "mods/mods.h"
#include "mods/modvars.h"
#include "hooks/gamefiles.h"
#include "hooks/gamestate.h"
#include "hooks/tweaks.h"
#include "mods/pak.h"
#include "mods/patch.h"
#include "mods/savelib.h"
#include "addr/engine.h"
#include "core/modcredits.h"

namespace {
typedef void *(__cdecl *VfsOpen_t)(const char *path, unsigned mode, void *err);
VfsOpen_t g_origOpen = nullptr;

typedef const char *(__fastcall *CFileRead_t)(void *self, void *edx, void *buf, unsigned len, unsigned *read);
typedef void(__fastcall *CFileDelete_t)(void *self, void *edx, int flags);

std::string g_gameDir;
// Read once at start, so that one session never serves both kinds of file.
bool g_overrides = true;
std::mutex g_lock;
std::set<std::string> g_dumped;
std::set<std::string> g_reportedOverrides;
std::set<std::string> g_missingSounds;

std::string Normalize(const char *path)
{
	std::string s(path);
	std::replace(s.begin(), s.end(), '\\', '/');
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
	while (!s.empty() && s[0] == '/') {
		s.erase(0, 1);
	}
	return s;
}

std::string DiskPath(const std::string &folder, const std::string &rel)
{
	std::string p = g_gameDir + "\\" + folder + "\\" + rel;
	std::replace(p.begin(), p.end(), '/', '\\');
	return p;
}

bool DiskFileExists(const std::string &p)
{
	DWORD a = GetFileAttributesA(p.c_str());
	return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

void MakeDirsFor(const std::string &file)
{
	for (size_t i = g_gameDir.size() + 1; i < file.size(); i++) {
		if (file[i] == '\\') {
			CreateDirectoryA(file.substr(0, i).c_str(), nullptr);
		}
	}
}

// The 32-bit Steam game can write this cache through VirtualStore. Renaming a staging path in
// Program Files can miss the redirected file, so validate the completed BMP before reusing it.
bool CachedBmpExists(const std::string &path)
{
	FILE *file = nullptr;
	if (fopen_s(&file, path.c_str(), "rb") != 0 || !file) return false;
	unsigned char magic[2];
	unsigned size = 0;
	const bool ok = fread(magic, 1, sizeof(magic), file) == sizeof(magic) && magic[0] == 'B' && magic[1] == 'M' &&
		fread(&size, sizeof(size), 1, file) == 1 && fseek(file, 0, SEEK_END) == 0 && size == static_cast<unsigned>(ftell(file)) && size >= 54;
	fclose(file);
	return ok;
}

bool WriteCachedBmp(const std::string &path, const std::vector<unsigned char> &bmp)
{
	MakeDirsFor(path);
	FILE *file = nullptr;
	if (fopen_s(&file, path.c_str(), "wb") != 0 || !file) return false;
	const bool written = fwrite(bmp.data(), 1, bmp.size(), file) == bmp.size();
	return fclose(file) == 0 && written;
}

bool ShouldDump(const std::string &rel)
{
	const std::string &list = GetConfig().dumpFiles;
	if (list.empty()) {
		return false;
	}
	if (list == "*") {
		return true;
	}
	size_t start = 0;
	while (start <= list.size()) {
		size_t end = list.find(',', start);
		std::string item = Normalize(list.substr(start, end == std::string::npos ? std::string::npos : end - start).c_str());
		item.erase(0, item.find_first_not_of(' '));
		if (!item.empty() && item == rel) {
			return true;
		}
		if (end == std::string::npos) {
			break;
		}
		start = end + 1;
	}
	return false;
}

void DumpAndClose(void *file, const std::string &rel)
{
	void **vtable = *reinterpret_cast<void ***>(file);
	auto read = reinterpret_cast<CFileRead_t>(vtable[0xc / 4]);
	auto destroy = reinterpret_cast<CFileDelete_t>(vtable[0x8 / 4]);

	std::vector<char> data;
	char buf[16384];
	for (;;) {
		unsigned got = 0;
		const char *err = read(file, nullptr, buf, sizeof(buf), &got);
		if (got) {
			data.insert(data.end(), buf, buf + got);
		}
		if (err || got == 0) {
			break;
		}
	}
	destroy(file, nullptr, 1);

	std::string out = DiskPath("mod-dump", rel);
	MakeDirsFor(out);
	FILE *f = nullptr;
	if (fopen_s(&f, out.c_str(), "wb") == 0 && f) {
		fwrite(data.data(), 1, data.size(), f);
		fclose(f);
		LogD("vfs", "dump %s (%u bytes) -> mod-dump\\", rel.c_str(), static_cast<unsigned>(data.size()));
	}
}

typedef std::map<std::string, std::vector<std::string>> VoiceFiles;
std::map<std::string, VoiceFiles> g_voiceDirs;
bool g_voiceIndexLoaded = false;
std::map<std::string, std::vector<std::string>> g_voiceUsable;

bool IsSoundName(const std::string &n)
{
	return n.size() > 4 && (n.compare(n.size() - 4, 4, ".wav") == 0 || n.compare(n.size() - 4, 4, ".ogg") == 0);
}

void AddVoice(const std::string &name)
{
	const std::string prefix = "currentlang/voices/";
	std::string unitAndFile;
	if (name.compare(0, prefix.size(), prefix) == 0) {
		unitAndFile = name.substr(prefix.size());
	}
	else {
		unitAndFile = name;
	}
	size_t slash = unitAndFile.find('/');
	if (!IsSoundName(name) || slash == std::string::npos || slash != unitAndFile.rfind('/')) {
		return;
	}
	auto &paths = g_voiceDirs[unitAndFile.substr(0, slash)][unitAndFile.substr(slash + 1)];
	for (const std::string &p : {prefix + unitAndFile, "currentlang/" + unitAndFile, unitAndFile}) {
		if (std::find(paths.begin(), paths.end(), p) == paths.end()) {
			paths.push_back(p);
		}
	}
}

void LoadPackIndex(const std::string &pak)
{
	std::vector<PakEntry> entries;
	ReadPakIndex(pak, entries);
	for (const PakEntry &e : entries) {
		AddVoice(Normalize(e.name.c_str()));
	}
	LogD("audio", "voices: index of %s (%u entries)", pak.c_str() + g_gameDir.size() + 1, static_cast<unsigned>(entries.size()));
}

void LoadPackIndexDir(const std::string &dir)
{
	WIN32_FIND_DATAA fd;
	HANDLE h = FindFirstFileA((dir + "\\*.pak").c_str(), &fd);
	if (h == INVALID_HANDLE_VALUE) {
		return;
	}
	do {
		LoadPackIndex(dir + "\\" + fd.cFileName);
	} while (FindNextFileA(h, &fd));
	FindClose(h);
}

void LoadVoiceIndex()
{
	if (g_voiceIndexLoaded) {
		return;
	}
	g_voiceIndexLoaded = true;
	for (const std::string &dir : ModsMountedLocalDirs()) {
		LoadPackIndexDir(dir);
	}
	LoadPackIndexDir(g_gameDir + "\\local");
}

size_t EditDistance(const std::string &a, const std::string &b)
{
	std::vector<size_t> row(b.size() + 1);
	for (size_t j = 0; j <= b.size(); j++) {
		row[j] = j;
	}
	for (size_t i = 1; i <= a.size(); i++) {
		size_t diag = row[0];
		row[0] = i;
		for (size_t j = 1; j <= b.size(); j++) {
			size_t up = row[j];
			row[j] = (std::min)({row[j] + 1, row[j - 1] + 1, diag + (a[i - 1] != b[j - 1] ? 1u : 0u)});
			diag = up;
		}
	}
	return row[b.size()];
}

std::vector<std::string> ResolveMissingVoice(const std::string &rel, unsigned mode, void *err)
{
	const std::string prefix = "currentlang/voices/";
	if (rel.compare(0, prefix.size(), prefix) != 0) {
		return {};
	}
	size_t slash = rel.find('/', prefix.size());
	if (slash == std::string::npos) {
		return {};
	}
	const std::string unit = rel.substr(prefix.size(), slash - prefix.size());
	const std::string reqFile = rel.substr(slash + 1);
	const int n = atoi(rel.c_str() + slash + 1);
	std::vector<std::string> first;
	if (ModsLanguage() == "english" || LangFallback() == "english") first.push_back(unit + "/" + reqFile);

	LoadVoiceIndex();
	auto it = g_voiceDirs.find(unit);
	if (it == g_voiceDirs.end()) {
		size_t best = 3;
		for (auto d = g_voiceDirs.begin(); d != g_voiceDirs.end(); ++d) {
			size_t dist = EditDistance(unit, d->first);
			if (dist < best) {
				best = dist;
				it = d;
			}
		}
	}
	if (it == g_voiceDirs.end() || it->second.empty()) {
		return first;
	}
	auto usable = g_voiceUsable.find(it->first);
	if (usable == g_voiceUsable.end()) {
		std::vector<std::string> ok;
		std::vector<std::vector<std::string>> numericOnly;
		for (const auto &file : it->second) {
			bool numeric = file.first.size() > 4;
			for (size_t k = 0; k + 4 < file.first.size(); k++) numeric = numeric && isdigit(static_cast<unsigned char>(file.first[k]));
			if (numeric) {
				numericOnly.push_back(file.second);
				continue;
			}
			for (const std::string &p : file.second) {
				if (void *f = g_origOpen(p.c_str(), mode, err)) {
					auto destroy = reinterpret_cast<CFileDelete_t>((*reinterpret_cast<void ***>(f))[0x8 / 4]);
					destroy(f, nullptr, 1);
					ok.push_back(p);
					break;
				}
			}
		}
		if (ok.empty()) {
			for (const auto &paths : numericOnly) {
				for (const std::string &p : paths) {
					if (void *f = g_origOpen(p.c_str(), mode, err)) {
						auto destroy = reinterpret_cast<CFileDelete_t>((*reinterpret_cast<void ***>(f))[0x8 / 4]);
						destroy(f, nullptr, 1);
						ok.push_back(p);
						break;
					}
				}
			}
		}
		usable = g_voiceUsable.emplace(it->first, std::move(ok)).first;
	}
	if (usable->second.empty()) {
		return first;
	}
	first.push_back(usable->second[n > 0 ? static_cast<size_t>(n - 1) % usable->second.size() : 0]);
	return first;
}

std::vector<char> ReadAllAndClose(void *file)
{
	void **vtable = *reinterpret_cast<void ***>(file);
	auto read = reinterpret_cast<CFileRead_t>(vtable[0xc / 4]);
	auto destroy = reinterpret_cast<CFileDelete_t>(vtable[0x8 / 4]);
	std::vector<char> data;
	char buf[16384];
	for (;;) {
		unsigned got = 0;
		const char *e = read(file, nullptr, buf, sizeof(buf), &got);
		if (got) data.insert(data.end(), buf, buf + got);
		if (e || got == 0) break;
	}
	destroy(file, nullptr, 1);
	return data;
}

void CloseGameFile(void *file)
{
	reinterpret_cast<CFileDelete_t>((*reinterpret_cast<void ***>(file))[0x8 / 4])(file, nullptr, 1);
}

void *OpenMergedCredits(void *original, const char *path, unsigned mode, void *err)
{
	std::vector<char> data = ReadAllAndClose(original);
	std::string out = DiskPath("imperivm-resurrected", "_cache/credits.txt");
	bool written = false;
	if (!data.empty()) {
		MakeDirsFor(out);
		FILE *f = nullptr;
		if (fopen_s(&f, out.c_str(), "wb") == 0 && f) {
			const std::string head = "\xEF\xBB\xBF" + ResurrectedCreditsText(ResurrectedCredits());
			const size_t skip = data.size() >= 3 && static_cast<unsigned char>(data[0]) == 0xEF && static_cast<unsigned char>(data[1]) == 0xBB &&
				static_cast<unsigned char>(data[2]) == 0xBF ? 3 : 0;
			written = fwrite(head.data(), 1, head.size(), f) == head.size() &&
				fwrite(data.data() + skip, 1, data.size() - skip, f) == data.size() - skip;
			fclose(f);
		}
	}
	if (written) {
		if (void *merged = g_origOpen("imperivm-resurrected/_cache/credits.txt", mode, err)) {
			LogI("vfs", "credits: Imperivm Resurrected block added (%u bytes of the game)", static_cast<unsigned>(data.size()));
			return merged;
		}
	}
	LogW("vfs", "credits: could not add the block; the game's are shown");
	return g_origOpen(path, mode, err);
}

void *OpenMergedLoc(void *original, const char *path, unsigned mode, void *err)
{
	const std::vector<std::string> patches = LangPatchFiles();
	std::string base;
	if (original) {
		const std::vector<char> data = ReadAllAndClose(original);
		base.assign(data.begin(), data.end());
	}
	std::string merged;
	const bool mergedOk = LangMergeLoc(base, patches, merged);
	LangRememberGameTexts(mergedOk ? merged : base);
	if (mergedOk) {
		const std::string out = DiskPath("imperivm-resurrected", "_cache/loc/game.loc.xml");
		MakeDirsFor(out);
		FILE *f = nullptr;
		bool written = false;
		if (fopen_s(&f, out.c_str(), "wb") == 0 && f) {
			written = fwrite(merged.data(), 1, merged.size(), f) == merged.size();
			fclose(f);
		}
		if (written) {
			if (void *m = g_origOpen("imperivm-resurrected/_cache/loc/game.loc.xml", mode, err)) return m;
		}
		LogW("language", "could not write %s; only the game's texts are used", out.c_str());
	}
	return original ? g_origOpen(path, mode, err) : nullptr;
}

std::recursive_mutex g_patchLock;
std::map<std::string, std::string> g_patchedPath;
thread_local bool t_unpatched = false;
// Set while VfsReadGameOwn reads: the file comes from the game's own files, not from the loose files of a language of a mod.
thread_local bool t_gameOwn = false;

bool SetTemplateSize(std::string &text, int w, int h)
{
	bool changed = false;
	size_t at = 0;
	while (at < text.size()) {
		size_t end = text.find('\n', at);
		if (end == std::string::npos) end = text.size();
		size_t key = at;
		while (key < end && (text[key] == ' ' || text[key] == '\t')) key++;
		for (const char *name : {"Larghezza", "Altezza"}) {
			const size_t n = strlen(name);
			if (end - key < n || _strnicmp(text.c_str() + key, name, n) != 0) continue;
			size_t eq = key + n;
			while (eq < end && (text[eq] == ' ' || text[eq] == '\t')) eq++;
			if (eq >= end || text[eq] != '=') continue;
			size_t from = eq + 1, to = end;
			while (from < to && (text[from] == ' ' || text[from] == '\t')) from++;
			while (to > from && (text[to - 1] == '\r' || text[to - 1] == ' ' || text[to - 1] == '\t')) to--;
			const std::string value = std::to_string(name[0] == 'L' ? w : h);
			if (text.compare(from, to - from, value) != 0) {
				text.replace(from, to - from, value);
				end = end - (to - from) + value.size();
				changed = true;
			}
		}
		at = end + 1;
	}
	return changed;
}

std::string FitMenuArtNow(const std::string &image, int w, int h)
{
	std::vector<char> raw;
	if (!ReadGameFile(image.c_str(), 1, raw)) return "";
	const std::vector<unsigned char> src(raw.begin(), raw.end());
	const std::string cache = "_cache/menu-art/" + HashString(std::string(raw.begin(), raw.end())).substr(0, 16) + "-" + std::to_string(w) + "x" +
		std::to_string(h) + ".bmp";
	const std::string out = DiskPath("imperivm-resurrected", cache);
	if (CachedBmpExists(out)) return "imperivm-resurrected/" + cache;
	std::vector<unsigned char> fitted;
	if (!ScaleBmpToCover(src, w, h, fitted)) return "";
	if (!WriteCachedBmp(out, fitted)) {
		LogW("display", "could not cache menu background %s at %dx%d", image.c_str(), w, h);
		return "";
	}
	LogI("display", "menu background: %s fitted to the %dx%d screen", image.c_str(), w, h);
	return "imperivm-resurrected/" + cache;
}

thread_local bool t_probingLayout = false;

// The game's template defines the screen's edges from Larghezza and Altezza, so the mod sets them to the
// screen and the menus that lean on those edges (the game's, the Caesar Mod's) follow it. A main menu that
// fills the screen without leaning on any edge is laid out in pixels of the template's 1920x1080 and
// centered by the game (the Community Mod's buttons and the strip cut from its background): resizing the
// template or its background would move those pieces apart.
bool MenusFollowScreen()
{
	if (t_probingLayout) return true;
	static std::mutex lock;
	static int follows = -1;
	std::lock_guard<std::mutex> guard(lock);
	if (follows < 0) {
		t_probingLayout = true;
		std::vector<char> menu, tmpl;
		const bool fixed = ReadGameFile("menuini/mainmenu.ini", 1, menu) && ReadGameFile("menuini/template.ini", 1, tmpl) &&
			MenuLayoutIsFixed(std::string(menu.begin(), menu.end()), std::string(tmpl.begin(), tmpl.end()));
		t_probingLayout = false;
		follows = fixed ? 0 : 1;
		LogI("display", "menu layout: %s", fixed ? "the main menu is laid out in fixed pixels, so the menus keep the size and background of their template"
												  : "the menus follow the screen's size");
	}
	return follows == 1;
}

std::string FittedMenuArt(const std::string &image, int w, int h)
{
	static std::mutex lock;
	static std::map<std::string, std::string> done;
	const std::string key = image + "|" + std::to_string(w) + "x" + std::to_string(h);
	std::lock_guard<std::mutex> guard(lock);
	auto it = done.find(key);
	if (it == done.end()) it = done.emplace(key, FitMenuArtNow(image, w, h)).first;
	return it->second;
}

// The bars of the game's interface (gameres/cmdbar/*.bmp, gameres/infobar/<people>/*.bmp) are pictures 2048 px wide:
// Extend them to cover later increases of the canvas without reloading the interface.
const int kWideBars = kMaxFrameSide;

bool IsBarArt(const std::string &rel)
{
	if (rel.size() < 5 || rel.compare(rel.size() - 4, 4, ".bmp") != 0) return false;
	if (rel.compare(0, 15, "gameres/cmdbar/") == 0) return rel.find('/', 15) == std::string::npos;
	if (rel.compare(0, 16, "gameres/infobar/") != 0) return false;
	const size_t people = rel.find('/', 16);
	return people != std::string::npos && rel.find('/', people + 1) == std::string::npos;
}

void *OpenBarArt(void *original, const std::string &rel, const char *path, unsigned mode, void *err)
{
	int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
	TweaksIntendedResolution(w, h);
	if (!original || (w <= 2048 && !DisplayIsWindowed()) || w > kWideBars) return original;
	static std::mutex lock;
	static std::map<std::string, std::string> done;
	std::lock_guard<std::mutex> guard(lock);
	auto it = done.find(path);
	if (it != done.end() && it->second.empty()) return original;
	if (it == done.end()) {
		const std::vector<char> raw = ReadAllAndClose(original);
		const std::vector<unsigned char> src(raw.begin(), raw.end());
		const std::string cache = "_cache/bar-art/" + HashString(std::string(raw.begin(), raw.end())).substr(0, 16) + "-" + std::to_string(kWideBars) + ".bmp";
		const std::string out = DiskPath("imperivm-resurrected", cache);
		std::vector<unsigned char> wide;
		bool ready = CachedBmpExists(out);
		if (!ready && ExtendBarBmp(src, kWideBars, wide)) {
			ready = WriteCachedBmp(out, wide);
			if (ready) LogI("display", "interface bar: %s extended to %d px", rel.c_str(), kWideBars);
			else LogW("display", "could not cache the extended interface bar %s", rel.c_str());
		}
		it = done.emplace(path, ready ? "imperivm-resurrected/" + cache : std::string()).first;
		if (!ready) return g_origOpen(path, mode, err);
	}
	else {
		CloseGameFile(original);
	}
	if (void *f = g_origOpen(it->second.c_str(), mode, err)) return f;
	return g_origOpen(path, mode, err);
}

bool IsMenuIni(const std::string &rel)
{
	const bool inFolder = rel.compare(0, 8, "menuini/") == 0 || rel.compare(0, 20, "data/interface/menu/") == 0;
	return inFolder && rel.size() > 4 && rel.compare(rel.size() - 4, 4, ".ini") == 0;
}

bool TemplateVariant(const std::string &rel, int &w, int &h)
{
	const size_t slash = rel.find_last_of('/');
	const std::string leaf = slash == std::string::npos ? rel : rel.substr(slash + 1);
	if (!IsMenuIni(rel) || leaf.compare(0, 9, "template-") != 0) return false;
	return sscanf_s(leaf.c_str() + 9, "%dx%d.ini", &w, &h) == 2 && w >= 640 && h >= 480;
}

void *OpenCached(const std::string &cache, const std::string &text, const char *path, unsigned mode, void *err)
{
	const std::string out = DiskPath("imperivm-resurrected", cache);
	MakeDirsFor(out);
	FILE *file = nullptr;
	if (fopen_s(&file, out.c_str(), "wb") == 0 && file) {
		const bool ok = fwrite(text.data(), 1, text.size(), file) == text.size();
		fclose(file);
		if (ok) {
			if (void *m = g_origOpen(("imperivm-resurrected/" + cache).c_str(), mode, err)) return m;
		}
	}
	return g_origOpen(path, mode, err);
}

bool IsBarIni(const std::string &rel)
{
	if (rel.size() < 5 || rel.compare(rel.size() - 4, 4, ".ini") != 0) return false;
	for (const char *folder : {"data/interface/cmdbar/", "data/interface/infobar/", "gameini/cmdbar/", "gameini/infobar/"}) {
		if (rel.compare(0, strlen(folder), folder) == 0) return true;
	}
	return false;
}

void *OpenBarIni(void *original, const std::string &rel, const char *path, unsigned mode, void *err)
{
	int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
	TweaksIntendedResolution(w, h);
	if (!original || (w <= 2048 && !DisplayIsWindowed()) || w > kWideBars) return original;
	const std::vector<char> raw = ReadAllAndClose(original);
	std::string text(raw.begin(), raw.end());
	WidenBarRects(text, 2048, kWideBars);
	std::string leaf = rel;
	std::replace(leaf.begin(), leaf.end(), '/', '_');
	return OpenCached("_cache/bar-ini/" + leaf, text, path, mode, err);
}

bool NameTemplateBySize(std::string &text, int w, int h)
{
	bool changed = false;
	size_t at = 0;
	while (at < text.size()) {
		size_t end = text.find('\n', at);
		if (end == std::string::npos) end = text.size();
		size_t key = at;
		while (key < end && (text[key] == ' ' || text[key] == '\t')) key++;
		if (end - key >= 7 && _strnicmp(text.c_str() + key, "TmplIni", 7) == 0) {
			for (size_t p = key; p + 12 <= end; p++) {
				if (_strnicmp(text.c_str() + p, "template.ini", 12) != 0) continue;
				const std::string variant = "template-" + std::to_string(w) + "x" + std::to_string(h) + ".ini";
				text.replace(p, 12, variant);
				end = end - 12 + variant.size();
				changed = true;
				break;
			}
		}
		at = end + 1;
	}
	return changed;
}

void *OpenMenuIni(void *original, const std::string &rel, const char *path, unsigned mode, void *err)
{
	if (!original || !MenusFollowScreen()) return original;
	int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
	TweaksIntendedResolution(w, h);
	const std::vector<char> raw = ReadAllAndClose(original);
	std::string text(raw.begin(), raw.end());
	const size_t slash = rel.find_last_of('/');
	const bool back = rel.compare(slash + 1, 8, "menuback") == 0;
	if (back) FitFullFrameImages(text, [&](const std::string &image) { return FittedMenuArt(image, w, h); });
	if (w >= 640 && h >= 480) NameTemplateBySize(text, w, h);
	// Served from the text read even when nothing changed: it may already carry a patch.
	return OpenCached("_cache/menuini/" + std::to_string(w) + "x" + std::to_string(h) + "/" + rel.substr(slash + 1), text, path, mode, err);
}

void *__cdecl OpenImpl(const char *path, unsigned mode, void *err);

// An adventure's texts and voices are read through LocalGameData/ and LocalMapData/, which CLanguageSettings::MountLocalFolders
// (0067bad0) mounts on the adventure's Local/<language>/ folder and its maps/<map>/. A language that has the texts but not the
// voices (English in the Imperivm I and II campaigns, which only FX dubbed) plays the Spanish voice of the same phrase.
typedef int(__cdecl *MountTrans_t)(const char *alias, const char *target);
MountTrans_t g_origMountTrans = nullptr;
std::mutex g_localLock;
std::string g_localGame, g_localMap;

int __cdecl HookMountTrans(const char *alias, const char *target)
{
	if (alias && target) {
		const std::string a = Normalize(alias);
		if (a == "localgamedata/" || a == "localmapdata/") {
			std::lock_guard<std::mutex> lock(g_localLock);
			(a == "localgamedata/" ? g_localGame : g_localMap) = target;
		}
	}
	return g_origMountTrans(alias, target);
}

void *OpenSpanishVoice(const std::string &rel, unsigned mode, void *err)
{
	std::string target;
	size_t skip = 0;
	{
		std::lock_guard<std::mutex> lock(g_localLock);
		if (rel.compare(0, 13, "localmapdata/") == 0) {
			target = g_localMap;
			skip = 13;
		}
		else if (rel.compare(0, 14, "localgamedata/") == 0) {
			target = g_localGame;
			skip = 14;
		}
	}
	if (target.empty()) return nullptr;
	std::string low = Normalize(target.c_str());
	const size_t at = low.find("local/");
	if (at == std::string::npos) return nullptr;
	const size_t lang = at + 6, end = low.find('/', lang);
	if (end == std::string::npos || low.compare(lang, end - lang, "spanish") == 0) return nullptr;
	const std::string spanish = target.substr(0, lang) + "Spanish" + target.substr(end) + rel.substr(skip);
	void *f = g_origOpen(spanish.c_str(), mode, err);
	if (f) LogD("vfs", "%s: the Spanish voice (%s)", rel.c_str(), spanish.c_str());
	return f;
}

void *OpenSizedTemplate(const char *path, int w, int h, unsigned mode, void *err)
{
	std::string base = path;
	const std::string tag = "-" + std::to_string(w) + "x" + std::to_string(h);
	const size_t at = base.find(tag);
	if (at == std::string::npos) return g_origOpen(path, mode, err);
	base.erase(at, tag.size());
	// Opened as the game would open the template itself (the whole open path, not g_origOpen), so the file the player chose, the patches and the hidden files apply.
	void *original = OpenImpl(base.c_str(), mode, err);
	if (!original) return original;
	const std::vector<char> raw = ReadAllAndClose(original);
	std::string text(raw.begin(), raw.end());
	SetTemplateSize(text, w, h);
	LogD("display", "menu layout: template for %dx%d", w, h);
	return OpenCached("_cache/template/" + std::to_string(w) + "x" + std::to_string(h) + "/template.ini", text, base.c_str(), mode, err);
}

void *OpenMenuTemplate(void *original, const char *path, unsigned mode, void *err)
{
	if (!original || !MenusFollowScreen()) return original;
	int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
	TweaksIntendedResolution(w, h);
	const std::vector<char> raw = ReadAllAndClose(original);
	std::string text(raw.begin(), raw.end());
	if (w >= 640 && h >= 480) SetTemplateSize(text, w, h);
	static std::string logged;
	const std::string size = std::to_string(w) + "x" + std::to_string(h);
	if (logged != size) {
		logged = size;
		LogI("display", "menu layout: Larghezza and Altezza of the menu template set to %s", size.c_str());
	}
	const std::string rel = "_cache/template/" + size + "/template.ini";
	const std::string out = DiskPath("imperivm-resurrected", rel);
	MakeDirsFor(out);
	FILE *file = nullptr;
	if (fopen_s(&file, out.c_str(), "wb") == 0 && file) {
		const bool ok = fwrite(text.data(), 1, text.size(), file) == text.size();
		fclose(file);
		if (ok) {
			if (void *m = g_origOpen(("imperivm-resurrected/" + rel).c_str(), mode, err)) return m;
		}
	}
	return g_origOpen(path, mode, err);
}

void *OpenPatched(void *original, const std::string &rel, const char *path, unsigned mode, void *err)
{
	if (t_unpatched) return original;
	std::lock_guard<std::recursive_mutex> lock(g_patchLock);
	auto done = g_patchedPath.find(rel);
	if (done != g_patchedPath.end()) {
		if (done->second.empty() || !original) return original;
		if (void *m = g_origOpen(done->second.c_str(), mode, err)) {
			CloseGameFile(original);
			return m;
		}
		return original;
	}
	if (!original) {
		PatchMissingTarget(rel);
		g_patchedPath[rel] = "";
		return original;
	}
	const long long patchStart = vfsstats::NowUs();
	const std::vector<char> raw = ReadAllAndClose(original);
	std::string data(raw.begin(), raw.end());
	std::string result;
	const bool patched = PatchApply(rel, data);
	if (patched) {
		const std::string out = DiskPath("imperivm-resurrected", "_cache/patched/" + rel);
		MakeDirsFor(out);
		FILE *f = nullptr;
		if (fopen_s(&f, out.c_str(), "wb") == 0 && f) {
			if (fwrite(data.data(), 1, data.size(), f) == data.size()) result = "imperivm-resurrected/_cache/patched/" + rel;
			fclose(f);
		}
		if (result.empty()) LogW("patch", "could not write %s; the game's file is used", out.c_str());
	}
	vfsstats::Patch(vfsstats::NowUs() - patchStart);
	g_patchedPath[rel] = result;
	if (!result.empty()) {
		if (void *m = g_origOpen(result.c_str(), mode, err)) return m;
	}
	return g_origOpen(path, mode, err);
}

// A sprite descriptor (.mmp) of a pack whose graphics tail shares rle.mmp with others (mods/mods.h ModsRleMoved): the game gets a copy with the offsets moved into the window of
// that tail. The file the engine opened says which pack's it is; anything that is not one of them is given back as it was.
void *OpenRleMoved(void *original, const std::string &rel, const char *path, unsigned mode, void *err)
{
	const std::vector<char> raw = ReadAllAndClose(original);
	const std::string moved = ModsRleMoved(rel, std::string(raw.begin(), raw.end()));
	if (!moved.empty()) {
		if (void *m = g_origOpen(moved.c_str(), mode, err)) return m;
		LogW("content", "graphics: could not open the moved copy %s of %s; the file is used as it is", moved.c_str(), rel.c_str());
	}
	return g_origOpen(path, mode, err);
}

bool PackArchive(const std::string &rel, unsigned mode)
{
	const bool writing = (mode & 2) != 0, creating = (mode & 0xc) != 0;
	return writing && !creating && rel.size() > 11 && rel.compare(0, 6, "packs/") == 0 && rel.compare(rel.size() - 5, 5, ".bfhp") == 0;
}

std::string PackArchiveSource(const std::string &rel)
{
	if (const std::string *chosen = ModsChosenFile(rel)) {
		if (chosen->compare(0, 5, "mods/") == 0) return DiskPath("mods", chosen->substr(5));
	}
	for (const std::string &dir : ModsMountedDirs()) {
		if (ModsRootFileIgnored(ModsPackFolder(dir), rel)) continue;
		std::string disk = dir + "\\" + rel;
		std::replace(disk.begin(), disk.end(), '/', '\\');
		if (DiskFileExists(disk)) return disk;
	}
	return "";
}

bool SameSizeAndTime(const std::string &a, const std::string &b)
{
	WIN32_FILE_ATTRIBUTE_DATA x, y;
	if (!GetFileAttributesExA(a.c_str(), GetFileExInfoStandard, &x) || !GetFileAttributesExA(b.c_str(), GetFileExInfoStandard, &y)) return false;
	return x.nFileSizeHigh == y.nFileSizeHigh && x.nFileSizeLow == y.nFileSizeLow && CompareFileTime(&x.ftLastWriteTime, &y.ftLastWriteTime) == 0;
}

void *OpenPackArchive(const std::string &rel, unsigned mode, void *err)
{
	const std::string source = PackArchiveSource(rel);
	if (source.empty()) return nullptr;
	const std::string copyRel = "_cache/archives/" + rel;
	const std::string copy = DiskPath("imperivm-resurrected", copyRel);
	if (!SameSizeAndTime(source, copy)) {
		MakeDirsFor(copy);
		if (!CopyFileA(source.c_str(), copy.c_str(), FALSE)) {
			LogW("content", "could not copy %s to imperivm-resurrected\\%s (error %lu); the game's is used", source.c_str(), copyRel.c_str(), GetLastError());
			return nullptr;
		}
	}
	void *f = g_origOpen(("imperivm-resurrected/" + copyRel).c_str(), mode, err);
	std::lock_guard<std::mutex> lock(g_lock);
	if (g_reportedOverrides.insert(rel).second) {
		LogAt(f ? kLogInfo : kLogWarn, "content", "%s -> %s %s (the game opens it for writing, so a private copy is served)", rel.c_str(),
			f ? "the content pack's," : "could NOT open the content pack's", source.c_str());
	}
	return f;
}

// --- the files of the mounted ruleset layer that the engine asks for (mods/layerdiag.h) ------------------------------------------------
LayerDiag g_layerDiag;
std::string g_layerDiskDir, g_layerLabel;
std::atomic<bool> g_layerDiagOn{false};

SharedFiles g_shared;
std::atomic<bool> g_sharedOn{false};

typedef unsigned(__fastcall *CFileSize_t)(void *self, void *edx);
const unsigned kSizeUnknown = 0xffffffffu;

// The length of an open game file (slot 8 of every CFile: VfsOpenCompressedAware asks it of whatever the VFS returns).
unsigned OpenFileSize(void *file)
{
	__try {
		void **vtable = *reinterpret_cast<void ***>(file);
		return reinterpret_cast<CFileSize_t>(vtable[0x20 / 4])(file, nullptr);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return kSizeUnknown;
	}
}

// rel is a name the engine asked for. The first time it is a file of the layer, say whether what the engine got is the layer's file: it
// has the same length. A different one means the game's own file (or another mod's) was served instead.
void NoteLayerFile(const std::string &rel, void *file, const std::string &opened)
{
	std::string layerPath, diskDir;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		layerPath = g_layerDiag.Opened(rel);
		diskDir = g_layerDiskDir;
	}
	if (layerPath.empty()) return;
	if (!file) {
		LogW("content", "layer file NOT served: the engine asked for %s (the layer has %s) and the open failed", rel.c_str(), layerPath.c_str());
		return;
	}
	std::string disk = diskDir + "\\" + layerPath;
	std::replace(disk.begin(), disk.end(), '/', '\\');
	WIN32_FILE_ATTRIBUTE_DATA a = {};
	const bool haveDisk = GetFileAttributesExA(disk.c_str(), GetFileExInfoStandard, &a) && a.nFileSizeHigh == 0;
	const unsigned got = OpenFileSize(file);
	if (!haveDisk || got == kSizeUnknown) {
		LogD("content", "layer file opened: %s (the layer has %s; lengths not compared)", rel.c_str(), layerPath.c_str());
	}
	else if (got == a.nFileSizeLow) {
		LogD("content", "layer file served: %s (%u bytes, opened as %s)", layerPath.c_str(), got, opened.c_str());
	}
	else {
		LogW("content", "layer file NOT served: the engine asked for %s and got %u bytes (opened as %s); the layer's %s has %lu", rel.c_str(), got,
			opened.c_str(), layerPath.c_str(), static_cast<unsigned long>(a.nFileSizeLow));
	}
}

unsigned DiskSize(const std::string &path)
{
	WIN32_FILE_ATTRIBUTE_DATA a = {};
	return GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &a) && a.nFileSizeHigh == 0 ? a.nFileSizeLow : kSizeUnknown;
}

// rel is a name that more than one active source has a file for (a pack root and the ruleset of another pack, or two roots). The first time the
// engine opens it, say which one it came from: by the VFS name when the DLL chose the file, otherwise by the length of what the engine got.
void NoteSharedFile(const std::string &rel, void *file, const std::string &opened)
{
	std::vector<FileSource> among;
	std::vector<std::string> paths;
	int owner = -1;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		const std::vector<size_t> indexes = g_shared.Asked(rel);
		if (indexes.empty()) return;
		for (size_t i : indexes) {
			among.push_back(g_shared.Source(i));
			paths.push_back(g_shared.PathIn(i, rel));
		}
		owner = g_shared.OwnerOf(opened, indexes);
		if (owner >= 0) {
			for (size_t k = 0; k < indexes.size(); k++) {
				if (static_cast<int>(indexes[k]) == owner) owner = static_cast<int>(k);
			}
		}
	}
	if (owner < 0 && file) {
		const unsigned got = OpenFileSize(file);
		int match = -1, matches = 0;
		for (size_t k = 0; k < among.size(); k++) {
			std::string disk = among[k].diskDir + "\\" + paths[k];
			std::replace(disk.begin(), disk.end(), '/', '\\');
			if (got != kSizeUnknown && DiskSize(disk) == got) {
				match = static_cast<int>(k);
				matches++;
			}
		}
		if (matches == 1) owner = match;
	}
	std::string all;
	for (const FileSource &s : among) all += (all.empty() ? "" : ", ") + s.label;
	if (owner < 0) {
		LogW("content", "file %s: the engine opened it as %s and it is not clear which of these served it (or the game's own did): %s", rel.c_str(), opened.c_str(),
			all.c_str());
		return;
	}
	std::string others;
	for (size_t k = 0; k < among.size(); k++) {
		if (static_cast<int>(k) != owner) others += (others.empty() ? "" : ", ") + among[k].label;
	}
	LogI("content", "file %s served from %s (also in: %s)", rel.c_str(), among[owner].label.c_str(), others.c_str());
	if (owner != 0) LogW("content", "file %s: %s comes first in the load order, but %s served it", rel.c_str(), among[0].label.c_str(), among[owner].label.c_str());
}

std::atomic<long long> g_openTicks{0}, g_existTicks{0};
std::atomic<int> g_openCount{0};

long long Ticks()
{
	LARGE_INTEGER q;
	QueryPerformanceCounter(&q);
	return q.QuadPart;
}

void *__cdecl OpenImpl(const char *path, unsigned mode, void *err)
{
	if (!path) {
		return g_origOpen(path, mode, err);
	}
	const std::string rel = Normalize(path);
	const bool reading = (mode & 2) == 0;
	const bool saveFile = rel.size() > 4 && (rel.compare(rel.size() - 4, 4, ".snr") == 0 ||
		rel.compare(rel.size() - 4, 4, ".adv") == 0 || rel.compare(rel.size() - 4, 4, ".con") == 0 || rel == "profiles/lastconquest.usr");
	const bool externalSave = saveFile && rel.compare(0, 6, "packs/") != 0 && rel.compare(0, 12, "currentgame/") != 0;
	if (reading && externalSave) {
		const std::string problem = ModsCheckCivIndices(rel);
		if (!problem.empty()) {
			bool notify = false;
			{
				std::lock_guard<std::mutex> lock(g_lock);
				static std::map<std::string, DWORD> warned;
				const auto old = warned.find(rel);
				notify = old == warned.end() || GetTickCount() - old->second > 30000;
				if (notify) warned[rel] = GetTickCount();
			}
			if (notify) {
				LogW("saves", "%s: %s", rel.c_str(), problem.c_str());
				UiToast(problem, true);
			}
			return nullptr;
		}
	}
	int variantW = 0, variantH = 0;
	if (reading && TemplateVariant(rel, variantW, variantH)) return OpenSizedTemplate(path, variantW, variantH, mode, err);

	bool overridden = false;
	if (reading && g_overrides) {
		const long long startUs = vfsstats::NowUs();
		const long long t0 = Ticks();
		overridden = DiskFileExists(DiskPath("imperivm-resurrected", rel));
		g_existTicks += Ticks() - t0;
		vfsstats::OverrideCheck(vfsstats::NowUs() - startUs);
	}
	if (overridden) {
		std::string alt = "imperivm-resurrected/" + rel;
		void *f = g_origOpen(alt.c_str(), mode, err);
		{
			std::lock_guard<std::mutex> lock(g_lock);
			if (g_reportedOverrides.insert(rel).second) {
				LogAt(f ? kLogDebug : kLogWarn, "content", "mod file %s -> %s", rel.c_str(), f ? "replaced by imperivm-resurrected\\" : "could NOT open the imperivm-resurrected\\ version");
			}
		}
		if (f) {
			if (rel == "currentlang/game.loc.xml") f = OpenMergedLoc(f, alt.c_str(), mode, err);
			if (PatchHas(rel)) f = OpenPatched(f, rel, alt.c_str(), mode, err);
			if (reading && IsBarArt(rel)) f = OpenBarArt(f, rel, alt.c_str(), mode, err);
			if (reading && IsBarIni(rel)) f = OpenBarIni(f, rel, alt.c_str(), mode, err);
			return f;
		}
	}

	if (reading && VfsIsHidden(rel)) return g_origOpen(("mods/_hidden/" + rel).c_str(), mode, err);
	void *f = nullptr;
	std::string opened = path;
	const bool menuShell = reading && IsMenuShellFile(rel);
	if (reading && !menuShell && !t_gameOwn) {
		if (const std::string *chosen = ModsChosenFile(rel)) {
			if ((f = g_origOpen(chosen->c_str(), mode, err)) != nullptr) opened = *chosen;
		}
	}
	if (!f && reading && !menuShell && !t_gameOwn && rel.compare(0, 12, "currentlang/") == 0) {
		const std::string alt = LangLooseFile(rel);
		if (!alt.empty() && (f = g_origOpen(alt.c_str(), mode, err)) != nullptr) opened = alt;
	}
	if (!f && reading && !menuShell) {
		// gameres/icons/x.bmp of a mod: the game's own file would win, because the loose layers only see the volume's real path (ui/icons/x.bmp).
		// Not for the main menu screen: this opens the pack's file by its own path, which the game folder serves even though RoOpen refused the layers.
		if (const std::string *volume = ModsVolumeFile(rel)) {
			if ((f = g_origOpen(volume->c_str(), mode, err)) != nullptr) opened = *volume;
		}
	}
	if (!f && PackArchive(rel, mode) && (f = OpenPackArchive(rel, mode, err)) != nullptr) opened = "imperivm-resurrected/_cache/archives/" + rel;
	if (!f) f = g_origOpen(path, mode, err);
	if (!f && reading) {
		std::string builtin;
		if (BuiltinFilePath(rel, builtin)) f = g_origOpen(builtin.c_str(), mode, err);
	}
	if (!f && reading && !menuShell && rel.compare(0, 5, "mods/") != 0) {
		for (const std::string &dir : ModsMountedDirs()) {
			// A root file that replaces the game's and is ignored is not served, even if the game's own was not found by the engine.
			if (ModsRootFileIgnored(ModsPackFolder(dir), rel)) continue;
			if (ModsLayerLacks("mods/" + ModsDirVfsName(dir) + "/", rel)) continue;
			std::string disk = dir + "\\" + rel;
			std::replace(disk.begin(), disk.end(), '/', '\\');
			if (!DiskFileExists(disk)) continue;
			const std::string alt = "mods/" + ModsDirVfsName(dir) + "/" + rel;
			if ((f = g_origOpen(alt.c_str(), mode, err)) != nullptr) {
				opened = alt;
				std::lock_guard<std::mutex> lock(g_lock);
				if (g_reportedOverrides.insert(alt).second) LogW("content", "mod: %s served by its folder (the loose-files layer did not find it)", alt.c_str());
				break;
			}
		}
	}
	if (reading && g_layerDiagOn.load()) NoteLayerFile(rel, f, opened);
	if (reading && g_sharedOn.load()) NoteSharedFile(rel, f, opened);
	if (f && reading && !t_unpatched && rel == "currentlang/credits.txt") f = OpenMergedCredits(f, opened.c_str(), mode, err);
	if (reading && rel == "currentlang/game.loc.xml") f = OpenMergedLoc(f, opened.c_str(), mode, err);
	if (reading && PatchHas(rel)) f = OpenPatched(f, rel, opened.c_str(), mode, err);
	if (reading && f && !t_unpatched && rel.size() > 4 && rel.compare(rel.size() - 4, 4, ".mmp") == 0 && ModsRleMovesFile(rel)) f = OpenRleMoved(f, rel, opened.c_str(), mode, err);
	if (reading && (rel == "menuini/template.ini" || rel == "data/interface/menu/template.ini")) f = OpenMenuTemplate(f, opened.c_str(), mode, err);
	if (reading && f && IsMenuIni(rel) && rel.find("template") == std::string::npos) f = OpenMenuIni(f, rel, opened.c_str(), mode, err);
	if (reading && f && IsBarArt(rel)) f = OpenBarArt(f, rel, opened.c_str(), mode, err);
	if (reading && f && IsBarIni(rel)) f = OpenBarIni(f, rel, opened.c_str(), mode, err);
	if (GetConfig().logFiles) {
		LogD("vfs", "opens %s (mode %x)%s", rel.c_str(), mode, f ? "" : " -> does not exist");
	}
	if (!f && reading && rel.size() > 4 && rel.compare(rel.size() - 4, 4, ".wav") == 0 && rel.compare(0, 5, "local") == 0) {
		f = OpenSpanishVoice(rel, mode, err);
	}
	if (!f && reading && rel.size() > 4 &&
		(rel.compare(rel.size() - 4, 4, ".ogg") == 0 || rel.compare(rel.size() - 4, 4, ".wav") == 0)) {
		std::lock_guard<std::mutex> lock(g_lock);
		std::vector<std::string> alts;
		if (GetConfig().fixVoices) {
			alts = ResolveMissingVoice(rel, mode, err);
		}
		if (rel.size() > 6 && isdigit(static_cast<unsigned char>(rel[rel.size() - 5])) &&
			isdigit(static_cast<unsigned char>(rel[rel.size() - 6]))) {
			for (int n = 1; n <= 9; n++) {
				std::string v = rel;
				v[v.size() - 6] = '0';
				v[v.size() - 5] = static_cast<char>('0' + n);
				if (v != rel) alts.push_back(v);
			}
		}
		std::string used;
		for (const std::string &alt : alts) {
			f = g_origOpen(alt.c_str(), mode, err);
			if (f) {
				used = alt;
				break;
			}
		}
		if (g_missingSounds.insert(rel).second) {
			if (f) {
				LogW("audio", "sound: %s does not exist -> using %s", rel.c_str(), used.c_str());
			}
			else {
				LogW("vfs", "sound NOT found: %s%s%s", rel.c_str(), alts.empty() ? "" : " (tested:",
					alts.empty() ? "" : (alts[0] + ")").c_str());
			}
		}
	}
	// A replay written gets its note too (its time, its players, its content); the spectator's own working replays don't.
	// A saved game written gets its note from HookSaveGameToFile, once the game has closed the file (net/mpsave.cpp).
	const bool replayFile = rel.size() > 4 && rel.compare(rel.size() - 4, 4, ".dmo") == 0 && rel.find("/spectator/") == std::string::npos &&
		rel.compare(0, 6, "packs/") != 0 && rel.compare(0, 12, "currentgame/") != 0;
	if (f && replayFile && !reading) ModsOnSaveWritten(rel, GameIsMultiplayer());
	if (f && reading && externalSave) {
		const bool peeked = SaveSessionLoadsIgnored();
		SaveSessionOnLoad(rel);
		if (!peeked) ModVarsPendingFromSave(rel);
		static std::map<std::string, DWORD> warned;
		const std::string warning = peeked ? "" : ModsCheckSaveOnLoad(rel);
		std::lock_guard<std::mutex> lock(g_lock);
		if (!warning.empty() && GetTickCount() - warned[rel] > 30000) {
			warned[rel] = GetTickCount();
			LogW("vfs", "saved game %s: %s", rel.c_str(), warning.c_str());
		}
	}
	if (f && reading && ShouldDump(rel)) {
		bool first;
		{
			std::lock_guard<std::mutex> lock(g_lock);
			first = g_dumped.insert(rel).second;
		}
		if (first) {
			DumpAndClose(f, rel);
			f = g_origOpen(opened.c_str(), mode, err);
			if (f && !t_unpatched && rel == "currentlang/credits.txt") f = OpenMergedCredits(f, opened.c_str(), mode, err);
			if (rel == "currentlang/game.loc.xml") f = OpenMergedLoc(f, opened.c_str(), mode, err);
			if (PatchHas(rel)) f = OpenPatched(f, rel, opened.c_str(), mode, err);
		}
	}
	return f;
}

void *__cdecl HookVfsOpen(const char *path, unsigned mode, void *err)
{
	const long long t0 = Ticks();
	const long long startUs = vfsstats::NowUs();
	void *r = OpenImpl(path, mode, err);
	vfsstats::Open(vfsstats::NowUs() - startUs);
	g_openTicks += Ticks() - t0;
	g_openCount++;
	return r;
}

}

void InstallVfsHooks(bool knownExe)
{
	if (!knownExe) {
		return;
	}
	char exe[MAX_PATH];
	GetModuleFileNameA(nullptr, exe, MAX_PATH);
	g_gameDir = exe;
	g_gameDir.erase(g_gameDir.find_last_of('\\'));
	g_overrides = GetConfig().modOverrides;

	if (HookCreate(reinterpret_cast<void *>(addr::kVfsOpenCompressedAware), reinterpret_cast<void *>(&HookVfsOpen),
			reinterpret_cast<void **>(&g_origOpen)) == MH_OK &&
		HookEnable(reinterpret_cast<void *>(addr::kVfsOpenCompressedAware)) == MH_OK) {
		LogD("vfs", "hooked (replacement from imperivm-resurrected\\ %s, dump: %s)", g_overrides ? "active" : "disabled",
			GetConfig().dumpFiles.empty() ? "-" : GetConfig().dumpFiles.c_str());
	}
	else {
		LogE("vfs", "could not hook VfsOpenCompressedAware");
	}
	if (HookCreate(reinterpret_cast<void *>(addr::kMountTransVolume), reinterpret_cast<void *>(&HookMountTrans),
			reinterpret_cast<void **>(&g_origMountTrans)) != MH_OK ||
		HookEnable(reinterpret_cast<void *>(addr::kMountTransVolume)) != MH_OK) {
		LogW("vfs", "could not hook MountTransVolume: an adventure's language without voices stays silent");
	}
	InstallHiddenHooks();
}

void VfsLogStats()
{
	LARGE_INTEGER f;
	QueryPerformanceFrequency(&f);
	const double ms = 1000.0 / static_cast<double>(f.QuadPart);
	LogI("vfs", "game files opened so far: %d, %.0f ms in total (the check for files replaced by imperivm-resurrected\\ took %.0f ms)", g_openCount.load(),
		static_cast<double>(g_openTicks.load()) * ms, static_cast<double>(g_existTicks.load()) * ms);
}

namespace {
std::mutex g_phaseLock;
// Starts when the DLL is loaded, so the first phase (the boot) is measured from the start of the process.
long long g_phaseSince = vfsstats::NowUs();
}

void VfsLogPhase(const char *what)
{
	std::lock_guard<std::mutex> guard(g_phaseLock);
	const long long now = vfsstats::NowUs();
	const vfsstats::Phase phase = vfsstats::Take();
	if (what) LogI("vfs", "%s", vfsstats::Line(what, phase, (now - g_phaseSince) / 1000).c_str());
	g_phaseSince = now;
}

void VfsDumpAtStartup()
{
	const std::string &list = GetConfig().dumpAtStartup;
	size_t start = 0;
	unsigned done = 0;
	while (start < list.size()) {
		size_t end = list.find(',', start);
		std::string item = list.substr(start, end == std::string::npos ? std::string::npos : end - start);
		item.erase(0, item.find_first_not_of(' '));
		item.erase(item.find_last_not_of(' ') + 1);
		start = end == std::string::npos ? list.size() : end + 1;
		if (item.empty()) continue;
		std::vector<char> data;
		const std::string rel = Normalize(item.c_str());
		if (!ReadGameFile(item.c_str(), 1, data)) {
			LogW("vfs", "dump at startup: %s does not exist", rel.c_str());
			continue;
		}
		const std::string out = DiskPath("mod-dump", rel);
		MakeDirsFor(out);
		FILE *f = nullptr;
		if (fopen_s(&f, out.c_str(), "wb") == 0 && f) {
			fwrite(data.data(), 1, data.size(), f);
			fclose(f);
			done++;
		}
	}
	if (done) LogD("vfs", "dumps at startup %u files in mod-dump\\", done);
}

namespace {

const bool g_dumpRegistered = (TweaksOnConfigLoaded(&VfsDumpAtStartup), true);

}

// OpenPatched keeps the path of the patched copy it made for each file and serves that from then on. After the mounted patches change,
// forget the copy of rel: the next open applies the new patches and writes _cache/patched/<rel> again over the old one (a file that
// the new patches no longer touch is served from the game's own copy, and the old copy on disk is not used). The patches are rebuilt
// inside the same lock, so no open can store a copy made from the old ones after the entry is gone.
void VfsResetPatched(const std::string &rel)
{
	std::lock_guard<std::recursive_mutex> lock(g_patchLock);
	PatchRebuild();
	g_patchedPath.erase(rel);
}

void VfsLayerDiagReset(const std::string &label, const std::string &diskDir, const std::vector<std::string> &files)
{
	{
		std::lock_guard<std::mutex> lock(g_lock);
		g_layerDiag.Reset(files);
		g_layerDiskDir = diskDir;
		g_layerLabel = label;
		g_layerDiagOn = !files.empty();
	}
	if (!files.empty()) LogI("content", "ruleset %s: %u loose files to watch; the log says which ones the engine opens", label.c_str(), static_cast<unsigned>(files.size()));
}

void VfsSharedFilesReset(const std::vector<FileSource> &sources, const std::vector<std::vector<std::string>> &files)
{
	size_t shared;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		g_shared.Reset(sources, files);
		shared = g_shared.Count();
		g_sharedOn = shared != 0;
	}
	if (shared) LogI("content", "%u files are in more than one active pack or ruleset: the log says which one serves each", static_cast<unsigned>(shared));
}

void VfsLayerDiagSummary(const char *when)
{
	if (!g_layerDiagOn.load()) return;
	std::vector<std::string> left;
	std::string label;
	size_t total, opened;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		left = g_layerDiag.NotOpened();
		label = g_layerLabel;
		total = g_layerDiag.Total();
		opened = g_layerDiag.OpenedCount();
	}
	LogI("content", "layer files (%s): %u of %u of ruleset %s opened by the engine so far", when, static_cast<unsigned>(opened), static_cast<unsigned>(total),
		label.c_str());
	for (size_t i = 0; i < left.size() && i < 40; i++) LogI("content", "  not opened yet: %s", left[i].c_str());
	if (left.size() > 40) LogI("content", "  and %u more", static_cast<unsigned>(left.size() - 40));
}

// The same for every file: after the patches of another ruleset are mounted, any of them may serve other bytes.
void VfsResetPatchedAll()
{
	std::lock_guard<std::recursive_mutex> lock(g_patchLock);
	PatchRebuild();
	g_patchedPath.clear();
}

bool VfsReadPatched(const std::string &rel, std::string &out)
{
	std::vector<char> data;
	if (!ReadGameFile(rel.c_str(), 1, data)) return false;
	out.assign(data.begin(), data.end());
	return true;
}

bool VfsReadGameOwn(const std::string &rel, std::string &out)
{
	std::vector<char> data;
	t_gameOwn = true;
	const bool ok = ReadGameFile(rel.c_str(), 1, data);
	t_gameOwn = false;
	if (!ok) return false;
	out.assign(data.begin(), data.end());
	return true;
}

bool VfsReadUnpatched(const std::string &rel, std::string &out)
{
	std::vector<char> data;
	t_unpatched = true;
	const bool ok = ReadGameFile(rel.c_str(), 1, data);
	t_unpatched = false;
	if (!ok) return false;
	out.assign(data.begin(), data.end());
	return true;
}
