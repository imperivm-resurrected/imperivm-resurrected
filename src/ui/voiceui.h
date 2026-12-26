// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <vector>

#include "net/voice.h"
#include "ui/uikit.h"

// What the voice chat shows: the loudspeaker beside a name, and in a match who is talking.
constexpr int kVoiceIcon = 24;
enum class VoiceMark { Idle, Talking, Muted };
// A square of `size`, from x and centred on cy; while Talking, the louder the more waves (`level`, as VoiceLevel). The muted one is red with a cross.
void PaintVoiceIcon(ui::Painter &p, int x, int cy, VoiceMark mark, COLORREF ink, int level = -1, int size = kVoiceIcon);

// Who is talking in the room, on one line for the way back to it: one loudspeaker and the names. How wide it is, up to `room`; 0 with nobody.
int VoiceLineWidth(ui::Painter &p, const std::vector<VoiceSpeaker> &speakers, int room);
void PaintVoiceLine(ui::Painter &p, int x, int y, int w, int h, const std::vector<VoiceSpeaker> &speakers);

// A player of that list: their colour, the loudspeaker and the name.
constexpr int kVoiceRowH = 36;
int VoiceRowWidth(ui::Painter &p, const VoiceSpeaker &who);
void PaintVoiceRow(ui::Painter &p, int x, int y, int w, const VoiceSpeaker &who);

// Who is talking, at the left edge of the frame: under the top bar and well over the chat and the game's notices.
void PaintVoiceList(uint32_t *buf, int w, int h, const std::vector<VoiceSpeaker> &speakers);
