// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/formdir.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>

#include "addr/engine.h"
#include "addr/net.h"
#include "addr/script.h"
#include "addr/state.h"
#include "addr/world.h"
#include "core/log.h"
#include "game/diplomacyrules.h"
#include "game/gamelayout.h"
#include "hooks/codepatch.h"

namespace {
typedef void *(__cdecl *New_t)(size_t size);
typedef void(__fastcall *Ctor_t)(void *cmd);
typedef void(__fastcall *SetPlayer_t)(void *cmd, void *edx, void *player);
typedef int(__fastcall *FindCommand_t)(void *registry, void *edx, const char *name);
typedef int(__fastcall *Controllable_t)(void *manager);
typedef void(__fastcall *Manager_t)(void *manager);
typedef void(__fastcall *Queue_t)(void *game, void *edx, void *cmd);
typedef void(__fastcall *AllUnits_t)(void *formation, void *edx, void *list, int which);
typedef void(__fastcall *Tidy_t)(void *list);
typedef void(__fastcall *SetCommand_t)(void *manager, void *edx, void *command);
typedef void(__fastcall *DefaultCommand_t)(void *manager, void *edx, unsigned *point, unsigned short *handle);

// Map object: +0x2c its flags, +0x70 its owner. Player: +8 its index, +0x24 the permissions it grants each other player.
const size_t kObjFlags = 0x2c, kObjOwner = 0x70, kPlayerIndex = 8, kPlayerGrants = 0x24;
const unsigned kHeroFlag = 0x1000000;
const int kMostPlayers = 32;
// The selection manager's list of the selected handles: a ring of nodes, its head here, a handle at +8 of each.
const size_t kManagerList = 0x108, kNodeHandle = 8;
// Selection manager: +0x11c an order waiting for its target (the right click cancels it instead). Player: +0x290 1 while it plays.
const size_t kManagerArmed = 0x11c, kPlayerPlaying = 0x290;
// Selection manager: +0x24 the point of the map under the mouse when the land saw it last.
const size_t kManagerMapPoint = 0x24;
// Hero: +0x2b0 its formation, whose units the game counts before it lets the drag turn them (more than the hero).
const size_t kHeroFormation = 0x2b0;

// The hero leads troops: OnMessage's test at the start of the drag (GetAllUnits into a vector {allocator, first, last, end}, freed by
// the game's _Tidy).
bool HasTroops(char *hero)
{
	void *formation = At<void *>(hero, kHeroFormation);
	if (!formation) return false;
	uintptr_t list[4] = {};
	reinterpret_cast<AllUnits_t>(addr::kFormationAllUnits)(formation, nullptr, list, 0);
	const bool troops = list[1] && (list[2] - list[1]) / 4 > 1;
	reinterpret_cast<Tidy_t>(addr::kVectorTidy)(list);
	return troops;
}

uintptr_t g_skip = addr::kFormDirOwnerSkip;
bool g_failed = false, g_installed = false;

int Commands(const char *owner, const char *local)
{
	if (!owner || !local) return 0;
	if (owner == local) return 1;
	const int index = At<int>(local, kPlayerIndex);
	if (index < 0 || index >= kMostPlayers) return 0;
	return (At<unsigned>(owner, kPlayerGrants + index * 4) & diplomacy::kControl) ? 1 : 0;
}

int __cdecl OwnerGrantsControl(const char *owner, const char *local)
{
	__try {
		return Commands(owner, local);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return 0;
	}
}

// In place of `cmp ecx, [eax+70h]; jne` (EAX the selected hero, ECX the local player): on as the game when the hero is the player's,
// and also when its owner grants the player control; otherwise back where the jne went.
__declspec(naked) void OwnerStub()
{
	__asm {
		cmp ecx, [eax+0x70]
		je allowed
		pushad
		push ecx
		push dword ptr [eax+0x70]
		call OwnerGrantsControl
		add esp, 8
		test eax, eax
		popad
		jnz allowed
		push eax
		mov eax, g_skip
		mov [esp+4], eax
		pop eax
	allowed:
		ret
	}
}

void *Manager() { return *reinterpret_cast<void **>(addr::kSelectionManager); }

bool CanTurn()
{
	void *manager = Manager();
	char *game = *reinterpret_cast<char **>(addr::kGame);
	char *local = game ? layout::LocalPlayer(game) : nullptr;
	if (!manager || !local || At<int>(manager, kManagerArmed) || At<int>(local, kPlayerPlaying) != 1) return false;
	if (!reinterpret_cast<Controllable_t>(addr::kIsSelectionControllable)(manager)) return false;
	char **table = reinterpret_cast<char **>(addr::kHandleTable);
	char *head = At<char *>(manager, kManagerList);
	int guard = 0;
	for (char *node = head ? *reinterpret_cast<char **>(head) : nullptr; node && node != head && guard < 4096; node = *reinterpret_cast<char **>(node), guard++) {
		char *object = table[At<unsigned short>(node, kNodeHandle)];
		if (object && (At<unsigned>(object, kObjFlags) & kHeroFlag) && Commands(At<char *>(object, kObjOwner), local) && HasTroops(object)) return true;
	}
	return false;
}

bool QueueTurn(int dx, int dy, bool replace)
{
	void *manager = Manager();
	char *game = *reinterpret_cast<char **>(addr::kGame);
	char *local = game ? layout::LocalPlayer(game) : nullptr;
	void *registry = *reinterpret_cast<void **>(addr::kCmdRegistry);
	if (!manager || !local || !registry) return false;
	const int most = std::max(std::abs(dx), std::abs(dy));
	if (!most) return false;
	// As the game's drag: the direction scaled to 1000 on its longer side, around 0x400.
	const int x = dx * 1000 / most + 0x400, y = dy * 1000 / most + 0x400;
	void *cmd = reinterpret_cast<New_t>(addr::kOperatorNew)(0x24);
	if (!cmd) return false;
	reinterpret_cast<Ctor_t>(addr::kCmdUiCtor)(cmd);
	reinterpret_cast<SetPlayer_t>((*reinterpret_cast<void ***>(cmd))[3])(cmd, nullptr, local);
	void **registryVt = *reinterpret_cast<void ***>(registry);
	int *fields = static_cast<int *>(cmd);
	fields[8] = reinterpret_cast<FindCommand_t>(registryVt[0x14 / 4])(registry, nullptr, "hero_set_final_party_orientation");
	fields[6] = x;
	fields[7] = y;
	fields[3] = replace ? 1 : 0;
	reinterpret_cast<Manager_t>(addr::kSendSelectionDelta)(manager);
	reinterpret_cast<Queue_t>(addr::kQueueCommand)(game, nullptr, cmd);
	return true;
}

// The end of the land's drag (OnMessage 0x122, then OnFormDirDragEnd 005e6ae0): the turn, then the default order at where the drag
// began, queued after it. IssueDefaultCommand queues it so only while the drag's two globals are set; the arrow's is only tested
// there, so it points at a stand-in for the call.
bool DragEnd(int dx, int dy, const int *start, bool replace)
{
	void *manager = Manager();
	if (!manager) return false;
	reinterpret_cast<Manager_t>(addr::kApplyHolderGroupSelection)(manager);
	if (!QueueTurn(dx, dy, replace)) return false;
	static char standIn[0x100];
	int &hasFormation = *reinterpret_cast<int *>(addr::kFormDirHasFormation);
	void *&feedback = *reinterpret_cast<void **>(addr::kFormDirFeedback);
	const int oldFormation = hasFormation;
	void *const oldFeedback = feedback;
	hasFormation = 1;
	if (!feedback) feedback = standIn;
	unsigned point[2] = {static_cast<unsigned>(start[0]), static_cast<unsigned>(start[1])};
	unsigned short none = 0xffff;
	__try {
		reinterpret_cast<DefaultCommand_t>(addr::kIssueDefaultCommand)(manager, nullptr, point, &none);
	}
	__finally {
		hasFormation = oldFormation;
		feedback = oldFeedback;
	}
	return true;
}
}

namespace {
// The release the game did not get: the right button let go over the bottom panel or another window, or while the big map came up. The
// press stays taken (kFormDirDragActive), so the arrow stays and every right click after it is ignored until another release lands on
// the land. Ended as the game's release does (OnMessage 0x122) at where the land saw the mouse last, or dropped while the big map is up or
// the game is not in front.
const DWORD kLostReleaseMs = 250;
DWORD g_releasedAt = 0;

void EndLostDrag(bool order)
{
	int &active = *reinterpret_cast<int *>(addr::kFormDirDragActive);
	void *&feedback = *reinterpret_cast<void **>(addr::kFormDirFeedback);
	char *manager = static_cast<char *>(Manager());
	char *game = *reinterpret_cast<char **>(addr::kGame);
	char *local = game ? layout::LocalPlayer(game) : nullptr;
	active = 0;
	if (order && manager && local && At<int>(local, kPlayerPlaying) == 1) {
		if (!At<int>(manager, kManagerArmed)) {
			reinterpret_cast<Manager_t>(addr::kEndBoxSelect)(manager);
			const int *start = reinterpret_cast<const int *>(addr::kFormDirDragStart);
			if (*reinterpret_cast<int *>(addr::kFormDirHasFormation) && feedback)
				QueueTurn(At<int>(manager, kManagerMapPoint) - start[0], At<int>(manager, kManagerMapPoint + 4) - start[1], !(GetKeyState(VK_SHIFT) & 0x8000));
			reinterpret_cast<Manager_t>(addr::kOnFormDirDragEnd)(manager);
		} else {
			reinterpret_cast<SetCommand_t>(addr::kSetCurrentCommand)(manager, nullptr, nullptr);
		}
	}
	if (feedback) {
		void *arrow = feedback;
		feedback = nullptr;
		reinterpret_cast<Manager_t>(addr::kDestroyWithVisual)(arrow);
	}
}

void CheckLostRelease(bool bigMapUp)
{
	if (!*reinterpret_cast<int *>(addr::kFormDirDragActive) || (GetAsyncKeyState(VK_RBUTTON) & 0x8000)) {
		g_releasedAt = 0;
		return;
	}
	// The release may still wait in the game's queue.
	const DWORD now = GetTickCount();
	if (!g_releasedAt) g_releasedAt = now;
	if (now - g_releasedAt < kLostReleaseMs) return;
	g_releasedAt = 0;
	DWORD pid = 0;
	GetWindowThreadProcessId(GetForegroundWindow(), &pid);
	const bool inFront = pid == GetCurrentProcessId();
	LogI("game", "turning troops: the right button was let go where the game did not see it; %s", !bigMapUp && inFront ? "ending the drag there" : "dropping the drag");
	EndLostDrag(!bigMapUp && inFront);
}
}

void FormDirGameTick(bool bigMapUp)
{
	if (g_failed || !g_installed) return;
	__try {
		CheckLostRelease(bigMapUp);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		g_failed = true;
		LogE("game", "turning troops: ERROR ending a drag the game lost; turning from the big map is off");
	}
}

bool FormDirCanTurn()
{
	if (g_failed) return false;
	__try {
		return CanTurn();
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		g_failed = true;
		LogE("game", "turning troops: ERROR reading the selection; turning from the big map is off");
		return false;
	}
}

bool FormDirDragEnd(int dx, int dy, const int *start, bool replace)
{
	if (g_failed) return false;
	__try {
		return DragEnd(dx, dy, start, replace);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		g_failed = true;
		LogE("game", "turning troops: ERROR giving the order; turning from the big map is off");
		return false;
	}
}

void InstallFormDir(bool knownExe)
{
	if (!knownExe) return;
	g_installed = true;
	static const uint8_t kOld[5] = {0x3b, 0x48, 0x70, 0x75, 0x31};
	uint8_t call[5];
	CallBytes(call, addr::kFormDirOwnerCheck, reinterpret_cast<uintptr_t>(&OwnerStub));
	if (!PatchCode(addr::kFormDirOwnerCheck, kOld, call, sizeof(call))) {
		LogE("game", "turning troops: the check of the hero's owner is not the expected code; allies' heroes cannot be turned");
		return;
	}
	LogD("game", "turning troops: also for allies' heroes under shared control");
}
