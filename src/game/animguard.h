// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <set>
#include <string>

void InstallAnimGuard(bool knownExe);

// An entity (CVXEntity) has 28 animation slots from +0x146c, one pointer each (<anim idx=1..28> of its .ent.xml at slot idx-1), NULL for the ones the
// file does not define. CVXMapObj::StartAnimation (0053e6c0) reads the entry of the animation it is asked for without testing it.
inline constexpr unsigned kAnimSlots = 28, kEntityAnimTable = 0x146c;

// Whether the entity defines animation `anim` (a slot, 0..27). A missing entity, a slot out of range and an empty slot are all "no".
inline bool EntityHasAnim(const char *entity, int anim)
{
	if (!entity || anim < 0 || anim >= static_cast<int>(kAnimSlots)) return false;
	return reinterpret_cast<const uintptr_t *>(entity + kEntityAnimTable)[anim] != 0;
}

// Which (entity, animation) pairs to say something about: each one once, and no more than kMaxLines in all (a script that asks every frame
// would fill the log).
class AnimMissLog {
public:
	static constexpr size_t kMaxLines = 30;
	bool ShouldLog(const std::string &entity, int anim)
	{
		if (seen_.size() >= kMaxLines) return false;
		return seen_.insert(entity + "#" + std::to_string(anim)).second;
	}

private:
	std::set<std::string> seen_;
};
