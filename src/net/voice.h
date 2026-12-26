// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

// The voice chat, over Steam's network: while its key is held, or whenever they talk (Config::voiceMode), everybody in the room hears the player, and in
// a match only their team, or the enemies too when both want it (Config::voiceEnemies). The microphone,
// the sending and the receiving are the Steam thread's (steamnet_internal.h, VoicePump); nothing here touches the simulation.

// The keyboard is in a text field of the mod, and whether that field has text.
struct VoiceTyping {
	bool field = false, text = false;
	// Tab goes from one field to another there.
	bool tabs = false;
};
// On the game thread, often: where the player is and with whom, and which key it is.
void VoiceGameTick(const VoiceTyping &typing);

// Steam is ready to carry voices, and the player wants them.
bool VoiceAvailable();
// The same, whatever the player wants.
bool VoiceSupported();
// The player, or somebody they hear, is talking now.
bool VoiceSpeaking(uint64_t id);
// How loud they are now, 0 to 100; -1 when it is not known.
int VoiceLevel(uint64_t id);
// Until the game closes, in the rooms and the matches. The player's own is their microphone, while it is always on (VoiceMicOpen).
bool VoiceMuted(uint64_t id);
void VoiceSetMuted(uint64_t id, bool muted);
bool VoiceMicOpen();

// The player tries the microphone and hears themselves, and nobody else does: until 500 ms after the last call. `gate`: only what would go out
// with the microphone always on. `microphone`: as Config::microphone.
void VoiceTest(bool gate, const std::string &microphone);
// How loud the player is in the test, 0 to 100; -1 without one.
int VoiceTestLoudness();
// The microphone is wanted and cannot be opened.
bool VoiceMicrophoneFailed();

struct VoiceSpeaker {
	std::string name;
	// 0xRRGGBB.
	uint32_t rgb = 0;
	bool muted = false;
	// Nobody there can hear them: the player only.
	bool alone = false;
	// As VoiceLevel.
	int level = -1;
};
// Who is talking in the match being played, the player first; also for a moment when they turn their microphone on or off.
std::vector<VoiceSpeaker> VoiceMatchSpeakers();
// The same in the room, for the screens that do not show its table; without colours.
std::vector<VoiceSpeaker> VoiceRoomSpeakers();
// The SteamID of a player of the match, by index, while they and the player may hear each other; 0 for any other.
uint64_t VoiceMatchPlayer(int player);
