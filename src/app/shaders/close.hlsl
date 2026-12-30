// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
// The buildings' shapes (WorldScene::outlines) with their gaps closed, at half their size: grown so much and then shrunk a little more. A
// building is many pictures side by side, some with gaps (the boards of an awning, a gateway): the line goes round all of it and not
// round each. opts.xy: how far, in parts of the texture; opts.z 1 to grow, 0 to shrink; more.xy: 1 / the size drawn to.
cbuffer Owned : register(b0) { float4 cam; float4 grid; float4 opts; float4 more; };
Texture2D shapes : register(t0);
SamplerState smp : register(s0);
float4 VS(uint id : SV_VertexID) : SV_Position { return float4(float2(id & 1, id >> 1) * float2(2, -2) + float2(-1, 1), 0, 1); }
float4 PS(float4 pos : SV_Position) : SV_Target {
	float2 uv = pos.xy * more.xy;
	float4 most = shapes.SampleLevel(smp, uv, 0);
	float least = most.a;
	float3 color = most.rgb / max(most.a, 0.001);
	[unroll] for (int i = 0; i < 18; i++) {
		float2 way;
		sincos(i < 12 ? i * 0.5235988 : i * 1.0471976 + 0.2617994, way.y, way.x);
		float4 a = shapes.SampleLevel(smp, uv + way * opts.xy * (i < 12 ? 1 : 0.5), 0);
		if (a.a > most.a) most = a;
		least = min(least, a.a);
	}
	if (opts.z > 0) return most / max(most.a, 0.001) * saturate(most.a * 2);
	return float4(color, 1) * least;
}
