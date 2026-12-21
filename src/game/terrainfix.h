// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

// The land's blending reads a few bytes past the end of a transition mask once a row is done (the bytes are never used). When the mask
// ends at the end of its memory the game crashes there; with this the read gets zeros instead.
void InstallTerrainFix(bool knownExe);
