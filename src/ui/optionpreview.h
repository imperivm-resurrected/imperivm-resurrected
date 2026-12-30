// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include "ui/optionsui_view.h"

namespace optionsui {

// Whether what the option does can be shown: the ones that change something seen in a game.
bool HasPreview(int id);
// A preview that moves is on the screen, which is then painted at its own pace and not 30 times a second.
bool PreviewMoving();
// A small scene with the option as it is set in `v`, made of the game's own pictures. They are read the first time, meanwhile the box
// stays dark.
void PaintPreview(ui::Painter &p, int x, int y, int w, int h, int id, const Values &v);
// What the wheel and Space do, moving: `modern`, the wheel zooms and Space goes to the next hero, else as in the original game.
void PaintWayPreview(ui::Painter &p, int x, int y, int w, int h, bool modern);
// Alt and a click marking a point of the map, moving; with `off` the click leaves no mark.
void PaintPingPreview(ui::Painter &p, int x, int y, int w, int h, bool off);

}
