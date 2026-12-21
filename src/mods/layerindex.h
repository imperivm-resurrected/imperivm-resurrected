// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstddef>
#include <string>
#include <unordered_set>
#include <vector>

// What a loose layer (one CTransFS per mounted package folder, see mods_mount.cpp) has, from the scan of its folder made when it was mounted. The engine asks
// every layer of its list for every name it opens, and a layer that lacks the name still goes to the disk to find out: with 13 packages that is 13 failed
// CreateFile calls per open, each one a directory scan under Wine. The index answers "this layer does not have it" without the disk.
//
// It only ever says "no" when it is sure: a name that Windows could resolve in a way the index does not model (a ".." or "//" in it, a short name with "~", a
// byte that is not ASCII, a trailing dot or space) is kUnknown and goes to the disk as before. The folders on the way to a file are in the index too, so a
// name that is a folder is kYes (the disk decides what opening a folder does).
enum class LayerHas { kUnknown, kYes, kNo };

class LayerFileIndex {
public:
	// files: every file of the layer's folder, relative to it, in any case, with "/" or "\".
	explicit LayerFileIndex(const std::vector<std::string> &files);
	// asked: the name the engine gives the layer, as it gives it.
	LayerHas Has(const std::string &asked) const;
	size_t Size() const { return keys_.size(); }

private:
	std::unordered_set<std::string> keys_;
};
