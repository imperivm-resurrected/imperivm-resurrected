// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "app/worldgpu.h"

#include "app/worldlabels.h"
#include "core/log.h"
#include "game/worldcam.h"
#include "game/worldfog.h"
#include "game/worldobjects.h"
#include "game/worldsprites.h"
#include "game/worldterrain.h"
#include "game/worldwater.h"
#include "game/worldzoom.h"

namespace {
// A quad from `src` of its texture to `dst` of the screen (NDC left, top, right, bottom). opts.x 1: the far land of
// game/worldterrain.h, premultiplied (where it is not drawn yet it is transparent), with the brightness info.w. opts.x 2: what is round the
// map, over `fill`: the land mirrored at its edges, more and more blurred and dark up to info.z projected pixels from it (src in widths
// of the land, info.xy its size in projected pixels, opts.y projected pixels a texel). Else the colour `fill`. water: the frames of the
// shallow and the deep water, and 1 when they move; map: the land's projected top left and size; flow: 1 / the projected size of the texture
// of how much water shows.
const char kQuadHlsl[] = R"(
Texture2D tex : register(t0);
Texture2D<float2> shown : register(t1);
Texture2DArray shallow : register(t2);
Texture2DArray deep : register(t3);
SamplerState smp : register(s0);
SamplerState tiled : register(s1);
cbuffer Quad : register(b0) { float4 dst; float4 src; float4 info; float4 opts; float4 fill; float4 water; float4 map; float4 flow; };
struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
VSOut VS(uint id : SV_VertexID) {
	float2 k = float2(id & 1, id >> 1);
	VSOut o;
	o.pos = float4(lerp(dst.x, dst.z, k.x), lerp(dst.y, dst.w, k.y), 0, 1);
	o.uv = lerp(src.xy, src.zw, k);
	return o;
}
float4 Around(float2 uv, float2 grad) {
	float2 off = max(max(-uv, uv - 1), 0) * info.xy;
	float d = saturate(length(off) / info.z);
	if (d <= 0) return fill;
	float lod = max(0, log2(max(grad.x * info.x, grad.y * info.y) / opts.y)) + 1.5 + 2.5 * saturate(4 * d);
	float2 reach = exp2(lod) * opts.y / info.xy;
	float4 sum = 0;
	[unroll] for (int y = -1; y <= 1; y++) {
		[unroll] for (int x = -1; x <= 1; x++) {
			float2 m = abs(uv + float2(x, y) * reach);
			sum += tex.SampleLevel(smp, 1 - abs(1 - m), lod) * ((2 - abs(x)) * (2 - abs(y)) / 16.0);
		}
	}
	float3 c = (sum.rgb + fill.rgb * (1 - sum.a)) * info.w * lerp(0.5, 0.1, smoothstep(0, 1, d));
	return float4(saturate(c), 1);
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
float4 PS(VSOut i) : SV_Target {
	float2 grad = fwidth(i.uv);
	float2 p = i.uv * map.zw;
	float3 by = Moved(p + map.xy, shown.Sample(smp, p * flow.xy));
	if (opts.x < 0.5) return fill;
	if (opts.x > 1.5) return Around(i.uv, grad);
	float4 land = tex.SampleBias(smp, i.uv, -0.5);
	if (water.z > 0) land.rgb = saturate(land.rgb + by * land.a);
	return float4(saturate(land.rgb * info.w), land.a);
}
)";

// The land's strips at 1:1 (WorldLandStrip), from their array. cam: back-buffer pixels a projected pixel and the back-buffer point of the
// projected origin; ndc: back-buffer pixels to NDC; look.x the brightness, look.y 1 to put the corners on whole back-buffer pixels.
// water: as for the land.
const char kStripHlsl[] = R"(
cbuffer Sprites : register(b0) { float4 cam; float4 ndc; float4 look; float4 water; };
Texture2DArray strips : register(t0);
Texture2DArray<float2> shown : register(t1);
Texture2DArray shallow : register(t2);
Texture2DArray deep : register(t3);
SamplerState smp : register(s0);
SamplerState tiled : register(s1);
SamplerState soft : register(s2);
struct VIn { float4 rect : RECT; float slot : SLOT; uint vid : SV_VertexID; };
struct VOut { float4 pos : SV_Position; float3 uv : TEXCOORD0; float2 p : TEXCOORD1; };
VOut VS(VIn i) {
	float2 k = float2(i.vid & 1, i.vid >> 1);
	float2 b = (i.rect.xy + k * i.rect.zw) * cam.x + cam.yz;
	if (look.y > 0) b = floor(b + 0.5);
	VOut o;
	o.pos = float4(b * ndc.xy + ndc.zw, 0, 1);
	o.uv = float3(k, i.slot);
	o.p = i.rect.xy + k * i.rect.zw;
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
	return float4(c.rgb * look.x, c.a);
}
)";

// The foam of the shores (WorldFoam), over the land and its water. foam: the first mask of its frame, and the frame of its picture.
const char kFoamHlsl[] = R"(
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
	float2 b = p * cam.x + cam.yz;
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
)";

// The instances of game/worldobjects.h (WorldSprite), in the order given, premultiplied. A picture's texels are read as the game keeps them
// (game/worldsprites.h) and coloured here. From a back-buffer pixel a projected pixel on (look.y 1) each shows one texel, as the game's own
// blitters; below, each pixel is the mean of what it covers (the quad grows half a pixel each way so its rim is covered in part too), up to
// six taps a side: nothing is dropped, so nothing flickers as the camera moves. The constants are the strips'; with army.x 1 each shape
// is of its instance's colour alone, as strong as army.y.
const char kSpriteHlsl[] = R"(
cbuffer Sprites : register(b0) { float4 cam; float4 ndc; float4 look; float4 army; };
Texture2D<float4> palettes : register(t0);
Texture2DArray<uint> atlas0 : register(t1);
Texture2DArray<uint> atlas1 : register(t2);
Texture2DArray<uint> atlas2 : register(t3);
Texture2DArray<uint> atlas3 : register(t4);
Texture2DArray<uint> atlas4 : register(t5);
Texture2DArray<uint> atlas5 : register(t6);
struct VIn {
	float4 rect : RECT; uint4 cell : CELL; uint4 look : LOOK; float4 color : COLOR; float alpha : ALPHA; int2 back : BACK; uint vid : SV_VertexID;
};
struct VOut {
	float4 pos : SV_Position; float2 at : TEXCOORD0; nointerpolation float2 size : TEXCOORD1; nointerpolation uint4 cell : TEXCOORD2;
	nointerpolation uint4 look : TEXCOORD3; nointerpolation float4 color : COLOR0; nointerpolation float alpha : TEXCOORD4;
};
VOut VS(VIn i) {
	float2 k = float2(i.vid & 1, i.vid >> 1);
	float grow = look.y > 0 || i.look.x >= 6 ? 0 : 0.5 / cam.x;
	float2 moved = i.back * look.z;
	float2 corner = i.rect.xy + (look.y > 0 ? floor(moved + 0.5) : moved);
	float2 p = corner + k * i.rect.zw + (k * 2 - 1) * grow;
	VOut o;
	o.at = p - corner;
	o.size = i.rect.zw;
	o.cell = i.cell;
	o.look = i.look;
	o.color = i.color;
	o.alpha = i.alpha;
	float2 b = p * cam.x + cam.yz;
	if (look.y > 0) b = floor(b + 0.5);
	// A bar too small to be told apart is left out.
	bool hide = (i.look.x == 6 || i.look.x == 8) && i.rect.w * cam.x < 0.75;
	o.pos = hide ? float4(0, 0, 0, 1) : float4(b * ndc.xy + ndc.zw, 0, 1);
	return o;
}
uint Byte(uint2 at, uint page) {
	int4 p = int4(at, page & 31, 0);
	uint a = page >> 5;
	uint v = 0;
	[branch] if (a == 0) v = atlas0.Load(p);
	else [branch] if (a == 1) v = atlas1.Load(p);
	else [branch] if (a == 2) v = atlas2.Load(p);
	else [branch] if (a == 3) v = atlas3.Load(p);
	else [branch] if (a == 4) v = atlas4.Load(p);
	else v = atlas5.Load(p);
	return v;
}
float4 Texel(int2 t, VOut i) {
	if (any(t < 0) || any(t >= (int2)i.size)) return 0;
	uint2 at = i.cell.xy + (uint2)t;
	uint page = i.cell.z;
	if (i.look.y == 1) {
		uint bits = Byte(uint2(i.cell.x + ((uint)t.x >> 3), at.y), page);
		return ((bits >> ((uint)t.x & 7)) & 1) ? float4(0, 0, 0, 0.5) : float4(0, 0, 0, 0);
	}
	if (i.look.y == 2) {
		uint x = i.cell.x + 2 * (uint)t.x;
		uint v = Byte(uint2(x, at.y), page) | (Byte(uint2(x + 1, at.y), page) << 8);
		if ((v & 0x8000) == 0) return 0;
		float3 c = float3((v >> 10) & 31, (v >> 5) & 31, v & 31) / 31.0;
		if (i.look.x == 3) return float4(c, 1);
		float lum = dot(c, 1.0 / 3.0);
		return i.look.x == 4 ? float4(c, lum) : float4(0, 0, 0, 1 - lum);
	}
	uint v = Byte(at, page);
	if (v == i.look.z) return 0;
	if (i.look.x == 1) return float4(0, 0, 0, 0.5);
	if (i.look.x == 2) return float4(i.color.rgb, 1) * (v / 255.0);
	return float4(palettes.Load(int3(v, i.cell.w, 0)).rgb, 1);
}
float4 Shape(VOut i) {
	if (i.look.x == 7) {
		float2 r = max(i.size * 0.5, 1);
		float2 l = i.at / r - 1;
		float d = length(l);
		float f = max(fwidth(d), 1e-4);
		float ring = max(1 / r.x, 1 / max(r.x * cam.x, 1));
		float a = saturate((d - (1 - ring)) / f + 0.5) * saturate((1 - d) / f + 0.5);
		return float4(i.color.rgb * a, a);
	}
	if (i.look.x == 8) {
		uint x = (uint)max(i.at.x, 0) % 3;
		bool top = i.at.y < 1;
		float3 pale = float3(18, 30, 31) / 31.0, mid = float3(2, 26, 28) / 31.0, dark = float3(0, 3, 23) / 31.0;
		return float4(x == 2 ? float3(0, 0, 0) : top ? (x == 0 ? mid : dark) : (x == 0 ? pale : mid), 1);
	}
	return float4(i.color.rgb, 1) * i.color.a;
}
float4 PS(VOut i) : SV_Target {
	float4 shape = Shape(i);
	float4 c = 0;
	[branch] if (i.look.x >= 6) {
		c = shape;
	}
	else [branch] if (look.y > 0) {
		c = Texel((int2)floor(i.at), i);
	}
	else {
		float span = 1 / cam.x;
		int n = (int)clamp(ceil(span), 1, 6);
		float step = span / n;
		float2 from = i.at - span * 0.5 + step * 0.5;
		[loop] for (int y = 0; y < n; y++) {
			[loop] for (int x = 0; x < n; x++) c += Texel((int2)floor(from + float2(x, y) * step), i);
		}
		c /= n * n;
	}
	if (army.x > 0) return float4(i.color.rgb, 1) * c.a * army.y;
	c *= i.alpha;
	c.rgb *= look.x;
	return c;
}
)";

// What the local player's units see now, into a texture of the explored grid's cells (game/worldfog.h), kept with the brightest:
// an ellipse a viewer (its sight in world units, flattened by the projection), soft over three cells at its rim.
// grid: the grid's projected top left, cells a projected pixel, the projection's flattening; size: the grid's columns and rows.
const char kSeenHlsl[] = R"(
cbuffer Seen : register(b0) { float4 grid; float4 size; };
struct VIn { float4 v : VIEWER; uint vid : SV_VertexID; };
struct VOut { float4 pos : SV_Position; float2 d : TEXCOORD0; float r : TEXCOORD1; };
VOut VS(VIn i) {
	float2 k = float2(i.vid & 1, i.vid >> 1) * 2 - 1;
	float2 r = float2(i.v.z, i.v.z * grid.w) * grid.z;
	float2 e = r + 2;
	float2 t = (i.v.xy - grid.xy) * grid.z + k * e;
	VOut o;
	o.pos = i.v.z > 0 ? float4(t.x / size.x * 2 - 1, 1 - t.y / size.y * 2, 0, 1) : float4(0, 0, 0, 1);
	o.d = k * e / max(r, 0.001);
	o.r = max(r.x, 1);
	return o;
}
float4 PS(VOut i) : SV_Target { return saturate((1 - length(i.d)) * i.r / 3 + 0.5); }
)";

// The fog of war over the world, as the game draws it over everything: black where the local player has not explored, darker where
// none of its units sees (as the game's light outside their sight). It multiplies what is drawn; off the grid it leaves it as it is.
// cam as for the objects; grid: the grid's projected top left and 1 / its projected size; opts: vision on, how dark out of sight, an
// explored grid; dst: the quad in NDC. Both edges fade: the explored grid comes softened
// (SoftenExplored) and both are read through a cubic B-spline, so the cells do not show however close the camera is.
const char kFogHlsl[] = R"(
cbuffer Fog : register(b0) { float4 cam; float4 grid; float4 opts; float4 dst; float4 land; };
Texture2D<float> explored : register(t0);
Texture2D<float> seen : register(t1);
SamplerState smp : register(s0);
float4 VS(uint id : SV_VertexID) : SV_Position {
	float2 k = float2(id & 1, id >> 1);
	return float4(lerp(dst.x, dst.z, k.x), lerp(dst.y, dst.w, k.y), 0, 1);
}
float Soft(Texture2D<float> t, float2 uv) {
	float2 size;
	t.GetDimensions(size.x, size.y);
	float2 p = uv * size - 0.5, i = floor(p), f = p - i, n = 1 - f;
	float2 w0 = n * n * n / 6, w1 = (4 - 6 * f * f + 3 * f * f * f) / 6, w3 = f * f * f / 6;
	float2 g0 = w0 + w1, g1 = 1 - g0;
	float2 a = (i - 0.5 + w1 / g0) / size, b = (i + 1.5 + w3 / g1) / size;
	return lerp(lerp(t.SampleLevel(smp, b, 0), t.SampleLevel(smp, float2(a.x, b.y), 0), g0.x),
		lerp(t.SampleLevel(smp, float2(b.x, a.y), 0), t.SampleLevel(smp, a, 0), g0.x), g0.y);
}
float4 PS(float4 pos : SV_Position) : SV_Target {
	float2 p = (pos.xy - cam.yz) / cam.x;
	// Round the map, the fog of the land mirrored there.
	p = land.xy + (1 - abs(1 - abs((p - land.xy) / land.zw))) * land.zw;
	float2 uv = saturate((p - grid.xy) * grid.zw);
	// Black from the edge of the last explored cell on: the softened grid is 0.5 at that edge and less past it, so the fade is all
	// on explored ground.
	float e = opts.z > 0 ? smoothstep(0, 1, Soft(explored, uv) * 2 - 1) : 1;
	float s = opts.x > 0 ? smoothstep(0, 1, Soft(seen, uv)) : 1;
	float f = e * lerp(opts.y, 1, s);
	return float4(f, f, f, 1);
}
)";

// Whose the settlements are (WorldScene::zones), painted on the land before anything stands on it: a line round each in its owner's
// colour, as wide on screen at any z, that fades away inwards and, sooner, outwards. The corners grow as a circle on the ground looks, so
// the shape is round. Over the objects, from afar, only a faint tint of the inside. cam and grid as for the fog; opts: how wide the line is
// and how strong, the brightness, an explored grid (nothing shows where the local player has not explored); more: 1 / the back buffer's
// size, how much more than its own the corners grow, how much of it all shows; soft: how far the line fades inwards and outwards, from how strong, and the
// tint of the inside.
const char kZoneHlsl[] = R"(
cbuffer Owned : register(b0) { float4 cam; float4 grid; float4 opts; float4 more; float4 soft; };
Texture2D<float> explored : register(t0);
SamplerState smp : register(s0);
// A circle on the ground is 181 / 256 as tall as wide: distances are taken with y this much longer.
static const float2 kGround = float2(1, 256.0 / 181.0);
struct VIn { float4 v[8] : CORNERS; float4 color : COLOR; uint count : COUNT; float grow : GROW; uint vid : SV_VertexID; };
struct VOut { float4 pos : SV_Position; nointerpolation float4 v[8] : TEXCOORD0; nointerpolation float3 color : COLOR0; nointerpolation uint count : TEXCOORD8; nointerpolation float grow : TEXCOORD9; };
VOut VS(VIn i) {
	VOut o;
	float2 low = 1e9, high = -1e9;
	for (uint k = 0; k < 16; k++) {
		float2 p = (k & 1 ? i.v[k >> 1].zw : i.v[k >> 1].xy) * cam.x + cam.yz;
		if (k & 1) o.v[k >> 1].zw = p * kGround;
		else o.v[k >> 1].xy = p * kGround;
		if (k < i.count) {
			low = min(low, p);
			high = max(high, p);
		}
	}
	o.grow = i.grow * cam.x + more.z;
	float grow = o.grow + opts.x + soft.y + 2;
	float2 at = lerp(low - grow, high + grow, float2(i.vid & 1, i.vid >> 1));
	o.pos = float4(at * more.xy * float2(2, -2) + float2(-1, 1), 0, 1);
	o.color = i.color.rgb;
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
	if (opts.w > 0) seen = smoothstep(0, 1, explored.SampleLevel(smp, saturate(((i.pos.xy - cam.yz) / cam.x - grid.xy) * grid.zw), 0) * 2 - 1);
	float fade = saturate(1 - abs(d) / max(d < 0 ? soft.x : soft.y, 1e-3));
	float4 c = 0;
	Over(c, i.color, soft.w * smoothstep(0, 1, saturate(0.5 - d / 3)));
	Over(c, i.color, soft.z * fade * fade);
	Over(c, i.color, opts.y * saturate(0.5 + opts.x * 0.5 - abs(d)));
	c.rgb *= opts.z;
	return c * seen * more.w;
}
)";

// Whose the soldiers are, over the fog: their shapes (WorldScene::armies, drawn before into a texture as large as the back buffer, in
// their owner's colour) filled with most of that colour and a thin line of it round them. The constants are the zones'.
const char kArmyHlsl[] = R"(
cbuffer Owned : register(b0) { float4 cam; float4 grid; float4 opts; float4 more; };
Texture2D<float> explored : register(t0);
Texture2D shapes : register(t1);
SamplerState smp : register(s0);
float4 VS(uint id : SV_VertexID) : SV_Position { return float4(float2(id & 1, id >> 1) * float2(2, -2) + float2(-1, 1), 0, 1); }
void Over(inout float4 d, float3 c, float a) { d = float4(c * a + d.rgb * (1 - a), a + d.a * (1 - a)); }
float4 PS(float4 pos : SV_Position) : SV_Target {
	float2 uv = pos.xy * more.xy;
	float4 here = shapes.SampleLevel(smp, uv, 0), sum = here;
	float by = here.a, beyond = 0;
	[unroll] for (int i = 0; i < 8; i++) {
		float2 way;
		sincos(i * 0.7853982, way.y, way.x);
		way *= more.xy * opts.x;
		float4 a = shapes.SampleLevel(smp, uv + way, 0);
		sum += a;
		by = max(by, a.a);
		beyond = max(beyond, shapes.SampleLevel(smp, uv + way * 1.9, 0).a);
	}
	float seen = 1;
	if (opts.w > 0) seen = smoothstep(0, 1, explored.SampleLevel(smp, saturate(((pos.xy - cam.yz) / cam.x - grid.xy) * grid.zw), 0) * 2 - 1);
	float3 color = sum.rgb / max(sum.a, 0.001);
	float4 c = 0;
	Over(c, 0, 0.3 * saturate(beyond * 1.5) * (1 - by));
	Over(c, color, saturate(by * 1.5) * (1 - here.a));
	Over(c, color, here.a * opts.y);
	c.rgb *= opts.z;
	return c * seen;
}
)";

// The supply routes (game/supplyroutes.h), over the fog: still dots in the owner's colour, through which a shade of it flows, one for every
// three dots, towards the settlement supplied, and a head there, as wide on screen at any z. look: the brightness, back-buffer pixels
// a logical one, how far the shade has gone to the next one's place and how much of the routes shows.
const char kRouteHlsl[] = R"(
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
	float last = floor((stop - 5 - start) / 11);
	if (last >= 0) {
		float n = clamp(round((i.p.x - start) / 11), 0, last), r = length(float2(i.p.x - (start + 11 * n), i.p.y));
		// By the pixel, not by the dot: it is seen going in by one side and out by the other.
		float wave = 0.5 + 0.5 * cos(6.2831853 * ((i.p.x - start) / 33 - look.z));
		Over(c, 0, 0.4 * Cover(3.9 - r));
		Over(c, lerp(i.color, shade, wave * sqrt(wave)), Cover(3.2 - r));
	}
	Over(c, 0, 0.4 * Head(i.p, tip, 1.2));
	Over(c, i.color, Head(i.p, tip, 0));
	c *= look.w;
	c.rgb *= look.x;
	return c;
}
)";

// The dots of the routes of what is selected (game/unitroutes.h), over the fog, in pixels of the back buffer. ends: the centre, the radius and
// the width of the dark rim round it.
const char kDotHlsl[] = R"(
cbuffer Sprites : register(b0) { float4 cam; float4 ndc; float4 look; };
struct VIn { float4 ends : ENDS; float4 color : COLOR; uint vid : SV_VertexID; };
struct VOut { float4 pos : SV_Position; float2 p : TEXCOORD0; nointerpolation float2 size : TEXCOORD1; nointerpolation float3 color : COLOR0; };
VOut VS(VIn i) {
	VOut o;
	o.p = (float2(i.vid & 1, i.vid >> 1) * 2 - 1) * (i.ends.z + i.ends.w + 1);
	o.size = i.ends.zw;
	o.color = i.color.rgb;
	o.pos = float4((i.ends.xy + o.p) * ndc.xy + ndc.zw, 0, 1);
	return o;
}
float4 PS(VOut i) : SV_Target {
	float r = length(i.p), body = saturate(i.size.x - r + 0.5), rim = 0.65 * saturate(i.size.x + i.size.y - r + 0.5);
	return float4(i.color * body * look.x, body + rim * (1 - body));
}
)";

struct RouteInstance {
	float ends[4];
	uint32_t rgba;
};
struct QuadConstants {
	float dst[4], src[4], info[4], opts[4], fill[4], water[4], map[4], flow[4];
};
struct SpriteConstants {
	float cam[4], ndc[4], look[4], army[4];
};
struct SeenConstants {
	float grid[4], size[4];
};
struct FogConstants {
	float cam[4], grid[4], opts[4], dst[4], land[4];
};
struct OwnedConstants {
	float cam[4], grid[4], opts[4], more[4], soft[4];
};

template <class T> void SafeRelease(T *&p)
{
	if (p) {
		p->Release();
		p = nullptr;
	}
}

struct Resources {
	bool tried = false, ok = false;
	ID3D11Device *dev = nullptr;
	ID3D11VertexShader *quadVs = nullptr, *stripVs = nullptr, *spriteVs = nullptr, *seenVs = nullptr, *fogVs = nullptr, *routeVs = nullptr, *dotVs = nullptr, *zoneVs = nullptr, *armyVs = nullptr, *foamVs = nullptr;
	ID3D11PixelShader *quadPs = nullptr, *stripPs = nullptr, *spritePs = nullptr, *seenPs = nullptr, *fogPs = nullptr, *routePs = nullptr, *dotPs = nullptr, *zonePs = nullptr, *armyPs = nullptr, *foamPs = nullptr;
	ID3D11InputLayout *stripLayout = nullptr, *spriteLayout = nullptr, *seenLayout = nullptr, *routeLayout = nullptr, *zoneLayout = nullptr, *foamLayout = nullptr;
	ID3D11Buffer *quadCb = nullptr, *spriteCb = nullptr, *seenCb = nullptr, *fogCb = nullptr, *ownedCb = nullptr;
	ID3D11RasterizerState *scissor = nullptr;
	ID3D11BlendState *premultiplied = nullptr, *brightest = nullptr, *multiply = nullptr;
	ID3D11SamplerState *linear = nullptr, *point = nullptr, *tiled = nullptr, *tiledPoint = nullptr;
	// The far land (game/worldterrain.h): one texture with every mip level, made again from its strips with GenerateMips.
	DXGI_FORMAT landFormat = DXGI_FORMAT_UNKNOWN;
	int landMaxSide = 0, landTexelBytes = 0;
	size_t landBudget = 0;
	ID3D11Texture2D *land = nullptr;
	ID3D11ShaderResourceView *landSrv = nullptr;
	WorldTerrainLayout landLayout;
	int landStrips = 0;
	bool landDirty = false, landWhole = false;
	int64_t landMipsAt = 0;
	// What moves of it (game/worldwater.h), null while the water is still: the pictures of the waters and the foam, the game's masks, how much
	// water the far land and the strips near the camera show, and the squares with foam.
	std::shared_ptr<const WorldWater> water;
	bool waterTried = false, waterDirty = false;
	ID3D11ShaderResourceView *shallowSrv = nullptr, *deepSrv = nullptr, *foamSrv = nullptr, *maskSrv = nullptr, *farWaterSrv = nullptr, *nearWaterSrv = nullptr;
	ID3D11Texture2D *farWater = nullptr, *nearWater = nullptr;
	ID3D11Buffer *shores = nullptr;
	UINT shoreCount = 0;
	std::vector<WorldTerrainTile> landTaken;
	std::vector<uint32_t> landBgra;
	// The land near the camera: an array of its strips at 1:1.
	ID3D11Texture2D *nearLand = nullptr;
	ID3D11ShaderResourceView *nearSrv = nullptr;
	bool nearTried = false;
	std::vector<WorldNearPiece> nearTaken;
	ID3D11Buffer *landInstances = nullptr;
	UINT landRoom = 0, landCount = 0;
	// The objects: the atlas of their pictures, an array at a time as they come, their palettes, whose they are (WorldSpritesEpoch), and
	// the instances.
	ID3D11Texture2D *atlas[kWorldAtlasArrays] = {}, *palettes = nullptr;
	ID3D11ShaderResourceView *atlasSrv[kWorldAtlasArrays] = {}, *palettesSrv = nullptr;
	int atlasRoom = 0;
	bool atlasFailed = false;
	uint64_t epoch = 0;
	WorldSpriteUploads uploads;
	ID3D11Buffer *sprites = nullptr, *viewers = nullptr;
	// What goes over the fog: the supply routes and the selection box's four sides.
	ID3D11Buffer *marks = nullptr, *routes = nullptr, *dots = nullptr;
	UINT markRoom = 0, markCount = 0, routeRoom = 0, routeCount = 0, dotRoom = 0, dotCount = 0;
	// Whose things are: the settlements, and the soldiers with the texture of their shapes, as large as the back buffer.
	ID3D11Buffer *zones = nullptr, *armies = nullptr;
	UINT zoneRoom = 0, zoneCount = 0, armyRoom = 0, armyCount = 0;
	ID3D11ShaderResourceView *shapesSrv = nullptr;
	ID3D11RenderTargetView *shapesRtv = nullptr;
	int shapesW = 0, shapesH = 0;
	// The respawn timers' letters: the texts they are of, their height and where each is in their picture.
	ID3D11ShaderResourceView *labelsSrv = nullptr;
	std::vector<std::string> labelTexts;
	int labelsPx = 0;
	WorldLabels labels;
	UINT spriteRoom = 0, viewerRoom = 0, spriteCount = 0, viewerCount = 0;
	uint64_t sceneSerial = 0, frameSerial = 0;
	// The fog: the explored grid and what is seen now, in its cells.
	ID3D11Texture2D *explored = nullptr, *seen = nullptr;
	ID3D11ShaderResourceView *exploredSrv = nullptr, *seenSrv = nullptr;
	ID3D11RenderTargetView *seenRtv = nullptr;
	uint64_t exploredId = 0;
	int fogCols = 0, fogRows = 0;
	float fogX0 = 0, fogY0 = 0, fogCell = 1;
	// The match the textures above are of (game/worldzoom.h's WorldZoomMatchSerial).
	uint64_t match = 0;
};
Resources g;

// The far land's mip levels are made again at most this often while its strips come, and once when the last strip is in.
const double kLandMipsEverySeconds = 1.0;
// A buffer of instances is made again smaller when it holds this many and four times what it is given.
const UINT kInstancesKeep = 65536;
// What the far land's texture may take of the card's memory, its mips included.
const size_t kLandBudgetLeast = static_cast<size_t>(171) << 20, kLandBudgetMost = static_cast<size_t>(512) << 20;
// Strips taken from game/worldterrain.h with each frame.
const size_t kLandStripsAFrame = 256;
// Pictures of the objects put on the card with each frame, in bytes; an array of the atlas takes this much.
const size_t kPicturesAFrame = static_cast<size_t>(12) << 20;
const size_t kAtlasArrayBytes = static_cast<size_t>(kWorldAtlasSide) * kWorldAtlasSide * kWorldAtlasArrayPages;
// What is out of sight is this dark.
const float kOutOfSight = 0.5f;
// The land mirrored round the map is at its darkest this far from it, in parts of the map's shorter side.
const float kAroundFade = 0.45f;
// Where nothing is drawn yet.
const float kVoid[4] = {0.07f, 0.07f, 0.07f, 1.0f};

struct Timing {
	int64_t freq = 0, since = 0, total = 0, worst = 0;
	int passes = 0;
	int64_t instances = 0, blobs = 0, blobBytes = 0, strips = 0;
};
Timing g_timing;

void ReleaseWater()
{
	SafeRelease(g.shores);
	SafeRelease(g.nearWaterSrv);
	SafeRelease(g.nearWater);
	SafeRelease(g.farWaterSrv);
	SafeRelease(g.farWater);
	SafeRelease(g.maskSrv);
	SafeRelease(g.foamSrv);
	SafeRelease(g.deepSrv);
	SafeRelease(g.shallowSrv);
	g.water.reset();
	g.waterDirty = false;
	g.shoreCount = 0;
}

void ReleaseLand()
{
	ReleaseWater();
	SafeRelease(g.landSrv);
	SafeRelease(g.land);
	g.landLayout = WorldTerrainLayout();
	g.landStrips = 0;
	g.landDirty = g.landWhole = false;
}

void ReleaseFog()
{
	SafeRelease(g.seenRtv);
	SafeRelease(g.seenSrv);
	SafeRelease(g.seen);
	SafeRelease(g.exploredSrv);
	SafeRelease(g.explored);
	g.exploredId = 0;
	g.fogCols = g.fogRows = 0;
}

void ReleaseShapes()
{
	SafeRelease(g.shapesRtv);
	SafeRelease(g.shapesSrv);
	g.shapesW = g.shapesH = 0;
}

void ReleaseAtlas()
{
	for (int i = 0; i < kWorldAtlasArrays; i++) {
		SafeRelease(g.atlasSrv[i]);
		SafeRelease(g.atlas[i]);
	}
	SafeRelease(g.palettesSrv);
	SafeRelease(g.palettes);
}

// What is kept of a match: its strips near the camera, the instances and the fog. The far land goes with its layout (WorldGpuPump), the
// pictures of its objects with theirs (PumpPictures).
void ReleaseMatch()
{
	ReleaseFog();
	ReleaseShapes();
	SafeRelease(g.zones);
	SafeRelease(g.armies);
	g.zoneRoom = g.zoneCount = g.armyRoom = g.armyCount = 0;
	SafeRelease(g.nearSrv);
	SafeRelease(g.nearLand);
	g.nearTried = false;
	SafeRelease(g.viewers);
	SafeRelease(g.marks);
	SafeRelease(g.routes);
	SafeRelease(g.dots);
	SafeRelease(g.labelsSrv);
	g.labelTexts.clear();
	g.labelsPx = 0;
	g.markRoom = g.markCount = g.routeRoom = g.routeCount = g.dotRoom = g.dotCount = 0;
	SafeRelease(g.sprites);
	SafeRelease(g.landInstances);
	g.spriteRoom = g.viewerRoom = g.spriteCount = g.viewerCount = g.landRoom = g.landCount = 0;
	g.sceneSerial = g.frameSerial = 0;
	g.nearTaken = std::vector<WorldNearPiece>();
	g.landTaken = std::vector<WorldTerrainTile>();
	g.landBgra = std::vector<uint32_t>();
}

void ReleaseAll()
{
	ReleaseMatch();
	ReleaseAtlas();
	ReleaseLand();
	SafeRelease(g.tiledPoint);
	SafeRelease(g.tiled);
	SafeRelease(g.point);
	SafeRelease(g.linear);
	SafeRelease(g.multiply);
	SafeRelease(g.brightest);
	SafeRelease(g.premultiplied);
	SafeRelease(g.scissor);
	SafeRelease(g.ownedCb);
	SafeRelease(g.fogCb);
	SafeRelease(g.seenCb);
	SafeRelease(g.spriteCb);
	SafeRelease(g.quadCb);
	SafeRelease(g.foamLayout);
	SafeRelease(g.zoneLayout);
	SafeRelease(g.routeLayout);
	SafeRelease(g.seenLayout);
	SafeRelease(g.spriteLayout);
	SafeRelease(g.stripLayout);
	SafeRelease(g.foamPs);
	SafeRelease(g.armyPs);
	SafeRelease(g.zonePs);
	SafeRelease(g.dotPs);
	SafeRelease(g.routePs);
	SafeRelease(g.fogPs);
	SafeRelease(g.seenPs);
	SafeRelease(g.spritePs);
	SafeRelease(g.stripPs);
	SafeRelease(g.quadPs);
	SafeRelease(g.foamVs);
	SafeRelease(g.armyVs);
	SafeRelease(g.zoneVs);
	SafeRelease(g.dotVs);
	SafeRelease(g.routeVs);
	SafeRelease(g.fogVs);
	SafeRelease(g.seenVs);
	SafeRelease(g.spriteVs);
	SafeRelease(g.stripVs);
	SafeRelease(g.quadVs);
}

ID3DBlob *Compile(const char *source, const char *entry, const char *target)
{
	ID3DBlob *blob = nullptr, *err = nullptr;
	if (FAILED(D3DCompile(source, strlen(source), nullptr, nullptr, nullptr, entry, target, 0, 0, &blob, &err))) {
		LogE("render", "world: error compiling %s: %s", entry, err ? static_cast<const char *>(err->GetBufferPointer()) : "?");
		SafeRelease(blob);
	}
	SafeRelease(err);
	return blob;
}

bool MakeConstants(ID3D11Device *dev, UINT bytes, ID3D11Buffer *&cb)
{
	D3D11_BUFFER_DESC cbd = {};
	cbd.Usage = D3D11_USAGE_DYNAMIC;
	cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	cbd.ByteWidth = bytes;
	return SUCCEEDED(dev->CreateBuffer(&cbd, nullptr, &cb));
}

bool Create(ID3D11Device *dev)
{
	ID3DBlob *quadVs = Compile(kQuadHlsl, "VS", "vs_4_0"), *quadPs = Compile(kQuadHlsl, "PS", "ps_4_0");
	ID3DBlob *stripVs = Compile(kStripHlsl, "VS", "vs_4_0"), *stripPs = Compile(kStripHlsl, "PS", "ps_4_0");
	ID3DBlob *spriteVs = Compile(kSpriteHlsl, "VS", "vs_4_0"), *spritePs = Compile(kSpriteHlsl, "PS", "ps_4_0");
	ID3DBlob *seenVs = Compile(kSeenHlsl, "VS", "vs_4_0"), *seenPs = Compile(kSeenHlsl, "PS", "ps_4_0");
	ID3DBlob *fogVs = Compile(kFogHlsl, "VS", "vs_4_0"), *fogPs = Compile(kFogHlsl, "PS", "ps_4_0");
	ID3DBlob *routeVs = Compile(kRouteHlsl, "VS", "vs_4_0"), *routePs = Compile(kRouteHlsl, "PS", "ps_4_0");
	ID3DBlob *dotVs = Compile(kDotHlsl, "VS", "vs_4_0"), *dotPs = Compile(kDotHlsl, "PS", "ps_4_0");
	ID3DBlob *zoneVs = Compile(kZoneHlsl, "VS", "vs_4_0"), *zonePs = Compile(kZoneHlsl, "PS", "ps_4_0");
	ID3DBlob *armyVs = Compile(kArmyHlsl, "VS", "vs_4_0"), *armyPs = Compile(kArmyHlsl, "PS", "ps_4_0");
	ID3DBlob *foamVs = Compile(kFoamHlsl, "VS", "vs_4_0"), *foamPs = Compile(kFoamHlsl, "PS", "ps_4_0");
	bool ok = foamVs && foamPs && quadVs && quadPs && stripVs && stripPs && spriteVs && spritePs && seenVs && seenPs && fogVs && fogPs && routeVs && routePs && dotVs && dotPs && zoneVs && zonePs && armyVs && armyPs;
	ok = ok && SUCCEEDED(dev->CreateVertexShader(quadVs->GetBufferPointer(), quadVs->GetBufferSize(), nullptr, &g.quadVs));
	ok = ok && SUCCEEDED(dev->CreatePixelShader(quadPs->GetBufferPointer(), quadPs->GetBufferSize(), nullptr, &g.quadPs));
	ok = ok && SUCCEEDED(dev->CreateVertexShader(stripVs->GetBufferPointer(), stripVs->GetBufferSize(), nullptr, &g.stripVs));
	ok = ok && SUCCEEDED(dev->CreatePixelShader(stripPs->GetBufferPointer(), stripPs->GetBufferSize(), nullptr, &g.stripPs));
	ok = ok && SUCCEEDED(dev->CreateVertexShader(spriteVs->GetBufferPointer(), spriteVs->GetBufferSize(), nullptr, &g.spriteVs));
	ok = ok && SUCCEEDED(dev->CreatePixelShader(spritePs->GetBufferPointer(), spritePs->GetBufferSize(), nullptr, &g.spritePs));
	ok = ok && SUCCEEDED(dev->CreateVertexShader(seenVs->GetBufferPointer(), seenVs->GetBufferSize(), nullptr, &g.seenVs));
	ok = ok && SUCCEEDED(dev->CreatePixelShader(seenPs->GetBufferPointer(), seenPs->GetBufferSize(), nullptr, &g.seenPs));
	ok = ok && SUCCEEDED(dev->CreateVertexShader(fogVs->GetBufferPointer(), fogVs->GetBufferSize(), nullptr, &g.fogVs));
	ok = ok && SUCCEEDED(dev->CreatePixelShader(fogPs->GetBufferPointer(), fogPs->GetBufferSize(), nullptr, &g.fogPs));
	ok = ok && SUCCEEDED(dev->CreateVertexShader(routeVs->GetBufferPointer(), routeVs->GetBufferSize(), nullptr, &g.routeVs));
	ok = ok && SUCCEEDED(dev->CreatePixelShader(routePs->GetBufferPointer(), routePs->GetBufferSize(), nullptr, &g.routePs));
	ok = ok && SUCCEEDED(dev->CreateVertexShader(dotVs->GetBufferPointer(), dotVs->GetBufferSize(), nullptr, &g.dotVs));
	ok = ok && SUCCEEDED(dev->CreatePixelShader(dotPs->GetBufferPointer(), dotPs->GetBufferSize(), nullptr, &g.dotPs));
	ok = ok && SUCCEEDED(dev->CreateVertexShader(zoneVs->GetBufferPointer(), zoneVs->GetBufferSize(), nullptr, &g.zoneVs));
	ok = ok && SUCCEEDED(dev->CreatePixelShader(zonePs->GetBufferPointer(), zonePs->GetBufferSize(), nullptr, &g.zonePs));
	ok = ok && SUCCEEDED(dev->CreateVertexShader(armyVs->GetBufferPointer(), armyVs->GetBufferSize(), nullptr, &g.armyVs));
	ok = ok && SUCCEEDED(dev->CreatePixelShader(armyPs->GetBufferPointer(), armyPs->GetBufferSize(), nullptr, &g.armyPs));
	ok = ok && SUCCEEDED(dev->CreateVertexShader(foamVs->GetBufferPointer(), foamVs->GetBufferSize(), nullptr, &g.foamVs));
	ok = ok && SUCCEEDED(dev->CreatePixelShader(foamPs->GetBufferPointer(), foamPs->GetBufferSize(), nullptr, &g.foamPs));
	// One instance a picture: WorldSprite, WorldLandStrip and WorldViewer of game/worldobjects.h.
	const D3D11_INPUT_ELEMENT_DESC sprite[] = {
		{"RECT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
		{"CELL", 0, DXGI_FORMAT_R16G16B16A16_UINT, 0, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
		{"LOOK", 0, DXGI_FORMAT_R8G8B8A8_UINT, 0, 24, D3D11_INPUT_PER_INSTANCE_DATA, 1},
		{"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 28, D3D11_INPUT_PER_INSTANCE_DATA, 1},
		{"ALPHA", 0, DXGI_FORMAT_R32_FLOAT, 0, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1},
		{"BACK", 0, DXGI_FORMAT_R16G16_SINT, 0, 36, D3D11_INPUT_PER_INSTANCE_DATA, 1},
	};
	const D3D11_INPUT_ELEMENT_DESC strip[] = {
		{"RECT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
		{"SLOT", 0, DXGI_FORMAT_R32_FLOAT, 0, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
	};
	const D3D11_INPUT_ELEMENT_DESC foam[] = {
		{"AT", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
		{"OF", 0, DXGI_FORMAT_R8G8B8A8_UINT, 0, 8, D3D11_INPUT_PER_INSTANCE_DATA, 1},
	};
	ok = ok && SUCCEEDED(dev->CreateInputLayout(foam, 2, foamVs->GetBufferPointer(), foamVs->GetBufferSize(), &g.foamLayout));
	const D3D11_INPUT_ELEMENT_DESC viewer[] = {{"VIEWER", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1}};
	const D3D11_INPUT_ELEMENT_DESC route[] = {
		{"ENDS", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
		{"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
	};
	// WorldZone of game/worldobjects.h: its corners two by two.
	static_assert(kZoneCorners == 16 && sizeof(WorldZone) == 140, "the presenter reads a zone as this");
	D3D11_INPUT_ELEMENT_DESC zone[11] = {};
	for (UINT i = 0; i < 8; i++) zone[i] = {"CORNERS", i, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16 * i, D3D11_INPUT_PER_INSTANCE_DATA, 1};
	zone[8] = {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 128, D3D11_INPUT_PER_INSTANCE_DATA, 1};
	zone[9] = {"COUNT", 0, DXGI_FORMAT_R32_UINT, 0, 132, D3D11_INPUT_PER_INSTANCE_DATA, 1};
	zone[10] = {"GROW", 0, DXGI_FORMAT_R32_FLOAT, 0, 136, D3D11_INPUT_PER_INSTANCE_DATA, 1};
	ok = ok && SUCCEEDED(dev->CreateInputLayout(zone, 11, zoneVs->GetBufferPointer(), zoneVs->GetBufferSize(), &g.zoneLayout));
	ok = ok && SUCCEEDED(dev->CreateInputLayout(route, 2, routeVs->GetBufferPointer(), routeVs->GetBufferSize(), &g.routeLayout));
	ok = ok && SUCCEEDED(dev->CreateInputLayout(sprite, 6, spriteVs->GetBufferPointer(), spriteVs->GetBufferSize(), &g.spriteLayout));
	ok = ok && SUCCEEDED(dev->CreateInputLayout(strip, 2, stripVs->GetBufferPointer(), stripVs->GetBufferSize(), &g.stripLayout));
	ok = ok && SUCCEEDED(dev->CreateInputLayout(viewer, 1, seenVs->GetBufferPointer(), seenVs->GetBufferSize(), &g.seenLayout));
	for (ID3DBlob *b : {quadVs, quadPs, stripVs, stripPs, spriteVs, spritePs, seenVs, seenPs, fogVs, fogPs, routeVs, routePs, dotVs, dotPs, zoneVs, zonePs, armyVs, armyPs, foamVs, foamPs}) {
		if (b) b->Release();
	}
	ok = ok && MakeConstants(dev, sizeof(QuadConstants), g.quadCb) && MakeConstants(dev, sizeof(SpriteConstants), g.spriteCb) &&
		MakeConstants(dev, sizeof(SeenConstants), g.seenCb) && MakeConstants(dev, sizeof(FogConstants), g.fogCb) &&
		MakeConstants(dev, sizeof(OwnedConstants), g.ownedCb);

	D3D11_RASTERIZER_DESC rd = {};
	rd.FillMode = D3D11_FILL_SOLID;
	rd.CullMode = D3D11_CULL_NONE;
	rd.DepthClipEnable = TRUE;
	rd.ScissorEnable = TRUE;
	ok = ok && SUCCEEDED(dev->CreateRasterizerState(&rd, &g.scissor));

	D3D11_BLEND_DESC bd = {};
	D3D11_RENDER_TARGET_BLEND_DESC &rt = bd.RenderTarget[0];
	rt.BlendEnable = TRUE;
	rt.SrcBlend = D3D11_BLEND_ONE;
	rt.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
	rt.BlendOp = D3D11_BLEND_OP_ADD;
	rt.SrcBlendAlpha = D3D11_BLEND_ONE;
	rt.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
	rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
	rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
	ok = ok && SUCCEEDED(dev->CreateBlendState(&bd, &g.premultiplied));
	rt.SrcBlend = rt.DestBlend = rt.SrcBlendAlpha = rt.DestBlendAlpha = D3D11_BLEND_ONE;
	rt.BlendOp = rt.BlendOpAlpha = D3D11_BLEND_OP_MAX;
	ok = ok && SUCCEEDED(dev->CreateBlendState(&bd, &g.brightest));
	rt.SrcBlend = D3D11_BLEND_ZERO;
	rt.DestBlend = D3D11_BLEND_SRC_COLOR;
	rt.SrcBlendAlpha = D3D11_BLEND_ZERO;
	rt.DestBlendAlpha = D3D11_BLEND_ONE;
	rt.BlendOp = rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
	ok = ok && SUCCEEDED(dev->CreateBlendState(&bd, &g.multiply));

	D3D11_SAMPLER_DESC smp = {};
	smp.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	smp.AddressU = smp.AddressV = smp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	smp.MaxLOD = D3D11_FLOAT32_MAX;
	ok = ok && SUCCEEDED(dev->CreateSamplerState(&smp, &g.linear));
	// Past one back-buffer pixel a texel, each texel a block: the minification still takes the mip levels.
	smp.Filter = D3D11_FILTER_MIN_LINEAR_MAG_MIP_POINT;
	ok = ok && SUCCEEDED(dev->CreateSamplerState(&smp, &g.point));
	smp.AddressU = smp.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
	ok = ok && SUCCEEDED(dev->CreateSamplerState(&smp, &g.tiledPoint));
	smp.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	ok = ok && SUCCEEDED(dev->CreateSamplerState(&smp, &g.tiled));
	if (!ok) ReleaseAll();
	return ok;
}

// The card's own memory, and the system's it may use.
struct CardMemory {
	uint64_t own = 0, shared = 0;
};

CardMemory MemoryOf(ID3D11Device *dev)
{
	CardMemory m;
	IDXGIDevice *dxgi = nullptr;
	IDXGIAdapter *adapter = nullptr;
	if (SUCCEEDED(dev->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void **>(&dxgi))) && SUCCEEDED(dxgi->GetAdapter(&adapter))) {
		DXGI_ADAPTER_DESC d = {};
		if (SUCCEEDED(adapter->GetDesc(&d))) m = {d.DedicatedVideoMemory, d.SharedSystemMemory};
	}
	SafeRelease(adapter);
	SafeRelease(dxgi);
	return m;
}

// What the far land's texture may take: a sixth of the card's own memory, of which this process of 32 bits is told 3 GB at most. From there
// on the largest maps are kept at 1:2, as sharp as the game's own land up to z 0.5.
size_t LandBudget(const CardMemory &m)
{
	return static_cast<size_t>(std::clamp<uint64_t>(m.own / 6, kLandBudgetLeast, kLandBudgetMost));
}

// How many pages of pictures the card is asked to hold: a quarter of its memory (of the half of the system's it may use, when it has
// little of its own), in whole arrays.
int PicturesRoom(const CardMemory &m)
{
	const uint64_t bytes = std::max(m.own, m.shared / 2);
	return static_cast<int>(std::clamp<uint64_t>(bytes / 4 / kAtlasArrayBytes, 1, kWorldAtlasArrays)) * kWorldAtlasArrayPages;
}

bool Ready(ID3D11Device *dev)
{
	if (g.tried) return g.ok && g.dev == dev;
	g.tried = true;
	g.dev = dev;
	g.ok = Create(dev);
	if (g.ok) {
		LARGE_INTEGER f;
		QueryPerformanceFrequency(&f);
		g_timing.freq = f.QuadPart > 0 ? f.QuadPart : 1;
		// The land is kept in the game's own 16-bit format when the card can sample it and make its mips, else in 32 bits.
		const UINT need = D3D11_FORMAT_SUPPORT_TEXTURE2D | D3D11_FORMAT_SUPPORT_SHADER_SAMPLE | D3D11_FORMAT_SUPPORT_RENDER_TARGET | D3D11_FORMAT_SUPPORT_MIP |
			D3D11_FORMAT_SUPPORT_MIP_AUTOGEN;
		int bytes = 0;
		UINT support = 0;
		if (SUCCEEDED(dev->CheckFormatSupport(DXGI_FORMAT_B5G5R5A1_UNORM, &support)) && (support & need) == need) {
			g.landFormat = DXGI_FORMAT_B5G5R5A1_UNORM;
			bytes = 2;
		}
		else if (SUCCEEDED(dev->CheckFormatSupport(DXGI_FORMAT_B8G8R8A8_UNORM, &support)) && (support & need) == need) {
			g.landFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
			bytes = 4;
		}
		const int maxSide = dev->GetFeatureLevel() >= D3D_FEATURE_LEVEL_11_0 ? D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION : 8192;
		const CardMemory memory = MemoryOf(dev);
		g.landMaxSide = bytes ? maxSide : 0;
		g.landTexelBytes = bytes;
		g.landBudget = LandBudget(memory);
		WorldTerrainSetPresenter(g.landMaxSide, g.landTexelBytes, g.landBudget);
		g.atlasRoom = PicturesRoom(memory);
		WorldSpritesSetRoom(g.atlasRoom);
		LogI("render", "world: ready (land in %d-bit texels, up to %d a side and %zu MB; up to %d pages of %d x %d for the objects)", bytes * 8, maxSide,
			g.landBudget >> 20, g.atlasRoom, kWorldAtlasSide, kWorldAtlasSide);
		if (!bytes) LogW("render", "world: the card cannot keep the land with its mips; the land is not drawn");
	}
	else {
		LogE("render", "world: its shaders or states could not be made; the continuous zoom stays off");
		WorldCamSetPresenterReady(false);
	}
	return g.ok;
}

// An R8 texture of w x h for the shaders, empty.
bool MakeTexture(int w, int h, DXGI_FORMAT format, ID3D11Texture2D *&tex, ID3D11ShaderResourceView *&srv)
{
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = w;
	td.Height = h;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = format;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	if (FAILED(g.dev->CreateTexture2D(&td, nullptr, &tex)) || FAILED(g.dev->CreateShaderResourceView(tex, nullptr, &srv))) {
		SafeRelease(tex);
		return false;
	}
	return true;
}

// A texture for the layout with every mip level, transparent.
bool MakeLand(ID3D11DeviceContext *ctx, const WorldTerrainLayout &layout)
{
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = layout.w;
	td.Height = layout.h;
	td.MipLevels = 0;
	td.ArraySize = 1;
	td.Format = g.landFormat;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
	td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
	ID3D11RenderTargetView *rtv = nullptr;
	const bool ok = SUCCEEDED(g.dev->CreateTexture2D(&td, nullptr, &g.land)) && SUCCEEDED(g.dev->CreateShaderResourceView(g.land, nullptr, &g.landSrv)) &&
		SUCCEEDED(g.dev->CreateRenderTargetView(g.land, nullptr, &rtv));
	if (!ok) {
		SafeRelease(g.landSrv);
		SafeRelease(g.land);
		return false;
	}
	const float clear[4] = {0, 0, 0, 0};
	ctx->ClearRenderTargetView(rtv, clear);
	SafeRelease(rtv);
	ctx->GenerateMips(g.landSrv);
	return true;
}

// An array of pictures one under another, each with its mip levels.
bool MakePictures(ID3D11DeviceContext *ctx, int w, int h, int count, DXGI_FORMAT format, const void *texels, UINT pitch, ID3D11ShaderResourceView *&srv)
{
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = static_cast<UINT>(w);
	td.Height = static_cast<UINT>(h);
	td.ArraySize = static_cast<UINT>(count);
	td.Format = format;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
	td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
	ID3D11Texture2D *texture = nullptr;
	if (FAILED(g.dev->CreateTexture2D(&td, nullptr, &texture))) return false;
	texture->GetDesc(&td);
	D3D11_SHADER_RESOURCE_VIEW_DESC sd = {};
	sd.Format = format;
	sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
	sd.Texture2DArray.MipLevels = td.MipLevels;
	sd.Texture2DArray.ArraySize = td.ArraySize;
	const bool ok = SUCCEEDED(g.dev->CreateShaderResourceView(texture, &sd, &srv));
	for (int i = 0; ok && i < count; i++) {
		ctx->UpdateSubresource(texture, D3D11CalcSubresource(0, static_cast<UINT>(i), td.MipLevels), nullptr,
			static_cast<const uint8_t *>(texels) + static_cast<size_t>(pitch) * h * i, pitch, 0);
	}
	if (ok) ctx->GenerateMips(srv);
	SafeRelease(texture);
	return ok;
}

const void *LandTexels(const std::vector<uint16_t> &texels, UINT &pitchBytes, int w);

bool MakePattern(ID3D11DeviceContext *ctx, const WorldWaterPattern &p, ID3D11ShaderResourceView *&srv)
{
	UINT pitch = 0;
	const void *texels = LandTexels(p.texels, pitch, p.w);
	return MakePictures(ctx, p.w, p.h, p.frames, g.landFormat, texels, pitch, srv);
}

// What moves of the land, on the card. Without it the water stays still.
void MakeWater(ID3D11DeviceContext *ctx, const std::shared_ptr<const WorldWater> &water)
{
	ReleaseWater();
	if (!water) return;
	const WorldWater &w = *water;
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = static_cast<UINT>(w.w);
	td.Height = static_cast<UINT>(w.h);
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_R8G8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
	td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
	ID3D11RenderTargetView *rtv = nullptr;
	bool ok = MakePattern(ctx, w.shallow, g.shallowSrv) && MakePattern(ctx, w.deep, g.deepSrv) &&
		SUCCEEDED(g.dev->CreateTexture2D(&td, nullptr, &g.farWater)) && SUCCEEDED(g.dev->CreateShaderResourceView(g.farWater, nullptr, &g.farWaterSrv)) &&
		SUCCEEDED(g.dev->CreateRenderTargetView(g.farWater, nullptr, &rtv));
	if (ok) {
		const float clear[4] = {0, 0, 0, 0};
		ctx->ClearRenderTargetView(rtv, clear);
		ctx->GenerateMips(g.farWaterSrv);
	}
	SafeRelease(rtv);
	td.Width = kWorldNearW / kWaterNearScale;
	td.Height = kWorldNearH / kWaterNearScale;
	td.MipLevels = 1;
	td.ArraySize = kWorldNearSlots;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	td.MiscFlags = 0;
	ok = ok && SUCCEEDED(g.dev->CreateTexture2D(&td, nullptr, &g.nearWater)) && SUCCEEDED(g.dev->CreateShaderResourceView(g.nearWater, nullptr, &g.nearWaterSrv));
	if (ok && !w.shores.empty()) {
		D3D11_BUFFER_DESC bd = {};
		bd.Usage = D3D11_USAGE_IMMUTABLE;
		bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
		bd.ByteWidth = static_cast<UINT>(w.shores.size() * sizeof(WorldFoam));
		const D3D11_SUBRESOURCE_DATA data = {w.shores.data(), 0, 0};
		ok = MakePattern(ctx, w.foam, g.foamSrv) && MakePictures(ctx, kWaterMaskW, kWaterMaskH, kWaterMasks, DXGI_FORMAT_R8_UNORM, w.masks.data(), kWaterMaskW, g.maskSrv) &&
			SUCCEEDED(g.dev->CreateBuffer(&bd, &data, &g.shores));
		if (ok) g.shoreCount = static_cast<UINT>(w.shores.size());
	}
	if (!ok) {
		ReleaseWater();
		LogE("render", "world: the textures of the water could not be made; it stays still");
		return;
	}
	g.water = water;
	LogD("render", "world: the water is on the card: how much shows of it in %d x %d texels, %u squares with foam", w.w, w.h, g.shoreCount);
}

// The card has no memory for that texture: the land is drawn again for one of half its budget, while that leaves a texture to speak of.
void NoLand(const WorldTerrainLayout &layout)
{
	LogE("render", "world: the land's texture (%d x %d) could not be made with %zu MB", layout.w, layout.h, g.landBudget >> 20);
	if (g.landBudget < static_cast<size_t>(16) << 20) return;
	g.landBudget /= 2;
	WorldTerrainSetPresenter(g.landMaxSide, g.landTexelBytes, g.landBudget);
}

// 555 texels with the top bit for land, as the land's texture keeps them.
const void *LandTexels(const std::vector<uint16_t> &texels, UINT &pitchBytes, int w)
{
	if (g.landFormat == DXGI_FORMAT_B5G5R5A1_UNORM) {
		pitchBytes = static_cast<UINT>(w * 2);
		return texels.data();
	}
	g.landBgra.resize(texels.size());
	const auto five = [](unsigned v) { return (v * 255 + 15) / 31; };
	for (size_t i = 0; i < texels.size(); i++) {
		const unsigned p = texels[i];
		g.landBgra[i] = p & 0x8000 ? 0xff000000u | (five((p >> 10) & 31) << 16) | (five((p >> 5) & 31) << 8) | five(p & 31) : 0;
	}
	pitchBytes = static_cast<UINT>(w * 4);
	return g.landBgra.data();
}

void UploadStrip(ID3D11DeviceContext *ctx, const WorldTerrainTile &t)
{
	if (t.w <= 0 || t.h <= 0 || t.x < 0 || t.y < 0 || t.x + t.w > g.landLayout.w || t.y + t.h > g.landLayout.h ||
		t.texels.size() != static_cast<size_t>(t.w) * t.h)
		return;
	const D3D11_BOX box = {static_cast<UINT>(t.x), static_cast<UINT>(t.y), 0, static_cast<UINT>(t.x + t.w), static_cast<UINT>(t.y + t.h), 1};
	UINT pitch = 0;
	const void *texels = LandTexels(t.texels, pitch, t.w);
	ctx->UpdateSubresource(g.land, 0, &box, texels, pitch, 0);
	if (!g.water || t.water.empty() || t.water.size() != static_cast<size_t>(t.waterW) * t.waterH * 2 || t.waterX >= g.water->w || t.waterY >= g.water->h) return;
	const D3D11_BOX shown = {static_cast<UINT>(t.waterX), static_cast<UINT>(t.waterY), 0, static_cast<UINT>(std::min(t.waterX + t.waterW, g.water->w)),
		static_cast<UINT>(std::min(t.waterY + t.waterH, g.water->h)), 1};
	ctx->UpdateSubresource(g.farWater, 0, &shown, t.water.data(), static_cast<UINT>(t.waterW * 2), 0);
	g.waterDirty = true;
}

// The array of the land's strips near the camera, made the first time it is needed.
bool MakeNear()
{
	if (g.nearLand) return true;
	if (g.nearTried || g.landFormat == DXGI_FORMAT_UNKNOWN) return false;
	g.nearTried = true;
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = kWorldNearW;
	td.Height = kWorldNearH;
	td.MipLevels = 1;
	td.ArraySize = kWorldNearSlots;
	td.Format = g.landFormat;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	if (FAILED(g.dev->CreateTexture2D(&td, nullptr, &g.nearLand)) || FAILED(g.dev->CreateShaderResourceView(g.nearLand, nullptr, &g.nearSrv))) {
		SafeRelease(g.nearLand);
		LogE("render", "world: the array of the land near the camera (%d strips) could not be made; only the far land is drawn", kWorldNearSlots);
		return false;
	}
	WorldTerrainNearMade();
	return true;
}

bool SetConstants(ID3D11DeviceContext *ctx, ID3D11Buffer *cb, const void *data, size_t size)
{
	D3D11_MAPPED_SUBRESOURCE map;
	if (FAILED(ctx->Map(cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return false;
	memcpy(map.pData, data, size);
	ctx->Unmap(cb, 0);
	return true;
}

void NoteTiming(int64_t ticks)
{
	Timing &t = g_timing;
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	if (!t.since) t.since = now.QuadPart;
	t.passes++;
	t.total += ticks;
	t.worst = std::max(t.worst, ticks);
	t.instances += g.spriteCount;
	if (now.QuadPart - t.since < 10 * t.freq) return;
	LogD("render",
		"world: %d passes in %.1f s, %.0f us on average and %.0f us at most to submit them (CPU time), %lld instances a pass, %lld pictures "
		"(%lld KB) put on the card, %lld strips of land near the camera",
		t.passes, static_cast<double>(now.QuadPart - t.since) / t.freq, 1e6 * static_cast<double>(t.total) / t.passes / t.freq,
		1e6 * static_cast<double>(t.worst) / t.freq, static_cast<long long>(t.instances / t.passes), static_cast<long long>(t.blobs),
		static_cast<long long>(t.blobBytes >> 10), static_cast<long long>(t.strips));
	t = Timing{t.freq, now.QuadPart};
}

// An array of the atlas, or the palettes (empty), made when its first picture comes.
bool MakePages(int array)
{
	if (g.atlas[array]) return true;
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = td.Height = kWorldAtlasSide;
	td.MipLevels = 1;
	td.ArraySize = kWorldAtlasArrayPages;
	td.Format = DXGI_FORMAT_R8_UINT;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	if (FAILED(g.dev->CreateTexture2D(&td, nullptr, &g.atlas[array])) ||
		FAILED(g.dev->CreateShaderResourceView(g.atlas[array], nullptr, &g.atlasSrv[array]))) {
		SafeRelease(g.atlas[array]);
		return false;
	}
	LogD("render", "world: pictures of the objects: array %d made, %d pages of %d x %d", array, kWorldAtlasArrayPages, kWorldAtlasSide, kWorldAtlasSide);
	return true;
}

void UploadPicture(ID3D11DeviceContext *ctx, WorldSpriteBlob &b)
{
	const WorldAtlasCell &c = b.cell;
	const int stride = c.texels == kWorldTexelsMask ? (c.w + 7) / 8 : c.texels == kWorldTexelsRgb ? 2 * c.w : c.w;
	if (c.page >= kWorldAtlasPages || stride <= 0 || c.h <= 0 || c.x + stride > kWorldAtlasSide || c.y + c.h > kWorldAtlasSide ||
		b.texels.size() != static_cast<size_t>(stride) * c.h) {
		b.result = -1;
		return;
	}
	const int array = c.page / kWorldAtlasArrayPages;
	if (!MakePages(array)) {
		// What the card holds is all it will: the rest shares it.
		b.result = 0;
		if (g.atlasRoom > array * kWorldAtlasArrayPages) {
			g.atlasRoom = array * kWorldAtlasArrayPages;
			g.atlasFailed = array == 0;
			WorldSpritesSetRoom(g.atlasRoom);
			LogE("render", "world: the card has no memory for array %d of the objects' pictures%s", array, array ? "" : "; the world is not drawn");
		}
		return;
	}
	const D3D11_BOX box = {c.x, c.y, 0, static_cast<UINT>(c.x + stride), static_cast<UINT>(c.y + c.h), 1};
	ctx->UpdateSubresource(g.atlas[array], D3D11CalcSubresource(0, c.page % kWorldAtlasArrayPages, 1), &box, b.texels.data(), static_cast<UINT>(stride), 0);
	g_timing.blobs++;
	g_timing.blobBytes += static_cast<int64_t>(b.texels.size());
}

// The pictures unpacked and the palettes made go to the card; those of a match gone are let go.
void PumpPictures(ID3D11DeviceContext *ctx, size_t most)
{
	WorldSpritesTake(most, g.uploads);
	if (g.uploads.epoch != g.epoch) {
		g.epoch = g.uploads.epoch;
		ReleaseAtlas();
	}
	if (!g.uploads.palettes.empty() && !g.palettes &&
		!MakeTexture(256, kWorldPaletteRows, DXGI_FORMAT_B8G8R8A8_UNORM, g.palettes, g.palettesSrv)) {
		static bool said = false;
		if (!said) LogE("render", "world: the texture of the palettes could not be made; the world is not drawn");
		said = true;
		g.atlasFailed = true;
	}
	if (g.palettes) {
		for (const WorldPaletteBlob &p : g.uploads.palettes) {
			if (p.row < 0 || p.row >= kWorldPaletteRows) continue;
			const D3D11_BOX box = {0, static_cast<UINT>(p.row), 0, 256, static_cast<UINT>(p.row + 1), 1};
			ctx->UpdateSubresource(g.palettes, 0, &box, p.bgra, sizeof(p.bgra), 0);
		}
	}
	g.uploads.palettes.clear();
	for (WorldSpriteBlob &b : g.uploads.blobs) UploadPicture(ctx, b);
	WorldSpritesUploaded(g.uploads);
}

// `count` instances of `stride` bytes into a dynamic vertex buffer that grows as needed.
bool FillInstances(ID3D11DeviceContext *ctx, ID3D11Buffer *&vb, UINT &room, const void *data, size_t count, UINT stride, UINT &drawn)
{
	drawn = 0;
	if (!count) return true;
	if (count > 1u << 20) count = 1u << 20;
	if (count > room || (room >= kInstancesKeep && count * 4 < room)) {
		SafeRelease(vb);
		room = 0;
		const UINT want = std::max(static_cast<UINT>(count + count / 2), 1024u);
		D3D11_BUFFER_DESC bd = {};
		bd.Usage = D3D11_USAGE_DYNAMIC;
		bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
		bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		bd.ByteWidth = want * stride;
		if (FAILED(g.dev->CreateBuffer(&bd, nullptr, &vb))) return false;
		room = want;
	}
	D3D11_MAPPED_SUBRESOURCE map;
	if (FAILED(ctx->Map(vb, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return false;
	memcpy(map.pData, data, count * stride);
	ctx->Unmap(vb, 0);
	drawn = static_cast<UINT>(count);
	return true;
}

// The explored grid with its edge softened: passes of 1-4-6-4-1, two
// of them over cells of 32 projected pixels, one over larger ones.
void SoftenExplored(const WorldFogGrid &grid, std::vector<uint8_t> &out)
{
	const int w = grid.cols, h = grid.rows;
	out = grid.explored;
	std::vector<uint8_t> across(out.size());
	for (int pass = grid.cell < 48 ? 2 : 1; pass > 0; pass--) {
		for (int y = 0; y < h; y++) {
			const uint8_t *in = &out[static_cast<size_t>(y) * w];
			uint8_t *to = &across[static_cast<size_t>(y) * w];
			for (int x = 0; x < w; x++) {
				const int l2 = in[std::max(0, x - 2)], l1 = in[std::max(0, x - 1)], r1 = in[std::min(w - 1, x + 1)], r2 = in[std::min(w - 1, x + 2)];
				to[x] = static_cast<uint8_t>((l2 + r2 + 4 * (l1 + r1) + 6 * in[x] + 8) >> 4);
			}
		}
		const auto row = [&](int y) { return &across[static_cast<size_t>(std::clamp(y, 0, h - 1)) * w]; };
		for (int y = 0; y < h; y++) {
			const uint8_t *u2 = row(y - 2), *u1 = row(y - 1), *in = row(y), *d1 = row(y + 1), *d2 = row(y + 2);
			uint8_t *to = &out[static_cast<size_t>(y) * w];
			for (int x = 0; x < w; x++) to[x] = static_cast<uint8_t>((u2[x] + d2[x] + 4 * (u1[x] + d1[x]) + 6 * in[x] + 8) >> 4);
		}
	}
}

// The explored grid (game/worldfog.h) and the texture of what is seen in its cells. Without a grid: no fog when the match does not shade
// what is unexplored, else the grid had before is kept (and without one nothing of the world is drawn).
void UpdateExplored(ID3D11DeviceContext *ctx, const WorldFogGrid *grid, bool shaded)
{
	if (!grid || grid->cols <= 0 || grid->rows <= 0 || grid->explored.size() != static_cast<size_t>(grid->cols) * grid->rows) {
		if (g.explored && !shaded) ReleaseFog();
		return;
	}
	if (grid->id == g.exploredId) return;
	if (grid->cols != g.fogCols || grid->rows != g.fogRows) {
		ReleaseFog();
		D3D11_TEXTURE2D_DESC td = {};
		td.Width = grid->cols;
		td.Height = grid->rows;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = DXGI_FORMAT_R8_UNORM;
		td.SampleDesc.Count = 1;
		td.Usage = D3D11_USAGE_DEFAULT;
		td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
		const bool ok = MakeTexture(grid->cols, grid->rows, DXGI_FORMAT_R8_UNORM, g.explored, g.exploredSrv) &&
			SUCCEEDED(g.dev->CreateTexture2D(&td, nullptr, &g.seen)) && SUCCEEDED(g.dev->CreateShaderResourceView(g.seen, nullptr, &g.seenSrv)) &&
			SUCCEEDED(g.dev->CreateRenderTargetView(g.seen, nullptr, &g.seenRtv));
		if (!ok) {
			ReleaseFog();
			LogE("render", "world: the textures of the fog (%d x %d) could not be made", grid->cols, grid->rows);
			return;
		}
		g.fogCols = grid->cols;
		g.fogRows = grid->rows;
	}
	std::vector<uint8_t> soft;
	SoftenExplored(*grid, soft);
	ctx->UpdateSubresource(g.explored, 0, nullptr, soft.data(), static_cast<UINT>(grid->cols), 0);
	g.exploredId = grid->id;
	g.fogX0 = grid->x0;
	g.fogY0 = grid->y0;
	g.fogCell = grid->cell;
}

// The palettes of the scene (its pictures are on the card already, WorldGpuPump) and the strips near the camera go to the card, and the
// instances when new.
void PrepareFrame(ID3D11DeviceContext *ctx, const WorldFrame &frame, const WorldScene *scene)
{
	PumpPictures(ctx, 0);
	g.nearTaken.clear();
	WorldTerrainTakeNear(frame.serial, g.nearTaken);
	if (MakeNear()) {
		for (const WorldNearPiece &p : g.nearTaken) {
			if (p.slot < 0 || p.slot >= kWorldNearSlots || p.texels.size() != static_cast<size_t>(kWorldNearW) * kWorldNearH) continue;
			UINT pitch = 0;
			const void *texels = LandTexels(p.texels, pitch, kWorldNearW);
			ctx->UpdateSubresource(g.nearLand, D3D11CalcSubresource(0, p.slot, 1), nullptr, texels, pitch, 0);
			g_timing.strips++;
			if (!g.nearWater) continue;
			static const std::vector<uint8_t> none(static_cast<size_t>(kWorldNearW / kWaterNearScale) * (kWorldNearH / kWaterNearScale) * 2);
			ctx->UpdateSubresource(g.nearWater, D3D11CalcSubresource(0, p.slot, 1), nullptr, p.water.size() == none.size() ? p.water.data() : none.data(),
				kWorldNearW / kWaterNearScale * 2, 0);
		}
	}
	g.nearTaken.clear();
	if (frame.serial != g.frameSerial) {
		g.frameSerial = frame.serial;
		if (!FillInstances(ctx, g.landInstances, g.landRoom, frame.land.data(), frame.land.size(), sizeof(WorldLandStrip), g.landCount)) g.landCount = 0;
	}
	if (!scene) {
		g.spriteCount = g.viewerCount = g.zoneCount = g.armyCount = 0;
		g.sceneSerial = 0;
		return;
	}
	if (scene->serial == g.sceneSerial) return;
	g.sceneSerial = scene->serial;
	if (!FillInstances(ctx, g.sprites, g.spriteRoom, scene->sprites.data(), scene->sprites.size(), sizeof(WorldSprite), g.spriteCount))
		g.spriteCount = 0;
	if (!FillInstances(ctx, g.viewers, g.viewerRoom, scene->viewers.data(), scene->viewers.size(), sizeof(WorldViewer), g.viewerCount))
		g.viewerCount = 0;
	if (!FillInstances(ctx, g.zones, g.zoneRoom, scene->zones.data(), scene->zones.size(), sizeof(WorldZone), g.zoneCount)) g.zoneCount = 0;
	if (!FillInstances(ctx, g.armies, g.armyRoom, scene->armies.data(), scene->armies.size(), sizeof(WorldSprite), g.armyCount)) g.armyCount = 0;
	UpdateExplored(ctx, scene->explored.get(), frame.fogShaded);
}

// What the viewers see now, into the fog's texture of it. False when it is not drawn (no vision or no grid).
bool DrawSeen(ID3D11DeviceContext *ctx, const WorldScene *scene)
{
	if (!scene || !scene->vision || !g.seenRtv) return false;
	ID3D11ShaderResourceView *none[3] = {};
	ctx->PSSetShaderResources(0, 3, none);
	const float clear[4] = {0, 0, 0, 0};
	ctx->ClearRenderTargetView(g.seenRtv, clear);
	if (g.viewerCount) {
		const SeenConstants c = {{g.fogX0, g.fogY0, 1.0f / g.fogCell, 181.0f / 256.0f}, {static_cast<float>(g.fogCols), static_cast<float>(g.fogRows), 0, 0}};
		if (!SetConstants(ctx, g.seenCb, &c, sizeof(c))) return false;
		ctx->OMSetRenderTargets(1, &g.seenRtv, nullptr);
		D3D11_VIEWPORT vp = {0, 0, static_cast<float>(g.fogCols), static_cast<float>(g.fogRows), 0, 1};
		ctx->RSSetViewports(1, &vp);
		ctx->RSSetState(nullptr);
		const UINT stride = sizeof(WorldViewer), offset = 0;
		ctx->IASetInputLayout(g.seenLayout);
		ctx->IASetVertexBuffers(0, 1, &g.viewers, &stride, &offset);
		ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
		ctx->VSSetShader(g.seenVs, nullptr, 0);
		ctx->PSSetShader(g.seenPs, nullptr, 0);
		ctx->VSSetConstantBuffers(0, 1, &g.seenCb);
		ctx->OMSetBlendState(g.brightest, nullptr, 0xffffffffu);
		ctx->DrawInstanced(4, g.viewerCount, 0, 0);
		ID3D11Buffer *nothing = nullptr;
		const UINT zero = 0;
		ctx->IASetVertexBuffers(0, 1, &nothing, &zero, &zero);
		ctx->IASetInputLayout(nullptr);
		ctx->OMSetBlendState(nullptr, nullptr, 0xffffffffu);
	}
	return true;
}

// Projected pixels to the back buffer's: scale and offset. Past one back-buffer pixel a projected pixel the offset is whole, so every
// texel lands on the same back-buffer pixels as its neighbours.
void CameraConstant(float *out, const WorldGpuTarget &t, const WorldCamSample &cam, bool crisp)
{
	out[0] = cam.z * t.scale;
	out[1] = t.marginX + (cam.mcx - cam.cx * cam.z) * t.scale;
	out[2] = t.marginY + (cam.mcy - cam.cy * cam.z) * t.scale;
	if (crisp) {
		out[1] = std::floor(out[1] + 0.5f);
		out[2] = std::floor(out[2] + 0.5f);
	}
	out[3] = 0;
}

// How much of what begins to show at `from` is shown at z, all of it at `whole`.
float ShownAt(float z, float from, float whole) { return std::clamp((from - z) / (from - whole), 0.0f, 1.0f); }

// The frames of the water, and whether it moves, for the land's shaders.
void WaterConstant(float out[4], const WorldWaterNow &now)
{
	out[0] = static_cast<float>(now.shallow);
	out[1] = static_cast<float>(now.deep);
	out[2] = g.water ? 1.0f : 0.0f;
}

// The instances of `vb`: strips of land or (`sprites`) what WorldSprite says, `back` of the way to where each was before; with `army`
// above 0, their shapes alone, as strong as that.
void DrawInstances(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, bool crisp, ID3D11Buffer *vb, UINT count, bool sprites,
	float back = 0, float army = 0, const WorldWaterNow *water = nullptr)
{
	if (!vb || !count || (!sprites && !g.nearSrv)) return;
	SpriteConstants c = {};
	CameraConstant(c.cam, t, cam, crisp);
	c.ndc[0] = 2.0f / t.bbW;
	c.ndc[1] = -2.0f / t.bbH;
	c.ndc[2] = -1.0f;
	c.ndc[3] = 1.0f;
	c.look[0] = t.brightness;
	c.look[1] = crisp ? 1.0f : 0.0f;
	c.look[2] = back;
	c.army[0] = army > 0 ? 1.0f : 0.0f;
	c.army[1] = army;
	if (water) WaterConstant(c.army, *water);
	if (!SetConstants(ctx, g.spriteCb, &c, sizeof(c))) return;
	const UINT stride = sprites ? sizeof(WorldSprite) : sizeof(WorldLandStrip), offset = 0;
	ctx->IASetInputLayout(sprites ? g.spriteLayout : g.stripLayout);
	ctx->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ctx->VSSetShader(sprites ? g.spriteVs : g.stripVs, nullptr, 0);
	ctx->PSSetShader(sprites ? g.spritePs : g.stripPs, nullptr, 0);
	ctx->VSSetConstantBuffers(0, 1, &g.spriteCb);
	ctx->PSSetConstantBuffers(0, 1, &g.spriteCb);
	ID3D11ShaderResourceView *srvs[1 + kWorldAtlasArrays] = {sprites ? g.palettesSrv : g.nearSrv};
	if (sprites) {
		std::copy(g.atlasSrv, g.atlasSrv + kWorldAtlasArrays, srvs + 1);
	}
	else {
		srvs[1] = g.nearWaterSrv;
		srvs[2] = g.shallowSrv;
		srvs[3] = g.deepSrv;
	}
	ctx->PSSetShaderResources(0, 1 + kWorldAtlasArrays, srvs);
	ID3D11SamplerState *samplers[3] = {crisp ? g.point : g.linear, crisp ? g.tiledPoint : g.tiled, g.linear};
	ctx->PSSetSamplers(0, 3, samplers);
	ctx->OMSetBlendState(g.premultiplied, nullptr, 0xffffffffu);
	ctx->DrawInstanced(4, count, 0, 0);
	ID3D11Buffer *nothing = nullptr;
	const UINT zero = 0;
	ctx->IASetVertexBuffers(0, 1, &nothing, &zero, &zero);
	ctx->IASetInputLayout(nullptr);
}

// The foam of the shores, at the frame of now.
void DrawFoam(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, bool crisp, const WorldWaterNow &now)
{
	if (!g.water || !g.shoreCount) return;
	SpriteConstants c = {};
	CameraConstant(c.cam, t, cam, crisp);
	c.ndc[0] = 2.0f / t.bbW;
	c.ndc[1] = -2.0f / t.bbH;
	c.ndc[2] = -1.0f;
	c.ndc[3] = 1.0f;
	c.look[0] = t.brightness;
	c.look[1] = crisp ? 1.0f : 0.0f;
	c.army[0] = static_cast<float>((kFoamFirstGroup + 2 * now.foam) * 16);
	if (!SetConstants(ctx, g.spriteCb, &c, sizeof(c))) return;
	const UINT stride = sizeof(WorldFoam), offset = 0;
	ctx->IASetInputLayout(g.foamLayout);
	ctx->IASetVertexBuffers(0, 1, &g.shores, &stride, &offset);
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ctx->VSSetShader(g.foamVs, nullptr, 0);
	ctx->PSSetShader(g.foamPs, nullptr, 0);
	ctx->VSSetConstantBuffers(0, 1, &g.spriteCb);
	ctx->PSSetConstantBuffers(0, 1, &g.spriteCb);
	ID3D11ShaderResourceView *srvs[2] = {g.maskSrv, g.foamSrv};
	ctx->PSSetShaderResources(0, 2, srvs);
	ID3D11SamplerState *samplers[2] = {g.linear, crisp ? g.tiledPoint : g.tiled};
	ctx->PSSetSamplers(0, 2, samplers);
	ctx->OMSetBlendState(g.premultiplied, nullptr, 0xffffffffu);
	ctx->DrawInstanced(4, g.shoreCount, 0, 0);
	ID3D11Buffer *nothing = nullptr;
	const UINT zero = 0;
	ctx->IASetVertexBuffers(0, 1, &nothing, &zero, &zero);
	ctx->IASetInputLayout(nullptr);
}

bool FogReady() { return g.exploredSrv && g.fogCols > 0 && g.fogRows > 0; }

void DrawFog(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, bool crisp, bool seen)
{
	if (!FogReady()) return;
	FogConstants c = {};
	CameraConstant(c.cam, t, cam, crisp);
	c.grid[0] = g.fogX0;
	c.grid[1] = g.fogY0;
	c.grid[2] = 1.0f / (g.fogCell * g.fogCols);
	c.grid[3] = 1.0f / (g.fogCell * g.fogRows);
	c.opts[0] = seen ? 1.0f : 0.0f;
	c.opts[1] = kOutOfSight;
	c.opts[2] = 1.0f;
	c.dst[0] = -1;
	c.dst[1] = 1;
	c.dst[2] = 1;
	c.dst[3] = -1;
	c.land[0] = g.landLayout.x0;
	c.land[1] = g.landLayout.y0;
	c.land[2] = static_cast<float>(g.landLayout.w * g.landLayout.scale);
	c.land[3] = static_cast<float>(g.landLayout.h * g.landLayout.scale);
	if (!SetConstants(ctx, g.fogCb, &c, sizeof(c))) return;
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ctx->VSSetShader(g.fogVs, nullptr, 0);
	ctx->PSSetShader(g.fogPs, nullptr, 0);
	ctx->VSSetConstantBuffers(0, 1, &g.fogCb);
	ctx->PSSetConstantBuffers(0, 1, &g.fogCb);
	ID3D11ShaderResourceView *fog[2] = {g.exploredSrv, g.seenSrv};
	ctx->PSSetShaderResources(0, 2, fog);
	ctx->PSSetSamplers(0, 1, &g.linear);
	ctx->OMSetBlendState(g.multiply, nullptr, 0xffffffffu);
	ctx->Draw(4, 0);
}

// The texture of the shapes, as large as the back buffer.
bool MakeShapes(int w, int h)
{
	if (g.shapesRtv && g.shapesW == w && g.shapesH == h) return true;
	// One that could not be made is not tried again with each frame.
	if (g.shapesW == w && g.shapesH == h) return false;
	ReleaseShapes();
	g.shapesW = w;
	g.shapesH = h;
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = static_cast<UINT>(w);
	td.Height = static_cast<UINT>(h);
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
	ID3D11Texture2D *texture = nullptr;
	const bool ok = SUCCEEDED(g.dev->CreateTexture2D(&td, nullptr, &texture)) && SUCCEEDED(g.dev->CreateShaderResourceView(texture, nullptr, &g.shapesSrv)) &&
		SUCCEEDED(g.dev->CreateRenderTargetView(texture, nullptr, &g.shapesRtv));
	SafeRelease(texture);
	if (!ok) {
		SafeRelease(g.shapesRtv);
		SafeRelease(g.shapesSrv);
		LogE("render", "world: the texture of the armies' shapes (%d x %d) could not be made; whose they are is not drawn", w, h);
	}
	return ok;
}

// The soldiers' shapes, into their texture, with the viewport and the scissor already set. False when there is nothing to show.
bool DrawShapes(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, bool crisp, float back)
{
	const float shown = ShownAt(cam.z, kWorldArmiesFromZ, kWorldArmiesWholeZ);
	if (!g.armyCount || shown <= 0 || !MakeShapes(t.bbW, t.bbH)) return false;
	const float clear[4] = {0, 0, 0, 0};
	ID3D11ShaderResourceView *none[2] = {};
	ctx->PSSetShaderResources(0, 2, none);
	ctx->ClearRenderTargetView(g.shapesRtv, clear);
	ctx->OMSetRenderTargets(1, &g.shapesRtv, nullptr);
	DrawInstances(ctx, t, cam, crisp, g.armies, g.armyCount, true, back, shown);
	return true;
}

// The constants of the zones and the armies: a line so many logical pixels wide and so much of the tint.
OwnedConstants OwnedAt(const WorldGpuTarget &t, const WorldCamSample &cam, bool crisp, bool fogged, float line, float tint)
{
	OwnedConstants c = {};
	CameraConstant(c.cam, t, cam, crisp);
	if (fogged) {
		c.grid[0] = g.fogX0;
		c.grid[1] = g.fogY0;
		c.grid[2] = 1.0f / (g.fogCell * g.fogCols);
		c.grid[3] = 1.0f / (g.fogCell * g.fogRows);
	}
	c.opts[0] = line * std::max(t.scale, 0.75f);
	c.opts[1] = tint;
	c.opts[2] = t.brightness;
	c.opts[3] = fogged ? 1.0f : 0.0f;
	c.more[0] = 1.0f / t.bbW;
	c.more[1] = 1.0f / t.bbH;
	return c;
}

// On the land, or from afar the tint over what stands on it. The further the camera, the more there is of the line: the buildings inside
// say less then.
void DrawZones(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, bool crisp, bool over, bool fogged)
{
	const float shown = over ? ShownAt(cam.z, 0.16f, 0.06f) : ShownAt(cam.z, kWorldZonesFromZ, kWorldZonesWholeZ);
	if (!g.zoneCount || shown <= 0) return;
	const float away = ShownAt(cam.z, kWorldZonesFromZ, 0.06f), pixel = std::max(t.scale, 0.75f);
	OwnedConstants c = OwnedAt(t, cam, crisp, fogged, over ? 0 : 1.25f + 0.75f * away, over ? 0 : 0.55f + 0.4f * away);
	// Clear of the buildings by 12 projected pixels and one of the screen.
	c.more[2] = 12 * c.cam[0] + pixel;
	c.more[3] = shown;
	c.soft[0] = 14 * pixel;
	c.soft[1] = 4 * pixel;
	c.soft[2] = over ? 0 : 0.3f + 0.15f * away;
	c.soft[3] = over ? 0.14f : 0;
	if (!SetConstants(ctx, g.ownedCb, &c, sizeof(c))) return;
	const UINT stride = sizeof(WorldZone), offset = 0;
	ctx->IASetInputLayout(g.zoneLayout);
	ctx->IASetVertexBuffers(0, 1, &g.zones, &stride, &offset);
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ctx->VSSetShader(g.zoneVs, nullptr, 0);
	ctx->PSSetShader(g.zonePs, nullptr, 0);
	ctx->VSSetConstantBuffers(0, 1, &g.ownedCb);
	ctx->PSSetConstantBuffers(0, 1, &g.ownedCb);
	if (fogged) ctx->PSSetShaderResources(0, 1, &g.exploredSrv);
	ctx->PSSetSamplers(0, 1, &g.linear);
	ctx->OMSetBlendState(g.premultiplied, nullptr, 0xffffffffu);
	ctx->DrawInstanced(4, g.zoneCount, 0, 0);
	ID3D11Buffer *nothing = nullptr;
	const UINT zero = 0;
	ctx->IASetVertexBuffers(0, 1, &nothing, &zero, &zero);
	ctx->IASetInputLayout(nullptr);
}

void DrawArmies(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, bool crisp, bool fogged)
{
	const OwnedConstants c = OwnedAt(t, cam, crisp, fogged, 1.1f, 0.6f);
	if (!SetConstants(ctx, g.ownedCb, &c, sizeof(c))) return;
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ctx->VSSetShader(g.armyVs, nullptr, 0);
	ctx->PSSetShader(g.armyPs, nullptr, 0);
	ctx->PSSetConstantBuffers(0, 1, &g.ownedCb);
	ID3D11ShaderResourceView *srvs[2] = {fogged ? g.exploredSrv : nullptr, g.shapesSrv};
	ctx->PSSetShaderResources(0, 2, srvs);
	ctx->PSSetSamplers(0, 1, &g.linear);
	ctx->OMSetBlendState(g.premultiplied, nullptr, 0xffffffffu);
	ctx->Draw(4, 0);
	// Freed for the next frame's shapes.
	ID3D11ShaderResourceView *none[2] = {};
	ctx->PSSetShaderResources(0, 2, none);
}

void DrawRoutes(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, const std::vector<SupplyRoute> &routes)
{
	const float shown = std::clamp((kWorldMarksFromZ - cam.z) * 10, 0.0f, 1.0f);
	if (routes.empty() || shown <= 0) return;
	std::vector<RouteInstance> ends;
	for (const SupplyRoute &r : routes) {
		ends.push_back({{static_cast<float>(r.ax), static_cast<float>(r.ay), static_cast<float>(r.bx), static_cast<float>(r.by)},
			0xff000000u | (r.rgb & 0xff) << 16 | (r.rgb & 0xff00) | (r.rgb >> 16 & 0xff)});
	}
	if (!FillInstances(ctx, g.routes, g.routeRoom, ends.data(), ends.size(), sizeof(RouteInstance), g.routeCount)) return;
	SpriteConstants c = {};
	CameraConstant(c.cam, t, cam, false);
	c.ndc[0] = 2.0f / t.bbW;
	c.ndc[1] = -2.0f / t.bbH;
	c.ndc[2] = -1.0f;
	c.ndc[3] = 1.0f;
	c.look[0] = t.brightness;
	c.look[1] = std::max(t.scale, 0.5f);
	// From a dot to the next in 0.6 s.
	c.look[2] = static_cast<float>(GetTickCount64() % 1800) / 1800.0f;
	c.look[3] = shown;
	if (!SetConstants(ctx, g.spriteCb, &c, sizeof(c))) return;
	const UINT stride = sizeof(RouteInstance), offset = 0;
	ctx->IASetInputLayout(g.routeLayout);
	ctx->IASetVertexBuffers(0, 1, &g.routes, &stride, &offset);
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ctx->VSSetShader(g.routeVs, nullptr, 0);
	ctx->PSSetShader(g.routePs, nullptr, 0);
	ctx->VSSetConstantBuffers(0, 1, &g.spriteCb);
	ctx->PSSetConstantBuffers(0, 1, &g.spriteCb);
	ctx->OMSetBlendState(g.premultiplied, nullptr, 0xffffffffu);
	ctx->DrawInstanced(4, g.routeCount, 0, 0);
	ID3D11Buffer *nothing = nullptr;
	const UINT zero = 0;
	ctx->IASetVertexBuffers(0, 1, &nothing, &zero, &zero);
	ctx->IASetInputLayout(nullptr);
}

// The routes of what is selected: dots as far apart on screen at any z, counted back from the end of each order so they stay on the land while
// the unit walks, and a larger one at that end.
void DrawUnitRoutes(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, const std::vector<UnitRoute> &routes)
{
	if (cam.z <= 0 || t.scale <= 0) return;
	const float px = std::max(t.scale, 0.5f), gap = 9 * px, clear = 14 * px, dotR = 1.7f * px, stopR = 4.2f * px, rim = 1.0f * px;
	// Gold, as 0xAABBGGRR.
	const uint32_t color = 0xff46c8ffu;
	float cc[4];
	CameraConstant(cc, t, cam, false);
	std::vector<RouteInstance> dots;
	const auto add = [&](float x, float y, float r) {
		const float m = r + rim + 1;
		if (x < -m || y < -m || x > t.bbW + m || y > t.bbH + m) return;
		dots.push_back({{x, y, r, rim}, color});
	};
	for (const UnitRoute &route : routes) {
		if (route.size() < 2) continue;
		const float sx = route[0].x * cc[0] + cc[1], sy = route[0].y * cc[0] + cc[2];
		float left = gap, bx = 0, by = 0;
		for (size_t i = route.size(); i-- > 0;) {
			const float ax = route[i].x * cc[0] + cc[1], ay = route[i].y * cc[0] + cc[2];
			if (i + 1 < route.size()) {
				const float dx = ax - bx, dy = ay - by, length = std::sqrt(dx * dx + dy * dy);
				for (; left <= length && length > 0; left += gap) {
					const float x = bx + dx * left / length, y = by + dy * left / length;
					const float ox = x - sx, oy = y - sy;
					if (ox * ox + oy * oy >= clear * clear) add(x, y, dotR);
				}
				left -= length;
			}
			if (route[i].stop) {
				add(ax, ay, stopR);
				left = stopR + gap;
			}
			bx = ax;
			by = ay;
		}
	}
	if (!FillInstances(ctx, g.dots, g.dotRoom, dots.data(), dots.size(), sizeof(RouteInstance), g.dotCount) || !g.dotCount) return;
	SpriteConstants c = {};
	c.ndc[0] = 2.0f / t.bbW;
	c.ndc[1] = -2.0f / t.bbH;
	c.ndc[2] = -1.0f;
	c.ndc[3] = 1.0f;
	c.look[0] = t.brightness;
	if (!SetConstants(ctx, g.spriteCb, &c, sizeof(c))) return;
	const UINT stride = sizeof(RouteInstance), offset = 0;
	ctx->IASetInputLayout(g.routeLayout);
	ctx->IASetVertexBuffers(0, 1, &g.dots, &stride, &offset);
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ctx->VSSetShader(g.dotVs, nullptr, 0);
	ctx->PSSetShader(g.dotPs, nullptr, 0);
	ctx->VSSetConstantBuffers(0, 1, &g.spriteCb);
	ctx->PSSetConstantBuffers(0, 1, &g.spriteCb);
	ctx->OMSetBlendState(g.premultiplied, nullptr, 0xffffffffu);
	ctx->DrawInstanced(4, g.dotCount, 0, 0);
	ID3D11Buffer *nothing = nullptr;
	const UINT zero = 0;
	ctx->IASetVertexBuffers(0, 1, &nothing, &zero, &zero);
	ctx->IASetInputLayout(nullptr);
}

// The icons of the strategic map, at their points and as large as the game drew them there, on whole logical pixels. They show with the
// supply routes.
void DrawIcons(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, const std::vector<WorldIcon> &icons)
{
	const float shown = std::clamp((kWorldMarksFromZ - cam.z) * 10, 0.0f, 1.0f);
	if (icons.empty() || shown <= 0 || t.scale <= 0) return;
	std::vector<WorldSprite> placed;
	placed.reserve(icons.size());
	for (const WorldIcon &i : icons) {
		WorldSprite s = i.sprite;
		s.x += std::floor(cam.mcx + (i.x - cam.cx) * cam.z + 0.5f);
		s.y += std::floor(cam.mcy + (i.y - cam.cy) * cam.z + 0.5f);
		s.alpha *= shown;
		placed.push_back(s);
	}
	std::vector<WorldSprite> drawn;
	for (size_t i = 0; i < icons.size(); i++) {
		const WorldSprite &a = placed[i];
		bool hidden = a.w <= 0;
		for (size_t j = 0; !hidden && !icons[i].note && j < icons.size(); j++) {
			const WorldSprite &b = placed[j];
			hidden = !icons[j].note && icons[i].priority < icons[j].priority && a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
		}
		if (!hidden) drawn.push_back(a);
	}
	if (!FillInstances(ctx, g.marks, g.markRoom, drawn.data(), drawn.size(), sizeof(WorldSprite), g.markCount)) return;
	// A camera that shows logical pixels as they are.
	WorldCamSample screen = cam;
	screen.z = 1;
	screen.cx = cam.mcx;
	screen.cy = cam.mcy;
	DrawInstances(ctx, t, screen, t.scale >= 0.999f, g.marks, g.markCount, true);
}

// The game's selection box (projected, inclusive): its four sides in white, each a logical pixel wide (at least a pixel of the back
// buffer), over the world and its fog as the game drew it last in its map view.
void DrawBox(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, bool crisp, const float *box)
{
	if (cam.z <= 0 || t.scale <= 0) return;
	const float w = std::max(1.0f, t.scale) / (cam.z * t.scale);
	const float l = box[0], top = box[1], r = box[2] + 1, b = box[3] + 1;
	const float sides[4][4] = {{l, top, r - l, w}, {l, b - w, r - l, w}, {l, top, w, b - top}, {r - w, top, w, b - top}};
	WorldSprite lines[4];
	for (int i = 0; i < 4; i++) {
		WorldSprite &s = lines[i];
		s.x = sides[i][0];
		s.y = sides[i][1];
		s.w = std::max(sides[i][2], w);
		s.h = std::max(sides[i][3], w);
		s.kind = kSpriteFill;
		s.color = 0xffffffffu;
	}
	if (!FillInstances(ctx, g.marks, g.markRoom, lines, 4, sizeof(WorldSprite), g.markCount)) return;
	DrawInstances(ctx, t, cam, crisp, g.marks, g.markCount, true);
}

void DrawQuad(ID3D11DeviceContext *ctx, const QuadConstants &c, ID3D11ShaderResourceView *srv, ID3D11BlendState *blend)
{
	if (!SetConstants(ctx, g.quadCb, &c, sizeof(c))) return;
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ctx->VSSetShader(g.quadVs, nullptr, 0);
	ctx->PSSetShader(g.quadPs, nullptr, 0);
	ctx->VSSetConstantBuffers(0, 1, &g.quadCb);
	ctx->PSSetConstantBuffers(0, 1, &g.quadCb);
	if (srv) ctx->PSSetShaderResources(0, 1, &srv);
	ctx->PSSetSamplers(0, 1, &g.linear);
	ctx->OMSetBlendState(blend, nullptr, 0xffffffffu);
	ctx->Draw(4, 0);
}

// The timers' letters on the card, made again when a text or their height changes (about once a second while they show).
bool MakeLabels(const std::vector<WorldTimer> &timers, int px)
{
	std::vector<std::string> texts;
	for (const WorldTimer &timer : timers) texts.push_back(timer.text);
	if (g.labelsPx == px && g.labelTexts == texts) return g.labelsSrv != nullptr;
	g.labelTexts = std::move(texts);
	g.labelsPx = px;
	SafeRelease(g.labelsSrv);
	if (!WorldLabelsMake(g.labelTexts, px, g.labels)) return false;
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = static_cast<UINT>(g.labels.w);
	td.Height = static_cast<UINT>(g.labels.h);
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_IMMUTABLE;
	td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	const D3D11_SUBRESOURCE_DATA data = {g.labels.pixels.data(), static_cast<UINT>(g.labels.w * 4), 0};
	ID3D11Texture2D *texture = nullptr;
	const bool ok = SUCCEEDED(g.dev->CreateTexture2D(&td, &data, &texture)) && SUCCEEDED(g.dev->CreateShaderResourceView(texture, nullptr, &g.labelsSrv));
	SafeRelease(texture);
	return ok;
}

// Each timer over its site, as tall on screen at any z as the names of the chat's marks, on whole pixels of the back buffer.
void DrawTimers(ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldCamSample &cam, const std::vector<WorldTimer> &timers)
{
	if (timers.empty() || cam.z >= kWorldMarksFromZ) return;
	const float size = 15 * std::clamp(t.fh / 880.0f, 0.85f, 1.3f);
	if (!MakeLabels(timers, std::max(8, static_cast<int>(size * t.scale + 0.5f)))) return;
	float at[4];
	CameraConstant(at, t, cam, false);
	for (size_t i = 0; i < timers.size() && i < g.labels.cells.size(); i++) {
		const WorldLabels::Cell &cell = g.labels.cells[i];
		const float w = static_cast<float>(cell.w), h = static_cast<float>(g.labels.cellH);
		const float x = std::floor(timers[i].x * at[0] + at[1] - w / 2 + 0.5f), y = std::floor(timers[i].y * at[0] + at[2] - h - 8 * t.scale + 0.5f);
		if (x + w < 0 || y + h < 0 || x >= t.bbW || y >= t.bbH) continue;
		const float tw = static_cast<float>(g.labels.w), th = static_cast<float>(g.labels.h);
		const QuadConstants c = {{x * 2 / t.bbW - 1, 1 - y * 2 / t.bbH, (x + w) * 2 / t.bbW - 1, 1 - (y + h) * 2 / t.bbH},
			{cell.x / tw, cell.y / th, (cell.x + w) / tw, (cell.y + h) / th}, {tw, th, 0, t.brightness}, {1, 0, 0, 0}, {}};
		DrawQuad(ctx, c, g.labelsSrv, g.premultiplied);
	}
}
}

bool WorldGpuFits(const WorldFrame &frame, int fw, int fh)
{
	return frame.map.left >= 0 && frame.map.top >= 0 && frame.map.right <= fw && frame.map.bottom <= fh && frame.map.right > frame.map.left &&
		frame.map.bottom > frame.map.top;
}

void WorldGpuPump(ID3D11Device *dev, ID3D11DeviceContext *ctx)
{
	if (!Ready(dev)) return;
	const uint64_t match = WorldZoomMatchSerial();
	if (match != g.match) {
		g.match = match;
		ReleaseMatch();
	}
	PumpPictures(ctx, kPicturesAFrame);
	if (g.landFormat == DXGI_FORMAT_UNKNOWN) return;
	g.landTaken.clear();
	const WorldTerrainLayout layout = WorldTerrainTake(g.landTaken, kLandStripsAFrame);
	if (layout.id != g.landLayout.id) {
		ReleaseLand();
		if (layout.id && layout.w > 0 && layout.h > 0) {
			g.landLayout = layout;
			g.waterTried = false;
			if (!MakeLand(ctx, layout)) NoLand(layout);
			else LogD("render", "world: land texture %d x %d at 1:%d", layout.w, layout.h, layout.scale);
		}
	}
	if (!g.land) return;
	if (layout.water != g.landLayout.water) {
		g.landLayout.water = layout.water;
		g.waterTried = false;
	}
	if (!g.waterTried) {
		g.waterTried = true;
		MakeWater(ctx, g.landLayout.water);
	}
	for (const WorldTerrainTile &t : g.landTaken) {
		if (t.layout != g.landLayout.id) continue;
		UploadStrip(ctx, t);
		g.landStrips++;
		g.landDirty = true;
	}
	g.landTaken.clear();
	if (!g.landDirty) return;
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	const bool all = g.landStrips >= g.landLayout.tiles;
	if (!all && static_cast<double>(now.QuadPart - g.landMipsAt) < kLandMipsEverySeconds * static_cast<double>(g_timing.freq)) return;
	ctx->GenerateMips(g.landSrv);
	if (g.waterDirty) ctx->GenerateMips(g.farWaterSrv);
	g.waterDirty = false;
	g.landMipsAt = now.QuadPart;
	g.landDirty = false;
	if (all && !g.landWhole) {
		g.landWhole = true;
		LogD("render", "world: the land's %d strips are on the card", g.landStrips);
	}
}

bool WorldGpuDraw(ID3D11Device *dev, ID3D11DeviceContext *ctx, const WorldGpuTarget &t, const WorldFrame &frame, const WorldShown &shown,
	const WorldCamSample &cam, const float *box)
{
	if (!t.rtv || t.bbW <= 0 || t.bbH <= 0 || !cam.on || cam.z <= 0 || !Ready(dev) || !WorldGpuFits(frame, t.fw, t.fh)) return false;
	LARGE_INTEGER start;
	QueryPerformanceCounter(&start);
	const WorldScene *scene = shown.scene ? shown.scene.get() : frame.scene.get();
	PrepareFrame(ctx, frame, scene);
	const bool seen = DrawSeen(ctx, scene);
	// The match shades what is unexplored and there is no grid of it (yet, or it cannot be read or drawn): the world stays black.
	const bool blind = frame.fogShaded && !FogReady();
	// Without its fog, its land or its objects the world is not drawn: the game goes on drawing its own.
	if (blind || !g.landSrv || g.atlasFailed) return false;
	const bool crisp = cam.z * t.scale >= 0.999f;

	D3D11_VIEWPORT vp = {0, 0, static_cast<float>(t.bbW), static_cast<float>(t.bbH), 0, 1};
	ctx->RSSetViewports(1, &vp);
	ctx->RSSetState(g.scissor);
	const D3D11_RECT scissor = {std::max(0L, static_cast<LONG>(std::floor(t.marginX + frame.map.left * t.scale))),
		std::max(0L, static_cast<LONG>(std::floor(t.marginY + frame.map.top * t.scale))),
		std::min(static_cast<LONG>(t.bbW), static_cast<LONG>(std::ceil(t.marginX + frame.map.right * t.scale))),
		std::min(static_cast<LONG>(t.bbH), static_cast<LONG>(std::ceil(t.marginY + frame.map.bottom * t.scale)))};
	ctx->RSSetScissorRects(1, &scissor);
	const bool shapes = scene && scene->epoch == g.epoch && DrawShapes(ctx, t, cam, crisp, shown.back);
	ctx->OMSetRenderTargets(1, &t.rtv, nullptr);

	const WorldTerrainLayout &l = g.landLayout;
	const float w = static_cast<float>(l.w) * l.scale, h = static_cast<float>(l.h) * l.scale;
	float cc[4];
	CameraConstant(cc, t, cam, crisp);
	{
		QuadConstants c = {{-1, 1, 1, -1}, {(-cc[1] / cc[0] - l.x0) / w, (-cc[2] / cc[0] - l.y0) / h,
			((t.bbW - cc[1]) / cc[0] - l.x0) / w, ((t.bbH - cc[2]) / cc[0] - l.y0) / h},
			{w, h, kAroundFade * std::min(w, h), t.brightness}, {2, static_cast<float>(l.scale), 0, 0}, {}};
		memcpy(c.fill, kVoid, sizeof(kVoid));
		DrawQuad(ctx, c, g.landSrv, nullptr);
	}
	{
		const auto ndcX = [&](float p) { return (p * cc[0] + cc[1]) * 2.0f / t.bbW - 1.0f; };
		const auto ndcY = [&](float p) { return 1.0f - (p * cc[0] + cc[2]) * 2.0f / t.bbH; };
		QuadConstants c = {{ndcX(l.x0), ndcY(l.y0), ndcX(l.x0 + w), ndcY(l.y0 + h)}, {0, 0, 1, 1},
			{static_cast<float>(l.w), static_cast<float>(l.h), 0, t.brightness}, {1, 0, 0, 0}, {}, {}, {l.x0, l.y0, w, h}, {}};
		WaterConstant(c.water, frame.water);
		if (g.water) {
			c.flow[0] = 1.0f / (static_cast<float>(g.water->w) * g.water->scale);
			c.flow[1] = 1.0f / (static_cast<float>(g.water->h) * g.water->scale);
		}
		ID3D11ShaderResourceView *water[3] = {g.farWaterSrv, g.shallowSrv, g.deepSrv};
		ctx->PSSetShaderResources(1, 3, water);
		ctx->PSSetSamplers(1, 1, crisp ? &g.tiledPoint : &g.tiled);
		DrawQuad(ctx, c, g.landSrv, g.premultiplied);
		if (cam.z >= kWorldNearFromZ) DrawInstances(ctx, t, cam, crisp, g.landInstances, g.landCount, false, 0, 0, &frame.water);
		DrawFoam(ctx, t, cam, crisp, frame.water);
		// Its fog comes over it as over the land.
		if (scene && scene->epoch == g.epoch) DrawZones(ctx, t, cam, crisp, false, false);
		// A scene of a match gone points at pictures that are no more.
		if (scene && scene->epoch == g.epoch) DrawInstances(ctx, t, cam, crisp, g.sprites, g.spriteCount, true, shown.back);
		if (frame.fogShaded || seen) DrawFog(ctx, t, cam, crisp, seen);
		const bool fogged = frame.fogShaded && FogReady();
		if (scene && scene->epoch == g.epoch) DrawZones(ctx, t, cam, crisp, true, fogged);
		if (shapes) DrawArmies(ctx, t, cam, crisp, fogged);
		DrawRoutes(ctx, t, cam, frame.routes);
		if (frame.unitRoutes) DrawUnitRoutes(ctx, t, cam, *frame.unitRoutes);
		DrawTimers(ctx, t, cam, frame.timers);
		if (scene && scene->epoch == g.epoch) DrawIcons(ctx, t, cam, scene->icons);
		if (box) DrawBox(ctx, t, cam, crisp, box);
	}
	ID3D11ShaderResourceView *none[1 + kWorldAtlasArrays] = {};
	ctx->PSSetShaderResources(0, 1 + kWorldAtlasArrays, none);
	ctx->RSSetState(nullptr);
	ctx->OMSetBlendState(g.premultiplied, nullptr, 0xffffffffu);
	LARGE_INTEGER end;
	QueryPerformanceCounter(&end);
	NoteTiming(end.QuadPart - start.QuadPart);
	return true;
}
