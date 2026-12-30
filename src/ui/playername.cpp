// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/playername.h"

#include <algorithm>

#include "net/patrons.h"
#include "ui/leagueui.h"
#include "ui/patronui.h"

namespace ui {

int PaintPlayerName(Painter &p, int x, int y, int w, int h, const std::string &name, uint64_t id, const PlayerNameLook &look)
{
	const UINT fmt = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
	const PatronInfo patron = id ? PatronOf(id) : PatronInfo();
	const LeagueBadge badge = id ? PlayerBadgeOf(id) : LeagueBadge();
	const ClanMark clan = id ? PlayerClanOf(id) : ClanMark();
	const bool raw = p.raw;
	p.raw = true;
	const int size = NameLaurelSize(h), laurel = patron.tier == PatronTier::None ? 0 : size + kNameLaurelGap, after = LeagueBadgeRoom(badge);
	const int textW = p.TextWidth(name) + 2, clanW = ClanTagRoom(p, w, h, clan, laurel + textW + after);
	const int nameW = std::max(20, std::min(textW, w - clanW - laurel - after));
	if (look.center) x += std::max(0, (w - clanW - laurel - nameW - after) / 2);
	if (clanW) DrawClanTag(p, x, y, w, h, clan, laurel + textW + after, look.mx, look.my);
	x += clanW;
	if (laurel) {
		DrawPatron(p, x, y + (h - size) / 2, size, x + laurel, y, nameW, h, name, patron.tier, fmt);
		x += laurel;
	}
	else p.Text(x, y, nameW, h, name, look.ink, fmt);
	if (after) DrawBadgeAfterName(p, x, y, nameW, h, name, badge, look.mx, look.my);
	if (id && look.action) {
		p.AddHit(x, y, nameW, h, look.action, look.arg);
		if (p.Hover(x, y, nameW, h, look.mx, look.my)) p.Fill(x, y + h / 2 + 9, nameW, 1, pal::redText);
	}
	p.raw = raw;
	return clanW + laurel + textW + after;
}

void PaintPlayerNameTips(Painter &p, int screenW, int screenH) { PaintLeagueBadgeTip(p, screenW, screenH); }

}
