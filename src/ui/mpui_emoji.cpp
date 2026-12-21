// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <algorithm>

#include "ui/emojipanel.h"
#include "ui/gestures.h"
#include "ui/mpui_internal.h"

// The room's panel of emojis and gestures.
namespace mpui_impl {
namespace {
ChatRow g_row;
}

void EmojiPanelUnder(Painter &p, const ChatRow &row)
{
	g_row = row;
	WarmEmojiPanel(p);
}

uint32_t OwnChatColor(const State &st)
{
	for (int i = 0; i < 8; i++) {
		const GameRoomSlot &s = st.game.slots[i];
		if (!s.used || !s.local || s.type != 3) continue;
		const COLORREF c = SlotColor(st, st.game, i);
		return static_cast<uint32_t>(GetRValue(c)) << 16 | static_cast<uint32_t>(GetGValue(c)) << 8 | GetBValue(c);
	}
	return 0xc4161c;
}

// The field and "Send" keep working under it; a click anywhere else closes it.
void PaintRoomEmojiPanel(Painter &p, const State &st)
{
	EmojiPanelSpec spec;
	spec.x = std::max(8, g_row.x + g_row.w - kEmojiPanelW);
	spec.y = std::max(8, g_row.y - 10 - kEmojiPanelH);
	spec.mx = st.mouseX;
	spec.my = st.mouseY;
	spec.scroll = st.scrolls.Of(kPaneEmojis);
	spec.bar = st.dropBar;
	spec.blankAction = kNone;
	spec.tabAction = kEmojiTab;
	spec.pickAction = kEmojiPick;
	spec.forgetAction = kEmojiForget;
	p.noHover = false;
	p.hits->clear();
	p.AddHit(0, 0, st.viewW, st.viewH, kEmojiClose, 0);
	p.AddHit(g_row.x, g_row.y, g_row.fieldW, g_row.h, kChatFocus, 0);
	p.AddHit(g_row.x + g_row.w - g_row.sendW, g_row.y, g_row.sendW, g_row.h, kChatSend, 0);
	SetGestureLook(OwnChatColor(st), static_cast<int>(GetTickCount() & 0xffffff));
	p.Fill(spec.x + 4, spec.y + 4, kEmojiPanelW, kEmojiPanelH, pal::shadow);
	PaintEmojiPanel(p, st.emojis, spec);
}
}
