// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
// The land's strips at 1:1 (WorldLandStrip), from their array. cam: back-buffer pixels a projected pixel and the back-buffer point of the
// projected origin; ndc: back-buffer pixels to NDC; look.x the brightness, look.y 1 to put the corners on whole back-buffer pixels,
// look.z the seconds since `shown` was read and look.w how strong they all are: each comes in little by little over the far land.
// water: as for the land.
cbuffer Sprites : register(b0) { float4 cam; float4 ndc; float4 look; float4 water; };
Texture2DArray strips : register(t0);
Texture2DArray<float2> shown : register(t1);
Texture2DArray shallow : register(t2);
Texture2DArray deep : register(t3);
SamplerState smp : register(s0);
SamplerState tiled : register(s1);
SamplerState soft : register(s2);
struct VIn { float4 rect : RECT; float slot : SLOT; float shown : SHOWN; uint vid : SV_VertexID; };
struct VOut { float4 pos : SV_Position; float3 uv : TEXCOORD0; float2 p : TEXCOORD1; nointerpolation float share : TEXCOORD2; };
static const float kComes = 0.3;
VOut VS(VIn i) {
	float2 k = float2(i.vid & 1, i.vid >> 1);
	float2 b = (i.rect.xy + k * i.rect.zw) * cam.xw + cam.yz;
	if (look.y > 0) b = floor(b + 0.5);
	VOut o;
	o.pos = float4(b * ndc.xy + ndc.zw, 0, 1);
	o.uv = float3(k, i.slot);
	o.p = i.rect.xy + k * i.rect.zw;
	o.share = smoothstep(0, 1, saturate((i.shown + look.z) / kComes)) * look.w;
	return o;
}
// What the water adds at the projected point p: as much of each (game/worldwater.h) as shows there of what its frame differs from its first.
float3 Moved(float2 p, float2 shows) {
	float3 size;
	shallow.GetDimensions(size.x, size.y, size.z);
	float2 at = p / size.xy;
	float3 by = (shallow.Sample(tiled, float3(at, water.x)).rgb - shallow.Sample(tiled, float3(at, 0)).rgb) * shows.x;
	deep.GetDimensions(size.x, size.y, size.z);
	at = p / size.xy;
	return by + (deep.Sample(tiled, float3(at, water.y)).rgb - deep.Sample(tiled, float3(at, 0)).rgb) * shows.y;
}
float4 PS(VOut i) : SV_Target {
	float4 c = strips.Sample(smp, i.uv);
	float3 by = Moved(i.p, shown.Sample(soft, i.uv));
	if (water.z > 0) c.rgb = saturate(c.rgb + by * c.a);
	return float4(c.rgb * look.x, c.a) * i.share;
}
