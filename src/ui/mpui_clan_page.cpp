// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/mpui_clan_page.h"

#include <algorithm>
#include <initializer_list>

#include "core/clantext.h"
#include "i18n/tr.h"
#include "ui/emojipanel.h"
#include "ui/modui.h"
#include "ui/mpui_internal.h"

using namespace mpui_impl;

namespace mpui_impl {
namespace {

const DWORD kTypingMs = 900;
const size_t kUndoSteps = 100;

ClansScreen &Screen() { return g_s.clans; }
ClanDraft &Draft() { return g_s.clans.draft; }

void Keep(bool typing)
{
	ClanDraft &d = Draft();
	const DWORD now = std::max<DWORD>(1, GetTickCount());
	const bool run = typing && d.typedAt && now - d.typedAt < kTypingMs;
	d.typedAt = typing ? now : 0;
	if (run) return;
	d.undo.push_back({d.text, g_s.edit});
	if (d.undo.size() > kUndoSteps) d.undo.erase(d.undo.begin());
}

// After something that may have changed the text from what Keep kept: a step that changed nothing is none.
void Changed(const std::string &before)
{
	ClanDraft &d = Draft();
	if (d.text != before) d.redo.clear();
	else if (!d.undo.empty() && d.undo.back().text == before) {
		d.undo.pop_back();
		d.typedAt = 0;
	}
	d.reveal = 2;
}

void Step(std::vector<ClanDraft::Step> &from, std::vector<ClanDraft::Step> &to)
{
	ClanDraft &d = Draft();
	if (from.empty()) return;
	to.push_back({d.text, g_s.edit});
	d.text = from.back().text;
	g_s.edit = from.back().edit;
	from.pop_back();
	d.typedAt = 0;
	d.reveal = 2;
}

void Insert(const std::string &what)
{
	ClanDraft &d = Draft();
	const std::string before = d.text;
	Keep(false);
	EditInsert(d.text, g_s.edit, what, kClanTextBytes);
	Changed(before);
}

// The line of the caret goes on in the next one with its mark; an item with nothing in it ends the list.
void NewLine()
{
	ClanDraft &d = Draft();
	EditState &e = g_s.edit;
	if (!HasSel(e)) {
		size_t from = d.text.rfind('\n', e.caret ? static_cast<size_t>(e.caret) - 1 : std::string::npos);
		from = e.caret == 0 || from == std::string::npos ? 0 : from + 1;
		std::string mark = d.text.substr(from, 2);
		const size_t number = ClanNumberSize(d.text, from), size = number ? number : 2;
		if (number) mark = std::to_string(std::min(99, std::atoi(d.text.c_str() + from) + 1)) + ". ";
		if (static_cast<size_t>(e.caret) >= from + size && (number || mark == "- " || mark == "> ")) {
			const size_t end = std::min(d.text.find('\n', from), d.text.size());
			if (end == from + size) {
				const std::string before = d.text;
				Keep(false);
				d.text.erase(from, size);
				e.caret = e.anchor = static_cast<int>(from);
				Changed(before);
			}
			else Insert("\n" + mark);
			return;
		}
	}
	Insert("\n");
}

std::string ForClipboard(const std::string &text)
{
	std::string out;
	for (const char c : text) {
		if (c == '\n') out += '\r';
		out += c;
	}
	return out;
}

void MoveTo(int place, bool chooses)
{
	g_s.edit.caret = place;
	if (!chooses) g_s.edit.anchor = place;
	// What is on the screen, which tells the place, may be older than the text.
	EditFix(Draft().text, g_s.edit);
	Draft().typedAt = 0;
	Draft().reveal = 2;
}

const PaneArea *TextPane()
{
	for (const PaneArea &a : g_s.paneAreas) {
		if (a.id == kPaneClanText) return &a;
	}
	return nullptr;
}

}

ClanTextShown &ClanTextOnScreen()
{
	static ClanTextShown shown;
	return shown;
}

void ClanWriteBegin()
{
	ClansScreen &c = Screen();
	c.draft = ClanDraft();
	c.draft.text = c.view->mine.clan.about;
	g_s.scrolls.pos[kPaneClanText] = 0;
}

// What a tool made of the text, with what stays chosen; or as it was, when it does not fit.
static void Settle(const std::string &before, int from, int to)
{
	ClanDraft &d = Draft();
	if (d.text.size() > kClanTextBytes) {
		d.text = before;
		ModUiToast(Tr("The page has reached its maximum size."), true);
	}
	else {
		g_s.edit.anchor = from;
		g_s.edit.caret = to;
	}
	Changed(before);
}

void ClanWriteTool(int tool)
{
	ClanDraft &d = Draft();
	EditState &e = g_s.edit;
	if (!Screen().Writing()) return;
	if (g_s.focus != kClanAboutField) FocusField(kClanAboutField);
	if (tool == kClanUndoText || tool == kClanRedoText) {
		if (tool == kClanUndoText) Step(d.undo, d.redo);
		else Step(d.redo, d.undo);
		return;
	}
	const std::string before = d.text;
	Keep(false);
	EditFix(d.text, e);
	int from = SelLo(e), to = SelHi(e);
	if (tool == kClanBold) ClanTextMark(d.text, from, to, "**");
	else if (tool == kClanItalic) ClanTextMark(d.text, from, to, "*");
	else if (tool == kClanUnder) ClanTextMark(d.text, from, to, "__");
	else if (tool == kClanStruck) ClanTextMark(d.text, from, to, "~~");
	else if (tool == kClanLink) ClanTextLink(d.text, from, to);
	else if (tool == kClanCentre) ClanTextCentre(d.text, from, to);
	else if (tool == kClanRule) ClanTextRule(d.text, from, to);
	else ClanTextStart(d.text, from, to, tool == kClanTitle ? "# " : tool == kClanSubtitle ? "## " : tool == kClanList ? "- " : tool == kClanNumbers ? "1. " : "> ");
	Settle(before, from, to);
}

void ClanWriteColour(int hue)
{
	ClanDraft &d = Draft();
	EditState &e = g_s.edit;
	d.panel = ClanPanel::None;
	if (!Screen().Writing() || hue <= 0 || hue >= kClanHues) return;
	if (g_s.focus != kClanAboutField) FocusField(kClanAboutField);
	const std::string before = d.text;
	Keep(false);
	EditFix(d.text, e);
	int from = SelLo(e), to = SelHi(e);
	ClanTextColour(d.text, from, to, static_cast<ClanHue>(hue));
	Settle(before, from, to);
}

void ClanWritePicture(int picture)
{
	ClanDraft &d = Draft();
	if (!Screen().Writing() || picture < 0 || picture >= kClanPictureCount) return;
	if (g_s.focus != kClanAboutField) FocusField(kClanAboutField);
	Insert(ClanPictureText(picture));
}

void ClanWriteTemplate(int which)
{
	ClanDraft &d = Draft();
	if (!Screen().Writing() || which < 0 || which >= kClanTemplates) return;
	const std::string before = d.text;
	Keep(false);
	d.text = ClanTemplateText(which);
	FocusField(kClanAboutField);
	Changed(before);
}

std::string ClanTemplateText(int which)
{
	const auto picture = [](const char *name) {
		for (int i = 0; i < kClanPictureCount; i++) {
			if (std::string(ClanPictureName(i)) == name) return ClanPictureText(i);
		}
		return std::string();
	};
	const auto head = [&](const char *a, const char *b, const char *c, const char *title) { return "= " + picture(a) + picture(b) + picture(c) + "\n= # " + Tr(title) + "\n"; };
	const auto items = [](std::initializer_list<const char *> lines) {
		std::string out;
		for (const char *l : lines) out += std::string("- ") + Tr(l) + "\n";
		return out;
	};
	const auto sub = [](const char *title) { return std::string("## {gold:") + Tr(title) + "}\n"; };
	switch (which) {
	case 0:
		return head("legionary", "standard", "praetorian", "We are looking for members") + "= *" + Tr("To play calmly and win together") + "*\n---\n" + sub("What we ask") +
			items({"That you like playing in a team", "That you say so when you can't come", "Any level: here you learn"}) + sub("How to join") + "> " + Tr("Ask to join from this page, or write to an officer.");
	case 1:
		return head("scout", "campaign", "numidian", "When we play") + "---\n" +
			items({"**Monday to Thursday:** from 21:00", "**Friday:** cups of the league", "**Weekend:** the war, morning and evening"}) + "\n> " + Tr("If there is an attack on, that goes first.");
	case 2:
		return head("defence", "scroll", "temple", "The rules of the house") + "---\n" +
			items({"**Respect** for everyone, ours and rivals", "Nobody leaves a game halfway", "What is agreed in the clan stays in the clan", "The errands are done between all of us"}) + "\n= {red:" +
			Tr("Whoever breaks them is expelled from the clan.") + "}";
	default:
		return head("eagle", "caesar", "victory", "Our history") + "---\n" + Tr("Write here how the clan was born, who founded it and why it has that name.") + "\n" + sub("Our great battles") +
			items({"**The first victory:** against whom, and how it went", "**The first province:** which one, and who took it"}) + "\n= {gold:*" + Tr("Strength and honour") + "*}";
	}
}

void ClanWriteEmoji(int arg)
{
	ClanDraft &d = Draft();
	if (g_s.focus != kClanAboutField) FocusField(kClanAboutField);
	const std::string before = d.text;
	Keep(false);
	EmojiPanelPick(g_s.emojis, arg, d.text, g_s.edit, kClanTextBytes);
	Changed(before);
}

bool ClanWriteFits()
{
	switch (ClanTextCheck(Draft().text)) {
	case ClanTextFault::None: return true;
	case ClanTextFault::Long: ModUiToast(Tr("The page has reached its maximum size."), true); break;
	case ClanTextFault::Lines: ModUiToast(TrFmt("%s lines are the most.", {std::to_string(kClanTextLines)}), true); break;
	case ClanTextFault::Links: ModUiToast(TrFmt("%s links are the most.", {std::to_string(kClanTextLinks)}), true); break;
	case ClanTextFault::NotHttps: ModUiToast(Tr("Every link has to start with https://"), true); break;
	}
	return false;
}

void ClanWriteSend()
{
	ClanAsk a;
	a.op = ClanOp::Write;
	a.page = Draft().text;
	ClanDo(a);
}

bool ClanWriteKey(UINT msg, WPARAM key)
{
	ClanDraft &d = Draft();
	EditState &e = g_s.edit;
	const std::string before = d.text;
	if (msg == WM_CHAR) {
		if (key < 32) return true;
		if (d.text.size() >= kClanTextBytes && !HasSel(e)) return true;
		Keep(true);
		EditChar(d.text, e, key, kClanTextBytes);
		Changed(before);
		return true;
	}
	const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0 && !(GetKeyState(VK_MENU) & 0x8000), shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
	if (ctrl) {
		switch (key) {
		case 'B': ClanWriteTool(kClanBold); return true;
		case 'I': ClanWriteTool(kClanItalic); return true;
		case 'U': ClanWriteTool(kClanUnder); return true;
		case 'K': ClanWriteTool(kClanLink); return true;
		case 'Z': ClanWriteTool(shift ? kClanRedoText : kClanUndoText); return true;
		case 'Y': ClanWriteTool(kClanRedoText); return true;
		case 'S': return ClansKey(key, true);
		case 'V': Insert(ClanTextTyped(ClipboardGet(true))); return true;
		case 'C':
		case 'X':
			if (!HasSel(e)) return true;
			ClipboardSet(ForClipboard(EditSelected(d.text, e)));
			if (key == 'X') {
				Keep(false);
				EditDeleteSel(d.text, e);
				Changed(before);
			}
			return true;
		default: break;
		}
	}
	EditFix(d.text, e);
	switch (key) {
	case VK_RETURN: NewLine(); return true;
	case VK_UP:
	case VK_DOWN:
	case VK_PRIOR:
	case VK_NEXT: {
		const int lines = key == VK_UP ? -1 : key == VK_DOWN ? 1 : key == VK_PRIOR ? -12 : 12;
		std::lock_guard<std::mutex> lock(ClanTextOnScreen().mx);
		MoveTo(ClanTextOnScreen().view.Moved(e.caret, lines), shift);
		return true;
	}
	case VK_HOME:
	case VK_END: {
		std::lock_guard<std::mutex> lock(ClanTextOnScreen().mx);
		MoveTo(ctrl ? (key == VK_HOME ? 0 : static_cast<int>(d.text.size())) : ClanTextOnScreen().view.Edge(e.caret, key == VK_END), shift);
		return true;
	}
	case VK_ESCAPE:
		if (d.panel != ClanPanel::None) d.panel = ClanPanel::None;
		else ClansBack();
		return true;
	case VK_BACK:
	case VK_DELETE:
		Keep(true);
		EditKey(d.text, e, key, kClanTextBytes);
		Changed(before);
		return true;
	default: break;
	}
	EditKey(d.text, e, key, kClanTextBytes);
	d.typedAt = 0;
	d.reveal = 2;
	return true;
}

bool ClanReadKey(WPARAM key, bool ctrl)
{
	ClansScreen &c = Screen();
	if (!ctrl || c.dialog || ClansTabShown(c) != kTabFront || c.readText.empty()) return false;
	if (key == 'A') EditSelectAll(c.readText, c.read);
	else if (key == 'C' && HasSel(c.read)) ClipboardSet(ForClipboard(ClanTextCopied(c.readText, static_cast<size_t>(SelLo(c.read)), static_cast<size_t>(SelHi(c.read)))));
	else return false;
	return true;
}

void ClanTextDown(POINT at, bool twice)
{
	ClansScreen &c = Screen();
	const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
	int place;
	{
		std::lock_guard<std::mutex> lock(ClanTextOnScreen().mx);
		place = ClanTextOnScreen().view.At(at);
	}
	if (c.Writing()) {
		if (g_s.focus != kClanAboutField) FocusField(kClanAboutField);
		c.draft.typedAt = 0;
	}
	else g_s.focus = kNoField;
	EditState &e = c.Writing() ? g_s.edit : c.read;
	const std::string &text = c.Writing() ? c.draft.text : c.readText;
	e.caret = place;
	if (!shift) e.anchor = place;
	EditFix(text, e);
	if (twice) {
		EditSelectWord(text, e);
		c.dragMoved = true;
	}
}

void ClanTextMove(POINT at)
{
	ClansScreen &c = Screen();
	if (!c.dragMoved && std::abs(at.x - c.dragFrom.x) + std::abs(at.y - c.dragFrom.y) < 4) return;
	c.dragMoved = true;
	EditState &e = c.Writing() ? g_s.edit : c.read;
	{
		std::lock_guard<std::mutex> lock(ClanTextOnScreen().mx);
		e.caret = ClanTextOnScreen().view.At(at);
	}
	// As in MoveTo.
	EditFix(c.Writing() ? c.draft.text : c.readText, e);
}

void ClanTextUp(POINT at)
{
	ClansScreen &c = Screen();
	if (c.Writing() || c.dragMoved) return;
	std::string link;
	{
		std::lock_guard<std::mutex> lock(ClanTextOnScreen().mx);
		link = ClanTextOnScreen().view.LinkAt(at);
	}
	if (link.empty()) return;
	c.link = link;
	c.dialog = kClanLinkDialog;
}

void ClanTextFrame()
{
	ClansScreen &c = Screen();
	const ClanPage &page = ClansPageShown(c);
	if (c.readOf != page.row.id || c.readText != page.about) {
		c.readOf = page.row.id;
		c.readText = page.about;
		c.read = EditState();
	}
	const PaneArea *pane = TextPane();
	if (!pane) return;
	if (c.drag == kClText && c.dragMoved && g_s.mouseDown) {
		const int over = g_s.mouseY < pane->r.top ? g_s.mouseY - pane->r.top : g_s.mouseY > pane->r.bottom ? g_s.mouseY - pane->r.bottom : 0;
		if (over) {
			g_s.scrolls.Set(kPaneClanText, g_s.scrolls.Of(kPaneClanText) + std::max(-24, std::min(24, over / 4 + (over > 0 ? 1 : -1))), pane->max);
			ClanTextMove({g_s.mouseX, g_s.mouseY});
		}
		return;
	}
	if (!c.Writing() || c.draft.reveal <= 0 || --c.draft.reveal) return;
	int top = 0, h = 0;
	{
		std::lock_guard<std::mutex> lock(ClanTextOnScreen().mx);
		ClanTextOnScreen().view.CaretSpan(g_s.edit.caret, top, h);
	}
	g_s.scrolls.Reveal(g_s.paneAreas, kPaneClanText, top, h + 2 * kClanTextPad);
}

}
