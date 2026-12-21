// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

void InstallPovFog(bool knownExe);

// Game thread. A negative player restores the spectator's full view.
void PovFogFollow(const void *game, int player);

struct PovFogView {
	char *game = nullptr, *fog = nullptr, *player = nullptr;
	int fogVisible = 0, explorationVisible = 0;
};

PovFogView BeginPovFog();
void EndPovFog(const PovFogView &view);

template <class Draw> auto WithPovFog(const Draw &draw) -> decltype(draw())
{
	const PovFogView view = BeginPovFog();
	__try {
		return draw();
	}
	__finally {
		EndPovFog(view);
	}
}
