'use strict';
// Measures the rle.mmp.tail of installed packages (read only): the numbers of docs/plans/multi-rle-tail.md.
//
//   node tools/rle-tails-report.js <the game's mods folder> [package ...]     (without packages: every one that has an rle.mmp.tail)
//
// For each tail: its base size and length, the "pamm" cells of the sprite descriptors (.mmp files) that point into it, how much of it they cover, cells that cross the end of
// the game's part or of the tail, and how much of it is a sprite another tail has too (same bytes). Then the descriptor paths that two packages share, and whether the
// graphics they point to are the same in both tails (the DLL cannot tell which of the two the engine opened, so it needs them to be).
const fs = require('fs');
const path = require('path');
const crypto = require('crypto');

const HEADER = 56;
const root = process.argv[2];
if (!root) {
	console.error('usage: node tools/rle-tails-report.js <mods folder> [package ...]');
	process.exit(1);
}
const packs = process.argv.length > 3 ? process.argv.slice(3) : fs.readdirSync(root).filter(d => fs.existsSync(path.join(root, d, 'rle.mmp.tail')));

function* walk(dir) {
	for (const e of fs.readdirSync(dir, {withFileTypes: true})) {
		const p = path.join(dir, e.name);
		if (e.isDirectory()) yield* walk(p);
		else yield p;
	}
}

// The "pamm" cells of an IMGRLE descriptor: {at, off, size}; null if it is not one, false if it is damaged or has a cell that is not RLE2.
function cellsOf(b) {
	if (b.length < 26 || b.toString('latin1', 0, 6) !== 'IMGRLE') return null;
	const out = [];
	let p = 26;
	for (let i = 0, n = b.readUInt32LE(18) * b.readUInt32LE(22); i < n; i++) {
		if (p + 16 > b.length) return false;
		const empty = b.readInt32LE(p) > b.readInt32LE(p + 8) || b.readInt32LE(p + 4) > b.readInt32LE(p + 12);
		p += 16;
		if (empty) continue;
		if (p + 30 > b.length || b.toString('latin1', p, p + 4) !== 'RLE2') return false;
		const size = b.readUInt32LE(p + 14);
		if (b.toString('latin1', p + 30, p + 34) === 'pamm') {
			out.push({at: p + 34, off: b.readUInt32LE(p + 34), size});
			p += 38;
		}
		else p += 30 + size;
	}
	return out;
}

const info = packs.map(name => {
	const dir = path.join(root, name);
	const fd = fs.openSync(path.join(dir, 'rle.mmp.tail'), 'r');
	const head = Buffer.alloc(HEADER);
	fs.readSync(fd, head, 0, HEADER, 0);
	return {name, dir, fd, base: Number(head.readBigUInt64LE(16)), length: fs.fstatSync(fd).size - HEADER};
});
const read = (t, off, size) => {
	const b = Buffer.alloc(size);
	fs.readSync(t.fd, b, 0, size, HEADER + off - t.base);
	return b;
};

const seenBlobs = new Map();
const byPath = new Map();
let end = info.length ? info[0].base : 0;
for (const t of info) {
	const r = {descriptors: 0, damaged: 0, cells: 0, gameCells: 0, tailCells: 0, straddle: 0, past: 0, bytes: 0, dupBytes: 0};
	const ranges = [];
	const mine = new Set();
	for (const f of walk(t.dir)) {
		if (!/\.mmp$/i.test(f)) continue;
		const b = fs.readFileSync(f);
		const cells = cellsOf(b);
		if (cells === null) continue;
		if (cells === false) {
			r.damaged++;
			continue;
		}
		r.descriptors++;
		const rel = path.relative(t.dir, f).toLowerCase().split(path.sep).join('/');
		if (!byPath.has(rel)) byPath.set(rel, []);
		byPath.get(rel).push({t, bytes: b, cells});
		for (const c of cells) {
			r.cells++;
			if (c.off < t.base) {
				r.gameCells++;
				if (c.off + c.size > t.base) r.straddle++;
				continue;
			}
			r.tailCells++;
			if (c.off + c.size - t.base > t.length) r.past++;
			ranges.push([c.off - t.base, c.off - t.base + c.size]);
			const h = crypto.createHash('md5').update(read(t, c.off, c.size)).digest('hex');
			if (!mine.has(h)) {
				mine.add(h);
				r.bytes += c.size;
				if (seenBlobs.has(h) && seenBlobs.get(h) !== t.name) r.dupBytes += c.size;
			}
		}
	}
	for (const h of mine) if (!seenBlobs.has(h)) seenBlobs.set(h, t.name);
	ranges.sort((a, b) => a[0] - b[0]);
	let covered = 0, from = 0, to = -1;
	for (const [a, b] of ranges) {
		if (a > to) {
			covered += to - from;
			from = a;
			to = b;
		}
		else if (b > to) to = b;
	}
	covered += ranges.length ? to - from : 0;
	end += t.length;
	console.log(`${t.name}: base ${t.base}, tail ${t.length} bytes, ${r.descriptors} descriptors (${r.damaged} damaged), ${r.cells} cells (${r.gameCells} in the game's part, ${r.tailCells} in the tail), ` +
		`covered ${(100 * covered / t.length).toFixed(1)}%, cells across the game's end ${r.straddle}, past the tail ${r.past}, distinct sprites ${r.bytes} bytes, of them in an earlier tail too ${r.dupBytes}`);
}
console.log(`windows one after the other from the game's size: end at byte ${end} (${end < 0xffffffff ? 'fits' : 'DOES NOT FIT'} in 32 bits)`);

let shared = 0, identical = 0, sameGraphics = 0, tailCells = 0;
for (const list of byPath.values()) {
	if (list.length < 2) continue;
	shared++;
	if (list.every(x => x.bytes.equals(list[0].bytes))) identical++;
	for (const c of list[0].cells) {
		if (c.off < list[0].t.base) continue;
		tailCells++;
		const blobs = list.map(x => read(x.t, c.off, c.size));
		if (blobs.every(x => x.equals(blobs[0]))) sameGraphics++;
	}
}
console.log(`descriptor paths in more than one package: ${shared} (${identical} with the same bytes in all); their cells in a tail: ${tailCells}, with the same graphics in every owner's tail: ${sameGraphics}`);
