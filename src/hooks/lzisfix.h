// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

// The game's save-file compressor (LzisCompress) measures the distance to an earlier match with a signed compare of buffer addresses, which is only right
// while the buffer is below 2 GB. In a process that has more than 2 GB (Proton gives gbr.exe 4 GB) a buffer at 0x80000000 or higher makes an empty hash slot
// look like a match at address 0 and the game reads it: it crashed when a match or the editor was started (profiles/lastsettings.usr is compressed first).
// The two compares are made unsigned.
void InstallLzisFix(bool knownExe);
