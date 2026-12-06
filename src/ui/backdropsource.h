// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <utility>

// Which picture the full screens stand on, decided in one place (ui/fullscreen.cpp) and kept apart from the pictures and the window system so it can be tested.
// The rules: the theme's backdrop when the theme in use has one that reads; else the brand's; else the flat page colour. A choice is made once for a given
// theme file (its path, size and write time) and then kept, so a rescan of the content packages, which makes the theme be applied again, does not read the
// picture again, and a picture that failed to read stays on the brand's until the file or the theme changes instead of being tried (and flickering) per frame.
namespace ui {

// kGame: no picture of the DLL's own; the main menu leaves the game's picture when the theme has no backdrop.
enum class BackdropSource { kTheme, kBrand, kFlat, kGame };

inline const char *BackdropSourceName(BackdropSource s)
{
	static const char *const names[] = {"theme", "brand", "flat", "game"};
	return names[static_cast<int>(s)];
}

// The theme's backdrop file with what tells a changed file from the same one: empty `file` is a theme with no backdrop (or none in use).
struct BackdropKey {
	std::wstring file;
	uint64_t mtime = 0, size = 0;
	bool operator==(const BackdropKey &o) const { return file == o.file && mtime == o.mtime && size == o.size; }
};

class BackdropChoice {
public:
	// The source for `key`. `loadTheme` (only when the key names a file) and `loadBrand` run only when the key is not the one decided before, theme first and
	// the brand's only if it failed; each returns whether it read the picture. `decided` tells the caller that they ran, so it takes what they read.
	template <class LoadTheme, class LoadBrand> BackdropSource Resolve(const BackdropKey &key, LoadTheme loadTheme, LoadBrand loadBrand, bool &decided)
	{
		decided = !decided_ || !(key == key_);
		if (!decided) return source_;
		decided_ = true;
		key_ = key;
		source_ = !key.file.empty() && loadTheme() ? BackdropSource::kTheme : loadBrand() ? BackdropSource::kBrand : BackdropSource::kFlat;
		return source_;
	}
	BackdropSource Source() const { return source_; }

private:
	bool decided_ = false;
	BackdropKey key_;
	BackdropSource source_ = BackdropSource::kFlat;
};

// The scaled copies of the picture, by size, for the sizes in use at once: the main menu paints at the game's frame and the screens over it at their own
// canvas, which can differ by a pixel; one slot would scale the picture twice every frame.
template <class T> class SizeCache {
public:
	T *Find(int w, int h)
	{
		const auto it = items_.find({w, h});
		return it == items_.end() ? nullptr : &it->second;
	}
	// A new, empty entry; the oldest size goes when two others are kept.
	T &Add(int w, int h)
	{
		if (items_.size() >= 2) items_.erase(items_.begin());
		return items_[{w, h}];
	}
	void Clear() { items_.clear(); }
	size_t Count() const { return items_.size(); }

private:
	std::map<std::pair<int, int>, T> items_;
};

// Says once when a screen first paints and each time the picture under it changes, never per frame.
class BackdropReport {
public:
	bool Changed(const std::string &screen, BackdropSource source)
	{
		const auto it = seen_.find(screen);
		if (it != seen_.end() && it->second == source) return false;
		seen_[screen] = source;
		return true;
	}

private:
	std::map<std::string, BackdropSource> seen_;
};

}
