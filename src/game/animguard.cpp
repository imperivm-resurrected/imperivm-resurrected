// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/animguard.h"

#include <windows.h>

#include <string>

#include "addr/world.h"
#include "core/log.h"
#include "game/cmdcheck.h"
#include "hooks/hookcount.h"

// A script (Obj::PlayAnim, Obj::StartAnim, Flying::PlayAnim...) or a unit asks CVXMapObj::StartAnimation for an animation number, and the game reads
// that slot of the entity's table (+0x4c, the duration, and +0x40) as if it always held an entry. An entity that lacks the <anim idx> (a mod's .ent.xml
// that drops it, or a script of one mod played on the entity of another) has a NULL there: the read of 0000004c crashed gbr.exe+13e764. The game's own
// content never asks for one it lacks. The start is skipped and 0 is returned, as the game does for an object without a position: the object stays
// as it was, and the script goes on (OnAnimThread with nothing playing hands over to the next step of ContinuePlayAnim).
namespace {
typedef int(__fastcall *StartAnimation_t)(void *obj, void *edx, int anim, int fromX, int fromY, int toX, int toY, int delay, int duration);
StartAnimation_t g_origStartAnimation = nullptr;
AnimMissLog g_missLog;

// CVXMapObj: its class (CVXScriptClass) at +0x3c. The class: its id at +4, its entity file at +0x74.
// Its position (+0x24, +0x28; (-1, -1) is none: kInvalidPoint).
const unsigned kObjX = 0x24, kObjY = 0x28, kObjClass = 0x3c, kClassId = 4, kClassEntity = 0x74;
typedef void *(__fastcall *GetEntity_t)(void *cls);

void Say(char *cls, int anim)
{
	const std::string entity = cls ? GameStringAt(cls + kClassEntity) : "?", id = cls ? GameStringAt(cls + kClassId) : "?";
	// The number is the one of the XML (<anim idx=...>, from 1), as a modder reads it.
	if (g_missLog.ShouldLog(entity + "|" + id, anim))
		LogW("game", "animation %d asked of %s (class %s) does not exist: the start is skipped", anim + 1, entity.c_str(), id.c_str());
}

int __fastcall HookStartAnimation(void *obj, void *edx, int anim, int fromX, int fromY, int toX, int toY, int delay, int duration)
{
	char *self = static_cast<char *>(obj);
	// Without a position the game returns before it reads any entity (and stops the thread): leave that to it.
	if (*reinterpret_cast<int *>(self + kObjX) == -1 && *reinterpret_cast<int *>(self + kObjY) == -1)
		return g_origStartAnimation(obj, edx, anim, fromX, fromY, toX, toY, delay, duration);
	char *cls = *reinterpret_cast<char **>(self + kObjClass);
	// The game resolves the entity the same way a few lines later; the class keeps it after the first time.
	const char *entity = cls ? static_cast<const char *>(reinterpret_cast<GetEntity_t>(addr::kScriptClassGetEntity)(cls)) : nullptr;
	if (!EntityHasAnim(entity, anim)) {
		Say(cls, anim);
		return 0;
	}
	return g_origStartAnimation(obj, edx, anim, fromX, fromY, toX, toY, delay, duration);
}
}

void InstallAnimGuard(bool knownExe)
{
	if (!knownExe) return;
	if (!HookInstall(addr::kStartAnimation, &HookStartAnimation, &g_origStartAnimation)) {
		LogE("game", "animation guard: StartAnimation could not be hooked; an animation its entity lacks crashes the game");
		return;
	}
	LogI("game", "animation guard: an animation its entity lacks is skipped instead of crashing");
}
