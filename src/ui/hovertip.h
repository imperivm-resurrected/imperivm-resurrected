// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include "game/controls.h"
#include "ui/uikit.h"

#include <string>

// What an option does, in the box of a patron's laurel (PaintTipBox), once the mouse rests on the option for a moment.
// A screen calls HoverTip for each option as it paints it and PaintHoverTip after everything else, so nothing covers the box.
void HoverTip(ui::Painter &p, int x, int y, int w, int h, int mx, int my, const std::string &title, const std::string &text);
// The name of a button and, drawn after it, the keys that do the same.
void HoverTip(ui::Painter &p, int x, int y, int w, int h, int mx, int my, const std::string &name, ControlKey keys);
// Nothing to explain in this frame: a menu or a dialog is open over the options.
void ClearHoverTip();
void PaintHoverTip(ui::Painter &p, int screenW, int screenH);
