// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
// Whose the soldiers are, over the fog: their shapes (WorldScene::armies, drawn before into a texture as large as the back buffer, in
// their owner's colour, whole) filled with most of that colour and a thin line of it round them, all of it as much as more.w: a shape
// drawn faint would let the line's colour in over all of it. The constants are the zones'. more.z 1: the shapes are those of buildings and
// `closed` has them without their gaps (close.hlsl).
cbuffer Owned : register(b0) { float4 cam; float4 grid; float4 opts; float4 more; };
Texture2D<float> explored : register(t0);
Texture2D shapes : register(t1);
Texture2D closed : register(t2);
SamplerState smp : register(s0);
float4 VS(uint id : SV_VertexID) : SV_Position { return float4(float2(id & 1, id >> 1) * float2(2, -2) + float2(-1, 1), 0, 1); }
void Over(inout float4 d, float3 c, float a) { d = float4(c * a + d.rgb * (1 - a), a + d.a * (1 - a)); }
float4 At(float2 uv) {
	float4 a = shapes.SampleLevel(smp, uv, 0);
	if (more.z <= 0) return a;
	// Half as large as the screen: its edge is made as thin as theirs.
	float4 whole = closed.SampleLevel(smp, uv, 0);
	return max(a, whole / max(whole.a, 0.001) * saturate(whole.a * 2 - 0.5));
}
float4 PS(float4 pos : SV_Position) : SV_Target {
	float2 uv = pos.xy * more.xy;
	float4 here = At(uv), sum = here;
	float by = here.a, beyond = 0;
	[unroll] for (int i = 0; i < 8; i++) {
		float2 way;
		sincos(i * 0.7853982, way.y, way.x);
		way *= more.xy * opts.x;
		float4 a = At(uv + way);
		sum += a;
		by = max(by, a.a);
		beyond = max(beyond, At(uv + way * 1.9).a);
	}
	float seen = 1;
	if (opts.w > 0) seen = smoothstep(0, 1, explored.SampleLevel(smp, saturate(((pos.xy - cam.yz) / cam.xw - grid.xy) * grid.zw), 0) * 2 - 1);
	float3 color = sum.rgb / max(sum.a, 0.001);
	float4 c = 0;
	Over(c, 0, 0.3 * saturate(beyond * 1.5) * (1 - by));
	Over(c, color, saturate(by * 1.5) * (1 - here.a));
	Over(c, color, here.a * opts.y);
	c.rgb *= opts.z;
	return c * seen * more.w;
}
