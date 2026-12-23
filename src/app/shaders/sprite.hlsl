// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
// The instances of game/worldobjects.h (WorldSprite), in the order given, premultiplied. A picture's texels are read as the game keeps them
// (game/worldsprites.h) and coloured here. From a back-buffer pixel a projected pixel on (look.y 1) each shows one texel, as the game's own
// blitters; below, each pixel is the mean of what it covers (the quad grows half a pixel each way so its rim is covered in part too), up to
// six taps a side: nothing is dropped, so nothing flickers as the camera moves. The constants are the strips'; with army.x 1 each shape
// is of its instance's colour alone, as strong as army.y.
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
	float2 grow = look.y > 0 || i.look.x >= 6 ? 0 : 0.5 / cam.xw;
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
	float2 b = p * cam.xw + cam.yz;
	if (look.y > 0) b = floor(b + 0.5);
	// A bar too small to be told apart is left out.
	bool hide = (i.look.x == 6 || i.look.x == 8) && i.rect.w * cam.w < 0.75;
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
		float2 span = 1 / cam.xw;
		int2 n = (int2)clamp(ceil(span), 1, 6);
		float2 step = span / n;
		float2 from = i.at - span * 0.5 + step * 0.5;
		[loop] for (int y = 0; y < n.y; y++) {
			[loop] for (int x = 0; x < n.x; x++) c += Texel((int2)floor(from + float2(x, y) * step), i);
		}
		c /= n.x * n.y;
	}
	if (army.x > 0) return float4(i.color.rgb, 1) * c.a * army.y;
	c *= i.alpha;
	c.rgb *= look.x;
	return c;
}
