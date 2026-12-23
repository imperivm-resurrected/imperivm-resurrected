// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <vector>

#include "core/frametiles.h"

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11ShaderResourceView;
struct ID3D11Texture2D;

// The game's picture on the card (32-bit BGRA). It takes only the tiles that changed, but on Intel's cards: the driver of the Iris Xe keeps memory with
// each UpdateSubresource of a rectangle of another size, up to gigabytes in seconds, and then crashes inside the call
// (community.intel.com, "Memory leaks on Intel Iris Xe graphics"). There the texture is dynamic and goes whole.
bool FrameTextureGoesWhole(ID3D11Device *dev);
bool MakeFrameTexture(ID3D11Device *dev, int w, int h, bool whole, ID3D11Texture2D *&tex, ID3D11ShaderResourceView *&srv);
// The tiles of `changed` of an image of w x h. False when the card did not take them: they are still to go.
bool UploadFrameTexture(ID3D11DeviceContext *ctx, ID3D11Texture2D *tex, bool whole, const std::vector<uint32_t> &image, int w, int h, const FrameTiles &changed);
