// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include "app/frametexture.h"

#include <windows.h>
#include <d3d11.h>

#include <cstring>

namespace {

const UINT kVendorIntel = 0x8086;

}

bool FrameTextureGoesWhole(ID3D11Device *dev)
{
	IDXGIDevice *dxgi = nullptr;
	IDXGIAdapter *adapter = nullptr;
	DXGI_ADAPTER_DESC d = {};
	if (SUCCEEDED(dev->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void **>(&dxgi))) && SUCCEEDED(dxgi->GetAdapter(&adapter))) adapter->GetDesc(&d);
	if (adapter) adapter->Release();
	if (dxgi) dxgi->Release();
	return d.VendorId == kVendorIntel;
}

bool MakeFrameTexture(ID3D11Device *dev, int w, int h, bool whole, ID3D11Texture2D *&tex, ID3D11ShaderResourceView *&srv)
{
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = static_cast<UINT>(w);
	td.Height = static_cast<UINT>(h);
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = whole ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	td.CPUAccessFlags = whole ? D3D11_CPU_ACCESS_WRITE : 0;
	if (FAILED(dev->CreateTexture2D(&td, nullptr, &tex)) || !tex) return false;
	dev->CreateShaderResourceView(tex, nullptr, &srv);
	return true;
}

bool UploadFrameTexture(ID3D11DeviceContext *ctx, ID3D11Texture2D *tex, bool whole, const std::vector<uint32_t> &image, int w, int h, const FrameTiles &changed)
{
	if (w <= 0 || h <= 0 || image.size() < static_cast<size_t>(w) * h) return false;
	if (!changed.Any()) return true;
	const size_t row = static_cast<size_t>(w) * 4;
	if (!whole) {
		changed.Runs([&](int left, int top, int right, int bottom) {
			const D3D11_BOX box = {static_cast<UINT>(left), static_cast<UINT>(top), 0, static_cast<UINT>(right), static_cast<UINT>(bottom), 1};
			ctx->UpdateSubresource(tex, 0, &box, &image[static_cast<size_t>(top) * w + left], static_cast<UINT>(row), 0);
		});
		return true;
	}
	// What the texture held is thrown away, so all of it is written and not only what changed.
	D3D11_MAPPED_SUBRESOURCE map;
	if (FAILED(ctx->Map(tex, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return false;
	for (int y = 0; y < h; y++) memcpy(static_cast<uint8_t *>(map.pData) + static_cast<size_t>(y) * map.RowPitch, &image[static_cast<size_t>(y) * w], row);
	ctx->Unmap(tex, 0);
	return true;
}
