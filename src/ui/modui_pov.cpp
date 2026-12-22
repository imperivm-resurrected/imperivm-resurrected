// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/spectatorpov.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

#include "game/bigmap.h"
#include "game/controls.h"
#include "game/playerpov_capture.h"
#include "game/worldzoom.h"
#include "net/spectator.h"
#include "ui/modui_internal.h"

using namespace modui_impl;

SpectatorPovPicture SpectatorPovPrepare(int width, int height)
{
	SpectatorPovPicture picture;
	PlayerPovView view;
	if (width <= 0 || height <= 0 || !SpectatorFollowPov(view) || (!WorldZoomCameraOn() && view.wholeMap != BigMapShown())) return picture;
	SpectatorState state;
	if (!SpectatorControls(state) || state.follow != view.player || state.followPaused || state.busy) return picture;
	picture.width = width;
	picture.height = height;
	picture.rgb = state.followRgb;
	// The strategic map and the camera share the points of the map, but not what is around it.
	const bool sameScreen = view.strategicMap == BigMapShown();
	auto project = [width, height, sameScreen](const PovPoint &point) {
		SpectatorPovPicture::Point pixel;
		if ((point.space == PovSpace::Hud && !sameScreen) || !PlayerPovScreenPoint(point, width, height, pixel.x, pixel.y)) return SpectatorPovPicture::Point{};
		return pixel;
	};
	picture.cursor = project(view.cursor);
	picture.dragStart = project(view.dragStart);
	for (const PlayerPovClick &click : view.clicks) {
		if (click.clock > view.clock || view.clock - click.clock >= kPovClickMs) continue;
		const auto at = project(click.point);
		const auto &point = click.point;
		std::wstring command = point.space == PovSpace::Bar && point.command ? W(ControlsPovCommandName(point.command)) : L"";
		if (at.x < 0 && command.empty()) continue;
		picture.clicks.push_back({at, click.button, view.clock - click.clock, std::move(command)});
	}
	picture.units.reserve(view.selection.size());
	for (uint16_t handle : view.selection) {
		SpectatorPovPicture::Point at;
		if (PlayerPovUnitScreen(handle, width, height, at.x, at.y)) picture.units.push_back(at);
	}
	return picture;
}

namespace {
constexpr int kRingWidth = 22, kRingHeight = 10;

bool InSelectionRing(double x, double y)
{
	// The inner ellipse sits one design pixel inside the outer ellipse on all four sides.
	return InUnitEllipse(x, y) && !InUnitEllipse((x * kRingWidth - 1) / (kRingWidth - 2), (y * kRingHeight - 1) / (kRingHeight - 2));
}

void DrawSelection(uint32_t *buf, int width, int height, const std::vector<SpectatorPovPicture::Point> &units, float scale, COLORREF ink, COLORREF shadow)
{
	if (units.empty()) return;
	const int w = static_cast<int>(kRingWidth * scale + 0.5f), h = static_cast<int>(kRingHeight * scale + 0.5f);
	const auto ring = CachedShapeMask(InSelectionRing, w, h);
	Surface surface{buf, width, height, width};
	for (const auto &unit : units) {
		const int left = unit.x - w / 2, top = unit.y - h / 2;
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++) {
				const uint8_t coverage = ring[y * w + x];
				if (!coverage) continue;
				const float alpha = coverage / 255.0f;
				surface.Blend(left + x, top + y + 1, shadow, 0.55f * alpha);
				surface.Blend(left + x, top + y, ink, 0.9f * alpha);
			}
		}
	}
}

void DrawCommandName(uint32_t *buf, int width, int height, const SpectatorPovPicture::Click &click, float s)
{
	if (!g_spec.text.Ensure(400, 64)) return;
	EnsureFonts(s);
	SelectObject(g_spec.text.dc, g_fonts[3]);
	SIZE size = {};
	if (!GetTextExtentPoint32W(g_spec.text.dc, click.command.data(), static_cast<int>(click.command.size()), &size)) return;
	const float pad = 6 * s, gap = 12 * s;
	const float w = std::min({static_cast<float>(width), 400.0f, size.cx + 2 * pad + 1});
	const float h = std::min(static_cast<float>(height), 22 * s);
	const float anchorX = click.at.x >= 0 ? static_cast<float>(click.at.x) : width / 2.0f;
	const float anchorY = click.at.x >= 0 ? static_cast<float>(click.at.y) : static_cast<float>(height);
	const float x = std::clamp(anchorX - w / 2, 0.0f, width - w);
	const float y = std::clamp(anchorY < h + gap ? anchorY + gap : anchorY - h - gap, 0.0f, height - h);
	FillRound(buf, width, height, x, y, w, h, 3 * s, pal::panel, 0.93f);
	DrawLabel(buf, width, height, click.command, x + pad, y, w - 2 * pad, h, DT_CENTER | DT_END_ELLIPSIS, pal::text, 1);
}
}

void SpectatorPovDraw(uint32_t *buf, int width, int height, const SpectatorPovPicture &picture)
{
	if (!buf || width <= 0 || height <= 0 || width != picture.width || height != picture.height) return;
	const float s = ScreenViewFor(width, height).s;
	const COLORREF dark = RGB(21, 18, 15), light = RGB(255, 250, 237);
	const COLORREF player = RGB((picture.rgb >> 16) & 255, (picture.rgb >> 8) & 255, picture.rgb & 255);
	DrawSelection(buf, width, height, picture.units, s, light, dark);
	const auto &pointer = picture.cursor;
	const auto &start = picture.dragStart;
	if (start.x >= 0 && pointer.x >= 0) {
		const int left = std::min(start.x, pointer.x), top = std::min(start.y, pointer.y);
		const int w = std::abs(start.x - pointer.x), h = std::abs(start.y - pointer.y);
		if (w > 2 && h > 2) {
			StrokeRound(buf, width, height, left - 1.0f, top - 1.0f, w + 2.0f, h + 2.0f, 0, 3 * s, dark, 0.85f);
			StrokeRound(buf, width, height, static_cast<float>(left), static_cast<float>(top), static_cast<float>(w), static_cast<float>(h), 0, s, light, 0.95f);
		}
	}
	const SpectatorPovPicture::Click *latestCommand = nullptr;
	for (const auto &click : picture.clicks) {
		if (!click.command.empty() && (!latestCommand || latestCommand->age >= click.age)) latestCommand = &click;
		if (click.at.x < 0) continue;
		const float elapsed = static_cast<float>(click.age) / kPovClickMs;
		const float radius = (7 + 13 * elapsed) * s, alpha = 1.0f - elapsed;
		auto ring = [&](float r, COLORREF color, float thickness) {
			StrokeRound(buf, width, height, click.at.x - r, click.at.y - r, 2 * r, 2 * r, r, thickness, color, alpha);
		};
		const bool right = click.button == PovClick::Right;
		const COLORREF ink = right ? RGB(255, 204, 93) : light;
		ring(radius + s, dark, 4 * s);
		ring(radius, ink, 2 * s);
		if (right) ring(radius - 4 * s, ink, 1.5f * s);
	}
	if (latestCommand) DrawCommandName(buf, width, height, *latestCommand, s);
	if (pointer.x < 0) return;
	// The tip stays at the remote hotspot. The player's colour sits inside a high-contrast arrow on both light and dark terrain.
	static const std::vector<std::vector<ShapePoint>> arrow = {{{0, 0}, {0, 19}, {4.4f, 15}, {7.4f, 21}, {11, 19.3f}, {8, 13.5f}, {14, 13.5f}}};
	FillShape(buf, width, height, arrow, static_cast<float>(pointer.x), static_cast<float>(pointer.y), s, dark, 1);
	FillShape(buf, width, height, arrow, pointer.x + 1.3f * s, pointer.y + 3.3f * s, 0.72f * s, light, 1);
	FillTriangle(buf, width, height, pointer.x + 3 * s, pointer.y + 7 * s, pointer.x + 3 * s, pointer.y + 14 * s,
		pointer.x + 7.5f * s, pointer.y + 11.5f * s, player, 1);
}
