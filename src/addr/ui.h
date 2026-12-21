// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>

namespace addr {

inline constexpr uintptr_t kIsNewUpdateAvailable = 0x00408a30;
inline constexpr uintptr_t kUpdateXmlExists = 0x00408ab0;
inline constexpr uintptr_t kChatDialogCtor = 0x004e4f00;
// The orders that carry a selection to every player (__fastcall command): check it again, and add to it.
inline constexpr uintptr_t kSelFilterExecute = 0x004e57f0;
inline constexpr uintptr_t kSelAddExecute = 0x004e6a10;
inline constexpr uintptr_t kCmdIndexOfName = 0x004e9000;
inline constexpr uintptr_t kRegisterCommands = 0x004ee870;
inline constexpr uintptr_t kNotifGetGroup = 0x0055d8c0;
inline constexpr uintptr_t kPostNotificationAtPos = 0x0055da00;
inline constexpr uintptr_t kSelectionClear = 0x005b8960;
// CSelection: whether the local player may give it orders (__fastcall selection).
inline constexpr uintptr_t kSelectionControllable = 0x005b8ae0;
// list<ushort>::push_back (__thiscall list, value; ret 4).
inline constexpr uintptr_t kHandleListPushBack = 0x005b8c70;
// CSelection::Add (__thiscall selection, handle) and AddAll (another selection); ret 4.
inline constexpr uintptr_t kSelectionAdd = 0x005b9170;
inline constexpr uintptr_t kSelectionRevalidate = 0x005b9560;
inline constexpr uintptr_t kSelectionAddAll = 0x005b9610;
inline constexpr uintptr_t kLoadGameInfoFromFile = 0x005bf560;
// CSelectionManager::UpdateBarsVisibility (__fastcall manager).
inline constexpr uintptr_t kUpdateBarsVisibility = 0x005e1690;
// PlayObjectSelectSound (__cdecl object).
inline constexpr uintptr_t kPlayObjectSelectSound = 0x005e2f80;
// CBoxSelectFunctor::SelectInRect (__thiscall functor, left, top, right, bottom; ret 16).
inline constexpr uintptr_t kSelectInRect = 0x005e2ff0;
// RefreshHeroArmyVisuals (__cdecl hero or null).
inline constexpr uintptr_t kRefreshHeroArmyVisuals = 0x005e3870;
inline constexpr uintptr_t kRebuildCommandList = 0x005e7710;
// CSelectionManager::ApplySelection (__thiscall manager, rebuild the bars now, always; ret 8).
inline constexpr uintptr_t kApplySelection = 0x005e7910;
// After the ApplySelection of AddToSelection, and after the one of the box in OnMessage.
inline constexpr uintptr_t kAddToSelectionApplied = 0x005e7df2;
inline constexpr uintptr_t kBoxDragApplied = 0x005ead15;
inline constexpr uintptr_t kPlayMovieFile = 0x005f97d0;
// StartObjectBrightness (__cdecl object).
inline constexpr uintptr_t kStartObjectBrightness = 0x00603210;
inline constexpr uintptr_t kLoadPlayerColorTable = 0x006081b0;
inline constexpr uintptr_t kWindowHasFlags = 0x00631ca0;
inline constexpr uintptr_t kModifyFlags = 0x00631cc0;
inline constexpr uintptr_t kBringChildToTop = 0x00631ed0;
inline constexpr uintptr_t kInvalidateRect = 0x00631f60;
inline constexpr uintptr_t kWindowPostMessage = 0x006321e0;
inline constexpr uintptr_t kComboGetSelected = 0x006617d0;
inline constexpr uintptr_t kComboSetSelected = 0x006617f0;
// CUIDarkFrame::Draw (__thiscall frame, dc, area it does not read; ret 8): halves the pixels under it,
// as under a tooltip. Its rect is the frame's own, in inclusive shorts.
inline constexpr uintptr_t kDarkFrameDraw = 0x00663c70;
inline constexpr uintptr_t kSetSelectedItem = 0x00664a50;
inline constexpr uintptr_t kItemListRemove = 0x00664ef0;
inline constexpr uintptr_t kListSelectExclusive = 0x00664ff0;
inline constexpr uintptr_t kItemListInsert = 0x00665a00;
inline constexpr uintptr_t kShowModalMenu = 0x0066c1c0;
inline constexpr uintptr_t kScrollSetRange = 0x0066c650;
inline constexpr uintptr_t kTextGetTextA = 0x0066e370;
inline constexpr uintptr_t kGetTextUtf8 = 0x0066e3b0;
inline constexpr uintptr_t kSetTextUtf8 = 0x00670570;
inline constexpr uintptr_t kPumpMessages = 0x00676960;
// The menus' listener that plays Sounds/UI/click.wav on every click message (cdecl, one argument: the message).
inline constexpr uintptr_t kUiClickSound = 0x006b0d10;
// SetCursorByName (__cdecl name): a cursor of data/cursors.xml.
inline constexpr uintptr_t kSetCursorByName = 0x006b1740;
inline constexpr uintptr_t kOnCommandClicked = 0x006b3500;
inline constexpr uintptr_t kOnHotkeyChar = 0x006b3620;
inline constexpr uintptr_t kCmdBarRebuild = 0x006b3d60;
inline constexpr uintptr_t kShowEndMultiplayerDlg = 0x006b46d0;
inline constexpr uintptr_t kNotificationOnKey = 0x006b6f10;
inline constexpr uintptr_t kHelpDlgOnKey = 0x006b90a0;
inline constexpr uintptr_t kInfoBarFilterActive = 0x006c0d40;
// SwitchInfoBarTab (__cdecl: tab, milliseconds until it goes back, or -1).
inline constexpr uintptr_t kSwitchInfoBarTab = 0x006c15e0;
inline constexpr uintptr_t kConfirmSetup = 0x006c8ba0;
inline constexpr uintptr_t kShowConquestGameDialog = 0x006c9080;
inline constexpr uintptr_t kConquestMapOnMouse = 0x006ca6b0;
inline constexpr uintptr_t kCreditsOnShow = 0x006cb330;
inline constexpr uintptr_t kEndMenuOnShow = 0x006cd7f0;
inline constexpr uintptr_t kMenuDeletingDtor = 0x006ce940;
inline constexpr uintptr_t kQueueSurrenderCommand = 0x006ceeb0;
inline constexpr uintptr_t kGameMenuOnShow = 0x006cef30;
inline constexpr uintptr_t kGameMenuOnMessage = 0x006cf150;
// CVXUIHolder::ApplyGroupSelection (__fastcall holder): the units of the groups clicked on a building's bar.
inline constexpr uintptr_t kApplyGroupSelection = 0x006d3250;
// CVXUIInventory, a hero's bag. BeginDrag belongs to its CDDTarget, 168 bytes into it.
inline constexpr uintptr_t kInventoryBeginDrag = 0x006d3cd0;
// CVXWorldDropTarget (an item dragged over the map): OnDrop and OnDragOver, __thiscall target, CDDObject; ret 4.
inline constexpr uintptr_t kWorldDropTargetOnDrop = 0x006d3f10;
inline constexpr uintptr_t kInventoryOnMouse = 0x006d4610;
inline constexpr uintptr_t kInventoryItemClick = 0x006d48d0;
inline constexpr uintptr_t kWorldDropTargetOnDragOver = 0x006d4ca0;
inline constexpr uintptr_t kMainMenuDtor = 0x006d7e90;
inline constexpr uintptr_t kMainMenuCtor = 0x006d7fc0;
inline constexpr uintptr_t kMainMenuOnShow = 0x006d82c0;
inline constexpr uintptr_t kMainMenuOnMessage = 0x006d8590;
inline constexpr uintptr_t kMenuSwitchMenu = 0x006d8f40;
inline constexpr uintptr_t kMenuFinish = 0x006d8f60;
inline constexpr uintptr_t kMenuFrameDelete = 0x006d9140;
inline constexpr uintptr_t kMenuFrameOnMessage = 0x006d9230;
inline constexpr uintptr_t kMenuSwitchInvalidate = 0x006d924a;
inline constexpr uintptr_t kRefreshModalMenus = 0x006d92b0;
inline constexpr uintptr_t kGetGameOptions = 0x006d9780;
inline constexpr uintptr_t kGetLocalSlot = 0x006d97d0;
inline constexpr uintptr_t kIsHostOrOffline = 0x006d98b0;
inline constexpr uintptr_t kPublishGameOptions = 0x006d9ba0;
inline constexpr uintptr_t kGetSlotInfo = 0x006d9f20;
inline constexpr uintptr_t kPostChatAsSlot = 0x006da070;
inline constexpr uintptr_t kUpdatePlayerCounts = 0x006da190;
inline constexpr uintptr_t kFindFreeColor = 0x006da450;
inline constexpr uintptr_t kUpdateSlotRow = 0x006da4e0;
inline constexpr uintptr_t kSetSlotInfo = 0x006db880;
inline constexpr uintptr_t kBuildSettings = 0x006dbba0;
inline constexpr uintptr_t kSwapSlots = 0x006dc210;
inline constexpr uintptr_t kRefreshOptions = 0x006dcd10;
inline constexpr uintptr_t kMpGameOnShow = 0x006dcfe0;
inline constexpr uintptr_t kMpGameDtor = 0x006de1e0;
inline constexpr uintptr_t kMpGameHostInternet = 0x006de350;
inline constexpr uintptr_t kMpGameCtor = 0x006de8f0;
inline constexpr uintptr_t kFnHostGame = 0x006e1ed0;
inline constexpr uintptr_t kJoinGameByIP = 0x006e2c10;
inline constexpr uintptr_t kStartLanBrowser = 0x006e3660;
inline constexpr uintptr_t kJoinSelectedGame = 0x006e3e20;
inline constexpr uintptr_t kOnRefreshClicked = 0x006e3f20;
inline constexpr uintptr_t kLobbyUpdate = 0x006e4cd0;
inline constexpr uintptr_t kPopulateControls = 0x006e75d0;
inline constexpr uintptr_t kReadControls = 0x006e78a0;
inline constexpr uintptr_t kOptionsDtor = 0x006e7ae0;
inline constexpr uintptr_t kApplyGameOptions = 0x006e7ff0;
inline constexpr uintptr_t kOptionsOnMessage = 0x006e8240;
inline constexpr uintptr_t kShowOptions = 0x006e9140;
inline constexpr uintptr_t kPreAdventureDtor = 0x006e93b0;
inline constexpr uintptr_t kPreAdventureUpdateModeControls = 0x006e9460;
inline constexpr uintptr_t kPreAdventureCtor = 0x006e9c20;
inline constexpr uintptr_t kPreAdventureOnMessage = 0x006ead90;
inline constexpr uintptr_t kPreAdventureOnShow = 0x006eb3b0;
inline constexpr uintptr_t kProfileOnShow = 0x006ebb90;
inline constexpr uintptr_t kProfileDtor = 0x006ebce0;
inline constexpr uintptr_t kProfileSelectionChanged = 0x006ed410;
inline constexpr uintptr_t kProfileApplyRename = 0x006ed630;
// CVXUIQueueVisualization::GetItemRect (__thiscall bag: four shorts, index).
inline constexpr uintptr_t kQueueItemRect = 0x006edff0;
inline constexpr uintptr_t kCloseRolloverText = 0x006eea40;
// ShowRolloverText (__cdecl left, top, right, bottom, x, y, text): the tooltip round a rectangle of the screen.
inline constexpr uintptr_t kShowRolloverText = 0x006ef610;
inline constexpr uintptr_t kFillFileList = 0x006f3640;
inline constexpr uintptr_t kShowSaveDialog = 0x006f4510;
inline constexpr uintptr_t kShowLoadDialog = 0x006f45c0;
inline constexpr uintptr_t kAskYesNo = 0x006f5bf0;
inline constexpr uintptr_t kApplyToGame = 0x006f5d30;
inline constexpr uintptr_t kOnApplyOptions = 0x006f6320;
inline constexpr uintptr_t kPickerDtor = 0x006f9480;
inline constexpr uintptr_t kPickerFillList = 0x006f9b30;
inline constexpr uintptr_t kPickerOnShow = 0x006f9de0;
inline constexpr uintptr_t kInventoryVtable = 0x007e1de0;
inline constexpr uintptr_t kClassNameCWindow = 0x00826c1c;
inline constexpr uintptr_t kClassNameCUIButton = 0x00829df4;
inline constexpr uintptr_t kClassNameCUIComboBox = 0x00829df8;
inline constexpr uintptr_t kClassNameCUIImgButton = 0x00829e14;
inline constexpr uintptr_t kClassNameCUISList = 0x00829e18;
inline constexpr uintptr_t kClassNameCUIScroll = 0x0082a300;
inline constexpr uintptr_t kClassNameCUITextW = 0x0082a308;
inline constexpr uintptr_t kClassNameCVXUIConfirm = 0x0082e7c4;
inline constexpr uintptr_t kClassNameCVXUIConquestMap = 0x0082e7d8;
inline constexpr uintptr_t kClassNameCVXUIEndGameMenu = 0x0082e7e8;
inline constexpr uintptr_t kEndGameMessage = 0x0082e7ec;
inline constexpr uintptr_t kClassNameCVXUIGameMenu = 0x0082e808;
inline constexpr uintptr_t kClassNameCVXUIMultiplayerGame = 0x0082ef08;
inline constexpr uintptr_t kClassNameCVXUIMultiplayerLobby = 0x0082ef50;
inline constexpr uintptr_t kClassNameCVXUIOptions = 0x0082ef54;
inline constexpr uintptr_t kClassNameCVXUIOBLobby = 0x0082f7b8;
inline constexpr uintptr_t kPlayerColorTable = 0x009d152c;
inline constexpr uintptr_t kInfoBarTab = 0x00a7ac68;
inline constexpr uintptr_t kHeroSkillsPanel = 0x00a83154;
inline constexpr uintptr_t kOptionsDialog = 0x00a83530;
inline constexpr uintptr_t kSaveDlg = 0x00a83714;
inline constexpr uintptr_t kLoadDlg = 0x00a83718;
inline constexpr uintptr_t kGameOptionsDialog = 0x00a83764;

}
