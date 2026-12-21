// Generates dll/src/hooks/builtin_data.cpp from the patches in dll/src/hooks/builtin/: the DLL's own changes to game files,
// applied like a mod's patches (patches\<path>) but before them, over whichever version of the file is loaded.
// The path under builtin\ is the path the game opens (menuini\mainmenu.ini is menuini/mainmenu.ini).
// A section starting with "@game-file-sha256 <hash> [<hash> ...]" applies to those exact file versions.
// All sections for the same hash form one patch in source order. A file without headers applies to every version.
//
//   node dll/tools/gen-builtin.js
const fs = require('fs'), path = require('path');
const root = path.join(__dirname, '..', 'src', 'hooks', 'builtin');
const dst = path.join(__dirname, '..', 'src', 'hooks', 'builtin_data.cpp');

const esc = s => '"' + s.replace(/\\/g, '\\\\').replace(/"/g, '\\"').replace(/\t/g, '\\t').replace(/\?\?/g, '?\\?') + '\\n"';
const files = [];
(function walk(dir, rel) {
	for (const e of fs.readdirSync(dir, { withFileTypes: true }).sort((a, b) => a.name < b.name ? -1 : 1)) {
		const r = rel ? rel + '/' + e.name : e.name;
		if (e.isDirectory()) walk(path.join(dir, e.name), r);
		else files.push(r);
	}
})(root, '');

let problems = 0;
const rows = [];

function variants(lines) {
	const directive = '@game-file-sha256';
	if (!lines.some(line => line.startsWith(directive))) return new Map([[null, lines]]);
	if (!lines[0].startsWith(directive)) throw new Error('a version-specific patch must start with ' + directive);
	const result = new Map();
	let hashes = [];
	for (const line of lines) {
		if (line.startsWith(directive)) {
			const [name, ...next] = line.trimEnd().split(/\s+/);
			if (name !== directive || !next.length || next.some(hash => !/^[0-9a-f]{64}$/.test(hash)))
				throw new Error(directive + ' needs space-separated SHA-256 hashes in lowercase hex');
			hashes = [...new Set(next)];
			for (const hash of hashes) if (!result.has(hash)) result.set(hash, []);
		} else {
			for (const hash of hashes) result.get(hash).push(line);
		}
	}
	return result;
}

for (const rel of files) {
	const text = fs.readFileSync(path.join(root, rel), 'utf8').replace(/^﻿/, '').replace(/\r\n/g, '\n');
	if (/[^\x09\x0a\x20-\x7e]/.test(text)) { console.error(`${rel}: only ASCII text`); problems++; continue; }
	const lines = text.replace(/\n+$/, '').split('\n');
	try {
		for (const [hash, body] of variants(lines)) {
			if (!body.length) throw new Error('missing patch text');
			const sha = hash ? `"${hash}"` : 'nullptr';
			rows.push(`\t{"${rel.toLowerCase()}",\n${body.map(l => '\t\t' + esc(l)).join('\n')},\n\t\t${sha}},`);
		}
	} catch (error) { console.error(`${rel}: ${error.message}`); problems++; }
}
if (problems) process.exit(1);
const previous = fs.existsSync(dst) ? fs.readFileSync(dst, 'utf8') : '';
const header = (/^(\/\/ SPDX-License-Identifier: [^\n]*\n\/\/ Copyright \(C\) [^\n]*\n\/\/ Part of Imperivm Resurrected\.[^\n]*\n)/.exec(previous) || ['', ''])[1];
const cpp = header + `#include "hooks/builtin_data.h"

namespace {
const BuiltinText kPatches[] = {
${rows.join('\n')}
};
}

const BuiltinText *BuiltinPatchTexts(int &count)
{
	count = static_cast<int>(sizeof(kPatches) / sizeof(kPatches[0]));
	return kPatches;
}
`;
if (cpp !== previous) fs.writeFileSync(dst, cpp, 'utf8');
console.log(`${rows.length} built-in patches written to ${path.relative(process.cwd(), dst)}`);
