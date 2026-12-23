// Converts the adventures of Imperivm II (La Conquista de Hispania) to Great Battles of Rome HD with the same machinery as
// Imperivm I's (tools/imperivm1/lib): every unit, hero and building of Imperivm II gets its own class in the data mod
// (I2<Class>, with its properties, scripts, commands and combat values for the mod's DLL), its AI is the I2 profile, and
// each adventure is a mod of its own that requires the data mod.
//
//   node tools/imperivm2/convert.js --i2 "<Imperivm II folder>" --gbr "<Great Battles of Rome folder>" --out <folder>
//        [--adventure "<file>.BFHP"]... [--english "<Nemesis of the Roman Empire folder>"] [--italian "<Le Guerre Puniche folder>"]
//
//   --adventure   one of Imperivm II's adventures (Hannibal's Campaigns.BFHP, The Punic Wars.BFHP, Numantia.BFHP,
//                 Tutorial.BFHP); without it, all but the tutorial, which teaches Imperivm II's interface, not the HD's
//   --english     the English edition: its movies play in English. It has no voices for the conversations, so English
//                 has the original English text with the Spanish voices
//   --italian     the Italian edition (installed, or the files of its CABs): the Italian texts and voices of the
//                 adventures it has, and its movies; an adventure it lacks (Numantia) gets the English text
//
// Writes <out>\imperivm2-data\ (the classes, scripts, commands, AI and movies the adventures use), one
// <out>\imperivm2-<adventure>\ per adventure and <out>\report.txt. The output is a conversion of your own copy of the
// game, for your own use: do not redistribute it.
'use strict';
const fs = require('fs');
const path = require('path');
const { loadGbr, loadI2, findFile, readFunctions } = require('../imperivm1/lib/catalog');
const { readHpfs, writeHpfs } = require('../imperivm1/lib/hpfs');
const { checkClasses } = require('../imperivm1/lib/classcheck');
const { checkMaps } = require('../imperivm1/lib/mapcheck');
const { planI1Classes, specialityClasses, i1ClassFiles, portScript, readConstants, readFormations, formationsByName } = require('../imperivm1/lib/i1classes');
const { Report } = require('../imperivm1/lib/adventure');
const { validateAdventure } = require('../imperivm1/lib/validate');
const S = require('../imperivm1/lib/script');
const M = require('../imperivm1/lib/mapping');
const { gameEscape, gameUnescape } = require('../imperivm1/lib/xml');

const DATA_ID = 'imperivm2-data';
const AI_PROFILE = 'I2';
const TITLES = {
	"hannibal's campaigns.bfhp": 'Las campañas de Aníbal',
	'the punic wars.bfhp': 'Las guerras púnicas',
	'numantia.bfhp': 'Numancia',
	'tutorial.bfhp': 'Tutorial',
};
const TITLES_IT = {
	"hannibal's campaigns.bfhp": 'Le campagne di Annibale',
	'the punic wars.bfhp': 'Le guerre puniche',
	'numantia.bfhp': 'Numanzia',
	'tutorial.bfhp': 'Tutorial',
};
const TUTORIAL = 'tutorial.bfhp';
const VERSION = '0.3.0';
// Imperivm II's races under Great Battles of Rome's names.
const RACES = { rome: 'RepublicanRome', roman: 'RepublicanRome', iberian: 'Iberia' };
// Classes that keep Great Battles of Rome's version: Imperivm II's Stonehenge casts its rituals with natives Great Battles
// of Rome does not have (IsSpellCasted, GoldenRain, FinalSacrifice, TeutonDisaster).
const KEEP_GBR = { stonehenge: 'its rituals need natives Great Battles of Rome lacks', Stonehenge1: 'idem', Stonehenge2: 'idem', Shrine: 'a Stonehenge' };

const lower = (s) => s.toLowerCase();
const text = (b) => Buffer.from(b).toString('latin1');
const bytes = (s) => Buffer.from(s, 'latin1');
const attr = (tag, name) => (new RegExp(`\\s${name}\\s*=\\s*"([^"]*)"`, 'i').exec(tag) || [])[1];
const replaceAttr = (xml, name, fn) => xml.replace(new RegExp(`(\\s${name}\\s*=\\s*")([^"]*)(")`, 'gi'), (all, a, v, b) => a + fn(v) + b);
const modId = (file) => 'imperivm2-' + lower(file.replace(/\.bfhp$/i, '')).replace(/['’]/g, '').replace(/[^a-z0-9]+/g, '-');

function parseArgs(argv) {
	const opts = { adventures: [] };
	for (let i = 0; i < argv.length; i++) {
		const a = argv[i];
		const value = () => {
			if (i + 1 >= argv.length) throw new Error(`${a} needs a value`);
			return argv[++i];
		};
		if (a === '--i2') opts.i2 = value();
		else if (a === '--gbr') opts.gbr = value();
		else if (a === '--out') opts.out = value();
		else if (a === '--adventure') opts.adventures.push(value());
		else if (a === '--english') opts.english = value();
		else if (a === '--italian') opts.italian = value();
		else throw new Error(`unknown option ${a}`);
	}
	if (!opts.i2 || !opts.gbr || !opts.out) throw new Error('--i2, --gbr and --out are required');
	return opts;
}

// Classes Great Battles of Rome lacks under Imperivm II's id but has with the same picture (IHero01 is IHero1).
function sameEntitySubstitutes(gbr, src) {
	const byEntity = new Map();
	for (const c of gbr.classes.values()) if (c.entity && !byEntity.has(lower(c.entity))) byEntity.set(lower(c.entity), c.id);
	const ids = new Set([...gbr.classes.values()].flatMap((c) => [c.id, c.altid].filter(Boolean)).map(lower));
	const out = {};
	for (const c of new Set(src.classes.values())) {
		if (ids.has(lower(c.id)) || (c.altid && ids.has(lower(c.altid))) || !c.entity) continue;
		const to = byEntity.get(lower(c.entity));
		if (to) out[c.id] = to;
	}
	return out;
}

// Every name the game's files use for a class of Imperivm II -> the campaign's class.
function classLiterals(gbr, src, plan, substitutes) {
	const gbrIds = new Map([...gbr.classes.values()].flatMap((c) => [c.id, c.altid].filter(Boolean).map((n) => [lower(n), n])));
	const out = Object.create(null);
	for (const c of new Set(src.classes.values())) {
		for (const name of [c.id, c.altid].filter(Boolean)) {
			const to = plan.byI1.get(lower(name)) || plan.byI1.get(lower(c.id)) || gbrIds.get(lower(name)) || substitutes[c.id] || substitutes[name];
			if (to && to !== name) out[name] = to;
		}
	}
	return out;
}

// A script of an adventure, or a data script it runs: Imperivm II's code with the campaign's classes, Great Battles of
// Rome's natives, the I2 AI, and its movies and data scripts where the data mod has them.
function adventureScript(src, ctx, where) {
	for (const line of S.druidTargeting(src).unsupported) ctx.report.add('Scripts', `${where}:${line}: FindUnit2HTL with arguments it cannot convert`);
	let s = S.expandReduceGroup(src).src;
	// Stonehenge is Great Battles of Rome's (KEEP_GBR), which has no IsSpellCasted: a ritual of its runs while its
	// "StonehengeStart" is 1 (data/subai/stonehenge_*_dispatch.vs). Numantia's Starve sequence did not compile without it.
	s = s.replace(/((?:[A-Za-z_]\w*)(?:\.\w+(?:\s*\(\s*\))?)*)\.IsSpellCasted\s*\(\s*\)/g, (all, receiver) => `(EnvReadInt(${receiver}, "StonehengeStart") == 1)`);
	s = portScript(s, ctx.literals, ctx.constants, {}, 'Imperivm II', ctx.specialities).src;
	s = S.aiProfile(s, AI_PROFILE).src;
	// SetFormation with Imperivm II's formations, which the data mod adds as "I2 <name>".
	s = S.formationNames(s, AI_PROFILE, formationsByName(readFormations(ctx.src.formations).formations)).src;
	s = S.aiHelpers(s, AI_PROFILE, new Set(ctx.src.aiHelpers.map((f) => f.name))).src;
	s = s.replace(/(["'])movies[\\/]+([^"'\\/]+\.avi)\1/gi, (all, q, movie) => {
		const file = ctx.movies.get(lower(movie));
		if (!file) {
			ctx.report.add('Movies', `${where}: ${movie} is not in Imperivm II's Movies folder`);
			return all;
		}
		ctx.files.set(`movies/imperivm2-${lower(movie)}`, fs.readFileSync(file));
		// The scripts play every movie through Translate(): each language's adventure.loc.xml points it to its edition's file.
		for (const [lang, ed] of Object.entries(ctx.editions)) {
			const other = ed.movies && ed.movies.get(lower(movie));
			if (!other) continue;
			ctx.files.set(`movies/imperivm2-${ed.code}-${lower(movie)}`, fs.readFileSync(other));
			ed.used.add(lower(movie));
		}
		return `${q}movies\\\\imperivm2-${lower(movie)}${q}`;
	});
	return s.replace(/(["'])(data[\\/][^"'\r\n]+\.vs)\1/gi, (all, q, name) => {
		const k = lower(name.replace(/\\/g, '/'));
		if (!ctx.src.read(k)) {
			ctx.report.add('Scripts', `${where}: ${name} is not in Imperivm II`);
			return all;
		}
		const to = `data/mod/imperivm2/${path.posix.basename(k)}`;
		if (!ctx.files.has(to) && !ctx.pending.has(k)) ctx.pending.set(k, to);
		return q + to + q;
	});
}

function convertAdventure(file, buf, ctx) {
	const pkg = readHpfs(buf);
	const out = new Map();
	for (const e of pkg.entries) {
		if (e.directory) continue;
		const name = lower(e.path);
		let data = Buffer.from(e.data);
		if (/\.vs$/.test(name)) data = bytes(adventureScript(text(data), ctx, `${file}:${e.path}`));
		else if (name === 'game.xml') data = bytes(text(data).replace(/\sadventure\s*=\s*"1"/i, ' game_type="1"'));
		else if (/^player\d+\.xml$/.test(name)) data = bytes(replaceAttr(text(data), 'race', (r) => RACES[lower(r)] || r));
		else if (/\/map\.xml$/.test(name) && !/\spersist_state\s*=/.test(text(data))) data = bytes(text(data).replace(/<map\b/, '<map persist_state="1"'));
		else if (/\/map\.obj\.xml$/.test(name)) {
			let xml = text(data);
			for (const a of ['class', 'classoffirstbuilding']) xml = replaceAttr(xml, a, (c) => ctx.literals[c] || ctx.literalsLower.get(lower(c)) || c);
			data = bytes(xml);
		} else if (!name.startsWith('local/') && /(^|\/)notes\.xml$/.test(name)) {
			// Great Battles of Rome's notes have a title and say whether they show on the minimap. It opens their icons as .bmp,
			// and one it cannot read (Imperivm II's are .rle) closed the game: they go without.
			data = bytes(
				replaceAttr(text(data), 'icon', (icon) => (/\.rle$/i.test(icon) ? '' : icon)).replace(/<note\b[^>]*>/gi, (tag) => {
					const id = attr(tag, 'id');
					if (attr(tag, 'title') !== undefined || !id) return tag;
					const onMap = Number(attr(tag, 'locationx') ?? -1) >= 0 && Number(attr(tag, 'locationy') ?? -1) >= 0;
					return tag.replace(/^<note\b/i, `<note title="${id}" show_on_minimap="${onMap ? 1 : 0}"`);
				}),
			);
		} else if (name === 'itemscustom.xml') {
			data = bytes(
				text(data).replace(/(\s\w+_script\s*=\s*")([^"]*)(")/gi, (all, a, v, b) =>
					!v || /^file:\/\//i.test(v) ? all : a + gameEscape(adventureScript(gameUnescape(v), ctx, `${file}:itemsCustom.xml`)) + b,
				),
			);
		}
		out.set(e.path, data);
	}
	const before = new Map(pkg.entries.filter((e) => !e.directory).map((e) => [e.path, e.data]));
	return { out, before, pageSize: pkg.pageSize, dirs: pkg.entries.filter((e) => e.directory).map((e) => e.path) };
}

// A Spanish translation table with the original English text as the translation. Its voices stay, and the mod's DLL plays
// the Spanish file of each one (vfs.cpp): they are not copied.
const englishTable = (xml) => xml.replace(/<translationtableentry\b[^>]*\/>/g, (tag) => {
	const t = attr(tag, 'text');
	if (t === undefined) return tag;
	return /\sresult\s*=/.test(tag) ? replaceAttr(tag, 'result', () => t) : tag.replace(/\/>$/, ` result="${t}"/>`);
});

// The other languages of an adventure, which Imperivm II only has in Spanish: English with the original English text and
// the Spanish voices (the English edition has none), Italian from the Italian edition, and each edition's movies.
function addLanguages(file, conv, ctx) {
	const { out } = conv;
	const spanish = [...out.keys()].filter((k) => /^local\/spanish\//i.test(k));
	const derive = (lang) => {
		for (const k of spanish) {
			const dest = `Local/${lang}/${k.slice('local/spanish/'.length)}`;
			if (/\.xml$/i.test(k)) out.set(dest, bytes(englishTable(text(out.get(k)))));
		}
	};
	derive('English');
	const italian = ctx.italianAdventures && ctx.italianAdventures.get(lower(file));
	if (italian) {
		let n = 0;
		for (const e of readHpfs(fs.readFileSync(italian)).entries) {
			if (e.directory || !/^local\/italian\//i.test(e.path)) continue;
			out.set(`Local/Italian/${e.path.slice('local/italian/'.length)}`, Buffer.from(e.data));
			n++;
		}
		ctx.report.add('Languages', `${file}: ${n} Italian texts and voices from the Italian edition`);
	} else {
		derive('Italian');
		ctx.report.add('Languages', `${file}: Italian with the English text (not in the Italian edition)`);
	}
	ctx.report.add('Languages', `${file}: English with the original English text and the Spanish voices`);
	for (const [lang, ed] of Object.entries(ctx.editions)) {
		if (!ed.used.size) continue;
		const key = [...out.keys()].find((k) => lower(k) === lower(`Local/${lang}/adventure.loc.xml`));
		if (!key) {
			ctx.report.add('Movies', `${file}: no Local/${lang}/adventure.loc.xml for the ${lang} movies`);
			continue;
		}
		const rows = [...ed.used].sort().map((m) => `<translationtableentry text="movies\\imperivm2-${m}" result="movies\\imperivm2-${ed.code}-${m}"/>`).join('');
		const xml = text(out.get(key));
		out.set(key, bytes(/<translationtable\s*\/>/.test(xml) ? xml.replace(/<translationtable\s*\/>/, `<translationtable>${rows}</translationtable>`) : xml.replace(/<\/translationtable>/, `${rows}</translationtable>`)));
	}
	for (const lang of ['Spanish', 'Italian']) fixVoices(file, out, lang, ctx.report);
	const written = writeHpfs(out, conv.pageSize, conv.dirs);
	const check = readHpfs(written).entries.filter((e) => !e.directory);
	if (check.length !== out.size || check.some((e) => !out.get(e.path) || !out.get(e.path).equals(Buffer.from(e.data)))) throw new Error(`${file}: the package does not read back`);
	return written;
}

// A few phrases of the original editions name a voice the package keeps elsewhere: the Italian Hannibal's Campaigns has
// map 11's voices outside conversations\, the Spanish Punic Wars recorded cnv0_phrase0 again as cnv0_phrase0bis. The voice
// is copied where the table looks for it, from the same map's folder.
function fixVoices(file, out, lang, report) {
	const pre = `local/${lower(lang)}/maps/`;
	const keys = new Map([...out.keys()].map((k) => [lower(k), k]));
	for (const k of [...keys.values()].filter((k) => lower(k).startsWith(`local/${lower(lang)}/`) && /\.xml$/i.test(k))) {
		for (const m of text(out.get(k)).matchAll(/\ssound="([^"]+)"/g)) {
			const want = lower(m[1].replace(/\\/g, '/'));
			if (keys.has(pre + want)) continue;
			const map = want.split('/')[0];
			const stem = path.posix.basename(want, '.wav');
			const hit = [...keys.keys()].filter((c) => c.startsWith(`${pre}${map}/`) && c.endsWith('.wav')).find((c) => path.posix.basename(c, '.wav') === stem) ||
				[...keys.keys()].filter((c) => c.startsWith(`${pre}${map}/`) && c.endsWith('.wav')).find((c) => path.posix.basename(c, '.wav').startsWith(stem));
			if (!hit) {
				report.add('Languages', `${file}: ${lang} ${m[1]} has no voice`);
				continue;
			}
			const dest = `Local/${lang}/Maps/${m[1].replace(/\\/g, '/')}`;
			out.set(dest, out.get(keys.get(hit)));
			keys.set(lower(dest), dest);
			report.add('Languages', `${file}: ${lang} ${m[1]} plays ${keys.get(hit).slice(pre.length)}`);
		}
	}
}

// Folder `dir` or its `sub` folder, whichever has files matching `re` (installed editions keep them in Movies\ and
// Adventures\, the files of the CABs are all in one folder).
function editionFiles(dir, sub, re) {
	const hit = fs.readdirSync(dir).find((f) => lower(f) === lower(sub));
	for (const d of [hit && path.join(dir, hit), dir]) {
		if (!d || !fs.statSync(d).isDirectory()) continue;
		const files = fs.readdirSync(d).filter((f) => re.test(f));
		if (files.length) return new Map(files.map((f) => [lower(f), path.join(d, f)]));
	}
	return new Map();
}

function main() {
	const opts = parseArgs(process.argv.slice(2));
	const functionsFile = path.join(__dirname, '..', '..', 'sdk', 'game-functions.txt');
	console.log('reading Great Battles of Rome...');
	const gbr = loadGbr(opts.gbr, functionsFile);
	console.log('reading Imperivm II...');
	const src = loadI2(opts.i2);
	const advDir = findFile(opts.i2, 'Adventures');
	const all = fs.readdirSync(advDir).filter((f) => /\.bfhp$/i.test(f));
	const wanted = opts.adventures.length ? opts.adventures.map((a) => all.find((f) => lower(f) === lower(a)) || a) : all.filter((f) => lower(f) !== TUTORIAL);
	for (const a of wanted) if (!all.includes(a)) throw new Error(`${a} is not in ${advDir}`);
	const moviesDir = findFile(opts.i2, 'Movies');
	const movies = new Map(fs.readdirSync(moviesDir).filter((f) => /\.avi$/i.test(f)).map((f) => [lower(f), path.join(moviesDir, f)]));

	const report = new Report();
	const substitutes = { ...M.CLASS_SUBSTITUTES, ...sameEntitySubstitutes(gbr, src) };
	for (const [from, to] of Object.entries(sameEntitySubstitutes(gbr, src))) report.add('Classes', `${from} -> ${to} (the same picture)`);
	const plan = planI1Classes(gbr, src, report, { manual: [], substitutes, keepGbr: KEEP_GBR });
	const literals = classLiterals(gbr, src, plan, substitutes);
	const ctx = {
		src,
		report,
		literals,
		literalsLower: new Map(Object.entries(literals).map(([k, v]) => [lower(k), v])),
		constants: readConstants(src.constants),
		specialities: specialityClasses(plan),
		movies,
		files: new Map(),
		pending: new Map(),
		editions: {},
		italianAdventures: opts.italian ? editionFiles(opts.italian, 'Adventures', /\.bfhp$/i) : null,
	};
	if (opts.english) ctx.editions.English = { code: 'en', movies: editionFiles(opts.english, 'Movies', /\.avi$/i), used: new Set() };
	if (opts.italian) ctx.editions.Italian = { code: 'it', movies: editionFiles(opts.italian, 'Movies', /\.avi$/i), used: new Set() };

	const outputs = [];
	const converted = [];
	for (const file of wanted) {
		console.log(`converting ${file}...`);
		converted.push([file, convertAdventure(file, fs.readFileSync(path.join(advDir, file)), ctx)]);
	}
	// The data scripts the adventures run (Run("data/...")), with the scripts they run in turn.
	while (ctx.pending.size) {
		const [k, to] = ctx.pending.entries().next().value;
		ctx.pending.delete(k);
		ctx.files.set(to, bytes(adventureScript(text(src.read(k)), ctx, k)));
	}
	for (const [file, conv] of converted) {
		const id = modId(file);
		const title = 'Imperivm II - ' + file.replace(/\.bfhp$/i, '');
		const pkg = addLanguages(file, conv, ctx);
		const card = {
			id,
			version: VERSION,
			redistributable: false,
			category: 'Adventures',
			tags: ['Language: Spanish', 'Language: English', 'Language: Italian'],
			requires: [DATA_ID],
			name: { spanish: `Imperivm II - ${TITLES[lower(file)] || title}`, english: title, italian: `Imperivm II - ${TITLES_IT[lower(file)] || title}` },
		};
		outputs.push([`${id}/mod.json`, Buffer.from(JSON.stringify(card, null, 2) + '\n')], [`${id}/adventures/${title}.bfhp`, pkg]);
	}
	const data = i1ClassFiles(plan, gbr, src, literals, report, AI_PROFILE);
	for (const [k, v] of ctx.files) if (!data.has(k)) data.set(k, v);

	// Script functions Great Battles of Rome does not have.
	const fns = readFunctions(functionsFile);
	const unknown = new Map();
	const scripts = [...data].filter(([k]) => /\.vs$/.test(k)).map(([k, v]) => [k, text(v)]);
	for (const [k, v] of scripts) {
		for (const c of S.listCalls(v)) {
			if (['if', 'for', 'while', 'switch', 'return', 'sizeof'].includes(c.name) || (c.method ? fns.methods.has(c.name) : fns.functions.has(c.name))) continue;
			const key = (c.method ? '.' : '') + c.name;
			if (!unknown.has(key)) unknown.set(key, new Set());
			unknown.get(key).add(k);
		}
	}
	for (const [k, where] of unknown) report.add('Script functions Great Battles of Rome lacks', `${k}: ${[...where].slice(0, 4).join(', ')}${where.size > 4 ? ` +${where.size - 4}` : ''}`);

	// Imperivm I's offline checks of each adventure with the data mod (lib/validate.js): its maps' classes, its sequences'
	// script functions, its commands, items, grids and voices. An error, or a function the game lacks, writes nothing but the
	// report: a script that does not compile stops its whole sequence in the game.
	const modFiles = [...data].map(([k, v]) => [`mod/${k}`, v]);
	const own = [checkClasses({ gbr, src, plan, files: data, literals })];
	for (const [file, conv] of converted) own.push(checkMaps({ gbr, src, before: conv.before, after: conv.out, files: data, name: `${file}, ` }));
	for (const c of own) for (const l of c.lines) report.add('Audit', l);
	for (const c of own) for (const e of c.errors) report.add('Check errors', e);
	let errors = own.reduce((n, c) => n + c.errors.length, 0);
	for (const [file, conv] of converted) {
		const custom = [];
		for (const [p, buf] of conv.out) if (/itemscustom\.xml$/i.test(p)) for (const m of text(buf).matchAll(/<item\b[^>]*\sid\s*=\s*"([^"]*)"/g)) custom.push(m[1]);
		const check = validateAdventure(new Map([...conv.out, ...modFiles]), { gbr, i1Classes: src.classes, customItems: custom });
		for (const e of check.errors) report.add('Check errors', `${file}: ${e}`);
		for (const w of check.warnings) report.add('Check warnings', `${file}: ${w}`);
		errors += check.errors.length;
	}
	if (errors || unknown.size) {
		fs.mkdirSync(opts.out, { recursive: true });
		fs.writeFileSync(path.join(opts.out, 'report.txt'), report.toText());
		console.error(`${errors} errors, ${unknown.size} script functions Great Battles of Rome lacks: nothing written but report.txt`);
		process.exitCode = 1;
		return;
	}

	const dataCard = { id: DATA_ID, version: VERSION, redistributable: false, category: 'Gameplay & Balance', name: { spanish: 'Imperivm II: clases de las campañas', english: 'Imperivm II: campaign classes' } };
	outputs.push([`${DATA_ID}/mod.json`, Buffer.from(JSON.stringify(dataCard, null, 2) + '\n')], ...[...data].map(([k, v]) => [`${DATA_ID}/${k}`, v]));
	for (const [name] of outputs) if (fs.existsSync(path.join(opts.out, name.split('/')[0], 'mod.json'))) throw new Error(`${path.join(opts.out, name.split('/')[0])} already exists: use a new output folder`);
	for (const [name, buf] of outputs) {
		const dest = path.join(opts.out, name);
		fs.mkdirSync(path.dirname(dest), { recursive: true });
		fs.writeFileSync(dest, buf);
	}
	fs.writeFileSync(path.join(opts.out, 'report.txt'), report.toText());
	console.log(`${wanted.length} adventures, ${plan.defs.length} classes, ${scripts.length} scripts; ${unknown.size} script functions Great Battles of Rome lacks (report.txt)`);
}

try {
	main();
} catch (error) {
	console.error(error.message);
	process.exitCode = 1;
}
