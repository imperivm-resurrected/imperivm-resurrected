// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/optionsui_view.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "core/config.h"
#include "core/logcore.h"
#include "core/version.h"
#include "game/controls.h"
#include "game/options.h"
#include "net/voice.h"
#include "ui/colorwheel.h"
#include "ui/fullscreen.h"
#include "ui/optionpreview.h"
#include "ui/scrollpane.h"
#include "ui/widgets.h"

using namespace ui;

namespace optionsui {
namespace {

bool Check(const Values &v, int id)
{
	const auto it = v.checks.find(id);
	return it != v.checks.end() && it->second;
}

int Scroll(const Values &v, int id)
{
	const auto it = v.scrolls.find(id);
	return it == v.scrolls.end() ? 0 : it->second;
}

bool Disabled(const Values &v, int id)
{
	const auto it = v.disabled.find(id);
	return it != v.disabled.end() && it->second;
}

Row Toggle(const Values &v, const char *label, int id, const char *hint = "")
{
	Row r;
	r.label = label;
	r.hint = hint;
	r.kind = kRowToggle;
	r.id = id;
	r.on = Check(v, id);
	r.enabled = !Disabled(v, id);
	return r;
}

Row Slider(const Values &v, const char *label, int id, int min, int max, const char *hint = "")
{
	Row r;
	r.label = label;
	r.hint = hint;
	r.kind = kRowSlider;
	r.id = id;
	r.value = Scroll(v, id);
	r.min = min;
	r.max = max;
	r.enabled = !Disabled(v, id);
	return r;
}

// The game turns its slider into a pace with value * 0x8fd / 100 + 700, where 1000 is the normal speed.
int GameSpeedPercent(int value)
{
	const int percent = (value * 0x8fd / 100 + 700) / 10;
	return (percent + 2) / 5 * 5;
}

Row ToggleSlider(const Values &v, const char *label, int toggleId, int id, int min, int max)
{
	Row r = Slider(v, label, id, min, max);
	r.kind = kRowToggleSlider;
	r.toggleId = toggleId;
	r.on = Check(v, toggleId);
	r.enabled = r.on && !Disabled(v, id);
	return r;
}

Row Combo(const Values &v, const char *label, int id, const char *hint = "", bool enabled = true)
{
	Row r;
	r.label = label;
	r.hint = hint;
	r.kind = kRowCombo;
	r.id = id;
	const auto items = v.items.find(id);
	if (items != v.items.end()) r.items = items->second;
	const auto sel = v.combos.find(id);
	r.selected = sel == v.combos.end() ? -1 : sel->second;
	r.enabled = enabled && !Disabled(v, id);
	return r;
}

Row ActionRow(const char *label, int id, const char *button, const char *hint = "")
{
	Row r;
	r.label = label;
	r.hint = hint;
	r.kind = kRowAction;
	r.id = id;
	r.action = button;
	return r;
}

Row Info(const char *label, int id, const std::string &text, const std::string &badge = "")
{
	Row r;
	r.label = label;
	r.kind = kRowInfo;
	r.id = id;
	r.text = text;
	r.badge = badge;
	return r;
}

Row Colors(const Values &v, const char *label, const std::vector<std::pair<int, const char *>> &colors)
{
	Row r;
	r.label = label;
	r.kind = kRowColors;
	for (const auto &c : colors) {
		r.colorIds.push_back(c.first);
		const auto it = v.combos.find(c.first);
		r.colors.push_back(it != v.combos.end() ? static_cast<uint32_t>(it->second) : 0);
		r.items.push_back(c.second);
	}
	return r;
}

// What an option does, for the panel beside the list.
const char *TipOf(const Row &r)
{
	switch (r.kind == kRowColors ? r.colorIds[0] : r.id) {
	case kMonitor: return "The screen the game opens on, if you have more than one.";
	case kWindowed: return "Full screen fills the whole monitor. In a window you can move the game and see your other programs.";
	case kResolution: return "How many pixels the game is drawn with. Your monitor's own looks the sharpest; a lower one makes everything bigger.";
	case kTrapMouse: return "The cursor can't leave the game, so moving the map from the edge never ends up on another screen.";
	case kBrightness: return "Lightens or darkens the picture of the game. 100 % is the original.";
	case kVSync: return "The picture waits for the monitor, so it never shows cut in two. Without it the mouse may answer a little sooner.";
	case kFpsLimit: return "The most pictures a second the game draws. A limit saves work, heat and noise.";
	case kShowPerf: return "A small panel with the pictures a second, the hitches and the memory the game uses.";
	case kShowNet: return "Adds to the panel the delay with the other players of an online game.";
	case kPanelCompact: return "Leaves only the main numbers of the panel, without graphs.";
	case kPanelCorner: return "The corner of the screen the panel sits in. You can also drag it with the mouse.";
	case kPanelScale: return "The size of the panel and its text.";
	case kPanelOpacity: return "With less, the map shows through the panel.";
	case kPerfWindow: return "How many of the last seconds the panel's graphs cover.";
	case kMasterVolume: return "Turns all the sound of the game up or down at once.";
	case kMusicVolume: return "The music of the menus and of the games.";
	case kEffectsVolume: return "Fighting, buildings, steps and the other noises of the game.";
	case kNatureVolume: return "The wind, the birds, the sea and the other background sounds of the map.";
	case kSpeechVolume: return "What the units say when you select them or give them an order.";
	case kConversationVolume: return "The dialogues of the adventures and the campaigns.";
	case kMovieVolume: return "The videos of the campaigns.";
	case kAlertVolume: return "The online alerts: chat messages, invitations and the horn of a match found.";
	case kVoiceVolume: return "How loud you hear the players who talk. At 0 you do not hear them.";
	case kVoiceMode: return "In the room everybody hears you. The key to talk is changed in Controls; with the microphone always on, it turns it off and on.";
	case kVoiceEnemies: return "With the enemies too, you talk with those who have chosen it as well. Whoever has lost only talks with others who have lost.";
	case kVoiceSensitivity: return "With more, you are heard talking lower, and so is the noise around you.";
	case kVoiceMicrophone: return "The microphone the others hear you with.";
	case kVoiceTest: return "You hear yourself as the others will. If the bars do not move, choose another microphone.";
	case kOutputDevice: return "The speakers or headphones the game sounds through.";
	case kMuteBackground: return "The game goes silent while you are in another program.";
	case kMatchFoundSound: return "A horn sounds when a ranked match is found or your cup match is ready, even if you are in another program.";
	case kGameSpeed: return "The speed of the game. 100 % is the normal one.";
	case kScrollSpeed: return "The speed the map moves at with the arrow keys or with the cursor at the edge of the screen.";
	case kZoomSpeed: return ControlsModern() ? "How far each step of the mouse wheel takes the view in or out. 100 % is the normal one." :
		"Hold Ctrl and turn the mouse wheel to zoom between 50 % and 200 %. This is how far each step takes the view in or out.";
	case kPauseInBackground: return "Playing alone, the game pauses when you go to another program. Online games never stop.";
	case kLanguage: return "The language of the game and of the mod. It changes when the game restarts.";
	case kHealthBars: return "Which units always show their health over them, without selecting them.";
	case kHealthBarHeroes: return "The bars show only over the heroes.";
	case kAllyColors: return "Paints the players by side instead of by their color: you, your allies and your enemies. Only you see it.";
	case kAllyPalette: return "The three colors of the sides. There is a set for colour blindness, and you can choose your own.";
	case kAllySelf: return "The color of each side. With the custom palette, click one to change it.";
	case kResetChatPlace: return "The chat can be dragged to any place. This puts it back in its own.";
	case kAutosave: return "The game saves itself every so often so that no progress is lost. Online, only the host saves.";
	case kAutosaveEvery: return "The time between one autosave and the next.";
	case kAutosaveCopies: return "How many autosaves are kept. When there are no more places, the newest replaces the oldest.";
	case kSaveOnExit: return "Saves the game when you leave it, so you can go on later from there. Autosave has to be on.";
	case kChatBadges: return "The league badge of each player after their name in the chat.";
	case kAlertFront: return "When a match is found, or the countdown of your room starts, the game comes over the other windows.";
	case kRespawnTimers: return "Marks on the map how long until the mushrooms, healing water and ruins you have seen have their item again.";
	case kOwnerOutlines: return "From afar, each settlement and each army on the map carries an outline in its player's color, so you see whose it is.";
	case kMinimap: return "The whole map, small, in the corner. Click it, or drag over it, to look somewhere else; the right button sends the troops there. Drag it with Ctrl to put it in another place; the key that makes it larger is in Controls.";
	case kLiveMap: return "Space shows the match itself, whole, and Ctrl with the wheel zooms in and out. Without it, the strategic map is the original game's.";
	case kMinimapRoutes: return "On the minimap too, the way of what you have selected and the routes your settlements send their supplies by.";
	case kUnitRoutes: return "What shows of the way the units you have selected will take: all of it, only where they are going, or nothing.";
	case kModVersion: return "The version of Imperivm Resurrected you have installed.";
	case kUpdates: return "What the mod does when a new version comes out.";
	case kCheckUpdates: return "Looks right now for a newer version of the mod.";
	case kLogLevel: return "How detailed the mod's log is. The detailed one helps to find a problem; the normal one is enough to play.";
	case kOpenLogs: return "Opens the folder with the mod's logs.";
	case kCreateReport: return "Puts everything needed to look into a problem in one file, for you to send to us.";
	default: return "";
	}
}

// Where the open picker hangs from: the colour it changes, as painted this frame.
RECT g_colorAnchor = {};

COLORREF RowText(const Row &r) { return r.enabled || r.kind == kRowToggleSlider ? pal::text : pal::textDim; }

constexpr int kContentX = 24, kContentRight = kScreenW - 24, kContentTop = 100;
constexpr int kFooterTop = 622, kFooterButtonsY = 632, kFooterButtonH = 36;

// The sizes of the list and its rows: the window's, and the larger ones of the full screen. A page with more rows than its space holds
// shortens them down to minRowH, and scrolls what still doesn't fit. Every control ends at the same edge and, the toggles aside, is as
// wide as a slider with its value, so they make one column.
struct Metrics {
	int rowH, minRowH, headH, pad, subIndent, controlH, sliderW, valueW, chipW;
	// How tall the label is, and the label over its hint: the hint starts hintY below the label's top. Both are centred in the row.
	int labelH, hintY, hintH;
	int badgeW, badgeH;
	// The panel beside the list.
	int infoW, infoPad, gap, infoTitleH;
	bool screen;
	int ControlW() const { return sliderW + valueW; }
};
constexpr Metrics kWindowMetrics = {40, 34, 36, 18, 20, 28, 210, 46, 96, 22, 20, 16, 54, 16, 290, 20, 14, 28, false};
constexpr Metrics kScreenMetrics = {54, 44, 56, 28, 28, 38, 280, 64, 130, 24, 24, 20, 76, 22, 520, 36, 24, 38, true};

// A hint wraps to a second line rather than being cut on a narrow screen or in a long language.
constexpr int kHintLines = 2;

// The width the label and its hint get beside the row's control, as PaintRow lays them out.
int LabelWidth(const Metrics &m, const Row &r, int w)
{
	switch (r.kind) {
	case kRowToggle: return w - kBigToggleW - 12;
	case kRowToggleSlider: return w - m.ControlW() - kSliderMargin * 2 - kBigToggleW - 12;
	case kRowColors: {
		const int n = static_cast<int>(r.colors.size());
		return w - n * m.chipW - (n - 1) * 8 - 12;
	}
	case kRowInfo: return w / 2;
	default: return w - m.ControlW() - kSliderMargin * 2;
	}
}

// A row with a hint grows by the hint's lines beyond the first.
int RowHeight(Painter &p, const Metrics &m, const Row &r, int w)
{
	if (r.hint.empty()) return m.rowH;
	p.Font(3);
	const int lines = std::max(1, std::min(kHintLines, (p.Measure(std::max(40, LabelWidth(m, r, w)), r.hint) + m.hintH / 2) / m.hintH));
	return m.rowH + (lines - 1) * m.hintH;
}

void PaintRowLabel(Painter &p, const Metrics &m, const Row &r, int x, int y, int w)
{
	const bool hint = !r.hint.empty();
	p.Font(0);
	const int labelY = y + (m.rowH - (hint ? m.hintY + m.hintH : m.labelH)) / 2;
	p.Text(x, labelY, w, m.labelH, r.label, RowText(r), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	if (hint) {
		p.Font(3);
		// The label and the hint's first line are centred in the row; a second line takes what RowHeight added under it.
		p.TextWrapped(x, labelY + m.hintY, w, m.hintH * kHintLines, r.hint, pal::textDim);
	}
}

void PaintSliderControl(Painter &p, const Metrics &m, const Row &r, const View &v, int x, int y, int w)
{
	const int cy = y + m.rowH / 2;
	const float f = r.max > r.min ? static_cast<float>(r.value - r.min) / (r.max - r.min) : 0.0f;
	const bool hot = r.enabled && (v.dragId == r.id || p.Hover(x - kSliderMargin, y + 4, w + kSliderMargin * 2, m.rowH - 8, v.mouseX, v.mouseY));
	PaintSlider(p, x, cy - 10, w, 20, f, r.enabled, hot);
	p.Font(3);
	p.Text(x + w + 8, cy - 10, m.valueW - 8, 20, std::to_string(r.shown >= 0 ? r.shown : r.value) + " %", r.enabled ? pal::text : pal::textDim, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
	if (r.enabled) p.AddHit(x - kSliderMargin, y + 4, w + kSliderMargin * 2, m.rowH - 8, kActSlider, r.id);
}

void PaintRow(Painter &p, const Metrics &m, const Row &r, const View &v, int x, int y, int w, RECT &dropAnchor, std::vector<std::string> &dropItems, int &dropSel)
{
	const int right = x + w, cy = y + m.rowH / 2, toggleY = cy - kBigToggleH / 2, controlY = cy - m.controlH / 2;
	switch (r.kind) {
	case kRowToggle: {
		const int tx = right - kBigToggleW;
		const bool hot = p.Hover(x, y, w, m.rowH, v.mouseX, v.mouseY);
		PaintRowLabel(p, m, r, x, y, LabelWidth(m, r, w));
		PaintBigToggle(p, tx, toggleY, r.on, r.enabled, hot);
		// The whole row turns it on and off.
		if (r.enabled) p.AddHit(x, y, w, m.rowH, kActToggle, r.id);
		break;
	}
	case kRowSlider: {
		const int sx = right - m.ControlW();
		PaintRowLabel(p, m, r, x, y, LabelWidth(m, r, w));
		PaintSliderControl(p, m, r, v, sx, y, m.sliderW);
		break;
	}
	case kRowToggleSlider: {
		const int sx = right - m.ControlW();
		const int tx = sx - kSliderMargin * 2 - kBigToggleW;
		const bool hot = p.Hover(tx, toggleY, kBigToggleW, kBigToggleH, v.mouseX, v.mouseY);
		PaintRowLabel(p, m, r, x, y, tx - x - 8);
		PaintBigToggle(p, tx, toggleY, r.on, true, hot);
		p.AddHit(tx, toggleY - 3, kBigToggleW, kBigToggleH + 6, kActToggle, r.toggleId);
		PaintSliderControl(p, m, r, v, sx, y, m.sliderW);
		break;
	}
	case kRowCombo: {
		const int cx = right - m.ControlW();
		PaintRowLabel(p, m, r, x, y, LabelWidth(m, r, w));
		const std::string text = r.selected >= 0 && r.selected < static_cast<int>(r.items.size()) ? r.items[r.selected] : std::string("—");
		PaintCombo(p, cx, controlY, m.ControlW(), m.controlH, text, v.dropId == r.id, r.enabled, v.mouseX, v.mouseY, kActCombo, r.id,
			v.dropId == r.id ? &dropAnchor : nullptr);
		if (v.dropId == r.id) {
			dropItems = r.items;
			dropSel = r.selected;
		}
		break;
	}
	case kRowSegment: {
		const int segW = m.ControlW() / static_cast<int>(r.items.size()), segH = m.controlH, sx = right - segW * static_cast<int>(r.items.size());
		PaintRowLabel(p, m, r, x, y, sx - x - 8);
		for (size_t i = 0; i < r.items.size(); i++) {
			const int bx = sx + static_cast<int>(i) * segW;
			const bool on = static_cast<int>(i) == r.selected;
			const bool hot = !on && p.Hover(bx, controlY, segW, segH, v.mouseX, v.mouseY);
			p.WellSegment(bx, controlY, segW, segH, on, hot);
			p.Font(0);
			p.Text(bx, controlY, segW, segH, r.items[i], on || hot ? pal::text : pal::textDim, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
			if (!on) p.AddHit(bx, controlY, segW, segH, kActSegment, r.id << 4 | static_cast<int>(i));
		}
		break;
	}
	case kRowAction: {
		const int bw = m.ControlW(), bx = right - bw;
		PaintRowLabel(p, m, r, x, y, bx - x - 8);
		p.Button(bx, controlY, bw, m.controlH, r.action, kActRow, r.id, v.mouseX, v.mouseY, r.enabled, false, 0);
		break;
	}
	case kRowColors: {
		const int n = static_cast<int>(r.colors.size()), chipW = m.chipW, gap = 8, sw = m.controlH;
		const int cx0 = right - n * chipW - (n - 1) * gap;
		PaintRowLabel(p, m, r, x, y, cx0 - x - 8);
		for (int i = 0; i < n; i++) {
			const int cx = cx0 + i * (chipW + gap);
			const bool open = v.colorId == r.colorIds[i];
			const bool hot = r.enabled && p.Hover(cx, controlY, chipW, m.controlH, v.mouseX, v.mouseY);
			p.Fill(cx, controlY, chipW, m.controlH, open || hot ? pal::button : pal::bg);
			p.Frame(cx, controlY, chipW, m.controlH, open ? pal::text : pal::edge);
			p.Fill(cx + 4, controlY + 4, sw - 8, m.controlH - 8, r.enabled ? colorwheel::Ref(r.colors[i]) : pal::edge);
			p.Font(3);
			p.Text(cx + sw + 2, controlY, chipW - sw - 6, m.controlH, r.items[i], r.enabled ? pal::text : pal::textDim, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
			if (r.enabled) p.AddHit(cx, controlY, chipW, m.controlH, kActColor, r.colorIds[i]);
			if (open) g_colorAnchor = {cx, controlY, cx + chipW, controlY + m.controlH};
		}
		break;
	}
	case kRowInfo: {
		p.Font(0);
		const int textW = std::min(w / 2, p.TextWidth(r.text) + 4), labelY = y + (m.rowH - m.labelH) / 2;
		int tx = right - textW;
		p.Text(tx, labelY, textW, m.labelH, r.text, pal::text, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
		if (!r.badge.empty()) {
			tx -= 8 + m.badgeW;
			PaintBadge(p, tx, labelY + (m.labelH - m.badgeH) / 2, m.badgeW, m.badgeH, r.badge, pal::hairline, pal::redText);
		}
		PaintRowLabel(p, m, r, x, y, tx - x - 8);
		break;
	}
	}
}

// The row the panel beside the list tells about: the last one under the mouse on this page, its first one until then.
int g_infoPage = -1, g_infoRow = 0;

void PaintInfo(Painter &p, const Metrics &m, const Page &page, const Values &v, int x, int y, int w, int h)
{
	if (m.screen) PaintGlassCard(p, x, y, w, h);
	else PaintCard(p, x, y, w, h);
	const int gap = m.screen ? 20 : 12;
	// The mark of the mod below, as large as what is above leaves.
	const auto mark = [&](int room) {
		const int side = std::min({h / 3, m.screen ? 220 : 130, room});
		if (side >= 90) PaintIsotype(p, x + w / 2, y + h - m.infoPad - side / 2, side, 34);
	};
	for (const Card &c : page.cards) {
		for (const Row &r : c.rows) {
			if (r.id != g_infoRow && !(r.kind == kRowColors && r.colorIds[0] == g_infoRow)) continue;
			const int ix = x + m.infoPad, iw = w - 2 * m.infoPad;
			int iy = y + m.infoPad - 6;
			p.Font(4);
			p.TextCaps(ix, iy, iw, 20, c.title, pal::redText, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 2);
			iy += 28;
			p.Font(2);
			const int titleH = std::min(m.infoTitleH * 2, p.Measure(iw, r.label));
			p.TextWrapped(ix, iy, iw, titleH, r.label, pal::text);
			iy += titleH + (m.screen ? 14 : 8);
			p.Font(0);
			p.TextWrapped(ix, iy, iw, y + h - m.infoPad - iy, TipOf(r), pal::body);
			iy += p.Measure(iw, TipOf(r)) + gap;
			if (v.voiceTest && (g_infoRow == kVoiceTest || g_infoRow == kVoiceSensitivity || g_infoRow == kVoiceMicrophone) && VoiceMicrophoneFailed()) {
				const std::string why = Tr("The microphone cannot be opened. Check that it is connected and that Windows lets apps use it.");
				const int whyH = p.Measure(iw, why);
				p.TextWrapped(ix, iy, iw, whyH, why, pal::redText);
				iy += whyH + gap;
			}
			const int room = y + h - m.infoPad - iy, tall = HasPreview(g_infoRow) ? std::min(room, iw * 2 / 3) : 0;
			if (tall >= 80) {
				PaintPreview(p, ix, iy, iw, tall, g_infoRow, v);
				iy += tall + gap;
			}
			mark(y + h - m.infoPad - iy);
			return;
		}
	}
	mark(h);
}

int ListHeight(Painter &p, const Metrics &m, const Page &page, int w)
{
	int h = 0;
	for (const Card &c : page.cards) {
		h += m.headH;
		for (const Row &r : c.rows) h += RowHeight(p, m, r, w);
	}
	return h;
}

// The page as one list, its sections one under the other, and beside it what the row under the mouse does. The list scrolls when its rows
// don't fit even at their shortest.
void PaintPage(Painter &p, const Metrics &base, const Page &page, int number, const View &v, int x, int top, int w, int h, RECT &dropAnchor,
	std::vector<std::string> &dropItems, int &dropSel)
{
	Metrics m = base;
	const int listW = w - m.infoW - m.gap, edge = 10, avail = h - 2 * edge, rowX = x + m.pad, rowW = listW - 2 * m.pad;
	int rows = 0;
	for (const Card &c : page.cards) rows += static_cast<int>(c.rows.size());
	m.rowH = 0;
	m.rowH = FitRowHeight(avail, ListHeight(p, m, page, rowW), rows, base.rowH, base.minRowH);
	if (m.screen) PaintGlassCard(p, x, top, listW, h);
	else PaintCard(p, x, top, listW, h);

	if (g_infoPage != number) {
		g_infoPage = number;
		g_infoRow = page.cards[0].rows[0].id;
	}
	// What is open or being dragged stays the one told about, wherever the mouse goes.
	const int held = v.dropId ? v.dropId : v.dragId ? v.dragId : v.colorId;
	{
		PaneSpec spec;
		spec.id = kPaneList;
		spec.x = x + 1;
		spec.y = top + edge;
		spec.w = listW - 2;
		spec.h = avail;
		spec.contentH = ListHeight(p, m, page, rowW);
		spec.barX = x + listW - spec.look.width - 6;
		spec.drag = &v.dropBar;
		spec.mx = v.mouseX;
		spec.my = v.mouseY;
		ScrollPane pane(p, spec, v.scroll.Of(kPaneList));
		const auto idOf = [](const Row &r) { return r.kind == kRowColors ? r.colorIds[0] : r.id; };
		int y = pane.Top();
		for (const Card &c : page.cards) {
			y += m.headH;
			for (const Row &r : c.rows) {
				const int rh = RowHeight(p, m, r, rowW);
				const bool holds = held && (held == idOf(r) || std::count(r.colorIds.begin(), r.colorIds.end(), held));
				if (holds || (!held && p.Hover(x + 1, y, listW - 2, rh, v.mouseX, v.mouseY))) g_infoRow = idOf(r);
				y += rh;
			}
		}
		y = pane.Top();
		for (const Card &c : page.cards) {
			p.Font(4);
			p.TextCaps(rowX, y + m.headH - 28, rowW, 22, c.title, pal::redText, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 2);
			y += m.headH;
			for (const Row &r : c.rows) {
				const int rh = RowHeight(p, m, r, rowW);
				p.Fill(rowX, y, rowW, 1, pal::hairline);
				if (g_infoRow == idOf(r)) {
					p.Fill(x + 1, y, listW - 2, rh, pal::raised);
					p.Fill(x + 1, y, 3, rh, pal::red);
				}
				const int in = r.sub ? m.subIndent : 0;
				PaintRow(p, m, r, v, rowX + in, y, rowW - in, dropAnchor, dropItems, dropSel);
				y += rh;
			}
		}
	}
	// A combo half scrolled out opens its menu from the part in view, not over the header or the footer.
	if (dropAnchor.bottom > dropAnchor.top) {
		dropAnchor.top = std::max<LONG>(dropAnchor.top, top);
		dropAnchor.bottom = std::max(dropAnchor.top, std::min<LONG>(dropAnchor.bottom, top + h));
	}
	// The same for the colour whose picker is open.
	if (v.colorId && g_colorAnchor.bottom > g_colorAnchor.top) {
		g_colorAnchor.top = std::max<LONG>(g_colorAnchor.top, top);
		g_colorAnchor.bottom = std::max(g_colorAnchor.top, std::min<LONG>(g_colorAnchor.bottom, top + h));
	}
	// With a menu open, the preview shows the item under the mouse as if it were chosen.
	int over = -1;
	if (v.dropId && v.dropBar.id < 0 && !dropItems.empty()) {
		const DropLayout menu = DropMenuLayout(dropAnchor, static_cast<int>(dropItems.size()), v.dropScroll, v.fullScreen ? v.screenW : kScreenW, v.fullScreen ? v.screenH : kScreenH, m.ControlW());
		over = DropMenuItemAt(p, menu, v.mouseX, v.mouseY);
	}
	Values shown;
	if (over >= 0) {
		shown = v.values;
		ChooseItem(shown, v.dropId, over);
	}
	PaintInfo(p, m, page, over >= 0 ? shown : v.values, x + listW + m.gap, top, m.infoW, h);
}

// Rows that only matter with the one over them, which are on show only then.
void AddSub(std::vector<Row> &rows, std::vector<Row> subs)
{
	for (Row &r : subs) {
		r.sub = true;
		rows.push_back(std::move(r));
	}
}

// The mod's camera draws the match: always in the modern way of playing (ControlsLiveMap).
bool LiveMap(const Values &v) { return v.modern || Check(v, kLiveMap); }

Page GamePage(const Values &v)
{
	Page page;
	page.title = "Game";
	Row speed = Slider(v, "Game speed", kGameSpeed, 1, 100);
	speed.shown = GameSpeedPercent(speed.value);
	page.cards.push_back({"Pace", {speed, Toggle(v, "Pause in the background", kPauseInBackground)}});
	std::vector<Row> camera = {Slider(v, "Scroll speed", kScrollSpeed, 1, 100)};
	if (LiveMap(v)) camera.push_back(Slider(v, "Zoom speed", kZoomSpeed, 50, 200));
	camera.push_back(Toggle(v, "Trap the mouse", kTrapMouse));
	page.cards.push_back({"Camera and mouse", camera});
	std::vector<Row> saves = {Toggle(v, "Autosave", kAutosave)};
	if (Check(v, kAutosave)) AddSub(saves, {Combo(v, "Every", kAutosaveEvery), Combo(v, "Copies", kAutosaveCopies)});
	saves.push_back(Toggle(v, "Save when leaving the game", kSaveOnExit));
	page.cards.push_back({"Saved games", saves});
	page.cards.push_back({"Multiplayer", {Toggle(v, "Bring the game to the front", kAlertFront)}});
	return page;
}

Page InterfacePage(const Values &v)
{
	Page page;
	page.title = "Interface";
	Row bars = Combo(v, "Health bars", kHealthBars);
	bars.items = {"No bars", "All units", "My units", "Enemy units"};
	std::vector<Row> units = {bars};
	AddSub(units, {Toggle(v, "Heroes only", kHealthBarHeroes)});
	units.push_back(Toggle(v, "Ally and enemy colors", kAllyColors));
	if (Check(v, kAllyColors)) {
		Row palette = Combo(v, "Palette", kAllyPalette);
		palette.items = {"Classic", "Colour blindness", "Custom"};
		AddSub(units, {palette, Colors(v, "Colors", {{kAllySelf, "You"}, {kAllyAllies, "Allies"}, {kAllyEnemies, "Enemies"}})});
	}
	page.cards.push_back({"Units", units});
	std::vector<Row> map;
	if (v.modern) {
		map = {Toggle(v, "Minimap", kMinimap)};
		if (Check(v, kMinimap)) AddSub(map, {Toggle(v, "Routes on the minimap", kMinimapRoutes)});
	}
	else map = {Toggle(v, "Animated strategic map", kLiveMap)};
	if (LiveMap(v)) map.push_back(Toggle(v, "Settlement and army outlines", kOwnerOutlines));
	Row routes = Combo(v, "Route of the selected units", kUnitRoutes);
	routes.items = {"The whole way", "Only the destination", "Hidden"};
	map.push_back(routes);
	map.push_back(Toggle(v, "Respawn timers", kRespawnTimers));
	page.cards.push_back({"Map", map});
	Row chat = ActionRow("Chat position", kResetChatPlace, "Reset");
	chat.enabled = !Disabled(v, kResetChatPlace);
	std::vector<Row> language = {Combo(v, "Language", kLanguage)};
	// Only when a package that is loaded has a theme: with none, the row would offer nothing.
	const auto themes = v.items.find(kTheme);
	if (themes != v.items.end() && themes->second.size() > 1) {
		language.push_back(Combo(v, "Theme", kTheme, "The colours, logo and backdrop a content pack gives the menus, only on your screen"));
	}
	language.push_back(Toggle(v, "Show badges in the chat", kChatBadges));
	language.push_back(chat);
	page.cards.push_back({"Language and chat", language});
	return page;
}

Page DisplayPage(const Values &v)
{
	Page page;
	page.title = "Display";
	Row mode;
	mode.label = "Mode";
	mode.kind = kRowSegment;
	mode.id = kWindowed;
	mode.items = {"Full screen", "Window"};
	mode.selected = Check(v, kWindowed) ? 1 : 0;
	page.cards.push_back({"Size and mode", {Combo(v, "Monitor", kMonitor), mode, Combo(v, "Resolution", kResolution)}});
	std::vector<Row> image = {Slider(v, "Brightness", kBrightness, kBrightMin, kBrightMax), Toggle(v, "Vertical sync", kVSync)};
	if (!Check(v, kVSync)) AddSub(image, {Combo(v, "FPS limit", kFpsLimit)});
	page.cards.push_back({"Image", image});
	std::vector<Row> panel = {Toggle(v, "Show FPS and memory", kShowPerf), Toggle(v, "Network statistics", kShowNet)};
	if (Check(v, kShowPerf) || Check(v, kShowNet)) {
		AddSub(panel, {Toggle(v, "Compact panel", kPanelCompact), Combo(v, "Panel corner", kPanelCorner), Slider(v, "Panel size", kPanelScale, 75, 200),
			Slider(v, "Panel opacity", kPanelOpacity, 30, 100), Combo(v, "Graph time", kPerfWindow)});
	}
	page.cards.push_back({"Performance panel", panel});
	return page;
}

Page SoundPage(const Values &v)
{
	Page page;
	page.title = "Sound";
	// Below 1 nature sounds follow the effects volume.
	Row nature = ToggleSlider(v, "Nature sounds", kNatureOn, kNatureVolume, 1, 100);
	if (nature.value < 1) nature.value = std::max(1, Scroll(v, kEffectsVolume));
	// The online alerts (chat, invitations, the horn of a match found) sound and are set with the other volumes; the horn goes with them.
	std::vector<Row> volume = {Slider(v, "General volume", kMasterVolume, 0, 100), ToggleSlider(v, "Music", kMusicOn, kMusicVolume, 1, 100),
		ToggleSlider(v, "Sound effects", kEffectsOn, kEffectsVolume, 1, 100), nature, ToggleSlider(v, "Unit speech", kSpeechOn, kSpeechVolume, 1, 100),
		ToggleSlider(v, "Conversations", kConversationsOn, kConversationVolume, 1, 100), ToggleSlider(v, "Cutscenes", kMovieOn, kMovieVolume, 0, 100),
		ToggleSlider(v, "Alerts", kAlerts, kAlertVolume, 1, 100)};
	if (Check(v, kAlerts)) AddSub(volume, {Toggle(v, "Sound when a match is found", kMatchFoundSound)});
	page.cards.push_back({"Volume", volume});
	Row mode = Combo(v, "Mode", kVoiceMode);
	mode.items = {"Turned off", "Hold a key to talk", "Microphone always on"};
	std::vector<Row> voices = {mode};
	if (mode.selected != 0) {
		if (mode.selected == 2) AddSub(voices, {Slider(v, "Microphone sensitivity", kVoiceSensitivity, 0, 100)});
		Row match = Combo(v, "In a match", kVoiceEnemies);
		match.items = {"Only my team", "The enemies too"};
		voices.push_back(match);
		Row test = ActionRow("Test the microphone", kVoiceTest, v.voiceTest ? "Stop" : "Hear yourself");
		test.enabled = !Disabled(v, kVoiceTest);
		voices.insert(voices.end(), {Slider(v, "Volume", kVoiceVolume, 0, 100), Combo(v, "Microphone", kVoiceMicrophone), test});
	}
	page.cards.push_back({"Voice chat", voices});
	page.cards.push_back({"Output", {Combo(v, "Device", kOutputDevice), Toggle(v, "Mute in the background", kMuteBackground)}});
	return page;
}

Page SystemPage(const Values &v)
{
	Page page;
	page.title = "System";
	Row check = ActionRow("New version", kCheckUpdates, "Check now");
	const auto status = v.texts.find(kCheckUpdates);
	if (status != v.texts.end()) check.hint = status->second;
	check.enabled = !Disabled(v, kCheckUpdates);
	page.cards.push_back({"Updates", {Info("Mod version", kModVersion, ModVersionText(), IsBetaVersion(ModVersionText()) ? "Beta" : ""),
		Combo(v, "Updates", kUpdates), check}});
	page.cards.push_back({"If something fails", {Combo(v, "Log detail", kLogLevel), ActionRow("Logs folder", kOpenLogs, "Open folder"),
		ActionRow("Problem report", kCreateReport, "Create")}});
	return page;
}

}

void ChooseItem(Values &v, int id, int item)
{
	v.combos[id] = item;
	if (id != kAllyPalette || item < 0 || item > 1) return;
	const int ids[3] = {kAllySelf, kAllyAllies, kAllyEnemies};
	for (int i = 0; i < 3; i++) v.combos[ids[i]] = static_cast<int>(kAllyPresets[item][i]);
}

std::vector<Page> BuildPages(const Values &v)
{
	return {GamePage(v), InterfacePage(v), DisplayPage(v), SoundPage(v), SystemPage(v)};
}

namespace {
void PaintColorPicker(Painter &p, const View &v, int canvasW, int canvasH)
{
	if (!v.colorId) return;
	const auto it = v.values.combos.find(v.colorId);
	const uint32_t color = it != v.values.combos.end() ? static_cast<uint32_t>(it->second) : 0;
	const int pad = 14, wheel = colorwheel::kWheel, w = pad * 2 + colorwheel::kWidth, h = pad * 2 + wheel + 44;
	int x = g_colorAnchor.right - w, y = g_colorAnchor.bottom + 6;
	if (x < 4) x = 4;
	if (y + h > canvasH - 4) y = g_colorAnchor.top - 6 - h;
	if (x + w > canvasW - 4) x = canvasW - 4 - w;
	// A click anywhere else closes it.
	p.AddHit(0, 0, canvasW, canvasH, kActColorClose, 0);
	p.Fill(x, y, w, h, pal::raised);
	p.Frame(x, y, w, h, pal::lineStrong);
	p.AddHit(x, y, w, h, kActNone, 0);
	const int wx = x + pad, wy = y + pad;
	colorwheel::Paint(p, wx, wy, color, pal::raised, kActColorWheel, kActColorValue, v.colorId);
	p.Fill(wx, wy + wheel + 12, colorwheel::kWidth, 30, colorwheel::Ref(color));
	p.Frame(wx, wy + wheel + 12, colorwheel::kWidth, 30, pal::edge);
}

void PaintDrop(Painter &p, const View &v, const RECT &dropAnchor, const std::vector<std::string> &dropItems, int dropSel, int comboW, int canvasW, int canvasH)
{
	if (v.dropId && !dropItems.empty()) {
		PaintDropMenu(p, dropAnchor, ToDropItems(dropItems), dropSel, v.dropScroll, canvasW, canvasH, kActPick, kActDropClose, v.mouseX, v.mouseY, comboW,
			v.dropBar);
	}
}

std::vector<TabSpec> PageTabs(const std::vector<Page> &pages, int current)
{
	std::vector<TabSpec> tabs;
	for (size_t i = 0; i < pages.size(); i++) tabs.push_back({pages[i].title, kActPage, static_cast<int>(i), static_cast<int>(i) == current, true});
	tabs.push_back({"Controls", kActControls, 0, false, true});
	return tabs;
}

// Opened from the main menu: the pages are tabs beside the title, and the list and its panel fill the screen over the backdrop.
void PaintFullScreen(Painter &p, const View &v, const std::vector<Page> &pages, int current)
{
	Metrics m = kScreenMetrics;
	const int mx = v.mouseX, my = v.mouseY;
	UseScreenFonts(p);
	const ScreenLayout l = ScreenLayoutFor(v.screenW, v.screenH);
	const int right = PaintHeaderActions(p, l, {{"Back", kActCancel, true, true}}, mx, my);
	PaintScreenTitle(p, l, "Options", PageTabs(pages, current), right, mx, my);

	const int x = l.margin, contentW = l.w - 2 * l.margin;
	// On a screen wider than 16:9 the panel beside the list takes half of what is left over, so a control isn't too far from its label.
	m.infoW += std::max(0, contentW - (kDesignScreenW - 2 * l.margin)) / 2;
	RECT dropAnchor = {};
	std::vector<std::string> dropItems;
	int dropSel = -1;
	const int buttonH = 48, by = l.h - l.margin - buttonH;
	PaintPage(p, m, pages[current], current, v, x, l.top, contentW, by - 24 - l.top, dropAnchor, dropItems, dropSel);

	p.Button(x, by, 170, buttonH, "Reset", kActReset, 0, mx, my);
	int bx = x + contentW - 200;
	p.Button(bx, by, 200, buttonH, "OK", kActOk, 0, mx, my, true, true);
	bx -= 12 + 170;
	p.Button(bx, by, 170, buttonH, "Apply", kActApply, 0, mx, my, v.dirty);
	if (v.dirty) {
		p.Diamond(bx - 220, by + buttonH / 2, 5, pal::redText);
		p.Font(3);
		p.Text(bx - 208, by, 196, buttonH, "Changes not applied", pal::redText);
	}

	UseSharedFonts(p);
	PaintDrop(p, v, dropAnchor, dropItems, dropSel, m.ControlW(), v.screenW, v.screenH);
	PaintColorPicker(p, v, v.screenW, v.screenH);
}
}

void PaintOptionsScreen(Painter &p, const View &v)
{
	const std::vector<Page> pages = BuildPages(v.values);
	const int current = std::max(0, std::min(v.page, static_cast<int>(pages.size()) - 1));
	if (v.fullScreen) {
		PaintFullScreen(p, v, pages, current);
		return;
	}
	const Metrics &m = kWindowMetrics;
	PaintWindowCard(p, kScreenW, kScreenH);
	PaintWindowHeading(p, kScreenW, "Options", "", PageTabs(pages, current), 0, v.mouseX, v.mouseY);

	RECT dropAnchor = {};
	std::vector<std::string> dropItems;
	int dropSel = -1;
	PaintPage(p, m, pages[current], current, v, kContentX, kContentTop, kContentRight - kContentX, kFooterTop - 12 - kContentTop, dropAnchor, dropItems, dropSel);

	p.Fill(18, kFooterTop, kScreenW - 36, 1, pal::lineStrong);
	p.Button(24, kFooterButtonsY, 130, kFooterButtonH, "Reset", kActReset, 0, v.mouseX, v.mouseY);
	int bx = kScreenW - 24 - 136;
	p.Button(bx, kFooterButtonsY, 136, kFooterButtonH, "OK", kActOk, 0, v.mouseX, v.mouseY, true, true);
	bx -= 10 + 112;
	p.Button(bx, kFooterButtonsY, 112, kFooterButtonH, "Apply", kActApply, 0, v.mouseX, v.mouseY, v.dirty);
	bx -= 10 + 112;
	p.Button(bx, kFooterButtonsY, 112, kFooterButtonH, "Cancel", kActCancel, 0, v.mouseX, v.mouseY);
	if (v.dirty) {
		p.Diamond(bx - 176, kFooterButtonsY + kFooterButtonH / 2, 4, pal::redText);
		p.Font(3);
		p.Text(bx - 168, kFooterButtonsY, 160, kFooterButtonH, "Changes not applied", pal::redText);
	}

	PaintDrop(p, v, dropAnchor, dropItems, dropSel, m.ControlW(), kScreenW, kScreenH);
	PaintColorPicker(p, v, kScreenW, kScreenH);
}


uint32_t PickedColor(int part, const RECT &hit, int mx, int my, uint32_t current)
{
	return colorwheel::Pick(part == kActColorValue, hit, mx, my, current);
}

}
