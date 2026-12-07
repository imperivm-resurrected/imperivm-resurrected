// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <optional>
#include <string>

bool GameIsMultiplayer();
std::optional<bool> GameReplayFreeAttachment();
void GameStageReplayFreeAttachment(const std::string &vfsPath, std::optional<bool> freeAttach);
void *GameLoadReplayWithRules(const char *vfsPath, void *(__cdecl *load)(const char *));
