// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Liga Steam contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

// The game works out the step of a formation (CVXFormObj::RecalcMinSpeed) with the x87 and cuts off its fraction, so a computer whose
// thread rounds in another way, as a driver or another program can leave it, moves its units otherwise and the match parts. While one of
// these lives the x87 rounds as Windows starts it, to the nearest with 53 bits; then it is left as it was found.
class SimRounding {
public:
	static constexpr unsigned short kBits = 0xf00, kGame = 0x200;

	SimRounding() : found_(Read())
	{
		if (Found() != kGame) Write(static_cast<unsigned short>((found_ & ~kBits) | kGame));
	}
	~SimRounding()
	{
		if (Read() != found_) Write(found_);
	}
	SimRounding(const SimRounding &) = delete;
	SimRounding &operator=(const SimRounding &) = delete;

	// How the thread rounded: the precision (0 24 bits, 0x200 53, 0x300 64) and the direction (0 to the nearest, 0x400 down, 0x800 up,
	// 0xc00 towards zero).
	unsigned Found() const { return found_ & kBits; }

private:
	static unsigned short Read()
	{
		unsigned short control;
		__asm fnstcw control
		return control;
	}
	static void Write(unsigned short control)
	{
		__asm fldcw control
	}
	unsigned short found_;
};
