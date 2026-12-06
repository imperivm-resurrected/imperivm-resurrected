// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#define NOMINMAX
#include <windows.h>

#include <memory>
#include <vector>

#include "core/helpdoc.h"
#include "ui/uikit.h"

namespace tipsui {

struct View {
	std::shared_ptr<const std::vector<Tip>> tips;
	int index = 0;
	int mouseX = -10000, mouseY = -10000;
};

enum Action { kActNone = 0, kActPrevious, kActNext, kActClose };

// The help screen's window and look (ui/helpui_view.h), a little smaller: a tip is a few lines.
constexpr int kScreenW = 940, kScreenH = 560;

void PaintTipsScreen(ui::Painter &p, const View &v);

}
