// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "net/dropwait.h"

namespace {
using turns::DropWait;
constexpr unsigned kEnd = DropWait::kTurns;

// A match as the game keeps it: whether it is paused, changed only by what the wait says.
struct Match {
	DropWait wait;
	bool paused = false, several = true, alone = false;
	unsigned tick = 100, playing = 0x0f, people = 0x0f;

	void Turn(unsigned dropped = 0, bool toggled = false, DropWait::Order order = DropWait::Order::None)
	{
		DropWait::Turn t;
		t.tick = tick++;
		t.paused = paused;
		t.toggled = toggled;
		t.dropped = dropped;
		t.playing = playing;
		t.people = people;
		t.several = several;
		t.alone = alone;
		t.order = order;
		paused = wait.Step(t);
		people &= ~dropped;
	}
	void Turns(unsigned n)
	{
		for (unsigned i = 0; i < n; ++i) Turn();
	}
};

void WaitsAndGoesOn()
{
	Match m;
	m.Turn();
	CHECK(!m.paused && !m.wait.Waiting());
	m.Turn(2);
	CHECK(m.paused && m.wait.Seats() == 2 && m.wait.Left(m.tick - 1) == kEnd);
	m.Turns(kEnd - 1);
	CHECK(m.paused && m.wait.Left(m.tick - 1) == 1);
	m.Turn();
	CHECK(!m.paused && !m.wait.Waiting() && m.wait.Seats() == 0);
	m.Turns(5);
	CHECK(!m.paused);
}

void OncePerPlayer()
{
	Match m;
	m.Turn(2);
	m.Turns(kEnd);
	CHECK(!m.paused);
	m.people |= 2;
	m.Turn(2);
	CHECK(!m.paused);
	m.Turn(4);
	CHECK(m.paused && m.wait.Seats() == 4);
	// Between two players, every time.
	Match duel;
	duel.several = false;
	duel.playing = duel.people = 3;
	duel.Turn(2);
	duel.Turns(kEnd);
	duel.people |= 2;
	duel.Turn(2);
	CHECK(duel.paused);
}

void EachOneTheirOwn()
{
	Match m;
	m.Turn(2);
	m.Turns(399);
	m.Turn(4);
	// The command that tells the second drop only runs while the match does.
	CHECK(!m.paused && m.wait.Seats() == 6);
	m.Turn();
	CHECK(m.paused);
	m.Turns(kEnd - 401);
	CHECK(m.paused && m.wait.Seats() == 4 && m.wait.Left(m.tick - 1) == 400);
	m.Turns(400);
	CHECK(!m.paused);
}

void PlayersPause()
{
	// Nobody ends the wait with the pause key.
	Match m;
	m.Turn(2);
	m.Turn(0, true);
	CHECK(m.paused);
	m.Turns(kEnd);
	CHECK(!m.paused);
	// A pause from before ends with the wait: nobody may be left who asked for it.
	Match before;
	before.Turn(0, true);
	CHECK(before.paused);
	before.Turn(2);
	CHECK(!before.paused);
	before.Turn();
	CHECK(before.paused);
	before.Turns(kEnd);
	CHECK(!before.paused && !before.wait.Waiting());
	Match both;
	both.Turn(2, true);
	CHECK(both.paused);
	both.Turns(kEnd);
	CHECK(!both.paused);
	Match loaded;
	loaded.wait.Restore({2, true, {0, 7, 0, 0, 0, 0, 0, 0}});
	loaded.Turn(0, true);
	CHECK(loaded.paused);
	loaded.Turns(7);
	CHECK(!loaded.paused);
	// Without any wait it is the game's own toggle.
	Match plain;
	plain.Turn(0, true);
	plain.Turn();
	CHECK(plain.paused);
	plain.Turn(0, true);
	CHECK(!plain.paused);
}

void MenuOfTheLastOne()
{
	Match m;
	m.alone = true;
	m.several = false;
	m.playing = m.people = 3;
	CHECK(!m.wait.Hold(true));
	m.Turn(2);
	CHECK(m.paused && m.wait.Hold(false));
	m.Turn();
	CHECK(m.paused);
	CHECK(m.wait.Hold(true));
	m.Turns(kEnd);
	CHECK(m.paused && !m.wait.Waiting() && !m.wait.Hold(false));
}

void OrdersThatCannotWait()
{
	Match m;
	m.Turn(2);
	m.Turn(0, false, DropWait::Order::Runs);
	CHECK(!m.paused && m.wait.Waiting());
	m.Turn();
	CHECK(m.paused);
	// In a turn that runs, it runs there already.
	m.Turn(0, false, DropWait::Order::Runs);
	m.Turn(0, false, DropWait::Order::Runs);
	CHECK(m.paused);
	// Alone, the game leaves it for the turn after.
	Match alone;
	alone.alone = true;
	alone.playing = alone.people = 3;
	alone.Turn(2, false, DropWait::Order::Runs);
	CHECK(!alone.paused);
	alone.Turn();
	CHECK(alone.paused);
}

void ComesBack()
{
	Match m;
	m.Turn(2);
	m.Turns(100);
	m.Turn(4);
	m.Turns(100);
	m.Turn(0, false, DropWait::Order::Back);
	CHECK(!m.paused && !m.wait.Waiting());
	m.Turns(30);
	CHECK(!m.paused);
	// It came to nothing: each one goes on with the time they had.
	m.wait.Again();
	m.Turn();
	CHECK(m.paused && m.wait.Seats() == 6);
	CHECK(m.wait.Left(m.tick - 1) == kEnd - 101);
	// Everybody loads it again: the one who comes in does not wait, the other one does, and both had theirs.
	m.Turn(0, false, DropWait::Order::Back);
	const DropWait::Record kept = m.wait.Save(1, m.tick);
	Match again;
	again.people = 0x0b;
	// Fewer are left, and it is still a match of several.
	again.several = false;
	again.wait.Restore(kept);
	CHECK(!again.wait.Waiting());
	again.tick = 20;
	again.Turn();
	CHECK(again.paused && again.wait.Seats() == 4 && again.wait.Left(20) == kEnd - 102);
	again.Turns(kEnd);
	CHECK(!again.paused);
	again.Turn(2);
	CHECK(!again.paused);
	// A match loaded for the only one missing does not stop.
	Match one;
	one.Turn(2);
	one.Turn(0, false, DropWait::Order::Back);
	Match back;
	back.wait.Restore(one.wait.Save(1, one.tick));
	back.Turns(3);
	CHECK(!back.paused);
	// The menu open does not keep it stopped.
	Match menu;
	menu.alone = true;
	menu.Turn(2);
	menu.wait.Hold(true);
	menu.Turn(0, false, DropWait::Order::Back);
	menu.Turn();
	CHECK(!menu.paused);
}

// Loaded again for everybody in the middle of a wait: it goes on with the time that was left.
void LoadedWhileItWaits()
{
	Match m;
	m.Turn(2);
	m.Turns(100);
	m.Turn(4);
	m.Turns(9);
	const DropWait::Record kept = m.wait.Save(turns::kSeats, m.tick - 1);
	CHECK(kept.left[1] == kEnd - 110 && kept.left[2] == kEnd - 9 && kept.used == 6);
	Match again;
	again.people = 0x09;
	again.wait.Restore(kept);
	again.tick = 20;
	again.Turn();
	CHECK(again.paused && again.wait.Seats() == 6 && again.wait.Left(20) == kEnd - 9);
	again.Turns(kEnd - 9);
	CHECK(!again.paused);
	// Somebody else who left just then has their own wait, and the others still have had theirs.
	Match more;
	more.people = 0x0d;
	more.wait.Restore(kept);
	more.tick = 20;
	more.Turn(8);
	CHECK(more.wait.Seats() == 0x0e && more.wait.Left(20) == kEnd);
	// A return that came to nothing before the time of the others was given back.
	Match gone;
	gone.Turn(2);
	gone.Turns(50);
	gone.Turn(0, false, DropWait::Order::Back);
	CHECK(gone.wait.Save(turns::kSeats, gone.tick).left[1] == kEnd - 51);
	CHECK(Match().wait.Save(turns::kSeats, 100).left == DropWait::Record().left);
}

void NobodyToWaitForOrWith()
{
	Match m;
	m.Turn(2);
	m.playing &= ~2u;
	m.Turn();
	CHECK(!m.paused);
	Match last;
	last.Turn(2);
	last.people = 0;
	last.Turn();
	CHECK(!last.paused);
	Match all;
	all.Turn(0x0f);
	CHECK(!all.paused);
	Match lan;
	lan.wait.Off();
	lan.Turn(2);
	CHECK(!lan.paused);
	Match odd;
	odd.wait.Restore({0xff, false, {5, 0, 60000, 0, 0, 0, 0, 0}});
	odd.tick = 20;
	odd.Turn();
	CHECK(odd.wait.Left(20) == kEnd);
}
}

int main()
{
	WaitsAndGoesOn();
	OncePerPlayer();
	EachOneTheirOwn();
	PlayersPause();
	MenuOfTheLastOne();
	OrdersThatCannotWait();
	ComesBack();
	LoadedWhileItWaits();
	NobodyToWaitForOrWith();
	return test::Summary("dropwait");
}
