// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "ui/brandart.h"
#include "ui/loading.h"
#include "ui/screenscale.h"
#include "ui/widgets.h"

namespace ui {

// What the full screens stand on (ui/backdropsource.h): the theme's backdrop, else the engraved map of the brand, cover-scaled to the canvas; false when
// neither reads. `screen` names the caller in the debug log (`ui: backdrop source=<theme|brand|flat> screen=<name>`, once per change). The render thread only.
bool PaintBackdrop(Canvas &canvas, const char *screen);
// The brand's engraved map as it is on disk, whatever the theme; nullptr when it is missing. The full screens paint on one thread, which is the one for this.
const Picture *BackdropPicture();

// The theme's own backdrop (ui/theme.h), cover-scaled to w x h as 0x00RRGGBB, kept until the size or the theme changes; null when the theme in use has
// none or it is unreadable. The render thread only. For the screens that paint over the game's frame and not over a canvas of their own (the main menu).
const std::vector<uint32_t> *ThemeBackdropPixels(int w, int h);
// The size of the picture ThemeBackdropPixels scaled (what a fraction of the picture, like theme.json's scroll rect, is a fraction of); false when it gave none.
bool ThemeBackdropSize(int &w, int &h);

// Starts a frame on the whole screen, in the units of `view`, with the backdrop (or the page colour without it) under everything. `screen` as in PaintBackdrop.
bool BeginFullScreen(PanelRender &r, const ScreenView &view, const char *screen);

// A premultiplied picture over the canvas at a canvas pixel, without a bitmap made for it. False where only GDI can keep to the clipping.
bool BlendPixels(HDC dc, int x, int y, const uint32_t *from, int w, int h);

// A card of the full screens: the panel colour over the backdrop, a little see-through, with a hairline.
void PaintGlassCard(Painter &p, int x, int y, int w, int h, BYTE opacity = 224);
// A colour over what is painted there, for something that is not to be had yet.
void PaintVeil(ui::Painter &p, int x, int y, int w, int h, COLORREF c, BYTE opacity);

// `rows` rows `rowH` tall from (x, y), `w` wide, like the table that will fill them: a bar in each column, given as where its text
// starts and how wide the column is.
void PaintSkeletonRows(Painter &p, int x, int y, int w, int rowH, int rows, const std::vector<std::pair<int, int>> &columns);

// The brand's isotype `h` tall, centred on (cx, cy), blended at `alpha` (0-255) over what is there: the mark of a missing picture.
// Nothing is drawn when brand/isotype.png is missing.
void PaintIsotype(Painter &p, int cx, int cy, int h, int alpha);

// The full screens' type is larger than the shared set: UseScreenFonts puts it in the painter, UseSharedFonts gives the shared set back
// for the dialogs and menus over the screen, whose boxes are sized for it.
void UseScreenFonts(Painter &p);
void UseSharedFonts(Painter &p);

constexpr int kHeaderButtonH = 44;

struct GhostButton {
	std::string label;
	int action = 0;
	bool arrow = false;
	bool enabled = true;
	// The one the screen asks for: filled.
	bool strong = false;
};

// The arrow of the buttons that go back, with its gap before the label: kBackArrowW wide, centred on `cy`.
constexpr int kBackArrowW = 22;
void PaintBackArrow(Painter &p, int x, int cy, COLORREF ink);

int GhostButtonWidth(Painter &p, const std::string &label, bool arrow);
// A button with only its outline, for the actions that leave a screen rather than act in it, and for the second action beside a main
// one; `arrow` points back.
void PaintGhostButton(Painter &p, int x, int y, int w, int h, const std::string &label, int action, bool arrow, bool enabled, int mx, int my, int arg = 0);
// The outlined buttons at the top right of a full screen, in the order given; returns where the leftmost one starts.
int PaintHeaderActions(Painter &p, const ScreenLayout &l, const std::vector<GhostButton> &buttons, int mx, int my);
// The big title at the top left, with the tabs on its baseline, all before `right`: a long title gives way to the tabs and ends in an
// ellipsis. It needs the screen's fonts (UseScreenFonts). Returns where the title and its tabs end.
int PaintScreenTitle(Painter &p, const ScreenLayout &l, const std::string &title, const std::vector<TabSpec> &tabs, int right, int mx, int my);
// The caption line under the title.
void PaintScreenInfo(Painter &p, const ScreenLayout &l, const std::string &text, COLORREF color = pal::caption);

// The windows over a running game keep their size and the map around them, with the look of the full screens but no backdrop.
// BeginWindow copies the current game frame into the canvas before the window is painted.
bool BeginWindow(PanelRender &r, int designW, int designH, int margin = 24, float forceScale = 0.0f, bool dimBackdrop = true);
// Its end, in place of End, over a frame that has nothing in `cleared` because the map goes under it on the card: `paint` paints it again
// over white, which tells how much of each pixel is the window's, and the map shows through the rest. `shape`
// tells one look of the window from another.
void EndWindowThrough(PanelRender &r, const RECT &cleared, uint32_t shape, const std::function<void(PanelRender &)> &paint);
// The whole window as one solid card, which hides the game's own dialog under it.
void PaintWindowCard(Painter &p, int w, int h);
// A window's title: League Gothic, uppercase, `size` pixels, at the left of its box; returns how wide it came out.
int PaintWindowTitle(Painter &p, int x, int y, int w, int h, const std::string &title, int size = 44, int letterSpacing = 1);
// The header of a window, `height` tall: the title, the caption under it, the tabs on the title's baseline before `right` (0: the
// window's margin) and a hairline under all. Returns where the content can start.
int PaintWindowHeading(Painter &p, int w, const std::string &title, const std::string &caption = std::string(), const std::vector<TabSpec> &tabs = {},
	int right = 0, int mx = -10000, int my = -10000, int height = kWindowHeaderH, int letterSpacing = 1);
// A section's name inside a card or a dialog: small red capitals, as the cards of the full screens title theirs.
void PaintSectionLabel(Painter &p, int x, int y, int w, int h, const std::string &text);

}
