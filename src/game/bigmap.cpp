// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/bigmap.h"

#include <windows.h>

#include <cstdint>

#include "addr/engine.h"
#include "addr/state.h"
#include "addr/ui.h"
#include "addr/world.h"

namespace {
typedef int(__fastcall *IsKindOf_t)(void *self, void *edx, const char *name);
typedef int(__fastcall *HasFlags_t)(void *window, void *edx, unsigned mask);
typedef int(__fastcall *Shown_t)(void *zoomMap);

bool WindowIsOfKind(char *w, uintptr_t nameAddr)
{
	__try {
		char *obj = w + 4 + *reinterpret_cast<int *>(*reinterpret_cast<char **>(w + 4) + 4);
		const char *cls = *reinterpret_cast<const char *const *>(nameAddr);
		return reinterpret_cast<IsKindOf_t>((*reinterpret_cast<void ***>(obj))[1])(obj, nullptr, cls) != 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

bool SameWindow(void *a, void *b)
{
	if (a == b) return true;
	__try {
		char *x = static_cast<char *>(a), *y = static_cast<char *>(b);
		return x == y + 4 + *reinterpret_cast<int *>(*reinterpret_cast<char **>(y + 4) + 4) ||
			y == x + 4 + *reinterpret_cast<int *>(*reinterpret_cast<char **>(x + 4) + 4);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}
}

bool BigMapShown()
{
	__try {
		void *zoomMap = *reinterpret_cast<void **>(addr::kZoomMapGlobal);
		return zoomMap && reinterpret_cast<Shown_t>((*reinterpret_cast<void ***>(zoomMap))[0x34 / 4])(zoomMap) != 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

bool GameDialogOpen()
{
	bool menu = false;
	void *modal = nullptr;
	void *notice = *reinterpret_cast<void **>(addr::kPausedMenu);
	__try {
		char *root = *reinterpret_cast<char **>(addr::kUIRoot);
		if (root) {
			modal = *reinterpret_cast<void **>(root + 0x370);
			int guard = 0;
			for (char *w = *reinterpret_cast<char **>(root + 0x20); w && !menu && guard < 64; w = *reinterpret_cast<char **>(w + 0x18), guard++) {
				if (!(WindowIsOfKind(w, addr::kClassNameCVXUIGameMenu) || WindowIsOfKind(w, addr::kClassNameCVXUIOptions) ||
						WindowIsOfKind(w, addr::kClassNameCVXUIConfirm))) {
					continue;
				}
				menu = reinterpret_cast<HasFlags_t>(addr::kWindowHasFlags)(w, nullptr, 2) != 0;
			}
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		menu = false;
	}
	return menu || (modal && !(notice && SameWindow(modal, notice)));
}
