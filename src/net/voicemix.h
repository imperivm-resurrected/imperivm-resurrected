// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>

#include "net/voicelogic.h"

// The decoded voices on their way to the sound card. One thread writes and the audio callback reads, without locks or allocations.
namespace voice {

constexpr uint32_t kPrebufferMs = 80, kMaxDelayMs = 300;

class Ring {
public:
	static constexpr uint32_t kSize = 1u << 15;

	// The writer's. What does not fit is dropped.
	void Write(const int16_t *pcm, uint32_t n)
	{
		const uint32_t w = write_.load(std::memory_order_relaxed);
		n = std::min<uint32_t>(n, kSize - (w - read_.load(std::memory_order_acquire)));
		for (uint32_t i = 0; i < n; i++) data_[(w + i) % kSize] = pcm[i];
		write_.store(w + n, std::memory_order_release);
	}
	// No more is coming for now: a talk shorter than the prebuffer is heard at once.
	void SetEnded(bool ended) { ended_.store(ended, std::memory_order_release); }
	// What is written and not heard yet is not to be heard.
	void Drop()
	{
		floor_.store(write_.load(std::memory_order_relaxed), std::memory_order_release);
		dropped_.store(true, std::memory_order_release);
	}

	// The reader's: adds its samples to `sum` and says how many it had; the rest is silence.
	uint32_t Mix(int32_t *sum, uint32_t frames, uint32_t rate)
	{
		const uint32_t prebuffer = rate * kPrebufferMs / 1000;
		uint32_t r = read_.load(std::memory_order_relaxed);
		if (dropped_.exchange(false, std::memory_order_acq_rel)) {
			const uint32_t floor = floor_.load(std::memory_order_acquire);
			if (static_cast<int32_t>(floor - r) > 0) r = floor;
			playing_ = false;
		}
		uint32_t have = write_.load(std::memory_order_acquire) - r;
		// Behind by too much, from a burst or from clocks that do not agree: back to the usual delay.
		if (have > rate * kMaxDelayMs / 1000 + frames) {
			r += have - prebuffer - frames;
			have = prebuffer + frames;
		}
		if (!playing_) {
			waited_ = have ? waited_ + frames : 0;
			playing_ = have && (have >= prebuffer || waited_ > prebuffer || ended_.load(std::memory_order_acquire));
		}
		uint32_t n = 0;
		if (playing_) {
			waited_ = 0;
			n = std::min<uint32_t>(have, frames);
			for (uint32_t i = 0; i < n; i++) {
				const int16_t sample = data_[(r + i) % kSize];
				sum[i] += sample;
				power_ += static_cast<double>(sample) * sample;
			}
			r += n;
			if (n < frames) playing_ = false;
		}
		read_.store(r, std::memory_order_release);
		Measure(frames, rate);
		return n;
	}

	// How loud what is being heard is, as Loudness says it.
	int Level() const { return level_.load(std::memory_order_relaxed); }

private:
	void Measure(uint32_t frames, uint32_t rate)
	{
		// The sound card may ask for very few at a time.
		measured_ += frames;
		if (measured_ < rate / 50) return;
		const int now = LoudnessOf(power_ / measured_);
		level_.store(FallingLevel(level_.load(std::memory_order_relaxed), now, measured_ * 1000 / rate), std::memory_order_relaxed);
		power_ = 0;
		measured_ = 0;
	}

	std::array<int16_t, kSize> data_{};
	std::atomic<uint32_t> write_{0}, read_{0}, floor_{0};
	std::atomic<bool> ended_{false}, dropped_{false};
	std::atomic<int> level_{0};
	double power_ = 0;
	uint32_t waited_ = 0, measured_ = 0;
	bool playing_ = false;
};

// Straight up to 0.8 and bent above it, so several voices at once never go past 1.
inline float Limit(float x)
{
	const float a = std::fabs(x), knee = 0.8f;
	if (a <= knee) return x;
	const float y = knee + (1.0f - knee) * (1.0f - std::exp((knee - a) / (1.0f - knee)));
	return x < 0 ? -y : y;
}

class Mixer {
public:
	static constexpr int kSpeakers = 16;
	// The player's own voice, while they try the microphone.
	static constexpr int kOwn = kSpeakers;

	explicit Mixer(uint32_t rate) : rate_(rate) {}
	uint32_t Rate() const { return rate_; }
	Ring &Speaker(int i) { return rings_[i]; }
	void SetVolume(float volume) { volume_.store(volume, std::memory_order_relaxed); }

	void Read(float *out, uint32_t frames)
	{
		const float gain = volume_.load(std::memory_order_relaxed) / 32768.0f;
		while (frames) {
			const uint32_t n = std::min<uint32_t>(frames, static_cast<uint32_t>(sum_.size()));
			std::fill_n(sum_.begin(), n, 0);
			for (Ring &r : rings_) r.Mix(sum_.data(), n, rate_);
			for (uint32_t i = 0; i < n; i++) out[i] = Limit(sum_[i] * gain);
			out += n;
			frames -= n;
		}
	}

private:
	const uint32_t rate_;
	std::array<Ring, kSpeakers + 1> rings_;
	std::array<int32_t, 512> sum_{};
	std::atomic<float> volume_{1.0f};
};

}
