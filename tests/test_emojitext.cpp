// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <windows.h>

#include "check.h"

#include <string>

#include "core/emojilist.h"
#include "core/emojitext.h"

using emojitext::Any;
using emojitext::LengthAt;
using emojitext::PictureAt;
using emojitext::Pictures;
using emojitext::WithPictures;

static std::wstring FromUtf8(const char *s)
{
	std::wstring w(MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, s, -1, &w[0], static_cast<int>(w.size()));
	w.pop_back();
	return w;
}

int main()
{
	CHECK(!Any(L""));
	CHECK(!Any(L"Hello, \x00bf" L"qu\x00e9 tal? 10:30 \x2026 \x2192 \x2605"));
	CHECK(Any(L"gg \xd83d\xde00"));
	CHECK_EQ(LengthAt(L"a\xd83d\xde00z", 0), size_t(0));
	CHECK_EQ(LengthAt(L"a\xd83d\xde00z", 1), size_t(2));
	// Half of an emoji is none.
	CHECK_EQ(LengthAt(L"\xd83d", 0), size_t(0));
	CHECK_EQ(LengthAt(L"\xde00", 0), size_t(0));
	// The swords with and without the mark of colour, and a sign that is an emoji only with it.
	CHECK_EQ(LengthAt(L"\x2694", 0), size_t(1));
	CHECK_EQ(LengthAt(L"\x2694\xfe0f", 0), size_t(2));
	CHECK_EQ(LengthAt(L"\x2600", 0), size_t(0));
	CHECK_EQ(LengthAt(L"\x2600\xfe0f!", 0), size_t(2));
	// A skin tone, and a family of three joined.
	CHECK_EQ(LengthAt(L"\xd83d\xdc4d\xd83c\xdffd!", 0), size_t(4));
	CHECK_EQ(LengthAt(L"\xd83d\xdc68\x200d\xd83d\xdc69\x200d\xd83d\xdc66 x", 0), size_t(8));
	// A joiner with nothing after it is left out.
	CHECK_EQ(LengthAt(L"\xd83d\xdc68\x200d", 0), size_t(2));
	// A key, a digit with the mark of colour and a digit alone.
	CHECK_EQ(LengthAt(L"1\xfe0f\x20e3", 0), size_t(3));
	CHECK_EQ(LengthAt(L"1\xfe0f", 0), size_t(2));
	CHECK_EQ(LengthAt(L"1 a", 0), size_t(0));
	CHECK(Any(L"a #\xfe0f\x20e3"));
	// A picture of the screens' own is one character.
	CHECK_EQ(LengthAt(L"\xe9a3\xe9a4", 0), size_t(1));
	CHECK_EQ(PictureAt(L"\xe9a3", 0), 3);
	CHECK_EQ(PictureAt(L"a", 0), -1);
	CHECK_EQ(PictureAt(L"", 0), -1);
	CHECK_EQ(Pictures(L"a\xe9a3 b\xe9a4\xe9a5"), 3);
	CHECK(WithPictures(L"a\xe9a3 b\xe9a4\xe9a5!", 2) == L"a\xe9a3 b\xe9a4!");
	CHECK(WithPictures(L"a\xe9a3", 0) == L"a");
	// Every emoji of the list is read as one, whole.
	for (int category = 0; category < kEmojiCategories; category++) {
		int count = 0;
		std::wstring one;
		for (const wchar_t c : FromUtf8(EmojiList(category))) {
			if (c != L' ') {
				one += c;
				continue;
			}
			count++;
			Check(LengthAt(one, 0) == one.size(), "emoji " + std::to_string(count) + " of a list is not read whole");
			one.clear();
		}
		CHECK(count > 5);
		CHECK(one.empty());
	}
	// Two in a row are two.
	CHECK_EQ(LengthAt(L"\xd83d\xde00\xd83d\xde00", 0), size_t(2));
	return test::Summary("emojitext");
}
