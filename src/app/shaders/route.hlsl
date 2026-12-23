// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
// The supply routes (game/supplyroutes.h), over the fog: still dots in the owner's colour with a dark rim, through which a light flows, one for
// every four dots, towards the settlement supplied, and a head there, as wide on screen at any z. look: the brightness, back-buffer pixels
// a logical one, how far the light has gone to the next one's place and how much of the routes shows. color.a: 1 while mules are
// leaving, 0 when nothing is sent, which shows nearly grey, a bit fainter and still.
cbuffer Sprites : register(b0) { float4 cam; float4 ndc; float4 look; };
struct VIn { float4 ends : ENDS; float4 color : COLOR; uint vid : SV_VertexID; };
struct VOut { float4 pos : SV_Position; float2 p : TEXCOORD0; nointerpolation float2 span : TEXCOORD1; nointerpolation float4 color : COLOR0; };
VOut VS(VIn i) {
	float2 a = i.ends.xy * cam.xw + cam.yz, b = i.ends.zw * cam.xw + cam.yz, d = b - a;
	float len = max(length(d), 0.001), m = 9 * look.y;
	float2 u = d / len, n = float2(-u.y, u.x), k = float2(i.vid & 1, i.vid >> 1);
	float2 q = float2(lerp(-m, len + m, k.x), lerp(-m, m, k.y));
	VOut o;
	o.p = q / look.y;
	// Clear of both settlements.
	o.span = float2(len / look.y, max(9, 60 * min(cam.x, cam.w) / look.y));
	o.color = float4(lerp(i.color.rgb, 0.686, 0.75 * (1 - i.color.a)), i.color.a);
	bool hide = o.span.x < 2 * o.span.y + 12;
	o.pos = hide ? float4(0, 0, 0, 1) : float4((a + u * q.x + n * q.y) * ndc.xy + ndc.zw, 0, 1);
	return o;
}
float Cover(float inside) { return saturate(inside * look.y + 0.5); }
void Over(inout float4 d, float3 c, float a) { d = float4(c * a + d.rgb * (1 - a), a + d.a * (1 - a)); }
float Head(float2 p, float tip, float grow) {
	float l = 12 + 1.6 * grow, w = 5 + grow, x = tip + grow - p.x;
	return Cover(min(l - x, (x * w - abs(p.y) * l) / length(float2(l, w))));
}
float4 PS(VOut i) : SV_Target {
	float start = i.span.y, tip = i.span.x - i.span.y;
	// Lighter, for a darker dot is lost on the land; only what is nearly white goes darker.
	float3 own = i.color.rgb, lit = min(own.r, min(own.g, own.b)) > 0.6 ? own * 0.5 : lerp(own, 1, 0.65);
	float4 c = 0;
	// Small and apart: many routes over the map were too much colour. Whole and with their rim: fainter, they were lost on the land.
	float last = floor((tip - 17 - start) / 14);
	if (last >= 0) {
		float n = clamp(round((i.p.x - start) / 14), 0, last), r = length(float2(i.p.x - (start + 14 * n), i.p.y));
		float wave = i.color.a * (0.5 + 0.5 * cos(6.2831853 * (n / 4 - look.z)));
		Over(c, 0, 0.6 * Cover(3.8 - r));
		Over(c, lerp(own, lit, wave * wave * wave), Cover(2.6 - r));
	}
	Over(c, 0, 0.6 * Head(i.p, tip, 1.2));
	Over(c, own, Head(i.p, tip, 0));
	c *= look.w * (0.8 + 0.2 * i.color.a);
	c.rgb *= look.x;
	return c;
}
