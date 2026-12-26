// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

void InstallModernAudio(bool knownExe);
#include <windows.h>

#include <cstdint>

#include <string>
#include <vector>

bool DmShimCreate(REFCLSID clsid, LPVOID *out);
// 0 chat message, 1 invitation, 2 someone joins, 3 a patron joins; a ranked game's result: 4 won, 5 lost, 6 a new rank, 7 a rank lost;
// 8 the horn that calls the player (hooks/alerts.h).
void UiSoundPlay(int kind);
// The sample `key` (0 to 5), the bytes of a .wav that stay the same for it, heard at `volume` (0 to 1): a sound already playing only
// changes its volume. Cut, fading, after `maxMs` when above 0.
void SoundSamplePlay(int key, const std::vector<uint8_t> &wav, float volume, int maxMs);
// A sound of one channel that goes on for as long as the game runs: `read` fills each stretch on the audio thread, where it may not wait
// for anything. Only one. False while there is no output to play it on.
bool SoundStreamStart(unsigned rate, void (*read)(void *ctx, float *out, unsigned frames), void *ctx);
bool DmShimPausePath(void *path, bool pause);
// Whether the game's sound goes through miniaudio (the modern audio).
bool DmShimReady();
void DmShimSetMasterVolume(int percent);
std::vector<std::string> DmShimOutputDevices();
// An empty name, or one that is not connected, is the default device.
void DmShimSetOutputDevice(const std::string &name);
