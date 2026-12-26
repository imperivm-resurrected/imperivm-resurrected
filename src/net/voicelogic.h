// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

// The voice chat's rules without Steam, the game or a sound card: who hears whom, the packets and when the microphone is on.
namespace voice {

enum class Scope : uint8_t { None, Room, Match };

struct Place {
	// In a room of Steam, its match started, and whether the room is one of viewers of a broadcast.
	bool lobby = false, roomPlaying = false, broadcast = false;
	// The game thread has said lately where the player is; while a match loads it says nothing.
	bool fresh = false;
	bool game = false, map = false, multiplayer = false, replay = false, watching = false, reloading = false;
};

inline Scope ScopeOf(const Place &p)
{
	if (!p.lobby || !p.fresh || p.broadcast || p.watching || p.reloading) return Scope::None;
	if (!p.game) return p.roomPlaying ? Scope::None : Scope::Room;
	return p.roomPlaying && p.map && p.multiplayer && !p.replay ? Scope::Match : Scope::None;
}

struct Seat {
	bool human = false;
	// Neither defeated nor surrendered.
	bool playing = false;
	// The game's mask of the players this one is at war with, the one its team chat goes by.
	unsigned enemies = 0;
};

// Both ways: whoever ends a war on one side only does not hear the other. The defeated only talk among themselves, for they could tell what
// they see.
inline bool Teammates(const Seat &a, int ia, const Seat &b, int ib)
{
	if (ia == ib || ia < 0 || ib < 0 || ia > 31 || ib > 31) return false;
	return a.human && b.human && a.playing == b.playing && !(a.enemies & (1u << ib)) && !(b.enemies & (1u << ia));
}

// In a match with everybody: only the defeated and those who still play are kept apart.
inline bool Players(const Seat &a, int ia, const Seat &b, int ib)
{
	return ia != ib && ia >= 0 && ib >= 0 && a.human && b.human && a.playing == b.playing;
}

// In the room, before the match: everybody else in it, whatever their side.
inline bool Roommates(uint64_t a, uint64_t b) { return a && b && a != b; }

// A muted player's voice is not even decoded, nor anybody's with the volume at 0.
inline bool Heard(int volume, bool muted) { return volume > 0 && !muted; }

constexpr uint8_t kMagic = 0x56, kVersion = 1, kFlagEnd = 1;
constexpr size_t kHeader = 8;
// A usual one fits in one datagram; what piles up while this computer stalls goes in several, which Steam puts together.
constexpr size_t kMaxVoice = 4096, kMaxPacket = kHeader + kMaxVoice;

struct Packet {
	Scope scope = Scope::None;
	// The last one of this talk.
	bool end = false;
	// Each press of the key is a talk, whose packets count from 0.
	uint16_t talk = 0, seq = 0;
	// Empty while there is only silence: it says the key is still held.
	const uint8_t *data = nullptr;
	size_t size = 0;
};

// The bytes written, 0 when it does not fit.
inline size_t Build(const Packet &p, uint8_t *out, size_t cap)
{
	if (p.size > kMaxVoice || cap < kHeader + p.size) return 0;
	const uint8_t head[kHeader] = {kMagic, kVersion, static_cast<uint8_t>(p.scope), static_cast<uint8_t>(p.end ? kFlagEnd : 0), static_cast<uint8_t>(p.talk),
		static_cast<uint8_t>(p.talk >> 8), static_cast<uint8_t>(p.seq), static_cast<uint8_t>(p.seq >> 8)};
	memcpy(out, head, kHeader);
	if (p.size) memcpy(out + kHeader, p.data, p.size);
	return kHeader + p.size;
}

inline bool Parse(const void *data, size_t size, Packet &p)
{
	const uint8_t *b = static_cast<const uint8_t *>(data);
	if (!b || size < kHeader || size > kMaxPacket || b[0] != kMagic || b[1] != kVersion) return false;
	if ((b[2] != static_cast<uint8_t>(Scope::Room) && b[2] != static_cast<uint8_t>(Scope::Match)) || (b[3] & ~kFlagEnd)) return false;
	p.scope = static_cast<Scope>(b[2]);
	p.end = (b[3] & kFlagEnd) != 0;
	p.talk = static_cast<uint16_t>(b[4] | b[5] << 8);
	p.seq = static_cast<uint16_t>(b[6] | b[7] << 8);
	p.data = b + kHeader;
	p.size = size - kHeader;
	return true;
}

// How far `a` is after `b`, across the wrap.
inline int Ahead(uint16_t a, uint16_t b) { return static_cast<int16_t>(static_cast<uint16_t>(a - b)); }

struct Frame {
	bool end = false;
	// The first one of a talk.
	bool first = false;
	std::vector<uint8_t> data;
};

// One speaker's packets back in order, before they are decoded: the codec needs them so. Those in order go through at once; only a gap
// waits, and not for long.
class Order {
public:
	static constexpr int kWindow = 16;
	static constexpr uint32_t kGapMs = 60;
	// After this long in silence any talk is taken as new: the speaker may have started the game again and count from another number.
	static constexpr uint32_t kForgetMs = 2000;

	enum class Put { Taken, Late, Repeated };

	Put Push(const Packet &p, uint32_t now)
	{
		const bool known = heard_ && now - heardAt_ < kForgetMs;
		if (known && Ahead(p.talk, talk_) < 0) return Put::Late;
		if (!known || p.talk != talk_) {
			for (Held &h : held_) h.used = false;
			talk_ = p.talk;
			// Whoever comes in halfway through a talk starts from what arrives.
			next_ = p.seq < kWindow ? 0 : p.seq;
			waiting_ = false;
			first_ = true;
		}
		heard_ = true;
		const int ahead = Ahead(p.seq, next_);
		if (ahead < 0) return Put::Late;
		if (ahead >= kWindow) {
			for (Held &h : held_) h.used = false;
			next_ = p.seq;
			waiting_ = false;
		}
		Held &h = held_[p.seq % kWindow];
		if (h.used) return Put::Repeated;
		h.used = true;
		h.end = p.end;
		h.data.assign(p.data, p.data + p.size);
		heardAt_ = now;
		return Put::Taken;
	}

	bool Pop(uint32_t now, Frame &out)
	{
		if (!held_[next_ % kWindow].used) {
			int skip = 0;
			for (int i = 1; i < kWindow && !skip; i++) {
				if (held_[static_cast<uint16_t>(next_ + i) % kWindow].used) skip = i;
			}
			if (!skip) return false;
			if (!waiting_) {
				waiting_ = true;
				waitingAt_ = now;
			}
			if (now - waitingAt_ < kGapMs) return false;
			next_ = static_cast<uint16_t>(next_ + skip);
		}
		waiting_ = false;
		Held &h = held_[next_ % kWindow];
		h.used = false;
		out.end = h.end;
		out.first = first_;
		out.data.swap(h.data);
		first_ = false;
		next_++;
		return true;
	}

private:
	struct Held {
		bool used = false, end = false;
		std::vector<uint8_t> data;
	};
	std::array<Held, kWindow> held_;
	uint32_t heardAt_ = 0, waitingAt_ = 0;
	uint16_t talk_ = 0, next_ = 0;
	bool heard_ = false, waiting_ = false, first_ = false;
};
static_assert(65536 % Order::kWindow == 0, "a place in the window has to survive the wrap");

// What one peer may send: well above what a talk needs.
class Rate {
public:
	static constexpr uint32_t kPackets = 80, kBytes = 32 * 1024;

	bool Take(size_t bytes, uint32_t now)
	{
		if (!started_) {
			started_ = true;
			at_ = now;
		}
		const uint32_t ms = std::min<uint32_t>(now - at_, 1000);
		at_ = now;
		packets_ = std::min<uint32_t>(kPackets * 1000, packets_ + kPackets * ms);
		bytes_ = std::min<uint32_t>(kBytes * 1000, bytes_ + kBytes * ms);
		const uint32_t cost = static_cast<uint32_t>(std::min<size_t>(bytes, kMaxPacket * 4)) * 1000;
		if (packets_ < 1000 || bytes_ < cost) return false;
		packets_ -= 1000;
		bytes_ -= cost;
		return true;
	}

private:
	// In thousandths.
	uint32_t packets_ = kPackets * 1000, bytes_ = kBytes * 1000, at_ = 0;
	bool started_ = false;
};

// The microphone and its key. It only goes on when the key goes down while the player may talk, never with a key that was already held.
class PushToTalk {
public:
	enum class Do { Nothing, Start, Stop, Cancel };

	// mayBegin is false while something is being written, which does not cut a talk; mayGoOn, when there is nobody to talk to or the
	// game is not in front, and then what was said and not sent yet is thrown away.
	Do Step(bool down, bool mayBegin, bool mayGoOn)
	{
		const bool pressed = down && !down_;
		down_ = down;
		if (on_) {
			if (mayGoOn && down) return Do::Nothing;
			on_ = false;
			return mayGoOn ? Do::Stop : Do::Cancel;
		}
		if (!pressed || !mayBegin || !mayGoOn) return Do::Nothing;
		on_ = true;
		return Do::Start;
	}
	bool On() const { return on_; }

private:
	// Until it is seen up, it counts as held.
	bool down_ = true, on_ = false;
};

// How loud some samples are, from 0 (60 dB under the loudest there can be, or less) to 100.
inline int LoudnessOf(double meanSquare)
{
	if (meanSquare <= 0) return 0;
	const double db = 10 * std::log10(meanSquare / (32768.0 * 32768.0));
	return static_cast<int>(std::clamp((db + 60) * 100 / 60, 0.0, 100.0));
}

inline int Loudness(const int16_t *pcm, size_t n)
{
	double sum = 0;
	for (size_t i = 0; i < n; i++) sum += static_cast<double>(pcm[i]) * pcm[i];
	return n ? LoudnessOf(sum / n) : 0;
}

// How loud a voice is now, for its picture: it rises at once and falls in about a third of a second.
inline int FallingLevel(int level, int loudness, uint32_t ms)
{
	return std::max<int>(loudness, level - static_cast<int>(std::min<uint32_t>(ms, 400) * 3 / 10));
}

// How loud the player has to talk to be heard with the microphone always on.
inline int Threshold(int sensitivity) { return std::clamp(100 - sensitivity, 1, 100); }

// With the microphone always on: only what is loud enough goes out, and the pauses between words.
class Gate {
public:
	static constexpr uint32_t kHangMs = 600;

	bool Step(int loudness, int threshold, uint32_t now)
	{
		if (loudness >= threshold) {
			open_ = true;
			loudAt_ = now;
		}
		else if (open_ && now - loudAt_ >= kHangMs) open_ = false;
		return open_;
	}
	void Close() { open_ = false; }
	bool Open() const { return open_; }

private:
	bool open_ = false;
	uint32_t loudAt_ = 0;
};

// Whether the key would write in the focused field, or something is written there already.
inline bool Writing(bool fieldFocused, bool fieldHasText, bool keyWrites) { return fieldFocused && (fieldHasText || keyWrites); }

// A speaker's icon stays through the pauses of a talk.
constexpr uint32_t kKeepAliveMs = 250, kSpeakingMs = 700;

}
