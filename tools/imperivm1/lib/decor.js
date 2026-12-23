// The rocks of the older games. Great Battles of Rome has them with the picture cut or placed otherwise and another footprint
// (Cliffs4 blocks 998 cells and is drawn 12 and 32 pixels away from Rock Large 01, which blocks 1200): a map made with the older
// ones got its passages closed, or opened. Each one the older game places and that differs gets a class of the campaign
// (I1Cliffs4) with Great Battles of Rome's picture where the older one was drawn, and the older footprint.
'use strict';

const lower = (s) => s.toLowerCase();
const setAttr = (tag, name, value) => tag.replace(new RegExp(`(\\s${name}\\s*=\\s*")[^"]*(")`), `$1${value}$2`);
const number = (tag, name) => Number((new RegExp(`\\s${name}\\s*=\\s*"([^"]*)"`).exec(tag) || [])[1] || 0);

// The only picture of an object that stands still and closes the way, or null.
const rock = (art) => (art && art.pass && art.total === 1 && art.drawn.length === 1 ? art.drawn[0] : null);

const centre = (d) => [d.x + d.w / 2, d.y + d.h / 2];

// How far to move the picture of `is` for its middle to be where that of `was` is: [x, y].
function shift(was, is) {
	const [a, b] = [centre(was), centre(is)];
	return [Math.round(a[0] - b[0]), Math.round(a[1] - b[1])];
}

const placed = (was, is) => was.pass.equals(is.pass) && shift(rock(was), rock(is)).every((n) => n === 0) && rock(was).sort === rock(is).sort;

// [{id, i1, gbr, text (the class file), files: Map path -> Buffer}]. target(id): the class of Great Battles of Rome that stands
// for one of the older game, or null.
function rockClasses(gbr, src, target) {
	const out = [];
	for (const c of new Set(src.classes.values())) {
		const to = c.entity && !/unit|hero|building|gate/i.test(c.cpp || '') && target(c.id);
		if (!to || !to.entity) continue;
		const [was, is] = [src.art(c.entity), gbr.art(to.entity)];
		if (!rock(was) || !rock(is) || placed(was, is)) continue;
		const id = src.prefix + c.id;
		const [dx, dy] = shift(rock(was), rock(is));
		const dir = to.entity.replace(/[^\\/]*$/, '');
		const entity = is.text
			.replace(/<entity\b[^>]*>/, (t) => setAttr(setAttr(t, 'name', id), 'pass_file', `${id}.pass`))
			.replace(/<layer\b[^>]*>/g, (t) => {
				const moved = setAttr(setAttr(t, 'offsetx', number(t, 'offsetx') + dx), 'offsety', number(t, 'offsety') + dy);
				return new RegExp(`\\simage\\s*=\\s*"${rock(is).image}"`).test(t) ? setAttr(moved, 'sortoffsety', rock(was).sort) : moved;
			});
		const text = gbr
			.readData(to.file)
			.toString('latin1')
			.replace(/<class\b[^>]*>/, (t) => setAttr(setAttr(t, 'id', id), 'entity', `${dir}${id}.ent.xml`).replace(/\s+altid\s*=\s*"[^"]*"/, ''));
		out.push({
			id,
			i1: c.id,
			gbr: to.id,
			text,
			files: new Map([
				[`${dir}${id}.ent.xml`, Buffer.from(entity, 'latin1')],
				[`${dir}${id}.pass`, was.pass],
			]),
		});
	}
	return out.sort((a, b) => (lower(a.id) < lower(b.id) ? -1 : 1));
}

module.exports = { rockClasses, rock, placed };
