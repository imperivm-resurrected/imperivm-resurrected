// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "game/playerpov.h"

namespace spectatorpov {
constexpr size_t kFrameBytes = 29 + 2 * kPovMaxSelection;
constexpr size_t kBatchBytes = 24 * 1024;
constexpr unsigned kPlayers = 8;
constexpr uint32_t kBackMs = 60000;

template<class T> void Write(std::string &wire, T value)
{
	wire.append(reinterpret_cast<const char *>(&value), sizeof(value));
}

template<class T> bool Read(const std::string &wire, size_t &pos, T &out)
{
	if (pos > wire.size() || wire.size() - pos < sizeof(out)) return false;
	std::memcpy(&out, wire.data() + pos, sizeof(out));
	pos += sizeof(out);
	return true;
}

inline void WritePoint(std::string &wire, const PovPoint &p)
{
	Write(wire, p.space);
	Write(wire, p.x);
	Write(wire, p.y);
	if (p.space == PovSpace::Bar) Write(wire, p.command);
}

inline bool ReadPoint(const std::string &wire, size_t &pos, PovPoint &p)
{
	if (!Read(wire, pos, p.space) || !Read(wire, pos, p.x) || !Read(wire, pos, p.y)) return false;
	switch (p.space) {
	case PovSpace::Hidden: return !p.x && !p.y;
	case PovSpace::Hud:
	case PovSpace::Bar: return p.x >= 0 && p.x <= 65535 && p.y >= 0 && p.y <= 65535 &&
		(p.space != PovSpace::Bar || Read(wire, pos, p.command));
	case PovSpace::Map: return p.x >= -1048576 && p.x <= 1048576 && p.y >= -1048576 && p.y <= 1048576;
	default: return false;
	}
}

inline void WriteFrame(std::string &wire, const PlayerPovFrame &f)
{
	Write(wire, f.clock);
	WritePoint(wire, f.cursor);
	WritePoint(wire, f.dragStart);
	Write<uint8_t>(wire, static_cast<uint8_t>(f.click) | (f.strategicMap ? 0x80 : 0));
	Write<uint16_t>(wire, f.hasSelection ? static_cast<uint16_t>(f.selection.size()) : 0xffffu);
	if (f.hasSelection) for (uint16_t h : f.selection) Write(wire, h);
}

inline bool ReadFrame(const std::string &wire, size_t &pos, PlayerPovFrame &f)
{
	uint16_t count = 0;
	uint8_t flags = 0;
	if (!Read(wire, pos, f.clock) || !ReadPoint(wire, pos, f.cursor) || !ReadPoint(wire, pos, f.dragStart) ||
		!Read(wire, pos, flags) || !Read(wire, pos, count)) return false;
	f.strategicMap = (flags & 0x80) != 0;
	f.click = static_cast<PovClick>(flags & 0x7f);
	if (f.click > PovClick::Right) return false;
	if (f.click != PovClick::None && f.cursor.space == PovSpace::Hidden) return false;
	f.hasSelection = count != 0xffffu;
	f.selection.clear();
	if (!f.hasSelection) return true;
	if (count > kPovMaxSelection || (wire.size() - pos) / sizeof(uint16_t) < count) return false;
	f.selection.resize(count);
	for (auto &h : f.selection) if (!Read(wire, pos, h) || h == 0xffffu) return false;
	return true;
}

// Stable indices let each spectator consume a player's frames independently, even when the oldest frames have been evicted.
class Timeline {
public:
	size_t First() const { return first; }
	size_t End() const { return first + frames.size(); }
	const PlayerPovFrame &At(size_t i) const { return frames[i - first].frame; }
	void Add(PlayerPovFrame f)
	{
		if (!frames.empty() && f.clock < frames.back().frame.clock) return;
		const size_t click = f.click != PovClick::None ? End() : frames.empty() ? missing : frames.back().click;
		const size_t selection = f.hasSelection ? End() : frames.empty() ? missing : frames.back().selection;
		handles += f.selection.size();
		frames.push_back({std::move(f), click, selection});
		while (frames.size() > 65536 || handles > 512 * 1024) {
			handles -= frames.front().frame.selection.size();
			frames.pop_front();
			++first;
		}
	}
	size_t StartAt(uint32_t visible) const
	{
		const uint32_t from = visible > kBackMs ? visible - kBackMs : 0;
		auto it = std::lower_bound(frames.begin(), frames.end(), from, [](const Entry &e, uint32_t t) { return e.frame.clock < t; });
		if (it == frames.end() && it != frames.begin()) --it;
		if (it == frames.end() || it->selection == missing) return first;
		return (std::max)(first, it->selection);
	}
	bool View(uint32_t clock, PlayerPovView &out) const
	{
		auto it = std::upper_bound(frames.begin(), frames.end(), clock, [](uint32_t t, const Entry &e) { return t < e.frame.clock; });
		if (it == frames.begin()) return false;
		const Entry &entry = *--it;
		const PlayerPovFrame &last = entry.frame;
		if (clock - last.clock > 5000) return false;
		out.clock = clock;
		out.cursor = last.cursor;
		out.dragStart = last.dragStart;
		out.strategicMap = last.strategicMap;
		out.clicks.clear();
		out.selection.clear();
		if (entry.selection != missing && entry.selection >= first) out.selection = At(entry.selection).selection;
		for (size_t index = entry.click; index != missing && index >= first && out.clicks.size() < 32;) {
			const PlayerPovFrame &f = At(index);
			if (clock - f.clock >= kPovClickMs || f.strategicMap != last.strategicMap) break;
			out.clicks.push_back({f.clock, f.cursor, f.click});
			if (index == first) break;
			index = frames[index - first - 1].click;
		}
		std::reverse(out.clicks.begin(), out.clicks.end());
		return true;
	}
private:
	struct Entry {
		PlayerPovFrame frame;
		size_t click, selection;
	};
	static constexpr size_t missing = (std::numeric_limits<size_t>::max)();
	size_t first = 0, handles = 0;
	std::deque<Entry> frames;
};

inline std::string Batch(const Timeline &timeline, unsigned player, size_t &next, uint32_t visible)
{
	next = (std::max)(next, timeline.First());
	if (next >= timeline.End() || timeline.At(next).clock > visible) return {};
	std::string wire(1, static_cast<char>(player));
	while (next < timeline.End()) {
		const PlayerPovFrame &f = timeline.At(next);
		const size_t frameBytes = 25 + f.selection.size() * 2 + (f.cursor.space == PovSpace::Bar ? 2 : 0) + (f.dragStart.space == PovSpace::Bar ? 2 : 0);
		if (f.clock > visible || wire.size() + frameBytes > kBatchBytes) break;
		WriteFrame(wire, f);
		++next;
	}
	return wire;
}

inline bool ReadBatch(const std::string &wire, unsigned &player, std::vector<PlayerPovFrame> &frames)
{
	if (wire.size() <= 1 || wire.size() > kBatchBytes) return false;
	player = static_cast<uint8_t>(wire.front());
	if (player >= kPlayers) return false;
	size_t pos = 1;
	while (pos < wire.size()) {
		PlayerPovFrame f;
		if (!ReadFrame(wire, pos, f) || (!frames.empty() && f.clock < frames.back().clock)) return false;
		frames.push_back(std::move(f));
	}
	return true;
}

// A player and the spectator who follows them may play in different ways: the classic one has no zoom but the strategic map, and the modern one
// no strategic map but a camera that goes as far. Zooms in thousandths, 0 without the camera.
class FollowZoom {
public:
	// The zoom for a spectator with the camera at `mine`: the player's; the whole map while the player has the strategic map open, and the one
	// the spectator had before when a player without zoom closes it. 0 leaves it as it is.
	int Camera(bool strategic, int theirs, int mine)
	{
		if (strategic) {
			if (!whole) before = mine;
			whole = true;
			return 1;
		}
		const int back = whole && !theirs ? before : theirs;
		whole = false;
		return back;
	}
	// Whether a spectator without the camera looks at the strategic map. It opens further out than it closes, not to come and go.
	bool WholeMap(bool strategic, int theirs)
	{
		map = strategic || (theirs && theirs < (map ? 550 : 450));
		return map;
	}

private:
	bool whole = false, map = false;
	int before = 0;
};

inline uint32_t VisibleClock(uint32_t batchClock, bool finishing, bool decided, uint32_t delayed)
{
	// A host can leave a match other players are still playing. Only a native victory unlocks the delayed POV tail.
	return finishing && !decided ? (std::min)(batchClock, delayed) : batchClock;
}

template<class Sample, class Emit> uint32_t CameraBatch(const std::vector<Sample> &cams, size_t &next, uint32_t visible, bool last, size_t limit, Emit emit)
{
	uint32_t count = 0;
	while (next < cams.size() && count < limit) {
		const Sample &s = cams[next];
		if (s.clock > visible && !last) break;
		++next;
		if (s.clock > visible) continue;
		emit(s);
		++count;
	}
	return count;
}
}
