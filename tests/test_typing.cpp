// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "net/typing.h"

int main()
{
	using Say = TypingNotice::Say;
	TypingNotice t;
	CHECK(t.Step(7, "", 0) == Say::Nothing);
	CHECK(t.Step(7, "h", 100) == Say::Started);
	CHECK(t.Step(7, "ho", 200) == Say::Nothing);
	// Sent, or deleted.
	CHECK(t.Step(7, "", 300) == Say::Stopped);
	CHECK(t.Step(7, "", 9000) == Say::Nothing);

	// It is said again while they go on, and ends when the keys do.
	CHECK(t.Step(7, "a", 10000) == Say::Started);
	CHECK(t.Step(7, "ab", 13000) == Say::Nothing);
	CHECK(t.Step(7, "ab", 14000) == Say::Started);
	CHECK(t.Step(7, "ab", 17999) == Say::Nothing);
	CHECK(t.Step(7, "ab", 18000) == Say::Stopped);
	CHECK(t.Step(7, "ab", 60000) == Say::Nothing);
	CHECK(t.Step(7, "abc", 60100) == Say::Started);

	// What was left written says nothing in another room, nor outside one.
	CHECK(t.Step(8, "abc", 60200) == Say::Nothing);
	CHECK(t.Step(8, "abc", 60300) == Say::Nothing);
	CHECK(t.Step(8, "abcd", 60400) == Say::Started);
	CHECK(t.Step(0, "abcd", 60500) == Say::Nothing);
	CHECK(t.Step(0, "abcde", 60600) == Say::Nothing);
	CHECK(t.Step(0, "abcde", 70000) == Say::Nothing);

	// The tick count goes back to zero after 49 days.
	TypingNotice w;
	CHECK(w.Step(7, "", 0xfffffff0u) == Say::Nothing);
	CHECK(w.Step(7, "a", 0xfffffff0u) == Say::Started);
	CHECK(w.Step(7, "ab", 100) == Say::Nothing);
	CHECK(w.Step(7, "", 200) == Say::Stopped);

	static_assert(TypingNotice::kForgetMs > TypingNotice::kRepeatMs, "the dots would blink");
	return test::Summary("typing");
}
