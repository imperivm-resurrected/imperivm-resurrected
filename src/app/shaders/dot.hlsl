// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
// The dots of the routes of what is selected (game/unitroutes.h), over the fog, in pixels of the back buffer.
// ends: its centre, its radius and the angle of the arrow that comes out of it (none from kNoLook on); look.y: the width of its dark rim.
cbuffer Sprites : register(b0) { float4 cam; float4 ndc; float4 look; };
struct VIn { float4 ends : ENDS; float4 color : COLOR; uint vid : SV_VertexID; };
struct VOut { float4 pos : SV_Position; float2 p : TEXCOORD0; nointerpolation float2 size : TEXCOORD1; nointerpolation float3 color : COLOR0; };
// The arrow: where its head begins and ends, half its width and half the shaft's, for a dot of radius 1 (kArrowTip, kArrowHalf).
static const float4 kArrow = float4(2.1, 3.9, 1.15, 0.4);
VOut VS(VIn i) {
	VOut o;
	bool arrow = i.ends.w < 50;
	float2 k = float2(i.vid & 1, i.vid >> 1) * 2 - 1, d;
	float m = look.y + 1, r = i.ends.z;
	o.p = k * (r + m);
	if (arrow && k.x > 0) o.p.x = r * kArrow.y + m * 3;
	if (arrow) o.p.y = k.y * (r * max(1, kArrow.z) + m);
	sincos(arrow ? i.ends.w : 0, d.y, d.x);
	o.size = float2(r, arrow ? 1 : 0);
	o.color = i.color.rgb;
	o.pos = float4((i.ends.xy + float2(o.p.x * d.x - o.p.y * d.y, o.p.x * d.y + o.p.y * d.x)) * ndc.xy + ndc.zw, 0, 1);
	return o;
}
float4 PS(VOut i) : SV_Target {
	float r = i.size.x, d = length(i.p) - r;
	if (i.size.y > 0) {
		float4 a = kArrow * r;
		float y = abs(i.p.y);
		float shaft = max(max(-i.p.x, i.p.x - a.x - 0.5), y - a.w);
		float2 n = normalize(float2(a.z, a.y - a.x));
		float head = max(a.x - i.p.x, dot(float2(i.p.x - a.y, y), n));
		d = min(d, min(shaft, head));
	}
	float body = saturate(0.5 - d), rim = 0.65 * saturate(look.y - d + 0.5);
	return float4(i.color * body * look.x, body + rim * (1 - body));
}
