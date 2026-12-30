// The pictures and the footprints of the two games' objects, compared: a class of the older game takes the picture of a class
// of Great Battles of Rome, and only its pixels say whether it is the same one (the older Catapult is Great Battles of Rome's
// GCatapult; its class called Catapult has Carthage's).
//
// A picture is told by the boxes its frames keep: the games store the same frames under other file names and offsets, but
// each frame keeps its size.
'use strict';

const lower = (s) => s.toLowerCase();
const attr = (tag, name) => (new RegExp(`\\s${name}\\s*=\\s*"([^"]*)"`, 'i').exec(tag) || [])[1];
const EMPTY = '-';
const CELL_HEAD = 30;
const HEADER = 26;
// Share of the older picture's frames another one must have to be the same picture.
const SAME = 0.9;

// Each frame of an .rle picture ({x, y: of its box in the picture, w, h}, or null for an empty one), or null when it is not one
// (the format: src/core/rlesprite.cpp).
function frameBoxes(buf) {
	if (!buf || buf.length < HEADER || buf.toString('latin1', 0, 6) !== 'IMGRLE') return null;
	const cells = buf.readUInt32LE(18) * buf.readUInt32LE(22);
	const out = [];
	let at = HEADER;
	for (let i = 0; i < cells; i++) {
		if (at + 16 > buf.length) return null;
		const [x0, y0, x1, y1] = [0, 4, 8, 12].map((o) => buf.readInt32LE(at + o));
		at += 16;
		if (x0 > x1 || y0 > y1) {
			out.push(null);
			continue;
		}
		if (at + CELL_HEAD > buf.length || buf.toString('latin1', at, at + 4) !== 'RLE2') return null;
		out.push({ x: x0, y: y0, w: buf.readInt32LE(at + 4), h: buf.readInt32LE(at + 8) });
		const size = buf.readUInt32LE(at + 14);
		at += CELL_HEAD;
		at += buf.toString('latin1', at, at + 4) === 'pamm' ? 8 : size;
	}
	return out;
}

const frameSizes = (buf) => {
	const boxes = frameBoxes(buf);
	return boxes && boxes.map((b) => (b ? `${b.w}x${b.h}` : EMPTY));
};

// A .pass grid: {cell: map units per cell, w, h: cells, bits} or null.
function readPass(buf) {
	if (!buf || buf.length < 20 || buf.toString('latin1', 0, 4) !== 'DIRG') return null;
	const cell = buf.readUInt32LE(4);
	return { cell, w: buf.readUInt32LE(12) / cell, h: buf.readUInt32LE(16) / cell, bits: buf.subarray(20) };
}

// The pictures of a game. read(path): a file of its packages, by the path a class writes, or null (kept as .read).
function artCatalog(read) {
	const known = new Map();
	// {frames: Map size -> times it is drawn, total, pass: Buffer or null, text, drawn: [{image, x, y, w, h, sort}] where each
	// layer puts the first frame of its picture, from the place of the object} of an entity file, or null.
	const lookUp = (entity) => {
		const key = lower(entity || '');
		if (known.has(key)) return known.get(key);
		let art = null;
		const xml = entity && read(entity);
		if (xml) {
			const text = xml.toString('latin1').replace(/<!--[\s\S]*?-->/g, '');
			const dir = entity.replace(/[^\\/]*$/, '');
			const frames = new Map();
			let total = 0;
			const first = new Map();
			const seen = new Set();
			for (const m of text.matchAll(/<image\b[^>]*>/g)) {
				const file = (attr(m[0], 'file') || '').replace(/\.rle(\.mmp)?$/i, '');
				if (!file || seen.has(lower(file)) || /shadow/i.test(file + attr(m[0], 'drawmode'))) continue;
				seen.add(lower(file));
				const boxes = (frameBoxes(read(`${dir}${file}.rle.mmp`) || read(`${dir}${file}.rle`)) || []).filter(Boolean);
				for (const b of boxes) {
					const s = `${b.w}x${b.h}`;
					frames.set(s, (frames.get(s) || 0) + 1);
					total++;
				}
				if (boxes.length) first.set(attr(m[0], 'idx'), boxes[0]);
			}
			const drawn = [];
			for (const [l] of text.matchAll(/<layer\b[^>]*>/g)) {
				const box = first.get(attr(l, 'image'));
				const at = (name) => Number(attr(l, name) || 0);
				if (box) drawn.push({ image: attr(l, 'image'), x: at('offsetx') + box.x, y: at('offsety') + box.y, w: box.w, h: box.h, sort: at('sortoffsety') });
			}
			const pass = attr((/<entity\b[^>]*>/.exec(text) || [''])[0], 'pass_file');
			art = { frames, total, pass: (pass && read(dir + pass)) || null, text, drawn };
		}
		known.set(key, art);
		return art;
	};
	lookUp.read = read;
	return lookUp;
}

// Share (0..1) of the frames of `a` that `b` has too, or null when either has no frames to compare.
function likeness(a, b) {
	if (!a || !b || !a.total || !b.total) return null;
	let same = 0;
	for (const [size, n] of a.frames) same += Math.min(n, b.frames.get(size) || 0);
	return same / a.total;
}

module.exports = { artCatalog, frameSizes, readPass, likeness, SAME };
