// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

namespace ui {

struct Painter;

// A block of something still on its way from the league, Steam or GameBanana: a dark fill with a lighter band that sweeps across the
// whole screen, so every block on it shimmers together. The screens draw the shape of what will come with these, never a loading text.
// The screen must keep drawing frames while they show.
void PaintSkeleton(Painter &p, int x, int y, int w, int h);
// The same with the loading circle in its middle, in the place of a picture that is being read or drawn.
void PaintLoading(Painter &p, int x, int y, int w, int h);

}
