// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>

// The one camera of the map while the continuous zoom draws the world (game/worldzoom.h): a centre C in the game's projected pixels and a
// zoom z in logical pixels per projected pixel, with the map view's centre Mc as the point C is drawn at. A projected point W is drawn at
// Mc + (W - C) * z. Only the whole map of a camera that stretches it has a scale of its own along each axis (zx, zy), so it fills the view.
//
// Every move is a glide of one world point W from where it is on the screen to a point A_end, with z going to a target: with
// k = e^(-dt / tau), z = z_to + (z_from - z_to) k and A = A_end + (A_start - A_end) k, and C follows from W being drawn at A. A wheel
// step keeps the point under the cursor there (A_start = A_end); a move the game asks for brings that point to Mc. A pan shifts W, so it
// moves the camera at once whatever glide is under way. It is a function of the time alone, so the game thread, which moves it, and the
// render thread, which draws it, agree without passing ticks.
// The centre is kept so the map's bounds fill the map view while the camera's footprint fits in them, and in the middle of the map, still, along
// an axis where it does not (its margin is shown black).
// The game thread writes, both threads read; nothing here touches the game.

struct WorldCamSample {
	// The camera is on: the presenter draws the world with it.
	bool on = false;
	float z = 1, cx = 0, cy = 0;
	// What it is drawn at along each axis: z, but for the whole map stretched to the view.
	float zx = 1, zy = 1;
	bool stretched = false;
	// The map view's centre and size, in the game's logical pixels.
	float mcx = 0, mcy = 0, mw = 0, mh = 0;
	// The z that says how far it is, for what shows from afar only: the whole map stretched is far however small the map is.
	float Far() const { return stretched && z > 0.25f ? 0.25f : z; }
};

// The presenter can draw the world (Direct3D at feature level 10_0 or above); set by the render thread.
void WorldCamSetPresenterReady(bool ready);
bool WorldCamPresenterReady();

int64_t WorldCamNow();
// Starts the camera on (cx, cy) at z = 1 for a map view of mw x mh centred on (mcx, mcy). `bounds` are the map's (left, top, right,
// bottom, exclusive); z stays within [zMin, zMax]. With `stretch`, at zMin the whole map fills the view (WorldCamMapZoom).
void WorldCamStart(float mcx, float mcy, float mw, float mh, float cx, float cy, float zMin, float zMax, const float *bounds, int64_t now, bool stretch = false);
// The zMin of a camera that stretches: the whole map fits, and it is below 1 even for a map smaller than the view.
float WorldCamMapZoom(float mw, float mh, const float *bounds);
bool WorldCamWholeMap(float z, float zMin);
// The wheel's target for that camera: from half to twice the game's own z, and never as far as the whole map.
float WorldCamNearTarget(float from, int steps, int speedPercent, float zMin);
// Puts the centre on (cx, cy) and z there, at once.
void WorldCamRestore(float cx, float cy, float z, int64_t now);
// The map view or the map changed under a camera that is on: its frame is set again, the centre kept.
void WorldCamSetFrame(float mcx, float mcy, float mw, float mh, float zMin, const float *bounds, int64_t now);
// The z that `steps` of the wheel (out when negative) go to from z `from`, at a speed in percent. It ends on a whole z when it comes close
// to one, where the ground is drawn pixel by pixel, and a turn through the game's own z, 1, stops there.
float WorldCamWheelTarget(float from, int steps, int speedPercent);
// Glides z to zTo keeping the projected point under (lx, ly) of the screen there. The steps of one turn of the wheel keep the point of the
// first one, even if the hand moves the mouse a little or the map's edge held the centre: out and back in ends where it began.
void WorldCamZoomAt(float lx, float ly, float zTo, int64_t now);
// The same with no glide: it is there now.
void WorldCamZoomNow(float lx, float ly, float zTo, int64_t now);
// Glides the centre to the projected point (wx, wy), z going on to the z it glides to.
void WorldCamGlideTo(float wx, float wy, int64_t now);
// Puts the centre on (wx, wy) at once.
void WorldCamJump(float wx, float wy, int64_t now);
// Moves the camera by (dx, dy) projected pixels at once.
void WorldCamPan(float dx, float dy, int64_t now);
WorldCamSample WorldCamAt(int64_t now);
// The z the current glide ends at, and whether it has ended.
float WorldCamTarget();
bool WorldCamSettled(int64_t now);
void WorldCamStop();
// The centre, in projected pixels, and the z the camera goes to, in thousandths; false while it is off. This, and not the game's view
// (which follows the cursor when the camera is far), is where the player looks.
bool WorldCamView(int64_t now, int &x, int &y, int &zoom);
// What the map view shows, inclusive and not kept in the map's bounds (from far it shows past them); false while the camera is off.
bool WorldCamShown(int64_t now, int rect[4]);
// The projected point drawn at (lx, ly) of the screen.
void WorldCamToWorld(const WorldCamSample &s, float lx, float ly, float &wx, float &wy);
