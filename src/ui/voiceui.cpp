// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/voiceui.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "ui/screenscale.h"
#include "ui/widgets.h"

using namespace ui;

namespace {
bool InSpeaker(double x, double y)
{
	const double off = std::fabs(y - 0.5);
	if (x >= 0.06 && x <= 0.28) return off <= 0.15;
	return x > 0.28 && x <= 0.50 && off <= 0.15 + (x - 0.28) / 0.22 * 0.21;
}

bool InWave(double x, double y, double radius)
{
	const double dx = x - 0.48, dy = y - 0.5;
	return dx > 0 && std::fabs(dy) <= dx * 1.1 && std::fabs(std::sqrt(dx * dx + dy * dy) - radius) <= 0.036;
}

bool InNearWave(double x, double y) { return InWave(x, y, 0.16); }
bool InMidWave(double x, double y) { return InWave(x, y, 0.285); }
bool InFarWave(double x, double y) { return InWave(x, y, 0.41); }

bool InCross(double x, double y)
{
	const double dx = x - 0.76, dy = y - 0.5;
	return std::fabs(dx) <= 0.16 && std::fabs(dy) <= 0.16 && (std::fabs(dx - dy) <= 0.065 || std::fabs(dx + dy) <= 0.065);
}

constexpr int kRowGap = 4, kStripe = 5, kPad = 10, kTop = 230, kLeft = 16, kNameMax = 220, kNameX = kStripe + kPad + kVoiceIcon + 8;
constexpr size_t kRows = 7;
constexpr int kPlate = 225;
Canvas g_canvas;

// The left `width` pixels of the canvas, a little see-through.
void BlendPlate(uint32_t *buf, int w, int h, int left, int top, int width)
{
	width = std::min(width, g_canvas.w);
	for (int y = 0; y < g_canvas.h && top + y < h; y++) {
		const uint32_t *from = g_canvas.bits + static_cast<size_t>(y) * g_canvas.w;
		uint32_t *to = buf + static_cast<size_t>(top + y) * w + left;
		for (int x = 0; x < width; x++) {
			const uint32_t rb = ((from[x] & 0xff00ff) * kPlate + (to[x] & 0xff00ff) * (255 - kPlate)) >> 8;
			const uint32_t g = ((from[x] & 0x00ff00) * kPlate + (to[x] & 0x00ff00) * (255 - kPlate)) >> 8;
			to[x] = OpacityOver(to[x], kPlate) | (rb & 0xff00ff) | (g & 0x00ff00);
		}
	}
}

COLORREF ColorOf(uint32_t rgb) { return RGB((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255); }
}

void PaintVoiceIcon(Painter &p, int x, int cy, VoiceMark mark, COLORREF ink, int level, int size)
{
	const int y = cy - size / 2;
	p.Shape(x, y, size, size, InSpeaker, ink);
	if (mark == VoiceMark::Muted) {
		p.Shape(x, y, size, size, InCross, ink);
		return;
	}
	// A voice brought up to the usual loudness is around 65 or 70 (voice::Leveler), and the ends of its words under 50.
	const int waves = mark == VoiceMark::Idle ? 3 : level < 0 ? 1 + static_cast<int>(GetTickCount() / 260 % 3) : level >= 66 ? 3 : level >= 52 ? 2 : level >= 34 ? 1 : 0;
	if (waves > 0) p.Shape(x, y, size, size, InNearWave, ink);
	if (waves > 1) p.Shape(x, y, size, size, InMidWave, ink);
	if (waves > 2) p.Shape(x, y, size, size, InFarWave, ink);
}

namespace {
constexpr int kLineGap = 6;

std::string LineNames(const std::vector<VoiceSpeaker> &speakers)
{
	std::string names;
	for (const VoiceSpeaker &who : speakers) names += (names.empty() ? "" : ", ") + who.name;
	return names;
}
}

int VoiceLineWidth(Painter &p, const std::vector<VoiceSpeaker> &speakers, int room)
{
	if (speakers.empty() || room < kVoiceIcon) return 0;
	p.Font(1);
	p.raw = true;
	const int names = p.TextWidth(LineNames(speakers)) + 2;
	p.raw = false;
	return std::min(room, kVoiceIcon + kLineGap + names);
}

void PaintVoiceLine(Painter &p, int x, int y, int w, int h, const std::vector<VoiceSpeaker> &speakers)
{
	if (speakers.empty() || w < kVoiceIcon) return;
	// The player's microphone, just turned off, with nobody else talking.
	const bool muted = speakers.size() == 1 && speakers[0].muted;
	int level = -1;
	for (const VoiceSpeaker &who : speakers) level = std::max(level, who.level);
	PaintVoiceIcon(p, x, y + h / 2, muted ? VoiceMark::Muted : VoiceMark::Talking, muted ? pal::redText : pal::text, level);
	p.Font(1);
	p.raw = true;
	// Too low for two lines, as in PaintVoiceList.
	p.Text(x + kVoiceIcon + kLineGap, y + h / 2 - 7, w - kVoiceIcon - kLineGap, 14, LineNames(speakers), pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOCLIP);
	p.raw = false;
}

int VoiceRowWidth(Painter &p, const VoiceSpeaker &who)
{
	const bool raw = p.raw;
	p.raw = true;
	p.Font(1);
	const int name = std::min(kNameMax, p.TextWidth(who.name) + 2);
	p.raw = raw;
	return kNameX + name + kPad;
}

void PaintVoiceRow(Painter &p, int x, int y, int w, const VoiceSpeaker &who)
{
	const bool raw = p.raw;
	p.raw = true;
	p.Font(1);
	p.Fill(x, y, w, kVoiceRowH, pal::panel);
	p.Fill(x, y, kStripe, kVoiceRowH, ColorOf(who.rgb));
	PaintVoiceIcon(p, x + kStripe + kPad, y + kVoiceRowH / 2, who.muted ? VoiceMark::Muted : VoiceMark::Talking,
		who.muted ? pal::redText : who.alone ? pal::caption : pal::text, who.level);
	// A box too low for two lines of any size, or a long name is broken in two (Painter::Text).
	p.Text(x + kNameX, y + kVoiceRowH / 2 - 7, w - kNameX - kPad, 14, who.name, who.alone ? pal::caption : pal::text,
		DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOCLIP);
	p.raw = raw;
}

void PaintVoiceList(uint32_t *buf, int w, int h, const std::vector<VoiceSpeaker> &speakers)
{
	const float s = ScreenViewFor(w, h).s;
	int y = static_cast<int>(kTop * s);
	for (size_t i = 0; i < speakers.size() && i < kRows; i++) {
		PanelRender r(g_canvas, buf, w, h);
		if (!r.Begin(kNameX + kNameMax + kPad, kVoiceRowH, 0, false, s)) return;
		Painter &p = r.p;
		const int rowW = VoiceRowWidth(p, speakers[i]);
		PaintVoiceRow(p, 0, 0, rowW, speakers[i]);
		GdiFlush();
		// Only as wide as the name.
		const int left = static_cast<int>(kLeft * s), right = std::min(w, left + p.S(rowW));
		BlendPlate(buf, w, h, left, y, right - left);
		y += static_cast<int>((kVoiceRowH + kRowGap) * s);
	}
}
