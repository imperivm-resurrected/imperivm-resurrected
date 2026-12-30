// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstddef>
#include <cstdint>

// The programs of the graphics card, one for each file of app/shaders/, compiled beforehand (tools/gen-shaders.js): the compiler is a
// library that Windows 8.0 does not bring, and the mod would not load without it.
enum class Shader { kScreen, kQuad, kStrip, kFoam, kSprite, kSeen, kFog, kZone, kArmy, kClose, kRoute, kDot };

struct ShaderCode {
	const uint8_t *data;
	size_t size;
};
ShaderCode VertexShader(Shader shader);
ShaderCode PixelShader(Shader shader);
