// What validate-mod.js needs to check a theme (mod.json "themes", see themes.md). The rules are the game's: src/mods/themes.cpp reads the same files,
// and tests/test_themes.js fails when the colours below are not the ones of src/core/palette.h.
'use strict';
// The colours of the interface and the value each has with no theme: the names a theme.json may set.
const PALETTE = {
	bg: 0x121110, panel: 0x181513, raised: 0x1c1917, selected: 0x211c1a, field: 0x1f1b19, button: 0x2a2624, buttonHover: 0x38332f, shadow: 0x080807,
	hairline: 0x2a2725, edge: 0x33302d, lineStrong: 0x3a3532, edgeHot: 0x5a5550,
	text: 0xf1eee8, body: 0xd9d6cf, textDim: 0xbdbbb4, caption: 0x9e9b94, disabled: 0x6f6b66, onRed: 0xffffff, onLight: 0x121110,
	red: 0xc4161c, redPressed: 0x9c1016, redText: 0xe3474c, redLocked: 0x6e161a,
	ok: 0x8cc878, bad: 0xe3474c, warn: 0xe6be5a,
	well: 0x221e1b, wellHover: 0x2e2925, wellOn: 0x3a332e,
};
// The typefaces a theme may change.
const FONT_ROLES = ['body', 'ui', 'uiStrong', 'display'];
const THEME_KEYS = ['accent', 'colors', 'fonts', 'scroll', 'description', '$schema'];
// The scrolling main-menu strip (theme.json "scroll"): the rules of src/core/scroll.h.
const SCROLL_DEFAULT_SPEED = 30, SCROLL_MAX_SPEED = 1000;
// A rect of the strip (fractions of the backdrop picture) is cut to the picture and needs this much of it on each side (core/scroll.h kMinRectSide).
const SCROLL_MIN_RECT_SIDE = 0.01;
const SCROLL_MAX_LONG = 16384, SCROLL_MAX_SHORT = 4096, SCROLL_MAX_PIXELS = 16 * 1024 * 1024;
const THEME_JSON_MAX = 64 * 1024;
const IMAGE_MAX_PIXELS = 4096;
const IMAGE_MAX_BYTES = 16 << 20;
const ID_RE = /^[a-z0-9_-]{1,24}$/;
const IMAGES = { 'logo.png': 'logo', 'isotype.png': 'isotype', 'backdrop.jpg': 'backdrop', 'backdrop.png': 'backdrop', 'scroll.jpg': 'scroll', 'scroll.png': 'scroll' };

// The "rect" of a scroll (src/core/scroll.h SafeRect): [x, y, w, h] as fractions of the picture, cut to it; null when it is not usable.
function scrollRect(v) {
	if (!Array.isArray(v) || v.length !== 4 || !v.every(n => typeof n === 'number' && Number.isFinite(n))) return null;
	const [x, y, w, h] = v;
	if (w <= 0 || h <= 0) return null;
	const x0 = Math.max(0, x), y0 = Math.max(0, y), x1 = Math.min(1, x + w), y1 = Math.min(1, y + h);
	if (!(x1 - x0 >= SCROLL_MIN_RECT_SIDE) || !(y1 - y0 >= SCROLL_MIN_RECT_SIDE)) return null;
	return { rect: [x0, y0, x1 - x0, y1 - y0], cut: x < 0 || y < 0 || x + w > 1 || y + h > 1 };
}

// Whether a picture of w x h fits the strip's limits (src/core/scroll.h PictureFits).
const scrollFits = (w, h) => w > 0 && h > 0 && Math.max(w, h) <= SCROLL_MAX_LONG && Math.min(w, h) <= SCROLL_MAX_SHORT && w * h <= SCROLL_MAX_PIXELS;

function parseColor(text) {
	return typeof text === 'string' && /^#[0-9a-fA-F]{6}$/.test(text) ? parseInt(text.slice(1), 16) : null;
}

const channels = rgb => [(rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255];
const join = c => (c[0] << 16) | (c[1] << 8) | c[2];

// The red family an accent sets (the same arithmetic as src/mods/themes.cpp ThemeAccentColors).
function accentColors(rgb) {
	const c = channels(rgb);
	return {
		red: rgb,
		redPressed: join(c.map(v => Math.floor(v * 80 / 100))),
		redLocked: join(c.map(v => Math.floor(v * 55 / 100))),
		redText: join(c.map(v => v + Math.floor((255 - v) * 30 / 100))),
	};
}

function luminance(rgb) {
	const [r, g, b] = channels(rgb).map(v => {
		const s = v / 255;
		return s <= 0.03928 ? s / 12.92 : Math.pow((s + 0.055) / 1.055, 2.4);
	});
	return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

function contrast(a, b) {
	const la = luminance(a), lb = luminance(b);
	return (Math.max(la, lb) + 0.05) / (Math.min(la, lb) + 0.05);
}

// The colours a theme.json ends up with (what the game does): the defaults, the accent, then the named ones. Also reports the mistakes.
function readThemeJson(text) {
	const out = { errors: [], warnings: [], colors: Object.assign({}, PALETTE), fonts: {}, files: [], set: new Set(), scroll: null };
	let j;
	try { j = JSON.parse(text.replace(/^\uFEFF/, '')); } catch (e) { out.errors.push('theme.json is not valid JSON: ' + e.message); return out; }
	if (!j || typeof j !== 'object' || Array.isArray(j)) { out.errors.push('theme.json has to be a JSON object'); return out; }
	const named = {};
	for (const [key, v] of Object.entries(j)) {
		if (!THEME_KEYS.includes(key)) { out.warnings.push(`"${key}": unknown key, the game ignores it`); continue; }
		if (key === 'accent') {
			const rgb = parseColor(v);
			if (rgb === null) { out.errors.push('"accent": expected a colour like "#c4161c"'); continue; }
			const a = accentColors(rgb);
			Object.assign(out.colors, a);
			out.colors.bad = a.redText;
			for (const n of Object.keys(a)) out.set.add(n);
			out.set.add('bad');
		}
		else if (key === 'colors') {
			if (!v || typeof v !== 'object' || Array.isArray(v)) { out.errors.push('"colors": expected an object of colour names'); continue; }
			for (const [name, value] of Object.entries(v)) {
				if (!(name in PALETTE)) { out.warnings.push(`"colors.${name}": not a colour of the interface (see themes.md), the game ignores it`); continue; }
				const rgb = parseColor(value);
				if (rgb === null) { out.errors.push(`"colors.${name}": expected a colour like "#c4161c"`); continue; }
				named[name] = rgb;
			}
		}
		else if (key === 'fonts') {
			if (!v || typeof v !== 'object' || Array.isArray(v)) { out.errors.push('"fonts": expected an object with body, ui, uiStrong or display'); continue; }
			for (const [role, f] of Object.entries(v)) {
				if (!FONT_ROLES.includes(role)) { out.warnings.push(`"fonts.${role}": not a typeface of the interface (${FONT_ROLES.join(', ')}), the game ignores it`); continue; }
				if (!f || typeof f !== 'object' || typeof f.family !== 'string' || !f.family || f.family.length > 31) { out.errors.push(`"fonts.${role}": needs a "family" of up to 31 characters`); continue; }
				if (f.file !== undefined) {
					const p = typeof f.file === 'string' ? f.file.replace(/\\/g, '/') : '';
					if (!p || p.startsWith('/') || /^[a-zA-Z]:/.test(p) || p.split('/').some(c => !c || c === '.' || c === '..') || !/\.(ttf|otf)$/i.test(p)) {
						out.errors.push(`"fonts.${role}": "file" has to be a .ttf or .otf inside the theme's folder`);
						continue;
					}
				}
				out.fonts[role] = { family: f.family, file: f.file };
			}
		}
		else if (key === 'scroll') {
			if (!v || typeof v !== 'object' || Array.isArray(v)) { out.warnings.push('"scroll": expected an object like {"speed": 30}, the game ignores it'); continue; }
			out.scroll = { speed: SCROLL_DEFAULT_SPEED };
			let rectBad = false;
			for (const [k, value] of Object.entries(v)) {
				if (k === 'rect') {
					const r = scrollRect(value);
					if (!r) {
						out.warnings.push('"scroll.rect": expected [x, y, width, height] as fractions of the backdrop picture, at least 0.01 each and inside it; the game turns the scroll off and shows the backdrop still');
						rectBad = true;
					}
					else {
						out.scroll.rect = r.rect;
						if (r.cut) out.warnings.push('"scroll.rect": the part outside the backdrop picture is cut');
					}
					continue;
				}
				if (k !== 'speed') { out.warnings.push(`"scroll.${k}": unknown key, the game ignores it`); continue; }
				if (typeof value !== 'number' || !Number.isFinite(value)) { out.warnings.push(`"scroll.speed": expected a number of pixels a second; the game uses ${SCROLL_DEFAULT_SPEED}`); continue; }
				out.scroll.speed = Math.max(-SCROLL_MAX_SPEED, Math.min(SCROLL_MAX_SPEED, value));
				if (out.scroll.speed !== value) out.warnings.push(`"scroll.speed": cut to ${SCROLL_MAX_SPEED} pixels a second, either way`);
			}
			if (rectBad) out.scroll = null;
		}
	}
	Object.assign(out.colors, named);
	for (const n of Object.keys(named)) out.set.add(n);
	if ('redText' in named && !('bad' in named)) { out.colors.bad = out.colors.redText; out.set.add('bad'); }
	return out;
}

// The size of a PNG or JPEG without decoding it; null when it is neither.
function imageSize(buf) {
	if (buf.length > 24 && buf.readUInt32BE(0) === 0x89504e47 && buf.toString('latin1', 12, 16) === 'IHDR') return { type: 'png', w: buf.readUInt32BE(16), h: buf.readUInt32BE(20) };
	if (buf.length > 4 && buf[0] === 0xff && buf[1] === 0xd8) {
		let pos = 2;
		while (pos + 9 < buf.length) {
			if (buf[pos] !== 0xff) { pos++; continue; }
			const marker = buf[pos + 1];
			if (marker === 0xff) { pos++; continue; }
			if (marker >= 0xc0 && marker <= 0xcf && ![0xc4, 0xc8, 0xcc].includes(marker)) return { type: 'jpeg', w: buf.readUInt16BE(pos + 7), h: buf.readUInt16BE(pos + 5) };
			if (marker === 0xd8 || marker === 0x01 || (marker >= 0xd0 && marker <= 0xd7)) { pos += 2; continue; }
			pos += 2 + buf.readUInt16BE(pos + 2);
		}
	}
	return null;
}

// The family names a font file declares (the "name" table: id 1, which is what Windows' GDI looks a family up by, and id 16); null when it is not a font.
function fontFamilies(buf) {
	if (buf.length < 12) return null;
	const tag = buf.toString('latin1', 0, 4);
	if (!['\0\u0001\0\0', 'OTTO', 'true'].includes(tag)) return null;
	const tables = buf.readUInt16BE(4);
	for (let i = 0; i < tables; i++) {
		const e = 12 + i * 16;
		if (e + 16 > buf.length) return null;
		if (buf.toString('latin1', e, e + 4) !== 'name') continue;
		const base = buf.readUInt32BE(e + 8);
		if (base + 6 > buf.length) return null;
		const count = buf.readUInt16BE(base + 2), strings = base + buf.readUInt16BE(base + 4);
		const names = new Set();
		for (let r = 0; r < count; r++) {
			const rec = base + 6 + r * 12;
			if (rec + 12 > buf.length) break;
			const platform = buf.readUInt16BE(rec), id = buf.readUInt16BE(rec + 6), len = buf.readUInt16BE(rec + 8), off = strings + buf.readUInt16BE(rec + 10);
			if ((id !== 1 && id !== 16) || off + len > buf.length) continue;
			const raw = buf.slice(off, off + len);
			if (platform === 3 || platform === 0) names.add(Buffer.from(raw).swap16().toString('utf16le'));
			else if (platform === 1) names.add(raw.toString('latin1'));
		}
		return [...names];
	}
	return null;
}

// The ids and folders of mod.json "themes" (the rules of mods/themes.cpp ThemeResolve).
function resolveThemes(entries) {
	const kept = [], issues = [];
	entries.forEach((o, i) => {
		const e = o && typeof o === 'object' && !Array.isArray(o) ? o : {};
		const id = e.id;
		if (typeof id !== 'string' || !ID_RE.test(id)) { issues.push({ i, msg: `the id "${id}" is not valid (lowercase letters, digits, - and _; up to 24)` }); return; }
		if (kept.some(k => k.id === id)) { issues.push({ i, msg: `the id "${id}" is used by another theme` }); return; }
		const p = (typeof e.path === 'string' && e.path ? e.path : 'themes/' + id).replace(/\\/g, '/').toLowerCase().replace(/^\/+/, '').replace(/\/+$/, '');
		if (!p.startsWith('themes/') || p.split('/').some(c => !c || c === '.' || c === '..' || /[<>:"|?*]/.test(c))) {
			issues.push({ i, msg: `"${id}": the path "${e.path}" has to be a folder inside themes/` });
			return;
		}
		const clash = kept.find(k => k.path === p || k.path.startsWith(p + '/') || p.startsWith(k.path + '/'));
		if (clash) { issues.push({ i, msg: `"${id}": its folder ${p} overlaps the one of "${clash.id}" (${clash.path}): themes cannot be inside one another` }); return; }
		kept.push({ id, path: p, i, entry: e });
	});
	return { kept, issues };
}

// What a file inside a theme folder is for. 'document' files are only documentation; 'game' ones would belong to the game and are never read from here.
function classifyThemeFile(rel) {
	const lower = rel.toLowerCase();
	if (lower === 'theme.json') return 'theme';
	if (IMAGES[lower]) return IMAGES[lower];
	if (/\.(ttf|otf)$/.test(lower)) return 'font';
	if (/\.(txt|md|pdf|html|htm|rtf)$/.test(lower) && !lower.includes('/')) return 'document';
	if (/\.(xml|ini|vs|bfhp|pak|rle|mmp|ent|pass|wav|ogg|mp3|avi|wmv|bik|dat|loc|sgt|dls|sty|tga|bmp|fnt)$/.test(lower)) return 'game';
	return 'other';
}

module.exports = { SCROLL_MIN_RECT_SIDE, scrollRect, SCROLL_DEFAULT_SPEED, SCROLL_MAX_SPEED, SCROLL_MAX_LONG, SCROLL_MAX_SHORT, SCROLL_MAX_PIXELS, scrollFits, PALETTE, FONT_ROLES, THEME_KEYS, THEME_JSON_MAX, IMAGE_MAX_PIXELS, IMAGE_MAX_BYTES, parseColor, accentColors, contrast, readThemeJson, imageSize, fontFamilies, resolveThemes, classifyThemeFile };
