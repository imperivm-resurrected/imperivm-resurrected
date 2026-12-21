'use strict';
// Offline scan of the sprite descriptors (IMGRLE) of installed packages and of the game's own data, looking for cells with odd geometry or data (read only).
//
//   node tools/scan-sprites.js <the game's folder> [--paks <flattened game paks folder>] [--json <file>] [--top N] [--only a,b]
//
// A descriptor is found by its content (the first six bytes are IMGRLE), not by its name: some are called X.RLE_leg.MMP. For every cell it checks:
//   big        width or height > 400 px
//   aspect     the longer side is more than 12 times the shorter one
//   rect       the cell's rectangle does not have the size the RLE2 header says
//   data       the data block is not a coherent RLE (a row starts outside the block or a run leaves it)
//   outside    a "pamm" cell whose data (offset + size) is not inside the rle.mmp the package can reach: the game's file, or the game's file plus its own tail
//              (a window is not checked against the other tails: this tool does not move descriptors)
//   cells      columns x rows is absurd or the descriptor ends before its last cell
// Output: a count per package and the worst cells (a table). Nothing is written to the game folder.
const fs = require('fs');
const path = require('path');

const HEADER = 56; // IMPRTAIL: 56 bytes before the bytes that go after the game's rle.mmp
const SKIP = /\.(xml|bmp|png|jpg|wav|ogg|mp3|txt|json|bfhp|pak|tail|dll|exe|vs|ini|pass|obj|ttf|avi|bik|ico|md|key)$/i;
const BIG = 400, ASPECT = 12;

const args = process.argv.slice(2);
const opt = (n, d) => { const i = args.indexOf(n); return i < 0 ? d : args[i + 1]; };
const valueFlags = new Set(['--paks', '--json', '--top', '--only']);
const gameDir = args.find((a, i) => !a.startsWith('--') && !valueFlags.has(args[i - 1]));
if (!gameDir) {
	console.error('usage: node tools/scan-sprites.js <game folder> [--paks <folder>] [--json <file>] [--top N] [--only pack,pack]');
	process.exit(1);
}
const top = Number(opt('--top', 20));
const only = opt('--only', '') ? opt('--only', '').split(',') : null;

function* walk(dir) {
	for (const e of fs.readdirSync(dir, {withFileTypes: true})) {
		const p = path.join(dir, e.name);
		if (e.isDirectory()) yield* walk(p);
		else if (e.isFile()) yield p;
	}
}

const head = Buffer.alloc(6);
function isDescriptor(file) {
	if (SKIP.test(file)) return false;
	const fd = fs.openSync(file, 'r');
	const n = fs.readSync(fd, head, 0, 6, 0);
	fs.closeSync(fd);
	return n === 6 && head.toString('latin1') === 'IMGRLE';
}

// ---- the sources of pamm data
const gameMmp = path.join(gameDir, 'rle.mmp');
if (!fs.existsSync(gameMmp)) { console.error('no rle.mmp in ' + gameDir); process.exit(1); }
const baseFd = fs.openSync(gameMmp, 'r');
const baseSize = fs.fstatSync(baseFd).size;

function tailOf(dir) {
	const f = path.join(dir, 'rle.mmp.tail');
	if (!fs.existsSync(f)) return null;
	const fd = fs.openSync(f, 'r');
	return {fd, length: fs.fstatSync(fd).size - HEADER};
}

// Reads `size` bytes at `off` of the rle.mmp a package sees, or null if they are not all inside it.
function readData(tail, off, size) {
	const b = Buffer.alloc(size);
	if (off + size <= baseSize) return fs.readSync(baseFd, b, 0, size, off) === size ? b : null;
	if (off >= baseSize && tail && off + size - baseSize <= tail.length) return fs.readSync(tail.fd, b, 0, size, HEADER + off - baseSize) === size ? b : null;
	return null;
}

// RLE rows as decodeFrame reads them (sdk/tools/lib/rle.js): true if every row starts and ends inside the block.
function rowsOk(data, w, h, fmt, flag) {
	const tbl = h * (flag ? 4 : 2);
	if (data.length < tbl) return false;
	const bpp = fmt === 1 ? 1 : fmt === 3 ? 2 : 0;
	for (let y = 0; y < h; y++) {
		let p = flag ? data.readUInt32LE(y * 4) : data.readUInt16LE(y * 2);
		if (p < tbl || p >= data.length) return false;
		for (let x = 0; x < w;) {
			if (p + 2 > data.length) return false;
			x += data[p];
			const n = data[p + 1];
			p += 2 + n * bpp;
			x += n;
			if (p > data.length) return false;
			if (n === 0 && x >= w) break;
		}
	}
	return true;
}

// Cells of a descriptor: [{i, w, h, rw, rh, mode, flags: [...], off, size, key}]; flags 'cells' alone if the header is absurd.
function scanFile(buf, tail, memo) {
	const out = [];
	if (buf.length < 26) return out;
	const mode = buf.readUInt32LE(6), cols = buf.readUInt32LE(18), rows = buf.readUInt32LE(22);
	if (cols > 4096 || rows > 4096 || cols * rows > 100000) return [{i: -1, w: 0, h: 0, rw: 0, rh: 0, mode, flags: ['cells'], cols, rows}];
	let p = 26;
	for (let i = 0, n = cols * rows; i < n; i++) {
		if (p + 16 > buf.length) { out.push({i, w: 0, h: 0, rw: 0, rh: 0, mode, flags: ['cells'], cols, rows}); break; }
		const x0 = buf.readInt32LE(p), y0 = buf.readInt32LE(p + 4), x1 = buf.readInt32LE(p + 8), y1 = buf.readInt32LE(p + 12);
		p += 16;
		if (x0 > x1 || y0 > y1) continue;
		const c = {i, mode, rw: x1 - x0 + 1, rh: y1 - y0 + 1, w: 0, h: 0, flags: [], cols, rows};
		if (p + 30 > buf.length || buf.toString('latin1', p, p + 4) !== 'RLE2') { c.flags.push('cells'); out.push(c); break; }
		c.w = buf.readInt32LE(p + 4);
		c.h = buf.readInt32LE(p + 8);
		const fmt = buf.readUInt16LE(p + 12), size = buf.readUInt32LE(p + 14), flag = buf.readUInt32LE(p + 22);
		let data = null;
		if (buf.toString('latin1', p + 30, p + 34) === 'pamm') {
			c.off = buf.readUInt32LE(p + 34);
			c.size = size;
			p += 38;
			const key = (tail ? tail.fd : 0) + ':' + c.off + ':' + size + ':' + c.w + ':' + c.h;
			if (memo.has(key)) {
				c.flags.push(...memo.get(key));
				finish(c, out);
				continue;
			}
			data = readData(tail, c.off, size);
			if (!data) c.flags.push('outside');
			const f = [];
			if (data && !rowsOk(data, c.w, c.h, fmt, flag)) f.push('data');
			memo.set(key, f.concat(data ? [] : ['outside']));
			c.flags.push(...f);
		}
		else {
			if (p + 30 + size > buf.length) { c.flags.push('cells'); out.push(c); break; }
			data = buf.subarray(p + 30, p + 30 + size);
			p += 30 + size;
			if (!rowsOk(data, c.w, c.h, fmt, flag)) c.flags.push('data');
		}
		finish(c, out);
	}
	return out;
}

function finish(c, out) {
	if (c.w > BIG || c.h > BIG) c.flags.push('big');
	const hi = Math.max(c.w, c.h), lo = Math.max(1, Math.min(c.w, c.h));
	if (hi / lo > ASPECT) c.flags.push('aspect');
	if (c.w !== c.rw || c.h !== c.rh) c.flags.push('rect');
	out.push(c);
}

function scanTree(label, dir, tail, report) {
	const t0 = Date.now();
	const memo = new Map();
	const r = {label, descriptors: 0, cells: 0, flagged: 0, byFlag: {}, rects: 0, ms: 0};
	for (const f of walk(dir)) {
		if (!isDescriptor(f)) continue;
		r.descriptors++;
		const rel = path.relative(dir, f).split(path.sep).join('/');
		for (const c of scanFile(fs.readFileSync(f), tail, memo)) {
			r.cells++;
			if (!c.flags.length) continue;
			r.flagged++;
			for (const fl of c.flags) r.byFlag[fl] = (r.byFlag[fl] || 0) + 1;
			report.push(Object.assign({pack: label, file: rel}, c));
		}
	}
	r.ms = Date.now() - t0;
	return r;
}

const report = [], summaries = [];
const modsDir = path.join(gameDir, 'mods');
const packs = fs.readdirSync(modsDir, {withFileTypes: true}).filter(e => e.isDirectory() && !e.name.startsWith('_') && (!only || only.includes(e.name))).map(e => e.name);
const paks = opt('--paks', null);
if (paks && (!only || only.includes('game'))) summaries.push(scanTree('game (paks)', paks, null, report));
for (const name of packs) {
	const dir = path.join(modsDir, name);
	summaries.push(scanTree(name, dir, tailOf(dir), report));
}

for (const s of summaries) {
	if (!s.descriptors) continue;
	console.log(`${s.label}: ${s.descriptors} descriptors, ${s.cells} cells, ${s.flagged} flagged ${JSON.stringify(s.byFlag)} (${(s.ms / 1000).toFixed(1)} s)`);
}
const severity = c => (c.flags.includes('outside') ? 1e6 : 0) + (c.flags.includes('data') ? 1e5 : 0) + (c.flags.includes('cells') ? 1e5 : 0) +
	Math.max(Math.max(c.w, c.h) / BIG, Math.max(c.w, c.h) / Math.max(1, Math.min(c.w, c.h)) / ASPECT);
report.sort((a, b) => severity(b) - severity(a));
// One row per file: its worst cell and how many cells are flagged.
const files = new Map();
for (const c of report) {
	const k = c.pack + '|' + c.file;
	if (!files.has(k)) files.set(k, {first: c, cells: 0, flags: new Set()});
	const f = files.get(k);
	f.cells++;
	for (const fl of c.flags) f.flags.add(fl);
}
console.log(`worst ${Math.min(top, files.size)} of ${files.size} files with a flagged cell (${report.length} cells):`);
for (const f of [...files.values()].slice(0, top)) {
	const c = f.first;
	console.log(`${c.pack} | ${c.file} | ${c.w}x${c.h} mode ${c.mode} | ${f.cells} cells | ${[...f.flags].join(',')}`);
}
const json = opt('--json', null);
if (json) fs.writeFileSync(json, JSON.stringify({summaries, report}));
