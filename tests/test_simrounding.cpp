// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <initializer_list>

#include "core/simrounding.h"

namespace {
unsigned short Mode()
{
	unsigned short control;
	__asm fnstcw control
	return control;
}

void SetMode(unsigned short control)
{
	__asm fldcw control
}

// The step of a formation of equal units, as CVXFormObj::RecalcMinSpeed works it out: the speeds added up in a float, their average for the
// time of a step, and the fraction cut off.
int FormationStep(int units, int distance, int time)
{
	const short cut = static_cast<short>(Mode() | 0xc00), now = static_cast<short>(Mode());
	float sum = 0;
	int step = 0;
	for (int i = 0; i < units; i++) {
		__asm {
			fild distance
			fidiv time
			fadd sum
			fstp sum
		}
	}
	__asm {
		fld sum
		fidiv units
		fimul time
		fldcw cut
		fistp step
		fldcw now
	}
	return step;
}

int StepsApart(unsigned short mode, bool guarded)
{
	const unsigned short before = Mode();
	int apart = 0;
	for (int units = 2; units <= 60; units++) {
		for (int distance = 40; distance <= 100; distance += 4) {
			for (int time = 250; time <= 450; time += 10) {
				SetMode(before);
				const int expected = FormationStep(units, distance, time);
				SetMode(mode);
				int got;
				if (guarded) {
					SimRounding rounding;
					got = FormationStep(units, distance, time);
				}
				else {
					got = FormationStep(units, distance, time);
				}
				apart += got != expected;
			}
		}
	}
	SetMode(before);
	return apart;
}
}

int main()
{
	const unsigned short own = Mode();
	CHECK_EQ(own & SimRounding::kBits, static_cast<int>(SimRounding::kGame));
	// Without it, a computer in another mode moves its formations otherwise.
	CHECK(StepsApart(static_cast<unsigned short>(own & ~0x300), false) > 0);
	for (int precision : {0, 0x200, 0x300}) {
		for (int rounding : {0, 0x400, 0x800, 0xc00}) {
			const unsigned short other = static_cast<unsigned short>((own & ~SimRounding::kBits) | precision | rounding);
			CHECK_EQ(StepsApart(other, true), 0);
			SetMode(other);
			{
				SimRounding outer;
				CHECK_EQ(outer.Found(), static_cast<unsigned>(precision | rounding));
				CHECK_EQ(Mode(), own);
				{
					SimRounding inner;
					CHECK_EQ(inner.Found(), static_cast<unsigned>(SimRounding::kGame));
				}
				CHECK_EQ(Mode(), own);
			}
			CHECK_EQ(Mode(), other);
			SetMode(own);
		}
	}
	return test::Summary("simrounding");
}
