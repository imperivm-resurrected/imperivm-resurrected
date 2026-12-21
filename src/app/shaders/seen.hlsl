// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
// What the local player's units see now, into a texture of the explored grid's cells (game/worldfog.h), kept with the brightest:
// an ellipse a viewer (its sight in world units, flattened by the projection), soft over three cells at its rim.
// grid: the grid's projected top left, cells a projected pixel, the projection's flattening; size: the grid's columns and rows.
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
