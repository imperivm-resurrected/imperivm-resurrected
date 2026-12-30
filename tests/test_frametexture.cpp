// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include "check.h"

#include <windows.h>
#include <d3d11.h>

#include <random>

#include "app/frametexture.h"

static std::vector<uint32_t> Read(ID3D11Device *dev, ID3D11DeviceContext *ctx, ID3D11Texture2D *tex, int w, int h)
{
	D3D11_TEXTURE2D_DESC td;
	tex->GetDesc(&td);
	td.Usage = D3D11_USAGE_STAGING;
	td.BindFlags = 0;
	td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	std::vector<uint32_t> out(static_cast<size_t>(w) * h);
	ID3D11Texture2D *copy = nullptr;
	if (FAILED(dev->CreateTexture2D(&td, nullptr, &copy))) return {};
	ctx->CopyResource(copy, tex);
	D3D11_MAPPED_SUBRESOURCE map;
	if (SUCCEEDED(ctx->Map(copy, 0, D3D11_MAP_READ, 0, &map))) {
		for (int y = 0; y < h; y++) memcpy(&out[static_cast<size_t>(y) * w], static_cast<uint8_t *>(map.pData) + static_cast<size_t>(y) * map.RowPitch, static_cast<size_t>(w) * 4);
		ctx->Unmap(copy, 0);
	}
	copy->Release();
	return out;
}

// The card holds the image after each upload, whatever changed of it.
static void HoldsTheImage(ID3D11Device *dev, ID3D11DeviceContext *ctx, bool whole, int w, int h)
{
	ID3D11Texture2D *tex = nullptr;
	ID3D11ShaderResourceView *srv = nullptr;
	CHECK(MakeFrameTexture(dev, w, h, whole, tex, srv));
	CHECK(tex && srv);
	if (!tex || !srv) return;
	std::mt19937 rnd(7);
	std::vector<uint32_t> image(static_cast<size_t>(w) * h);
	for (uint32_t &p : image) p = rnd();
	FrameTiles changed;
	changed.Fit(w, h);
	changed.AddAll();
	CHECK(UploadFrameTexture(ctx, tex, whole, image, w, h, changed));
	CHECK(Read(dev, ctx, tex, w, h) == image);
	for (int k = 0; k < 20; k++) {
		changed.Clear();
		for (int n = 0; n < 3; n++) {
			const int x = static_cast<int>(rnd() % w), y = static_cast<int>(rnd() % h);
			image[static_cast<size_t>(y) * w + x] = rnd();
			changed.Add(x, y, x + 1, y + 1);
		}
		CHECK(UploadFrameTexture(ctx, tex, whole, image, w, h, changed));
		CHECK(Read(dev, ctx, tex, w, h) == image);
	}
	changed.Clear();
	CHECK(UploadFrameTexture(ctx, tex, whole, image, w, h, changed));
	CHECK(Read(dev, ctx, tex, w, h) == image);
	CHECK(!UploadFrameTexture(ctx, tex, whole, std::vector<uint32_t>(10), w, h, changed));
	srv->Release();
	tex->Release();
}

int main()
{
	ID3D11Device *dev = nullptr;
	ID3D11DeviceContext *ctx = nullptr;
	// Windows' own card, in software: there is one on every computer.
	const HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx);
	CHECK(SUCCEEDED(hr));
	if (SUCCEEDED(hr)) {
		CHECK(!FrameTextureGoesWhole(dev));
		for (const bool whole : {false, true}) {
			HoldsTheImage(dev, ctx, whole, 1366, 768);
			HoldsTheImage(dev, ctx, whole, 333, 190);
		}
		ctx->Release();
		dev->Release();
	}
	return test::Summary("frametexture");
}
