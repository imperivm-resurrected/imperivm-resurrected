// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include "check.h"

#include <set>
#include <string>

#include "ui/uikit.h"

using namespace ui;

namespace {

struct Pinned {
	const char *name;
	COLORREF value;
	COLORREF current;
};

// The look of the interface with no theme chosen, written out a second time on purpose: a change here has to be a change of the look, said in
// the commit, and not a side effect of an edit to core/palette.h or the theme code.
const Pinned kPinned[] = {
	{"bg", RGB(0x12, 0x11, 0x10), pal::bg}, {"panel", RGB(0x18, 0x15, 0x13), pal::panel}, {"raised", RGB(0x1c, 0x19, 0x17), pal::raised},
	{"selected", RGB(0x21, 0x1c, 0x1a), pal::selected}, {"field", RGB(0x1f, 0x1b, 0x19), pal::field}, {"button", RGB(0x2a, 0x26, 0x24), pal::button},
	{"buttonHover", RGB(0x38, 0x33, 0x2f), pal::buttonHover}, {"shadow", RGB(0x08, 0x08, 0x07), pal::shadow},
	{"hairline", RGB(0x2a, 0x27, 0x25), pal::hairline}, {"edge", RGB(0x33, 0x30, 0x2d), pal::edge}, {"lineStrong", RGB(0x3a, 0x35, 0x32), pal::lineStrong},
	{"edgeHot", RGB(0x5a, 0x55, 0x50), pal::edgeHot}, {"text", RGB(0xf1, 0xee, 0xe8), pal::text}, {"body", RGB(0xd9, 0xd6, 0xcf), pal::body},
	{"textDim", RGB(0xbd, 0xbb, 0xb4), pal::textDim}, {"caption", RGB(0x9e, 0x9b, 0x94), pal::caption}, {"disabled", RGB(0x6f, 0x6b, 0x66), pal::disabled},
	{"onRed", RGB(0xff, 0xff, 0xff), pal::onRed}, {"onLight", RGB(0x12, 0x11, 0x10), pal::onLight}, {"red", RGB(0xc4, 0x16, 0x1c), pal::red},
	{"redPressed", RGB(0x9c, 0x10, 0x16), pal::redPressed}, {"redText", RGB(0xe3, 0x47, 0x4c), pal::redText}, {"redLocked", RGB(0x6e, 0x16, 0x1a), pal::redLocked},
	{"ok", RGB(0x8c, 0xc8, 0x78), pal::ok}, {"bad", RGB(0xe3, 0x47, 0x4c), pal::bad}, {"warn", RGB(0xe6, 0xbe, 0x5a), pal::warn},
	{"well", RGB(0x22, 0x1e, 0x1b), pal::well}, {"wellHover", RGB(0x2e, 0x29, 0x25), pal::wellHover}, {"wellOn", RGB(0x3a, 0x33, 0x2e), pal::wellOn},
};

// What a screen that holds a reference to a colour sees after the colour changes (chatui_view.cpp and others do).
const COLORREF &g_textRef = pal::text;

void DefaultsAreTheLookOfToday()
{
	for (const Pinned &p : kPinned) CHECK_EQ(static_cast<unsigned long>(p.current), static_cast<unsigned long>(p.value));
	CHECK(std::wstring(pal::kFontBody) == L"Archivo");
	CHECK(std::wstring(pal::kFontUi) == L"Archivo");
	CHECK(std::wstring(pal::kFontUiStrong) == L"Archivo SemiBold");
	CHECK(std::wstring(pal::kFontDisplay) == L"League Gothic");
	CHECK(std::wstring(pal::kFontBodyFallback) == L"Georgia");
	CHECK(std::wstring(pal::kFontUiFallback) == L"Segoe UI");
	CHECK(std::wstring(pal::kFontDisplayFallback) == L"Georgia");
}

void EveryColourIsATokenWithItsDefault()
{
	const std::vector<pal::Token> &tokens = pal::Tokens();
	CHECK_EQ(static_cast<int>(tokens.size()), static_cast<int>(sizeof(kPinned) / sizeof(kPinned[0])));
	std::set<std::string> seen;
	for (const pal::Token &t : tokens) {
		CHECK(seen.insert(t.name).second);
		bool found = false;
		for (const Pinned &p : kPinned) {
			if (std::string(p.name) != t.name) continue;
			found = true;
			CHECK_EQ(static_cast<unsigned long>(t.fallback), static_cast<unsigned long>(p.value));
		}
		CHECK(found);
	}
}

void ResetBringsTheDefaultsBack()
{
	pal::red = RGB(1, 2, 3);
	pal::bg = RGB(4, 5, 6);
	CHECK_EQ(static_cast<unsigned long>(g_textRef), static_cast<unsigned long>(RGB(0xf1, 0xee, 0xe8)));
	pal::text = RGB(7, 8, 9);
	CHECK_EQ(static_cast<unsigned long>(g_textRef), static_cast<unsigned long>(RGB(7, 8, 9)));
	pal::ResetColors();
	for (const Pinned &p : kPinned) {
		for (const pal::Token &t : pal::Tokens()) {
			if (std::string(t.name) == p.name) CHECK_EQ(static_cast<unsigned long>(*t.value), static_cast<unsigned long>(p.value));
		}
	}
	CHECK_EQ(static_cast<unsigned long>(g_textRef), static_cast<unsigned long>(RGB(0xf1, 0xee, 0xe8)));
}

void ChangingTheTypefacesMakesNewFonts()
{
	const unsigned before = g_fontGeneration.load();
	FontsChanged();
	CHECK_EQ(g_fontGeneration.load(), before + 1);
}

}

int main()
{
	DefaultsAreTheLookOfToday();
	EveryColourIsATokenWithItsDefault();
	ResetBringsTheDefaultsBack();
	ChangingTheTypefacesMakesNewFonts();
	return test::Summary("palette");
}
