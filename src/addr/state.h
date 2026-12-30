// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>

namespace addr {

// The AI's tables by race: the classes, techs and training commands of its six kinds of unit, and its arena's unit and hire command.
inline constexpr uintptr_t kRaceUnitClasses = 0x0081a388;
inline constexpr uintptr_t kRaceUnitTechs = 0x0081a448;
inline constexpr uintptr_t kRaceTrainCommands = 0x0081a508;
inline constexpr uintptr_t kRaceArenaClasses = 0x0081a5c8;
inline constexpr uintptr_t kRaceArenaCommands = 0x0081a5e8;
// The name an object is cast to a shot (an arrow in flight) with.
inline constexpr uintptr_t kArrowShotClassName = 0x0081b22c;
inline constexpr uintptr_t kCmdContextInts = 0x0081b2d0;
inline constexpr uintptr_t kCmdContextParam = 0x008210c8;
inline constexpr uintptr_t kCmdContextText2 = 0x008210e4;
inline constexpr uintptr_t kCmdContextText3 = 0x00821100;
inline constexpr uintptr_t kExpFromArmyDivider = 0x00821298;
inline constexpr uintptr_t kMinPopulation = 0x00824ae8;
// What LoadReplayFile returns for a file it cannot read (a const char *): the game says so and goes back to where it was.
inline constexpr uintptr_t kErrInvalidFormat = 0x00826bf8;
inline constexpr uintptr_t kSaveName = 0x00830254;
inline constexpr uintptr_t kUpdateCheckInfo = 0x008379e4;
// CPathGoalSampler: the tiles with goals (left, top, right, bottom, inclusive), the corner of its table and the table (132 a column, 32
// bytes each: the goal's point, below zero without one).
inline constexpr uintptr_t kPathGoals = 0x008379f0;
// The nearest point to the goals.
inline constexpr uintptr_t kPathGoalNearest = 0x008bfc10;
// Pointers to the goals in that table, and how many.
inline constexpr uintptr_t kPathGoalList = 0x008c41b4;
inline constexpr uintptr_t kPathGoalListCount = 0x008c5154;
// How many goals there are.
inline constexpr uintptr_t kPathGoalCount = 0x008c5174;
// The goals a unit can stand on, two numbers each (first and end).
inline constexpr uintptr_t kPathGoalPoints = 0x008c517c;
inline constexpr uintptr_t kPathGoalPointsEnd = 0x008c5180;
inline constexpr uintptr_t kPathfinder = 0x008c528c;
// How the last search of a path ended (0 at a goal, 1 without goals, 2 neither), the pathfinder searching (its table at 8, the table's side
// in tiles at 12), the goal's point and the point of the goal found.
inline constexpr uintptr_t kPathResult = 0x008c52bc;
inline constexpr uintptr_t kPathfinderNow = 0x008c52c4;
inline constexpr uintptr_t kPathGoalPoint = 0x008c52c8;
inline constexpr uintptr_t kPathFoundPoint = 0x008c52d0;
inline constexpr uintptr_t kIngameChatDialog = 0x009969c4;
inline constexpr uintptr_t kCmdRegistry = 0x009969dc;
// The vector of every CVXSetOpQuery of the match (its first, last and end are the next three words).
inline constexpr uintptr_t kSetOpQueries = 0x00996a30;
inline constexpr uintptr_t kConquestMapData = 0x00996ab0;
inline constexpr uintptr_t kMapView = 0x00996ff0;
inline constexpr uintptr_t kGame = 0x00996ff4;
// g_viewLocked: the player cannot move the view nor use the map's icons (cinematics).
inline constexpr uintptr_t kViewLocked = 0x00996ff8;
inline constexpr uintptr_t kPausedMenu = 0x0099700c;
inline constexpr uintptr_t kSyncHashes = 0x009a7054;
inline constexpr uintptr_t kGhostMinHealthPercent = 0x009a7080;
inline constexpr uintptr_t kCustomItemDefs = 0x009a7214;
inline constexpr uintptr_t kMap = 0x009a721c;
inline constexpr uintptr_t kDecorEntities = 0x009a7a78;
// maybe_g_decorAnimPhases: int[256][64], the ms each kind of decor rests between two turns of its animation, by its place in its square.
inline constexpr uintptr_t kDecorRests = 0x009a7e78;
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
// The CVXTeamStatus: the two scoreboards of a match.
inline constexpr uintptr_t kTeamStatus = 0x009bf87c;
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
// The head node of the std::list of every formation (CVXFormObj *).
inline constexpr uintptr_t kFormations = 0x009c0980;
// g_pFormationDB, the formations of data/formations.xml: its default's name (std::string) at +8; FindClass in addr/world.h.
inline constexpr uintptr_t kFormationDB = 0x009c0988;
// The game's CDirTable, which kVectorToDir works on: a table for each count of directions, built on first use.
inline constexpr uintptr_t kDirTable = 0x009c09b0;
// maybe_g_terrainOverlayCallbacks: null, or a list whose head node is its second dword, of functions the console and the editor hook into
// the drawing of the land (CVXTerrain::RenderStrips calls each one). Empty in a match.
inline constexpr uintptr_t kTerrainOverlayCallbacks = 0x009c0d14;
// The big map (CVXZoomMap *), null until the windows of a match are made.
inline constexpr uintptr_t kPaletteShaderCache = 0x009dcce4;
// g_pSelectionImages, the CSelectionImages with the rings of UI/selections.
inline constexpr uintptr_t kSelectionImages = 0x009dcce8;
// g_lightGbLut: ushort[32][1024], the green and the blue of a pixel of the land under each level of light.
inline constexpr uintptr_t kLightGbLut = 0x009dd508;
// g_lightRedLut: ushort[32][32], the red of a pixel of the land (already in its place) under each level of light.
inline constexpr uintptr_t kLightRedLut = 0x009ed508;
inline constexpr uintptr_t kVisibleMgr = 0x009edd18;
inline constexpr uintptr_t kHealthBarMode = 0x009edd20;
// maybe_g_bFlaggedLayersTranslucent: the layers marked xray are drawn at 40 percent while it is set.
inline constexpr uintptr_t kFlaggedLayersTranslucent = 0x009edd38;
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
// Not null: objects are told when they are selected (slot 53 of their vtable).
inline constexpr uintptr_t kObjectsShowSelected = 0x00a87330;
// The CMessageHeap; slot 8 of its vtable posts a message.
inline constexpr uintptr_t kMessageHeap = 0x00a8733c;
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
