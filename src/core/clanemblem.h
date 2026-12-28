// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

// A clan's emblem: a shape, a field in two colours, a rim and up to kClanLayers symbols over it, each placed, stretched and turned at will.
// It travels as a short text ("1|romano|banda|d9b04a|b3161b|6e1220|aguila,f1eee8,0,0,100,0,0") that the server checks and every game
// draws the same; a symbol's height, opacity and style follow only when they are not the usual ones. Colours are 0xRRGGBB; the pieces are indices into core/clanemblem_data.h.
constexpr int kClanLayers = 32;
constexpr int kClanMaxX = 80, kClanMaxY = 90, kClanMinSize = 3, kClanMaxSize = 400, kClanMaxTurn = 180, kClanMinOpacity = 5;
constexpr size_t kClanCodeSize = 2000;

// Raised casts a shadow on what is under it; Cut paints nothing and opens a hole to the field in the symbols below.
enum class ClanStyle { Raised, Flat, Cut };

struct ClanLayer {
	int symbol = 0;
	uint32_t ink = 0xf1eee8;
	// From the shape's centre, in hundredths of its width; the sizes in percent, the turn in degrees clockwise.
	int x = 0, y = 0, wide = 100, high = 100, turn = 0, opacity = 100;
	bool flip = false;
	ClanStyle style = ClanStyle::Raised;
};
bool operator==(const ClanLayer &a, const ClanLayer &b);

// The metal its symbols are cast in instead of their colours, a prize of the clan's level.
enum class ClanMetal { None, Silver, Gold, Purple };

struct ClanEmblem {
	int shape = 0, field = 0;
	uint32_t rim = 0xc3c9cd, a = 0x4b5157, b = 0x4b5157;
	std::vector<ClanLayer> layers;
	// Not written by ClanEmblemCode: the clan wears it, and it is no part of its emblem.
	ClanMetal metal = ClanMetal::None;
};
bool operator==(const ClanEmblem &a, const ClanEmblem &b);

// False, and `out` left as the plain one, for a code that is damaged or of a later version.
bool ParseClanEmblem(const std::string &code, ClanEmblem &out);
std::string ClanEmblemCode(const ClanEmblem &e);
// The code of the same emblem in a metal, for this game's own screens: the server knows nothing of it.
std::string ClanEmblemIn(const std::string &code, ClanMetal metal);
// A bare grey shield, what a clan wears when its emblem cannot be drawn or the team took it away.
ClanEmblem PlainClanEmblem();
// One drawn by lot whose symbols read on both colours of its field; the same for the same seed.
ClanEmblem RandomClanEmblem(uint32_t seed);

// The colours offered for the field and the symbols, and the metals of the rim. Any other can be picked too.
constexpr uint32_t kClanInks[14] = {0xb3161b, 0x6e1220, 0xc8641e, 0xd9a53a, 0xf1eee8, 0xa9adb0, 0x4b5157, 0x171514, 0x6b4a2c, 0x3f6b35, 0x1d6f6a, 0x2f5fb0, 0x1b2c54, 0x5d2f7d};
constexpr uint32_t kClanRims[4] = {0xd9b04a, 0xc3c9cd, 0xb3713a, 0x5a5f64};

// How well two colours tell apart, from 1 to 21 (the contrast ratio of the web's guidelines).
double ClanContrast(uint32_t a, uint32_t b);
// A colour as it is written, "D9A03A": what of something typed or pasted can be one ("#d9a03a" too), at most six digits; and the colour it
// is, false until it has the six, or three for the short form.
std::string ClanHexTyped(const std::string &typed);
bool ClanHexColour(const std::string &hex, uint32_t &rgb);
std::string ClanHexText(uint32_t rgb);
uint32_t ClanShade(uint32_t c, double part);
uint32_t ClanTint(uint32_t c, double part);

// Where a layer is taken by: its corners clockwise from the top left, which keep its proportions, the middles of its sides from the top
// one on, and the knob that turns it.
enum ClanHandle { kClanCorner, kClanSide = 4, kClanKnob = 8, kClanHandles };
struct ClanSpot {
	double x, y;
};
// In the units of the box (100 x 120). Around a thin layer they keep clear of each other.
void ClanLayerHandles(const ClanEmblem &e, const ClanLayer &l, ClanSpot out[kClanHandles]);

// The frames round an emblem: what a clan earns with its level, and the conqueror's with a month's war.
enum class ClanFrame { None, Bronze, Silver, Gold, Iron, Purple, Conqueror, Eagle };
constexpr int kClanFrames = 8;
