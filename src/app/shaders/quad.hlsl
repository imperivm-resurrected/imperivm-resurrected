// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
// A quad from `src` of its texture to `dst` of the screen (NDC left, top, right, bottom). opts.x 1: the far land of
// game/worldterrain.h, premultiplied (where it is not drawn yet it is transparent), with the brightness info.w. Else the colour `fill`.
// water: the frames of the shallow and the deep water, and 1 when they move; map: the land's projected top left and size; flow: 1 / the projected size of the texture
// of how much water shows.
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
	float2 p = i.uv * map.zw;
	float3 by = Moved(p + map.xy, shown.Sample(smp, p * flow.xy));
	if (opts.x < 0.5) return fill;
	float4 land = tex.SampleBias(smp, i.uv, -0.5);
	if (water.z > 0) land.rgb = saturate(land.rgb + by * land.a);
	return float4(saturate(land.rgb * info.w), land.a);
}
