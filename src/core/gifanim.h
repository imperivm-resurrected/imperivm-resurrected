// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// A moving GIF read picture by picture: only the one on show is kept, since all of them together take ten times the file.
class GifAnim {
public:
	// False when it is not a whole GIF of at least two pictures and a sensible size.
	bool Open(std::string bytes);
	// Composes the next picture, the first one after the last.
	void Next();
	int Width() const { return width_; }
	int Height() const { return height_; }
	size_t Bytes() const { return bytes_.size(); }
	size_t Count() const { return frames_.size(); }
	// BGRA; 0 where no picture has painted yet.
	const std::vector<uint32_t> &Picture() const { return canvas_; }
	int DelayMs() const { return delay_; }

private:
	struct Frame {
		int x = 0, y = 0, w = 0, h = 0, transparent = -1, disposal = 0, delay = 100;
		bool interlaced = false;
		size_t palette = 0, colours = 0, data = 0;
	};
	void Paint(const Frame &f);
	void Clear(const Frame &f);
	unsigned Byte(size_t at) const { return at < bytes_.size() ? static_cast<unsigned char>(bytes_[at]) : 0; }
	unsigned Word(size_t at) const { return Byte(at) | Byte(at + 1) << 8; }
	// The place after a chain of blocks; 0 when the file ends before.
	size_t SkipBlocks(size_t at) const;

	std::string bytes_;
	std::vector<Frame> frames_;
	std::vector<uint32_t> canvas_, saved_;
	std::vector<uint8_t> pixels_;
	int width_ = 0, height_ = 0, delay_ = 100;
	size_t next_ = 0;
};
