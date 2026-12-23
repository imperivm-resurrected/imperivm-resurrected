// What a right click does. A class gives commands for a kind of target (<defaultcmd target="Hero"><cmd name="attach"/>) or for
// anywhere (target=""), and the three games look for them the same way (Imperivm.exe 00552e50, gbr.exe
// CCmdRegistry::FindDefaultCommand 004ed310): class by class from the clicked unit's own to its oldest ancestor, and in each one
// first the kinds the target is of, from its own class up, and then "anywhere". The first command whose method exists and whose
// verify script accepts it runs. A class with <nodefcmdinherit/> is the last one looked at. So a nearer class's rule for units
// wins over an older one's for heroes, and "anywhere" with a plain move ends the search.
'use strict';

const lower = (s) => s.toLowerCase();
const live = (text) => text.replace(/<!--[\s\S]*?-->/g, '');
const attr = (tag, name) => {
	const m = new RegExp(`\\s${name}\\s*=\\s*"([^"]*)"`, 'i').exec(tag);
	return m ? m[1] : null;
};

// The rules of a class file: {rules: [{target, ctrl, cmd}] in its order, alone: whether it has <nodefcmdinherit/>}.
function clickRules(text) {
	const rules = [];
	for (const m of live(text).matchAll(/<defaultcmd\b([^>]*)>([\s\S]*?)<\/defaultcmd>/gi)) {
		for (const c of m[2].matchAll(/<cmd\b[^>]*>/gi)) rules.push({ target: attr(m[1], 'target') || '', ctrl: Number(attr(c[0], 'ctrl') || 0) !== 0, cmd: attr(c[0], 'name') });
	}
	return { rules, alone: /<nodefcmdinherit\b/i.test(live(text)) };
}

// The method each command of some command files runs: Map lower name -> lower method.
function commandMethods(texts) {
	const out = new Map();
	for (const t of texts) {
		for (const m of live(t).matchAll(/<cmd\b([^>]*)>/gi)) {
			const name = attr(m[1], 'name');
			if (name && !out.has(lower(name))) out.set(lower(name), lower(attr(m[1], 'method') || name));
		}
	}
	return out;
}

// Whether a class can run a command on an object ("object"), at a point ("point") or as it is ("none"): "never" (it has no such
// method), "always" (it has it and no verify script) or "maybe". texts: the class's file and its ancestors'; read(path): a script's text.
function commandState(texts, methods, read) {
	const byName = new Map();
	texts.forEach((text, k) => {
		for (const m of live(text).matchAll(/<method\b[^>]*>/gi)) {
			const vs = attr(m[0], 'vs');
			const sig = lower(attr(m[0], 'sig') || '');
			const params = /^\s*\/\/([^\r\n]*)/.exec((vs && read(vs)) || '');
			if (!params) continue;
			const target = params[1].split(',').slice(2).map((p) => p.trim().split(/\s+/)[0]);
			const kind = !target.length ? 'none' : lower(target[0]) === 'point' ? 'point' : 'object';
			const key = `${sig}|${kind}`;
			if (!byName.has(key)) byName.set(key, { level: k, state: attr(m[0], 'verify') ? 'maybe' : 'always' });
		}
	});
	return (cmd, kind) => {
		const m = byName.get(`${methods.get(lower(cmd)) || lower(cmd)}|${kind}`);
		return m ? m.state : 'never';
	};
}

// The commands a click tries, in order, on a target of the kinds `kinds` (sets of lower-case names, its own class first; none for a
// click on the ground): names, the ones given at a point or with no target with "@" before. levels: clickRules of the clicked unit's
// class and its ancestors. With `whole`, a command on the target that nothing can refuse does not end the list.
function clickOrder(levels, kinds, ctrl, state, whole = false) {
	const out = [];
	for (const { rules, alone } of levels) {
		const here = rules.filter((r) => r.ctrl === ctrl);
		for (const names of kinds) {
			for (const r of here) {
				if (!r.target || !names.has(lower(r.target)) || state(r.cmd, 'object') === 'never') continue;
				if (!out.includes(r.cmd)) out.push(r.cmd);
				if (!whole && state(r.cmd, 'object') === 'always') return out;
			}
		}
		for (const kind of ['point', 'none']) {
			for (const r of here) {
				if (r.target || state(r.cmd, kind) === 'never') continue;
				if (!out.includes(`@${r.cmd}`)) out.push(`@${r.cmd}`);
				if (state(r.cmd, kind) === 'always') return out;
			}
		}
		if (alone) break;
	}
	return out;
}

// The rules of a class and its ancestors as those of one class with <nodefcmdinherit/>, which does the same: a rule for each kind of
// target any of them names, with every command a click on it would try. kindsOf(name): the kinds of a class (clickOrder).
function flatRules(texts, kindsOf, state) {
	const levels = texts.map(clickRules);
	const targets = new Map();
	for (const { rules, alone } of levels) {
		for (const r of rules) if (r.target && !targets.has(lower(r.target))) targets.set(lower(r.target), r.target);
		if (alone) break;
	}
	const line = (cmd, ctrl) => `\t\t<cmd name="${cmd}"${ctrl ? ' ctrl="1"' : ''}/>`;
	const out = [];
	for (const name of [...targets.values(), '']) {
		const cmds = [false, true].flatMap((ctrl) => {
			const order = clickOrder(levels, name ? kindsOf(name) : [], ctrl, state, true);
			return name ? order.filter((c) => c[0] !== '@').map((c) => line(c, ctrl)) : order.map((c) => line(c.slice(1), ctrl));
		});
		if (cmds.length) out.push([`<defaultcmd target="${name}">`, ...new Set(cmds), '\t</defaultcmd>'].join('\n'));
	}
	return [...out, '<nodefcmdinherit/>'];
}

module.exports = { clickOrder, clickRules, commandMethods, commandState, flatRules };
