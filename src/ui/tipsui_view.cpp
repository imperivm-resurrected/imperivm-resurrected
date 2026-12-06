// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/tipsui_view.h"

#include <algorithm>
#include <set>
#include <string>

#include "i18n/tr.h"
#include "ui/fullscreen.h"
#include "ui/widgets.h"

using namespace ui;

namespace tipsui {
namespace {

// The side bar, the divider and the Close button of the help screen, and its page at the right.
constexpr int kMargin = 24, kTop = 92, kPaneBottom = kScreenH - 28, kCloseH = 38, kCloseY = kPaneBottom - kCloseH;
constexpr int kNavX = 24, kNavW = 240, kNavRowH = 30, kDividerX = 280;
constexpr int kPaneX = 296, kPaneW = kScreenW - kMargin - kPaneX;
constexpr int kCounterY = 100, kCounterH = 26, kSourceY = 128, kSourceH = 22, kTextY = 164, kButtonW = 150, kButtonGap = 12;

// The source of each tip is said only when the list mixes sources: a tag on every tip of the game's own would only be noise.
constexpr bool kTagWhenSingleSource = false;

bool MixesSources(const std::vector<Tip> &tips)
{
	std::set<std::string> sources;
	for (const Tip &t : tips) sources.insert(t.source);
	return sources.size() > 1;
}

void PaintNav(Painter &p, const View &v, int count)
{
	p.Fill(kNavX, kTop + 8, kNavW, kNavRowH, pal::selected);
	p.Font(1);
	p.Text(kNavX + 12, kTop + 8, kNavW - 70, kNavRowH, Tr("Tips"), pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	p.Font(3);
	p.Text(kNavX + kNavW - 58, kTop + 8, 46, kNavRowH, std::to_string(count), pal::caption, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
	p.Fill(kNavX, kCloseY - 8, kNavW, 1, pal::lineStrong);
	p.Button(kNavX, kCloseY, kNavW, kCloseH, Tr("Close"), kActClose, 0, v.mouseX, v.mouseY);
}

void PaintTip(Painter &p, const View &v, const Tip &tip, int index, int count)
{
	p.Font(4);
	p.TextCaps(kPaneX, kCounterY, kPaneW, kCounterH, TrFmt("Tip %s of %s", {std::to_string(index + 1), std::to_string(count)}), pal::redText,
		DT_LEFT | DT_VCENTER | DT_SINGLELINE, 2);
	if (kTagWhenSingleSource || MixesSources(*v.tips)) {
		p.Font(0);
		p.Text(kPaneX, kSourceY, kPaneW, kSourceH, tip.source.empty() ? Tr("Base game") : tip.source, pal::caption, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	}
	p.Fill(kPaneX, kTextY - 12, kPaneW, 1, pal::hairline);
	p.Font(0);
	p.TextWrapped(kPaneX, kTextY, kPaneW, kCloseY - kTextY - 16, tip.text, pal::body);
}

}

void PaintTipsScreen(Painter &p, const View &v)
{
	// The tips are the files' own words, not keys of the translations; the screen's own texts go through Tr by hand.
	p.raw = true;
	PaintWindowCard(p, kScreenW, kScreenH);
	PaintWindowHeading(p, kScreenW, Tr("Help"));
	p.Fill(kDividerX, kTop + 4, 1, kPaneBottom - kTop - 4, pal::hairline);
	const int count = v.tips ? static_cast<int>(v.tips->size()) : 0;
	PaintNav(p, v, count);
	if (count == 0) {
		p.Font(0);
		p.TextWrapped(kPaneX, kTextY, kPaneW, 60, Tr("There are no tips for this language."), pal::caption);
		p.raw = false;
		return;
	}
	const int index = std::max(0, std::min(v.index, count - 1));
	PaintTip(p, v, (*v.tips)[index], index, count);
	const int x = kPaneX + kPaneW - 2 * kButtonW - kButtonGap;
	p.Button(x, kCloseY, kButtonW, kCloseH, Tr("Previous"), kActPrevious, 0, v.mouseX, v.mouseY);
	p.Button(x + kButtonW + kButtonGap, kCloseY, kButtonW, kCloseH, Tr("Next"), kActNext, 0, v.mouseX, v.mouseY, true, true);
	p.raw = false;
}

}
