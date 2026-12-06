// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include "check.h"

#include <string>

#include "ui/backdropsource.h"

using namespace ui;

namespace {

// Counts the reads the choice asks for, and says whether each one works.
struct Loads {
	int theme = 0, brand = 0;
	bool themeOk = true, brandOk = true;
	BackdropSource Resolve(BackdropChoice &c, const BackdropKey &key, bool &decided)
	{
		return c.Resolve(key, [&] { theme++; return themeOk; }, [&] { brand++; return brandOk; }, decided);
	}
};

BackdropKey Key(const wchar_t *file, uint64_t mtime = 1, uint64_t size = 100)
{
	BackdropKey k;
	k.file = file;
	k.mtime = mtime;
	k.size = size;
	return k;
}

void ThemeWinsWhenItReads()
{
	BackdropChoice c;
	Loads l;
	bool decided = false;
	CHECK(l.Resolve(c, Key(L"caesar\\backdrop.jpg"), decided) == BackdropSource::kTheme);
	CHECK(decided);
	CHECK_EQ(l.theme, 1);
	CHECK_EQ(l.brand, 0);
}

void NoThemeBackdropIsTheBrandsAndTheThemeIsNeverRead()
{
	BackdropChoice c;
	Loads l;
	bool decided = false;
	CHECK(l.Resolve(c, BackdropKey(), decided) == BackdropSource::kBrand);
	CHECK_EQ(l.theme, 0);
	CHECK_EQ(l.brand, 1);
}

void NothingReadsIsFlat()
{
	BackdropChoice c;
	Loads l;
	l.brandOk = false;
	bool decided = false;
	CHECK(l.Resolve(c, BackdropKey(), decided) == BackdropSource::kFlat);
}

// The read of a frame is never repeated: the same file, however many frames and however many times the theme is applied again, is read once.
void TheChoiceIsMadeOnceAndKept()
{
	BackdropChoice c;
	Loads l;
	bool decided = false;
	l.Resolve(c, Key(L"a.jpg"), decided);
	for (int frame = 0; frame < 1000; frame++) {
		CHECK(l.Resolve(c, Key(L"a.jpg"), decided) == BackdropSource::kTheme);
		CHECK(!decided);
	}
	CHECK_EQ(l.theme, 1);
	CHECK_EQ(l.brand, 0);
}

// A picture that failed falls back to the brand's for good: not tried again until the file or the theme changes.
void AFailedLoadIsStickyUntilTheFileChanges()
{
	BackdropChoice c;
	Loads l;
	l.themeOk = false;
	bool decided = false;
	CHECK(l.Resolve(c, Key(L"a.jpg"), decided) == BackdropSource::kBrand);
	for (int frame = 0; frame < 1000; frame++) CHECK(l.Resolve(c, Key(L"a.jpg"), decided) == BackdropSource::kBrand);
	CHECK_EQ(l.theme, 1);
	CHECK_EQ(l.brand, 1);
	// The package is updated (another size or write time): the theme's picture is tried again, and now reads.
	l.themeOk = true;
	CHECK(l.Resolve(c, Key(L"a.jpg", 2, 100), decided) == BackdropSource::kTheme);
	CHECK(decided);
	CHECK_EQ(l.theme, 2);
	// Another theme.
	l.themeOk = false;
	CHECK(l.Resolve(c, Key(L"b.jpg"), decided) == BackdropSource::kBrand);
	CHECK_EQ(l.theme, 3);
}

void ThemeChangeAndBackToDefault()
{
	BackdropChoice c;
	Loads l;
	bool decided = false;
	CHECK(l.Resolve(c, Key(L"a.jpg"), decided) == BackdropSource::kTheme);
	CHECK(l.Resolve(c, BackdropKey(), decided) == BackdropSource::kBrand);
	CHECK(decided);
	CHECK(l.Resolve(c, Key(L"a.jpg"), decided) == BackdropSource::kTheme);
	CHECK(decided);
	CHECK_EQ(l.theme, 2);
	CHECK_EQ(l.brand, 1);
}

void SizesAreKeptSoTwoOfThemDoNotScaleEveryFrame()
{
	SizeCache<int> cache;
	int scaled = 0;
	// The main menu at the game's frame and a screen at its canvas, a pixel apart, alternate for many frames.
	for (int frame = 0; frame < 500; frame++) {
		for (const auto &size : {std::make_pair(1920, 1080), std::make_pair(1921, 1080)}) {
			if (!cache.Find(size.first, size.second)) {
				cache.Add(size.first, size.second) = 1;
				scaled++;
			}
		}
	}
	CHECK_EQ(scaled, 2);
	// A resize brings a third size: the oldest goes, the cache stays small.
	cache.Add(2560, 1440) = 1;
	CHECK_EQ(cache.Count(), 2u);
	CHECK(cache.Find(2560, 1440) != nullptr);
	cache.Clear();
	CHECK(cache.Find(2560, 1440) == nullptr);
}

void TheSourceIsReportedOncePerChangePerScreen()
{
	BackdropReport r;
	int lines = 0;
	for (int frame = 0; frame < 1000; frame++) {
		if (r.Changed("options", BackdropSource::kTheme)) lines++;
		if (r.Changed("multiplayer", BackdropSource::kTheme)) lines++;
	}
	CHECK_EQ(lines, 2);
	// The theme is switched off: each screen says so once.
	for (int frame = 0; frame < 1000; frame++) {
		if (r.Changed("options", BackdropSource::kBrand)) lines++;
		if (r.Changed("multiplayer", BackdropSource::kBrand)) lines++;
	}
	CHECK_EQ(lines, 4);
	CHECK(r.Changed("options", BackdropSource::kTheme));
	CHECK_EQ(std::string(BackdropSourceName(BackdropSource::kFlat)), std::string("flat"));
	CHECK_EQ(std::string(BackdropSourceName(BackdropSource::kGame)), std::string("game"));
}

}

int main()
{
	ThemeWinsWhenItReads();
	NoThemeBackdropIsTheBrandsAndTheThemeIsNeverRead();
	NothingReadsIsFlat();
	TheChoiceIsMadeOnceAndKept();
	AFailedLoadIsStickyUntilTheFileChanges();
	ThemeChangeAndBackToDefault();
	SizesAreKeptSoTwoOfThemDoNotScaleEveryFrame();
	TheSourceIsReportedOncePerChangePerScreen();
	return test::Summary("backdropsource");
}
