// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/gamesprites.h"

#include <cctype>

bool GameFile::Read(uint32_t offset, uint32_t size, std::vector<uint8_t> &out)
{
	if (!f || size > 16u * 1024 * 1024) return false;
	out.resize(size);
	return _fseeki64(f, offset, SEEK_SET) == 0 && fread(out.data(), 1, size, f) == size;
}

const PakEntry *FindGameFile(const std::vector<PakEntry> &entries, const std::string &name)
{
	for (const PakEntry &e : entries) {
		if (e.name.size() < name.size()) continue;
		const size_t at = e.name.size() - name.size();
		if (at && e.name[at - 1] != '\\' && e.name[at - 1] != '/') continue;
		bool same = true;
		for (size_t k = 0; k < name.size() && same; k++) {
			const char a = e.name[at + k] == '/' ? '\\' : e.name[at + k];
			same = tolower(static_cast<unsigned char>(a)) == tolower(static_cast<unsigned char>(name[k]));
		}
		if (same) return &e;
	}
	return nullptr;
}

bool ReadSpriteCell(const SpriteCell &cell, const std::vector<uint8_t> &file, GameFile &pixels, SpritePixels &out)
{
	if (!cell.outside) return DecodeSprite(cell, file.data() + cell.offset, cell.size, out);
	std::vector<uint8_t> block;
	return pixels.Read(cell.offset, cell.size, block) && DecodeSprite(cell, block.data(), cell.size, out);
}
