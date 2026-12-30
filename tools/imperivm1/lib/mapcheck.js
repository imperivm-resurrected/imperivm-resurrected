// The ways of a campaign's maps against the older game's (convert.js --audit, and imperivm2/convert.js always): the terrain and
// the footprints of the objects say which places of a map can be walked to from each other. A place with something in it that
// the conversion cuts off, or a settlement it opens, is an error: the older map was made with other footprints.
'use strict';
const { artCatalog, readPass } = require('./art');
const { classIndex } = require('./i1classes');

const lower = (s) => s.toLowerCase();
const attr = (tag, name) => (new RegExp(`\\s${name}\\s*=\\s*"([^"]*)"`).exec(tag) || [])[1];
const GRID_HEAD = 20;
// Smaller places are gaps between objects.
const PLACE = 150;

// "map@x,y of a settlement or object in the place" -> why it is as it must be.
const REVIEWED = {
	'1395@14705,14633': 'the fort of player 3: closed by walls Great Battles of Rome draws, and blocks, wider; Imperivm I\'s left a gap of one cell beside them. Its gates open the way in both',
};

// {width, closed: Uint8Array of cells, objects: [{num, id, x, y, settlement}]} of a map, or null when it has no terrain grid.
function mapGrid(files, folder, index, art) {
	const grid = files.get(lower(`${folder}/terrain.pass.grid`));
	const objects = files.get(lower(`${folder}/map.obj.xml`));
	if (!grid || !objects) return null;
	const bits = grid.subarray(GRID_HEAD);
	const width = Math.sqrt(bits.length * 8);
	const closed = new Uint8Array(width * width);
	for (let i = 0; i < closed.length; i++) closed[i] = (bits[i >> 3] >> (i & 7)) & 1;
	const list = [];
	for (const [tag] of objects.toString('latin1').matchAll(/<scriptobj\b[\s\S]*?>/g)) {
		const c = index.get(lower(attr(tag, 'class') || ''));
		if (!c) continue;
		const [x, y] = [Number(attr(tag, 'x')), Number(attr(tag, 'y'))];
		list.push({ num: attr(tag, 'num'), id: c.id, x, y, settlement: /townhall|village$|outpost/i.test(c.id) });
		const look = c.entity && !/unit|hero/i.test(c.cpp || '') && art(c.entity);
		const pass = look && look.pass && readPass(look.pass);
		if (!pass) continue;
		const [left, top] = [(x >> 4) - (pass.w >> 1), (y >> 4) - (pass.h >> 1)];
		for (let v = 0; v < pass.h; v++) {
			for (let u = 0; u < pass.w; u++) {
				const k = v * pass.w + u;
				const [X, Y] = [left + u, top + v];
				if ((pass.bits[k >> 3] >> (k & 7)) & 1 && X >= 0 && Y >= 0 && X < width && Y < width) closed[Y * width + X] = 1;
			}
		}
	}
	return { width, closed, objects: list };
}

// The place each open cell is in (0 for a closed one).
function places({ width, closed }) {
	const out = new Int32Array(closed.length);
	let last = 0;
	for (let s = 0; s < closed.length; s++) {
		if (closed[s] || out[s]) continue;
		out[s] = ++last;
		const stack = [s];
		while (stack.length) {
			const i = stack.pop();
			const x = i % width;
			for (const j of [x ? i - 1 : -1, x < width - 1 ? i + 1 : -1, i - width, i + width]) {
				if (j >= 0 && j < closed.length && !closed[j] && !out[j]) {
					out[j] = last;
					stack.push(j);
				}
			}
		}
	}
	return out;
}

// The parts, other than the largest, into which `after` splits each place of `before`: [Set of cells].
function splits(before, after) {
	const parts = new Map();
	for (let i = 0; i < before.length; i++) {
		if (!before[i] || !after[i]) continue;
		if (!parts.has(before[i])) parts.set(before[i], new Map());
		const by = parts.get(before[i]);
		if (!by.has(after[i])) by.set(after[i], []);
		by.get(after[i]).push(i);
	}
	const out = [];
	for (const by of parts.values()) {
		const sorted = [...by.values()].sort((a, b) => b.length - a.length);
		for (const cells of sorted.slice(1)) if (cells.length >= PLACE) out.push(new Set(cells));
	}
	return out;
}

// The objects of a map in a part: those with a cell of it within two of theirs, or for a settlement around its building.
function inside(map, cells) {
	const near = (o) => {
		const r = o.settlement ? 24 : 2;
		for (let dy = -r; dy <= r; dy++) for (let dx = -r; dx <= r; dx++) if (cells.has(((o.y >> 4) + dy) * map.width + (o.x >> 4) + dx)) return true;
		return false;
	};
	return map.objects.filter(near);
}

// before, after: the files of an adventure (Map path -> Buffer); files: those of the data mod; name: of the adventure.
// Returns {errors, lines}.
function checkMaps({ gbr, src, before, after, files, name = '' }) {
	const [errors, lines] = [[], []];
	const low = (m) => new Map([...m].map(([p, buf]) => [lower(p), buf]));
	const [was, is, mod] = [low(before), low(after), low(files)];
	const [oldIndex, index] = [classIndex(src), classIndex(gbr)];
	const art = artCatalog((p) => mod.get(lower(p).replace(/\\/g, '/')) || gbr.art.read(p));
	let count = 0;
	for (const p of was.keys()) {
		const id = (/^maps\/([^/]+)\/map\.obj\.xml$/.exec(p) || [])[1];
		if (!id) continue;
		const [a, b] = [mapGrid(was, `maps/${id}`, oldIndex, src.art), mapGrid(is, `maps/${id}`, index, art)];
		if (!a || !b) {
			errors.push(`ways: ${name}map ${id} has no terrain.pass.grid or map.obj.xml`);
			continue;
		}
		count++;
		const [pa, pb] = [places(a), places(b)];
		const say = (cells, map, what, all) => {
			const found = inside(map, cells).filter((o) => all || o.settlement);
			if (!found.length) return;
			const first = found.find((o) => o.settlement) || found[0];
			const known = found.map((o) => REVIEWED[`${id}@${o.x},${o.y}`]).find(Boolean);
			const text = `ways: ${name}map ${id}, ${cells.size} cells around ${first.x},${first.y} ${what}: ${[...new Set(found.map((o) => o.id))].slice(0, 6).join(', ')}`;
			if (known) lines.push(`${text}; ${known}`);
			else errors.push(text);
		};
		for (const cells of splits(pa, pb)) say(cells, b, 'cannot be walked to, and could in the older game', true);
		for (const cells of splits(pb, pa)) say(cells, a, 'can be walked to, and could not in the older game', false);
	}
	lines.unshift(`ways: ${name}${count} maps compared`);
	return { errors, lines };
}

module.exports = { checkMaps, mapGrid, places, splits };
