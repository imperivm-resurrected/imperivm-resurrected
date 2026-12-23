// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <d3d11.h>

#include <cstdint>

#include "game/worldcam.h"
#include "game/worldzoom.h"

// The presenter's pass for the world of the continuous zoom (game/worldzoom.h), on the render thread only. In the map view it draws the
// world with the camera: the land (far away from its texture with mipmaps, near the camera from its strips at 1:1), the objects with
// their rings and health bars, and the fog of war. The game's picture goes over it as it is, blended with its key colour transparent
// (app/render.cpp), so its interface stays where it is.

// How the game's picture lies on the back buffer, as the presenter draws it.
struct WorldGpuTarget {
	ID3D11RenderTargetView *rtv = nullptr;
	int bbW = 0, bbH = 0;
	int fw = 0, fh = 0;
	float scale = 1, marginX = 0, marginY = 0;
	float brightness = 1;
};

// The map view of `frame` is inside a picture of fw x fh.
bool WorldGpuFits(const WorldFrame &frame, int fw, int fh);
// The device is lost: all it held is let go, and made again with the next one from what the game thread reads anew (WorldZoomCardLost).
void WorldGpuForget();
// With every frame, the camera on or off: the strips of land drawn on the game thread go to the card (game/worldterrain.h), so the land
// is there when the camera needs it.
void WorldGpuPump(ID3D11Device *dev, ID3D11DeviceContext *ctx);
// Draws the world on the cleared target, in the map view, with the objects of `shown`, and over it the game's selection box when `box` (projected, inclusive) is
// given, a logical pixel wide as the game draws it. True when it was drawn: the blend state for the game's picture over it
// (premultiplied) is then bound.
bool WorldGpuDraw(ID3D11Device *dev, ID3D11DeviceContext *ctx, const WorldGpuTarget &target, const WorldFrame &frame, const WorldShown &shown,
	const WorldCamSample &cam, const float *box);
