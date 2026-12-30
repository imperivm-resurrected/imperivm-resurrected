// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
// Whose the settlements are (WorldScene::zones), painted on the land before anything stands on it: a line round each in its owner's
// colour (nobody's grey, fainter by its alpha), as wide on screen at any z, that fades away inwards and, sooner, outwards. The corners
// grow as a circle on the ground looks, so the shape is round. Over the objects, from afar, only a faint tint of the inside. cam and grid as for the fog; opts: how wide the line is
// and how strong, the brightness, an explored grid (nothing shows where the local player has not explored); more: 1 / the back buffer's
// size, how much more than its own the corners grow, how much of it all shows; soft: how far the line fades inwards and outwards, from how strong, and the
// tint of the inside.
cbuffer Owned : register(b0) { float4 cam; float4 grid; float4 opts; float4 more; float4 soft; };
Texture2D<float> explored : register(t0);
SamplerState smp : register(s0);
// A circle on the ground is 181 / 256 as tall as wide: distances are taken with y this much longer.
static const float2 kGround = float2(1, 256.0 / 181.0);
struct VIn { float4 v[8] : CORNERS; float4 color : COLOR; uint count : COUNT; float grow : GROW; uint vid : SV_VertexID; };
struct VOut { float4 pos : SV_Position; nointerpolation float4 v[8] : TEXCOORD0; nointerpolation float4 color : COLOR0; nointerpolation uint count : TEXCOORD8; nointerpolation float grow : TEXCOORD9; };
VOut VS(VIn i) {
	VOut o;
	float2 low = 1e9, high = -1e9;
	for (uint k = 0; k < 16; k++) {
		float2 p = (k & 1 ? i.v[k >> 1].zw : i.v[k >> 1].xy) * cam.xw + cam.yz;
		if (k & 1) o.v[k >> 1].zw = p * kGround;
		else o.v[k >> 1].xy = p * kGround;
		if (k < i.count) {
			low = min(low, p);
			high = max(high, p);
		}
	}
	o.grow = i.grow * min(cam.x, cam.w) + more.z;
	float grow = o.grow + opts.x + soft.y + 2;
	float2 at = lerp(low - grow, high + grow, float2(i.vid & 1, i.vid >> 1));
	o.pos = float4(at * more.xy * float2(2, -2) + float2(-1, 1), 0, 1);
	o.color = i.color;
	o.count = i.count;
	return o;
}
float2 Corner(VOut i, uint k) { return k & 1 ? i.v[k >> 1].zw : i.v[k >> 1].xy; }
void Over(inout float4 d, float3 c, float a) { d = float4(c * a + d.rgb * (1 - a), a + d.a * (1 - a)); }
float4 PS(VOut i) : SV_Target {
	float2 p = i.pos.xy * kGround, a = Corner(i, i.count - 1), way = float2(1, 0);
	float nearest = 1e12;
	bool inside = i.count > 2;
	[loop] for (uint k = 0; k < i.count; k++) {
		float2 b = Corner(i, k), e = b - a, w = p - a;
		float2 off = w - e * saturate(dot(w, e) / max(dot(e, e), 1e-4));
		float q = dot(off, off);
		if (q < nearest) {
			nearest = q;
			way = off;
		}
		if (e.x * w.y - e.y * w.x < 0) inside = false;
		a = b;
	}
	// On the ground, then on the screen.
	float far = sqrt(nearest), d = (inside ? -far : far) - i.grow;
	d /= length(way / max(far, 1e-3) * kGround) + (far < 1e-3);
	float seen = 1;
	if (opts.w > 0) seen = smoothstep(0, 1, explored.SampleLevel(smp, saturate(((i.pos.xy - cam.yz) / cam.xw - grid.xy) * grid.zw), 0) * 2 - 1);
	float fade = saturate(1 - abs(d) / max(d < 0 ? soft.x : soft.y, 1e-3));
	float4 c = 0;
	Over(c, i.color.rgb, soft.w * smoothstep(0, 1, saturate(0.5 - d / 3)));
	Over(c, i.color.rgb, soft.z * fade * fade);
	Over(c, i.color.rgb, opts.y * saturate(0.5 + opts.x * 0.5 - abs(d)));
	c.rgb *= opts.z;
	return c * seen * more.w * i.color.a;
}
