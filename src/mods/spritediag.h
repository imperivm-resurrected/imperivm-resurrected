// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>

// Diagnostics for sprites that are too big or too thin (the thin dark lines over the fog: docs of PR "research/thin-lines"). On by default, a handful of
// lines per session (core/diagcap.h), nothing per frame.
void InstallSpriteDiag(bool knownExe);
// Whether a sprite of an entity folder ("buildings/x/y", lowercase) was too big or too thin when the engine read it this session.
bool SpriteDiagFolderIsOdd(const std::string &folder);
