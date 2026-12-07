'use strict';
const fs = require('fs');
const path = require('path');
const crypto = require('crypto');
const { execFileSync } = require('child_process');

const directory = 'imperivm-resurrected/community-v12';
const marker = '.resurrected-community-v12';
const archiveSha256 = '0047451673c91a5972a582d0fe2ff7bedce45a19e1fc4362a833ab0d62a77ecc';
const contentSha256 = '76c5cb2a4fed89d19062b6664fd64926f942ab48beaaf2328dce7febf546d775';
const sha256 = (data) => crypto.createHash('sha256').update(data).digest('hex');

function filesIn(root, rel = '') {
	return fs.readdirSync(path.join(root, rel), { withFileTypes: true }).flatMap((entry) => {
		const name = rel + entry.name;
		if (entry.isDirectory()) return filesIn(root, name + '/');
		if (!entry.isFile()) throw new Error('Community Mod v12: unsupported entry ' + name);
		return name === marker ? [] : [name];
	});
}

function verifyContent(root) {
	const hash = crypto.createHash('sha256');
	for (const name of filesIn(root).sort()) {
		hash.update(name + '\t' + sha256(fs.readFileSync(path.join(root, name))) + '\n');
	}
	if (hash.digest('hex') !== contentSha256) throw new Error('Community Mod v12: content differs from the reference');
}

function verifyArchive(archive) {
	if (sha256(fs.readFileSync(archive)) !== archiveSha256) {
		throw new Error('Community Mod v12: expected the pinned 12R archive (file 1908860)');
	}
}

function stageArchive(archive, target, tarExe) {
	verifyArchive(archive);
	const scratch = fs.mkdtempSync(path.join(path.dirname(target), '.community-v12-'));
	try {
		execFileSync(tarExe, ['-x', '-f', path.resolve(archive), '-C', scratch], { stdio: 'inherit' });
		const source = path.join(scratch, 'Community Mod');
		fs.rmSync(path.join(source, '.fingerprint'), { force: true });
		verifyContent(source);
		fs.writeFileSync(path.join(source, marker), archiveSha256 + '\n');
		fs.renameSync(source, target);
	} finally {
		fs.rmSync(scratch, { recursive: true, force: true });
	}
}

module.exports = { directory, marker, archiveSha256, verifyArchive, stageArchive, verifyContent };
