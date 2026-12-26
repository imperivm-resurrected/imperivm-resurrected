// The outlines of a TrueType font's letters as SVG paths, [letter, path] each, on a canvas of 100 x 100 with the capitals 96 tall and centred: the
// letters of the clans' emblems come from the game's own headline typeface (mod/typefaces/LeagueGothic.ttf).
const fs = require('fs');

module.exports = function letters(file, text) {
	const b = fs.readFileSync(file), tables = {};
	for (let i = 0; i < b.readUInt16BE(4); i++) {
		const at = 12 + i * 16;
		tables[b.toString('latin1', at, at + 4)] = b.readUInt32BE(at + 8);
	}
	const { cmap, glyf, head, loca } = tables, long = b.readInt16BE(head + 50) === 1;
	const placeOf = g => long ? b.readUInt32BE(loca + g * 4) : b.readUInt16BE(loca + g * 2) * 2;
	let map = 0;
	for (let i = 0; i < b.readUInt16BE(cmap + 2); i++) {
		const sub = cmap + b.readUInt32BE(cmap + 4 + i * 8 + 4);
		if (b.readUInt16BE(sub) === 4) map = sub;
	}
	if (!map) throw new Error('letters: the font has no table of letters this reads');
	const glyphOf = code => {
		const n = b.readUInt16BE(map + 6) / 2, ends = map + 14, starts = ends + 2 * n + 2, deltas = starts + 2 * n, offsets = deltas + 2 * n;
		for (let i = 0; i < n; i++) {
			if (code > b.readUInt16BE(ends + i * 2)) continue;
			const start = b.readUInt16BE(starts + i * 2), delta = b.readUInt16BE(deltas + i * 2), offset = b.readUInt16BE(offsets + i * 2);
			if (code < start) return 0;
			const g = offset ? b.readUInt16BE(offsets + i * 2 + offset + (code - start) * 2) : code;
			return g ? g + delta & 0xffff : 0;
		}
		return 0;
	};
	// The contours of a glyph as lists of [x, y, on the curve]; one made of others is put together.
	const contours = g => {
		let at = glyf + placeOf(g);
		if (placeOf(g) === placeOf(g + 1)) return [];
		const n = b.readInt16BE(at);
		at += 10;
		if (n < 0) {
			const out = [];
			for (let flags = 0x20; flags & 0x20;) {
				flags = b.readUInt16BE(at);
				const part = b.readUInt16BE(at + 2);
				at += 4;
				const [dx, dy] = flags & 1 ? [b.readInt16BE(at), b.readInt16BE(at + 2)] : [b.readInt8(at), b.readInt8(at + 1)];
				at += flags & 1 ? 4 : 2;
				if (flags & 0xc8) throw new Error('letters: a scaled part');
				out.push(...contours(part).map(c => c.map(([x, y, on]) => [x + dx, y + dy, on])));
			}
			return out;
		}
		const ends = Array.from({ length: n }, (_, i) => b.readUInt16BE(at + i * 2)), count = ends[n - 1] + 1;
		at += n * 2;
		at += 2 + b.readUInt16BE(at);
		const flags = [];
		while (flags.length < count) {
			const f = b[at++];
			flags.push(f);
			if (f & 8) for (let k = b[at++]; k > 0; k--) flags.push(f);
		}
		const axis = (short, same) => {
			let v = 0;
			return flags.map(f => {
				if (f & short) v += f & same ? b[at++] : -b[at++];
				else if (!(f & same)) { v += b.readInt16BE(at); at += 2; }
				return v;
			});
		};
		const xs = axis(2, 16), ys = axis(4, 32);
		return ends.map((end, i) => {
			const from = i ? ends[i - 1] + 1 : 0;
			return xs.slice(from, end + 1).map((x, k) => [x, ys[from + k], !!(flags[from + k] & 1)]);
		});
	};
	const bounds = list => { const p = list.flat(), x = p.map(q => q[0]), y = p.map(q => q[1]); return [Math.min(...x), Math.max(...x), Math.min(...y), Math.max(...y)]; };
	const tall = bounds(contours(glyphOf('H'.charCodeAt(0))))[3], n = v => +v.toFixed(2);
	return [...text].map(letter => {
		const list = contours(glyphOf(letter.charCodeAt(0)));
		if (!list.length) throw new Error('letters: no ' + letter);
		const [x0, x1, y0, y1] = bounds(list), scale = 96 / Math.max(tall, y1 - Math.min(0, y0)), middle = (Math.max(tall, y1) + Math.min(0, y0)) / 2;
		const at = ([x, y]) => `${n(50 + (x - (x0 + x1) / 2) * scale)} ${n(50 - (y - middle) * scale)}`, half = (p, q) => [(p[0] + q[0]) / 2, (p[1] + q[1]) / 2, true];
		const d = list.map(c => {
			const first = c.findIndex(p => p[2]), turned = first < 0 ? [half(c[0], c.at(-1)), ...c] : [...c.slice(first), ...c.slice(0, first)];
			let out = 'M' + at(turned[0]);
			for (let i = 1; i <= turned.length; i++) {
				const p = turned[i % turned.length];
				if (p[2]) { if (i < turned.length) out += 'L' + at(p); continue; }
				const next = turned[(i + 1) % turned.length], to = next[2] ? next : half(p, next);
				out += `Q${at(p)} ${at(to)}`;
				if (next[2]) i++;
			}
			return out + 'Z';
		}).join('');
		return [letter, d];
	});
};
