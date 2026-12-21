// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>

// The game starts the orders one by one, each 8 ms after the one given before it, whoever it is from: a thousand units take eight
// seconds to begin, and given another order meanwhile they go to the back of the queue. And a building lets one unit out every 20 ms.
// Here only the first orders queue; the rest begin spread over a moment, and a full building opens its door more often.

// The game's queue: what each order adds to it, and how long it may get, in ms of the simulation.
inline constexpr uint32_t kOrderStep = 8, kOrderQueue = 40;
// The moment over which the other orders are spread.
inline constexpr uint32_t kOrderSpread = 128;
// A building with up to these units inside keeps its pace; a fuller one goes as much faster, down to a unit every so many ms.
inline constexpr uint32_t kDoorCalm = 50, kDoorFastest = 4;

// How long the order of that unit waits to begin. `last` is when the queue's last one does, and is moved on if this one queues.
inline uint32_t OrderWait(uint32_t &last, uint32_t now, uint32_t unit)
{
	const uint32_t at = last + kOrderStep > now ? last + kOrderStep : now;
	if (at - now > kOrderQueue) return unit % kOrderSpread;
	last = at;
	return at - now;
}

// The time between two units leaving a building that lets one out every `every` ms, with so many inside.
inline uint32_t DoorEvery(uint32_t every, uint32_t inside)
{
	if (inside <= kDoorCalm || every <= kDoorFastest) return every;
	const uint32_t pace = static_cast<uint32_t>(static_cast<uint64_t>(every) * kDoorCalm / inside);
	return pace > kDoorFastest ? pace : kDoorFastest;
}

// How long a unit that found the door shut waits to try again, when it opens in `left` ms: about eight of them try each time it opens, however
// many wait.
inline uint32_t DoorRetry(uint32_t left, uint32_t pace, uint32_t inside, uint32_t unit)
{
	const uint32_t spread = static_cast<uint32_t>(static_cast<uint64_t>(pace) * inside / 4);
	return left + (spread ? unit % spread : 0);
}

// False when some part could not be put in; then none of it works.
bool InstallOrderQueue();

// The rule of the match being played; false only in the replay of a match of an earlier version.
bool OrderQueueShort();
