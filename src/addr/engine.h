// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>

namespace addr {

inline constexpr uintptr_t kGameCodeBegin = 0x00400000;
inline constexpr uintptr_t kGameTextBegin = 0x00401000;
inline constexpr uintptr_t kStringAssign = 0x00401ec0;
inline constexpr uintptr_t kStringAssignCstr = 0x00402160;
inline constexpr uintptr_t kStringAppend = 0x004045c0;
inline constexpr uintptr_t kVectorPointPushBack = 0x0040a2a0;
inline constexpr uintptr_t kObjListCtor = 0x0041edd0;
inline constexpr uintptr_t kDequeUShortPushBack = 0x0041f290;
inline constexpr uintptr_t kConsolePrintf = 0x00619060;
// DarkenRectRgb555 (__cdecl dc, x0, y0, x1, y1, inclusive): halves the pixels of a rectangle of the DC in place.
inline constexpr uintptr_t kDarkenRect = 0x00619230;
// In LoadBitmapFromStream (__cdecl, file, error out), its palette set to null before the file's header is read: 8 bytes.
inline constexpr uintptr_t kBitmapReadLocals = 0x0062ef43;
inline constexpr uintptr_t kVfsFindFirst = 0x0063a4a0;
inline constexpr uintptr_t kVfsFindNext = 0x0063a550;
inline constexpr uintptr_t kVfsFindClose = 0x0063a5c0;
inline constexpr uintptr_t kVfsFileExists = 0x0063a790;
inline constexpr uintptr_t kBitmapGetPixelPtr = 0x0063d5e0;
// CBitmap::CBitmap (__fastcall, on 36 bytes from kOperatorNew): an empty bitmap. Create is slot 3 of its vtable (width, height, type,
// palette, pitch sign, extra; null when done) and the deleting destructor slot 2.
inline constexpr uintptr_t kBitmapCtor = 0x0063df80;
// CDC::DrawRectPattern (slot 24 of a DC, __thiscall dc, int rect[4], colour, 16-bit pattern; ret 12): a rectangle's outline. The game's
// selection box is the one RenderToDC draws with the rect of the visible manager itself (its first 16 bytes).
inline constexpr uintptr_t kDcDrawRectPattern = 0x0063e220;
inline constexpr uintptr_t kHashIniGetString = 0x0063f190;
inline constexpr uintptr_t kHashIniGetInt = 0x0063f200;
inline constexpr uintptr_t kRandomRange = 0x0063ff00;
// LzisCompress: where it compares with 32 KB the distance to the first place that may match, and to each of the others.
inline constexpr uintptr_t kLzisFirstDistance = 0x006429a8;
inline constexpr uintptr_t kLzisNextDistance = 0x00642a02;
inline constexpr uintptr_t kVfsOpenCompressedAware = 0x00644560;
inline constexpr uintptr_t kMemLock = 0x00646380;
inline constexpr uintptr_t kMemUnlock = 0x00646510;
// MemHandleGetLockedPtr (__cdecl, handle): the memory of a handle that is locked, else null.
inline constexpr uintptr_t kMemLockedPtr = 0x00646730;
inline constexpr uintptr_t kCTransFSCtor = 0x00660ab0;
inline constexpr uintptr_t kMountTransVolume = 0x00660b70;
inline constexpr uintptr_t kStrDupPool = 0x00665030;
inline constexpr uintptr_t kFreePoolString = 0x00665070;
inline constexpr uintptr_t kCWinFileServiceCtor = 0x00674ea0;
// CXmlParser::ParseStream reads the file in blocks into a buffer it allocates (4 bytes per block count) and frees it only when the last block comes
// with its data; when the file ends with a read of 0 bytes (the usual case) the "no more bytes" jump skips the free and leaks the buffer: 8 KB for each
// class file, 64 KB for each entity. The jump is a "je" and the code that frees the buffer and returns 0 is right before the exit it goes to.
inline constexpr uintptr_t kXmlParseNoBytesJump = 0x0067a228;
inline constexpr uintptr_t kXmlParseFreeBuffer = 0x0067a269;
inline constexpr uintptr_t kParseFile = 0x0067a880;
// CMappedFileSource::GetData(this, offset): the address of byte `offset` of the mapped file (the view's base + offset); the sprites made from a .rle.mmp descriptor
// keep that address. The only source the game makes is rle.mmp (InitRleImageSystem).
inline constexpr uintptr_t kMappedFileSourceGetData = 0x0067b2c0;
inline constexpr uintptr_t kOpenMappedFileSource = 0x0067b390;
inline constexpr uintptr_t kLanguagePersist = 0x0067b920;
inline constexpr uintptr_t kHasLocalNotes = 0x0067ba00;
// std::vector::_Tidy (__fastcall vector): frees a vector the game filled, with its allocator.
inline constexpr uintptr_t kVectorTidy = 0x0067f810;
inline constexpr uintptr_t kStreamLoadCtor = 0x00683ad0;
inline constexpr uintptr_t kSaveStreamCtor = 0x006851d0;
// CVXThreadManager::RunDueThreads: its call to free() with the node of a thread that ended, already out of its list.
inline constexpr uintptr_t kThreadEndedFree = 0x00687a48;
inline constexpr uintptr_t kClearAllThreads = 0x00687ab0;
inline constexpr uintptr_t kUnlinkThread = 0x00687b50;
inline constexpr uintptr_t kStopThread = 0x00687bf0;
inline constexpr uintptr_t kDeleteThread = 0x00687ce0;
inline constexpr uintptr_t kLinkThread = 0x00688060;
inline constexpr uintptr_t kRescheduleThread = 0x006880f0;
inline constexpr uintptr_t kStartThread = 0x00688150;
inline constexpr uintptr_t kSetThreadTime = 0x00688260;
inline constexpr uintptr_t kLocFormatV = 0x006897a0;
inline constexpr uintptr_t kLocFormat = 0x00689c90;
inline constexpr uintptr_t kEnvGetInt = 0x006ac740;
inline constexpr uintptr_t kMountPakFilesInDir = 0x0074c400;
inline constexpr uintptr_t kLoadConfigIni = 0x0074cd20;
inline constexpr uintptr_t kOperatorNew = 0x00762870;
inline constexpr uintptr_t kGameFree = 0x007629b9;
inline constexpr uintptr_t kMalloc = 0x00764a17;
inline constexpr uintptr_t kRealloc = 0x00764e85;
inline constexpr uintptr_t kCalloc = 0x00766cf8;
inline constexpr uintptr_t kGameTextEnd = 0x007aa98b;
inline constexpr uintptr_t kGameRdataBegin = 0x007ab000;
inline constexpr uintptr_t kGameRdataEnd = 0x00819bb0;
inline constexpr uintptr_t kPersistVersionSrc = 0x008212f4;
inline constexpr uintptr_t kVfsOpenFilePtr = 0x00829b30;
inline constexpr uintptr_t kPfnVfsFileExists = 0x00829b50;
inline constexpr uintptr_t kGameCodeEnd = 0x00900000;
// The game's C runtime (Visual Studio 2003) keeps blocks of up to 1016 bytes in its own small-block heap, outside the Windows heaps: an array of
// regions of 20 bytes each (the base of its 1 MB of address space is the word at +12) and how many there are (___sbh_alloc_new_region).
inline constexpr uintptr_t kSbhRegionCount = 0x00a89648;
inline constexpr uintptr_t kSbhRegionList = 0x00a8964c;
// Past the last global of the executable (its image ends a little before).
inline constexpr uintptr_t kGameImageEnd = 0x00ab0000;

}
