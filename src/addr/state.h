// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>

namespace addr {

inline constexpr uintptr_t kCmdContextInts = 0x0081b2d0;
inline constexpr uintptr_t kCmdContextParam = 0x008210c8;
inline constexpr uintptr_t kCmdContextText2 = 0x008210e4;
inline constexpr uintptr_t kCmdContextText3 = 0x00821100;
inline constexpr uintptr_t kExpFromArmyDivider = 0x00821298;
inline constexpr uintptr_t kMinPopulation = 0x00824ae8;
inline constexpr uintptr_t kSaveName = 0x00830254;
inline constexpr uintptr_t kIngameChatDialog = 0x009969c4;
inline constexpr uintptr_t kCmdRegistry = 0x009969dc;
inline constexpr uintptr_t kConquestMapData = 0x00996ab0;
inline constexpr uintptr_t kMapView = 0x00996ff0;
inline constexpr uintptr_t kGame = 0x00996ff4;
inline constexpr uintptr_t kPausedMenu = 0x0099700c;
inline constexpr uintptr_t kSyncHashes = 0x009a7054;
inline constexpr uintptr_t kGhostMinHealthPercent = 0x009a7080;
inline constexpr uintptr_t kCustomItemDefs = 0x009a7214;
inline constexpr uintptr_t kMap = 0x009a721c;
inline constexpr uintptr_t kDecorEntities = 0x009a7a78;
inline constexpr uintptr_t kMapNotes = 0x009bdaa0;
inline constexpr uintptr_t kGameNotes = 0x009bdaa4;
inline constexpr uintptr_t kNoteManager = 0x009bdaa8;
inline constexpr uintptr_t kPlayerProfile = 0x009bdac0;
inline constexpr uintptr_t kLoadStream = 0x009bdaf8;
inline constexpr uintptr_t kPersistVersion = 0x009bdafc;
// GamePlay/LoyaltyIncreasePerUnit, read once by CVXSettlement::UpdateLoyaltyByGarrison.
inline constexpr uintptr_t kLoyaltyIncreasePerUnit = 0x009bf790;
inline constexpr uintptr_t kDamageAmplify = 0x009bf7a0;
// GamePlay/LoyaltyInterval: how often CVXSettlement::UpdateLoyaltyByGarrison runs for a settlement, in ms.
inline constexpr uintptr_t kLoyaltyInterval = 0x009bf7a8;
inline constexpr uintptr_t kBaseFireRate = 0x009bf7b0;
// GamePlay/LoyaltySettlementsInitial: a new settlement's loyalty is ten times it (CVXSettlement ctor 005c3e60).
inline constexpr uintptr_t kLoyaltySettlementsInitial = 0x009bf7bc;
inline constexpr uintptr_t kProductionFoodBase = 0x009bf7c0;
inline constexpr uintptr_t kExpThresholds = 0x009bf880;
inline constexpr uintptr_t kHealthInHolderFactor = 0x009c08fc;
// g_pUnitBonuses, the bonuses scripts give units (Unit::AddBonus), by handle: CVXUnitBonuses::Find in addr/world.h.
inline constexpr uintptr_t kUnitBonuses = 0x009c0914;
// The land's right-button drag that turns a hero's troops (CSelectionManager::OnMessage 005ea4e0): set on the press (message 121h) and cleared only
// by the release on the land (122h); while set, another press is ignored.
inline constexpr uintptr_t kFormDirDragActive = 0x009c0924;
// The dragged hero leads a formation, and the arrow shown. While both are set, IssueDefaultCommand 005e6050 queues its move after the
// turn instead of in place of the orders.
inline constexpr uintptr_t kFormDirHasFormation = 0x009c0928;
inline constexpr uintptr_t kFormDirFeedback = 0x009c092c;
inline constexpr uintptr_t kSelectionManager = 0x009c0938;
// Where the drag began, on the map (x, y).
inline constexpr uintptr_t kFormDirDragStart = 0x009c093c;
// g_pFormationDB, the formations of data/formations.xml: its default's name (std::string) at +8; FindClass in addr/world.h.
inline constexpr uintptr_t kFormationDB = 0x009c0988;
inline constexpr uintptr_t kPaletteShaderCache = 0x009dcce4;
inline constexpr uintptr_t kVisibleMgr = 0x009edd18;
inline constexpr uintptr_t kHealthBarMode = 0x009edd20;
inline constexpr uintptr_t kLanguageSettings = 0x00a6a618;
inline constexpr uintptr_t kUiLocalization = 0x00a77e94;
inline constexpr uintptr_t kSoundManager = 0x00a78420;
inline constexpr uintptr_t kUIRoot = 0x00a7abf0;
inline constexpr uintptr_t kHelpDlg = 0x00a7ac1c;
inline constexpr uintptr_t kConfirmDlg = 0x00a83134;
inline constexpr uintptr_t kConquestGameDlg = 0x00a83138;
inline constexpr uintptr_t kDiplomacyDlg = 0x00a83140;
inline constexpr uintptr_t kMenuFrame = 0x00a8336c;
inline constexpr uintptr_t kNotesDialog = 0x00a8352c;
inline constexpr uintptr_t kStatisticsDlg = 0x00a83778;
inline constexpr uintptr_t kGameSpyManager = 0x00a83798;
inline constexpr uintptr_t kWinOs = 0x00a87340;
inline constexpr uintptr_t kEditorMode = 0x00a8734c;
inline constexpr uintptr_t kSaveRequest = 0x00a87350;
inline constexpr uintptr_t kLoadRequest = 0x00a87354;
inline constexpr uintptr_t kReplayRequest = 0x00a87358;
inline constexpr uintptr_t kConfigInvalidTerrains = 0x00a87378;
inline constexpr uintptr_t kLoadingSavedGame = 0x00a87390;
inline constexpr uintptr_t kConfigNewPf = 0x00a877b0;
inline constexpr uintptr_t kConstIni = 0x00a877b4;
inline constexpr uintptr_t kGameSettings = 0x00a87c48;

}
