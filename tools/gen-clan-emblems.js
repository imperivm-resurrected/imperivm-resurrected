// Writes src/core/clanemblem_data.cpp from tools/clan-emblems/parts.js: every piece as polygons and thick lines, so the game needs no
// curves, transforms or reader of drawings.
//   node tools/gen-clan-emblems.js
const fs = require('fs');
const path = require('path');
const { SHAPES, FIELDS, SYMBOLS } = require('./clan-emblems/parts.js');

const SCALE = 20; // the points are whole twentieths of a unit
const STEP = 0.06; // how far a flattened curve may be from the true one

// ---- matrices [a b c d e f], as SVG has them
const mul = (m, k) => [m[0] * k[0] + m[2] * k[1], m[1] * k[0] + m[3] * k[1], m[0] * k[2] + m[2] * k[3], m[1] * k[2] + m[3] * k[3], m[0] * k[4] + m[2] * k[5] + m[4], m[1] * k[4] + m[3] * k[5] + m[5]];
const at = (m, [x, y]) => [m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5]];
function transform(text) {
	let m = [1, 0, 0, 1, 0, 0];
	for (const [, name, args] of (text || '').matchAll(/(\w+)\(([^)]*)\)/g)) {
		const v = args.trim().split(/[\s,]+/).map(Number);
		if (name === 'translate') m = mul(m, [1, 0, 0, 1, v[0], v[1] || 0]);
		else if (name === 'scale') m = mul(m, [v[0], 0, 0, v.length > 1 ? v[1] : v[0], 0, 0]);
		else if (name === 'rotate') {
			const a = v[0] * Math.PI / 180, c = Math.cos(a), s = Math.sin(a), [x, y] = [v[1] || 0, v[2] || 0];
			m = mul(mul(mul(m, [1, 0, 0, 1, x, y]), [c, s, -s, c, 0, 0]), [1, 0, 0, 1, -x, -y]);
		} else throw new Error('transform: ' + name);
	}
	return m;
}

// ---- a path's subpaths as points
function arc(p, rx, ry, turn, large, sweep, q) {
	// The centre form of an elliptical arc (SVG 1.1, F.6).
	const f = turn * Math.PI / 180, c = Math.cos(f), s = Math.sin(f), dx = (p[0] - q[0]) / 2, dy = (p[1] - q[1]) / 2;
	const x = c * dx + s * dy, y = -s * dx + c * dy, grow = Math.sqrt(Math.max(1, x * x / (rx * rx) + y * y / (ry * ry)));
	rx *= grow; ry *= grow;
	const k = (large === sweep ? -1 : 1) * Math.sqrt(Math.max(0, (rx * rx * ry * ry - rx * rx * y * y - ry * ry * x * x) / (rx * rx * y * y + ry * ry * x * x)));
	const cx = k * rx * y / ry, cy = -k * ry * x / rx, a0 = Math.atan2((y - cy) / ry, (x - cx) / rx);
	let sweepAngle = Math.atan2((-y - cy) / ry, (-x - cx) / rx) - a0;
	if (sweep && sweepAngle < 0) sweepAngle += 2 * Math.PI;
	if (!sweep && sweepAngle > 0) sweepAngle -= 2 * Math.PI;
	const mx = (p[0] + q[0]) / 2 + c * cx - s * cy, my = (p[1] + q[1]) / 2 + s * cx + c * cy;
	return t => { const a = a0 + sweepAngle * t, u = rx * Math.cos(a), v = ry * Math.sin(a); return [mx + c * u - s * v, my + s * u + c * v]; };
}
const bezier = pts => t => { let l = pts; while (l.length > 1) l = l.slice(1).map((q, i) => [l[i][0] + (q[0] - l[i][0]) * t, l[i][1] + (q[1] - l[i][1]) * t]); return l[0]; };
function flatten(f, out, t0 = 0, t1 = 1, a = f(0), b = f(1), deep = 0) {
	const tm = (t0 + t1) / 2, m = f(tm), away = p => { const dx = b[0] - a[0], dy = b[1] - a[1], l = Math.hypot(dx, dy); return l < 1e-9 ? Math.hypot(p[0] - a[0], p[1] - a[1]) : Math.abs(dx * (p[1] - a[1]) - dy * (p[0] - a[0])) / l; };
	if (deep < 2 || deep < 9 && Math.max(away(m), away(f((t0 + tm) / 2)), away(f((tm + t1) / 2))) > STEP) { flatten(f, out, t0, tm, a, m, deep + 1); flatten(f, out, tm, t1, m, b, deep + 1); } else out.push(b);
}
function subpaths(d) {
	const tokens = d.match(/[a-zA-Z]|-?(?:\d+\.?\d*|\.\d+)(?:e-?\d+)?/g), runs = [];
	let i = 0, cmd = '', p = [0, 0], start = [0, 0], run = null;
	const num = () => Number(tokens[i++]), point = rel => { const x = num(), y = num(); return rel ? [p[0] + x, p[1] + y] : [x, y]; };
	const begin = () => { if (!run) { run = { points: [p], closed: false }; runs.push(run); } };
	while (i < tokens.length) {
		if (/[a-zA-Z]/.test(tokens[i])) cmd = tokens[i++];
		const rel = cmd === cmd.toLowerCase(), up = cmd.toUpperCase();
		if (up === 'Z') { if (run) run.closed = true; run = null; p = start; continue; }
		if (up === 'M') { p = start = point(rel); run = null; begin(); cmd = rel ? 'l' : 'L'; continue; }
		begin();
		if (up === 'L') p = point(rel), run.points.push(p);
		else if (up === 'H') { const x = num(); p = [rel ? p[0] + x : x, p[1]]; run.points.push(p); }
		else if (up === 'V') { const y = num(); p = [p[0], rel ? p[1] + y : y]; run.points.push(p); }
		else if (up === 'Q' || up === 'C') { const pts = [p]; for (let k = 0; k < (up === 'Q' ? 2 : 3); k++) pts.push(point(rel)); flatten(bezier(pts), run.points); p = pts.at(-1); }
		else if (up === 'A') { const rx = num(), ry = num(), turn = num(), large = num(), sweep = num(), q = point(rel); flatten(arc(p, rx, ry, turn, large, sweep, q), run.points); p = q; }
		else throw new Error('path: ' + cmd);
	}
	return runs.filter(r => r.points.length > 1);
}

// ---- the elements of a drawing, in order, as fills and strokes
const INK = 'ink', DETAIL = 'detail';
function drawing(text) {
	const ops = [], stack = [{ m: [1, 0, 0, 1, 0, 0], fill: INK, stroke: 'none', width: 1 }];
	for (const [, close, tag, body, self] of text.matchAll(/<(\/?)(\w+)((?:\s+[\w-]+="[^"]*")*)\s*(\/?)>/g)) {
		if (close) { stack.pop(); continue; }
		const a = Object.fromEntries([...body.matchAll(/([\w-]+)="([^"]*)"/g)].map(m => [m[1], m[2]])), up = stack.at(-1), num = k => Number(a[k] || 0);
		const paint = v => v === 'currentColor' ? INK : v;
		const now = { m: a.transform ? mul(up.m, transform(a.transform)) : up.m, fill: a.fill ? paint(a.fill) : up.fill, stroke: a.stroke ? paint(a.stroke) : up.stroke, width: a['stroke-width'] ? num('stroke-width') : up.width };
		if (!self) stack.push(now);
		if (tag === 'g') continue;
		let d = a.d;
		if (tag === 'circle' || tag === 'ellipse') { const rx = num(tag === 'circle' ? 'r' : 'rx'), ry = num(tag === 'circle' ? 'r' : 'ry'), x = num('cx'), y = num('cy'); d = `M${x} ${y - ry}A${rx} ${ry} 0 0 1 ${x} ${y + ry}A${rx} ${ry} 0 0 1 ${x} ${y - ry}Z`; }
		else if (tag === 'rect') {
			const x = num('x'), y = num('y'), w = num('width'), h = num('height'), r = num('rx');
			d = r ? `M${x + r} ${y}H${x + w - r}A${r} ${r} 0 0 1 ${x + w} ${y + r}V${y + h - r}A${r} ${r} 0 0 1 ${x + w - r} ${y + h}H${x + r}A${r} ${r} 0 0 1 ${x} ${y + h - r}V${y + r}A${r} ${r} 0 0 1 ${x + r} ${y}Z` : `M${x} ${y}H${x + w}V${y + h}H${x}Z`;
		} else if (tag !== 'path') throw new Error('element: ' + tag);
		const runs = subpaths(d).map(r => ({ closed: r.closed, points: r.points.map(p => at(now.m, p)) }));
		if (now.fill !== 'none') ops.push({ paint: now.fill, evenOdd: a['fill-rule'] === 'evenodd', width: 0, runs });
		if (now.stroke !== 'none') ops.push({ paint: now.stroke, evenOdd: false, width: now.width * Math.sqrt(Math.abs(now.m[0] * now.m[3] - now.m[1] * now.m[2])), runs });
	}
	return ops;
}

// ---- the file
const points = [], runs = [], ops = [];
function piece(id, label, list, more = '') {
	const first = ops.length;
	for (const o of list) {
		const firstRun = runs.length;
		for (const r of o.runs) {
			const from = points.length, whole = r.points.map(p => p.map(v => Math.round(v * SCALE))).filter((p, i, l) => !i || p[0] !== l[i - 1][0] || p[1] !== l[i - 1][1]);
			points.push(...whole);
			runs.push([from, whole.length, r.closed ? 1 : 0]);
		}
		ops.push([o.paint === DETAIL ? 1 : 0, o.evenOdd ? 1 : 0, Math.round(o.width * SCALE), firstRun, runs.length - firstRun]);
	}
	return `\t{"${id}", "${label.replace(/[^ -~]/g, c => [...Buffer.from(c)].map(b => '\\x' + b.toString(16).toUpperCase()).join(''))}", ${first}, ${ops.length - first}${more}},`;
}
const shapes = Object.entries(SHAPES).map(([id, [label, d, scale, middle]]) => piece(id, label, drawing(`<path d="${d}"/>`), `, ${Math.round(scale * 100)}, ${middle}`));
// The border follows the shape: it is the shape's own outline, which the game draws thick.
const fields = Object.entries(FIELDS).map(([id, [label, make]]) => piece(id, label, id === 'orla' ? [] : drawing(make(INK, ''))));
const symbols = Object.entries(SYMBOLS).map(([id, [label, make, group]]) => piece(id, label, drawing(make(DETAIL)), `, 0, 0, ${group || 0}`));
const rows = (list, each) => { const out = []; for (let i = 0; i < list.length; i += each) out.push('\t' + list.slice(i, i + each).map(v => `{${v.join(', ')}},`).join(' ')); return out.join('\n'); };

const text = `// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
// Generated by tools/gen-clan-emblems.js. Do not edit.
#include "core/clanemblem_data.h"

const ClanPoint kClanPoints[] = {
${rows(points, 12)}
};

const ClanRun kClanRuns[] = {
${rows(runs, 10)}
};

const ClanDraw kClanOps[] = {
${rows(ops, 8)}
};

const ClanPiece kClanShapes[kClanShapeCount] = {
${shapes.join('\n')}
};

const ClanPiece kClanFields[kClanFieldCount] = {
${fields.join('\n')}
};

const ClanPiece kClanSymbols[kClanSymbolCount] = {
${symbols.join('\n')}
};
`;
const header = `// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
// Generated by tools/gen-clan-emblems.js. Do not edit.
#include <cstdint>

// The pieces of the clans' emblems as polygons and thick lines, in ${SCALE}ths of a unit: a canvas of 100 x 120 for the shapes and the fields and of
// 100 x 100 for the symbols.
constexpr int kClanPointScale = ${SCALE};
struct ClanPoint {
	int16_t x, y;
};
struct ClanRun {
	int first, count, closed;
};
// \`detail\`: in the colour of the details and not the piece's own. \`width\`: 0 fills the runs, else each is a line that thick.
struct ClanDraw {
	int detail, evenOdd, width, firstRun, runs;
};
// \`scale\` and \`middle\` are a shape's: how large a symbol of size 100 is on it, in percent, and the height of its centre. \`group\` is a
// symbol's.
enum ClanGroup { kClanBeasts, kClanFigures, kClanPlain, kClanLetters, kClanGroups };
struct ClanPiece {
	const char *id, *label;
	int firstOp, ops, scale, middle, group;
};
constexpr int kClanShapeCount = ${shapes.length}, kClanFieldCount = ${fields.length}, kClanSymbolCount = ${symbols.length};
extern const ClanPoint kClanPoints[];
extern const ClanRun kClanRuns[];
extern const ClanDraw kClanOps[];
extern const ClanPiece kClanShapes[kClanShapeCount];
extern const ClanPiece kClanFields[kClanFieldCount];
extern const ClanPiece kClanSymbols[kClanSymbolCount];
`;
const core = path.join(__dirname, '..', 'src', 'core');
fs.writeFileSync(path.join(core, 'clanemblem_data.h'), header);
fs.writeFileSync(path.join(core, 'clanemblem_data.cpp'), text);
console.log(`${shapes.length} shapes, ${fields.length} fields, ${symbols.length} symbols: ${points.length} points`);
