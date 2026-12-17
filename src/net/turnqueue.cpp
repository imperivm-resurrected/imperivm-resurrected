// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/turnqueue.h"

#include <climits>
#include <utility>

namespace turns {
namespace {
bool ValidStart(unsigned mask, unsigned tick)
{
	return mask > 0 && mask < (1u << kSeats) && (mask & (mask - 1)) && tick > 0 && tick < INT_MAX;
}

bool ValidInput(const Input &in, unsigned mask, const std::array<unsigned, kSeats> &last)
{
	return in.seat < kSeats && (mask & (1u << in.seat)) && in.sequence && in.sequence == last[in.seat] + 1 &&
		in.commands && in.commands <= kMaxCommands && !in.packet.empty() && in.packet.size() <= kMaxPacket;
}
}

bool TurnQueue::Start(unsigned mask, unsigned firstTick, uint64_t now, const std::array<unsigned, kSeats> &consumed)
{
	*this = TurnQueue{};
	if (!ValidStart(mask, firstTick) || now > UINT64_MAX - kStepMs) return false;
	mask_ = mask;
	next_ = firstTick;
	latest_ = now;
	last_ = consumed;
	deadline_ = now + kStepMs;
	return true;
}

bool TurnQueue::Submit(Input input, uint64_t now)
{
	if (!ValidInput(input, mask_, last_) || now < latest_) return false;
	auto &queue = pending_[input.seat];
	if (queue.size() >= kWindow) return false;
	last_[input.seat] = input.sequence;
	latest_ = now;
	queue.push_back({now, std::move(input)});
	return true;
}

bool TurnQueue::Due(uint64_t now) const
{
	return mask_ && now >= deadline_ && now >= latest_;
}

bool TurnQueue::Reduce(unsigned mask)
{
	if (!mask || (mask & mask_) != mask || mask == mask_) return false;
	for (unsigned i = 0; i < kSeats; ++i) {
		if (!(mask & (1u << i))) pending_[i].clear();
	}
	mask_ = mask;
	return true;
}

bool TurnQueue::Pop(uint64_t now, Frame &frame)
{
	if (!Due(now) || next_ >= INT_MAX || deadline_ > UINT64_MAX - kStepMs) return false;
	frame = {};
	frame.tick = next_++;
	// Limit each player independently so one burst cannot fill a turn.
	for (auto &queue : pending_) {
		if (queue.empty() || queue.front().arrival > deadline_) continue;
		frame.inputs.push_back(std::move(queue.front().input));
		queue.pop_front();
	}
	latest_ = now;
	deadline_ += kStepMs;
	return true;
}

bool Receiver::Start(unsigned mask, unsigned firstTick)
{
	*this = Receiver{};
	if (!ValidStart(mask, firstTick)) return false;
	next_ = firstTick;
	mask_ = mask;
	return true;
}

bool Receiver::Reduce(unsigned mask)
{
	if (!ValidStart(mask, next_) || (mask & mask_) != mask || mask == mask_) return false;
	mask_ = mask;
	return true;
}

bool Receiver::Accept(const Frame &frame)
{
	if (!mask_ || frame.tick != next_ || next_ >= INT_MAX || frame.inputs.size() > kSeats) return false;
	auto last = last_;
	unsigned floor = 0;
	for (const Input &in : frame.inputs) {
		if (in.seat < floor || !ValidInput(in, mask_, last)) return false;
		last[in.seat] = in.sequence;
		floor = in.seat + 1;
	}
	last_ = last;
	++next_;
	return true;
}
}
