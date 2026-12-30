// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

// The voices as they travel: IMA ADPCM, four bits a sample, 8 KB a second at 16000 Hz. Each packet starts with the state it goes on from, so
// a lost one spoils nothing after it.
namespace voice {

constexpr size_t kCodecHead = 3;
constexpr size_t CodecBytes(size_t samples) { return kCodecHead + samples / 2; }

struct Adpcm {
	int value = 0, index = 0;

	uint8_t Encode(int16_t sample)
	{
		const int step = Step(index);
		int diff = sample - value, code = 0;
		if (diff < 0) {
			code = 8;
			diff = -diff;
		}
		for (int bit = 4, part = step; bit; bit >>= 1, part >>= 1) {
			if (diff < part) continue;
			code |= bit;
			diff -= part;
		}
		Decode(static_cast<uint8_t>(code));
		return static_cast<uint8_t>(code);
	}

	int16_t Decode(uint8_t code)
	{
		const int step = Step(index);
		int diff = step >> 3;
		if (code & 4) diff += step;
		if (code & 2) diff += step >> 1;
		if (code & 1) diff += step >> 2;
		value = std::clamp(code & 8 ? value - diff : value + diff, -32768, 32767);
		static constexpr int kMove[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
		index = std::clamp(index + kMove[code & 7], 0, kSteps - 1);
		return static_cast<int16_t>(value);
	}

	static constexpr int kSteps = 89;

private:
	static int Step(int i)
	{
		static constexpr int kStep[kSteps] = {7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107,
			118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552,
			1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
			15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
		return kStep[i];
	}
};

// An even number of samples into CodecBytes(n) bytes.
inline void EncodeVoice(Adpcm &state, const int16_t *pcm, size_t n, uint8_t *out)
{
	out[0] = static_cast<uint8_t>(state.value);
	out[1] = static_cast<uint8_t>(state.value >> 8);
	out[2] = static_cast<uint8_t>(state.index);
	for (size_t i = 0; i + 1 < n; i += 2) {
		const uint8_t low = state.Encode(pcm[i]);
		out[kCodecHead + i / 2] = static_cast<uint8_t>(low | state.Encode(pcm[i + 1]) << 4);
	}
}

// How many samples; 0 when they do not fit or the packet is not one of these.
inline size_t DecodeVoice(const uint8_t *data, size_t size, int16_t *pcm, size_t cap)
{
	if (size <= kCodecHead || data[2] >= Adpcm::kSteps || (size - kCodecHead) * 2 > cap) return 0;
	Adpcm state;
	state.value = static_cast<int16_t>(data[0] | data[1] << 8);
	state.index = data[2];
	size_t n = 0;
	for (size_t i = kCodecHead; i < size; i++) {
		pcm[n++] = state.Decode(data[i] & 15);
		pcm[n++] = state.Decode(data[i] >> 4);
	}
	return n;
}

// Brings a voice up to the usual loudness, whatever the microphone: at once when it is too loud and slowly when it is low. What is not loud
// enough to be a voice changes nothing, so the noise of a pause is not brought up.
class Leveler {
public:
	static constexpr float kPeak = 0.6f * 32768, kMost = 8;

	void Apply(int16_t *pcm, size_t n, bool voice)
	{
		int peak = 0;
		for (size_t i = 0; i < n; i++) peak = std::max<int>(peak, std::abs(static_cast<int>(pcm[i])));
		if (!n) return;
		if (voice && peak > 0) {
			const float want = std::clamp(kPeak / peak, 0.5f, kMost);
			target_ = want < target_ ? want : target_ + (want - target_) * std::min<float>(1.0f, n / kSlow);
		}
		const float from = gain_;
		gain_ = target_;
		for (size_t i = 0; i < n; i++) {
			const float g = target_ < from ? target_ : from + (target_ - from) * i / n;
			pcm[i] = static_cast<int16_t>(std::clamp(pcm[i] * g, -32768.0f, 32767.0f));
		}
	}

private:
	// In samples: about a second.
	static constexpr float kSlow = 16000;
	float target_ = 1, gain_ = 1;
};

}
