// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
// The foam of the shores (WorldFoam), over the land and its water. foam: the first mask of its frame, and the frame of its picture.
cbuffer Sprites : register(b0) { float4 cam; float4 ndc; float4 look; float4 foam; };
Texture2DArray<float> masks : register(t0);
Texture2DArray picture : register(t1);
SamplerState smp : register(s0);
SamplerState tiled : register(s1);
struct VIn { float2 at : AT; uint4 of : OF; uint vid : SV_VertexID; };
struct VOut { float4 pos : SV_Position; float2 in64 : TEXCOORD0; float2 p : TEXCOORD1; nointerpolation uint4 of : TEXCOORD2; };
VOut VS(VIn i) {
	float2 k = float2(i.vid & 1, i.vid >> 1), size = float2(64, i.of.w);
	float2 p = i.at + k * size;
	float2 b = p * cam.xw + cam.yz;
	if (look.y > 0) b = floor(b + 0.5);
	VOut o;
	o.pos = float4(b * ndc.xy + ndc.zw, 0, 1);
	o.in64 = k * size / float2(64, 46);
	o.p = p;
	o.of = i.of;
	return o;
}
float4 PS(VOut i) : SV_Target {
	float3 size;
	picture.GetDimensions(size.x, size.y, size.z);
	float a = masks.Sample(smp, float3(i.in64, foam.x + i.of.x));
	float under = masks.Sample(smp, float3(i.in64, i.of.y == 255 ? 0 : i.of.y));
	if (i.of.y != 255) a *= 1 - under;
	float3 c = saturate(picture.Sample(tiled, float3(i.p / size.xy, foam.y)).rgb * (i.of.z / 100.0));
	return float4(c * look.x, 1) * a;
}
