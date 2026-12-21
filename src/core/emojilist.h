// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

// Every emoji, by category: UTF-8, each with a space after it. tools/gen-emoji.js writes them.
const int kEmojiCategories = 9;
const char *EmojiList(int category);
