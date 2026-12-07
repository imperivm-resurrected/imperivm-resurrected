// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "mods/communityv12.h"

#include <filesystem>

#include "core/log.h"
#include "mods/modpaths.h"
#include "mods/mods.h"

namespace communityv12 {

bool Installed(const std::string &folder)
{
	return _stricmp(folder.c_str(), kFolder) == 0 &&
		modpaths::IsFile(ModsFolderPath() + "\\" + folder + "\\" + kMarker);
}

void Install()
{
	const std::string source = modpaths::GameDir() + "\\imperivm-resurrected\\community-v12";
	if (!modpaths::IsFile(source + "\\" + kMarker) || Installed(kFolder)) return;
	const std::string target = ModsFolderPath() + "\\" + kFolder;
	if (GetFileAttributesA(target.c_str()) != INVALID_FILE_ATTRIBUTES) {
		LogE("content", "could not install bundled Community Mod v12: %s is already in use", target.c_str());
		return;
	}

	const std::string work = ModsFolderPath() + "\\_downloads";
	modpaths::MakeDirs(work);
	const std::string staged = work + "\\tmp-community-v12-" + std::to_string(GetCurrentProcessId()) + "-" + modpaths::Timestamp();
	std::error_code error;
	if (!std::filesystem::create_directory(staged, error)) {
		LogE("content", "could not prepare bundled Community Mod v12 (error %d)", error.value());
		return;
	}
	std::filesystem::copy(source, staged, std::filesystem::copy_options::recursive, error);
	const bool moved = !error && MoveFileExA(staged.c_str(), target.c_str(), 0);
	const DWORD moveError = moved || error ? 0 : GetLastError();
	if (!moved) {
		std::error_code cleanup;
		std::filesystem::remove_all(staged, cleanup);
		if (!Installed(kFolder)) LogE("content", "could not install bundled Community Mod v12 (copy error %d, move error %lu)",
			error.value(), moveError);
	}
	else LogI("content", "installed bundled Community Mod v12");
}

}
