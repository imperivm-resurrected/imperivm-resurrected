// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// The microphone, through miniaudio. A thread of its own opens and closes it, which may take a while: nothing here waits for it.
constexpr unsigned kMicrophoneRate = 16000;

std::vector<std::string> MicrophoneList();
// On or off. An empty name, or one that is not connected, is the default device of Windows.
void MicrophoneSet(bool on, const std::string &name = std::string());
// What it has recorded since the last time, up to `cap` samples of one channel and always an even number of them. Once it is off, what was
// left to read; turning it on forgets it.
size_t MicrophoneRead(int16_t *out, size_t cap);
// It should be on and cannot be opened: there is none, or Windows does not let the game use it. It goes on trying.
bool MicrophoneFailed();
