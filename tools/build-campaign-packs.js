// Builds the archives of the official Imperivm I and II campaigns for GameBanana, from the content packs the converters wrote
// (tools/imperivm1/convert.js, tools/imperivm2/convert.js). Each archive holds one content pack, in the folder of its mod.json id,
// which the mod installs with DlInstallBundle (src/mods/campaignpacks.cpp), and a NOTICE.txt: the campaigns are the old games'
// content, distributed with the rights holder's permission, and not covered by the GPL.
//
//   node tools/build-campaign-packs.js --mods "<folder with the converted content packs>" --out "<new folder>"
//
// It prints the size and MD5 of each archive and the line of the table in src/mods/campaignpacks.cpp; the GameBanana ids are filled
// in once the files are uploaded. Maintainer only: it needs the conversions of the old games.
'use strict';
const fs = require('fs');
const path = require('path');
const crypto = require('crypto');
const { execFileSync } = require('child_process');

const NOTICE = [
	'Imperivm I and Imperivm II campaigns for Imperivm Resurrected',
	'',
	'The maps, scripts, texts, voices, pictures and movies of these campaigns come from Imperivm I (La guerra de las Galias) and',
	'Imperivm II (La Conquista de Hispania), and belong to their rights holders (FX Interactive / Dinamic Software). They were',
	'converted for Imperivm: Great Battles of Rome HD and are distributed with the rights holder\'s permission, as part of',
	'Imperivm Resurrected.',
	'',
	'This content is not covered by the GPL license of Imperivm Resurrected\'s code. Do not redistribute it outside the',
	'official downloads.',
	'',
	'---',
	'',
	'Las campañas de Imperivm I e Imperivm II para Imperivm Resurrected',
	'',
	'Los mapas, scripts, textos, voces, imágenes y vídeos de estas campañas vienen de Imperivm I (La guerra de las Galias) e',
	'Imperivm II (La Conquista de Hispania), y pertenecen a sus titulares (FX Interactive / Dinamic Software). Se han convertido',
	'para Imperivm: Great Battles of Rome HD y se distribuyen con el permiso del titular de los derechos, como parte de',
	'Imperivm Resurrected.',
	'',
	'Este contenido no está cubierto por la licencia GPL del código de Imperivm Resurrected. No lo redistribuyas fuera de las',
	'descargas oficiales.',
	''
].join('\r\n');

// game, version and id must match src/mods/campaignpacks.cpp. Each archive has one content pack: what the converters write apart (the
// adventures, and the classes with their data) goes together, under the id of the classes, which is the one the saved games ask for.
const PACKS = [
	{
		game: 1, key: 'imperivm1', id: 'imperivm1-campaign-data', version: '1.6', file: 'imperivm1-la-guerra-de-las-galias',
		name: 'Imperivm I: La guerra de las Galias',
		title: { spanish: 'Imperivm I: La guerra de las Galias', english: 'Imperivm I: The Gallic War', italian: 'Imperivm I: La guerra gallica' },
		parts: ['imperivm1-campaign-data', 'imperivm1-campaign'],
		description: {
			spanish: 'La campaña de Imperivm I con sus mapas, misiones, voces y vídeos, y sus unidades, héroes y edificios. Se carga sola al jugarla.',
			english: 'The campaign of Imperivm I with its maps, missions, voices and movies, and its units, heroes and buildings. It loads by itself when you play it.',
			italian: 'La campagna di Imperivm I con le sue mappe, missioni, voci e video, e le sue unità, eroi ed edifici. Si carica da sola quando la giochi.'
		}
	},
	{
		game: 2, key: 'imperivm2', id: 'imperivm2-data', version: '0.7', file: 'imperivm2-las-campanas',
		name: 'Imperivm II: the campaigns',
		title: { spanish: 'Imperivm II: las campañas', english: 'Imperivm II: the campaigns', italian: 'Imperivm II: le campagne' },
		parts: ['imperivm2-data', 'imperivm2-hannibals-campaigns', 'imperivm2-the-punic-wars', 'imperivm2-numantia'],
		description: {
			spanish: 'Las campañas de Aníbal, Las guerras púnicas y Numancia, de Imperivm II, con sus mapas, misiones, voces y vídeos, y sus unidades, héroes y edificios. Se cargan solas al jugarlas.',
			english: 'Hannibal\'s Campaigns, The Punic Wars and Numantia, from Imperivm II, with their maps, missions, voices and movies, and their units, heroes and buildings. They load by themselves when you play them.',
			italian: 'Le campagne di Annibale, Le guerre puniche e Numanzia, da Imperivm II, con le loro mappe, missioni, voci e video, e le loro unità, eroi ed edifici. Si caricano da sole quando le giochi.'
		}
	}
];

// What the converters leave next to a content pack for whoever ran them, and the mod's own cache (.fingerprint), not for players.
const LEFT_OUT = new Set(['mod.json', 'report.txt', 'audit.txt', 'unpacked', '.fingerprint']);

function fail(message) {
	console.error(`build-campaign-packs: ${message}`);
	process.exit(1);
}

function parseArgs(argv) {
	const opts = {};
	for (let i = 0; i < argv.length; i++) {
		if (argv[i] === '--mods') opts.mods = argv[++i];
		else if (argv[i] === '--out') opts.out = argv[++i];
		else fail(`unknown argument ${argv[i]}`);
	}
	if (!opts.mods || !opts.out) fail('usage: --mods <folder> --out <new folder>');
	return opts;
}

function readJson(file) {
	return JSON.parse(fs.readFileSync(file, 'utf8').replace(/^﻿/, ''));
}

// The folder of each content pack under `root`, by its mod.json id.
function modFolders(root) {
	const found = new Map();
	for (const entry of fs.readdirSync(root, { withFileTypes: true })) {
		const manifest = path.join(root, entry.name, 'mod.json');
		if (!entry.isDirectory() || !fs.existsSync(manifest)) continue;
		const id = readJson(manifest).id;
		if (id) found.set(id.toLowerCase(), path.join(root, entry.name));
	}
	return found;
}

function copyTree(from, to) {
	fs.mkdirSync(to, { recursive: true });
	for (const entry of fs.readdirSync(from, { withFileTypes: true })) {
		if (LEFT_OUT.has(entry.name.toLowerCase())) continue;
		const a = path.join(from, entry.name), b = path.join(to, entry.name);
		if (entry.isDirectory()) copyTree(a, b);
		else {
			if (fs.existsSync(b)) fail(`two parts of a campaign have ${b}`);
			fs.copyFileSync(a, b);
		}
	}
}

function main() {
	if (process.platform !== 'win32') fail('it needs Windows (tar.exe makes the zip)');
	const opts = parseArgs(process.argv.slice(2));
	if (fs.existsSync(opts.out) && fs.readdirSync(opts.out).length) fail(`${opts.out} is not empty`);
	const folders = modFolders(opts.mods);
	const stageRoot = path.join(opts.out, 'stage');
	const tar = path.join(process.env.SystemRoot, 'System32', 'tar.exe');
	const table = [];
	for (const pack of PACKS) {
		const stage = path.join(stageRoot, pack.key);
		const dir = path.join(stage, pack.id);
		for (const id of pack.parts) {
			const from = folders.get(id);
			if (!from) fail(`${pack.key}: no content pack with the id ${id} in ${opts.mods}`);
			copyTree(from, dir);
		}
		const card = {
			id: pack.id, name: pack.title, version: pack.version, authors: ['Imperivm Resurrected'], redistributable: true, license: 'NOTICE.txt',
			description: pack.description, category: 'Adventures', tags: ['Language: Spanish', 'Language: English', 'Language: Italian']
		};
		fs.writeFileSync(path.join(dir, 'mod.json'), JSON.stringify(card, null, '\t') + '\n');
		fs.writeFileSync(path.join(dir, 'NOTICE.txt'), NOTICE);
		fs.writeFileSync(path.join(stage, 'NOTICE.txt'), NOTICE);
		const zip = path.join(opts.out, `${pack.file}-${pack.version}.zip`);
		execFileSync(tar, ['-a', '-c', '-f', zip, '-C', stage, 'NOTICE.txt', pack.id]);
		const data = fs.readFileSync(zip);
		const md5 = crypto.createHash('md5').update(data).digest('hex');
		console.log(`${path.basename(zip)}  ${(data.length / 1048576).toFixed(1)} MB  md5 ${md5}`);
		table.push(`{${pack.game}, "${pack.name}", "${pack.version}", <gbId>, <gbFileId>, "${md5}", ${data.length}, {<the same ids>}},`);
	}
	fs.rmSync(stageRoot, { recursive: true, force: true });
	console.log('\nsrc/mods/campaignpacks.cpp, once the files are on GameBanana:');
	for (const line of table) console.log('\t\t' + line);
}

main();
