// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
// The supply routes (game/supplyroutes.h), over the fog: still dots in the owner's colour, through which a shade of it flows, one for every
// three dots, towards the settlement supplied, and a head there, as wide on screen at any z. look: the brightness, back-buffer pixels
// a logical one, how far the shade has gone to the next one's place and how much of the routes shows.
cbuffer Sprites : register(b0) { float4 cam; float4 ndc; float4 look; };
struct VIn { float4 ends : ENDS; float4 color : COLOR; uint vid : SV_VertexID; };
struct VOut { float4 pos : SV_Position; float2 p : TEXCOORD0; nointerpolation float2 span : TEXCOORD1; nointerpolation float3 color : COLOR0; };
VOut VS(VIn i) {
	float2 a = i.ends.xy * cam.x + cam.yz, b = i.ends.zw * cam.x + cam.yz, d = b - a;
	float len = max(length(d), 0.001), m = 7 * look.y;
	float2 u = d / len, n = float2(-u.y, u.x), k = float2(i.vid & 1, i.vid >> 1);
	float2 q = float2(lerp(-m, len + m, k.x), lerp(-m, m, k.y));
	VOut o;
	o.p = q / look.y;
	// Clear of both settlements.
	o.span = float2(len / look.y, max(9, 60 * cam.x / look.y));
	o.color = i.color.rgb;
	bool hide = o.span.x < 2 * o.span.y + 12;
	o.pos = hide ? float4(0, 0, 0, 1) : float4((a + u * q.x + n * q.y) * ndc.xy + ndc.zw, 0, 1);
	return o;
}
float Cover(float inside) { return saturate(inside * look.y + 0.5); }
void Over(inout float4 d, float3 c, float a) { d = float4(c * a + d.rgb * (1 - a), a + d.a * (1 - a)); }
float Head(float2 p, float tip, float grow) {
	float l = 10 + 1.6 * grow, w = 4 + grow, x = tip + grow - p.x;
	return Cover(min(l - x, (x * w - abs(p.y) * l) / length(float2(l, w))));
}
float4 PS(VOut i) : SV_Target {
	float start = i.span.y, tip = i.span.x - i.span.y, stop = tip - 7;
	// Darker, or lighter where the colour is dark itself.
	float3 shade = dot(i.color, float3(0.3, 0.59, 0.11)) < 0.2 ? lerp(i.color, 1, 0.5) : i.color * 0.4;
	float4 c = 0;
	// Small and far apart, and fainter than the head: many routes over the map were too much colour.
	float last = floor((stop - 5 - start) / 16);
	if (last >= 0) {
		float n = clamp(round((i.p.x - start) / 16), 0, last), r = length(float2(i.p.x - (start + 16 * n), i.p.y));
		// By the pixel, not by the dot: it is seen going in by one side and out by the other.
		float wave = 0.5 + 0.5 * cos(6.2831853 * ((i.p.x - start) / 48 - look.z));
		Over(c, 0, 0.25 * Cover(2.9 - r));
		Over(c, lerp(i.color, shade, wave * sqrt(wave)), 0.7 * Cover(2.2 - r));
	}
	Over(c, 0, 0.4 * Head(i.p, tip, 1.2));
	Over(c, i.color, Head(i.p, tip, 0));
	c *= look.w;
	c.rgb *= look.x;
	return c;
}
