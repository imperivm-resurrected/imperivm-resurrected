// Checks of a campaign's own classes against the older game's (convert.js --audit, and imperivm2/convert.js always): what the
// conversion decides for each class by a rule, looked at again from both games' files.
//
//   pictures       each class has the older class's picture (lib/art.js), when Great Battles of Rome has it under any name.
//   rocks          each one is drawn where it was, with its footprint (lib/decor.js).
//   siege engines  each one throws what Great Battles of Rome's of the same picture does: it takes it from the class.
//   right click    a click with each unit on each kind of target tries the same commands, in the same order (lib/rightclick.js).
//   life and capture   the properties that decide them have the older game's value.
//   engine effects each script of the older game that Great Battles of Rome's of the same name has since given an effect of the
//                  engine's: it may be that the older engine did it by itself. Reviewed one by one in EFFECTS.
'use strict';
const { artCatalog, likeness, SAME } = require('./art');
const { placed, rock } = require('./decor');
const { clickOrder, clickRules, commandMethods, commandState } = require('./rightclick');
const { ancestry, classIndex, kindsOf } = require('./i1classes');

const lower = (s) => s.toLowerCase();
const live = (t) => t.replace(/<!--[\s\S]*?-->/g, '');

const LIFE_PROPS = ['maxhealth', 'can_be_captured', 'capture_health_percent', 'range', 'speed', 'sight', 'lifespan'];

// Calls that change the state of an object, its orders or its owner.
const EFFECT = /^(?:Damage|Erase|SetPlayer|Kill|Die|Destroy|Heal|SetHealth|AddUnit|RemoveUnit|SetGold|SetFood|Add(?:To)?Gold|Add(?:To)?Food|ResetLoyalty|SetLoyalty|Capture|ForceAddUnit|KillCommand|SetCommand|AddCommand|DelBonus|AddBonus|RemoveBonus|AddExp\w*|SetExp\w*|SetLevel|SetStamina|SetFeeding|SetNoAIFlag|SetVisible|SetEntering|ClearCommands|ExecCmd|ExecDefaultCmd|Place|SetArmy|AttachTo|DetachFrom|DetachArmy|SetPos|UnitsOut|StopTraining|SetRuins|Repair)$/;

const NEW = 'Great Battles of Rome\'s own rule, neither older engine has it';
const ORDER = 'how its script goes on with its orders; the older one ends another way';
// Script (lower case) -> why the older one does without the effects. `engine`: the older engine did it by itself and the mod's DLL
// does it for the campaign's classes: the name of its address in src/addr (selfcheck.js looks for its hook).
const EFFECTS = {
	'catapult_idle.vs': { engine: 'kCatapultUnitLeft', why: 'both older engines take down a siege engine when its last soldier leaves it (Imperivm.exe 004dd4a0)' },
	'unit_build_catapult.vs': { engine: 'kUnitGiveCommand', why: 'Imperivm I\'s engine takes a soldier out of its hero\'s army at any order of its own (Imperivm.exe 0050db00)' },
	'unit_enter.vs': { engine: 'kUnitGiveCommand', why: 'the same' },
	'druid_heal.vs': { why: `stamina: ${NEW}` },
	'druid_hide_unit.vs': { why: `stamina: ${NEW}` },
	'druid_learn.vs': { why: `stamina, and hidden druids that show themselves: ${NEW}` },
	'druid_mist.vs': { why: `stamina, and the druid that dies of it: ${NEW}` },
	'druid_ondie.vs': { why: `stamina: ${NEW}` },
	'enchantress_coverofmercy.vs': { why: `stamina: ${NEW}` },
	'enchantress_idle.vs': { why: `stamina: ${NEW}` },
	'enchantress_stand_position.vs': { why: `stamina: ${NEW}` },
	'enchantress_teach.vs': { why: `stamina: ${NEW}` },
	'shaman_curse.vs': { why: `stamina: ${NEW}` },
	'shaman_idle.vs': { why: `stamina: ${NEW}` },
	'shaman_ondie.vs': { why: `stamina: ${NEW}` },
	'shaman_stand_position.vs': { why: `stamina: ${NEW}` },
	'group_detach.vs': { why: ORDER },
	'hero_capture.vs': { why: `loyalty after a capture: ${NEW}` },
	'unit_capture.vs': { why: `loyalty after a capture: ${NEW}; ${ORDER}` },
	'hero_idle.vs': { why: ORDER },
	'hero_leave_army.vs': { why: ORDER },
	'hero_moveinfight.vs': { why: ORDER },
	'hero_stand_ground.vs': { why: ORDER },
	'peaceful_move.vs': { why: ORDER },
	'peasant_enter.vs': { why: ORDER },
	'tavern_expedition.vs': { why: ORDER },
	'unit_advance.vs': { why: ORDER },
	'unit_advance_enter.vs': { why: ORDER },
	'unit_ai_killall.vs': { why: ORDER },
	'unit_attach.vs': { why: ORDER },
	'unit_move.vs': { why: ORDER },
	'wagon_move.vs': { why: ORDER },
	'village_behavior_supply.vs': { why: ORDER },
	'itavern_calltoarms.vs': { why: `its price in food: ${NEW}` },
	'onfinish_research.vs': { why: `more researches: ${NEW}` },
	'settlement_behavior_ambient.vs': { why: `more settlements that eat: ${NEW}` },
	'stonehenge_starvation.vs': { why: `the food of the villages: ${NEW}` },
	'ttent_behavior.vs': { why: `the tent's food and its bands: ${NEW}` },
	'unit_on_kill.vs': { why: `specials: ${NEW}` },
};

// The same for pictures: older class (lower case) -> why it is not drawn as it was.
const PICTURES = {
	'catapult_placing': { engine: 'kPlacementGhostChosen', why: 'Great Battles of Rome chooses the outline of a siege engine by its people; in Imperivm I\'s campaign the mod\'s DLL chooses' },
	'basetavern': { why: 'only the parent of the taverns: no map has one' },
};

function effects(text) {
	const code = text.replace(/\/\*[\s\S]*?\*\//g, '').replace(/\/\/.*$/gm, '').replace(/"[^"\n]*"/g, '""');
	return new Set([...code.matchAll(/\b([A-Z]\w*)\b/g)].map((m) => m[1]).filter((n) => EFFECT.test(n)));
}

const prop = (texts, name) => {
	for (const t of texts) {
		// Of a property written twice in a file, the last.
		const all = [...live(t).matchAll(new RegExp(`<properties\\b[^>]*?\\s${name}\\s*=\\s*"([^"]*)"`, 'gi'))];
		if (all.length) return all[all.length - 1][1];
	}
	return null;
};

// plan: planI1Classes'; files: the files of the campaign's data mod (Map path -> Buffer); literals: older class -> the class that
// stands for it. Returns {errors, lines}.
function checkClasses({ gbr, src, plan, files, literals }) {
	// The families only group others: no map or building has one.
	const defs = plan.defs.filter((d) => !d.family);
	const errors = [];
	const lines = [];
	const byPath = new Map([...files].map(([p, buf]) => [lower(p), buf]));
	const read = (p) => {
		const buf = byPath.get(lower(p).replace(/\\/g, '/')) || gbr.readData(p);
		return buf ? buf.toString('latin1') : null;
	};
	const readOld = (p) => {
		const buf = src.read(p);
		return buf ? buf.toString('latin1') : null;
	};
	const [oldIndex, index] = [classIndex(src), classIndex(gbr)];
	const textsOf = (id) => ancestry(index, id).map((c) => read(c.file) || '');
	const oldTextsOf = (id) => ancestry(oldIndex, id).map((c) => src.readClass(c).toString('latin1'));

	const art = artCatalog((p) => byPath.get(lower(p).replace(/\\/g, '/')) || gbr.art.read(p));
	const own = new Set([...plan.defs, ...plan.rocks].map((d) => d.id));
	const pictured = [...new Set(gbr.classes.values())].filter((c) => c.entity && !own.has(c.id));
	// The older classes that Great Battles of Rome has too keep their name.
	const pairs = [...new Set(src.classes.values())].map((c) => [c.id, literals[c.id] || c.id]).filter(([, to]) => index.has(lower(to)));
	const redrawn = [];
	for (const [from, to] of new Map([...pairs, ...defs.map((d) => [d.i1, d.id])])) {
		const [o, c] = [oldIndex.get(lower(from)), index.get(lower(to))];
		const was = o && src.art(o.entity);
		if (!was || !was.total || !c) continue;
		const text = read(c.file) || '';
		const entity = (/<class\b[^>]*\sentity\s*=\s*"([^"]*)"/.exec(live(text)) || [])[1] || c.entity;
		const is = art(entity);
		if (rock(was) && rock(is) && !/unit|hero|building|gate/i.test(o.cpp || '') && !placed(was, is)) errors.push(`rock: ${to} is not where ${from} was, or has another footprint`);
		if ((likeness(was, is) || 0) >= SAME) continue;
		// Alike both ways: one frame of an animation has the size of a rock's by chance.
		const other = pictured.find((x) => (likeness(was, gbr.art(x.entity)) || 0) >= SAME && likeness(gbr.art(x.entity), was) >= SAME);
		const known = other && PICTURES[lower(from)];
		if (known) lines.push(`picture: ${from}: ${known.why}`);
		else if (other) errors.push(`picture: ${from} is drawn as ${entity}, and its own picture is that of ${other.id} (${other.entity})`);
		else redrawn.push(`${from} -> ${to}`);
	}
	lines.push(`pictures: ${redrawn.length} classes without their own in Great Battles of Rome: ${redrawn.join(', ')}`);

	const cmds = [...files].filter(([p]) => /^data\/commands\/.*\.xml$/i.test(p)).map(([, buf]) => buf.toString('latin1'));
	const gbrCmds = gbr.dataNames(/^DATA[\\/]COMMANDS[\\/].*\.XML$/i).map((n) => gbr.readData(n).toString('latin1'));
	const [methods, oldMethods] = [commandMethods([...cmds, ...gbrCmds]), commandMethods([src.commands])];
	const targets = defs.map((d) => ({ name: d.i1, was: kindsOf(oldIndex, d.i1), is: kindsOf(index, d.id) }));
	targets.push({ name: 'the ground', was: [], is: [] });
	let clicks = 0;
	for (const d of defs) {
		const [texts, oldTexts] = [textsOf(d.id), oldTextsOf(d.i1)];
		for (const name of LIFE_PROPS) {
			const [was, is] = [prop(oldTexts, name), prop(texts, name)];
			if (was !== null && was !== is) errors.push(`property: ${d.id} has ${name} ${is}, and ${d.i1} ${was}`);
		}
		if (index.get(lower(d.id)).cpp === 'CVXCatapult') {
			const theirs = pictured.find((c) => c.cpp === 'CVXCatapult' && lower(c.entity) === lower(index.get(lower(d.id)).entity));
			for (const name of ['projectile_class', 'shot_tan', 'shot_height']) if (theirs && prop(texts, name) !== prop(textsOf(theirs.id), name)) errors.push(`siege engine: ${d.id} has not the ${name} of ${theirs.id}`);
		}
		const [levels, oldLevels] = [texts.map(clickRules), oldTexts.map(clickRules)];
		const [state, oldState] = [commandState(texts, methods, read), commandState(oldTexts, oldMethods, readOld)];
		const wrong = new Map();
		for (const t of targets) {
			for (const ctrl of [false, true]) {
				clicks++;
				const was = clickOrder(oldLevels, t.was, ctrl, oldState).join(' > ') || 'nothing';
				const is = clickOrder(levels, t.is, ctrl, state).join(' > ') || 'nothing';
				if (was === is) continue;
				const key = `${ctrl ? 'ctrl + ' : ''}right click: ${was} in the older game, ${is} here`;
				wrong.set(key, [...(wrong.get(key) || []), t.name]);
			}
		}
		for (const [what, on] of wrong) errors.push(`${d.id}: ${what}, on ${on.slice(0, 6).join(', ')}${on.length > 6 ? ` and ${on.length - 6} more` : ''}`);
	}
	lines.push(`right clicks: ${clicks} compared (${defs.length} classes on ${targets.length} targets, with and without ctrl)`);

	const reviewed = [];
	for (const p of files.keys()) {
		const name = (/^data\/mod\/[^/]+\/([^/]+\.vs)$/i.exec(p) || [])[1];
		const theirs = name && gbr.readData(`data/subai/${name}`);
		if (!theirs) continue;
		const own = effects(files.get(p).toString('latin1'));
		const more = [...effects(theirs.toString('latin1'))].filter((n) => !own.has(n));
		if (!more.length) continue;
		const known = EFFECTS[lower(name)];
		if (known) reviewed.push(`${name} (${more.join(', ')}): ${known.why}${known.engine ? '; the mod\'s DLL does it' : ''}`);
		else errors.push(`engine effects: Great Battles of Rome's ${name} has ${more.join(', ')}, which the older one lacks: look whether the older engine did it by itself (EFFECTS in lib/classcheck.js)`);
	}
	lines.push(...reviewed.map((r) => `engine effects: ${r}`));
	return { errors, lines };
}

module.exports = { checkClasses, effects, EFFECTS, PICTURES };
