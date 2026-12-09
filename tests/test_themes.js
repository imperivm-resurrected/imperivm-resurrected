// The SDK's validator and the game must agree on what a theme is: the colours of src/core/palette.h, the accent arithmetic of src/mods/themes.cpp, the
// theme.json keys. Run by ctest as sdk_themes; also: node tests/test_themes.js
'use strict';
const fs = require('fs'), path = require('path'), assert = require('assert');
const themes = require('../sdk/tools/lib/themes');

const header = fs.readFileSync(path.join(__dirname, '..', 'src', 'core', 'palette.h'), 'utf8');
const fromHeader = {};
for (const m of header.matchAll(/X\((\w+),\s*(0x[0-9a-fA-F]{2}),\s*(0x[0-9a-fA-F]{2}),\s*(0x[0-9a-fA-F]{2})\)/g)) {
	fromHeader[m[1]] = (parseInt(m[2], 16) << 16) | (parseInt(m[3], 16) << 8) | parseInt(m[4], 16);
}
assert.deepStrictEqual(Object.keys(themes.PALETTE).sort(), Object.keys(fromHeader).sort(), 'the SDK lists other colours than src/core/palette.h');
for (const [name, rgb] of Object.entries(fromHeader)) assert.strictEqual(themes.PALETTE[name], rgb, `${name}: the SDK has another default than src/core/palette.h`);

// The same numbers as tests/test_themes.cpp AnAccentSetsTheRedFamily.
const a = themes.accentColors(0xb8892b);
assert.deepStrictEqual([a.red, a.redPressed, a.redLocked, a.redText], [0xb8892b, 0x936d22, 0x654b17, 0xcdac6a]);

const r = themes.readThemeJson('{"accent":"#b8892b","colors":{"bg":"#000000","nope":"#fff","text":"white"},"bogus":1}');
assert.strictEqual(r.colors.red, 0xb8892b);
assert.strictEqual(r.colors.bad, 0xcdac6a);
assert.strictEqual(r.colors.bg, 0);
assert.strictEqual(r.errors.length, 1);
assert.strictEqual(r.warnings.length, 2);

assert.strictEqual(themes.readThemeJson('{"colors":{"redText":"#ffffff"}}').colors.bad, 0xffffff);
assert.strictEqual(themes.readThemeJson('{"colors":{"redText":"#ffffff","bad":"#ff0000"}}').colors.bad, 0xff0000);
assert.strictEqual(themes.readThemeJson('[1]').errors.length, 1);
for (const file of ['../x.ttf', '/x.ttf', 'C:\\x.ttf', 'x.exe']) {
	assert.strictEqual(themes.readThemeJson(JSON.stringify({ fonts: { body: { family: 'A', file } } })).errors.length, 1, file);
}

// The scrolling strip: the SDK's numbers are the ones of src/core/scroll.h, and the same cases as tests/test_scroll.cpp ThemeJsonSaysHowItScrolls.
{
	const h = fs.readFileSync(path.join(__dirname, '..', 'src', 'core', 'scroll.h'), 'utf8');
	const num = name => Number(h.match(new RegExp(name + '\\s*=\\s*([0-9.]+)'))[1]);
	assert.strictEqual(themes.SCROLL_DEFAULT_SPEED, num('kDefaultSpeed'));
	assert.strictEqual(themes.SCROLL_MAX_SPEED, num('kMaxSpeed'));
	assert.strictEqual(themes.SCROLL_MAX_LONG, num('kMaxLongSide'));
	assert.strictEqual(themes.SCROLL_MAX_SHORT, num('kMaxShortSide'));
	assert.ok(/kMaxPixels = 16ll \* 1024 \* 1024/.test(h) && themes.SCROLL_MAX_PIXELS === 16 * 1024 * 1024);
	const sp = text => themes.readThemeJson(text);
	assert.deepStrictEqual(sp('{"scroll":{"speed":30}}').scroll, { speed: 30 });
	assert.strictEqual(sp('{"scroll":{"speed":30}}').warnings.length + sp('{"scroll":{"speed":30}}').errors.length, 0);
	assert.deepStrictEqual(sp('{"scroll":{}}').scroll, { speed: 30 });
	assert.deepStrictEqual(sp('{"scroll":{"speed":-45.5}}').scroll, { speed: -45.5 });
	assert.deepStrictEqual(sp('{"scroll":{"speed":99999}}').scroll, { speed: 1000 });
	assert.strictEqual(sp('{"scroll":{"speed":-99999}}').warnings.length, 1);
	for (const bad of ['1e999', '"fast"', '[1]', 'null', 'true', '{}']) {
		const r = sp('{"scroll":{"speed":' + bad + '}}');
		assert.deepStrictEqual(r.scroll, { speed: 30 }, bad);
		assert.strictEqual(r.warnings.length, 1, bad);
	}
	assert.strictEqual(sp('{"scroll":{"speed":30,"image":"x","axis":"y"}}').warnings.length, 2);
	for (const bad of ['30', '"x"', '[]', 'null']) assert.strictEqual(sp('{"scroll":' + bad + '}').scroll, null, bad);
	assert.strictEqual(sp('{"accent":"#d9b44a"}').scroll, null);
	assert.strictEqual(themes.SCROLL_MIN_RECT_SIDE, num('kMinRectSide'));
	// The rect: the same cases as tests/test_scroll.cpp ThemeJsonSaysWhereItScrolls.
	assert.deepStrictEqual(sp('{"scroll":{"speed":30,"rect":[0.25,0.1,0.5,0.8]}}').scroll, { speed: 30, rect: [0.25, 0.1, 0.5, 0.8] });
	assert.strictEqual(sp('{"scroll":{"rect":[0.25,0.1,0.5,0.8]}}').warnings.length, 0);
	assert.deepStrictEqual(sp('{"scroll":{"rect":[-0.1,0,2,1]}}').scroll.rect, [0, 0, 1, 1]);
	assert.strictEqual(sp('{"scroll":{"rect":[-0.1,0,2,1]}}').warnings.length, 1);
	for (const bad of ['[0,0,0,1]', '[0,0,-1,1]', '[0,0,0.001,1]', '[2,0,1,1]', '[0,0,1e999,1]', '[0,0,1]', '[0,0,1,1,1]', '[]', '{}', '"x"', 'null', '5', '["0",0,1,1]', '[null,0,1,1]']) {
		const r = sp('{"scroll":{"speed":30,"rect":' + bad + '}}');
		assert.strictEqual(r.scroll, null, bad);
		assert.strictEqual(r.warnings.length, 1, bad);
	}
	assert.strictEqual(sp('{"scroll":{"rect":[9,9,9,9],"speed":30}}').scroll, null);
	assert.ok(themes.scrollFits(8192, 768) && themes.scrollFits(16384, 1024) && themes.scrollFits(4096, 4096));
	assert.ok(!themes.scrollFits(16385, 768) && !themes.scrollFits(8192, 4097) && !themes.scrollFits(0, 5) && !themes.scrollFits(16384, 1025));
	assert.strictEqual(themes.classifyThemeFile('scroll.jpg'), 'scroll');
	assert.strictEqual(themes.classifyThemeFile('Scroll.PNG'), 'scroll');
}

// The ids and folders: the same cases as tests/test_themes.cpp DeclarationsFollowTheRulesetRules.
const res = themes.resolveThemes([{ id: 'caesar' }, { id: 'Bad Id' }, { id: 'caesar', path: 'themes/other' }, { id: 'escape', path: '../x' }, { id: 'outside', path: 'rulesets/x' },
	{ id: 'night', path: 'themes/dark/night' }, { id: 'dark', path: 'themes/dark' }, { id: 'plain', path: 'Themes\\plain\\' }, { id: '' }]);
assert.deepStrictEqual(res.kept.map(k => [k.id, k.path]), [['caesar', 'themes/caesar'], ['night', 'themes/dark/night'], ['plain', 'themes/plain']]);
assert.strictEqual(res.issues.length, 6);

// Text that cannot be read is told; the default palette is fine.
assert.ok(themes.contrast(themes.PALETTE.text, themes.PALETTE.bg) > 4.5);
assert.ok(themes.contrast(themes.PALETTE.caption, themes.PALETTE.panel) > 4.5);
assert.ok(themes.contrast(0x303030, 0x202020) < 4.5);

// Pictures and fonts are read from their headers.
const png = Buffer.alloc(33);
Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0, 0, 0, 13]).copy(png);
png.write('IHDR', 12, 'latin1');
png.writeUInt32BE(960, 16);
png.writeUInt32BE(212, 20);
assert.deepStrictEqual(themes.imageSize(png), { type: 'png', w: 960, h: 212 });
const jpg = Buffer.from([0xff, 0xd8, 0xff, 0xe0, 0, 4, 0, 0, 0xff, 0xc0, 0, 17, 8, 0x04, 0x38, 0x07, 0x80, 3, 1, 0x22, 0, 2, 0x11, 1, 3, 0x11, 1]);
assert.deepStrictEqual(themes.imageSize(jpg), { type: 'jpeg', w: 1920, h: 1080 });
assert.strictEqual(themes.imageSize(Buffer.from('nothing')), null);
assert.strictEqual(themes.fontFamilies(Buffer.from('not a font at all')), null);

// The real brand typeface of the game, when the repository has it.
const archivo = path.join(__dirname, '..', 'mod', 'typefaces', 'Archivo-SemiBold.ttf');
if (fs.existsSync(archivo)) assert.ok(themes.fontFamilies(fs.readFileSync(archivo)).includes('Archivo SemiBold'));

// The validator on a package with a little of everything wrong.
{
	const os = require('os'), { spawnSync } = require('child_process');
	const root = fs.mkdtempSync(path.join(os.tmpdir(), 'imperivm-theme-'));
	const write = (rel, data) => { fs.mkdirSync(path.dirname(path.join(root, rel)), { recursive: true }); fs.writeFileSync(path.join(root, rel), data); };
	write('mod.json', JSON.stringify({ id: 't', name: 'T', version: '1', authors: ['a'], description: 'd', category: 'Graphics', themes: [
		{ id: 'ok', name: 'Fine' }, { id: 'bad', name: 'Bad', path: 'themes/bad' }, { id: 'Bad Id' }, { id: 'ok' }, { id: 'gone', path: 'themes/gone' }] }));
	write('themes/ok/theme.json', '{"accent":"#d6aa54","colors":{"text":"#222222","bg":"#202020"}}');
	write('themes/bad/theme.json', '{"colors":{"bg":"red","wat":"#ffffff"},"fonts":{"body":{"family":"X","file":"nofile.ttf"}},"extra":1}');
	write('themes/bad/logo.png', Buffer.concat([Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0, 0, 0, 13]), Buffer.from('IHDR'), Buffer.from([0, 0, 0x13, 0x88, 0, 0, 0, 10, 8, 6, 0, 0, 0, 0, 0, 0, 0])]));
	write('themes/bad/isotype.png', 'not a picture');
	write('themes/bad/data/const.ini', '[A]\nB=1\n');
	write('themes/bad/tool.exe', 'MZ');
	write('themes/stray/x.png', 'x');
	// A strip of 20000x100 (over the long side), a scroll key with no picture, and a picture with no key.
	const pngOf = (w, h) => Buffer.concat([Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0, 0, 0, 13]), Buffer.from('IHDR'), (() => { const b = Buffer.alloc(17); b.writeUInt32BE(w, 0); b.writeUInt32BE(h, 4); return b; })()]);
	write('themes/bad/scroll.png', pngOf(20000, 100));
	write('themes/ok/scroll.png', pngOf(8192, 768));
	const r = spawnSync(process.execPath, [path.join(__dirname, '..', 'sdk', 'tools', 'validate-mod.js'), root], { encoding: 'utf8' });
	const out = r.stdout;
	for (const want of [
		'themes[2]: the id "Bad Id" is not valid', 'themes[3]: the id "ok" is used by another theme', 'the folder themes/gone does not exist',
		'"colors.bg": expected a colour', '"colors.wat": not a colour', '"extra": unknown key', '"fonts.body": the file nofile.ttf does not exist',
		'5000x10: the game does not open a picture over 4096', 'not a PNG or JPEG', 'a theme only feeds the interface', 'extension ".exe" is forbidden',
		'"text" on "bg" has a contrast', 'themes/stray/x.png', 'are not inside any theme declared',
		'20000x100: the scrolling strip is read up to 16384', 'scroll.jpg/png is not used: theme.json has no "scroll" key']) {
		assert.ok(out.includes(want), `the validator did not say: ${want}\n${out}`);
	}
	assert.strictEqual(r.status, 1);
	const only = path.join(root, 'themes', 'ok');
	assert.ok(fs.existsSync(only));
	fs.rmSync(root, { recursive: true });
}

console.log('themes: ok');
