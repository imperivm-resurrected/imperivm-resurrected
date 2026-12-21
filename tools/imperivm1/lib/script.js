// Rewrites the game's scripts (.vs) from Imperivm I to Great Battles of Rome, and lists what they call.
//
// The scanner knows the script language only as far as the rewrites need it: comments, string literals, identifiers and
// the characters around them. Everything else passes through unchanged.
'use strict';

// Splits a script into tokens: {type: 'comment' | 'string' | 'ident' | 'space' | 'other', text}.
function tokenize(src) {
	const out = [];
	let i = 0;
	const push = (type, from) => out.push({ type, text: src.slice(from, i) });
	while (i < src.length) {
		const c = src[i];
		const from = i;
		if (c === '/' && src[i + 1] === '/') {
			while (i < src.length && src[i] !== '\n') i++;
			push('comment', from);
		} else if (c === '/' && src[i + 1] === '*') {
			const end = src.indexOf('*/', i + 2);
			i = end < 0 ? src.length : end + 2;
			push('comment', from);
		} else if (c === '"' || c === "'") {
			i++;
			while (i < src.length && src[i] !== c && src[i] !== '\n') i += src[i] === '\\' ? 2 : 1;
			i = Math.min(i + 1, src.length);
			push('string', from);
		} else if (/[A-Za-z_]/.test(c)) {
			while (i < src.length && /[A-Za-z0-9_]/.test(src[i])) i++;
			push('ident', from);
		} else if (/\s/.test(c)) {
			while (i < src.length && /\s/.test(src[i])) i++;
			push('space', from);
		} else {
			i++;
			push('other', from);
		}
	}
	return out;
}

const join = (tokens) => tokens.map((t) => t.text).join('');

// Index of the next token that is not space or comment, from `i` on.
function nextCode(tokens, i) {
	while (i < tokens.length && (tokens[i].type === 'space' || tokens[i].type === 'comment')) i++;
	return i;
}

function prevCode(tokens, i) {
	while (i >= 0 && (tokens[i].type === 'space' || tokens[i].type === 'comment')) i--;
	return i;
}

// Index of the ')' that closes the '(' at `open`, or -1.
function closingParen(tokens, open) {
	let depth = 0;
	for (let i = open; i < tokens.length; i++) {
		if (tokens[i].type !== 'other') continue;
		if (tokens[i].text === '(') depth++;
		else if (tokens[i].text === ')' && --depth === 0) return i;
	}
	return -1;
}

// Calls in the script: [{name, method: bool}] for every identifier followed by '(' or, for methods, after a '.'.
function listCalls(src) {
	const tokens = tokenize(src);
	const calls = [];
	for (let i = 0; i < tokens.length; i++) {
		if (tokens[i].type !== 'ident') continue;
		const p = prevCode(tokens, i - 1);
		const n = nextCode(tokens, i + 1);
		const method = p >= 0 && tokens[p].text === '.';
		const call = n < tokens.length && tokens[n].text === '(';
		if (method || call) calls.push({ name: tokens[i].text, method });
	}
	return calls;
}

// Renames free functions (not methods): {OldName: 'NewName'}.
function renameFunctions(src, renames) {
	const tokens = tokenize(src);
	let count = 0;
	for (let i = 0; i < tokens.length; i++) {
		const t = tokens[i];
		if (t.type !== 'ident' || !Object.prototype.hasOwnProperty.call(renames, t.text)) continue;
		const p = prevCode(tokens, i - 1);
		const n = nextCode(tokens, i + 1);
		if (p >= 0 && tokens[p].text === '.') continue;
		if (n >= tokens.length || tokens[n].text !== '(') continue;
		t.text = renames[t.text];
		count++;
	}
	return { src: join(tokens), count };
}

// Replaces string literals that are exactly a name in `map` ({"OldClass": "NewClass"}), keeping the quote style.
// Calls whose first argument is the name of a named object or of a conversation actor, never a class: "Larax" there is
// the hero the map names Larax, whatever class the campaign gives him (GetNamedObj("Larax"), Conv.SetActor("Larax", u)).
const NAME_ARGUMENT_CALLS = new Set(['GetNamedObj', 'SetActor']);

function replaceStringLiterals(src, map) {
	const tokens = tokenize(src);
	const hits = {};
	for (let i = 0; i < tokens.length; i++) {
		const t = tokens[i];
		if (t.type !== 'string' || t.text.length < 2) continue;
		const open = prevCode(tokens, i - 1);
		const fn = open >= 0 && tokens[open].text === '(' ? prevCode(tokens, open - 1) : -1;
		if (fn >= 0 && NAME_ARGUMENT_CALLS.has(tokens[fn].text)) continue;
		const q = t.text[0];
		const body = t.text.slice(1, -1);
		if (t.text[t.text.length - 1] !== q || !Object.prototype.hasOwnProperty.call(map, body)) continue;
		t.text = q + map[body] + q;
		hits[body] = (hits[body] || 0) + 1;
	}
	return { src: join(tokens), hits };
}

const REDUCE_VARS = 'ObjList i1rg_list;\nint i1rg_i, i1rg_n;\n';

// A free call `name(...)` at token i: {open, close, args: [text of each top-level argument]}, or null.
function freeCall(tokens, i, names) {
	if (tokens[i].type !== 'ident' || !names.includes(tokens[i].text)) return null;
	const p = prevCode(tokens, i - 1);
	if (p >= 0 && tokens[p].text === '.') return null;
	const open = nextCode(tokens, i + 1);
	if (open >= tokens.length || tokens[open].text !== '(') return null;
	const close = closingParen(tokens, open);
	if (close < 0) return null;
	const args = [];
	let depth = 0;
	let from = open + 1;
	for (let k = open + 1; k < close; k++) {
		const t = tokens[k].text;
		if (tokens[k].type !== 'other') continue;
		if (t === '(') depth++;
		else if (t === ')') depth--;
		else if (t === ',' && depth === 0) {
			args.push(join(tokens.slice(from, k)).trim());
			from = k + 1;
		}
	}
	args.push(join(tokens.slice(from, close)).trim());
	return { open, close, args };
}

// ReduceGroup(group) of Imperivm I and II erases part of the group's members: two thirds on easy, one third on normal and
// none on hard. Both games (Imperivm.exe 004CB1A0, Imperivm II.exe 004CC800) take the group's whole QueryList (virtual slot
// +0x20 returns this+0x1a: Imperivm.exe 004C4B60, Imperivm II.exe 00485090), n = count * (2 - difficulty) / 3, and erase the
// first n that are units and not heroes. Great Battles of Rome has no ReduceGroup; its Group() holds the same members.
function expandReduceGroup(src) {
	const tokens = tokenize(src);
	const reduces = [];
	for (let i = 0; i < tokens.length; i++) {
		const r = freeCall(tokens, i, ['ReduceGroup']);
		if (!r) continue;
		const semi = nextCode(tokens, r.close + 1);
		if (semi < tokens.length && tokens[semi].text === ';') reduces.push({ i, semi, arg: r.args[0] });
	}
	if (!reduces.length) return { src, count: 0 };
	// From the end, so that the indexes before each change stay valid.
	for (const r of [...reduces].reverse()) {
		const code =
			'{ i1rg_list = Group(' + r.arg + ').GetObjList(); ' +
			'i1rg_n = (i1rg_list.count * (2 - GetDifficulty())) / 3; ' +
			'for (i1rg_i = 0; i1rg_i < i1rg_list.count && i1rg_n > 0; i1rg_i += 1) { ' +
			'if (i1rg_list[i1rg_i].AsUnit().IsValid() && !i1rg_list[i1rg_i].AsHero().IsValid()) ' +
			'{ i1rg_list[i1rg_i].Erase(); i1rg_n = i1rg_n - 1; } } }';
		tokens.splice(r.i, r.semi - r.i + 1, { type: 'other', text: code });
	}
	return { src: insertDeclarations(join(tokens), REDUCE_VARS), count: reduces.length };
}

// Declarations go after the leading comment lines (the signature), before the script's own declarations.
function insertDeclarations(src, decl) {
	const eol = src.includes('\r\n') ? '\r\n' : '\n';
	const lines = src.split(/\r?\n/);
	let at = 0;
	while (at < lines.length && /^\s*\/\//.test(lines[at])) at++;
	lines.splice(at, 0, ...decl.trimEnd().split('\n'));
	return lines.join(eol);
}

// Index of the first token of the receiver of the method whose '.' is at `dot`: identifiers, dots and balanced (...) groups.
function receiverStart(tokens, dot) {
	let start = dot;
	let j = prevCode(tokens, dot - 1);
	while (j >= 0) {
		const t = tokens[j];
		if (t.type === 'ident') {
			start = j;
			const before = prevCode(tokens, j - 1);
			if (before >= 0 && tokens[before].text === '.') {
				j = prevCode(tokens, before - 1);
				continue;
			}
			break;
		}
		if (t.text === ')') {
			let depth = 0;
			let k = j;
			for (; k >= 0; k--) {
				if (tokens[k].text === ')') depth++;
				else if (tokens[k].text === '(' && --depth === 0) break;
			}
			if (k < 0) break;
			j = prevCode(tokens, k - 1);
			continue;
		}
		break;
	}
	return start;
}

// Finds `<receiver>.<method>(...)` calls: [{start, dot, open, close}] from the last to the first, so they can be replaced.
function methodCalls(tokens, method) {
	const out = [];
	for (let i = 0; i < tokens.length; i++) {
		if (tokens[i].type !== 'ident' || tokens[i].text !== method) continue;
		const dot = prevCode(tokens, i - 1);
		const open = nextCode(tokens, i + 1);
		if (dot < 0 || tokens[dot].text !== '.' || open >= tokens.length || tokens[open].text !== '(') continue;
		const close = closingParen(tokens, open);
		if (close < 0) continue;
		out.push({ start: receiverStart(tokens, dot), dot, open, close });
	}
	return out.reverse();
}

const ritualKey = (receiver) => '/I1Ritual/' + /^[A-Za-z_]\w*/.exec(receiver)[0];

// Stonehenge rituals of Imperivm I that Great Battles of Rome's Stonehenge cannot cast: {command: duration in ms}.
// Building.ExecCmd("<ritual>", ...) becomes a note of when the ritual would end, and Building.IsSpellCasted() a check of
// that time; for the other rituals IsSpellCasted() becomes a check of the building's command, since in Great Battles of
// Rome the ritual's method runs as the building's command until it ends (the game's own verifiers test it like this).
function rewriteRituals(src, timedRituals) {
	let tokens = tokenize(src);
	const timed = new Set();
	let rituals = 0;
	for (const c of methodCalls(tokens, 'ExecCmd')) {
		const first = nextCode(tokens, c.open + 1);
		if (tokens[first].type !== 'string') continue;
		const cmd = tokens[first].text.slice(1, -1);
		if (!Object.prototype.hasOwnProperty.call(timedRituals, cmd)) continue;
		const receiver = join(tokens.slice(c.start, c.dot)).trim();
		const key = ritualKey(receiver);
		timed.add(key);
		const original = join(tokens.slice(c.start, c.close + 1)).replace(/\*\//g, '* /');
		tokens.splice(c.start, c.close - c.start + 1, { type: 'other', text: `EnvWriteInt("${key}", GetTime() + ${timedRituals[cmd]}) /* was ${original} */` });
		rituals++;
	}
	tokens = tokenize(join(tokens));
	let checks = 0;
	for (const c of methodCalls(tokens, 'IsSpellCasted')) {
		if (c.close !== nextCode(tokens, c.open + 1)) continue;
		const receiver = join(tokens.slice(c.start, c.dot)).trim();
		const key = ritualKey(receiver);
		const text = timed.has(key) ? `(GetTime() < EnvReadInt("${key}"))` : `(${receiver}.command != "idle")`;
		tokens.splice(c.start, c.close - c.start + 1, { type: 'other', text });
		checks++;
	}
	return { src: join(tokens), rituals, checks };
}

// Druid commands of Imperivm I that Great Battles of Rome's Gaul druid does not have (there every druid could; here only
// the Briton druid hides and only priests cast mist). A druid told to do them would do nothing, and a script waiting for
// the result would wait forever, so each call becomes what the command ends up doing:
//   X.SetCommand("hide", target)  ->  target.SetVisible(false)
//   X.SetCommand("mist", point)   ->  Place("Mist", point, X.player).SetStamina(10)   (as the priests' mist does)
// `decide(receiver, command)` says whether the receiver cannot do the command (only then the call is rewritten).
function rewriteDruidCommands(src, decide) {
	const tokens = tokenize(src);
	const namedObjs = new Set();
	for (const m of src.matchAll(/\bNamedObj\b([^;]*);/g)) for (const n of m[1].split(',')) namedObjs.add(n.trim());
	const counts = { hide: 0, mist: 0 };
	const skipped = [];
	for (const c of methodCalls(tokens, 'SetCommand')) {
		const first = nextCode(tokens, c.open + 1);
		const cmd = tokens[first].type === 'string' ? tokens[first].text.slice(1, -1) : '';
		if (cmd !== 'hide' && cmd !== 'mist') continue;
		const comma = nextCode(tokens, first + 1);
		if (tokens[comma].text !== ',') continue;
		const arg = join(tokens.slice(comma + 1, c.close)).trim();
		const receiver = join(tokens.slice(c.start, c.dot)).trim();
		if (!decide(receiver, cmd)) continue;
		const semi = nextCode(tokens, c.close + 1);
		const original = join(tokens.slice(c.start, c.close + 1));
		const statement = semi < tokens.length && tokens[semi].text === ';';
		let text = null;
		if (cmd === 'hide' && statement && /^[A-Za-z_][\w.()]*$/.test(arg)) text = `${arg}.SetVisible(false)`;
		if (cmd === 'mist' && statement) {
			let obj = null;
			if (/\.obj$/.test(receiver)) obj = receiver;
			else if (/^GetNamedObj\s*\(/.test(receiver) || namedObjs.has(receiver)) obj = receiver + '.obj';
			if (obj) text = `Place("Mist", ${arg}, ${obj}.player).SetStamina(10)`;
		}
		if (!text) {
			skipped.push(original);
			continue;
		}
		tokens.splice(c.start, c.close - c.start + 1, { type: 'other', text: `${text} /* was ${original.replace(/\*\//g, '* /')} */` });
		counts[cmd]++;
	}
	return { src: join(tokens), counts, skipped };
}

// Conversation.Run() statements wait until no other conversation is running and mark one as running while they play.
// The sequences of a map run together; Imperivm I plays their conversations one after another, while in Great Battles
// of Rome a conversation started by one sequence cuts the one another sequence is playing (in Kormaris, seq15 starts
// its opening conversation 3.5 s into seq0's goddess). The wait gives up after 60 s, so a conversation that never
// clears the mark cannot block the others for good.
const QUEUE_KEY = '/I1/ConversationBusy';
const QUEUE_VARS = 'int i1cv_w;\n';
function queueConversations(src) {
	const conversations = new Set();
	for (const m of src.matchAll(/\bConversation\b([^;(]*);/g)) for (const n of m[1].split(',')) if (n.trim()) conversations.add(n.trim());
	if (!conversations.size) return { src, count: 0 };
	const tokens = tokenize(src);
	let count = 0;
	for (const c of methodCalls(tokens, 'Run')) {
		const receiver = join(tokens.slice(c.start, c.dot)).trim();
		const semi = nextCode(tokens, c.close + 1);
		if (!conversations.has(receiver) || c.close !== nextCode(tokens, c.open + 1) || semi >= tokens.length || tokens[semi].text !== ';') continue;
		const code =
			`{ i1cv_w = 0; while (EnvReadInt("${QUEUE_KEY}") == 1 && i1cv_w < 600) { Sleep(100); i1cv_w += 1; } ` +
			`EnvWriteInt("${QUEUE_KEY}", 1); ${receiver}.Run(); EnvWriteInt("${QUEUE_KEY}", 0); }`;
		tokens.splice(c.start, semi - c.start + 1, { type: 'other', text: code });
		count++;
	}
	if (!count) return { src, count };
	return { src: insertDeclarations(join(tokens), QUEUE_VARS), count };
}

// SpawnGroupInHolder("group", ...); statements -> { SpawnGroupInHolder("group", ...); Group("group").SetPlayer(owner); }
// The new units change player before the script yields, so no other script (the outpost's guard) sees them in between.
function ownHolderSpawns(src, group, owner) {
	const tokens = tokenize(src);
	let count = 0;
	for (let i = tokens.length - 1; i >= 0; i--) {
		if (tokens[i].type !== 'ident' || tokens[i].text !== 'SpawnGroupInHolder') continue;
		const p = prevCode(tokens, i - 1);
		if (p >= 0 && tokens[p].text === '.') continue;
		const open = nextCode(tokens, i + 1);
		if (open >= tokens.length || tokens[open].text !== '(') continue;
		const first = nextCode(tokens, open + 1);
		if (tokens[first].type !== 'string' || tokens[first].text.slice(1, -1) !== group) continue;
		const close = closingParen(tokens, open);
		const semi = nextCode(tokens, close + 1);
		if (close < 0 || semi >= tokens.length || tokens[semi].text !== ';') continue;
		const call = join(tokens.slice(i, semi + 1));
		tokens.splice(i, semi - i + 1, { type: 'other', text: `{ ${call} Group("${group}").SetPlayer(${owner}); }` });
		count++;
	}
	return { src: join(tokens), count };
}

// Types of the variables a script declares ("point p, q;" -> p: point), from declarations at the start of a statement.
const DECLARED_TYPES = /^(point|Obj|Unit|NamedObj|Query|ObjList|Building|Hero|Settlement|int|str|bool|float|Conversation|rect|Gate|Druid)$/;
function declaredTypes(src) {
	const types = new Map();
	const tokens = tokenize(src).filter((t) => t.type !== 'space' && t.type !== 'comment');
	for (let i = 0; i < tokens.length; i++) {
		const t = tokens[i];
		if (t.type !== 'ident' || !DECLARED_TYPES.test(t.text)) continue;
		const before = tokens[i - 1];
		if (before && ![';', '{', '}'].includes(before.text)) continue;
		for (let j = i + 1; j + 1 < tokens.length && tokens[j].text !== ';'; j++) {
			if (tokens[j].type === 'ident' && [',', ';', '='].includes(tokens[j + 1].text)) types.set(tokens[j].text, t.text);
			if (tokens[j].text === '(' || tokens[j].text === '=') break;
		}
	}
	return types;
}

const OBJECT_TYPES = new Set(['Obj', 'Unit', 'NamedObj', 'Query', 'ObjList', 'Building', 'Hero', 'Settlement', 'Gate', 'Druid']);

// Whether the target of a command (the text of the argument) is a point, an object, or cannot be told:
// 'point' | 'object' | 'unknown'. `types`: declaredTypes of the script.
function targetKind(arg, types) {
	const s = arg.replace(/\s+/g, '');
	if (/(^|[^\w])(AreaCenter|Point|GetRandomPointInArea)\(/.test(s)) return 'point';
	if (/\.(pos|posRH)\)*$/.test(s)) return 'point';
	if (/^GetNamedObj\(/.test(s) || /\.(obj|AsUnit\(\)|AsBuilding\(\)|AsHero\(\))\)*$/.test(s)) return 'object';
	let m;
	if ((m = /^\(*([A-Za-z_]\w*)\)*$/.exec(s))) {
		const type = types.get(m[1]);
		if (type === 'point') return 'point';
		if (type && OBJECT_TYPES.has(type)) return 'object';
		// Not declared: a named object or group of the map.
		if (!type) return 'object';
		return 'unknown';
	}
	if ((m = /^([A-Za-z_]\w*)\[[^\]]*\]$/.exec(s))) {
		const type = types.get(m[1]);
		if (!type || type === 'ObjList' || type === 'Query') return 'object';
	}
	// Sums and differences of points (pt + offset) when one side is a point variable.
	if (/[+-]/.test(s) && s.split(/[+-]/).some((x) => types.get(x.replace(/[()]/g, '')) === 'point')) return 'point';
	return 'unknown';
}

// "attack" given a point: Imperivm I's units walk to it and fight what they meet; Great Battles of Rome's attack method
// takes an object only, so with a point they stand still. Those commands become "advance", which walks to the point
// fighting on the way. SetCommand/SetCommandOffset("attack", x) and AddCommand/AddCommandOffset(b, "attack", x).
// Returns {src, advanced, kept, unknown: [call text]}.
function attackPointsToAdvance(src) {
	const types = declaredTypes(src);
	const tokens = tokenize(src);
	let advanced = 0;
	let kept = 0;
	const unknown = [];
	for (const method of ['SetCommand', 'SetCommandOffset', 'AddCommand', 'AddCommandOffset']) {
		for (const c of methodCalls(tokens, method)) {
			let at = nextCode(tokens, c.open + 1);
			if (/^Add/.test(method)) {
				// Skip the first argument (the bool).
				let depth = 0;
				for (; at < c.close; at++) {
					const x = tokens[at].text;
					if (x === '(') depth++;
					else if (x === ')') depth--;
					else if (x === ',' && depth === 0) break;
				}
				at = nextCode(tokens, at + 1);
			}
			if (at >= c.close || tokens[at].type !== 'string' || tokens[at].text.slice(1, -1) !== 'attack') continue;
			const comma = nextCode(tokens, at + 1);
			if (tokens[comma].text !== ',') continue;
			const arg = join(tokens.slice(comma + 1, c.close)).trim();
			const kind = /Offset$/.test(method) ? 'point' : targetKind(arg, types);
			if (kind === 'point') {
				tokens[at] = { type: 'string', text: tokens[at].text[0] + 'advance' + tokens[at].text[0] };
				advanced++;
			} else if (kind === 'object') kept++;
			else unknown.push(join(tokens.slice(c.start, c.close + 1)).trim());
		}
	}
	return { src: join(tokens), advanced, kept, unknown };
}

// Top-level arguments of the call whose '(' is at `open` and ')' at `close`: [text].
// "attach" to a hero: Imperivm I's wagons and caravan mules join the hero's army and follow him. Great Battles of Rome's
// unit_attach.vs returns at once for a Wagon (`if (.IsHeirOf("Wagon") ...) return;`), so they stand still; its wagons
// follow a unit with their own "follow" command (wagon_follow.vs). Each R.SetCommand("attach", H) / R.AddCommand(b,
// "attach", H) statement sends "follow" to the wagons among R and "attach" to the rest. A wagon already following is left
// alone, since Imperivm I's scripts repeat the attach while the hero's army does not hold the wagon (in Great Battles of
// Rome it never will) and a new "follow" every time would restart its walk.
const WAGON_VARS = 'ObjList i1wa_l;\nint i1wa_i;\n';
function wagonsFollow(src) {
	const types = declaredTypes(src);
	const tokens = tokenize(src);
	let count = 0;
	const skipped = [];
	for (const method of ['SetCommand', 'AddCommand']) {
		for (const c of methodCalls(tokens, method)) {
			const args = argsOf(tokens, c.open, c.close);
			const cmdArg = method === 'AddCommand' ? args[1] : args[0];
			if (!cmdArg || !/^"attach"$/.test(cmdArg.trim())) continue;
			const semi = nextCode(tokens, c.close + 1);
			const original = join(tokens.slice(c.start, c.close + 1)).trim();
			if (semi >= tokens.length || tokens[semi].text !== ';') {
				skipped.push(original);
				continue;
			}
			const receiver = join(tokens.slice(c.start, c.dot)).trim();
			const rest = (method === 'AddCommand' ? args.slice(2) : args.slice(1)).map((a) => a.trim()).join(', ');
			const lead = method === 'AddCommand' ? `${args[0].trim()}, ` : '';
			const call = (o, cmd) => `${o}.${method}(${lead}"${cmd}", ${rest})`;
			const one = (o) => `if (${o}.IsHeirOf("Wagon")) { if (${o}.command != "follow") ${call(o, 'follow')}; } else ${call(o, 'attach')};`;
			const name = /^[A-Za-z_]\w*$/.test(receiver) ? receiver : null;
			const type = name ? types.get(name) : null;
			let list = null;
			if (type === 'ObjList') list = receiver;
			else if (type === 'Query' || (name && !type)) list = `(${receiver}).GetObjList()`;
			let text;
			if (list) {
				const o = 'i1wa_l[i1wa_i].AsUnit()';
				text = `{ i1wa_l = ${list}; for (i1wa_i = 0; i1wa_i < i1wa_l.count; i1wa_i += 1) { ${one(o)} } }`;
			} else if (type === 'NamedObj') text = `{ ${one(`${receiver}.obj.AsUnit()`)} }`;
			else if (/\.obj$/.test(receiver) || /\.AsUnit\(\)$/.test(receiver) || type === 'Obj' || type === 'Unit') {
				const o = /\.AsUnit\(\)$/.test(receiver) || type === 'Unit' ? receiver : `${receiver}.AsUnit()`;
				text = `{ ${one(o)} }`;
			}
			if (!text) {
				skipped.push(original);
				continue;
			}
			tokens.splice(c.start, semi - c.start + 1, { type: 'other', text: `${text} /* was ${original.replace(/\*\//g, '* /')}; */` });
			count++;
		}
	}
	if (!count) return { src, count, skipped };
	return { src: insertDeclarations(join(tokens), WAGON_VARS), count, skipped };
}

function argsOf(tokens, open, close) {
	const args = [];
	let depth = 0;
	let from = open + 1;
	for (let i = open + 1; i < close; i++) {
		const x = tokens[i].text;
		if (x === '(' || x === '[') depth++;
		else if (x === ')' || x === ']') depth--;
		else if (x === ',' && depth === 0) {
			args.push(join(tokens.slice(from, i)).trim());
			from = i + 1;
		}
	}
	args.push(join(tokens.slice(from, close)).trim());
	return args;
}

// WaitEmptyQuery(q, timeout) and WaitQueryCountBetween(q, min, max, timeout) count only the living. In Great Battles of
// Rome a dead unit stays in a group's query until its body is removed, some 20 s later (Kormaris: the two Victims1
// riders die at 11.5 s and WaitEmptyQuery(M1_Q_Victims1) returns at 31.5 s, with the player's input blocked); Imperivm I
// goes on as soon as they die. ObjList::ClearDead does not help: it drops only objects that no longer exist. The call
// becomes a loop that counts the query's objects with IsAlive() every 250 ms (max < 0: no upper bound; timeout < 0:
// no limit, 0: one look). A call that is a statement is replaced; one that is the condition of an if is computed just
// before the if, into i1w_r. Returns {src, count, skipped: [text]} (calls in other places are left as they are).
const LIVING_VARS = 'ObjList i1w_l;\nint i1w_t, i1w_r, i1w_n, i1w_i;\n';
function livingWaits(src) {
	const tokens = tokenize(src);
	let count = 0;
	const skipped = [];
	for (let i = tokens.length - 1; i >= 0; i--) {
		const t = tokens[i];
		if (t.type !== 'ident' || (t.text !== 'WaitEmptyQuery' && t.text !== 'WaitQueryCountBetween')) continue;
		const p = prevCode(tokens, i - 1);
		if (p >= 0 && tokens[p].text === '.') continue;
		const open = nextCode(tokens, i + 1);
		if (open >= tokens.length || tokens[open].text !== '(') continue;
		const close = closingParen(tokens, open);
		if (close < 0) continue;
		const args = argsOf(tokens, open, close);
		let q;
		let min;
		let max;
		let timeout;
		if (t.text === 'WaitEmptyQuery' && args.length === 2) [q, min, max, timeout] = [args[0], '0', '0', args[1]];
		else if (t.text === 'WaitQueryCountBetween' && args.length === 4) [q, min, max, timeout] = args;
		else {
			skipped.push(join(tokens.slice(i, close + 1)));
			continue;
		}
		const loop =
			`{ i1w_t = 0; i1w_r = 0; while (1) { i1w_l = (${q}).GetObjList(); i1w_n = 0; ` +
			`for (i1w_i = 0; i1w_i < i1w_l.count; i1w_i += 1) { if (i1w_l[i1w_i].IsAlive()) i1w_n += 1; } ` +
			`if (i1w_n >= (${min}) && ((${max}) < 0 || i1w_n <= (${max}))) { i1w_r = 1; break; } ` +
			`if ((${timeout}) >= 0 && i1w_t >= (${timeout})) break; Sleep(250); i1w_t += 250; } }`;
		const semi = nextCode(tokens, close + 1);
		const statementStart = p < 0 || [';', '{', '}', ')'].includes(tokens[p].text) || tokens[p].text === 'else';
		if (statementStart && semi < tokens.length && tokens[semi].text === ';') {
			tokens.splice(i, semi - i + 1, { type: 'other', text: loop });
			count++;
			continue;
		}
		// The condition of an if: `if (W(...)` or `if (!W(...)`, the if itself not the body of an else.
		let k = p;
		if (k >= 0 && tokens[k].text === '!') k = prevCode(tokens, k - 1);
		const kw = k >= 0 && tokens[k].text === '(' ? prevCode(tokens, k - 1) : -1;
		const before = kw >= 0 ? prevCode(tokens, kw - 1) : -1;
		// Only an if that starts a statement of its own: after an else or a for/if/while header the loop would become
		// the body instead.
		if (kw >= 0 && tokens[kw].text === 'if' && (before < 0 || [';', '{', '}'].includes(tokens[before].text))) {
			tokens.splice(i, close - i + 1, { type: 'other', text: '(i1w_r == 1)' });
			tokens.splice(kw, 0, { type: 'other', text: loop + ' ' });
			count++;
			continue;
		}
		// The condition of a while with a { } body: while (C) { B }  ->  while (1) { <loop>; if (!(C)) break; B }
		if (kw >= 0 && tokens[kw].text === 'while') {
			const condOpen = nextCode(tokens, kw + 1);
			const condClose = closingParen(tokens, condOpen);
			const body = nextCode(tokens, condClose + 1);
			if (condClose > close && body < tokens.length && tokens[body].text === '{') {
				const cond = join(tokens.slice(condOpen + 1, i)) + '(i1w_r == 1)' + join(tokens.slice(close + 1, condClose));
				tokens.splice(kw, body - kw + 1, { type: 'other', text: `while (1) { ${loop} if (!(${cond.trim()})) break;` });
				count++;
				continue;
			}
		}
		skipped.push(join(tokens.slice(i, close + 1)));
	}
	if (!count) return { src, count, skipped };
	return { src: insertDeclarations(join(tokens), LIVING_VARS), count, skipped };
}

// Inserts `line` before or after the first line that matches `anchor`, with that line's indentation.
function insertAtLine(src, anchor, where, line) {
	const m = anchor.exec(src);
	if (!m) return null;
	const eol = src.includes('\r\n') ? '\r\n' : '\n';
	const start = src.lastIndexOf('\n', m.index + (m[0].match(/^\s*/)[0].length)) + 1;
	const indent = /^[ \t]*/.exec(src.slice(start))[0];
	const endNl = src.indexOf('\n', start);
	const end = endNl < 0 ? src.length : endNl + 1;
	if (where === 'before') return src.slice(0, start) + indent + line + eol + src.slice(start);
	const tail = endNl < 0 ? eol : '';
	return src.slice(0, end) + tail + indent + line + eol + src.slice(end);
}

// Calls of a free function with one argument: `replace(arg)` returns the new argument text, or null to turn the statement
// into a comment.
function rewriteCall(src, name, replace) {
	const tokens = tokenize(src);
	const found = [];
	for (let i = 0; i < tokens.length; i++) {
		if (tokens[i].type !== 'ident' || tokens[i].text !== name) continue;
		const p = prevCode(tokens, i - 1);
		if (p >= 0 && tokens[p].text === '.') continue;
		const open = nextCode(tokens, i + 1);
		if (open >= tokens.length || tokens[open].text !== '(') continue;
		const close = closingParen(tokens, open);
		if (close < 0) continue;
		const arg = join(tokens.slice(open + 1, close)).trim();
		const next = replace(arg);
		found.push({ arg, next });
		if (next === arg) continue;
		if (next !== null) {
			tokens.splice(open + 1, close - open - 1, { type: 'other', text: next });
		} else {
			// A statement keeps its ';' (it may be the body of an if); a call inside an expression becomes false.
			const semi = nextCode(tokens, close + 1);
			const before = prevCode(tokens, i - 1);
			const starts = before < 0 || [';', '{', '}', ')'].includes(tokens[before].text) || tokens[before].text === 'else';
			const statement = starts && semi < tokens.length && tokens[semi].text === ';';
			const text = join(tokens.slice(i, close + 1));
			const comment = '/* ' + text.replace(/\*\//g, '* /') + ' (Imperivm I only) */';
			tokens.splice(i, close - i + 1, { type: 'comment', text: statement ? comment : comment + ' false' });
		}
	}
	return { src: join(tokens), found };
}

// Unit::AddBonus and RemoveBonus take (minattack, maxattack, defense_slash, defense_pierce, maxhealth) in Imperivm I
// (Imperivm.exe 005ce520) and (damage, armor_slash, armor_pierce, maxhealth, maxstamina) in Great Battles of Rome (gbr.exe
// 005e07f0; imperivm-re/analisis/i1-vs-gbr/heroes-y-unidades.md H9): the damage is the minattack's and the maxstamina
// carries what the maxattack adds on top, which the mod's DLL gives a campaign's unit as attack, not stamina (it also
// makes AddBonus read its 5th argument, as RemoveBonus does). Returns {src, count}.
function bonusArguments(src) {
	const tokens = tokenize(src);
	let count = 0;
	for (const method of ['AddBonus', 'RemoveBonus']) {
		for (const c of methodCalls(tokens, method)) {
			const args = argsOf(tokens, c.open, c.close);
			if (args.length !== 5) continue;
			const [mn, mx, ds, dp, hp] = args;
			tokens.splice(c.open + 1, c.close - c.open - 1, { type: 'other', text: `${mn}, ${ds}, ${dp}, ${hp}, (${mx}) - (${mn})` });
			count++;
		}
	}
	return { src: join(tokens), count };
}

// An AI script of Imperivm I made to run in Great Battles of Rome's AI: GAIKA::Eval also counts the hidden enemies there
// (one argument more, i1ai_hidden), and CalcMaxTake.vs is called with an out argument for the surplus (pOverneed, 0: Imperivm
// I's AI had none). Returns {src, count}.
function aiScriptFixes(src, name) {
	// ai.ini declares the signature each script compiles with (not its first line): CalcMaxTake.vs takes gbr.exe's.
	if (/^ai\.ini$/i.test(name)) {
		const re = /^(CalcMaxTake\.vs[ \t]*=[ \t]*int,[ \t]*int idPlayer,[ \t]*GAIKA g)[ \t]*(?=\r?$)/im;
		return re.test(src) ? { src: src.replace(re, '$1, int *pOverneed'), count: 1 } : { src, count: 0 };
	}
	const tokens = tokenize(src);
	let count = 0;
	// GAIKA::Eval and GAIKA::Count (the one with 5 arguments; Squad::Count has 1).
	for (const method of ['Eval', 'Count']) {
		for (const c of methodCalls(tokens, method)) {
			const args = argsOf(tokens, c.open, c.close);
			if (args.length !== 5) continue;
			tokens.splice(c.close, 0, { type: 'other', text: ', i1ai_hidden' });
			count++;
		}
	}
	let s = join(tokens);
	if (count) s = insertDeclarations(s, 'int i1ai_hidden;\n');
	// Read back as GetRaceStr(race) + "UnitsEnabled", and Rome is RepublicanRome in gbr.exe (Imperivm II).
	s = s.replace(/"RomeUnitsEnabled"/g, () => {
		count++;
		return '"RepublicanRomeUnitsEnabled"';
	});
	if (/^calcmaxtake\.vs$/i.test(name) && /^\/\/int, int idPlayer, GAIKA g[ \t]*(?=\r?$)/m.test(s)) {
		// The line keeps its CR: the game reads the signature up to the end of the line as the file writes it.
		s = s.replace(/^\/\/int, int idPlayer, GAIKA g[ \t]*(?=\r?$)/m, '//int, int idPlayer, GAIKA g, int *pOverneed');
		// The surplus is set as Great Battles of Rome's own CalcMaxTake.vs sets it, with an operation (own - nMaxNeed).
		if (!count) s = insertDeclarations(s, 'int i1ai_hidden;\n');
		const eol = s.includes('\r\n') ? '\r\n' : '\n';
		s = s.replace(/\breturn\b/, `pOverneed = i1ai_hidden - i1ai_hidden;${eol}return`);
		count++;
	}
	return { src: s, count };
}

// AIStart(player[, profile[, difficulty]]) with Imperivm I's AI (lib/i1classes.js writes it as profiles of their own):
// DEFAULT, or none, becomes `prefix`, another profile `prefix` + its name ("defensive" -> "I1DEFENSIVE"). A profile given
// by a variable is left as it is. Returns {src, count}.
function aiProfile(src, prefix) {
	let count = 0;
	const r = rewriteCall(src, 'AIStart', (arg) => {
		const parts = arg.split(',');
		if (parts.length === 1) {
			count++;
			return `${arg}, "${prefix}"`;
		}
		const m = /^\s*"([^"]*)"\s*$/.exec(parts[1]);
		if (!m) return arg;
		count++;
		parts[1] = ` "${prefix}${/^default$/i.test(m[1]) ? '' : m[1].toUpperCase()}"`;
		return parts.join(',');
	});
	return { src: r.src, count };
}

// Imperivm I's "siege gate" helper sends everyone into the town as soon as the gate is broken (22 % of its health), the crew of the
// catapult too, and the arena's mission waits for both gates to fall to 200 of 5000: nobody was left to bring them down. The crew stays
// at the catapult until then; the others go in as before. Returns {src, count}: 2 when the script is the one it knows.
function siegeGateCrew(src) {
	let count = 0;
	let out = src.replace('Obj oTarget, o, oEnemy;', 'Obj oTarget, o, oEnemy, oGate;');
	const at = out.lastIndexOf('oTarget = set.GetCentralBuilding;');
	if (out === src || at < 0) return { src, count };
	const eol = src.includes('\r\n') ? '\r\n' : '\n';
	const tail = out.slice(at).replace(/if\(o\.AsUnit\.hero\.IsValid\)\s*continue;/g, (m) => {
		count++;
		return `${m}${eol}    if(o.AsUnit.InHolder && oGate.health * 25 > oGate.maxhealth)${eol}        continue;`;
	});
	if (count !== 2) return { src, count: 0 };
	out = `${out.slice(0, at)}oGate = oTarget;${eol}  ${tail}`;
	return { src: out, count };
}

// RunAIHelper(instance, helper, ...) with the older game's own helper, which the data mod holds as "<prefix> <helper>"
// (data/ai helpers/i1 siege gate.vs): Great Battles of Rome's helpers of the same names behave otherwise (its "siege gate"
// gives up on a gate whose owner is not at war with the besiegers, which a campaign's scripted siege is). Only a helper
// named by a string that `names` (lower case) holds is renamed. Returns {src, count}.
function aiHelpers(src, prefix, names) {
	let count = 0;
	const r = rewriteCall(src, 'RunAIHelper', (arg) => {
		const parts = arg.split(',');
		if (parts.length < 2) return arg;
		const m = /^(\s*)"([^"]*)"(\s*)$/.exec(parts[1]);
		if (!m || !names.has(m[2].toLowerCase())) return arg;
		count++;
		parts[1] = `${m[1]}"${prefix.toLowerCase()} ${m[2].toLowerCase()}"${m[3]}`;
		return parts.join(',');
	});
	return { src: r.src, count };
}

// Hero::SetFormation("<name>") with one of the older game's formations (names: Map lower case -> its formations.xml name),
// which the data mod adds to the game's as "<prefix> <name>" (formationPatch): Great Battles of Rome's of the same names
// give other bonuses, and gbr.exe looks formations up by their exact case (the older games did not). Returns {src, count}.
function formationNames(src, prefix, names) {
	let count = 0;
	const out = src.replace(/(\.\s*SetFormation\s*\(\s*)"([^"]*)"/g, (all, call, name) => {
		const known = names.get(name.toLowerCase());
		if (!known) return all;
		count++;
		return `${call}"${prefix} ${known}"`;
	});
	return { src: out, count };
}

// Druid::FindUnit2HTL(mode) of Imperivm I and II looks for a unit to heal (1) or to learn from (3); Great Battles of Rome
// has one method for each. A constant mode becomes its method; Imperivm II's idle and stand-position scripts pass a
// variable (`tgt = .FindUnit2HTL(action).AsUnit();`), which becomes an if on it. Returns {script, count, unsupported:
// [lines]}.
function druidTargeting(source) {
	const code = [];
	let offset = 0;
	for (const t of tokenize(source)) {
		const end = offset + t.text.length;
		if (t.type !== 'space' && t.type !== 'comment') code.push({ ...t, start: offset, end });
		offset = end;
	}
	const edits = [];
	const unsupported = [];
	for (let i = 1; i < code.length; i++) {
		if (code[i].text !== 'FindUnit2HTL' || code[i - 1].text !== '.') continue;
		const [open, mode, close] = code.slice(i + 1, i + 4);
		if (open && open.text === '(' && close && close.text === ')' && mode && (mode.text === '1' || mode.text === '3')) {
			edits.push({ start: code[i].start, end: close.end, text: mode.text === '1' ? 'FindUnitToHeal()' : 'FindUnitToLearn()' });
			continue;
		}
		const target = code[i - 3];
		const before = code[i - 4];
		const tail = code.slice(i + 4, i + 9).map((t) => t.text).join('');
		if (open && open.text === '(' && mode && mode.type === 'ident' && close && close.text === ')' && code[i - 2] && code[i - 2].text === '=' &&
			target && target.type === 'ident' && tail === '.AsUnit();' && (!before || [';', '{', '}'].includes(before.text))) {
			edits.push({
				start: target.start,
				end: code[i + 8].end,
				text: `{ if (${mode.text} == 1) ${target.text} = .FindUnitToHeal(); else ${target.text} = .FindUnitToLearn(); }`,
			});
			continue;
		}
		unsupported.push(source.slice(0, code[i].start).split('\n').length);
	}
	let script = source;
	for (const e of edits.reverse()) script = script.slice(0, e.start) + e.text + script.slice(e.end);
	return { script, count: edits.length, unsupported };
}

module.exports = {
	druidTargeting,
	bonusArguments,
	aiScriptFixes,
	aiProfile,
	aiHelpers,
	siegeGateCrew,
	formationNames,
	tokenize,
	listCalls,
	renameFunctions,
	replaceStringLiterals,
	expandReduceGroup,
	rewriteRituals,
	wagonsFollow,
	rewriteDruidCommands,
	queueConversations,
	ownHolderSpawns,
	insertAtLine,
	rewriteCall,
	insertDeclarations,
	declaredTypes,
	targetKind,
	attackPointsToAdvance,
	livingWaits,
};
