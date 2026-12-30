// The pieces of the clans' emblems, drawn for this project but for the figures of icons.js. Shapes and fields are on a canvas of 100 x 120, symbols on one of 100 x 100.
// A shape has its outline, how large a symbol of size 100 is on it and the height of its centre. tools/gen-clan-emblems.js turns them into
// polygons for the game; the ids are part of every clan's emblem code (the server checks them too), so none is ever renamed or removed.
const path = require('path');
const icons = require('./icons.js');
const letters = require('./letters.js');

const n = v => +v.toFixed(1);
const mirror = s => s + `<g transform="translate(100 0) scale(-1 1)">${s}</g>`;

const SHAPES = {
  romano:   ['Roman',   'M12 9 Q50 1 88 9 Q92 60 88 111 Q50 119 12 111 Q8 60 12 9 Z', .64, 60],
  redondo:  ['Iberian',    'M50 12.5 A47.5 47.5 0 0 1 50 107.5 A47.5 47.5 0 0 1 50 12.5 Z', .64, 60],
  galo:     ['Gallic',     'M50 2 C80 4 90 32 90 60 C90 88 80 116 50 118 C20 116 10 88 10 60 C10 32 20 4 50 2 Z', .62, 60],
  germano:  ['Germanic',  'M30 4 L70 4 L92 34 L92 86 L70 116 L30 116 L8 86 L8 34 Z', .66, 60],
  egipcio:  ['Egyptian',  'M12 114 L12 46 C12 18 28 5 50 5 C72 5 88 18 88 46 L88 114 Z', .64, 63],
  punico:   ['Punic',   'M50 6 Q70 14 92 12 Q94 74 50 116 Q6 74 8 12 Q30 14 50 6 Z', .62, 52],
};

const FIELDS = {
  liso:     ['Plain',      () => ''],
  partido:  ['Halved',   c => `<rect x="50" width="50" height="120" fill="${c}"/>`],
  cortado:  ['Split',   c => `<rect y="60" width="100" height="60" fill="${c}"/>`],
  cuartel:  ['Quartered',c => `<path d="M50 0H100V60H50ZM0 60H50V120H0Z" fill="${c}"/>`],
  banda:    ['Bend',     c => `<path d="M-6 14 L20 -10 L106 106 L80 130 Z" fill="${c}"/>`],
  cruz:     ['Cross',      c => `<path d="M39 0H61V49H100V71H61V120H39V71H0V49H39Z" fill="${c}"/>`],
  aspa:     ['Saltire',      c => `<path d="M-6 8 L10 -8 L50 44 L90 -8 L106 8 L64 60 L106 112 L90 128 L50 76 L10 128 L-6 112 L36 60 Z" fill="${c}"/>`],
  palos:    ['Stripes',     c => [0, 2, 4].map(i => `<rect x="${n(14.3 * (i + 1))}" width="14.3" height="120" fill="${c}"/>`).join('')],
  fajas:    ['Bars',     c => [0, 2, 4].map(i => `<rect y="${n(17.1 * (i + 1))}" width="100" height="17.1" fill="${c}"/>`).join('')],
  rayos:    ['Rays',     c => Array.from({ length: 8 }, (_, i) => { const a = i * Math.PI / 4, b = a + Math.PI / 8; return `<path d="M50 60 L${n(50 + 99 * Math.cos(a))} ${n(60 + 99 * Math.sin(a))} L${n(50 + 99 * Math.cos(b))} ${n(60 + 99 * Math.sin(b))}Z" fill="${c}"/>`; }).join('')],
  cheuron:  ['Chevron',    c => `<path d="M50 30 L104 84 V116 L50 62 L-4 116 V84 Z" fill="${c}"/>`],
  orla:     ['Border',      (c, d) => `<path d="${d}" fill="none" stroke="${c}" stroke-width="27"/>`],
};


const BEAST = 0, THING = 1, SHAPE = 2, LETTER = 3;
const around = (count, radius, turn = -90, x = 50, y = 50) => Array.from({ length: count }, (_, i) => { const a = (turn + i * 360 / count) * Math.PI / 180, r = typeof radius === 'function' ? radius(i) : radius; return `${n(x + r * Math.cos(a))} ${n(y + r * Math.sin(a))}`; }).join('L');
const polygon = (count, radius, turn, x, y) => () => `<path d="M${around(count, radius, turn, x, y)}Z"/>`;
const star = (points, inner) => polygon(points * 2, i => i % 2 ? inner : 50);
const hollow = (outer, inner) => () => `<path fill-rule="evenodd" d="${outer}${inner}"/>`;
const solid = d => () => `<path d="${d}"/>`;

// Each is a function of the colour of its details (k); the fill comes from whoever draws it. The third part is its group: the beasts,
// the other figures, the plain shapes to build with, and the letters. An id is in the codes of the emblems already made: it never changes.
const DRAWN = {
  // The same laurel as everywhere in the game: the numbers are those of LaurelLeaves in src/ui/patronui.cpp.
  laurel: ['Laurel', () => {
    const p = v => +v.toFixed(2), r = .36, to = 226, rad = Math.PI / 180;
    const at = (cx, cy, angle, a, b) => `<path transform="translate(${p(cx * 100)} ${p(cy * 100)}) rotate(${p(angle / rad)})" d="M${p(-a * 100)} 0 Q0 ${p(-b * 200)} ${p(a * 100)} 0 Q0 ${p(b * 200)} ${p(-a * 100)} 0Z"/>`;
    let s = '';
    for (let i = 0; i < 7; i++) {
      const t = (104 + i * 20) * rad, k = 1 - i * .035, c = Math.cos(t), q = Math.sin(t), along = Math.atan2(c, -q);
      s += at(.5 + c * (r + .062) - q * .045, .5 + q * (r + .062) + c * .045, along - .62, .098 * k, .037 * k);
      s += at(.5 + c * (r - .052) - q * .05, .5 + q * (r - .052) + c * .05, along + .6, .08 * k, .031 * k);
    }
    const tip = (to + 11) * rad;
    s += at(.5 + r * Math.cos(tip), .5 + r * Math.sin(tip), Math.atan2(Math.cos(tip), -Math.sin(tip)), .085, .031);
    const spot = (deg, far) => `${p(50 + far * Math.cos(deg * rad))} ${p(50 + far * Math.sin(deg * rad))}`;
    return mirror(s + `<path d="M${spot(90, 37.5)} A37.5 37.5 0 0 1 ${spot(to, 36.7)} L${spot(to, 35.3)} A34.5 34.5 0 0 0 ${spot(90, 34.5)}Z"/>`);
  }],
  luna: ['Moon', () => '<path d="M5 30 A46 46 0 1 0 95 30 A46 40 0 0 1 5 30Z"/><circle cx="50" cy="30" r="17"/>'],
  estrella: ['Star', () => { let d = ''; for (let i = 0; i < 16; i++) { const r = i % 2 ? 19 : i % 4 ? 36 : 50, a = i * Math.PI / 8 - Math.PI / 2; d += (i ? 'L' : 'M') + n(50 + r * Math.cos(a)) + ' ' + n(50 + r * Math.sin(a)); } return `<path d="${d}Z"/>`; }],
};
const PLAIN = {
  disco: ['Disc', () => '<circle cx="50" cy="50" r="48"/>', SHAPE],
  aro: ['Ring', () => '<path fill-rule="evenodd" d="M50 2 A48 48 0 0 1 50 98 A48 48 0 0 1 50 2Z M50 15 A35 35 0 0 0 50 85 A35 35 0 0 0 50 15Z"/>', SHAPE],
  rombo: ['Lozenge', () => '<path d="M50 0 L92 50 L50 100 L8 50Z"/>', SHAPE],
  barra: ['Bar', () => '<rect x="0" y="42" width="100" height="16"/>', SHAPE],
  triangulo: ['Triangle', () => '<path d="M50 6 L98 90 H2Z"/>', SHAPE],
  cuadro: ['Square', () => '<rect x="8" y="8" width="84" height="84"/>', SHAPE],
  redondeado: ['Rounded square', () => '<rect x="8" y="8" width="84" height="84" rx="22"/>', SHAPE],
  pildora: ['Pill', () => '<rect x="0" y="30" width="100" height="40" rx="20"/>', SHAPE],
  semicirculo: ['Half disc', solid('M0 75A50 50 0 0 1 100 75Z'), SHAPE],
  cuarto: ['Quarter disc', solid('M10 10A80 80 0 0 1 90 90H10Z'), SHAPE],
  trescuartos: ['Three quarters', solid('M50 50V2A48 48 0 1 0 98 50Z'), SHAPE],
  creciente: ['Crescent', solid('M68 5.5A48 48 0 1 0 68 94.5A50 50 0 0 1 68 5.5Z'), SHAPE],
  arofino: ['Thin ring', hollow('M50 2A48 48 0 0 1 50 98A48 48 0 0 1 50 2Z', 'M50 8A42 42 0 0 0 50 92A42 42 0 0 0 50 8Z'), SHAPE],
  arco: ['Arch', solid('M2 75A48 48 0 0 1 98 75H78A28 28 0 0 0 22 75Z'), SHAPE],
  cuartoaro: ['Quarter ring', solid('M10 10A80 80 0 0 1 90 90H64A54 54 0 0 0 10 36Z'), SHAPE],
  almendra: ['Leaf', solid('M50 0Q104 50 50 100Q-4 50 50 0Z'), SHAPE],
  gota: ['Drop', solid('M50 0C60 26 84 42 84 66A34 33 0 0 1 16 66C16 42 40 26 50 0Z'), SHAPE],
  corazon: ['Heart', solid('M50 95C16 68 2 50 2 31C2 15 14 6 26 6C37 6 46 13 50 23C54 13 63 6 74 6C86 6 98 15 98 31C98 50 84 68 50 95Z'), SHAPE],
  escuadra: ['Right triangle', solid('M8 8L92 92H8Z'), SHAPE],
  curva: ['Inner curve', solid('M8 8A84 84 0 0 0 92 92H8Z'), SHAPE],
  trapecio: ['Trapezium', solid('M26 20H74L98 80H2Z'), SHAPE],
  romboide: ['Slanted bar', solid('M30 20H100L70 80H0Z'), SHAPE],
  pentagono: ['Pentagon', polygon(5, 50, -90, 50, 54), SHAPE],
  hexagono: ['Hexagon', polygon(6, 50), SHAPE],
  octogono: ['Octagon', polygon(8, 50, -67.5), SHAPE],
  marco: ['Square frame', hollow('M8 8H92V92H8Z', 'M20 20V80H80V20Z'), SHAPE],
  triangulomarco: ['Triangle frame', hollow('M50 6L98 90H2Z', 'M50 30L22.5 78H77.5Z'), SHAPE],
  rombomarco: ['Lozenge frame', hollow('M50 0L92 50L50 100L8 50Z', 'M50 19L24 50L50 81L76 50Z'), SHAPE],
  hexagonomarco: ['Hexagon frame', () => `<path fill-rule="evenodd" d="M${around(6, 50)}ZM${around(6, 36)}Z"/>`, SHAPE],
  estrella4: ['Four-pointed star', star(4, 15), SHAPE],
  estrella5: ['Five-pointed star', star(5, 20), SHAPE],
  estrella6: ['Six-pointed star', star(6, 28.9), SHAPE],
  estrella12: ['Burst', star(12, 36), SHAPE],
  cruz: ['Cross', solid('M36 2H64V36H98V64H64V98H36V64H2V36H36Z'), SHAPE],
  equis: ['X', () => '<path transform="rotate(45 50 50)" d="M39 -4H61V39H104V61H61V104H39V61H-4V39H39Z"/>', SHAPE],
  cruzpatada: ['Flared cross', () => '<path d="M50 50L26 2H74L50 50L98 26V74L50 50L74 98H26L50 50L2 74V26Z"/><circle cx="50" cy="50" r="9"/>', SHAPE],
  flecha: ['Arrow', solid('M50 2L90 46H64V98H36V46H10Z'), SHAPE],
  galon: ['Chevron', solid('M50 14L98 60V90L50 44L2 90V60Z'), SHAPE],
  angulo: ['Corner', solid('M8 8H32V68H92V92H8Z'), SHAPE],
  engranaje: ['Gear', () => { let d = ''; for (let i = 0; i < 10; i++) d += [[-9, 38], [-5.5, 50], [5.5, 50], [9, 38]].map(([a, r], k) => { const t = (i * 36 - 90 + a) * Math.PI / 180; return (i || k ? 'L' : 'M') + n(50 + r * Math.cos(t)) + ' ' + n(50 + r * Math.sin(t)); }).join(''); return `<path fill-rule="evenodd" d="${d}ZM50 34A16 16 0 0 0 50 66A16 16 0 0 0 50 34Z"/>`; }, SHAPE],
  escudo: ['Shield', solid('M8 4H92V46C92 74 72 90 50 99C28 90 8 74 8 46Z'), SHAPE],
  cinta: ['Ribbon', solid('M0 32H100L86 50L100 68H0L14 50Z'), SHAPE],
  onda: ['Wave', solid('M0 42Q12.5 20 25 42Q37.5 64 50 42Q62.5 20 75 42Q87.5 64 100 42V60Q87.5 82 75 60Q62.5 38 50 60Q37.5 82 25 60Q12.5 38 0 60Z'), SHAPE],
  zigzag: ['Zigzag', solid('M0 51L16.7 27L33.3 51L50 27L66.7 51L83.3 27L100 51V73L83.3 49L66.7 73L50 49L33.3 73L16.7 49L0 73Z'), SHAPE],
  espiral: ['Spiral', () => '<path d="M50 50A8 8 0 0 1 66 50A16 16 0 0 1 34 50A24 24 0 0 1 82 50A32 32 0 0 1 18 50A38 38 0 0 1 94 50" fill="none" stroke="currentColor" stroke-width="8"/>', SHAPE],
  rayas: ['Lines', solid('M2 8H98V24H2ZM2 42H98V58H2ZM2 76H98V92H2Z'), SHAPE],
  puntos: ['Dots', () => [17, 50, 83].map(y => [17, 50, 83].map(x => `<circle cx="${x}" cy="${y}" r="12"/>`).join('')).join(''), SHAPE],
  damero: ['Chequers', () => `<path d="${Array.from({ length: 8 }, (_, i) => { const y = i >> 1, x = (i % 2) * 2 + y % 2; return `M${2 + 24 * x} ${2 + 24 * y}h24v24h-24Z`; }).join('')}"/>`, SHAPE],
  almenas: ['Battlements', solid('M0 22H20V46H40V22H60V46H80V22H100V80H0Z'), SHAPE],
  greca: ['Greek key', () => '<path d="M0 77H45V23H11V57H28V42M45 77H95V23H61V57H78V42" fill="none" stroke="currentColor" stroke-width="8"/>', SHAPE],
};
// The figures in the order they are offered, each from DRAWN or, else, from icons.js.
const BEASTS = [
  'aguila', 'halcon', 'cabezaaguila', 'cuervo', 'buho', 'paloma', 'lobo', 'aullido', 'leon', 'dientesable', 'tigre', 'lince',
  'oso', 'zorro', 'toro', 'bisonte', 'jabali', 'colmillos', 'ciervo', 'carnero', 'cabra', 'caballo', 'corcel', 'elefante',
  'elefanteguerra', 'cocodrilo', 'gallo', 'serpiente', 'cobra', 'escorpion', 'escarabajo', 'arana', 'abeja', 'delfin', 'pulpo', 'tortuga',
  'pegaso', 'unicornio', 'grifo', 'dragon', 'guiverno', 'dosdragones', 'hidra', 'minotauro', 'centauro', 'medusa', 'esfinge', 'esfingeegipcia',
  'anubis', 'horus', 'sirena',
];
const THINGS = [
  'casco', 'cascoespartano', 'cascocenturion', 'cascogalo', 'espartano', 'barbaro', 'espadas', 'espadasescudo', 'gladius', 'espadaalada', 'dagas', 'hacha',
  'hachas', 'martillo', 'mangual', 'arcoflechas', 'lanzas', 'tridente', 'escudoromano', 'escudoalado', 'catapulta', 'trirreme', 'carro', 'caballotroya',
  'ancla', 'rayo', 'relampagos', 'sol', 'solcara', 'luna', 'lunahalcon', 'estrella', 'llama', 'antorcha', 'torre', 'castillo',
  'templo', 'columna', 'coliseo', 'corona', 'coronareina', 'laurel', 'ala', 'alas', 'ankh', 'ojohorus', 'trisquel', 'triquetra',
  'calavera', 'reycalavera', 'puno', 'zarpazo', 'lirio', 'roble', 'hojaroble', 'olivo', 'trigo', 'uvas', 'rosa', 'loto',
  'lira', 'anfora', 'balanza', 'asclepio', 'carnyx', 'herradura', 'rueda', 'estandarte', 'cruzhierro', 'mascaras',
];
const SYMBOLS = {};
for (const [list, group] of [[BEASTS, BEAST], [THINGS, THING]]) for (const id of list) SYMBOLS[id] = DRAWN[id] ? [...DRAWN[id], group] : [icons[id].label, solid(icons[id].d), group];
for (const [id, piece] of Object.entries(PLAIN)) {
  if (SYMBOLS[id]) throw new Error('twice: ' + id);
  SYMBOLS[id] = piece;
}
// The letters, by the id each has in a code.
const TYPE = letters(path.join(__dirname, '..', '..', 'mod', 'typefaces', 'LeagueGothic.ttf'), 'ABCDEFGHIJKLMNÑOPQRSTUVWXYZ0123456789');
for (const [letter, d] of TYPE) SYMBOLS[letter === 'Ñ' ? 'lnn' : (letter < 'A' ? 'n' : 'l') + letter.toLowerCase()] = [letter, solid(d), LETTER];

module.exports = { SHAPES, FIELDS, SYMBOLS };
