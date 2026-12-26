// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/squeeze.h"

#include <cstdint>
#include <cstring>

#include "miniz.h"

namespace {
// What comes from another computer says how much it takes.
const uint32_t kMostBytes = 128u << 20;
}

std::string Squeeze(const std::string &data)
{
	const uint32_t size = static_cast<uint32_t>(data.size());
	if (!size || size > kMostBytes) return {};
	mz_ulong packed = mz_compressBound(size);
	std::string out(sizeof(size) + packed, '\0');
	std::memcpy(&out[0], &size, sizeof(size));
	if (mz_compress2(reinterpret_cast<unsigned char *>(&out[sizeof(size)]), &packed, reinterpret_cast<const unsigned char *>(data.data()), size, MZ_BEST_SPEED) != MZ_OK) return {};
	out.resize(sizeof(size) + packed);
	return out;
}

bool Unsqueeze(const std::string &squeezed, std::string &data)
{
	uint32_t size = 0;
	data.clear();
	if (squeezed.size() <= sizeof(size)) return false;
	std::memcpy(&size, squeezed.data(), sizeof(size));
	if (!size || size > kMostBytes) return false;
	data.resize(size);
	mz_ulong got = size;
	const int r = mz_uncompress(reinterpret_cast<unsigned char *>(&data[0]), &got, reinterpret_cast<const unsigned char *>(squeezed.data()) + sizeof(size),
		static_cast<mz_ulong>(squeezed.size() - sizeof(size)));
	if (r == MZ_OK && got == size) return true;
	data.clear();
	return false;
}
