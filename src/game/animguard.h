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

// CVXMapObj: its state (under 28 while it plays, standing from there on) and the animation it is about to play, -1 for none.
inline constexpr unsigned kObjAnimState = 0x44, kObjNextAnim = 0x50;

typedef void(__fastcall *ObjCall_t)(void *obj);
typedef void(__fastcall *StartAnimThread_t)(void *obj, void *edx, int delay);
struct AnimCalls {
	ObjCall_t stop, recalcTimes;
	StartAnimThread_t startThread;
};

// In place of an animation that does not exist, one that lasts a tick and shows nothing: the script that waits for its end (Obj::PlayAnim) is
// woken by the animation's timer, and without it would wait for ever. What was playing ends, as with any new animation. Returns how long it takes.
inline int SkipAnimation(char *obj, const AnimCalls &calls)
{
	int &next = *reinterpret_cast<int *>(obj + kObjNextAnim);
	if (next != -1 && *reinterpret_cast<int *>(obj + kObjAnimState) < static_cast<int>(kAnimSlots)) calls.stop(obj);
	next = -1;
	calls.recalcTimes(obj);
	calls.startThread(obj, nullptr, 1);
	return 1;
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
