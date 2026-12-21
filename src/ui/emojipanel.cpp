// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/emojipanel.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <mutex>

#include "core/emojilist.h"
#include "core/emojitext.h"
#include "core/log.h"
#include "core/winpath.h"
#include "ui/gestures.h"
#include "ui/modui.h"
#include "ui/widgets.h"

namespace ui {
namespace {
enum { kTabRecent, kTabGestures, kTabFirstCategory, kTabs = kTabFirstCategory + kEmojiCategories };
const size_t kMostRecent = 50;
// What stands for each category on its tab, in the order of EmojiList.
const wchar_t *const kCategoryIcons[kEmojiCategories] = {L"\xd83d\xde00", L"\xd83d\xdc4b", L"\xd83d\xdc3b", L"\xd83c\xdf54", L"\xd83d\xde97", L"\x26bd",
	L"\xd83d\xdca1", L"\x2764\xfe0f", L"\xd83c\xdfc1"};
// The tab of the gestures shows the gladiator.
const int kGesturesIcon = 6;
// The most gestures one message carries.
const int kMostGestures = 5;
const int kEmojiSide = 28, kTabEmojiSide = 22;
// The cross on a recent one, and the button under them that takes out all.
const int kCrossBox = 15, kForgetH = 30, kForgetAll = 0xffff;

std::vector<std::wstring> SplitList(const std::wstring &list)
{
	std::vector<std::wstring> out;
	for (size_t from = 0; from < list.size();) {
		const size_t end = std::min(list.find(L' ', from), list.size());
		if (end > from) out.push_back(list.substr(from, end - from));
		from = end + 1;
	}
	return out;
}

// The emojis of a category that the font has. Worked out once: both the painting and the clicks ask for them.
const std::vector<std::wstring> &Category(int category)
{
	static std::mutex lock;
	static std::vector<std::wstring> lists[kEmojiCategories];
	std::lock_guard<std::mutex> guard(lock);
	std::vector<std::wstring> &list = lists[category];
	if (list.empty()) {
		list = SplitList(W(EmojiList(category)));
		const size_t all = list.size();
		list.erase(std::remove_if(list.begin(), list.end(), [](const std::wstring &e) { return !CanPaintEmoji(e); }), list.end());
		if (list.size() < all) LogD("ui", "emojis: %d of category %d are not in Windows' font", static_cast<int>(all - list.size()), category);
		if (list.empty()) list = {kCategoryIcons[category]};
	}
	return list;
}

std::vector<std::wstring> TabItems(const EmojiPanel &panel, int tab)
{
	if (tab == kTabRecent) return panel.recent;
	if (tab == kTabGestures) {
		std::vector<std::wstring> all;
		for (int i = 0; i < GestureCount(); i++) all.push_back(GestureChar(i));
		return all;
	}
	return Category(std::max(0, std::min(tab - kTabFirstCategory, kEmojiCategories - 1)));
}

std::string RecentPath() { return winpath::GameDir() + "\\imperivm-emojis.txt"; }

// The last ones used, the newest first. Only the thread of the clicks uses it.
std::vector<std::wstring> &Recent()
{
	static std::vector<std::wstring> list;
	static bool read = false;
	if (read) return list;
	read = true;
	std::ifstream in(RecentPath(), std::ios::binary);
	const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	list = SplitList(W(text.substr(0, 4096)));
	// The file can be edited by hand: only whole emojis, and gestures there are.
	list.erase(std::remove_if(list.begin(), list.end(),
				   [](const std::wstring &e) { return emojitext::LengthAt(e, 0) != e.size() || emojitext::PictureAt(e, 0) >= GestureCount(); }),
		list.end());
	if (list.size() > kMostRecent) list.resize(kMostRecent);
	return list;
}

void SaveRecent()
{
	std::ofstream out(RecentPath(), std::ios::binary | std::ios::trunc);
	for (const std::wstring &e : Recent()) out << winpath::Utf8(e) << ' ';
}

void Remember(const std::wstring &item)
{
	std::vector<std::wstring> &list = Recent();
	if (!list.empty() && list[0] == item) return;
	list.erase(std::remove(list.begin(), list.end(), item), list.end());
	list.insert(list.begin(), item);
	if (list.size() > kMostRecent) list.resize(kMostRecent);
	SaveRecent();
}

void PaintForget(Painter &p, int x, int y, bool hot)
{
	p.Fill(x, y, kCrossBox, kCrossBox, hot ? pal::red : pal::panel);
	const COLORREF c = hot ? pal::onRed : pal::text;
	p.Line(x + 4, y + 4, x + kCrossBox - 5, y + kCrossBox - 5, c, 2);
	p.Line(x + kCrossBox - 5, y + 4, x + 4, y + kCrossBox - 5, c, 2);
}

void PaintItem(Painter &p, int x, int y, int w, int h, const std::wstring &item, bool hot, int side)
{
	if (hot) p.Fill(x, y, w, h, pal::wellHover);
	const int gesture = emojitext::PictureAt(item, 0);
	if (gesture >= 0) {
		PaintGesture(p.dc, p.R(x + 3, y + 3, w - 6, h - 6), gesture, true);
		return;
	}
	const RECT cell = p.R(x, y, w, h);
	const int px = p.S(side);
	PaintEmoji(p.dc, (cell.left + cell.right - px) / 2, (cell.top + cell.bottom - px) / 2, px, item, pal::text);
}
}

void WarmEmojiPanel(Painter &p)
{
	static int warmed = 0;
	const int side = p.S(kEmojiSide), tabSide = p.S(kTabEmojiSide);
	if (warmed == side) return;
	warmed = side;
	for (const wchar_t *icon : kCategoryIcons) WarmEmoji(icon, tabSide);
	const std::vector<std::wstring> first = SplitList(W(EmojiList(0)));
	for (size_t i = 0; i < first.size() && i < 60; i++) WarmEmoji(first[i], side);
}

void PaintEmojiButtonFace(Painter &p, int x, int y, int w, int h, int side)
{
	const RECT box = p.R(x, y, w, h);
	const int px = p.S(side);
	PaintEmoji(p.dc, (box.left + box.right - px) / 2, (box.top + box.bottom - px) / 2, px, L"\xd83d\xde42", pal::text);
}

void PaintEmojiPanel(Painter &p, const EmojiPanel &panel, const EmojiPanelSpec &at)
{
	const int pad = 12, tabW = 40, tabH = 40, inner = kTabs * tabW, w = kEmojiPanelW, h = kEmojiPanelH, listH = h - tabH - 8 - 2 * pad;
	const int x = at.x, y = at.y, mx = at.mx, my = at.my;
	static_assert(kTabs * 40 + 2 * 12 == kEmojiPanelW, "the tabs fill the panel");
	p.Fill(x, y, w, h, pal::panel);
	p.Frame(x, y, w, h, pal::lineStrong);
	p.AddHit(x, y, w, h, at.blankAction, 0);
	for (int t = 0; t < kTabs; t++) {
		const int tx = x + pad + t * tabW, ty = y + pad;
		const bool on = t == panel.tab, hot = p.Hover(tx, ty, tabW, tabH, mx, my);
		const COLORREF back = on ? pal::wellOn : hot ? pal::wellHover : pal::panel;
		if (on || hot) p.Fill(tx, ty, tabW, tabH, back);
		if (t == kTabRecent) PaintOrnament(p, kOrnamentRecent, tx + (tabW - 24) / 2, ty + (tabH - 24) / 2, 24, 24, on || hot ? pal::text : pal::textDim);
		else if (t == kTabGestures) PaintGesture(p.dc, p.R(tx + 3, ty + 4, tabW - 6, tabH - 9), kGesturesIcon, on || hot);
		else PaintItem(p, tx, ty, tabW, tabH, kCategoryIcons[t - kTabFirstCategory], false, kTabEmojiSide);
		if (on) p.Fill(tx, ty + tabH - 2, tabW, 2, pal::red);
		p.AddHit(tx, ty, tabW, tabH, at.tabAction, t);
	}
	const std::vector<std::wstring> items = TabItems(panel, panel.tab);
	const bool gestures = panel.tab == kTabGestures, recent = panel.tab == kTabRecent && !items.empty();
	const int cols = gestures ? 5 : 10, cellW = (inner - 10) / cols, cellH = gestures ? 66 : 43;
	const int count = static_cast<int>(items.size());
	PaneSpec spec;
	spec.id = kPaneEmojis;
	spec.x = x + pad;
	spec.y = y + pad + tabH + 8;
	spec.w = inner;
	spec.h = recent ? listH - kForgetH - 8 : listH;
	spec.contentH = (count + cols - 1) / cols * cellH;
	spec.drag = &at.bar;
	spec.mx = mx;
	spec.my = my;
	{
		ScrollPane pane(p, spec, at.scroll);
		for (int i = 0; i < count; i++) {
			const int cx = spec.x + i % cols * cellW, cy = pane.Top() + i / cols * cellH;
			if (!pane.Shows(cy, cellH)) continue;
			const bool hot = p.Hover(cx, cy, cellW, cellH, mx, my);
			PaintItem(p, cx, cy, cellW, cellH, items[i], hot, kEmojiSide);
			p.AddHit(cx, cy, cellW, cellH, at.pickAction, panel.tab << 16 | i);
			if (!recent || !hot) continue;
			const int bx = cx + cellW - kCrossBox;
			PaintForget(p, bx, cy, p.Hover(bx, cy, kCrossBox, kCrossBox, mx, my));
			p.AddHit(bx, cy, kCrossBox, kCrossBox, at.forgetAction, i);
		}
	}
	if (!recent) return;
	const int by = y + h - pad - kForgetH;
	p.Fill(spec.x, by, inner, kForgetH, p.Hover(spec.x, by, inner, kForgetH, mx, my) ? pal::buttonHover : pal::button);
	p.Font(0);
	p.Text(spec.x, by, inner, kForgetH, p.raw ? Tr("Clear recent") : "Clear recent", pal::text, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	p.AddHit(spec.x, by, inner, kForgetH, at.forgetAction, kForgetAll);
}

void EmojiPanelOpen(EmojiPanel &panel)
{
	panel.open = true;
	panel.recent = Recent();
	panel.tab = panel.recent.empty() ? kTabFirstCategory : kTabRecent;
}

void EmojiPanelPick(const EmojiPanel &panel, int arg, std::string &text, EditState &edit, size_t maxBytes)
{
	const std::vector<std::wstring> items = TabItems(panel, arg >> 16);
	const size_t index = static_cast<size_t>(arg & 0xffff);
	if (index >= items.size()) return;
	const std::wstring &item = items[index];
	if (emojitext::PictureAt(item, 0) >= 0 && emojitext::Pictures(W(text)) >= kMostGestures) {
		ModUiToast("A message can have 5 gestures at most.");
		return;
	}
	const std::string bytes = winpath::Utf8(item);
	if (text.size() + bytes.size() > maxBytes) return;
	EditInsert(text, edit, bytes, maxBytes);
	Remember(item);
}

void EmojiPanelForget(EmojiPanel &panel, int arg)
{
	std::vector<std::wstring> &list = Recent();
	if (arg == kForgetAll) {
		list.clear();
		panel.recent.clear();
	}
	else if (arg >= 0 && arg < static_cast<int>(panel.recent.size())) {
		const std::wstring item = panel.recent[arg];
		list.erase(std::remove(list.begin(), list.end(), item), list.end());
		panel.recent.erase(panel.recent.begin() + arg);
	}
	SaveRecent();
	if (panel.recent.empty()) panel.tab = kTabFirstCategory;
}

std::string WithFewGestures(const std::string &text)
{
	const std::wstring w = W(text);
	return emojitext::Pictures(w) > kMostGestures ? winpath::Utf8(emojitext::WithPictures(w, kMostGestures)) : text;
}

}
