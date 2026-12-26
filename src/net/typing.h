// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>

// What the others in a room are told while the player writes in its chat.
class TypingNotice {
public:
	enum class Say { Nothing, Started, Stopped };
	// Without a key for this long, the player is no longer writing.
	static constexpr uint32_t kIdleMs = 5000;
	static constexpr uint32_t kRepeatMs = 4000;
	// Longer than the repeat: a player who drops while writing sends no end.
	static constexpr uint32_t kForgetMs = 8000;

	Say Step(uint64_t room, const std::string &text, uint32_t now)
	{
		if (room != room_) {
			room_ = room;
			text_ = text;
			writing_ = said_ = false;
			return Say::Nothing;
		}
		if (text != text_) {
			text_ = text;
			changedAt_ = now;
			writing_ = true;
		}
		if (text.empty() || now - changedAt_ >= kIdleMs) writing_ = false;
		if (!room || writing_ == said_) {
			if (!room || !said_ || now - saidAt_ < kRepeatMs) return Say::Nothing;
		}
		said_ = writing_;
		saidAt_ = now;
		return said_ ? Say::Started : Say::Stopped;
	}

private:
	uint64_t room_ = 0;
	std::string text_;
	uint32_t changedAt_ = 0, saidAt_ = 0;
	bool writing_ = false, said_ = false;
};
