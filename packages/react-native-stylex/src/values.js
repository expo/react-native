/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @noflow
 * @format
 */

/* eslint-disable no-bitwise -- colors are packed into 32-bit integers */

'use strict';

/**
 * CSS values in StyleX styles, lowered to the values React Native's props
 * parse. Plain JavaScript in CommonJS so the build-time compiler (Node) and the
 * runtime (Hermes) load the same file.
 *
 * A value either lowers here to a constant, or it depends on something only the
 * native side knows when the view commits: a custom property (`var()`), the
 * color scheme (`light-dark()`), the viewport (`vw`, `vh`) or the element's
 * font size (`em` without a `fontSize` beside it). Those stay strings, which
 * the native style resolver finishes; `isNativeExpression` tells them apart.
 */

const normalizeColor = require('@react-native/normalize-colors');

// The CSS initial root font size, which `rem` is relative to
const ROOT_FONT_SIZE = 16;

const NUMBER = /^[+-]?(?:\d+\.?\d*|\.\d+)(?:e[+-]?\d+)?$/i;
const DIMENSION = /^([+-]?(?:\d+\.?\d*|\.\d+)(?:e[+-]?\d+)?)([a-z%]+)$/i;

// Units the native resolver converts against the viewport or the element
const NATIVE_UNITS = new Set([
  'vw',
  'vh',
  'vmin',
  'vmax',
  'svw',
  'svh',
  'lvw',
  'lvh',
  'dvw',
  'dvh',
  'cqw',
  'cqh',
  'cqi',
  'cqb',
  'cqmin',
  'cqmax',
  'em',
]);

// Absolute length units in CSS pixels (css-values-4 §6.2)
const ABSOLUTE_UNITS = {
  px: 1,
  cm: 96 / 2.54,
  mm: 96 / 25.4,
  q: 96 / 101.6,
  in: 96,
  pc: 16,
  pt: 4 / 3,
};

/**
 * Whether a string is finished on the native side: it names a custom property,
 * depends on the color scheme, or uses a unit relative to the viewport or the
 * element's font size.
 */
function isNativeExpression(value) {
  if (typeof value !== 'string') {
    return false;
  }
  if (value.includes('var(') || value.includes('light-dark(')) {
    return true;
  }
  return /(?:^|[\s(,*/+-])[+-]?(?:\d+\.?\d*|\.\d+)(?:vw|vh|vmin|vmax|svw|svh|lvw|lvh|dvw|dvh|cqw|cqh|cqi|cqb|cqmin|cqmax|em)\b/i.test(
    value,
  );
}

/**
 * A length in CSS pixels, or null when the string is not a constant length.
 * `em` resolves only against a known font size.
 */
function parseLength(text, fontSize) {
  const value = text.trim();
  if (NUMBER.test(value)) {
    return Number(value);
  }
  const match = DIMENSION.exec(value);
  if (match == null) {
    return null;
  }
  const amount = Number(match[1]);
  const unit = match[2].toLowerCase();
  if (unit in ABSOLUTE_UNITS) {
    return amount * ABSOLUTE_UNITS[unit];
  }
  if (unit === 'rem') {
    return amount * ROOT_FONT_SIZE;
  }
  if (unit === 'em' && typeof fontSize === 'number') {
    return amount * fontSize;
  }
  return null;
}

// --- calc() -----------------------------------------------------------------

/**
 * Folds `calc()`, `min()`, `max()` and `clamp()` over constants. Returns the
 * value as a number of pixels, a percentage string when every term is a
 * percentage, or null when the expression mixes in something only layout or
 * the native side can answer (`50% - 8px`, `var()`, `vw`).
 */
function foldMath(text, fontSize) {
  const parser = {source: text, position: 0, fontSize};
  const result = parseSum(parser);
  skipSpace(parser);
  if (result == null || parser.position !== parser.source.length) {
    return null;
  }
  return result;
}

function skipSpace(parser) {
  while (
    parser.position < parser.source.length &&
    /\s/.test(parser.source[parser.position])
  ) {
    parser.position++;
  }
}

// A term is {value, unit} with unit 'px', '%' or '' (a bare number)
function parseSum(parser) {
  let left = parseProduct(parser);
  while (left != null) {
    skipSpace(parser);
    const operator = parser.source[parser.position];
    if (operator !== '+' && operator !== '-') {
      break;
    }
    parser.position++;
    const right = parseProduct(parser);
    if (right == null || right.unit !== left.unit) {
      return null;
    }
    left = {
      value:
        operator === '+' ? left.value + right.value : left.value - right.value,
      unit: left.unit,
    };
  }
  return left;
}

function parseProduct(parser) {
  let left = parseTerm(parser);
  while (left != null) {
    skipSpace(parser);
    const operator = parser.source[parser.position];
    if (operator !== '*' && operator !== '/') {
      break;
    }
    parser.position++;
    const right = parseTerm(parser);
    if (right == null) {
      return null;
    }
    if (operator === '*') {
      if (left.unit !== '' && right.unit !== '') {
        return null;
      }
      left = {value: left.value * right.value, unit: left.unit || right.unit};
    } else {
      if (right.unit !== '' || right.value === 0) {
        return null;
      }
      left = {value: left.value / right.value, unit: left.unit};
    }
  }
  return left;
}

function parseTerm(parser) {
  skipSpace(parser);
  const rest = parser.source.slice(parser.position);
  const fn = /^(calc|min|max|clamp)?\(/i.exec(rest);
  if (fn != null) {
    parser.position += fn[0].length;
    const name = (fn[1] ?? 'calc').toLowerCase();
    const args = [];
    while (true) {
      const arg = parseSum(parser);
      if (arg == null) {
        return null;
      }
      args.push(arg);
      skipSpace(parser);
      const next = parser.source[parser.position];
      parser.position++;
      if (next === ')') {
        break;
      }
      if (next !== ',') {
        return null;
      }
    }
    if (args.some(arg => arg.unit !== args[0].unit)) {
      return null;
    }
    const values = args.map(arg => arg.value);
    switch (name) {
      case 'calc':
        return args.length === 1 ? args[0] : null;
      case 'min':
        return {value: Math.min(...values), unit: args[0].unit};
      case 'max':
        return {value: Math.max(...values), unit: args[0].unit};
      case 'clamp':
        return args.length === 3
          ? {
              value: Math.max(values[0], Math.min(values[1], values[2])),
              unit: args[0].unit,
            }
          : null;
    }
    return null;
  }
  const number = /^[+-]?(?:\d+\.?\d*|\.\d+)(?:e[+-]?\d+)?([a-z%]*)/i.exec(rest);
  if (number == null) {
    return null;
  }
  parser.position += number[0].length;
  const unit = number[1].toLowerCase();
  if (unit === '') {
    return {value: parseFloat(number[0]), unit: ''};
  }
  if (unit === '%') {
    return {value: parseFloat(number[0]), unit: '%'};
  }
  const length = parseLength(number[0], parser.fontSize);
  return length == null ? null : {value: length, unit: 'px'};
}

/**
 * Replaces every foldable math function in `text`. Returns null when one of
 * them cannot be folded and the text holds nothing the native side finishes.
 */
function foldMathFunctions(text, fontSize) {
  let result = text;
  let cursor = 0;
  while (true) {
    const call = findFunction(result, /(?:calc|min|max|clamp)\(/gi, cursor);
    if (call == null) {
      return result;
    }
    const folded = foldMath(result.slice(call.start, call.end + 1), fontSize);
    if (folded == null) {
      if (isNativeExpression(result)) {
        // Finished natively once the custom properties are known
        cursor = call.end + 1;
        continue;
      }
      return null;
    }
    const replacement =
      folded.unit === '%'
        ? `${round(folded.value)}%`
        : `${round(folded.value)}px`;
    result =
      result.slice(0, call.start) + replacement + result.slice(call.end + 1);
    cursor = call.start + replacement.length;
  }
}

function findFunction(text, pattern, from) {
  pattern.lastIndex = from;
  const match = pattern.exec(text);
  if (match == null) {
    return null;
  }
  const start = match.index;
  let depth = 0;
  for (let i = start + match[0].length - 1; i < text.length; i++) {
    if (text[i] === '(') {
      depth++;
    } else if (text[i] === ')') {
      depth--;
      if (depth === 0) {
        return {start, end: i, name: match[0].slice(0, -1).toLowerCase()};
      }
    }
  }
  return null;
}

function round(value) {
  return Math.round(value * 10000) / 10000;
}

// --- Lists ------------------------------------------------------------------

/** Splits at top-level occurrences of `separator` (a comma or whitespace). */
function splitTopLevel(text, separator) {
  const parts = [];
  let depth = 0;
  let quote = null;
  let current = '';
  for (let i = 0; i < text.length; i++) {
    const ch = text[i];
    if (quote != null) {
      current += ch;
      if (ch === quote) {
        quote = null;
      }
      continue;
    }
    if (ch === '"' || ch === "'") {
      quote = ch;
      current += ch;
      continue;
    }
    if (ch === '(') {
      depth++;
    } else if (ch === ')') {
      depth--;
    }
    const isSeparator =
      depth === 0 && (separator === ',' ? ch === ',' : /\s/.test(ch));
    if (isSeparator) {
      if (separator === ',' || current !== '') {
        parts.push(separator === ',' ? current.trim() : current);
      }
      current = '';
      continue;
    }
    current += ch;
  }
  if (separator === ',' || current !== '') {
    parts.push(separator === ',' ? current.trim() : current);
  }
  return parts;
}

// --- Colors -----------------------------------------------------------------

/**
 * Parses a CSS color (css-color-4) to sRGB channels in [0, 1] with alpha.
 * Colors outside sRGB are clipped, since React Native's colors are sRGB.
 * Returns null for anything else, `currentcolor` included.
 */
function parseColor(text) {
  const value = text.trim().toLowerCase();
  if (value === '' || value === 'currentcolor') {
    return null;
  }
  const fn = /^([a-z-]+)\((.*)\)$/s.exec(value);
  if (fn != null) {
    const name = fn[1];
    if (name === 'color-mix') {
      return colorMix(fn[2]);
    }
    if (
      name === 'lab' ||
      name === 'lch' ||
      name === 'oklab' ||
      name === 'oklch' ||
      name === 'color'
    ) {
      return parseWideColor(name, fn[2]);
    }
  }
  const packed = normalizeColor(value);
  if (packed == null) {
    return null;
  }
  // normalize-colors packs 0xRRGGBBAA
  return {
    r: ((packed >>> 24) & 0xff) / 255,
    g: ((packed >>> 16) & 0xff) / 255,
    b: ((packed >>> 8) & 0xff) / 255,
    a: (packed & 0xff) / 255,
  };
}

function parseWideColor(name, body) {
  const [channelText, alphaText] = body.split('/').map(part => part.trim());
  const parts = splitTopLevel(channelText, ' ');
  let space = name;
  if (name === 'color') {
    space = parts.shift();
  }
  if (parts.length !== 3) {
    return null;
  }
  const channel = (part, percentScale) => {
    if (part === 'none') {
      return 0;
    }
    if (part.endsWith('%')) {
      return (parseFloat(part) / 100) * percentScale;
    }
    if (part.endsWith('deg')) {
      return parseFloat(part);
    }
    if (part.endsWith('turn')) {
      return parseFloat(part) * 360;
    }
    if (part.endsWith('rad')) {
      return (parseFloat(part) * 180) / Math.PI;
    }
    const number = parseFloat(part);
    return Number.isNaN(number) ? null : number;
  };
  const alpha =
    alphaText == null
      ? 1
      : alphaText.endsWith('%')
        ? parseFloat(alphaText) / 100
        : parseFloat(alphaText);
  let rgb;
  switch (space) {
    case 'lab': {
      const l = channel(parts[0], 100);
      const a = channel(parts[1], 125);
      const b = channel(parts[2], 125);
      rgb = xyz50ToSrgb(labToXyz50(l, a, b));
      break;
    }
    case 'lch': {
      const l = channel(parts[0], 100);
      const c = channel(parts[1], 150);
      const h = channel(parts[2], 1);
      rgb = xyz50ToSrgb(labToXyz50(...polarToRect(l, c, h)));
      break;
    }
    case 'oklab': {
      const l = channel(parts[0], 1);
      const a = channel(parts[1], 0.4);
      const b = channel(parts[2], 0.4);
      rgb = oklabToSrgb(l, a, b);
      break;
    }
    case 'oklch': {
      const l = channel(parts[0], 1);
      const c = channel(parts[1], 0.4);
      const h = channel(parts[2], 1);
      rgb = oklabToSrgb(...polarToRect(l, c, h));
      break;
    }
    default: {
      const values = parts.map(part => channel(part, 1));
      rgb = predefinedToSrgb(space, values);
    }
  }
  if (
    rgb == null ||
    rgb.some(component => component == null || Number.isNaN(component))
  ) {
    return null;
  }
  return {
    r: clamp01(rgb[0]),
    g: clamp01(rgb[1]),
    b: clamp01(rgb[2]),
    a: clamp01(alpha),
  };
}

function clamp01(value) {
  return Math.max(0, Math.min(1, value));
}

function polarToRect(l, c, h) {
  const radians = (h * Math.PI) / 180;
  return [l, c * Math.cos(radians), c * Math.sin(radians)];
}

function srgbToLinear(c) {
  const sign = c < 0 ? -1 : 1;
  const abs = Math.abs(c);
  return abs <= 0.04045
    ? c / 12.92
    : sign * Math.pow((abs + 0.055) / 1.055, 2.4);
}

function linearToSrgb(c) {
  const sign = c < 0 ? -1 : 1;
  const abs = Math.abs(c);
  return abs <= 0.0031308
    ? c * 12.92
    : sign * (1.055 * Math.pow(abs, 1 / 2.4) - 0.055);
}

function multiply(matrix, vector) {
  return matrix.map(
    row => row[0] * vector[0] + row[1] * vector[1] + row[2] * vector[2],
  );
}

// css-color-4 §18 sample code matrices
const LINEAR_SRGB_TO_XYZ65 = [
  [0.41239079926595934, 0.357584339383878, 0.1804807884018343],
  [0.21263900587151027, 0.715168678767756, 0.07219231536073371],
  [0.01933081871559182, 0.11919477979462598, 0.9505321522496607],
];
const XYZ65_TO_LINEAR_SRGB = [
  [3.2409699419045226, -1.537383177570094, -0.4986107602930034],
  [-0.9692436362808796, 1.8759675015077202, 0.04155505740717559],
  [0.05563007969699366, -0.20397695888897652, 1.0569715142428786],
];
const XYZ50_TO_XYZ65 = [
  [0.955473421488075, -0.02309845494876471, 0.06325924320057072],
  [-0.0283697093338637, 1.0099953980813041, 0.021041441191917323],
  [0.012314014864481998, -0.020507649298898964, 1.330365926242124],
];
const XYZ65_TO_XYZ50 = [
  [1.0479297925449969, 0.022946870601609652, -0.05019226628920524],
  [0.02962780877005599, 0.9904344267538799, -0.017073799063418826],
  [-0.009243040646204504, 0.015055191490298152, 0.7518742814281371],
];
const LINEAR_P3_TO_XYZ65 = [
  [0.4865709486482162, 0.26566769316909306, 0.1982172852343625],
  [0.2289745640697488, 0.6917385218365064, 0.079286914093745],
  [0, 0.04511338185890264, 1.043944368900976],
];
const OKLAB_TO_LMS = [
  [1, 0.3963377773761749, 0.2158037573099136],
  [1, -0.1055613458156586, -0.0638541728258133],
  [1, -0.0894841775298119, -1.2914855480194092],
];
const LMS_TO_XYZ65 = [
  [1.2268798758459243, -0.5578149944602171, 0.2813910456659647],
  [-0.0405757452148008, 1.112286803280317, -0.0717110580655164],
  [-0.0763729366746601, -0.4214933324022432, 1.5869240198367816],
];
const XYZ65_TO_LMS = [
  [0.819022437996703, 0.3619062600528904, -0.1288737815209879],
  [0.0329836539323885, 0.9292868615863434, 0.0361446663506424],
  [0.0481771893596242, 0.2642395317527308, 0.6335478284694309],
];
const LMS_TO_OKLAB = [
  [0.210454268309314, 0.7936177747023054, -0.0040720430116193],
  [1.9779985324311684, -2.4285922420485799, 0.450593709617411],
  [0.0259040424655478, 0.7827717124575296, -0.8086757549230774],
];
const D50 = [0.3457 / 0.3585, 1, (1 - 0.3457 - 0.3585) / 0.3585];

function labToXyz50(l, a, b) {
  const k = 24389 / 27;
  const e = 216 / 24389;
  const f1 = (l + 16) / 116;
  const f0 = a / 500 + f1;
  const f2 = f1 - b / 200;
  const x = f0 ** 3 > e ? f0 ** 3 : (116 * f0 - 16) / k;
  const y = l > k * e ? ((l + 16) / 116) ** 3 : l / k;
  const z = f2 ** 3 > e ? f2 ** 3 : (116 * f2 - 16) / k;
  return [x * D50[0], y * D50[1], z * D50[2]];
}

function xyz50ToLab(xyz) {
  const k = 24389 / 27;
  const e = 216 / 24389;
  const f = xyz.map((value, i) => {
    const scaled = value / D50[i];
    return scaled > e ? Math.cbrt(scaled) : (k * scaled + 16) / 116;
  });
  return [116 * f[1] - 16, 500 * (f[0] - f[1]), 200 * (f[1] - f[2])];
}

function xyz50ToSrgb(xyz) {
  return multiply(XYZ65_TO_LINEAR_SRGB, multiply(XYZ50_TO_XYZ65, xyz)).map(
    linearToSrgb,
  );
}

function oklabToSrgb(l, a, b) {
  const lms = multiply(OKLAB_TO_LMS, [l, a, b]).map(value => value ** 3);
  return multiply(XYZ65_TO_LINEAR_SRGB, multiply(LMS_TO_XYZ65, lms)).map(
    linearToSrgb,
  );
}

function srgbToOklab(rgb) {
  const lms = multiply(
    XYZ65_TO_LMS,
    multiply(LINEAR_SRGB_TO_XYZ65, rgb.map(srgbToLinear)),
  ).map(Math.cbrt);
  return multiply(LMS_TO_OKLAB, lms);
}

function predefinedToSrgb(space, values) {
  if (values.some(value => value == null)) {
    return null;
  }
  switch (space) {
    case 'srgb':
      return values;
    case 'srgb-linear':
      return values.map(linearToSrgb);
    case 'display-p3':
      return multiply(
        XYZ65_TO_LINEAR_SRGB,
        multiply(LINEAR_P3_TO_XYZ65, values.map(srgbToLinear)),
      ).map(linearToSrgb);
    case 'xyz':
    case 'xyz-d65':
      return multiply(XYZ65_TO_LINEAR_SRGB, values).map(linearToSrgb);
    case 'xyz-d50':
      return xyz50ToSrgb(values);
    default:
      return null;
  }
}

// Conversions between sRGB and the spaces `color-mix()` interpolates in.
// Polar spaces put their hue last.
const MIX_SPACES = {
  srgb: {to: rgb => rgb, from: rgb => rgb},
  'srgb-linear': {
    to: rgb => rgb.map(srgbToLinear),
    from: values => values.map(linearToSrgb),
  },
  'display-p3': {
    to: rgb =>
      multiply(
        [
          [2.493496911941425, -0.9313836179191239, -0.40271078445071684],
          [-0.8294889695615747, 1.7626640603183463, 0.023624685841943577],
          [0.03584583024378447, -0.07617238926804182, 0.9568845240076872],
        ],
        multiply(LINEAR_SRGB_TO_XYZ65, rgb.map(srgbToLinear)),
      ).map(linearToSrgb),
    from: values => predefinedToSrgb('display-p3', values),
  },
  xyz: {
    to: rgb => multiply(LINEAR_SRGB_TO_XYZ65, rgb.map(srgbToLinear)),
    from: values => predefinedToSrgb('xyz-d65', values),
  },
  'xyz-d65': {
    to: rgb => multiply(LINEAR_SRGB_TO_XYZ65, rgb.map(srgbToLinear)),
    from: values => predefinedToSrgb('xyz-d65', values),
  },
  'xyz-d50': {
    to: rgb =>
      multiply(
        XYZ65_TO_XYZ50,
        multiply(LINEAR_SRGB_TO_XYZ65, rgb.map(srgbToLinear)),
      ),
    from: values => xyz50ToSrgb(values),
  },
  lab: {
    to: rgb =>
      xyz50ToLab(
        multiply(
          XYZ65_TO_XYZ50,
          multiply(LINEAR_SRGB_TO_XYZ65, rgb.map(srgbToLinear)),
        ),
      ),
    from: values => xyz50ToSrgb(labToXyz50(...values)),
  },
  lch: {
    polar: true,
    to: rgb =>
      rectToPolar(
        xyz50ToLab(
          multiply(
            XYZ65_TO_XYZ50,
            multiply(LINEAR_SRGB_TO_XYZ65, rgb.map(srgbToLinear)),
          ),
        ),
      ),
    from: values => xyz50ToSrgb(labToXyz50(...polarToRect(...values))),
  },
  oklab: {to: srgbToOklab, from: values => oklabToSrgb(...values)},
  oklch: {
    polar: true,
    to: rgb => rectToPolar(srgbToOklab(rgb)),
    from: values => oklabToSrgb(...polarToRect(...values)),
  },
  hsl: {
    polar: true,
    hueFirst: true,
    to: rgbToHsl,
    from: values => hslToRgb(...values),
  },
  hwb: {
    polar: true,
    hueFirst: true,
    to: rgb => {
      const [h] = rgbToHsl(rgb);
      const white = Math.min(...rgb);
      const black = 1 - Math.max(...rgb);
      return [h, white, black];
    },
    from: ([h, w, b]) => {
      if (w + b >= 1) {
        const gray = w / (w + b);
        return [gray, gray, gray];
      }
      return hslToRgb(h, 1, 0.5).map(c => c * (1 - w - b) + w);
    },
  },
};

function rectToPolar([l, a, b]) {
  const c = Math.sqrt(a * a + b * b);
  let h = (Math.atan2(b, a) * 180) / Math.PI;
  if (h < 0) {
    h += 360;
  }
  // An achromatic color has no hue; css-color-4 treats it as `none`
  return [l, c, c < 1e-6 ? NaN : h];
}

function rgbToHsl([r, g, b]) {
  const max = Math.max(r, g, b);
  const min = Math.min(r, g, b);
  const l = (max + min) / 2;
  const d = max - min;
  if (d === 0) {
    return [NaN, 0, l];
  }
  const s = l === 0 || l === 1 ? 0 : (max - l) / Math.min(l, 1 - l);
  let h;
  switch (max) {
    case r:
      h = (g - b) / d + (g < b ? 6 : 0);
      break;
    case g:
      h = (b - r) / d + 2;
      break;
    default:
      h = (r - g) / d + 4;
  }
  return [h * 60, s, l];
}

function hslToRgb(h, s, l) {
  const hue = Number.isNaN(h) ? 0 : (((h % 360) + 360) % 360) / 360;
  const q = l < 0.5 ? l * (1 + s) : l + s - l * s;
  const p = 2 * l - q;
  const channel = t => {
    let x = t;
    if (x < 0) {
      x += 1;
    }
    if (x > 1) {
      x -= 1;
    }
    if (x < 1 / 6) {
      return p + (q - p) * 6 * x;
    }
    if (x < 1 / 2) {
      return q;
    }
    if (x < 2 / 3) {
      return p + (q - p) * (2 / 3 - x) * 6;
    }
    return p;
  };
  return [channel(hue + 1 / 3), channel(hue), channel(hue - 1 / 3)];
}

/**
 * `color-mix()` (css-color-5 §2). Mixing is premultiplied by alpha, and
 * percentages that sum to less than 100% leave the shortfall as transparency.
 * The arguments must already be constant colors.
 */
function colorMix(body) {
  const args = splitTopLevel(body, ',');
  if (args.length !== 3) {
    return null;
  }
  const method =
    /^in\s+([a-z0-9-]+)(?:\s+(shorter|longer|increasing|decreasing)\s+hue)?$/.exec(
      args[0].trim(),
    );
  if (method == null || MIX_SPACES[method[1]] == null) {
    return null;
  }
  const space = MIX_SPACES[method[1]];
  const hueMethod = method[2] ?? 'shorter';
  const first = mixArgument(args[1]);
  const second = mixArgument(args[2]);
  if (first == null || second == null) {
    return null;
  }
  let p1 = first.percentage;
  let p2 = second.percentage;
  if (p1 == null && p2 == null) {
    p1 = 50;
    p2 = 50;
  } else if (p1 == null) {
    p1 = 100 - p2;
  } else if (p2 == null) {
    p2 = 100 - p1;
  }
  const sum = p1 + p2;
  if (sum <= 0) {
    return null;
  }
  const alphaMultiplier = sum < 100 ? sum / 100 : 1;
  const weight = p2 / sum;
  const a = space.to([first.color.r, first.color.g, first.color.b]);
  const b = space.to([second.color.r, second.color.g, second.color.b]);
  const hueIndex = space.polar ? (space.hueFirst ? 0 : 2) : -1;
  // A missing hue takes the other color's (css-color-4 §12.4)
  if (hueIndex >= 0) {
    if (Number.isNaN(a[hueIndex])) {
      a[hueIndex] = Number.isNaN(b[hueIndex]) ? 0 : b[hueIndex];
    }
    if (Number.isNaN(b[hueIndex])) {
      b[hueIndex] = a[hueIndex];
    }
    adjustHues(a, b, hueIndex, hueMethod);
  }
  const alpha = first.color.a * (1 - weight) + second.color.a * weight;
  const mixed = a.map((component, i) => {
    if (i === hueIndex) {
      return component * (1 - weight) + b[i] * weight;
    }
    const premultiplied =
      component * first.color.a * (1 - weight) + b[i] * second.color.a * weight;
    return alpha === 0 ? 0 : premultiplied / alpha;
  });
  const rgb = space.from(mixed);
  if (rgb == null) {
    return null;
  }
  return {
    r: clamp01(rgb[0]),
    g: clamp01(rgb[1]),
    b: clamp01(rgb[2]),
    a: clamp01(alpha * alphaMultiplier),
  };
}

function adjustHues(a, b, index, method) {
  const delta = b[index] - a[index];
  switch (method) {
    case 'shorter':
      if (delta > 180) {
        a[index] += 360;
      } else if (delta < -180) {
        b[index] += 360;
      }
      break;
    case 'longer':
      if (delta > 0 && delta < 180) {
        a[index] += 360;
      } else if (delta > -180 && delta <= 0) {
        b[index] += 360;
      }
      break;
    case 'increasing':
      if (delta < 0) {
        b[index] += 360;
      }
      break;
    case 'decreasing':
      if (delta > 0) {
        a[index] += 360;
      }
      break;
  }
}

function mixArgument(text) {
  const parts = splitTopLevel(text.trim(), ' ');
  let percentage = null;
  const colorParts = [];
  for (const part of parts) {
    if (/^[+-]?(?:\d+\.?\d*|\.\d+)%$/.test(part)) {
      percentage = parseFloat(part);
    } else {
      colorParts.push(part);
    }
  }
  const color = parseColor(colorParts.join(' '));
  return color == null ? null : {color, percentage};
}

/** A color serialized as the `rgba()` React Native's color parser reads. */
function serializeColor(color) {
  const channel = value => Math.round(clamp01(value) * 255);
  const alpha = Math.round(clamp01(color.a) * 1000) / 1000;
  return `rgba(${channel(color.r)}, ${channel(color.g)}, ${channel(color.b)}, ${alpha})`;
}

/**
 * Folds the color functions of a constant value to `rgba()`. Colors inside
 * other values (a shadow, a gradient) are folded where they appear. Returns
 * the text unchanged when nothing needs folding.
 */
function foldColors(text) {
  if (!/(?:color-mix|lab|lch|oklab|oklch|color)\(/i.test(text)) {
    return text;
  }
  let result = text;
  let cursor = 0;
  while (true) {
    const call = findFunction(
      result,
      /(?<![a-z-])(?:color-mix|lab|lch|oklab|oklch|color)\(/gi,
      cursor,
    );
    if (call == null) {
      return result;
    }
    const color = parseColor(result.slice(call.start, call.end + 1));
    if (color == null) {
      cursor = call.end + 1;
      continue;
    }
    const replacement = serializeColor(color);
    result =
      result.slice(0, call.start) + replacement + result.slice(call.end + 1);
    cursor = call.start + replacement.length;
  }
}

// --- Transforms ---------------------------------------------------------------

const TRANSFORM_FUNCTIONS = new Set([
  'matrix',
  'matrix3d',
  'perspective',
  'rotate',
  'rotate3d',
  'rotateX',
  'rotateY',
  'rotateZ',
  'scale',
  'scale3d',
  'scaleX',
  'scaleY',
  'scaleZ',
  'skew',
  'skewX',
  'skewY',
  'translate',
  'translate3d',
  'translateX',
  'translateY',
  'translateZ',
]);

/**
 * A CSS `<transform-list>` as React Native's transform array, or null when a
 * function or argument has no React Native counterpart.
 */
function parseTransform(text, fontSize) {
  const value = text.trim();
  if (value === 'none') {
    return [];
  }
  const result = [];
  const pattern = /([a-zA-Z0-9]+)\(([^()]*)\)/g;
  let consumed = '';
  for (
    let match = pattern.exec(value);
    match != null;
    match = pattern.exec(value)
  ) {
    consumed += match[0];
    const name = match[1];
    if (!TRANSFORM_FUNCTIONS.has(name)) {
      return null;
    }
    const args = splitTopLevel(match[2], ',').flatMap(arg =>
      splitTopLevel(arg, ' '),
    );
    const length = arg => {
      if (arg.endsWith('%')) {
        return arg;
      }
      const px = parseLength(arg, fontSize);
      return px;
    };
    const angle = arg => {
      if (/^[+-]?(?:\d+\.?\d*|\.\d+)(deg|rad|grad|turn)$/.test(arg)) {
        if (arg.endsWith('grad')) {
          return `${parseFloat(arg) * 0.9}deg`;
        }
        if (arg.endsWith('turn')) {
          return `${parseFloat(arg) * 360}deg`;
        }
        return arg;
      }
      return arg === '0' ? '0deg' : null;
    };
    const number = arg => {
      if (arg.endsWith('%')) {
        return parseFloat(arg) / 100;
      }
      const n = Number(arg);
      return Number.isNaN(n) ? null : n;
    };
    const push = (key, argument) => {
      if (argument == null) {
        throw new Error('unsupported transform argument');
      }
      result.push({[key]: argument});
    };
    try {
      switch (name) {
        case 'translate':
          push('translateX', length(args[0]));
          if (args[1] != null) {
            push('translateY', length(args[1]));
          }
          break;
        case 'translate3d':
          push('translateX', length(args[0]));
          push('translateY', length(args[1]));
          break;
        case 'translateX':
        case 'translateY':
          push(name, length(args[0]));
          break;
        case 'translateZ':
          break;
        case 'scale':
          if (args[1] == null || number(args[1]) === number(args[0])) {
            push('scale', number(args[0]));
          } else {
            push('scaleX', number(args[0]));
            push('scaleY', number(args[1]));
          }
          break;
        case 'scale3d':
          push('scaleX', number(args[0]));
          push('scaleY', number(args[1]));
          break;
        case 'scaleX':
        case 'scaleY':
          push(name, number(args[0]));
          break;
        case 'scaleZ':
          break;
        case 'rotate':
        case 'rotateZ':
          push('rotate', angle(args[0]));
          break;
        case 'rotateX':
        case 'rotateY':
          push(name, angle(args[0]));
          break;
        case 'skew':
          push('skewX', angle(args[0]));
          if (args[1] != null) {
            push('skewY', angle(args[1]));
          }
          break;
        case 'skewX':
        case 'skewY':
          push(name, angle(args[0]));
          break;
        case 'perspective':
          push('perspective', length(args[0]));
          break;
        case 'matrix': {
          const m = args.map(number);
          if (m.length !== 6 || m.some(entry => entry == null)) {
            return null;
          }
          push('matrix', [
            m[0],
            m[1],
            0,
            0,
            m[2],
            m[3],
            0,
            0,
            0,
            0,
            1,
            0,
            m[4],
            m[5],
            0,
            1,
          ]);
          break;
        }
        case 'matrix3d': {
          const m = args.map(number);
          if (m.length !== 16 || m.some(entry => entry == null)) {
            return null;
          }
          push('matrix', m);
          break;
        }
        default:
          return null;
      }
    } catch (e) {
      return null;
    }
  }
  if (
    consumed.length === 0 ||
    value.replace(/\s+/g, '').length !== consumed.replace(/\s+/g, '').length
  ) {
    return null;
  }
  return result;
}

module.exports = {
  ROOT_FONT_SIZE,
  NATIVE_UNITS,
  colorMix,
  findFunction,
  foldColors,
  foldMath,
  foldMathFunctions,
  isNativeExpression,
  parseColor,
  parseLength,
  parseTransform,
  serializeColor,
  splitTopLevel,
};
