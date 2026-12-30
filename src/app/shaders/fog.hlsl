// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
// The fog of war over the world, as the game draws it over everything: black where the local player has not explored, darker where
// none of its units sees (as the game's light outside their sight). It multiplies what is drawn; off the grid it leaves it as it is.
// cam as for the objects; grid: the grid's projected top left and 1 / its projected size; opts: vision on, how dark out of sight, an
// explored grid; dst: the quad in NDC. Both edges fade: the explored grid comes softened
// (SoftenExplored) and both are read through a cubic B-spline, so the cells do not show however close the camera is.
cbuffer Fog : register(b0) { float4 cam; float4 grid; float4 opts; float4 dst; };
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
	float2 p = (pos.xy - cam.yz) / cam.xw;
	float2 uv = saturate((p - grid.xy) * grid.zw);
	// Black from the edge of the last explored cell on: the softened grid is 0.5 at that edge and less past it, so the fade is all
	// on explored ground.
	float e = opts.z > 0 ? smoothstep(0, 1, Soft(explored, uv) * 2 - 1) : 1;
	float s = opts.x > 0 ? smoothstep(0, 1, Soft(seen, uv)) : 1;
	float f = e * lerp(opts.y, 1, s);
	return float4(f, f, f, 1);
}
