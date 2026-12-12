// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>

namespace addr {

inline constexpr uintptr_t kTileLineVisit = 0x0040b1b0;
inline constexpr uintptr_t kTraceTileLine = 0x0040b2b0;
inline constexpr uintptr_t kSmoothPath = 0x0040c6b0;
inline constexpr uintptr_t kPathReset = 0x00417790;
inline constexpr uintptr_t kTransportChangeDetachHero = 0x00417e19;
inline constexpr uintptr_t kPathSetGoalPoint = 0x0041a4c0;
inline constexpr uintptr_t kComputeNeeds = 0x0041c0e0;
inline constexpr uintptr_t kOnUnitRemoved = 0x0041eee0;
inline constexpr uintptr_t kAddSquadUnitsIsDead = 0x0042832c;
inline constexpr uintptr_t kCreatePlayerAI = 0x00434ca0;
inline constexpr uintptr_t kBestTemple = 0x00435750;
inline constexpr uintptr_t kBestProtPosFirstUnit = 0x0043a6f5;
inline constexpr uintptr_t kBestProtPosFirstUnitAgain = 0x0043a704;
inline constexpr uintptr_t kGetFirstUnit = 0x00443df0;
inline constexpr uintptr_t kGetSquad = 0x00444190;
inline constexpr uintptr_t kGetClassCount = 0x004441e0;
inline constexpr uintptr_t kSquadRemoveUnitHandle = 0x00444750;
inline constexpr uintptr_t kSquadizeSquadRead = 0x0044756c;
inline constexpr uintptr_t kSquadizeNextUnit = 0x00447584;
inline constexpr uintptr_t kThreadLookIsDead = 0x0044779e;
inline constexpr uintptr_t kAiUpdate = 0x00448dd0;
inline constexpr uintptr_t kAiAddOrder = 0x004494c0;
inline constexpr uintptr_t kConquestGameGetClassName = 0x004cce90;
inline constexpr uintptr_t kGetBonus = 0x004da370;
inline constexpr uintptr_t kBuildingRepair = 0x004dba60;
inline constexpr uintptr_t kCatapultByRace = 0x004e3b30;
inline constexpr uintptr_t kDiplomacyExecute = 0x004e5f80;
// CVXCmdUI::CVXCmdUI (__fastcall memory of 36 bytes): an order of the interface (fields as CSelectionManager::OnMessage fills them).
inline constexpr uintptr_t kCmdUiCtor = 0x004e88c0;
inline constexpr uintptr_t kQueryGetResults = 0x004f9490;
inline constexpr uintptr_t kConquestTintColor = 0x00500c60;
inline constexpr uintptr_t kConquestFindTerritory = 0x00500fd0;
inline constexpr uintptr_t kConquestIsAttackable = 0x00501030;
inline constexpr uintptr_t kCalcAttackOutcome = 0x0050ff30;
inline constexpr uintptr_t kResolveAttack = 0x00511550;
inline constexpr uintptr_t kProcessDeath = 0x005141b0;
inline constexpr uintptr_t kIsExplored = 0x00515950;
// CVXMapObj::DestroyWithVisual (__fastcall object): ends its threads, frees its visual and the object.
inline constexpr uintptr_t kDestroyWithVisual = 0x00517fb0;
inline constexpr uintptr_t kSetPaused = 0x0051d2e0;
inline constexpr uintptr_t kSetCurrentPlayer = 0x0051d5b0;
inline constexpr uintptr_t kGameUpdate = 0x0051e940;
inline constexpr uintptr_t kShowPausedMenu = 0x0051ee80;
// CVXGame::InitMapView (vtable slot 14, 752 bytes): it makes the big map's picture of a map without one (GenerateMiniMapImage with no file name).
inline constexpr uintptr_t kInitMapView = 0x005218c0;
inline constexpr uintptr_t kInitMapViewEnd = 0x00521bb0;
inline constexpr uintptr_t kRandomDrawSite = 0x005223b5;
inline constexpr uintptr_t kDeclareDefeated = 0x00522f90;
inline constexpr uintptr_t kDeclareTeamVictory = 0x00523260;
inline constexpr uintptr_t kCreateWorldCore = 0x00526200;
inline constexpr uintptr_t kGhostDamageCallback = 0x0052b550;
inline constexpr uintptr_t kCalcArmyExpBonus = 0x0052d7a0;
inline constexpr uintptr_t kHeroAvailableSkillPoints = 0x0052da80;
inline constexpr uintptr_t kHeroMovePointPathReset = 0x0052e830;
inline constexpr uintptr_t kHeroMovePointIdleCheck = 0x0052e84c;
inline constexpr uintptr_t kHeroMoveObjPathReset = 0x0052eaa5;
inline constexpr uintptr_t kHeroMoveObjIdleCheck = 0x0052eac1;
inline constexpr uintptr_t kUpdateArmyExperience = 0x0052fc50;
inline constexpr uintptr_t kItemsReaderLoadFile = 0x00535c50;
inline constexpr uintptr_t kIsAnimIdle = 0x0053cfc0;
inline constexpr uintptr_t kRemoveFromMap = 0x0053d6a0;
inline constexpr uintptr_t kStopAnimation = 0x0053d730;
inline constexpr uintptr_t kGetInterpolatedPosition = 0x0053d830;
inline constexpr uintptr_t kVisionRun = 0x0053e910;
// CVXMapObj::IsVisibleToPlayer (__thiscall, player): whether the object is in sight of that player now.
inline constexpr uintptr_t kMapObjectVisibleToPlayer = 0x0053e970;
inline constexpr uintptr_t kGetHeightAt = 0x0053eaa0;
inline constexpr uintptr_t kSetPosition = 0x0053f000;
inline constexpr uintptr_t kHasProjectileClass = 0x0053f5b0;
// CVXMapObj::IsMilitary (__fastcall obj).
inline constexpr uintptr_t kIsMilitary = 0x00540130;
inline constexpr uintptr_t kStartVictoryScripts = 0x00541020;
inline constexpr uintptr_t kLoadDecorsIni = 0x005441d0;
// RefreshMapVisualsAfterTerrainEdit: the visuals of the objects and decor on the map made again (after the palette cache is cleared).
inline constexpr uintptr_t kRefreshMapVisuals = 0x00548930;
inline constexpr uintptr_t kMapSettlementSite = 0x0054ed96;
inline constexpr uintptr_t kMapSettlementSkip = 0x0054ee6d;
inline constexpr uintptr_t kRequestPause = 0x005503b0;
inline constexpr uintptr_t kRequestUnpause = 0x00550400;
inline constexpr uintptr_t kRequestPauseOnline = 0x00550450;
inline constexpr uintptr_t kNoteManagerRemoveNote = 0x005580e0;
inline constexpr uintptr_t kNoteManagerCtor = 0x005583a0;
inline constexpr uintptr_t kRestoreNoteIcons = 0x005586f0;
inline constexpr uintptr_t kRestoreNoteIconsLoadImage = 0x005587a7;
constexpr uintptr_t kCrashFixSites[] = {0x0055f500, 0x0057177c, 0x005717f6, 0x005aae23, 0x005aae73};
// CVXPlayer::Serialize (__thiscall, the archive): the "Player" section of a save, its colour among it.
inline constexpr uintptr_t kPlayerSerialize = 0x00564780;
inline constexpr uintptr_t kComputePlayerTotals = 0x0056a6e0;
// CPlayerProfile::Save (__thiscall, the path or null): writes profiles/<dir>/player.ini, the last room's options among it.
inline constexpr uintptr_t kProfileSave = 0x0056b7d0;
inline constexpr uintptr_t kGenerateRandomMap = 0x00587e60;
inline constexpr uintptr_t kRandomMapRacePrefixes = 0x0058988d;
inline constexpr uintptr_t kFindTemplateByPrefix = 0x0058dfc0;
inline constexpr uintptr_t kPlaceTownTemplate = 0x0058e3c0;
inline constexpr uintptr_t kFindTownTemplate = 0x00590bd0;
inline constexpr uintptr_t kFindVillageTemplate = 0x00590ec0;
inline constexpr uintptr_t kLoadReplayFile = 0x00596960;
inline constexpr uintptr_t kSingleSettingsCtor = 0x00597370;
inline constexpr uintptr_t kPersistMpCheck = 0x00597da9;
inline constexpr uintptr_t kSaveGameToFile = 0x005983c0;
inline constexpr uintptr_t kLoadGameFromFile = 0x005984b0;
// CVXScriptClass::GetEntity (__fastcall cls): the class's graphics, loaded from its .ent.xml and animations the first time it is asked.
inline constexpr uintptr_t kScriptClassGetEntity = 0x0059a780;
inline constexpr uintptr_t kScriptObjDamage = 0x005a7720;
inline constexpr uintptr_t kSetHealth = 0x005a7a00;
inline constexpr uintptr_t kGetRaceName = 0x005a7b90;
inline constexpr uintptr_t kGetRaceLetter = 0x005a7c00;
inline constexpr uintptr_t kScriptObjIsValidTarget = 0x005b1da0;
inline constexpr uintptr_t kBuildStatsText = 0x005b3380;
inline constexpr uintptr_t kOnKilled = 0x005b5ca0;
inline constexpr uintptr_t kLoadScrollSettings = 0x005b7fe0;
inline constexpr uintptr_t kMapScrollHook = 0x005b8100;
inline constexpr uintptr_t kIsDemoPlayback = 0x005bde80;
inline constexpr uintptr_t kCreateSettings = 0x005bfb90;
inline constexpr uintptr_t kMakeRandomName = 0x005bff50;
inline constexpr uintptr_t kUpdateProduction = 0x005c1080;
inline constexpr uintptr_t kDamageRandomGarrisonUnit = 0x005c2d00;
inline constexpr uintptr_t kCalcFireRate = 0x005c2fb0;
inline constexpr uintptr_t kSettlementSetPlayer = 0x005c4eb0;
// CVXSettlement::UpdateLoyaltyByGarrison (__thiscall settlement, thread; ret 4): its garrison's loyalty, every LoyaltyInterval.
inline constexpr uintptr_t kUpdateLoyaltyByGarrison = 0x005c5690;
inline constexpr uintptr_t kScoreVisibleUpdate = 0x005cae60;
inline constexpr uintptr_t kScoreVisibleDraw = 0x005cb100;
inline constexpr uintptr_t kGetLevelFromExp = 0x005d28c0;
inline constexpr uintptr_t kDrainLockTime = 0x005d2981;
inline constexpr uintptr_t kSentryFlagsByte = 0x005d332b;
inline constexpr uintptr_t kUnitSetPosition = 0x005d39e0;
inline constexpr uintptr_t kGotoLatentSetGoalPoint = 0x005d43a6;
inline constexpr uintptr_t kClearCurseBless = 0x005d4800;
inline constexpr uintptr_t kUnitUpdateAction = 0x005d5b60;
inline constexpr uintptr_t kUnitGotoSetGoalPoint = 0x005d645c;
inline constexpr uintptr_t kUnitGotoIdleCheck = 0x005d654a;
inline constexpr uintptr_t kUnitGotoEnterSetGoalPoint = 0x005d68c3;
inline constexpr uintptr_t kFormAcceptMovePathReset = 0x005d79e2;
inline constexpr uintptr_t kFormAcceptMoveIdleCheck = 0x005d79f3;
inline constexpr uintptr_t kRecalcStats = 0x005d9df0;
inline constexpr uintptr_t kRegenTick = 0x005da890;
inline constexpr uintptr_t kUnitOnDeathFinish = 0x005db230;
inline constexpr uintptr_t kPerformAttack = 0x005dc650;
inline constexpr uintptr_t kRevealOnAttackJump = 0x005dc8be;
inline constexpr uintptr_t kCollectHeroFirstUnit = 0x005de853;
inline constexpr uintptr_t kCollectMageFirstUnit = 0x005de8f7;
inline constexpr uintptr_t kCollectMageMember = 0x005de96f;
inline constexpr uintptr_t kCollectMageNextMember = 0x005de9b1;
inline constexpr uintptr_t kCollectMember = 0x005dea2f;
inline constexpr uintptr_t kCollectNextMember = 0x005dea71;
// CVXUnitBonuses::Find (__thiscall table, handle): a unit's script bonus, or null (read by RecalcStats 005d9df0).
inline constexpr uintptr_t kUnitBonusesFind = 0x005e0530;
inline constexpr uintptr_t kBeginBoxSelect = 0x005e1330;
inline constexpr uintptr_t kCommitPendingSelection = 0x005e1380;
// CSelectionManager::ApplyHolderGroupSelection (__fastcall manager): what a right click does to the selection first (OnMapClick, OnMessage).
inline constexpr uintptr_t kApplyHolderGroupSelection = 0x005e1420;
// CSelectionManager::IsSelectionControllable (__fastcall manager): the selection takes the player's orders.
inline constexpr uintptr_t kIsSelectionControllable = 0x005e14c0;
inline constexpr uintptr_t kInfobarSwitch = 0x005e18f0;
inline constexpr uintptr_t kPostCloseGameMenu = 0x005e19b0;
inline constexpr uintptr_t kToggleGameMenu = 0x005e1a20;
inline constexpr uintptr_t kLoadCornerImages = 0x005e2120;
inline constexpr uintptr_t kEndBoxSelect = 0x005e3180;
inline constexpr uintptr_t kSetInterfaceHidden = 0x005e31e0;
inline constexpr uintptr_t kBoxSelect = 0x005e32d0;
// CSelectionManager::SendSelectionDelta (__thiscall manager): tells the other players the selection before an order.
inline constexpr uintptr_t kSendSelectionDelta = 0x005e5cf0;
// CSelectionManager::IssueDefaultCommand (__thiscall manager, point, handle; ret 8; handle FFFFh for none): the right click's order on the target, attack for
// an enemy.
inline constexpr uintptr_t kIssueDefaultCommand = 0x005e6050;
// CSelectionManager::OnFormDirDragEnd (__fastcall manager): the release of the land's right drag, the default order where it began.
inline constexpr uintptr_t kOnFormDirDragEnd = 0x005e6ae0;
// CSelectionManager::SetCurrentCommand (__thiscall manager, command; ret 4): null drops the order waiting for its target.
inline constexpr uintptr_t kSetCurrentCommand = 0x005e6bd0;
inline constexpr uintptr_t kSetPlacementFlag = 0x005e7070;
inline constexpr uintptr_t kApplySelection = 0x005e7910;
// CSelectionManager::AddToSelection (__thiscall manager, object, 1; ret 8): what the big map's click on an object does after clearing the
// selection (OnMapClick 005e8d10); the game decides there what may be selected.
inline constexpr uintptr_t kAddToSelection = 0x005e7d80;
inline constexpr uintptr_t kClearSelection = 0x005e7e50;
inline constexpr uintptr_t kInitForPlayer = 0x005e80c0;
// CSelectionManager::OnMessage, the start of a right-button drag that turns a hero's troops: `cmp ecx, [eax+70h]; jne` (the selected
// hero's owner against the local player), and where the jne goes when it is not.
inline constexpr uintptr_t kFormDirOwnerCheck = 0x005ea874;
inline constexpr uintptr_t kFormDirOwnerSkip = 0x005ea8aa;
// CVXFormObj::CVXFormObj (__thiscall this, hero, class name, 0, 0, 1): a hero's formation, of the default class when the hero is made or loaded.
inline constexpr uintptr_t kFormObjCtor = 0x005f3a80;
// CVXFormObj::GetAllUnits (__thiscall formation, vector, 0; ret 8): the formation's units, the hero among them.
inline constexpr uintptr_t kFormationAllUnits = 0x005f46e0;
// CVXFormationDB::FindClass (__thiscall db, name): a formation class, or null.
inline constexpr uintptr_t kFormationFindClass = 0x005f6260;
// CVXFog: draw, test a visible object, resample a rectangle, refresh objects, and update the view and its shading.
inline constexpr uintptr_t kWorldFogDraw = 0x00604df0;
inline constexpr uintptr_t kWorldFogHidesObject = 0x00605e10;
inline constexpr uintptr_t kWorldFogResample = 0x00607190;
inline constexpr uintptr_t kWorldFogViewChanged = 0x006078e0;
inline constexpr uintptr_t kWorldFogRefreshObjects = 0x00607c70;
inline constexpr uintptr_t kWorldFogUpdate = 0x00607c90;
inline constexpr uintptr_t kScrollRowsCountJump = 0x00607e71;
// BuildColorShadeTable64 (__cdecl, RGB555 colour, ushort[64] out): the 64 shades a player's units are drawn with.
inline constexpr uintptr_t kBuildColorShadeTable = 0x00607ea0;
inline constexpr uintptr_t kLoadRleFile = 0x0060ca20;
inline constexpr uintptr_t kCreateEntityImage = 0x0060cb20;
inline constexpr uintptr_t kZoomMapHide = 0x0060e5a0;
// ZoomMapGetObjColor (object in ESI): its RGB555 colour on the big map, white or blue while selected.
inline constexpr uintptr_t kZoomMapGetObjColor = 0x0060fb90;
// ZoomMapPlotUnitDot (object in EAX): its 2x2 dot on the big map's picture (the zoom dialog's working picture), where the game shows it.
inline constexpr uintptr_t kZoomMapPlotUnitDot = 0x0060fca0;
// CVXZoomMapOutlineIcon::OnDraw (__thiscall, drawing context, area painted): a settlement's outline in its owner's colour, centred on its position.
inline constexpr uintptr_t kZoomOutlineIconDraw = 0x00610ed0;
// CVXZoomMapOutlineIcon::HitTest (__thiscall, int point[2] of the parent), slot 29 of its vtable: the point in its rect (shorts at
// its +16) with a pixel of its dark mask on its left and on its right, on its row.
inline constexpr uintptr_t kZoomOutlineIconHitTest = 0x00611130;
// CVXZoomMap::DrawLinkArrows: the dotted line, with its arrow, between a settlement and the one it supplies (the map lists them).
inline constexpr uintptr_t kZoomMapDrawLinks = 0x006124f0;
inline constexpr uintptr_t kZoomMapOnDraw = 0x00612fc0;
inline constexpr uintptr_t kZoomFogOverlay = 0x006154a0;
// MiniMapEntityCache (144 bytes): its ctor (__thiscall cache, zoom 8/16/32) and GetEntityBitmap (__thiscall cache, entity): the entity's
// picture on the big map's, minimap/zoom%d/entities/<name>.bmp, 32 bits with the alpha in the high byte, kept locked in the cache.
inline constexpr uintptr_t kMiniMapCacheCtor = 0x00616b00;
inline constexpr uintptr_t kRebuild = 0x00616c40;
// GenerateMiniMapImage (__cdecl, std::string *file, progress callback): the big map's picture, terrain and entities from minimap/zoomN with
// N = 2^shift; the shift is the smallest with (world width >> 10) < 2^shift, worked out at kMiniMapShiftSite (sar eax, 0Ah; xor ecx, ecx).
inline constexpr uintptr_t kGenerateMiniMapImage = 0x00616f10;
inline constexpr uintptr_t kMiniMapShiftSite = 0x00616f63;
inline constexpr uintptr_t kZoomMapUpdate = 0x00617580;
// CPaletteShaderCache::Clear (__fastcall, the cache in kPaletteShaderCache): forgets the palettes made from the players' shades.
inline constexpr uintptr_t kPaletteShaderCacheClear = 0x0061ae00;
inline constexpr uintptr_t kMiniMapEntityBitmap = 0x0061db20;
// CVXTerrain::BlitBlock, 7503 bytes: draws a block of land, blending the transition masks with MMX. Its four pixel loops read the next 4
// bytes of the mask (movd mm1, [eax] and mov edx, [eax]) before they test the count left, so past a row's end once the row is done.
inline constexpr uintptr_t kTerrainBlitBlock = 0x0061f8a0;
inline constexpr uintptr_t kTerrainBlitBlockEnd = 0x006215ef;
inline constexpr uintptr_t kScreenToMap = 0x006243b0;
// CVXVisibleMgr::RectToTileMask (__thiscall: rect, 128-bit column mask out, first and last row out; 0 off the view) and
// CVXVisibleMgr::GetDirtyRects (__thiscall: rects out, how many at most; returns how many): the redraw grid's cells, 16 px.
inline constexpr uintptr_t kVisibleMgrRectToTileMask = 0x00625840;
inline constexpr uintptr_t kVisibleMgrGetDirtyRects = 0x00625a00;
inline constexpr uintptr_t kVisibleMgrInvalidateRect = 0x00625d80;
inline constexpr uintptr_t kDirtyGridRowsJump = 0x00625dcf;
inline constexpr uintptr_t kVisibleMgrInvalidateMap = 0x00625f00;
inline constexpr uintptr_t kVisibleMgrSetViewRect = 0x006265c0;
inline constexpr uintptr_t kViewScrollSurfaceJump = 0x00626843;
inline constexpr uintptr_t kCollectDirtyFilterJump = 0x00626cf8;
inline constexpr uintptr_t kCenterOn = 0x00627300;
inline constexpr uintptr_t kMapViewCtor = 0x006274a0;
inline constexpr uintptr_t kMapViewRender = 0x00627950;
inline constexpr uintptr_t kVisibleMgrRefreshAllBounds = 0x00627db0;
inline constexpr uintptr_t kMapViewOnKey = 0x00627ef0;
inline constexpr uintptr_t kDrawVisibleObjHealthBar = 0x0062ac80;
// CUIControl::ContainsPoint (__thiscall, short point[2]): the point in the control's rect, and the control enabled. The window under the
// mouse is found with it (CWindow::FindChildAtPoint 006320f0).
inline constexpr uintptr_t kUIControlContainsPoint = 0x006628c0;
inline constexpr uintptr_t kReleaseCachedFile = 0x0067d2a0;
inline constexpr uintptr_t kFindThread = 0x00687820;
inline constexpr uintptr_t kDestroyQuickIconBar = 0x006bcba0;
inline constexpr uintptr_t kQuickIconRenderIcon = 0x006bcd00;
inline constexpr uintptr_t kQuickIconUpdateRect = 0x006bd070;
inline constexpr uintptr_t kQuickIconOnMouse = 0x006bd2a0;
inline constexpr uintptr_t kQuickIconRefresh = 0x006bd570;
inline constexpr uintptr_t kQuickIconShowTooltip = 0x006bda80;
inline constexpr uintptr_t kQuickIconDraw = 0x006bdd60;
inline constexpr uintptr_t kQuickIconBarRefreshAll = 0x006be060;
inline constexpr uintptr_t kQuickIconBarLoadImages = 0x006be090;
inline constexpr uintptr_t kQuickIconBarOnMouse = 0x006be230;
inline constexpr uintptr_t kQuickIconCtor = 0x006be2f0;
inline constexpr uintptr_t kCreateQuickIconBar = 0x006be540;
inline constexpr uintptr_t kGetRaceFolderName = 0x006c2fa0;
inline constexpr uintptr_t kDiplomacyApply = 0x006cb680;
inline constexpr uintptr_t kShowDiplomacyDialog = 0x006cbfd0;
inline constexpr uintptr_t kMultiHumans = 0x006cc1c0;
inline constexpr uintptr_t kEmptyMenuOnShow = 0x006cc2d0;
inline constexpr uintptr_t kCreateEmptySelectionMenu = 0x006cc5b0;
inline constexpr uintptr_t kBuildQuickSavePath = 0x006cc700;
inline constexpr uintptr_t kRequestQuitToMenu = 0x006cebf0;
inline constexpr uintptr_t kCreateGameFromSettings = 0x007482c0;
inline constexpr uintptr_t kRunMainMenuLoop = 0x00748600;
inline constexpr uintptr_t kRequestLoadGame = 0x00749990;
inline constexpr uintptr_t kProcessPendingGameRequests = 0x00749fd0;
inline constexpr uintptr_t kAiVtable = 0x007ac76c;
inline constexpr uintptr_t kSquadVtable = 0x007b13c8;
inline constexpr uintptr_t kSettlementVtable = 0x007cea80;
inline constexpr uintptr_t kShipVtable = 0x007cf598;
// CVXZoomMapOutlineIcon's vtable, which its ctor (00611cf0) sets at +0.
inline constexpr uintptr_t kZoomOutlineIconVtable = 0x007d6a50;
// Its slot for HitTest, which holds kZoomOutlineIconHitTest.
inline constexpr uintptr_t kZoomOutlineIconHitTestSlot = 0x007d6ac4;
inline constexpr uintptr_t kFeedbackClassName = 0x00821178;
inline constexpr uintptr_t kMapObjClassName = 0x008212b8;
inline constexpr uintptr_t kScriptObjClassName = 0x00821350;
inline constexpr uintptr_t kScrollSpeedMin = 0x00824688;
inline constexpr uintptr_t kScrollSpeedMax = 0x0082468c;
inline constexpr uintptr_t kScrollStepMax = 0x00824690;
inline constexpr uintptr_t kScrollRefresh = 0x00824694;
inline constexpr uintptr_t kScrollEdge = 0x00824698;
inline constexpr uintptr_t kScrollInitialWait = 0x0082469c;
inline constexpr uintptr_t kScrollStepAlign = 0x008246a0;
// g_pszClassNameCVXTeleport, the name a map object is cast to a teleport (a cave) with.
inline constexpr uintptr_t kTeleportClassName = 0x00824be0;
inline constexpr uintptr_t kGameSpecialNames = 0x00824bf0;
inline constexpr uintptr_t kUnitClassName = 0x00824d10;
inline constexpr uintptr_t kVisibleObjClassName = 0x008250f8;
// g_aiProfileList, the vector of the AI profiles (the folders of data/ai): its first and last strings.
inline constexpr uintptr_t kAiProfilesBegin = 0x008c8dec;
inline constexpr uintptr_t kAiProfilesEnd = 0x008c8df0;
// g_bAIEnabled, Config.ini [system] AIEnabled: InitGlobalAI starts no AI without it (the RE used to give this name to kAiInitted).
inline constexpr uintptr_t kAiEnabled = 0x008c8e50;
inline constexpr uintptr_t kAiInitted = 0x008c8e58;
inline constexpr uintptr_t kScrollToken = 0x009bdb78;
inline constexpr uintptr_t kScrollBits = 0x009bdb84;
inline constexpr uintptr_t kZoomMapGlobal = 0x009d2cc0;
inline constexpr uintptr_t kRedrawWholeView = 0x00a782e0;
inline constexpr uintptr_t kQuickIconBarGlobal = 0x00a7ac3c;

}
