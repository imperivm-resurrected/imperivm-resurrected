// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
// The game's picture to the window. rect: where, in NDC; info: its size, its sharpness (below 0 when it shrinks) and the brightness.
Texture2D tex : register(t0);
SamplerState smp : register(s0);
cbuffer Params : register(b0) { float4 rect; float4 info; };
struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
VSOut VS(uint id : SV_VertexID) {
	float2 uv = float2(id & 1, id >> 1);
	VSOut o;
	o.pos = float4(rect.x + uv.x * rect.z, rect.y - uv.y * rect.w, 0, 1);
	o.uv = uv;
	return o;
}
float4 PS(VSOut i) : SV_Target {
	float2 uv = i.uv;
	float4 c;
	if (info.z < 0) {
		// Shrinking: one pixel covers up to two texels, so four bilinear taps spread over them average all of
		// them; a single tap would skip some and leave text and edges jagged.
		float2 o = -info.z * 0.25 / info.xy;
		c = (tex.Sample(smp, uv - o) + tex.Sample(smp, uv + o) + tex.Sample(smp, uv + float2(o.x, -o.y)) + tex.Sample(smp, uv + float2(-o.x, o.y))) * 0.25;
	}
	else {
		if (info.z > 0) {
			float2 texel = uv * info.xy;
			float2 base = floor(texel);
			float2 d = texel - base - 0.5;
			float range = 0.5 - 0.5 / info.z;
			uv = (base + (d - clamp(d, -range, range)) * info.z + 0.5) / info.xy;
		}
		c = tex.Sample(smp, uv);
	}
	c.rgb = saturate(c.rgb * info.w);
	return c;
}
