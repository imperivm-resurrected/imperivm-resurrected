// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <windows.h>
#include <algorithm>
#include "MinHook.h"
#include "core/log.h"

#include "mods/mods_internal.h"

using namespace mods_impl;

namespace mods_impl {
std::map<std::string, std::vector<ScanFile>> g_scanFiles;

void Walk(const std::string &base, const std::string &rel, std::vector<ScanFile> &out, int depth, bool *linked)
{
	if (depth > 24) return;
	WIN32_FIND_DATAA fd;
	HANDLE h = FindFirstFileA((base + "\\" + rel + "*").c_str(), &fd);
	if (h == INVALID_HANDLE_VALUE) {
		return;
	}
	do {
		const std::string name = fd.cFileName;
		if (name == "." || name == "..") {
			continue;
		}
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
			if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
				LogW("content", "link %s%s ignored (links are not followed)", rel.c_str(), name.c_str());
				// The disk still serves what is behind it, so the list of files is not the whole folder (the layer index is not made for it).
				if (linked) *linked = true;
				continue;
			}
			Walk(base, rel + name + "\\", out, depth + 1, linked);
			continue;
		}
		ScanFile f;
		f.rel = NormPath(rel + name);
		f.size = (static_cast<uint64_t>(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
		f.mtime = (static_cast<uint64_t>(fd.ftLastWriteTime.dwHighDateTime) << 32) | fd.ftLastWriteTime.dwLowDateTime;
		out.push_back(f);
	} while (FindNextFileA(h, &fd));
	FindClose(h);
}

bool ModsFolderFiles(const std::string &folder, const std::string &sub, std::vector<std::string> &out)
{
	const std::string strip = NormPath(sub);
	std::lock_guard<std::mutex> lock(g_lock);
	for (const auto &scanned : g_scanFiles) {
		if (_stricmp(scanned.first.c_str(), folder.c_str()) != 0) continue;
		for (const ScanFile &f : scanned.second) {
			if (f.rel.compare(0, strip.size(), strip) == 0) out.push_back(f.rel.substr(strip.size()));
		}
		return true;
	}
	return false;
}
}
