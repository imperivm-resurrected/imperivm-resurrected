// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/fullscreen.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "core/log.h"
#include "ui/backdropsource.h"
#include "ui/brandart.h"
#include "ui/brandtint.h"
#include "ui/scrim.h"
#include "ui/theme.h"

namespace ui {

namespace {
// The render thread only (every screen is drawn by DrawUi).
struct Backdrop {
	// The picture the choice settled on (empty when flat), and its copies scaled to the sizes in use.
	Picture map;
	BackdropChoice choice;
	SizeCache<std::vector<uint32_t>> scaled;
	// The theme's backdrop file, worked out again only when theme::Serial changes.
	unsigned serial = 0;
	bool haveKey = false;
	BackdropKey key;
	BackdropReport report;
	// Counts the pictures `map` has been (a changed theme or file), so what was made from one is made again for the next.
	unsigned generation = 0;
	// The top rows of the picture with the header's scrim in them (ScrimHeader), and what they were made for: a frame copies them, it does not shade again.
	struct Band {
		std::vector<uint32_t> px;
		int w = -1, h = -1, solid = -1, fade = -1;
		unsigned generation = 0;
		uint32_t shade = 0;
	} band;
};
Backdrop g_backdrop;

// Cover-scaled with bilinear sampling: the map is a little smaller than 1080p and much smaller than 4K, so most screens enlarge it.
void ScaleBackdrop(const Picture &m, int w, int h, std::vector<uint32_t> &scaled)
{
	scaled.assign(static_cast<size_t>(w) * h, 0);
	const float scale = std::max(static_cast<float>(w) / m.w, static_cast<float>(h) / m.h);
	const float offX = (m.w - w / scale) / 2, offY = (m.h - h / scale) / 2;
	if (scale < 1.0f) {
		// Smaller than the picture (a 4K map on a 1080p screen): each pixel is the mean of the picture's pixels it covers, so the
		// map's thin lines stay whole instead of breaking into steps.
		std::vector<int> from(w + 1), rowFrom(h + 1);
		for (int x = 0; x <= w; x++) from[x] = std::max(0, std::min(m.w, static_cast<int>(offX + x / scale + 0.5f)));
		for (int y = 0; y <= h; y++) rowFrom[y] = std::max(0, std::min(m.h, static_cast<int>(offY + y / scale + 0.5f)));
		for (int y = 0; y < h; y++) {
			const int ya = rowFrom[y], yb = std::max(ya + 1, rowFrom[y + 1]);
			uint32_t *out = &scaled[static_cast<size_t>(y) * w];
			for (int x = 0; x < w; x++) {
				const int xa = from[x], xb = std::max(xa + 1, from[x + 1]);
				uint32_t sum[3] = {0, 0, 0}, n = 0;
				for (int sy = ya; sy < yb && sy < m.h; sy++) {
					const uint32_t *row = &m.px[static_cast<size_t>(sy) * m.w];
					for (int sx = xa; sx < xb && sx < m.w; sx++) {
						sum[0] += row[sx] & 255;
						sum[1] += (row[sx] >> 8) & 255;
						sum[2] += (row[sx] >> 16) & 255;
						n++;
					}
				}
				out[x] = n ? (sum[0] / n) | ((sum[1] / n) << 8) | ((sum[2] / n) << 16) : 0;
			}
		}
		return;
	}
	std::vector<int> x0(w), x1(w);
	std::vector<uint32_t> fx(w);
	for (int x = 0; x < w; x++) {
		const float sx = std::max(0.0f, std::min(m.w - 1.0f, offX + (x + 0.5f) / scale - 0.5f));
		x0[x] = static_cast<int>(sx);
		x1[x] = std::min(m.w - 1, x0[x] + 1);
		fx[x] = static_cast<uint32_t>((sx - x0[x]) * 256);
	}
	for (int y = 0; y < h; y++) {
		const float sy = std::max(0.0f, std::min(m.h - 1.0f, offY + (y + 0.5f) / scale - 0.5f));
		const int y0 = static_cast<int>(sy), y1 = std::min(m.h - 1, y0 + 1);
		const uint32_t fy = static_cast<uint32_t>((sy - y0) * 256);
		const uint32_t *r0 = &m.px[static_cast<size_t>(y0) * m.w], *r1 = &m.px[static_cast<size_t>(y1) * m.w];
		uint32_t *out = &scaled[static_cast<size_t>(y) * w];
		for (int x = 0; x < w; x++) {
			const uint32_t a = r0[x0[x]], bb = r0[x1[x]], c = r1[x0[x]], d = r1[x1[x]], wx = fx[x];
			uint32_t px = 0;
			for (int shift = 0; shift < 24; shift += 8) {
				const uint32_t top = ((a >> shift) & 255) * (256 - wx) + ((bb >> shift) & 255) * wx;
				const uint32_t bottom = ((c >> shift) & 255) * (256 - wx) + ((d >> shift) & 255) * wx;
				px |= ((top * (256 - fy) + bottom * fy) >> 16) << shift;
			}
			out[x] = px;
		}
	}
}

HBITMAP NewDot(uint32_t *&bits)
{
	BITMAPINFO bi = {};
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = 1;
	bi.bmiHeader.biHeight = -1;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bi.bmiHeader.biCompression = BI_RGB;
	void *raw = nullptr;
	HBITMAP bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &raw, nullptr, 0);
	if (bmp && !raw) {
		DeleteObject(bmp);
		bmp = nullptr;
	}
	bits = static_cast<uint32_t *>(raw);
	return bmp;
}

struct Isotype {
	Picture pic;
	// 0 not read yet, 1 read, -1 missing.
	int state = 0;
	// Premultiplied for GdiAlphaBlend, one per size in pixels; a screen only asks for a few.
	std::map<std::pair<int, int>, HBITMAP> scaled;
	unsigned theme = 0;
};
Isotype g_isotype;
std::mutex g_isotypeLock;

// Each target pixel is the average of the source pixels it covers, weighted by their alpha.
HBITMAP ScaledIsotype(const Picture &pic, int w, int h)
{
	BITMAPINFO bi = {};
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = w;
	bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bi.bmiHeader.biCompression = BI_RGB;
	void *raw = nullptr;
	HBITMAP bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &raw, nullptr, 0);
	if (!bmp || !raw) {
		if (bmp) DeleteObject(bmp);
		return nullptr;
	}
	uint32_t *dst = static_cast<uint32_t *>(raw);
	for (int y = 0; y < h; y++) {
		const int y0 = y * pic.h / h, y1 = std::max(y0 + 1, (y + 1) * pic.h / h);
		for (int x = 0; x < w; x++) {
			const int x0 = x * pic.w / w, x1 = std::max(x0 + 1, (x + 1) * pic.w / w);
			uint64_t a = 0, r = 0, g = 0, b = 0, count = 0;
			for (int yy = y0; yy < y1 && yy < pic.h; yy++) {
				for (int xx = x0; xx < x1 && xx < pic.w; xx++) {
					const uint32_t px = pic.px[static_cast<size_t>(yy) * pic.w + xx], pa = px >> 24;
					a += pa;
					r += ((px >> 16) & 0xff) * pa;
					g += ((px >> 8) & 0xff) * pa;
					b += (px & 0xff) * pa;
					count++;
				}
			}
			uint32_t out = 0;
			if (count && a) {
				const uint64_t div = count * 255;
				out = static_cast<uint32_t>(a / count) << 24 | static_cast<uint32_t>(r / div) << 16 | static_cast<uint32_t>(g / div) << 8 |
					static_cast<uint32_t>(b / div);
			}
			dst[static_cast<size_t>(y) * w + x] = out;
		}
	}
	return bmp;
}
}

void PaintIsotype(Painter &p, int cx, int cy, int h, int alpha)
{
	std::lock_guard<std::mutex> lock(g_isotypeLock);
	Isotype &iso = g_isotype;
	// A theme with its own isotype is read in its place; a change of theme makes the picture be read again.
	const unsigned theme = theme::Serial();
	if (iso.state && iso.theme != theme) {
		for (auto &kv : iso.scaled) DeleteObject(kv.second);
		iso.scaled.clear();
		iso.state = 0;
	}
	if (!iso.state) {
		iso.theme = theme;
		const std::wstring themed = theme::IsotypeFile();
		const bool fromTheme = !themed.empty() && LoadPicture(themed, iso.pic);
		if (!themed.empty() && !fromTheme) LogW("ui", "theme isotype is unreadable or over 4096 pixels; the brand's is used");
		iso.state = fromTheme || LoadPicture(BrandFile(L"isotype.png"), iso.pic) ? 1 : -1;
		// The brand's isotype takes the theme's accent; a theme's own isotype is shown as it is.
		uint32_t accent = 0;
		if (iso.state > 0 && !fromTheme && theme::Accent(accent)) TintBrandArt(iso.pic, accent);
		if (iso.state < 0) LogW("ui", "brand/isotype.png is missing or unreadable; the missing pictures stay plain");
	}
	if (iso.state < 0 || h <= 0 || iso.pic.h <= 0) return;
	const int w = std::max(1, h * iso.pic.w / iso.pic.h);
	const RECT r = p.R(cx - w / 2, cy - h / 2, w, h);
	const int pw = r.right - r.left, ph = r.bottom - r.top;
	if (pw <= 0 || ph <= 0) return;
	HBITMAP &bmp = iso.scaled[{pw, ph}];
	if (!bmp) bmp = ScaledIsotype(iso.pic, pw, ph);
	if (!bmp) return;
	HDC mem = CreateCompatibleDC(p.dc);
	HGDIOBJ old = SelectObject(mem, bmp);
	BLENDFUNCTION blend = {AC_SRC_OVER, 0, static_cast<BYTE>(std::max(0, std::min(255, alpha))), AC_SRC_ALPHA};
	GdiAlphaBlend(p.dc, r.left, r.top, pw, ph, mem, 0, 0, pw, ph, blend);
	SelectObject(mem, old);
	DeleteDC(mem);
}

// The theme's backdrop file and its stamp. Looked at only when theme::Serial changed (a stat per frame is not needed).
const BackdropKey &CurrentBackdropKey()
{
	Backdrop &b = g_backdrop;
	const unsigned serial = theme::Serial();
	if (b.haveKey && b.serial == serial) return b.key;
	b.serial = serial;
	b.haveKey = true;
	b.key = BackdropKey();
	b.key.file = theme::BackdropFile();
	WIN32_FILE_ATTRIBUTE_DATA info = {};
	if (!b.key.file.empty() && GetFileAttributesExW(b.key.file.c_str(), GetFileExInfoStandard, &info)) {
		b.key.mtime = (static_cast<uint64_t>(info.ftLastWriteTime.dwHighDateTime) << 32) | info.ftLastWriteTime.dwLowDateTime;
		b.key.size = (static_cast<uint64_t>(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
	}
	return b.key;
}

// The picture for the theme in use, scaled to w x h; null when it is flat. Read once per theme file (a theme applied again with the same file keeps it).
// The read is on the render thread, before the frame is painted: no frame is ever painted half-way, and the previous picture stays until the new one is in.
const std::vector<uint32_t> *PrepareBackdrop(int w, int h)
{
	Backdrop &b = g_backdrop;
	const BackdropKey &key = CurrentBackdropKey();
	Picture next;
	bool decided = false;
	const BackdropSource source = b.choice.Resolve(key, [&] {
		const bool ok = LoadPicture(key.file, next);
		if (!ok) LogW("ui", "theme backdrop is unreadable or over 4096 pixels; the brand's is used");
		return ok;
	}, [&] {
		const bool ok = LoadPicture(BrandFile(L"backdrop-map.jpg"), next);
		if (!ok) LogW("ui", "screen backdrop: brand/backdrop-map.jpg is missing or unreadable; the full screens keep their flat background");
		return ok;
	}, decided);
	if (decided) {
		b.map = source == BackdropSource::kFlat ? Picture() : std::move(next);
		b.scaled.Clear();
		b.generation++;
		if (source != BackdropSource::kFlat) LogI("ui", "screen backdrop %dx%d", b.map.w, b.map.h);
	}
	if (source == BackdropSource::kFlat || w <= 0 || h <= 0) return nullptr;
	std::vector<uint32_t> *px = b.scaled.Find(w, h);
	if (!px) {
		px = &b.scaled.Add(w, h);
		ScaleBackdrop(b.map, w, h, *px);
	}
	return px;
}

void NoteBackdropSource(const char *screen, BackdropSource source)
{
	if (g_backdrop.report.Changed(screen, source)) LogD("ui", "backdrop source=%s screen=%s", BackdropSourceName(source), screen);
}

bool PaintBackdrop(Canvas &canvas, const char *screen)
{
	if (!canvas.bits) return false;
	const std::vector<uint32_t> *px = PrepareBackdrop(canvas.w, canvas.h);
	NoteBackdropSource(screen, px ? g_backdrop.choice.Source() : BackdropSource::kFlat);
	if (!px) return false;
	GdiFlush();
	std::copy(px->begin(), px->end(), canvas.bits);
	return true;
}

const std::vector<uint32_t> *ThemeBackdropPixels(int w, int h)
{
	// A theme with no backdrop leaves the game's picture: the brand's is not read for it.
	const std::vector<uint32_t> *px = CurrentBackdropKey().file.empty() ? nullptr : PrepareBackdrop(w, h);
	if (px && g_backdrop.choice.Source() != BackdropSource::kTheme) px = nullptr;
	NoteBackdropSource("main menu", px ? BackdropSource::kTheme : BackdropSource::kGame);
	return px;
}

bool ThemeBackdropSize(int &w, int &h)
{
	const Backdrop &b = g_backdrop;
	if (b.choice.Source() != BackdropSource::kTheme || b.map.w <= 0 || b.map.h <= 0) return false;
	w = b.map.w;
	h = b.map.h;
	return true;
}

// The header (title, tabs, caption line) is text straight on the backdrop, not on a card: over a theme's picture, which may be light, it stands on the
// scrim (ui/scrim.h) from the top of the screen to the bottom of the caption line, fading out below, as strong at each column as the picture there needs
// for the text to read (none where it is dark). The brand's own backdrop is dark and gets none. The shaded rows are made once for the picture and the
// size (from the scaled picture already in memory) and a frame copies them over the canvas, which is less work than shading them again.
static void ScrimHeader(Canvas &c, const ScreenView &view)
{
	const ScreenLayout l = ScreenLayoutFor(view.w, view.h);
	const int solid = static_cast<int>((l.infoY + l.infoH) * view.s + 0.5f), fade = static_cast<int>(kScrimFadeHeader * view.s + 0.5f);
	const int rows = std::min(c.h, solid + fade);
	const std::vector<uint32_t> *map = PrepareBackdrop(c.w, c.h);
	if (!map || rows <= 0 || map->size() != static_cast<size_t>(c.w) * c.h) return;
	Backdrop::Band &b = g_backdrop.band;
	const uint32_t shade = PixelOf(pal::bg);
	if (b.w != c.w || b.h != c.h || b.solid != solid || b.fade != fade || b.generation != g_backdrop.generation || b.shade != shade) {
		b.px.assign(map->begin(), map->begin() + static_cast<size_t>(rows) * c.w);
		std::vector<int> needs = ScrimNeeds(map->data(), c.w, 0, 0, c.w, std::min(c.h, solid), ScrimScaled(kScrimCell, view.s), shade);
		ScrimSmooth(needs, ScrimScaled(kScrimSmooth, view.s));
		ScrimShadeBand(b.px.data(), c.w, c.w, rows, needs, solid, fade, shade);
		b.w = c.w;
		b.h = c.h;
		b.solid = solid;
		b.fade = fade;
		b.generation = g_backdrop.generation;
		b.shade = shade;
	}
	GdiFlush();
	std::copy(b.px.begin(), b.px.end(), c.bits);
}

bool BeginFullScreen(PanelRender &r, const ScreenView &view, const char *screen)
{
	if (!r.Begin(view.w, view.h, 0, false, view.s)) return false;
	if (!PaintBackdrop(r.canvas, screen)) r.p.Fill(0, 0, view.w, view.h, pal::bg);
	else if (g_backdrop.choice.Source() == BackdropSource::kTheme) ScrimHeader(r.canvas, view);
	return true;
}

void PaintGlassCard(Painter &p, int x, int y, int w, int h)
{
	static uint32_t *bits = nullptr;
	static HBITMAP dot = NewDot(bits);
	if (!dot) {
		PaintCard(p, x, y, w, h);
		return;
	}
	const RECT r = p.R(x, y, w, h);
	GdiFlush();
	*bits = PixelOf(pal::panel);
	HDC mem = CreateCompatibleDC(p.dc);
	HGDIOBJ old = SelectObject(mem, dot);
	// The panel at 88 %, so the engraved map shows faintly through the cards.
	BLENDFUNCTION blend = {AC_SRC_OVER, 0, 224, 0};
	GdiAlphaBlend(p.dc, r.left, r.top, r.right - r.left, r.bottom - r.top, mem, 0, 0, 1, 1, blend);
	SelectObject(mem, old);
	DeleteDC(mem);
	p.Frame(x, y, w, h, pal::hairline);
}

void PaintSkeleton(Painter &p, int x, int y, int w, int h)
{
	p.Fill(x, y, w, h, pal::raised);
	const int bandW = 420, period = 1500, span = 1920 + bandW;
	const int center = -bandW / 2 + static_cast<int>(static_cast<int64_t>(GetTickCount() % period) * span / period);
	const struct {
		int half;
		COLORREF c;
	} layers[] = {{bandW / 2, RGB(0x21, 0x1d, 0x1a)}, {bandW / 3, RGB(0x26, 0x22, 0x1f)}, {bandW / 6, RGB(0x2b, 0x27, 0x23)}};
	for (const auto &layer : layers) {
		const int x0 = std::max(x, center - layer.half), x1 = std::min(x + w, center + layer.half);
		if (x1 > x0) p.Fill(x0, y, x1 - x0, h, layer.c);
	}
}

void PaintSkeletonRows(Painter &p, int x, int y, int w, int rowH, int rows, const std::vector<std::pair<int, int>> &columns)
{
	for (int r = 0; r < rows; r++) {
		const int ry = y + r * rowH;
		if (r > 0) p.Fill(x, ry, w, 1, pal::hairline);
		for (size_t c = 0; c < columns.size(); c++) {
			// Each row a little shorter or longer than the one above, so the rows do not read as one block.
			const int room = columns[c].second - 16;
			const int barW = std::max(16, room * (60 + ((r * 7 + static_cast<int>(c) * 13) % 4) * 10) / 100);
			PaintSkeleton(p, columns[c].first, ry + (rowH - 12) / 2, std::min(room, barW), 12);
		}
	}
}

void UseScreenFonts(Painter &p)
{
	p.fonts[0] = BrandFont(BrandFace::Body, 17, p.s);
	p.fonts[1] = BrandFont(BrandFace::BodyBold, 17, p.s);
	p.fonts[2] = BrandFont(BrandFace::Display, 30, p.s);
	p.fonts[3] = BrandFont(BrandFace::Ui, 15, p.s);
	p.fonts[4] = BrandFont(BrandFace::UiStrong, 13, p.s);
	p.fonts[5] = BrandFont(BrandFace::Display, 72, p.s);
}

void UseSharedFonts(Painter &p)
{
	std::copy(std::begin(g_fonts), std::end(g_fonts), std::begin(p.fonts));
}

void PaintBackArrow(Painter &p, int x, int cy, COLORREF ink)
{
	const int size = 14;
	PaintOrnament(p, kOrnamentBack, x, cy - size / 2, size, size, ink);
}

int GhostButtonWidth(Painter &p, const std::string &label, bool arrow)
{
	p.Font(4);
	return p.CapsWidth(label, 2) + 48 + (arrow ? kBackArrowW : 0);
}

void PaintGhostButton(Painter &p, int x, int y, int w, int h, const std::string &label, int action, bool arrow, bool enabled, int mx, int my, int arg)
{
	const bool hot = enabled && p.Hover(x, y, w, h, mx, my);
	const bool down = enabled && p.pressAction == action && p.pressArg == arg;
	p.Well(x, y, w, h, hot || down);
	const COLORREF ink = !enabled ? pal::disabled : hot || down ? pal::text : pal::textDim;
	p.Font(4);
	// A long label in a narrow button closes its letter spacing, and is shortened only if it still doesn't fit.
	const int room = w - 20 - (arrow ? kBackArrowW : 0);
	const int spacing = p.CapsWidth(label, 2) <= room ? 2 : 1;
	const int textW = std::min(p.CapsWidth(label, spacing), room);
	int tx = x + (w - textW - (arrow ? kBackArrowW : 0)) / 2;
	if (arrow) {
		PaintBackArrow(p, tx, y + h / 2, ink);
		tx += kBackArrowW;
	}
	p.TextCaps(tx, y, textW + 2, h, label, ink, DT_LEFT | DT_VCENTER | DT_SINGLELINE, spacing);
	if (enabled) p.AddHit(x, y, w, h, action, arg);
}

int PaintHeaderActions(Painter &p, const ScreenLayout &l, const std::vector<GhostButton> &buttons, int mx, int my)
{
	int left = l.w - l.margin + 12;
	for (auto it = buttons.rbegin(); it != buttons.rend(); ++it) {
		const int w = GhostButtonWidth(p, it->label, it->arrow);
		left -= 12 + w;
		PaintGhostButton(p, left, l.margin, w, kHeaderButtonH, it->label, it->action, it->arrow, it->enabled, mx, my);
	}
	return std::min(left, l.w - l.margin);
}

int PaintScreenTitle(Painter &p, const ScreenLayout &l, const std::string &title, const std::vector<TabSpec> &tabs, int right, int mx, int my)
{
	const int m = l.margin, tabH = 52, room = right - 32 - m;
	p.Font(2);
	int labelW = 0;
	for (const TabSpec &t : tabs) labelW = std::max(labelW, p.CapsWidth(t.label, 2));
	const int count = static_cast<int>(tabs.size());
	int tabPad = 44, tabGap = 48;
	auto tabsWidth = [&] { return count ? count * (labelW + tabPad) + (count - 1) * 6 + tabGap : 0; };
	int titleSize = l.titleSize;
	SelectObject(p.dc, BrandFont(BrandFace::Display, titleSize, p.s));
	int titleNeed = p.CapsWidth(title, 1) + 4;
	// On a narrow screen the tabs close up first, then the title gets smaller, and only then is it shortened.
	if (titleNeed + tabsWidth() > room) {
		tabPad = 24;
		tabGap = 28;
	}
	while (titleNeed + tabsWidth() > room && titleSize > l.titleSize * 3 / 4) {
		titleSize -= 4;
		SelectObject(p.dc, BrandFont(BrandFace::Display, titleSize, p.s));
		titleNeed = p.CapsWidth(title, 1) + 4;
	}
	int tabW = labelW + tabPad;
	// Still too many: the tabs share what is left after the shortest title, and their labels end in an ellipsis.
	if (count && std::min(160, titleNeed) + tabsWidth() > room) {
		tabW = std::max(48, (room - std::min(160, titleNeed) - tabGap - (count - 1) * 6) / count);
		labelW = tabW - tabPad;
	}
	const int tabsW = tabsWidth();
	const int titleMax = std::max(std::min(160, titleNeed), room - tabsW);
	const int titleW = std::min(titleMax, titleNeed);
	p.TextCaps(m, l.titleY, titleW, l.titleH, title, pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 1);
	if (count) PaintTabs(p, m + titleW + tabGap, l.titleY + l.titleH - tabH - 4, tabs, mx, my, tabW, tabH, 2);
	return m + titleW + tabsW;
}

void PaintScreenInfo(Painter &p, const ScreenLayout &l, const std::string &text, COLORREF color)
{
	p.Font(0);
	p.Text(l.margin, l.infoY, l.w - 2 * l.margin, l.infoH, text, color, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}

bool BeginWindow(PanelRender &r, int designW, int designH, int margin, float forceScale)
{
	if (!r.Begin(designW, designH, margin, true, forceScale)) return false;
	// Without what lies under it, the glass would blend over the window's previous frame and keep its ghost.
	const Canvas &c = r.canvas;
	const uint32_t outside = PixelOf(pal::bg);
	GdiFlush();
	for (int y = 0; y < c.h; y++) {
		uint32_t *row = c.bits + static_cast<size_t>(y) * c.w;
		const int sy = r.oy + y;
		if (sy < 0 || sy >= r.h) {
			std::fill(row, row + c.w, outside);
			continue;
		}
		const uint32_t *src = r.buf + static_cast<size_t>(sy) * r.w;
		for (int x = 0; x < c.w; x++) {
			const int sx = r.ox + x;
			row[x] = sx >= 0 && sx < r.w ? src[sx] : outside;
		}
	}
	return true;
}

void PaintWindowCard(Painter &p, int w, int h)
{
	// Solid, not glass: under a window there is usually the game's own dialog it replaces, whose buttons would show through.
	p.Fill(0, 0, w, h, pal::panel);
	p.Frame(0, 0, w, h, pal::hairline);
}

int PaintWindowTitle(Painter &p, int x, int y, int w, int h, const std::string &title, int size, int letterSpacing)
{
	SelectObject(p.dc, BrandFont(BrandFace::Display, size, p.s));
	const int titleW = std::min(w, p.CapsWidth(title, letterSpacing) + 4);
	p.TextCaps(x, y, titleW, h, title, pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, letterSpacing);
	return titleW;
}

int PaintWindowHeading(Painter &p, int w, const std::string &title, const std::string &caption, const std::vector<TabSpec> &tabs, int right, int mx,
	int my, int height, int letterSpacing)
{
	constexpr int m = 24, tabGap = 32, tabH = 34, captionH = 20, ruleGap = 4;
	if (right <= 0) right = w - m;
	const int titleSize = height >= 76 ? 44 : 38, titleH = titleSize + 4;
	const int titleY = caption.empty() ? (height - ruleGap - titleH) / 2 : std::max(4, height - ruleGap - 4 - captionH - titleH);
	p.Font(1);
	int tabW = 0;
	for (const TabSpec &t : tabs) tabW = std::max(tabW, p.CapsWidth(t.label, 1) + 32);
	const int count = static_cast<int>(tabs.size()), tabsW = count ? count * tabW + (count - 1) * 6 + tabGap : 0;
	const int titleW = PaintWindowTitle(p, m, titleY, std::max(120, right - m - tabsW), titleH, title, titleSize, letterSpacing);
	if (count) PaintTabs(p, m + titleW + tabGap, titleY + titleH - tabH, tabs, mx, my, tabW, tabH, 1);
	if (!caption.empty()) {
		p.Font(0);
		p.Text(m, titleY + titleH, right - m, captionH, caption, pal::caption, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	}
	p.Fill(m, height - ruleGap, w - 2 * m, 1, pal::hairline);
	return height;
}

void PaintSectionLabel(Painter &p, int x, int y, int w, int h, const std::string &text)
{
	p.Font(4);
	p.TextCaps(x, y, w, h, text, pal::redText, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 2);
}

}
