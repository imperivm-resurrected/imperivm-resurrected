// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <emmintrin.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "app/frametexture.h"
#include "hooks/hookcount.h"
#include "core/config.h"
#include "core/framefreeze.h"
#include "core/framepace.h"
#include "core/frametiles.h"
#include "core/gpuhealth.h"
#include "core/imagefit.h"
#include "game/controls.h"
#include "ui/controlsui.h"
#include "core/guard.h"
#include "core/log.h"
#include "core/perfstats.h"
#include "core/sysinfo.h"
#include "hooks/displaymode.h"
#include "game/allycolors.h"
#include "game/autosave.h"
#include "game/bigmap.h"
#include "game/formdir.h"
#include "game/gamemenu.h"
#include "ui/modui.h"
#include "ui/theme.h"
#include "ui/conquestui.h"
#include "ui/mpui.h"
#include "ui/diplomacyui.h"
#include "ui/gamemenuui.h"
#include "ui/gamepage.h"
#include "ui/leaguedropui.h"
#include "ui/leaguesearchui.h"
#include "ui/mainmenuui.h"
#include "ui/optionsui.h"
#include "ui/profileui.h"
#include "ui/battlesui.h"
#include "ui/creditsui.h"
#include "ui/chatui.h"
#include "ui/helpui.h"
#include "ui/objectivesui.h"
#include "net/leagueclient.h"
#include "net/netdrop.h"
#include "net/rejoin.h"
#include "net/spectator.h"
#include "ui/savesui.h"
#include "ui/scoreboardui.h"
#include "ui/spectatorpov.h"
#include "ui/uikit.h"
#include "hooks/media.h"
#include "app/overlay.h"
#include "game/cheats.h"
#include "game/loadcurtain.h"
#include "game/mapfog.h"
#include "game/worldcam.h"
#include "game/worldhooks.h"
#include "game/worldzoom.h"
#include "game/zoomheroes.h"
#include "game/zoomview.h"
#include "app/render.h"
#include "ui/optionpreview.h"
#include "app/shaders.h"
#include "app/worldgpu.h"
#include "core/keypixel.h"
#include "hooks/tweaks.h"

void LogOverlayStatus(const char *when)
{
	HMODULE ov = GetModuleHandleW(L"GameOverlayRenderer.dll");
	LogI("steam", "overlay: (%s) %s", when, ov ? "loaded" : "NOT loaded");
}

namespace {

typedef int(WINAPI *SetDIBitsToDevice_t)(HDC, int, int, DWORD, DWORD, int, int, UINT, UINT,
	const VOID *, const BITMAPINFO *, UINT);
SetDIBitsToDevice_t g_origSetDIBitsToDevice = nullptr;

std::mutex g_frameLock;
// What the mod draws on the big map (game/zoomview.h, game/zoomheroes.h), taken with g_frame.
struct BigMapMarks {
	std::vector<ZoomHeroMark> heroes;
	std::vector<ZoomRoute> routes;
	std::vector<ZoomMapTimer> timers;
	std::vector<RouteDot> dots;
	bool Any() const { return !heroes.empty() || !routes.empty() || !timers.empty() || !dots.empty(); }
};
BigMapMarks g_frameBigMap;
SpectatorPovPicture g_framePov;
void *g_frameCoveredStats = nullptr;
std::vector<uint32_t> g_frame;
int g_frameW = 0, g_frameH = 0;
bool g_frameDirty = false;

// Native UI repaints may arrive in several blits. The scoreboard is safe to blend over once all the old labels have been erased.
struct StatisticsRepaint {
	void *dialog = nullptr;
	int frameW = 0, frameH = 0;
	HRGN pending = nullptr;

	~StatisticsRepaint() { if (pending) DeleteObject(pending); }

	void *Observe(const StatisticsPaintArea &native, const RECT &blit, int w, int h)
	{
		if (dialog != native.dialog || frameW != w || frameH != h) {
			if (pending) DeleteObject(pending);
			pending = nullptr;
			dialog = native.dialog;
			frameW = w;
			frameH = h;
			const RECT screen = {0, 0, w, h}, window = {native.left, native.top, native.right, native.bottom};
			RECT visible = {};
			if (dialog && IntersectRect(&visible, &screen, &window)) pending = CreateRectRgnIndirect(&visible);
		}
		if (pending && RectInRegion(pending, &blit)) {
			HRGN painted = CreateRectRgnIndirect(&blit);
			const int remains = painted ? CombineRgn(pending, pending, painted, RGN_DIFF) : ERROR;
			if (painted) DeleteObject(painted);
			if (remains == NULLREGION || remains == ERROR) {
				DeleteObject(pending);
				pending = nullptr;
			}
		}
		return pending ? nullptr : dialog;
	}
} g_statsRepaint;
// The part of g_frame written since the render thread last brought g_clean up to date, so the copy made under g_frameLock is only that.
FrameTiles g_frameChanged;
// The render thread's copy of g_frame: synced under the lock, then copied to the image to draw on outside it.
std::vector<uint32_t> g_clean;
void *g_cleanCoveredStats = nullptr;
int g_cleanW = 0, g_cleanH = 0;
// The render thread's, of the image it draws on: the tiles of g_clean it does not have yet, those something was painted over (which go
// back to g_clean's before the next), and those the card does not have yet.
FrameTiles g_changed, g_painted, g_upload;

// With g_frameLock held.
void SyncCleanLocked()
{
	g_cleanCoveredStats = g_frameCoveredStats;
	g_changed.Fit(g_frameW, g_frameH);
	if (g_cleanW != g_frameW || g_cleanH != g_frameH || g_clean.size() != g_frame.size()) {
		g_clean = g_frame;
		g_cleanW = g_frameW;
		g_cleanH = g_frameH;
		g_changed.AddAll();
	}
	else {
		// The game draws again much that stays the same: the key over the whole view, its interface.
		CopyChangedTiles(g_clean, g_frame, g_frameChanged, g_changed);
	}
	g_frameChanged.Clear();
}

HWND g_hwnd = nullptr;
HANDLE g_wake = nullptr;
std::atomic<bool> g_threadStarted{false};
std::atomic<bool> g_running{true};
std::atomic<bool> g_failed{false};

uint32_t Expand(uint32_t v, uint32_t mask)
{
	if (!mask) {
		return 0;
	}
	unsigned long shift = 0;
	_BitScanForward(&shift, mask);
	uint32_t m = mask >> shift;
	int bits = 0;
	while (m & 1) {
		bits++;
		m >>= 1;
	}
	uint32_t c = (v & mask) >> shift;
	if (bits >= 8) {
		return c >> (bits - 8);
	}
	const uint32_t max = (1u << bits) - 1;
	return (c * 255 + max / 2) / max;
}

uint32_t g_lut[65536];

uint32_t LowestOf(uint32_t mask)
{
	return mask & (~mask + 1);
}
uint32_t g_lutMasks[3] = {0, 0, 0};
uint16_t g_lutKey = 0;

// A row of the game's picture. Over the map nearly all of it is the key, eight pixels at a time.
void ToFrame(const uint16_t *src, uint32_t *dst, int count)
{
	int x = 0;
	const __m128i key = _mm_set1_epi16(static_cast<short>(g_lutKey)), none = _mm_setzero_si128();
	for (; x + 8 <= count; x += 8) {
		if (_mm_movemask_epi8(_mm_cmpeq_epi16(_mm_loadu_si128(reinterpret_cast<const __m128i *>(src + x)), key)) == 0xffff) {
			_mm_storeu_si128(reinterpret_cast<__m128i *>(dst + x), none);
			_mm_storeu_si128(reinterpret_cast<__m128i *>(dst + x + 4), none);
			continue;
		}
		for (int i = x; i < x + 8; i++) dst[i] = g_lut[src[i]];
	}
	for (; x < count; x++) dst[x] = g_lut[src[x]];
}

void BuildLut(uint32_t r, uint32_t g, uint32_t b)
{
	if (g_lutMasks[0] == r && g_lutMasks[1] == g && g_lutMasks[2] == b) {
		return;
	}
	for (uint32_t p = 0; p < 65536; p++) {
		g_lut[p] = 0xff000000u | (Expand(p, r) << 16) | (Expand(p, g) << 8) | Expand(p, b);
	}
	// The key colour of the continuous zoom (game/worldhooks.h), the darkest grey but black in these masks: transparent, so the world drawn
	// under the game's picture shows there. Drawn alone it is black.
	// It carries the bit the masks leave unused (the top one of the game's 555), which no pixel the game draws has: a dark pixel of the
	// interface is never taken for it.
	const uint16_t key = static_cast<uint16_t>(LowestOf(r) | LowestOf(g) | LowestOf(b) | (~(r | g | b) & 0xffff));
	g_lut[key] = 0;
	// Where the game darkens its picture over the key (the ground of a tooltip, game/worldhooks.cpp): a shade over the world.
	// What it draws see-through there (the scroll of a new notice) goes with its colour and its opacity (core/keypixel.h).
	if (key & kWorldKeyShade) {
		for (uint32_t p = kWorldKeyShade; p < 65536; p++) {
			if (p != key) g_lut[p] = KeyPixelArgb(static_cast<uint16_t>(p));
		}
	}
	g_lutKey = key;
	WorldSilenceSetKey(key);
	g_lutMasks[0] = r;
	g_lutMasks[1] = g;
	g_lutMasks[2] = b;
	LogD("render", "color format R=%04x G=%04x B=%04x", r, g, b);
}

// Returns the part of g_frame it wrote.
RECT BlitToFrame(const BITMAPINFO *bmi, const void *bits, int xDst, int yDst, int w, int h,
	int xSrc, int ySrc)
{
	const BITMAPINFOHEADER &hdr = bmi->bmiHeader;
	const int dibW = hdr.biWidth;
	const int dibH = hdr.biHeight < 0 ? -hdr.biHeight : hdr.biHeight;
	const bool topDown = hdr.biHeight < 0;
	const int stride = ((dibW * 16 + 31) / 32) * 4;

	uint32_t rMask = 0x7c00, gMask = 0x03e0, bMask = 0x001f;
	if (hdr.biCompression == BI_BITFIELDS) {
		const DWORD *masks = reinterpret_cast<const DWORD *>(bmi->bmiColors);
		rMask = masks[0];
		gMask = masks[1];
		bMask = masks[2];
	}
	BuildLut(rMask, gMask, bMask);

	const int topRow = dibH - ySrc - h;
	// The rows and columns where both the frame and the DIB have the pixel, worked out once instead of for each one.
	const int y0 = (std::max)({0, -yDst, -topRow}), y1 = (std::min)({h, g_frameH - yDst, dibH - topRow});
	const int x0 = (std::max)({0, -xDst, -xSrc}), x1 = (std::min)({w, g_frameW - xDst, dibW - xSrc});
	if (y0 >= y1 || x0 >= x1) return RECT{};
	for (int y = y0; y < y1; y++) {
		const int sy = topRow + y;
		const int memRow = topDown ? sy : (dibH - 1 - sy);
		const uint16_t *src = reinterpret_cast<const uint16_t *>(
			static_cast<const uint8_t *>(bits) + static_cast<size_t>(memRow) * stride);
		uint32_t *dst = &g_frame[static_cast<size_t>(yDst + y) * g_frameW];
		ToFrame(src + xSrc + x0, dst + xDst + x0, x1 - x0);
	}
	return RECT{xDst + x0, yDst + y0, xDst + x1, yDst + y1};
}

const char *FeatureLevelName(D3D_FEATURE_LEVEL level)
{
	switch (level) {
	case D3D_FEATURE_LEVEL_11_1: return "11_1";
	case D3D_FEATURE_LEVEL_11_0: return "11_0";
	case D3D_FEATURE_LEVEL_10_1: return "10_1";
	case D3D_FEATURE_LEVEL_10_0: return "10_0";
	default: return "older";
	}
}

void LogGpu(ID3D11Device *dev, D3D_FEATURE_LEVEL level)
{
	IDXGIDevice *dxgi = nullptr;
	IDXGIAdapter *adapter = nullptr;
	if (SUCCEEDED(dev->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void **>(&dxgi))) && SUCCEEDED(dxgi->GetAdapter(&adapter))) {
		DXGI_ADAPTER_DESC d = {};
		adapter->GetDesc(&d);
		char name[256] = {};
		WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, name, sizeof(name), nullptr, nullptr);
		LARGE_INTEGER umd = {};
		char driver[48] = "unknown";
		if (SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &umd))) {
			sprintf_s(driver, "%u.%u.%u.%u", HIWORD(umd.HighPart), LOWORD(umd.HighPart), HIWORD(umd.LowPart), LOWORD(umd.LowPart));
		}
		LogI("render", "GPU: %s, %u MB of video memory, driver %s, vendor %04x, feature level %s", name, static_cast<unsigned>(d.DedicatedVideoMemory >> 20), driver, d.VendorId, FeatureLevelName(level));
	}
	if (adapter) adapter->Release();
	if (dxgi) dxgi->Release();
}

// The FPS limit only spaces out the images this thread shows; the game runs and draws at its own pace.
void WaitTicks(int64_t ticks, int64_t freq, HANDLE timer)
{
	if (ticks <= 0) return;
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	const int64_t end = now.QuadPart + ticks;
	LARGE_INTEGER due;
	due.QuadPart = -(ticks * 10000000 / freq);
	if (timer && due.QuadPart < 0 && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer, 100);
	else if (ticks * 1000 / freq > 1) Sleep(static_cast<DWORD>(ticks * 1000 / freq - 1));
	while (QueryPerformanceCounter(&now) && now.QuadPart < end) Sleep(0);
}

template <class T> void SafeRelease(T *&p)
{
	if (p) {
		p->Release();
		p = nullptr;
	}
}

struct Gpu {
	ID3D11Device *dev = nullptr;
	ID3D11DeviceContext *ctx = nullptr;
	IDXGISwapChain *swap = nullptr;
	ID3D11RenderTargetView *rtv = nullptr;
	ID3D11Texture2D *tex = nullptr;
	ID3D11ShaderResourceView *srv = nullptr;
	ID3D11VertexShader *vs = nullptr;
	ID3D11PixelShader *ps = nullptr;
	ID3D11SamplerState *sampler = nullptr;
	ID3D11Buffer *cb = nullptr;
	int texW = 0, texH = 0, bbW = 0, bbH = 0;
	D3D_FEATURE_LEVEL featureLevel = D3D_FEATURE_LEVEL_10_0;
	bool wholeImage = false;
};

// All there is of it: a new one can be made, or the window is left to GDI.
void ReleaseGpu(Gpu &g)
{
	if (g.ctx) {
		// What is bound outlives its last reference.
		g.ctx->ClearState();
		g.ctx->Flush();
	}
	SafeRelease(g.srv);
	SafeRelease(g.tex);
	SafeRelease(g.rtv);
	SafeRelease(g.cb);
	SafeRelease(g.sampler);
	SafeRelease(g.ps);
	SafeRelease(g.vs);
	SafeRelease(g.ctx);
	SafeRelease(g.swap);
	SafeRelease(g.dev);
	g = Gpu();
}

bool CreateGpu(Gpu &g)
{
	RECT rc;
	DisplayRealClientRect(g_hwnd, &rc);
	g.bbW = rc.right - rc.left;
	g.bbH = rc.bottom - rc.top;

	DXGI_SWAP_CHAIN_DESC sd = {};
	sd.BufferCount = 1;
	sd.BufferDesc.Width = g.bbW;
	sd.BufferDesc.Height = g.bbH;
	sd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	sd.OutputWindow = g_hwnd;
	sd.SampleDesc.Count = 1;
	sd.Windowed = TRUE;
	sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

	// The shaders are 4_0: without this list a 9_x device was taken and they failed with a black screen. Such a card falls back to GDI.
	static const D3D_FEATURE_LEVEL kLevels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
	D3D_FEATURE_LEVEL featureLevel = D3D_FEATURE_LEVEL_10_0;
	HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, kLevels, ARRAYSIZE(kLevels),
		D3D11_SDK_VERSION, &sd, &g.swap, &g.dev, &featureLevel, &g.ctx);
	if (FAILED(hr)) {
		LogE("render", "D3D11CreateDeviceAndSwapChain failed (0x%08x)", static_cast<unsigned>(hr));
		ReleaseGpu(g);
		return false;
	}
	g.featureLevel = featureLevel;
	g.wholeImage = FrameTextureGoesWhole(g.dev);
	IDXGIFactory *factory = nullptr;
	if (SUCCEEDED(g.swap->GetParent(__uuidof(IDXGIFactory), reinterpret_cast<void **>(&factory)))) {
		factory->MakeWindowAssociation(g_hwnd, DXGI_MWA_NO_WINDOW_CHANGES | DXGI_MWA_NO_ALT_ENTER);
		factory->Release();
	}

	const ShaderCode vs = VertexShader(Shader::kScreen), ps = PixelShader(Shader::kScreen);
	HRESULT vsHr = g.dev->CreateVertexShader(vs.data, vs.size, nullptr, &g.vs);
	HRESULT psHr = g.dev->CreatePixelShader(ps.data, ps.size, nullptr, &g.ps);

	D3D11_SAMPLER_DESC smp = {};
	smp.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	smp.AddressU = smp.AddressV = smp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	HRESULT smpHr = g.dev->CreateSamplerState(&smp, &g.sampler);

	D3D11_BUFFER_DESC cbd = {};
	cbd.ByteWidth = 32;
	cbd.Usage = D3D11_USAGE_DYNAMIC;
	cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	HRESULT cbHr = g.dev->CreateBuffer(&cbd, nullptr, &g.cb);
	if (FAILED(vsHr) || FAILED(psHr) || FAILED(smpHr) || FAILED(cbHr)) {
		LogE("render", "the shaders or states could not be made (0x%08x 0x%08x 0x%08x 0x%08x)", static_cast<unsigned>(vsHr),
			static_cast<unsigned>(psHr), static_cast<unsigned>(smpHr), static_cast<unsigned>(cbHr));
		ReleaseGpu(g);
		return false;
	}

	LogI("render", "Direct3D 11 ready (backbuffer %dx%d)", g.bbW, g.bbH);
	LogGpu(g.dev, featureLevel);
	if (g.wholeImage) LogI("render", "the game's picture goes to the card whole each time (Intel)");
	LogOverlayStatus("at Direct3D creation");
	return true;
}

void FitBackBuffer(Gpu &g)
{
	RECT rc;
	DisplayRealClientRect(g_hwnd, &rc);
	const int cw = rc.right - rc.left, ch = rc.bottom - rc.top;
	if (cw <= 0 || ch <= 0 || (cw == g.bbW && ch == g.bbH && g.rtv)) return;
	SafeRelease(g.rtv);
	if (cw != g.bbW || ch != g.bbH) {
		// DXGI refuses the resize while a view of the back buffer is still bound to the context.
		g.ctx->OMSetRenderTargets(0, nullptr, nullptr);
		const HRESULT hr = g.swap->ResizeBuffers(1, cw, ch, DXGI_FORMAT_B8G8R8A8_UNORM, 0);
		if (SUCCEEDED(hr)) {
			g.bbW = cw;
			g.bbH = ch;
		}
		else {
			// The old buffer stays and Windows stretches it to the window; the next pass tries again.
			static bool logged = false;
			if (!logged) LogW("render", "the back buffer could not be resized to %dx%d (0x%08x)", cw, ch, static_cast<unsigned>(hr));
			logged = true;
		}
	}
	ID3D11Texture2D *back = nullptr;
	if (SUCCEEDED(g.swap->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void **>(&back))) && back) {
		g.dev->CreateRenderTargetView(back, nullptr, &g.rtv);
	}
	SafeRelease(back);
}

void FitTexture(Gpu &g, int fw, int fh)
{
	g_upload.Fit(fw, fh);
	if (fw == g.texW && fh == g.texH && g.tex) return;
	g_upload.AddAll();
	SafeRelease(g.srv);
	SafeRelease(g.tex);
	if (!MakeFrameTexture(g.dev, fw, fh, g.wholeImage, g.tex, g.srv)) return;
	g.texW = fw;
	g.texH = fh;
}

void UploadImage(Gpu &g, const std::vector<uint32_t> &image, int fw, int fh)
{
	if (g.tex && UploadFrameTexture(g.ctx, g.tex, g.wholeImage, image, fw, fh, g_upload)) g_upload.Clear();
}

// The cursor is mapped with the same scale and margins (displaymode.cpp), so the two must not differ.
bool PlaceImage(Gpu &g, int fw, int fh)
{
	const int scaling = GetConfig().imageScaling;
	const float s = ImageScale(g.bbW, g.bbH, fw, fh, scaling);
	const float w = fw * s / g.bbW * 2.0f, h = fh * s / g.bbH * 2.0f;
	D3D11_MAPPED_SUBRESOURCE map;
	if (FAILED(g.ctx->Map(g.cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return false;
	float *r = static_cast<float *>(map.pData);
	r[0] = ImageMargin(g.bbW, fw, s) * 2.0f / g.bbW - 1.0f;
	r[1] = 1.0f - ImageMargin(g.bbH, fh, s) * 2.0f / g.bbH;
	r[2] = w;
	r[3] = h;
	r[4] = static_cast<float>(fw);
	r[5] = static_cast<float>(fh);
	r[6] = ImageSharpness(s, scaling);
	r[7] = GetConfig().brightness / 100.0f;
	g.ctx->Unmap(g.cb, 0);
	return true;
}

void ClearTarget(Gpu &g)
{
	const float black[4] = {0, 0, 0, 1};
	g.ctx->ClearRenderTargetView(g.rtv, black);
}

void DrawGameImage(Gpu &g, ID3D11PixelShader *ps)
{
	D3D11_VIEWPORT vp = {0, 0, static_cast<float>(g.bbW), static_cast<float>(g.bbH), 0, 1};
	g.ctx->RSSetViewports(1, &vp);
	g.ctx->OMSetRenderTargets(1, &g.rtv, nullptr);
	g.ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	g.ctx->VSSetShader(g.vs, nullptr, 0);
	g.ctx->VSSetConstantBuffers(0, 1, &g.cb);
	g.ctx->PSSetConstantBuffers(0, 1, &g.cb);
	g.ctx->PSSetShader(ps, nullptr, 0);
	g.ctx->PSSetShaderResources(0, 1, &g.srv);
	g.ctx->PSSetSamplers(0, 1, &g.sampler);
	g.ctx->Draw(4, 0);
}

void DrawImage(Gpu &g)
{
	if (!g.rtv) return;
	ClearTarget(g);
	g.ctx->OMSetBlendState(nullptr, nullptr, 0xffffffffu);
	DrawGameImage(g, g.ps);
}

// The world of the continuous zoom (app/worldgpu.h) in the map view, then the game's picture over it with its key colour transparent. When
// the world cannot be drawn the picture is drawn alone, as without it.
bool DrawWorldImage(Gpu &g, int fw, int fh, const WorldFrame &frame, const WorldShown &shown, const WorldCamSample &cam)
{
	if (!g.rtv) return false;
	ClearTarget(g);
	const int scaling = GetConfig().imageScaling;
	WorldGpuTarget t;
	t.rtv = g.rtv;
	t.bbW = g.bbW;
	t.bbH = g.bbH;
	t.fw = fw;
	t.fh = fh;
	t.scale = ImageScale(g.bbW, g.bbH, fw, fh, scaling);
	t.marginX = static_cast<float>(ImageMargin(g.bbW, fw, t.scale));
	t.marginY = static_cast<float>(ImageMargin(g.bbH, fh, t.scale));
	t.brightness = GetConfig().brightness / 100.0f;
	float box[4];
	const bool drawn = WorldGpuDraw(g.dev, g.ctx, t, frame, shown, cam, WorldSelectionBox(box) ? box : nullptr);
	if (!drawn) g.ctx->OMSetBlendState(nullptr, nullptr, 0xffffffffu);
	DrawGameImage(g, g.ps);
	g.ctx->OMSetBlendState(nullptr, nullptr, 0xffffffffu);
	return drawn;
}

// Under the mod's own menus nothing the game paints in the map view is wanted (its dialog, and the black it leaves around it): there is
// only the world.
void ClearMapView(std::vector<uint32_t> &local, int fw, const RECT &map)
{
	for (int y = map.top; y < map.bottom; y++) {
		const auto row = local.begin() + static_cast<ptrdiff_t>(y) * fw;
		std::fill(row + map.left, row + map.right, 0u);
	}
}

// What the mod painted (g_painted) over the game's picture in the map view (local against clean, or against nothing once it is cleared) is
// opaque: painted over the key it would be as transparent as the key. What was blended over it keeps its own opacity.
void OpaquePainted(std::vector<uint32_t> &local, const std::vector<uint32_t> &clean, int fw, const RECT &map, bool cleared)
{
	g_painted.Runs([&](int left, int top, int right, int bottom) {
		const int x0 = std::max<int>(left, map.left), x1 = std::min<int>(right, map.right);
		for (int y = std::max<int>(top, map.top); y < std::min<int>(bottom, map.bottom); y++) {
			const size_t row = static_cast<size_t>(y) * fw;
			for (int x = x0; x < x1; x++) {
				const uint32_t was = cleared ? 0 : clean[row + x];
				uint32_t &now = local[row + x];
				if (now == was) continue;
				if (!IsSeeThrough(now, was)) now |= 0xff000000u;
			}
		}
	});
}

// What is written on the game's own picture (the keys on its buttons) is in the interface's typeface, or Windows' without it.
const wchar_t *GameOverlayFace()
{
	return ui::LoadBrandFonts() ? ui::pal::kFontUi : ui::pal::kFontUiFallback;
}

void NotePainted(const RECT &r)
{
	g_painted.Add(r.left, r.top, r.right, r.bottom);
	g_upload.Add(r.left, r.top, r.right, r.bottom);
}

void NotePaintedAll(int fw, int fh)
{
	g_painted.Fit(fw, fh);
	g_upload.Fit(fw, fh);
	g_painted.AddAll();
	g_upload.AddAll();
}

// The image as the game left it, then what goes on the game's own picture. After SyncCleanLocked and outside the lock.
void FreshImage(std::vector<uint32_t> &image, const BigMapMarks &marks, const SpectatorPovPicture &pov)
{
	const bool other = g_painted.Width() != g_cleanW || g_painted.Height() != g_cleanH;
	g_painted.Fit(g_cleanW, g_cleanH);
	g_upload.Fit(g_cleanW, g_cleanH);
	if (other || image.size() != g_clean.size()) {
		image = g_clean;
		g_upload.AddAll();
	}
	else {
		g_changed.Add(g_painted);
		CopyTiles(image, g_clean, g_changed);
		g_upload.Add(g_changed);
	}
	g_changed.Clear();
	g_painted.Clear();
	if (marks.Any()) {
		ZoomHeroesDraw(image.data(), g_cleanW, g_cleanH, marks.heroes);
		ZoomViewDrawRoutes(image.data(), g_cleanW, g_cleanH, marks.routes, GetTickCount());
		ZoomViewDrawUnitDots(image.data(), g_cleanW, g_cleanH, marks.dots);
		ZoomViewDrawTimers(image.data(), g_cleanW, g_cleanH, marks.timers, GameOverlayFace());
		NotePaintedAll(g_cleanW, g_cleanH);
	}
	NotePainted(ControlsDrawBarKeys(image.data(), g_cleanW, g_cleanH, GameOverlayFace()));
	if (pov.width == g_cleanW && pov.height == g_cleanH) NotePaintedAll(g_cleanW, g_cleanH);
	SpectatorPovDraw(image.data(), g_cleanW, g_cleanH, pov);
}

void CopyGameFrame(std::vector<uint32_t> &image, int &fw, int &fh)
{
	BigMapMarks marks;
	SpectatorPovPicture pov;
	{
		std::lock_guard<std::mutex> lock(g_frameLock);
		fw = g_frameW;
		fh = g_frameH;
		SyncCleanLocked();
		marks = g_frameBigMap;
		pov = g_framePov;
	}
	FreshImage(image, marks, pov);
}

// A video frame, the game's image when it changed or a video just ended, or the same image again when the letters of the
// command bar changed. False when there is nothing new.
bool TakeNewFrame(bool video, bool wasVideo, std::vector<uint32_t> &image, int &fw, int &fh)
{
	if (video) {
		int vw = 0, vh = 0;
		if (!MediaTakeVideoFrame(image, vw, vh)) return false;
		fw = vw;
		fh = vh;
		NotePaintedAll(vw, vh);
		return true;
	}
	bool taken = false;
	BigMapMarks marks;
	SpectatorPovPicture pov;
	{
		std::lock_guard<std::mutex> lock(g_frameLock);
		if (g_frameDirty || wasVideo) {
			fw = g_frameW;
			fh = g_frameH;
			SyncCleanLocked();
			marks = g_frameBigMap;
			pov = g_framePov;
			g_frameDirty = false;
			taken = true;
		}
	}
	if (!taken && ControlsBarKeysChanged()) {
		std::lock_guard<std::mutex> lock(g_frameLock);
		if (g_frameW > 0 && !g_frame.empty()) {
			fw = g_frameW;
			fh = g_frameH;
			SyncCleanLocked();
			marks = g_frameBigMap;
			pov = g_framePov;
			taken = true;
		}
	}
	if (taken) {
		// Outside the lock: only the changed part was copied under it, and the game thread doesn't wait for the whole image.
		FreshImage(image, marks, pov);
	}
	return taken;
}

struct UiNeeds {
	bool saves, mods, mp, controls, options, gameMenu, drop, search, diplomacy, conquest, profile, gamePage, battles, credits, chat, help, objectives, mainMenu;
	// Something moves on its own and needs every pass, not the 30 a second of a still screen.
	bool animating = false;
	// The main menu's scrolling backdrop moves: it is drawn 30 a second by the performance counter. The 33 ms test below counts GetTickCount's steps of 15.6 ms,
	// so by itself it draws every third one, 21 a second.
	bool scrolling = false;

	bool Any() const
	{
		return saves || mods || mp || controls || options || gameMenu || drop || search || diplomacy || conquest || profile || gamePage || battles || credits || chat ||
			help || objectives || mainMenu;
	}
};

// Whether a screen of the mod covers the game's own: the menu screens it draws in place of the game's dialogs.
bool CoversGameScreen(const UiNeeds &n)
{
	return n.mainMenu || n.battles || n.conquest || n.mp || n.saves || n.options || n.profile || n.gamePage || n.credits || (n.mods && ModUiIsOpen());
}

// Going from one of those screens to the next, the game is a moment behind: its dialog for the new screen is made, and drawn, after
// the mod's screen has gone. The picture on screen is the last one the mod drew until another screen of the mod draws, or the game
// has drawn twice since (its new screen, whatever covers it), and never longer than this.
const DWORD kHandOverMaxMs = 1500;
const int kHandOverGameFrames = 2;

UiNeeds QueryUiNeeds()
{
	UiNeeds n;
	n.saves = SavesUiNeedsDraw();
	n.mods = ModUiNeedsDraw();
	n.mp = MpUiNeedsDraw();
	n.controls = ControlsUiNeedsDraw();
	n.options = OptionsUiNeedsDraw();
	n.gameMenu = GameMenuUiNeedsDraw();
	n.drop = LeagueDropUiNeedsDraw();
	n.search = LeagueSearchUiNeedsDraw();
	n.diplomacy = DiplomacyUiNeedsDraw();
	n.conquest = ConquestUiNeedsDraw();
	n.profile = ProfileUiNeedsDraw();
	n.gamePage = GamePageNeedsDraw();
	n.battles = BattlesUiNeedsDraw();
	n.credits = CreditsUiNeedsDraw();
	n.chat = ChatUiNeedsDraw();
	n.help = HelpUiNeedsDraw();
	n.objectives = ObjectivesUiNeedsDraw();
	n.mainMenu = MainMenuUiNeedsDraw();
	n.animating = (n.mainMenu && MainMenuUiAnimating()) || (n.conquest && ConquestUiAnimating()) || ((n.options || n.controls) && optionsui::PreviewMoving());
	n.scrolling = n.mainMenu && MainMenuUiScrolling();
	return n;
}

void DrawUi(const UiNeeds &n, uint32_t *buf, int w, int h, const RECT *cleared)
{
	Guard("interface drawing", [&] {
		// Before any screen paints: the only place the colours and typefaces of the interface change (ui/theme.h).
		ui::theme::Apply();
		if (n.mainMenu) {
			// Back from a cup game the cup's page opens in a moment: the menu is not shown before it, only the page's own background.
			if (MpUiCupReturnPending()) std::fill(buf, buf + static_cast<size_t>(w) * h, 0xff121110u);
			else MainMenuUiDraw(buf, w, h);
		}
		if (n.chat) ChatUiDraw(buf, w, h);
		if (n.conquest) ConquestUiDraw(buf, w, h);
		if (n.battles) BattlesUiDraw(buf, w, h);
		MpUiDraw(buf, w, h);
		SavesUiDraw(buf, w, h);
		if (n.options && !(n.controls && ControlsUiInOptions())) OptionsUiDraw(buf, w, h);
		if (n.diplomacy) DiplomacyUiDraw(buf, w, h);
		if (n.drop) LeagueDropUiDraw(buf, w, h);
		if (n.gameMenu) GameMenuUiDraw(buf, w, h, g_cleanCoveredStats, cleared);
		if (n.profile && !n.gamePage) ProfileUiDraw(buf, w, h);
		if (n.gamePage) GamePageDraw(buf, w, h);
		if (n.credits) CreditsUiDraw(buf, w, h);
		if (n.help) HelpUiDraw(buf, w, h);
		if (n.objectives) ObjectivesUiDraw(buf, w, h);
		ModUiDraw(buf, w, h);
		ControlsUiDraw(buf, w, h);
		// Over every screen but the game and the multiplayer ones, which show the search in their own header: Content and Controls too.
		if (n.search) LeagueSearchUiDraw(buf, w, h);
	});
}

// Whether a picture reaches the window: without one there is nothing to draw in, unless it has no size (minimized).
bool CanDraw(const Gpu &g)
{
	return (g.rtv && g.tex && g.srv) || g.bbW <= 0 || g.bbH <= 0 || IsIconic(g_hwnd);
}

bool DeviceGone(HRESULT hr)
{
	return hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET || hr == DXGI_ERROR_DEVICE_HUNG || hr == DXGI_ERROR_DRIVER_INTERNAL_ERROR;
}

// The device in place of one that no longer draws. False when none can be made: the window is left to GDI.
bool MakeGpuAgain(Gpu &g, GpuHealth &health, HRESULT shown)
{
	static int said = 0;
	const bool say = said++ < 10;
	const DWORD from = GetTickCount();
	if (say) {
		LogW("render", "the graphics card stopped drawing (Present 0x%08x, reason 0x%08x); its device is made again. %s", static_cast<unsigned>(shown),
			g.dev ? static_cast<unsigned>(g.dev->GetDeviceRemovedReason()) : 0u, DescribeMemoryNow().c_str());
	}
	WorldGpuForget();
	ReleaseGpu(g);
	bool made = false;
	while (!made && g_running && !health.Hopeless()) {
		Sleep(health.WaitMs());
		made = CreateGpu(g);
		health.Tried(GetTickCount());
	}
	if (!made) return false;
	WorldCamSetPresenterReady(g.featureLevel >= D3D_FEATURE_LEVEL_10_0);
	WorldZoomCardLost();
	if (say) LogI("render", "the graphics card draws again after %lu ms", GetTickCount() - from);
	return true;
}

DWORD WINAPI RenderThread(LPVOID)
{
	Gpu gpu;
	if (!CreateGpu(gpu)) {
		LogE("render", "no Direct3D: the game draws with GDI");
		g_failed = true;
		return 0;
	}
	WorldCamSetPresenterReady(gpu.featureLevel >= D3D_FEATURE_LEVEL_10_0);

	// CREATE_WAITABLE_TIMER_HIGH_RESOLUTION: Windows 10 1803 and later; older ones fall back to Sleep.
	HANDLE paceTimer = CreateWaitableTimerExW(nullptr, nullptr, 0x2, TIMER_ALL_ACCESS);
	LARGE_INTEGER paceFreq;
	QueryPerformanceFrequency(&paceFreq);
	int64_t paceDeadline = 0;
	std::vector<uint32_t> local;
	bool haveFrame = false;
	int fw = 0, fh = 0;
	int fps = 0, framesThisSecond = 0;
	DWORD secondStart = GetTickCount();
	bool overlayWasOn = false;
	bool uiWasOn = false;
	DWORD lastUiDraw = 0;
	int64_t lastScrollDraw = 0;
	bool movieBlack = false;
	bool wasVideo = false;
	bool coveredBefore = false, handingOver = false, mapCleared = false;
	DWORD handOverSince = 0;
	int handOverFrames = 0;
	const auto worldNow = [&](bool video, WorldCamSample &cam) {
		cam = WorldCamAt(WorldCamNow());
		std::shared_ptr<const WorldFrame> world = cam.on && !video ? WorldZoomLatest() : nullptr;
		if (world && !WorldGpuFits(*world, fw, fh)) world.reset();
		return world;
	};
	GpuHealth health;
	bool gaveUp = false, placed = true;
	const auto drawPicture = [&](const WorldFrame *world, const WorldCamSample &cam) {
		placed = PlaceImage(gpu, fw, fh);
		if (!world) DrawImage(gpu);
		else if (DrawWorldImage(gpu, fw, fh, *world, WorldZoomShown(cam, WorldCamNow()), cam)) WorldZoomNoteWorldDrawn();
	};
	const auto present = [&](bool vsync, bool drawn) {
		const HRESULT hr = gpu.swap->Present(vsync ? 1 : 0, 0);
		// Minimized or with the screen locked, Present returns at once instead of waiting for the screen, and the thread would spin.
		if (hr == DXGI_STATUS_OCCLUDED) Sleep(50);
		if (!health.Pass(DeviceGone(hr), drawn && SUCCEEDED(hr), GetTickCount())) return;
		gaveUp = !MakeGpuAgain(gpu, health, hr);
		// The next pass takes the game's whole picture again.
		movieBlack = false;
		uiWasOn = true;
	};
	const auto loop = [&] {
		while (g_running && !gaveUp) {
			const bool vsync = GetConfig().vsync;
			if (!vsync) {
				WaitForSingleObject(g_wake, 16);
			}
			if (!g_running) {
				break;
			}
			const bool video = MediaVideoActive();
			bool newFrame = TakeNewFrame(video, wasVideo, local, fw, fh);
			wasVideo = video;
			if (MediaMovieShowing()) {
				if (!movieBlack) {
					// A movie can already be on screen on the first pass, before the target exists.
					FitBackBuffer(gpu);
					if (gpu.rtv) {
						const float black[4] = {0, 0, 0, 1};
						gpu.ctx->ClearRenderTargetView(gpu.rtv, black);
						movieBlack = true;
						present(false, true);
					}
				}
				Sleep(15);
				continue;
			}
			movieBlack = false;
			if (!video && LoadCurtainUp()) {
				// The land drawn for the match goes to the card as it comes, so it does not pile up.
				WorldGpuPump(gpu.dev, gpu.ctx);
				gpu.ctx->Flush();
				Sleep(5);
				continue;
			}
			if (!newFrame && !haveFrame) {
				Sleep(5);
				continue;
			}
			haveFrame = true;

			if (newFrame) {
				framesThisSecond++;
			}
			DWORD now = GetTickCount();
			bool overlayTick = false;
			if (now - secondStart >= 1000) {
				fps = framesThisSecond;
				framesThisSecond = 0;
				secondStart = now;
				overlayTick = true;
			}
			const bool overlay = GetConfig().showPerf || GetConfig().showNet;
			const UiNeeds needs = QueryUiNeeds();
			if (!video) ScoreboardUiFrame(fw, fh);
			if (newFrame && !needs.mp) MpUiObserveFrame(local.data(), fw, fh);
			const bool covered = !video && CoversGameScreen(needs);
			if (coveredBefore && !covered && !video) {
				handingOver = true;
				handOverSince = now;
				handOverFrames = 0;
			}
			coveredBefore = covered;
			if (handingOver) {
				if (newFrame) handOverFrames++;
				if (covered || video || !gpu.tex || fw != gpu.texW || fh != gpu.texH || handOverFrames >= kHandOverGameFrames ||
					now - handOverSince >= kHandOverMaxMs) {
					handingOver = false;
					// What shows next is drawn afresh from the game's latest picture.
					uiWasOn = true;
				}
				else {
					// The texture keeps the last picture the mod drew.
					FitBackBuffer(gpu);
					WorldCamSample cam;
					const std::shared_ptr<const WorldFrame> world = worldNow(video, cam);
					drawPicture(world.get(), cam);
					present(vsync, placed && CanDraw(gpu));
					if (!vsync) Sleep(5);
					continue;
				}
			}
			const bool ui = !video && needs.Any();
			// The credits and the sliding submenu move on their own: they are drawn on every pass, at the pace of the screen.
			LARGE_INTEGER scrollNow;
			QueryPerformanceCounter(&scrollNow);
			const int64_t scrollMs = scrollNow.QuadPart * 1000 / paceFreq.QuadPart;
			const bool scrollDue = needs.scrolling && scrollMs - lastScrollDraw >= 30;
			if (ui && (newFrame || needs.credits || needs.animating || scrollDue || now - lastUiDraw >= 33)) {
				if (scrollDue) lastScrollDraw = scrollMs;
				if (!newFrame) CopyGameFrame(local, fw, fh);
				mapCleared = false;
				NotePaintedAll(fw, fh);
				RECT clearedMap = {};
				if (covered || needs.gameMenu) {
					WorldCamSample cam;
					if (const std::shared_ptr<const WorldFrame> world = worldNow(video, cam)) {
						ClearMapView(local, fw, world->map);
						mapCleared = true;
						clearedMap = world->map;
					}
				}
				DrawUi(needs, local.data(), fw, fh, mapCleared ? &clearedMap : nullptr);
				if (overlay) {
					DrawPerfOverlay(local.data(), fw, fh, fps, gpu.bbW, gpu.bbH);
				}
				lastUiDraw = now;
				newFrame = true;
			}
			else if (!video && !ui && overlay && (newFrame || overlayTick || uiWasOn || OverlayNeedsRedraw())) {
				if (!newFrame) CopyGameFrame(local, fw, fh);
				NotePainted(DrawPerfOverlay(local.data(), fw, fh, fps, gpu.bbW, gpu.bbH));
				newFrame = true;
			}
			else if (!video && !ui && ((!overlay && overlayWasOn) || uiWasOn)) {
				CopyGameFrame(local, fw, fh);
				newFrame = true;
			}
			overlayWasOn = overlay;
			uiWasOn = ui;

			if (WorldCamPresenterReady()) WorldGpuPump(gpu.dev, gpu.ctx);
			WorldCamSample cam;
			const std::shared_ptr<const WorldFrame> world = worldNow(video, cam);
			FitBackBuffer(gpu);
			FitTexture(gpu, fw, fh);
			if (newFrame && world && g_cleanW == fw && g_cleanH == fh && g_clean.size() == local.size()) OpaquePainted(local, g_clean, fw, world->map, ui && mapCleared);
			if (newFrame) UploadImage(gpu, local, fw, fh);
			drawPicture(world.get(), cam);
			// With vertical sync the monitor sets the pace and the limit is left out.
			const int limit = vsync ? 0 : GetConfig().fpsLimit;
			if (limit > 0) {
				LARGE_INTEGER now;
				QueryPerformanceCounter(&now);
				WaitTicks(FramePaceWait(paceDeadline, now.QuadPart, FrameInterval(paceFreq.QuadPart, limit)), paceFreq.QuadPart, paceTimer);
			}
			else {
				paceDeadline = 0;
			}
			present(vsync, placed && CanDraw(gpu));
		}
	};
	// An exception (out of memory copying a frame, say) would end the process from this thread: it is logged and the loop carries on.
	while (!Guard("render thread", loop) && g_running && !gaveUp) Sleep(100);
	if (gaveUp && g_running) {
		LogE("render", "the graphics card does not come back: the game draws with GDI");
		WorldCamSetPresenterReady(false);
		g_failed = true;
		InvalidateRect(g_hwnd, nullptr, FALSE);
	}
	if (paceTimer) CloseHandle(paceTimer);
	return 0;
}

void GameThreadTicks()
{
	AutosaveTick();
	FormDirGameTick(BigMapShown());
	MediaFrameTick();
	TweaksFrameTick();
	CheatsFrameTick();
	MpUiGameThreadTick();
	OptionsUiGameTick();
	GameMenuUiGameTick(g_running && !g_failed);
	LeagueDropUiGameTick();
	LeagueSearchUiGameTick();
	MainMenuUiGameTick();
	AllyColorsGameTick();
	DiplomacyUiGameTick();
	ConquestUiGameTick();
	ProfileUiGameTick();
	GamePageGameTick();
	BattlesUiGameTick();
	CreditsUiGameTick();
	ChatUiGameTick();
	ScoreboardUiGameTick();
	HelpUiGameTick();
	ObjectivesUiGameTick();
	RejoinGameThreadTick();
	SpectatorGameThreadTick();
	ZoomFogNoteImage();
	LeagueGameThreadTick();
}

int WINAPI HookSetDIBitsToDevice(HDC hdc, int xDest, int yDest, DWORD w, DWORD h, int xSrc, int ySrc,
	UINT startScan, UINT cLines, const VOID *bits, const BITMAPINFO *bmi, UINT colorUse)
{
	// These pixels were drawn before any native controls are hidden or restored in this tick.
	const StatisticsPaintArea coveredStats = CoveredStatistics();
	Guard("game thread ticks", [] {
		perf::SpanTimer span(perf::kSpanModTicks);
		GameThreadTicks();
	});
	HWND hwnd = WindowFromDC(hdc);
	const BITMAPINFOHEADER &hdr = bmi->bmiHeader;
	bool usable = !g_failed && hwnd && hdr.biBitCount == 16 &&
		(hdr.biCompression == BI_RGB || hdr.biCompression == BI_BITFIELDS) && startScan == 0;

	if (!usable) {
		return g_origSetDIBitsToDevice(hdc, xDest, yDest, w, h, xSrc, ySrc, startScan, cLines, bits, bmi, colorUse);
	}

	DisplayAttachWindow(hwnd);
	// Read on the game thread, which drew the big map; outside the lock, as it takes the game's state.
	BigMapMarks marks = {ZoomHeroesMarks(), ZoomViewRoutes(), ZoomViewTimers(), ZoomViewUnitDots()};
	int cw = 0, ch = 0;
	DisplayGetLogicalSize(hwnd, cw, ch);
	SpectatorPovPicture pov = SpectatorPovPrepare(cw, ch);
	{
		const long long waitFrom = perf::QpcTicks();
		std::lock_guard<std::mutex> lock(g_frameLock);
		perf::SpanAdd(perf::kSpanFrameLock, perf::QpcTicks() - waitFrom);
		if (cw > 0 && ch > 0 && (cw != g_frameW || ch != g_frameH)) {
			g_frameW = cw;
			g_frameH = ch;
			g_frame.assign(static_cast<size_t>(cw) * ch, 0xff000000u);
			g_frameCoveredStats = nullptr;
			g_frameChanged.Fit(cw, ch);
			g_frameChanged.AddAll();
		}
		const bool frozen = FrameFrozen();
		if (!frozen) {
			perf::SpanTimer span(perf::kSpanBlit);
			const RECT changed = BlitToFrame(bmi, bits, xDest, yDest, static_cast<int>(w), static_cast<int>(h), xSrc, ySrc);
			g_frameCoveredStats = g_statsRepaint.Observe(coveredStats, changed, g_frameW, g_frameH);
			g_frameChanged.Add(changed.left, changed.top, changed.right, changed.bottom);
			std::swap(g_frameBigMap, marks);
			g_framePov = std::move(pov);
		}
		g_frameDirty = true;
	}
	OverlayNoteFrame();

	if (!g_threadStarted.exchange(true)) {
		g_hwnd = hwnd;
		g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
		CloseHandle(CreateThread(nullptr, 0, RenderThread, nullptr, 0, nullptr));
	}
	SetEvent(g_wake);
	return static_cast<int>(h);
}

}

bool InstallRenderHooks()
{
	if (!GetConfig().renderEnabled) {
		LogI("render", "disabled in the configuration");
		return true;
	}
	HMODULE gdi = GetModuleHandleW(L"gdi32.dll");
	void *target = gdi ? reinterpret_cast<void *>(GetProcAddress(gdi, "SetDIBitsToDevice")) : nullptr;
	if (!target || !HookInstall(target, &HookSetDIBitsToDevice, &g_origSetDIBitsToDevice)) {
		LogE("render", "could not intercept SetDIBitsToDevice");
		return false;
	}
	LogI("render", "SetDIBitsToDevice intercepted");
	return true;
}

void ShutdownRender()
{
	g_running = false;
	if (g_wake) {
		SetEvent(g_wake);
	}
}
