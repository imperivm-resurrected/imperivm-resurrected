// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>

// What the game's saves leave out of a match (core/exactstate.h), so that one that is loaded goes on as if it had never stopped.
std::string ExactSaveTake();
bool ExactSavePut(const std::string &packed);

// While one lives, the saves that the game writes carry the state after all it reads back.
struct ExactSaveToFile {
	ExactSaveToFile();
	~ExactSaveToFile();
	ExactSaveToFile(const ExactSaveToFile &) = delete;
	ExactSaveToFile &operator=(const ExactSaveToFile &) = delete;
};
std::string ExactSaveRead(const char *gamePath);

void InstallExactSave(bool knownExe);
