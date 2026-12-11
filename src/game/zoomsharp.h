// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

// The big map's picture at twice the game's width, and the heroes it plots told to game/zoomheroes.h.
//
// The game makes the picture of a map without its own (CVXGame::InitMapView) at about 512 pixels across, from the coarsest terrain
// tiles that fit (minimap/zoom32 for a 16384 map), and stretches it over the whole screen. With [Map] SharpMap it takes the next finer
// set (zoom16, zoom8 at the finest), so the picture is about 1024 pixels across. The terrain, its entities and the fog all follow the
// picture's size; a map that ships its own picture (user_art explored) and the editor's pictures are left as they are.
void InstallZoomSharp(bool knownExe);
