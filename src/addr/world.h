// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>

namespace addr {

// CPathGoalSampler::Recast (__fastcall sampler): the list of the goals a unit can stand on, made once for each sample.
inline constexpr uintptr_t kPathGoalsRecast = 0x0040a310;
inline constexpr uintptr_t kTileLineVisit = 0x0040b1b0;
inline constexpr uintptr_t kTraceTileLine = 0x0040b2b0;
inline constexpr uintptr_t kSPathInit = 0x0040bcf0;
inline constexpr uintptr_t kSmoothPath = 0x0040c6b0;
// TryStepPoint (__cdecl point, dx, dy): moves it when that tile of the map is open.
inline constexpr uintptr_t kTryStepPoint = 0x0040dc90;
// CSmartPathData::GetRegionAt (__thiscall graph: x, y; ret 8): the area of a point of the map.
inline constexpr uintptr_t kPathRegionAt = 0x0040e340;
// std::vector<int>::insert (__thiscall list: where, count, pointer to the value), with the game's memory.
inline constexpr uintptr_t kIntVectorInsert = 0x0040ea30;
// CVXSmartPathfinder::ComputeBlockedPortals (__thiscall finder: gate, what it cuts; ret 8).
inline constexpr uintptr_t kComputeBlockedPortals = 0x00412540;
// CVXSmartPathfinder::FindPath (__thiscall finder: start, then five more): a way from one area of the map to the next.
inline constexpr uintptr_t kPathFindSmart = 0x004138d0;
// PathCoopQuery::ChooseEvasionPoint (__fastcall query): where a unit goes when another stands on its step.
inline constexpr uintptr_t kPathCoopEvade = 0x00416a00;
// CVXPathCoop::Advance (__thiscall path, where, time; ret 8): the next step, or a wait when another unit is on it.
inline constexpr uintptr_t kPathCoopAdvance = 0x004172b0;
inline constexpr uintptr_t kPathReset = 0x00417790;
inline constexpr uintptr_t kPathGateShut = 0x00417dc0;
inline constexpr uintptr_t kTransportChangeDetachHero = 0x00417e19;
inline constexpr uintptr_t kPathRetryInit = 0x00418e90;
inline constexpr uintptr_t kPathRunPathfinder = 0x00419110;
inline constexpr uintptr_t kPathSetGoalPoint = 0x0041a4c0;
// CSectorTable::ResetNodes (__fastcall table) and CTileAStar::Search (__thiscall search: x, y, pointer to whether it got there): the search
// of a path over the tiles.
inline constexpr uintptr_t kPathResetNodes = 0x0041ac80;
inline constexpr uintptr_t kPathSearch = 0x0041b140;
// CVXTilePathfinder::FindPath (__thiscall: start, then five more): the tile of the start is open while it runs.
inline constexpr uintptr_t kPathFind = 0x0041bc60;
// CCounterUnits::FindClass (__thiscall: name) and ComputeNeeds, the push of the path its Load reads, and what loads it as the AI starts (cdecl).
inline constexpr uintptr_t kFindCounterClass = 0x0041beb0;
inline constexpr uintptr_t kComputeNeeds = 0x0041c0e0;
inline constexpr uintptr_t kCounterUnitsPathPush = 0x0041c28a;
inline constexpr uintptr_t kInitCounterUnits = 0x0041c690;
inline constexpr uintptr_t kOnUnitRemoved = 0x0041eee0;
// maybe_SquadHasUnitOutsideHolder (GAIKA.AllEnemiesInHolder): its call to GetFirstUnit, whose answer it reads unchecked.
inline constexpr uintptr_t kOutsideHolderFirstUnit = 0x00422eb7;
// Squad::HasFreedom and the count of a class of units in a squad (GAIKA.Count): what reads each unit (ecx, eax) unchecked and where they go for
// the next one.
inline constexpr uintptr_t kSquadHasFreedomUnit = 0x00427b29;
inline constexpr uintptr_t kSquadHasFreedomNext = 0x00427b43;
inline constexpr uintptr_t kSquadCountTypeUnit = 0x00428039;
inline constexpr uintptr_t kSquadCountTypeNext = 0x00428053;
inline constexpr uintptr_t kAddSquadUnitsIsDead = 0x0042832c;
// Where the AI asks for the order a unit follows (GetCommand) and takes none for an answer: Squad.TakeNearbyItems, FoodComing and SendFoodWagon;
// below, CalcGoAround, SquadList::Train and the search of a ship to go on.
inline constexpr uintptr_t kTakeNearbyItemsCommand = 0x004295c4;
inline constexpr uintptr_t kFoodComingCommand = 0x0042a6c0;
inline constexpr uintptr_t kSendFoodWagonCommand = 0x0042a8de;
// GAIKA.GetDistToArmies: its call to GetFirstUnit, what reads the answer (eax) unchecked and the next army.
inline constexpr uintptr_t kDistToArmiesFirstUnit = 0x0042c425;
inline constexpr uintptr_t kDistToArmiesLeader = 0x0042c42a;
inline constexpr uintptr_t kDistToArmiesNext = 0x0042c463;
// Squad.CalcGoAround: its call to GetCommand.
inline constexpr uintptr_t kCalcGoAroundCommand = 0x0042e619;
inline constexpr uintptr_t kCreatePlayerAI = 0x00434ca0;
inline constexpr uintptr_t kBestTemple = 0x00435750;
inline constexpr uintptr_t kTrainCommand = 0x00436c1d;
// ObjList::DoSiege (__cdecl: ObjList, target, how many machines, state): the order of Squad::Siege and ObjList::Siege.
inline constexpr uintptr_t kDoSiege = 0x004383c0;
inline constexpr uintptr_t kBestProtPosFirstUnit = 0x0043a6f5;
inline constexpr uintptr_t kBestProtPosFirstUnitAgain = 0x0043a704;
inline constexpr uintptr_t kFindTransportCommand = 0x00441806;
// CVXUnit::CalcEval (__cdecl): what a unit is worth for the AI, of which its squad adds the low 16 bits.
inline constexpr uintptr_t kUnitCalcEval = 0x004439d0;
inline constexpr uintptr_t kGetFirstUnit = 0x00443df0;
inline constexpr uintptr_t kGetSquad = 0x00444190;
inline constexpr uintptr_t kGetClassCount = 0x004441e0;
inline constexpr uintptr_t kSquadRemoveUnitHandle = 0x00444750;
inline constexpr uintptr_t kSquadizeSquadRead = 0x0044756c;
inline constexpr uintptr_t kSquadizeNextUnit = 0x00447584;
inline constexpr uintptr_t kThreadLookIsDead = 0x0044779e;
inline constexpr uintptr_t kAiUpdate = 0x00448dd0;
inline constexpr uintptr_t kAiAddOrder = 0x004494c0;
// maybe_AdjustSquadPresenceByAIAwareness, the same: its call, what reads the answer and where it says the squad is not coming.
inline constexpr uintptr_t kPresenceFirstUnit = 0x0044ec64;
inline constexpr uintptr_t kPresenceLeader = 0x0044ec69;
inline constexpr uintptr_t kPresenceNone = 0x0044ecaf;
// An empty __thiscall of one argument: what most classes have in a slot they do not use.
inline constexpr uintptr_t kNothingRet4 = 0x004a3d70;
constexpr uintptr_t kConquestRaceLimits[] = {0x004ccbe9, 0x00505e17, 0x00506562};
inline constexpr uintptr_t kConquestGameGetClassName = 0x004cce90;
// The UpdateVisual (slot 23) of the classes that move the layers of their visual, hide it or hold it at a frame.
inline constexpr uintptr_t kArrowShotUpdateVisual = 0x004d9960;
inline constexpr uintptr_t kGetBonus = 0x004da370;
// CVXBuilding::TakeDamage (__thiscall: damage); the class whose buildings pass none of it to their garrison is in kFakeTowerType.
inline constexpr uintptr_t kBuildingTakeDamage = 0x004db950;
inline constexpr uintptr_t kBuildingRepair = 0x004dba60;
inline constexpr uintptr_t kCatapultUpdateVisual = 0x004e1c50;
// CVXCatapult and CVXOutpost (__thiscall, ret 4): a tower for each of the points of type 7 of their picture.
inline constexpr uintptr_t kCatapultCreateTowers = 0x004e38d0;
inline constexpr uintptr_t kCatapultByRace = 0x004e3b30;
// CVXCatapult::BeginDeath (__fastcall).
inline constexpr uintptr_t kCatapultBeginDeath = 0x004e3fd0;
inline constexpr uintptr_t kCatapultShotUpdateVisual = 0x004e4320;
inline constexpr uintptr_t kDiplomacyExecute = 0x004e5f80;
// CVXCmdUI::CVXCmdUI (__fastcall memory of 36 bytes): an order of the interface (fields as CSelectionManager::OnMessage fills them).
inline constexpr uintptr_t kCmdUiCtor = 0x004e88c0;
// ExecuteCommandOnObjList (__cdecl list, command, point, handle of the object aimed at, whether it replaces the
// orders before, a number for the command's script, player who gives it): gives each object of the list (a deque of
// handles at +8) its own order. One click calls it once for each subgroup and class, always with the point of the click.
inline constexpr uintptr_t kGiveOrder = 0x004ef3d0;
// CVXCmdDefault::Execute (__fastcall command): the right click's order, for the player's whole selection.
inline constexpr uintptr_t kDefaultOrderExecute = 0x004f5400;
// CVXSetOpQuery::~CVXSetOpQuery, and in it the jump over the loop that takes the query out of those made of it.
inline constexpr uintptr_t kSetOpQueryDtor = 0x004fa0d0;
inline constexpr uintptr_t kSetOpQueryForgetJump = 0x004fa164;
// CVXSetOpQuery::CVXSetOpQuery (__thiscall memory of 104 bytes: operation, query, query, 1).
inline constexpr uintptr_t kSetOpQueryCtor = 0x004fb1b0;
// vector<CVXAQuery*>::_Insert_n (__thiscall vector: place, 1, pointer to the value).
inline constexpr uintptr_t kQueryVectorInsert = 0x004fbbd0;
// CVXMap::ForEachObjectInRect with CClassObjCollector (__thiscall map: area, collector).
inline constexpr uintptr_t kCollectClassInRect = 0x004fd2d0;
inline constexpr uintptr_t kFindOrCreateSetOpQuery = 0x004fe490;
inline constexpr uintptr_t kPersistSetOpQueries = 0x004fe590;
inline constexpr uintptr_t kConquestTintColor = 0x00500c60;
inline constexpr uintptr_t kConquestFindTerritory = 0x00500fd0;
inline constexpr uintptr_t kConquestIsAttackable = 0x00501030;
inline constexpr uintptr_t kCalcAttackOutcome = 0x0050ff30;
inline constexpr uintptr_t kResolveAttack = 0x00511550;
inline constexpr uintptr_t kProcessDeath = 0x005141b0;
inline constexpr uintptr_t kIsExplored = 0x00515950;
// CVXMapObj::DestroyWithVisual (__fastcall object): ends its threads, frees its visual and the object.
inline constexpr uintptr_t kDestroyWithVisual = 0x00517fb0;
inline constexpr uintptr_t kFeedbackUpdateVisual = 0x00517fd0;
// CVXFeedback::SetPosition (__thiscall: point, two flags; ret 12).
inline constexpr uintptr_t kFeedbackSetPosition = 0x00518350;
inline constexpr uintptr_t kFireSmokeUpdateVisual = 0x0051a620;
inline constexpr uintptr_t kFlyingUnitUpdateVisual = 0x0051b300;
inline constexpr uintptr_t kInitGameDataSystems = 0x0051cfd0;
inline constexpr uintptr_t kSetPaused = 0x0051d2e0;
inline constexpr uintptr_t kSetCurrentPlayer = 0x0051d5b0;
inline constexpr uintptr_t kShutdownGameDataSystems = 0x0051db90;
inline constexpr uintptr_t kLoadGameData = 0x0051e040;
inline constexpr uintptr_t kUnloadGameData = 0x0051e360;
inline constexpr uintptr_t kGameUpdate = 0x0051e940;
// CVXUIPauseMenu::DrawBackground (__thiscall, dc, inclusive shorts; ret 8).
inline constexpr uintptr_t kPauseMenuBackground = 0x0051ecb0;
inline constexpr uintptr_t kShowPausedMenu = 0x0051ee80;
// CVXGame::InitMapView (vtable slot 14, 752 bytes): it makes the big map's picture of a map without one (GenerateMiniMapImage with no file name).
inline constexpr uintptr_t kInitMapView = 0x005218c0;
inline constexpr uintptr_t kInitMapViewEnd = 0x00521bb0;
inline constexpr uintptr_t kRandomDrawSite = 0x005223b5;
inline constexpr uintptr_t kDeclareDefeated = 0x00522f90;
inline constexpr uintptr_t kDeclareTeamVictory = 0x00523260;
inline constexpr uintptr_t kHideFogAndRefresh = 0x00523f70;
inline constexpr uintptr_t kCreateWorldCore = 0x00526200;
inline constexpr uintptr_t kGateUpdateVisual = 0x00529340;
// CVXGate::GetBlockLine (__thiscall gate: two points; ret 8): the line it shuts, from end to end.
inline constexpr uintptr_t kGateBlockLine = 0x00529380;
inline constexpr uintptr_t kBuildingLeavesOutside = 0x005295d0;
// CVXGate::RestoreBlockedLine and UnblockLine (__fastcall, gate): the tiles under a gate as they were, and open.
inline constexpr uintptr_t kGateTilesBack = 0x0052a540;
inline constexpr uintptr_t kGateTilesOpen = 0x0052b130;
inline constexpr uintptr_t kGhostDamageCallback = 0x0052b550;
inline constexpr uintptr_t kCalcArmyExpBonus = 0x0052d7a0;
inline constexpr uintptr_t kHeroAvailableSkillPoints = 0x0052da80;
inline constexpr uintptr_t kHeroMovePointPathReset = 0x0052e830;
inline constexpr uintptr_t kHeroMovePointIdleCheck = 0x0052e84c;
inline constexpr uintptr_t kHeroMoveObjPathReset = 0x0052eaa5;
inline constexpr uintptr_t kHeroMoveObjIdleCheck = 0x0052eac1;
inline constexpr uintptr_t kUpdateArmyExperience = 0x0052fc50;
inline constexpr uintptr_t kItemsReaderLoadFile = 0x00535c50;
inline constexpr uintptr_t kLinkIntoCell = 0x0053ce50;
// CVXMapObj::StartAnimThread (__thiscall: delay): the timer that moves the object's animation on.
inline constexpr uintptr_t kStartAnimThread = 0x0053ced0;
// CVXMapObj::RecalcAnimTimes (__fastcall object): when each part of its animation ends, or none if it plays nothing.
inline constexpr uintptr_t kRecalcAnimTimes = 0x0053cf30;
inline constexpr uintptr_t kIsAnimIdle = 0x0053cfc0;
inline constexpr uintptr_t kUnlinkFromCell = 0x0053d630;
inline constexpr uintptr_t kRemoveFromMap = 0x0053d6a0;
inline constexpr uintptr_t kStopAnimation = 0x0053d730;
inline constexpr uintptr_t kGetInterpolatedPosition = 0x0053d830;
// CVXMapObj::StartAnimation (__thiscall: animation, from x, y, towards x, y, delay, duration; -1, -1 a point not given, 0 its own duration).
inline constexpr uintptr_t kStartAnimation = 0x0053e6c0;
inline constexpr uintptr_t kVisionRun = 0x0053e910;
// CVXMapObj::IsVisibleToPlayer (__thiscall, player): whether the object is in sight of that player now.
inline constexpr uintptr_t kMapObjectVisibleToPlayer = 0x0053e970;
inline constexpr uintptr_t kGetHeightAt = 0x0053eaa0;
inline constexpr uintptr_t kSetPosition = 0x0053f000;
inline constexpr uintptr_t kHasProjectileClass = 0x0053f5b0;
inline constexpr uintptr_t kMapDtor = 0x0053fc70;
// CVXMapObj::IsSentry (__fastcall object).
inline constexpr uintptr_t kIsSentry = 0x005400c0;
// CVXMapObj::IsMilitary (__fastcall obj).
inline constexpr uintptr_t kIsMilitary = 0x00540130;
inline constexpr uintptr_t kStartVictoryScripts = 0x00541020;
inline constexpr uintptr_t kMapGates = 0x00542180;
inline constexpr uintptr_t kLoadDecorsIni = 0x005441d0;
// RebuildPassabilityInRect (__cdecl, rect): the closed tiles of a part of the map made again.
inline constexpr uintptr_t kRebuildPassability = 0x00547700;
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
inline constexpr uintptr_t kOutpostCreateTowers = 0x005641d0;
// CVXPlayer::Serialize (__thiscall, the archive): the "Player" section of a save, its colour among it.
inline constexpr uintptr_t kPlayerSerialize = 0x00564780;
// CVXPlayer::SetRelation (__thiscall player: other player, relation, on).
inline constexpr uintptr_t kPlayerSetRelation = 0x005652f0;
inline constexpr uintptr_t kComputePlayerTotals = 0x0056a6e0;
// CPlayerProfile::Save (__thiscall, the path or null): writes profiles/<dir>/player.ini, the last room's options among it.
inline constexpr uintptr_t kProfileSave = 0x0056b7d0;
// CVXThreadable::StartQueryThread (__fastcall query).
inline constexpr uintptr_t kStartQueryThread = 0x00571650;
inline constexpr uintptr_t kGenerateRandomMap = 0x00587e60;
inline constexpr uintptr_t kRandomMapRacePrefixes = 0x0058988d;
inline constexpr uintptr_t kFindTemplateByPrefix = 0x0058dfc0;
inline constexpr uintptr_t kPlaceTownTemplate = 0x0058e3c0;
inline constexpr uintptr_t kFindTownTemplate = 0x00590bd0;
inline constexpr uintptr_t kFindVillageTemplate = 0x00590ec0;
inline constexpr uintptr_t kLoadReplayFile = 0x00596960;
inline constexpr uintptr_t kSingleSettingsCtor = 0x00597370;
// PersistSavedGame (__thiscall, of an object it does not use: stream): the whole match, written or read as the stream says.
inline constexpr uintptr_t kPersistSavedGame = 0x00597cd0;
inline constexpr uintptr_t kPersistMpCheck = 0x00597da9;
inline constexpr uintptr_t kSaveGameToFile = 0x005983c0;
inline constexpr uintptr_t kLoadGameFromFile = 0x005984b0;
inline constexpr uintptr_t kCommandVoidWait = 0x00598a0e;
inline constexpr uintptr_t kCommandPointWait = 0x00598b1e;
inline constexpr uintptr_t kCommandObjectWait = 0x00598c6a;
inline constexpr uintptr_t kCommandItemObjectWait = 0x00598daa;
inline constexpr uintptr_t kCommandItemPointWait = 0x00598f16;
inline constexpr uintptr_t kCommandListPointWait = 0x00599085;
// CVXScriptClass::GetEntity (__fastcall cls): the class's graphics, loaded from its .ent.xml and animations the first time it is asked.
inline constexpr uintptr_t kScriptClassGetEntity = 0x0059a780;
inline constexpr uintptr_t kScriptObjDamage = 0x005a7720;
inline constexpr uintptr_t kSetHealth = 0x005a7a00;
inline constexpr uintptr_t kGetRaceName = 0x005a7b90;
inline constexpr uintptr_t kGetRaceLetter = 0x005a7c00;
inline constexpr uintptr_t kScriptObjSetPlayer = 0x005aa0a0;
inline constexpr uintptr_t kCreateCommandByName = 0x005aef20;
inline constexpr uintptr_t kCancelCommand = 0x005b07d0;
inline constexpr uintptr_t kScriptObjIsValidTarget = 0x005b1da0;
inline constexpr uintptr_t kBuildStatsText = 0x005b3380;
inline constexpr uintptr_t kOnKilled = 0x005b5ca0;
inline constexpr uintptr_t kLoadScrollSettings = 0x005b7fe0;
inline constexpr uintptr_t kMapScrollHook = 0x005b8100;
inline constexpr uintptr_t kIsDemoPlayback = 0x005bde80;
inline constexpr uintptr_t kCreateSettings = 0x005bfb90;
inline constexpr uintptr_t kMakeRandomName = 0x005bff50;
// CVXSettlement::RepayLoan (__thiscall settlement, gold; ret 4): the gold left after paying the loan.
inline constexpr uintptr_t kRepayLoan = 0x005c1010;
inline constexpr uintptr_t kUpdateProduction = 0x005c1080;
inline constexpr uintptr_t kDamageRandomGarrisonUnit = 0x005c2d00;
inline constexpr uintptr_t kCalcFireRate = 0x005c2fb0;
inline constexpr uintptr_t kSettlementSetPlayer = 0x005c4eb0;
// CVXSettlement::UpdateLoyaltyByGarrison (__thiscall settlement, thread; ret 4): its garrison's loyalty, every LoyaltyInterval.
inline constexpr uintptr_t kUpdateLoyaltyByGarrison = 0x005c5690;
inline constexpr uintptr_t kShipUpdateVisual = 0x005c6760;
// CVXScoreVisible::Relayout: fastcall(visual), the scoreboard of F4 to the bottom right of the view.
inline constexpr uintptr_t kScoreVisibleRelayout = 0x005cad20;
inline constexpr uintptr_t kScoreVisibleDraw = 0x005cb100;
// CVXTeamStatus: fastcall(status); RefreshLayout also takes, on the stack, whether the global spells are placed again.
inline constexpr uintptr_t kTeamStatusRefreshLayout = 0x005cbaa0;
inline constexpr uintptr_t kTeamStatusPrevMode = 0x005cbb90;
inline constexpr uintptr_t kTeamStatusNextMode = 0x005cbbe0;
// Both scoreboards shown or hidden as they were chosen, and placed again.
inline constexpr uintptr_t kRefreshTeamStatus = 0x005cbc60;
inline constexpr uintptr_t kGetLevelFromExp = 0x005d28c0;
inline constexpr uintptr_t kDrainLockTime = 0x005d2981;
inline constexpr uintptr_t kSentryFlagsByte = 0x005d332b;
inline constexpr uintptr_t kUnitSetPosition = 0x005d39e0;
inline constexpr uintptr_t kUnitEnterHolder = 0x005d3e10;
inline constexpr uintptr_t kUnitExitHolder = 0x005d3f20;
inline constexpr uintptr_t kGotoLatentSetGoalPoint = 0x005d43a6;
inline constexpr uintptr_t kClearCurseBless = 0x005d4800;
// CVXUnit's slot 46 (__thiscall unit, command, whether it replaces the orders before; ret 8): an order a player or the AI gives it.
// The orders of its own scripts and of its formation take other ways.
inline constexpr uintptr_t kUnitGiveCommand = 0x005d5a20;
inline constexpr uintptr_t kUnitUpdateAction = 0x005d5b60;
inline constexpr uintptr_t kScriptUnitGoto = 0x005d61b0;
inline constexpr uintptr_t kUnitGotoSetGoalPoint = 0x005d645c;
inline constexpr uintptr_t kUnitGotoIdleCheck = 0x005d654a;
inline constexpr uintptr_t kUnitGotoEnterSetGoalPoint = 0x005d68c3;
inline constexpr uintptr_t kFormAcceptMovePathReset = 0x005d79e2;
inline constexpr uintptr_t kFormAcceptMoveIdleCheck = 0x005d79f3;
inline constexpr uintptr_t kRecalcStats = 0x005d9df0;
inline constexpr uintptr_t kRegenTick = 0x005da890;
// CVXUnit::DetachHero (__fastcall unit): out of its hero's army; nothing when it is in none.
inline constexpr uintptr_t kUnitDetachHero = 0x005db190;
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
// PickFilter_IsSelectable (__cdecl object): whether the mouse may pick it. PickScriptObjAt (__cdecl point) and
// CSelectionManager::UpdateHoverObject (__thiscall manager, point): the object at a projected point; the second keeps it in the manager.
inline constexpr uintptr_t kPickFilterSelectable = 0x005e1b80;
inline constexpr uintptr_t kPickScriptObjAt = 0x005e1cd0;
inline constexpr uintptr_t kUpdateHoverObject = 0x005e1d30;
// CSelectionManager::ShowCommandHint: what the order would do, written by its target in the game's view.
inline constexpr uintptr_t kShowCommandHint = 0x005e1df0;
inline constexpr uintptr_t kLoadCornerImages = 0x005e2120;
inline constexpr uintptr_t kEndBoxSelect = 0x005e3180;
inline constexpr uintptr_t kSetInterfaceHidden = 0x005e31e0;
inline constexpr uintptr_t kBoxSelect = 0x005e32d0;
// CSelectionManager::SelectSimilarOrArmy (__fastcall manager), 386 bytes: a double click's selection, the hero's army or what is like the
// object under the mouse in a BoxSelect of the game's view.
inline constexpr uintptr_t kSelectSimilarOrArmy = 0x005e4370;
// CSelectionManager::UpdateCursorAtMouse (__thiscall manager, rect by value, ctrl): the cursor and the hint of what a click would do.
inline constexpr uintptr_t kUpdateCursorAtMouse = 0x005e4ff0;
// CSelectionManager::SendSelectionDelta (__thiscall manager): tells the other players the selection before an order.
inline constexpr uintptr_t kSendSelectionDelta = 0x005e5cf0;
// CSelectionManager::IssueDefaultCommand (__thiscall manager, point, handle; ret 8; handle FFFFh for none): the right click's order on the target, attack for
// an enemy.
inline constexpr uintptr_t kIssueDefaultCommand = 0x005e6050;
// CSelectionManager::UpdatePlacementPreview (__fastcall manager): the ghost of the siege engine or the mist to be placed, at the manager's point.
inline constexpr uintptr_t kUpdatePlacementPreview = 0x005e63b0;
// In it, once the class of a siege engine's ghost is chosen by the race of the selection: its name is in EBX.
inline constexpr uintptr_t kPlacementGhostChosen = 0x005e65b1;
// CSelectionManager::OnFormDirDragEnd (__fastcall manager): the release of the land's right drag, the default order where it began.
inline constexpr uintptr_t kOnFormDirDragEnd = 0x005e6ae0;
// CSelectionManager::SetCurrentCommand (__thiscall manager, command; ret 4): null drops the order waiting for its target.
inline constexpr uintptr_t kSetCurrentCommand = 0x005e6bd0;
inline constexpr uintptr_t kSetPlacementFlag = 0x005e7070;
// CSelectionManager::AddToSelection (__thiscall manager, object, 1; ret 8): what the big map's click on an object does after clearing the
// selection (OnMapClick 005e8d10); the game decides there what may be selected.
inline constexpr uintptr_t kAddToSelection = 0x005e7d80;
inline constexpr uintptr_t kClearSelection = 0x005e7e50;
inline constexpr uintptr_t kInitForPlayer = 0x005e80c0;
inline constexpr uintptr_t kCycleHero = 0x005e88e0;
// CSelectionManager::OnMessage (__thiscall manager, message, point, wheel).
inline constexpr uintptr_t kSelectionOnMessage = 0x005ea4e0;
// CSelectionManager::OnMessage, the start of a right-button drag that turns a hero's troops: `cmp ecx, [eax+70h]; jne` (the selected
// hero's owner against the local player), and where the jne goes when it is not.
inline constexpr uintptr_t kFormDirOwnerCheck = 0x005ea874;
inline constexpr uintptr_t kFormDirOwnerSkip = 0x005ea8aa;
// CSelectionManager::OnMessage, the wheel: its call to CycleHeroSelection (__thiscall manager, steps; ret 4), which selects another
// of the player's heroes and centres the view on it.
inline constexpr uintptr_t kWheelHeroCall = 0x005eaab7;
// CVXWarehouse::GetTransportObjType (__thiscall: 1 by ship): the class of the wagon or ship.
inline constexpr uintptr_t kWarehouseTransportType = 0x005eed10;
// CVXWarehouse::CreateTransport (__thiscall: amount, 0 gold or 1 food, 1 by ship; ret 12): the mule or ship made with it, null with none.
inline constexpr uintptr_t kCreateTransport = 0x005eed90;
// CVXFormObj::CVXFormObj (__thiscall this, hero, class name, 0, 0, 1): a hero's formation, of the default class when the hero is made or loaded.
inline constexpr uintptr_t kFormObjCtor = 0x005f3a80;
// CVXFormObj::GetAllUnits (__thiscall formation, vector, 0; ret 8): the formation's units, the hero among them.
inline constexpr uintptr_t kFormationAllUnits = 0x005f46e0;
// CVXFormObj::Persist (__thiscall formation: stream).
inline constexpr uintptr_t kFormationPersist = 0x005f4b80;
// CVXFormationDB::FindClass (__thiscall db, name): a formation class, or null.
inline constexpr uintptr_t kFormationFindClass = 0x005f6260;
// CDirTable::VectorToDir (__thiscall on kDirTable): a (short x, short y) vector to one of n directions. It builds its table for n
// the first time; only called once that table exists.
inline constexpr uintptr_t kVectorToDir = 0x005f8530;
// CVXDecorObj::CreateVisual (slot 10): the objects whose visual is a CVXVisibleDecorObj.
inline constexpr uintptr_t kDecorObjCreateVisual = 0x005fce30;
// LoadEntityXmlFile (__cdecl: file, where the entity goes): what is wrong with it, or null. With its images.
inline constexpr uintptr_t kLoadEntityFile = 0x006010b0;
// ClearEntityCache: deletes every entity (and what it holds) of the cache that LoadEntity fills, and empties its two maps.
inline constexpr uintptr_t kClearEntityCache = 0x00602250;
// UnloadEntity(name): takes one entity out of that cache by the name it was loaded under: frees what it holds and erases it from both maps.
inline constexpr uintptr_t kUnloadEntity = 0x006025b0;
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
// CVXZoomMap::OnKey: its key opens the big map, and closes it when pressed again or let go after being held; closing it centres the view where it was.
inline constexpr uintptr_t kZoomMapOnKey = 0x0060e3b0;
inline constexpr uintptr_t kZoomMapHide = 0x0060e5a0;
// CVXZoomMapOutlineIcon::UpdateVisibility: every 200 ms, shows or hides the outline by whether the local player explored its settlement.
inline constexpr uintptr_t kZoomOutlineIconUpdateVisibility = 0x0060e950;
// ZoomMapGetObjColor (object in ESI): its RGB555 colour on the big map, white or blue while selected.
inline constexpr uintptr_t kZoomMapGetObjColor = 0x0060fb90;
// ZoomMapPlotUnitDot (object in EAX): its 2x2 dot on the big map's picture (the zoom dialog's working picture), where the game shows it.
inline constexpr uintptr_t kZoomMapPlotUnitDot = 0x0060fca0;
// CVXZoomMap::Show: opens the big map (__fastcall, this adjusted by its thunk).
inline constexpr uintptr_t kZoomMapShow = 0x006109c0;
// CVXZoomMapOutlineIcon::OnDraw (__thiscall, drawing context, area painted): a settlement's outline in its owner's colour, centred on its position.
inline constexpr uintptr_t kZoomOutlineIconDraw = 0x00610ed0;
// CVXZoomMapOutlineIcon::HitTest (__thiscall, int point[2] of the parent), slot 29 of its vtable: the point in its rect (shorts at
// its +16) with a pixel of its dark mask on its left and on its right, on its row.
inline constexpr uintptr_t kZoomOutlineIconHitTest = 0x00611130;
// CVXZoomMap::DrawLinkArrows: the dotted line, with its arrow, between a settlement and the one it supplies (the map lists them).
inline constexpr uintptr_t kZoomMapDrawLinks = 0x006124f0;
inline constexpr uintptr_t kZoomMapOnDraw = 0x00612fc0;
inline constexpr uintptr_t kZoomFogOverlay = 0x006154a0;
// Draws the whole map into a bitmap through RenderToDC (the minimap's picture); 1793 bytes.
inline constexpr uintptr_t kRenderMapToBitmapFile = 0x006158d0;
// MiniMapEntityCache (144 bytes): its ctor (__thiscall cache, zoom 8/16/32) and GetEntityBitmap (__thiscall cache, entity): the entity's
// picture on the big map's, minimap/zoom%d/entities/<name>.bmp, 32 bits with the alpha in the high byte, kept locked in the cache.
inline constexpr uintptr_t kMiniMapCacheCtor = 0x00616b00;
inline constexpr uintptr_t kRebuild = 0x00616c40;
// GenerateMiniMapImage (__cdecl, std::string *file, progress callback): the big map's picture, terrain and entities from minimap/zoomN with
// N = 2^shift; the shift is the smallest with (world width >> 10) < 2^shift, worked out at kMiniMapShiftSite (sar eax, 0Ah; xor ecx, ecx).
inline constexpr uintptr_t kGenerateMiniMapImage = 0x00616f10;
inline constexpr uintptr_t kMiniMapShiftSite = 0x00616f63;
inline constexpr uintptr_t kZoomMapUpdate = 0x00617580;
// CPaletteShaderCache::ComputePalette: cdecl(key, CPalette, whether the sheet takes its owner's shades, 256 RGB555 colours out). It only
// computes: the cache is not touched (the palette's own RGB555 table is made the first time, as any draw does).
inline constexpr uintptr_t kComputePalette = 0x00619fe0;
// CPaletteShaderCache::Clear (__fastcall, the cache in kPaletteShaderCache): forgets the palettes made from the players' shades.
inline constexpr uintptr_t kPaletteShaderCacheClear = 0x0061ae00;
// CSelectionImages::GetImageForSize (__thiscall, radius, 0): the sheet of the selection ring for that radius.
inline constexpr uintptr_t kSelectionImageForSize = 0x0061b2e0;
inline constexpr uintptr_t kMiniMapEntityBitmap = 0x0061db20;
// CVXTerrain::DrawCache: thiscall(terrain, dc), blits the terrain's cache first in RenderToDC.
inline constexpr uintptr_t kTerrainDrawCache = 0x0061e1d0;
// CVXTerrain::BlitBlock, 7503 bytes: draws a block of land, blending the transition masks with MMX. Its four pixel loops read the next 4
// bytes of the mask (movd mm1, [eax] and mov edx, [eax]) before they test the count left, so past a row's end once the row is done.
inline constexpr uintptr_t kTerrainBlitBlock = 0x0061f8a0;
inline constexpr uintptr_t kTerrainBlitBlockEnd = 0x006215ef;
// CVXTerrain::RenderRect (__thiscall, int rect[4] inclusive in projected pixels; ret 4): draws that part of the land, with its relief and its
// light, into the terrain's cache bitmap (RGB555), which lies at the terrain's cache rect (its origin read as shorts). It writes nothing
// else of the terrain, so it is called on a copy of the terrain with a bitmap of the mod's (game/worldterrain.h).
inline constexpr uintptr_t kTerrainRenderRect = 0x00621e60;
// CVXZEntry::Reposition: stdcall(entry), to its place among those drawn after its y changed.
inline constexpr uintptr_t kZEntryReposition = 0x00623e70;
inline constexpr uintptr_t kScreenToMap = 0x006243b0;
// CVXVisible::SetRect: thiscall(visual, rect): the rectangle it is drawn and looked for in.
inline constexpr uintptr_t kVisibleSetRect = 0x00624c10;
// CVXVisibleMgr::RenderToDC: thiscall with three arguments (it pops twelve bytes), the dc first.
inline constexpr uintptr_t kVisibleMgrRenderToDC = 0x00625090;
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
// CVXMapView::OnMouse (slot 24): thiscall(view, message, packed screen point).
inline constexpr uintptr_t kMapViewOnMouse = 0x006273e0;
inline constexpr uintptr_t kMapViewCtor = 0x006274a0;
inline constexpr uintptr_t kMapViewRender = 0x00627950;
inline constexpr uintptr_t kVisibleMgrRefreshAllBounds = 0x00627db0;
inline constexpr uintptr_t kMapViewOnKey = 0x00627ef0;
// CVXVisibleEntity::SetAnimFrame: thiscall(visual, still state, direction, point or null).
inline constexpr uintptr_t kVisibleEntitySetAnimFrame = 0x006293b0;
// CVXVisibleEntity::Draw (slot 2): thiscall(visual, dc, entry); the decor's slot 2 jumps here.
inline constexpr uintptr_t kVisibleEntityDraw = 0x00629a50;
inline constexpr uintptr_t kDrawVisibleObjHealthBar = 0x0062ac80;
// CVXVisibleObj::Draw (slot 2): its selection ring, or CVXVisibleEntity::Draw.
inline constexpr uintptr_t kVisibleObjDraw = 0x0062b5b0;
// CVXVisibleMgr::DrawHealthBars: thiscall(mgr, dc), from CVXHealthBars::Draw.
inline constexpr uintptr_t kVisibleMgrDrawHealthBars = 0x0062b960;
// LoadRLE (__cdecl stream, error out): one cell of a sprite sheet, read from its RLE2 block; the CRLE it returns has the width at +4 and the height at +8.
inline constexpr uintptr_t kLoadRle = 0x0065b330;
// CUIControl::ContainsPoint (__thiscall, short point[2]): the point in the control's rect, and the control enabled. The window under the
// mouse is found with it (CWindow::FindChildAtPoint 006320f0).
inline constexpr uintptr_t kUIControlContainsPoint = 0x006628c0;
inline constexpr uintptr_t kReleaseCachedFile = 0x0067d2a0;
inline constexpr uintptr_t kFindThread = 0x00687820;
inline constexpr uintptr_t kGetNotificationMgr = 0x006b4a20;
// CNotificationMsg::UpdateRect: fastcall(notice), to its place in the view; CNotificationMsg::DrawAt: thiscall(notice, dc, x, y).
inline constexpr uintptr_t kNotificationMsgUpdateRect = 0x006b4d60;
inline constexpr uintptr_t kNotificationMsgDrawAt = 0x006b50c0;
// CNotificationMgr::OnMouse: thiscall(mgr, message, short *local point); 0 when taken.
inline constexpr uintptr_t kNotificationMgrOnMouse = 0x006b6e40;
inline constexpr uintptr_t kDestroyQuickIconBar = 0x006bcba0;
inline constexpr uintptr_t kGetQuickIconBar = 0x006bcbc0;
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
// QuickLoadGame (__cdecl): F9 and the bottom bar's button.
inline constexpr uintptr_t kQuickLoadGame = 0x006ccc60;
inline constexpr uintptr_t kRequestQuitToMenu = 0x006cebf0;
inline constexpr uintptr_t kCreateGameFromSettings = 0x007482c0;
inline constexpr uintptr_t kRunMainMenuLoop = 0x00748600;
inline constexpr uintptr_t kRequestLoadGame = 0x00749990;
inline constexpr uintptr_t kProcessPendingGameRequests = 0x00749fd0;
// The tables of a unit's path: its points (CVXSPath), and the two that wrap another path (at +8), CVXPathCoop and CVXPathRetry.
inline constexpr uintptr_t kPathPointsVtable = 0x007abfa4;
inline constexpr uintptr_t kPathCoopVtable = 0x007ac464;
inline constexpr uintptr_t kPathRetryVtable = 0x007ac4a0;
inline constexpr uintptr_t kCounterUnitsPath = 0x007ac664;
// The vtables of the images of an entity: CVXRLEImage (a sheet of CRLE cells) and its two proxies, which remap the row and keep the
// sheet they show (CVXPingPongImage and CVXReverseImage).
// The squads of the AI.
inline constexpr uintptr_t kSquadVtable = 0x007b13c8;
inline constexpr uintptr_t kRleImageVtable = 0x007b3c88;
// The vtables of the kinds of game CreateGameFromSettings makes (the multiplayer one is in net.h). The LoadGameData slot of every one of them
// ends in CVXBasicGame::LoadGameData (the editor's calls it, then registers its key handler); the replays are CVXGameSingle.
inline constexpr uintptr_t kGameEditVtable = 0x007b4ec0;
inline constexpr uintptr_t kGameAdvVtable = 0x007b8d28;
inline constexpr uintptr_t kGameConqVtable = 0x007b8dd8;
inline constexpr uintptr_t kArrowShotVtable = 0x007b9768;
inline constexpr uintptr_t kCatapultVtable = 0x007baee0;
// Its slot 74 (__thiscall, handle of the unit; ret 4), a unit has left the holder of its settlement: the empty kNothingRet4.
inline constexpr uintptr_t kCatapultUnitLeft = 0x007bb008;
// The first and the last of the vtables of the queries that keep their answer (CVXComplexQuery).
inline constexpr uintptr_t kUnitsInSettlementQueryVtable = 0x007bcb28;
inline constexpr uintptr_t kCircleAreaQueryVtable = 0x007bce48;
inline constexpr uintptr_t kFireSmokeVtable = 0x007be638;
inline constexpr uintptr_t kFireSmokePointVtable = 0x007be6b8;
inline constexpr uintptr_t kGameSingleVtable = 0x007bf2c8;
// The classes of the icons of the strategic map: a note's and a notification's.
inline constexpr uintptr_t kNoteIconVtable = 0x007c2b98;
inline constexpr uintptr_t kNotificationIconVtable = 0x007c2cf0;
// The tables of the orders of an object's queue that go to a point (CVXCmdPoint) and to an object (CVXCmdObject).
inline constexpr uintptr_t kCmdPointVtable = 0x007c7d84;
inline constexpr uintptr_t kCmdObjectVtable = 0x007c7df0;
inline constexpr uintptr_t kShipVtable = 0x007cf598;
inline constexpr uintptr_t kPingPongImageVtable = 0x007d6108;
inline constexpr uintptr_t kReverseImageVtable = 0x007d6190;
// CVXZoomMapOutlineIcon's vtable, which its ctor (00611cf0) sets at +0.
inline constexpr uintptr_t kZoomOutlineIconVtable = 0x007d6a50;
// Its slot for HitTest, which holds kZoomOutlineIconHitTest.
inline constexpr uintptr_t kZoomOutlineIconHitTestSlot = 0x007d6ac4;
// CVXVisibleDecorObj's vtable.
inline constexpr uintptr_t kVisibleDecorObjVtable = 0x007d78e0;
// CVXVisibleObj, the visual a map object has near the view.
inline constexpr uintptr_t kVisibleObjVtable = 0x007d79d8;
// The 5 x 5 pixels (RGB555, 0 clear) of the badge on the health bar of an object that carries something.
inline constexpr uintptr_t kBarBadgePixels = 0x007d7a38;
// CMemoryDC's vtable: FillRect is its slot 15.
inline constexpr uintptr_t kMemoryDcVtable = 0x007d95d8;
inline constexpr uintptr_t kFeedbackClassName = 0x00821178;
// The handle of the object the game's view follows (CVXMapView::Render centres on it each frame while the handle table holds it).
inline constexpr uintptr_t kViewFollowHandle = 0x00821280;
inline constexpr uintptr_t kItemHolderClassName = 0x008212b4;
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
// g_defaultLayerTint: what CVXVisibleEntity::Draw hands a layer without its owner's tint instead of the visual's; its byte 25 is the
// opacity in percent such a layer is drawn with (palette modes only). Its ctor leaves that byte as it is.
inline constexpr uintptr_t kDefaultLayerTint = 0x008250d4;
inline constexpr uintptr_t kVisibleObjClassName = 0x008250f8;
// g_aiProfileList, the vector of the AI profiles (the folders of data/ai): its first and last strings.
inline constexpr uintptr_t kAiProfilesBegin = 0x008c8dec;
inline constexpr uintptr_t kAiProfilesEnd = 0x008c8df0;
// g_bAIEnabled, Config.ini [system] AIEnabled: InitGlobalAI starts no AI without it (the RE used to give this name to kAiInitted).
// A vector with the places for catapults of each settlement (a vector of x, y and building), null until somebody asks for them.
inline constexpr uintptr_t kCatapultSites = 0x008c8e40;
inline constexpr uintptr_t kAiEnabled = 0x008c8e50;
inline constexpr uintptr_t kAiInitted = 0x008c8e58;
inline constexpr uintptr_t kFakeTowerType = 0x009969a4;
inline constexpr uintptr_t kScrollToken = 0x009bdb78;
inline constexpr uintptr_t kScrollBits = 0x009bdb84;
inline constexpr uintptr_t kZoomMapGlobal = 0x009d2cc0;
// The window of the strategic map, whose children are its icons (through the second entry of its virtual bases).
inline constexpr uintptr_t kZoomMapDialog = 0x009d2cc4;
inline constexpr uintptr_t kRedrawWholeView = 0x00a782e0;
inline constexpr uintptr_t kQuickIconBarGlobal = 0x00a7ac3c;

}
