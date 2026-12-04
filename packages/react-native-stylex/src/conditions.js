/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @noflow
 * @format
 */

/* eslint-disable no-bitwise -- element states and conditions are encoded as bit masks */

'use strict';

/**
 * The conditions a StyleX value can be keyed on, parsed into the terms the
 * native variant primitive evaluates, and StyleX's priority for each.
 *
 * A condition parses to a disjunction (an array) of conjunctions. A
 * conjunction is:
 *
 *   {require, forbid, relations, media, nth, container}
 *
 * `require` and `forbid` are masks over the element's own state bits (below);
 * `relations` are `when.*` terms on a marked element; `media` and `container`
 * are feature tests the native side evaluates against the surface and the
 * nearest query container; `nth` tests the element's position among its
 * siblings. An empty disjunction never matches.
 */

// The element's own state, as the native variant primitive tracks it. The
// values are part of the payload format shared with NativeStyle.cpp.
const STATE = {
  hover: 1 << 0,
  active: 1 << 1,
  focus: 1 << 2,
  focusVisible: 1 << 3,
  focusWithin: 1 << 4,
  // `:has()` of an interaction state: a strict descendant matches it
  hasFocus: 1 << 5,
  hasFocusVisible: 1 << 6,
  hasHover: 1 << 7,
  hasActive: 1 << 8,
  disabled: 1 << 9,
  checked: 1 << 10,
  firstChild: 1 << 11,
  lastChild: 1 << 12,
  onlyChild: 1 << 13,
  empty: 1 << 14,
  firstOfType: 1 << 15,
  lastOfType: 1 << 16,
  onlyOfType: 1 << 17,
  rtl: 1 << 18,
};

// Flags of an `nth` term `[a, b, flags]`, which matches when the element's
// 1-based index (from the end, among its own type) is `a*n + b` for some n >= 0
const NTH_FROM_END = 1;
const NTH_OF_TYPE = 2;
const NTH_NEGATED = 4;

// The `when.*` relations, in the payload's encoding
const RELATION = {
  ancestor: 0,
  descendant: 1,
  siblingBefore: 2,
  siblingAfter: 3,
  anySibling: 4,
};

// StyleX's pseudo-class priorities (@stylexjs/babel-plugin 0.19,
// `PSEUDO_CLASS_PRIORITIES`); a rule's priority is its property's plus these
const PSEUDO_CLASS_PRIORITIES = {
  ':is': 40,
  ':where': 40,
  ':not': 40,
  ':has': 45,
  ':dir': 50,
  ':lang': 51,
  ':first-child': 52,
  ':first-of-type': 53,
  ':last-child': 54,
  ':last-of-type': 55,
  ':only-child': 56,
  ':only-of-type': 57,
  ':nth-child': 60,
  ':nth-last-child': 61,
  ':nth-of-type': 62,
  ':nth-last-of-type': 63,
  ':empty': 70,
  ':link': 80,
  ':any-link': 81,
  ':local-link': 82,
  ':target-within': 83,
  ':target': 84,
  ':visited': 85,
  ':enabled': 91,
  ':disabled': 92,
  ':required': 93,
  ':optional': 94,
  ':read-only': 95,
  ':read-write': 96,
  ':placeholder-shown': 97,
  ':in-range': 98,
  ':out-of-range': 99,
  ':default': 100,
  ':checked': 101,
  ':indeterminate': 101,
  ':blank': 102,
  ':valid': 103,
  ':invalid': 104,
  ':user-invalid': 105,
  ':autofill': 110,
  ':picture-in-picture': 120,
  ':modal': 121,
  ':fullscreen': 122,
  ':paused': 123,
  ':playing': 124,
  ':current': 125,
  ':past': 126,
  ':future': 127,
  ':hover': 130,
  ':focusWithin': 140,
  ':focus': 150,
  ':focusVisible': 160,
  ':active': 170,
};

const AT_RULE_PRIORITIES = {'@supports': 30, '@media': 200, '@container': 300};
const PSEUDO_ELEMENT_PRIORITY = 5000;
const RELATION_PRIORITY_BASE = {
  ancestor: 10,
  descendant: 15,
  anySibling: 20,
  siblingBefore: 30,
  siblingAfter: 40,
};

// StyleX's property tiers (`getDefaultPriority`): shorthands of shorthands,
// shorthands of longhands, then longhands. Physical longhands outrank logical
// ones; anything unlisted is 3000.
const SHORTHANDS_OF_SHORTHANDS = new Set([
  'all',
  'background',
  'border-block',
  'border-inline',
  'border',
  'font',
  'grid-area',
  'grid-template',
  'grid',
  'inset',
  'margin',
  'padding',
  'scroll-margin',
  'scroll-padding',
  'animation',
]);
const SHORTHANDS_OF_LONGHANDS = new Set([
  'animation-range',
  'background-position',
  'border-block-end',
  'border-block-start',
  'border-bottom',
  'border-color',
  'border-image',
  'border-inline-color',
  'border-inline-end',
  'border-inline-start',
  'border-inline-style',
  'border-inline-width',
  'border-left',
  'border-radius',
  'border-right',
  'border-style',
  'border-top',
  'border-width',
  'caret',
  'column-rule',
  'columns',
  'contain-intrinsic-size',
  'container',
  'corner-shape',
  'flex-flow',
  'flex',
  'font-variant',
  'gap',
  'grid-column',
  'grid-gap',
  'grid-row',
  'grid-template-areas',
  'inset-block',
  'inset-inline',
  'list-style',
  'margin-block',
  'margin-inline',
  'mask-border',
  'mask',
  'offset',
  'outline',
  'overflow',
  'overscroll-behavior',
  'padding-block',
  'padding-inline',
  'place-content',
  'place-items',
  'place-self',
  'scroll-margin-block',
  'scroll-margin-inline',
  'scroll-padding-block',
  'scroll-padding-inline',
  'scroll-snap-type',
  'scroll-timeline',
  'text-decoration',
  'text-emphasis',
  'transition',
  'view-timeline',
]);
const PHYSICAL_LONGHANDS = new Set([
  'top',
  'right',
  'bottom',
  'left',
  'width',
  'height',
  'min-width',
  'min-height',
  'max-width',
  'max-height',
  'margin-top',
  'margin-right',
  'margin-bottom',
  'margin-left',
  'padding-top',
  'padding-right',
  'padding-bottom',
  'padding-left',
  'border-top-width',
  'border-right-width',
  'border-bottom-width',
  'border-left-width',
  'border-top-color',
  'border-right-color',
  'border-bottom-color',
  'border-left-color',
  'border-top-style',
  'border-right-style',
  'border-bottom-style',
  'border-left-style',
  'border-top-left-radius',
  'border-top-right-radius',
  'border-bottom-left-radius',
  'border-bottom-right-radius',
  'overflow-x',
  'overflow-y',
]);

function kebab(name) {
  return name.replace(/[A-Z]/g, letter => '-' + letter.toLowerCase());
}

/** StyleX's priority for a property, by its tier. */
function propertyPriority(property) {
  if (property.startsWith('--')) {
    return 1;
  }
  const name = kebab(property);
  if (SHORTHANDS_OF_SHORTHANDS.has(name)) {
    return 1000;
  }
  if (SHORTHANDS_OF_LONGHANDS.has(name)) {
    return 2000;
  }
  if (PHYSICAL_LONGHANDS.has(name)) {
    return 4000;
  }
  return 3000;
}

function pseudoBase(pseudo) {
  return (PSEUDO_CLASS_PRIORITIES[pseudo] ?? 40) / 100;
}

/**
 * StyleX's priority for one condition key (`getPriority` in the babel plugin),
 * with `when.*` keys priced like the selectors StyleX generates for them.
 */
function conditionPriority(key) {
  const when = decodeWhenKey(key);
  if (when != null) {
    const base = RELATION_PRIORITY_BASE[when.relation];
    const pseudo = /^:[a-z-]+/.exec(when.pseudo)?.[0] ?? ':scope';
    return base + pseudoBase(pseudo);
  }
  if (key.startsWith('@supports')) {
    return AT_RULE_PRIORITIES['@supports'];
  }
  if (key.startsWith('@media')) {
    return AT_RULE_PRIORITIES['@media'];
  }
  if (key.startsWith('@container')) {
    return AT_RULE_PRIORITIES['@container'];
  }
  const parts = key.match(/::[a-zA-Z-]+|:[a-zA-Z-]+(?:\([^)]*\))?/g);
  if (parts != null && parts.length > 1 && !parts.some(p => p.includes('('))) {
    let total = 0;
    for (const part of parts) {
      total += part.startsWith('::')
        ? PSEUDO_ELEMENT_PRIORITY
        : (PSEUDO_CLASS_PRIORITIES[part] ?? 40);
    }
    return total;
  }
  if (key.startsWith('::')) {
    return PSEUDO_ELEMENT_PRIORITY;
  }
  if (key.startsWith(':')) {
    return PSEUDO_CLASS_PRIORITIES[key.split('(')[0]] ?? 40;
  }
  return 0;
}

// --- when.* -------------------------------------------------------------------

/**
 * The key `when.*` returns: `:-rn-when(<relation> <marker> <pseudo>)`. The
 * marker is the id `defineMarker` assigned; the pseudo is a selector the
 * marked element must match.
 */
function encodeWhenKey(relation, markerId, pseudo) {
  return `:-rn-when(${relation} ${markerId} ${pseudo ?? ':scope'})`;
}

function decodeWhenKey(key) {
  const match = /^:-rn-when\((\w+) (\S+) (.+)\)$/.exec(key);
  if (match == null) {
    return null;
  }
  return {relation: match[1], marker: match[2], pseudo: match[3]};
}

// --- Conjunctions ---------------------------------------------------------------

const ALWAYS = Object.freeze({
  require: 0,
  forbid: 0,
  relations: null,
  media: null,
  nth: null,
  container: null,
});

function conjoin(a, b) {
  const require = a.require | b.require;
  const forbid = a.forbid | b.forbid;
  if ((require & forbid) !== 0) {
    return null;
  }
  return {
    require,
    forbid,
    relations: concat(a.relations, b.relations),
    media: concat(a.media, b.media),
    nth: concat(a.nth, b.nth),
    container: concat(a.container, b.container),
  };
}

function concat(a, b) {
  if (a == null) {
    return b;
  }
  if (b == null) {
    return a;
  }
  return [...a, ...b];
}

/** The product of two disjunctions. */
function andAll(left, right) {
  const result = [];
  for (const a of left) {
    for (const b of right) {
      const both = conjoin(a, b);
      if (both != null) {
        result.push(both);
      }
    }
  }
  return dedupe(result);
}

function dedupe(disjunction) {
  const seen = new Set();
  const result = [];
  for (const term of disjunction) {
    const key = JSON.stringify(term);
    if (!seen.has(key)) {
      seen.add(key);
      result.push(term);
    }
  }
  return result;
}

function bits(require, forbid) {
  return [{...ALWAYS, require, forbid: forbid ?? 0}];
}

// --- Selectors ------------------------------------------------------------------

/**
 * Parses a pseudo-class key (`:hover`, `:not(:first-child)`,
 * `:is(:disabled, [aria-disabled="true"])`, `:nth-child(2n+1)`) to a
 * disjunction. Calls `report` and returns `[]` for what React Native cannot
 * evaluate.
 */
function parseSelector(selector, report) {
  const text = selector.trim();
  const when = decodeWhenKey(text);
  if (when != null) {
    return parseWhen(when, report);
  }
  // `:is([dir="rtl"] *)`, the descendant-of-RTL idiom
  if (/^:(?:is|where)\(\s*\[dir=["']?rtl["']?\]\s+\*\s*\)$/.test(text)) {
    return bits(STATE.rtl);
  }
  const compounds = splitCompound(text);
  if (compounds == null) {
    report(`unsupported selector "${selector}"`);
    return [];
  }
  let result = [ALWAYS];
  for (const simple of compounds) {
    result = andAll(result, parseSimple(simple, report));
    if (result.length === 0) {
      return result;
    }
  }
  return result;
}

// Splits `:hover:not(:disabled)[aria-x]` into its simple selectors
function splitCompound(text) {
  const parts = [];
  let i = 0;
  while (i < text.length) {
    const start = i;
    if (text[i] === '[') {
      const end = text.indexOf(']', i);
      if (end < 0) {
        return null;
      }
      i = end + 1;
    } else if (text[i] === ':') {
      i++;
      if (text[i] === ':') {
        return null;
      }
      while (i < text.length && /[a-zA-Z-]/.test(text[i])) {
        i++;
      }
      if (text[i] === '(') {
        let depth = 0;
        for (; i < text.length; i++) {
          if (text[i] === '(') {
            depth++;
          } else if (text[i] === ')') {
            depth--;
            if (depth === 0) {
              i++;
              break;
            }
          }
        }
        if (depth !== 0) {
          return null;
        }
      }
    } else {
      return null;
    }
    parts.push(text.slice(start, i));
  }
  return parts;
}

const SIMPLE_STATES = {
  ':hover': STATE.hover,
  ':active': STATE.active,
  ':focus': STATE.focus,
  ':focus-visible': STATE.focusVisible,
  ':focus-within': STATE.focusWithin,
  ':disabled': STATE.disabled,
  ':checked': STATE.checked,
  ':first-child': STATE.firstChild,
  ':last-child': STATE.lastChild,
  ':only-child': STATE.onlyChild,
  ':empty': STATE.empty,
  ':first-of-type': STATE.firstOfType,
  ':last-of-type': STATE.lastOfType,
  ':only-of-type': STATE.onlyOfType,
};

const HAS_STATES = {
  ':focus': STATE.hasFocus,
  ':focus-visible': STATE.hasFocusVisible,
  ':hover': STATE.hasHover,
  ':active': STATE.hasActive,
};

// Attribute selectors React Native's accessibility props answer
const ATTRIBUTE_STATES = {
  'aria-disabled': STATE.disabled,
  disabled: STATE.disabled,
  'aria-checked': STATE.checked,
  checked: STATE.checked,
};

function parseSimple(simple, report) {
  if (simple in SIMPLE_STATES) {
    return bits(SIMPLE_STATES[simple]);
  }
  if (simple === ':enabled') {
    return bits(0, STATE.disabled);
  }
  if (simple === ':scope') {
    return [ALWAYS];
  }
  if (simple.startsWith('[')) {
    const attribute =
      /^\[\s*([a-z-]+)\s*(?:=\s*["']?([^"'\]]*)["']?\s*)?\]$/.exec(simple);
    if (attribute != null) {
      const [, name, value] = attribute;
      if (name === 'dir') {
        return value === 'rtl' ? bits(STATE.rtl) : bits(0, STATE.rtl);
      }
      if (name in ATTRIBUTE_STATES && (value == null || value === 'true')) {
        return bits(ATTRIBUTE_STATES[name]);
      }
      if (name in ATTRIBUTE_STATES && value === 'false') {
        return bits(0, ATTRIBUTE_STATES[name]);
      }
    }
    report(`unsupported attribute selector "${simple}"`);
    return [];
  }
  const fn = /^(:[a-z-]+)\((.*)\)$/s.exec(simple);
  if (fn != null) {
    const [, name, argument] = fn;
    switch (name) {
      case ':is':
      case ':where': {
        const result = [];
        for (const option of splitList(argument)) {
          result.push(...parseSelector(option, report));
        }
        return dedupe(result);
      }
      case ':not': {
        let result = [ALWAYS];
        for (const option of splitList(argument)) {
          result = andAll(
            result,
            negate(parseSelector(option, report), report),
          );
        }
        return result;
      }
      case ':has': {
        const inner = argument.trim().replace(/^>\s*/, '');
        if (inner in HAS_STATES) {
          return bits(HAS_STATES[inner]);
        }
        report(`unsupported selector "${simple}"`);
        return [];
      }
      case ':dir':
        return argument.trim() === 'rtl' ? bits(STATE.rtl) : bits(0, STATE.rtl);
      case ':nth-child':
      case ':nth-last-child':
      case ':nth-of-type':
      case ':nth-last-of-type': {
        const formula = parseNth(argument);
        if (formula == null) {
          report(`unsupported selector "${simple}"`);
          return [];
        }
        const flags =
          (name.includes('last') ? NTH_FROM_END : 0) |
          (name.includes('type') ? NTH_OF_TYPE : 0);
        return [{...ALWAYS, nth: [[formula[0], formula[1], flags]]}];
      }
    }
  }
  report(`unsupported pseudo-class "${simple}"`);
  return [];
}

function splitList(text) {
  const parts = [];
  let depth = 0;
  let current = '';
  for (const ch of text) {
    if (ch === '(' || ch === '[') {
      depth++;
    } else if (ch === ')' || ch === ']') {
      depth--;
    }
    if (ch === ',' && depth === 0) {
      parts.push(current.trim());
      current = '';
    } else {
      current += ch;
    }
  }
  if (current.trim() !== '') {
    parts.push(current.trim());
  }
  return parts;
}

/** `an+b` (css-syntax-3 §6), with `odd` and `even`. */
function parseNth(text) {
  const value = text.trim().toLowerCase().replace(/\s+/g, '');
  if (value === 'odd') {
    return [2, 1];
  }
  if (value === 'even') {
    return [2, 0];
  }
  const match = /^([+-]?\d*)n([+-]\d+)?$/.exec(value);
  if (match != null) {
    const a =
      match[1] === '' || match[1] === '+'
        ? 1
        : match[1] === '-'
          ? -1
          : Number(match[1]);
    return [a, match[2] == null ? 0 : Number(match[2])];
  }
  if (/^[+-]?\d+$/.test(value)) {
    return [0, Number(value)];
  }
  return null;
}

/**
 * The negation of a disjunction, by De Morgan. Only terms over the element's
 * own bits can be negated; `:not()` around a relation or a position formula
 * is reported.
 */
function negate(disjunction, report) {
  let result = [ALWAYS];
  for (const term of disjunction) {
    if (
      term.relations != null ||
      term.media != null ||
      term.container != null
    ) {
      report('`:not()` of a relation or a query is not supported');
      return [];
    }
    const options = [];
    for (let bit = 1; bit <= term.require; bit <<= 1) {
      if (term.require & bit) {
        options.push({...ALWAYS, forbid: bit});
      }
    }
    for (let bit = 1; bit <= term.forbid; bit <<= 1) {
      if (term.forbid & bit) {
        options.push({...ALWAYS, require: bit});
      }
    }
    if (term.nth != null) {
      for (const [a, b, flags] of term.nth) {
        options.push({...ALWAYS, nth: [[a, b, flags ^ NTH_NEGATED]]});
      }
    }
    if (options.length === 0) {
      // `:not(*)`: never
      return [];
    }
    result = andAll(result, options);
  }
  return result;
}

function parseWhen(when, report) {
  const relation = RELATION[when.relation];
  if (relation == null) {
    report(`unsupported relation "${when.relation}"`);
    return [];
  }
  const inner = parseSelector(when.pseudo, report);
  const result = [];
  for (const term of inner) {
    if (
      term.relations != null ||
      term.media != null ||
      term.nth != null ||
      term.container != null
    ) {
      report(
        `unsupported condition inside when.${when.relation}(): "${when.pseudo}"`,
      );
      continue;
    }
    result.push({
      ...ALWAYS,
      relations: [[relation, when.marker, term.require, term.forbid]],
    });
  }
  return result;
}

// --- Media queries -----------------------------------------------------------------

/**
 * Media features the native side evaluates against the surface. Anything else
 * is decided here, from `environment` (the platform the build targets).
 */
const NATIVE_MEDIA_FEATURES = new Set([
  'width',
  'height',
  'aspect-ratio',
  'orientation',
  'resolution',
  'prefers-color-scheme',
  'prefers-reduced-motion',
  'prefers-contrast',
  'forced-colors',
  'hover',
  'any-hover',
  'pointer',
  'any-pointer',
]);

const STATIC_MEDIA_FEATURES = {
  color: true,
  'color-gamut': value => value === 'srgb' || value === 'p3' || value == null,
  'dynamic-range': value => value == null || value === 'standard',
  'inverted-colors': value => (value == null ? false : value === 'none'),
  monochrome: value => (value == null ? false : Number(value) === 0),
  scripting: value => value == null || value === 'enabled',
  update: value => value == null || value === 'fast',
  grid: value => (value == null ? false : Number(value) === 0),
  'display-mode': value => value === 'standalone' || value === 'fullscreen',
  'prefers-reduced-transparency': value =>
    value == null ? false : value === 'no-preference',
  'overflow-block': value => value === 'scroll',
  'overflow-inline': value => value === 'scroll',
};

/** Parses `@media <query-list>` (mediaqueries-4) to a disjunction. */
function parseMedia(query, report) {
  const text = query.replace(/^@media\s*/i, '').trim();
  const result = [];
  for (const part of splitList(text)) {
    result.push(...parseMediaQuery(part, report));
  }
  return dedupe(result);
}

function parseMediaQuery(text, report) {
  let query = text.trim().toLowerCase();
  let negated = false;
  const typeMatch =
    /^(not\s+|only\s+)?(all|screen|print|speech)\b\s*(?:and\s+)?/.exec(query);
  if (typeMatch != null) {
    negated = typeMatch[1]?.trim() === 'not';
    const type = typeMatch[2];
    query = query.slice(typeMatch[0].length).trim();
    if (query === '') {
      const matches = type === 'all' || type === 'screen';
      return matches !== negated ? [ALWAYS] : [];
    }
    if (type === 'print' || type === 'speech') {
      return negated ? [ALWAYS] : [];
    }
  }
  const condition = parseMediaCondition(query, report);
  if (condition == null) {
    return [];
  }
  return negated ? negateMedia(condition) : condition;
}

// `<media-condition>`: `not <in-parens>`, or in-parens joined by `and`/`or`
function parseMediaCondition(text, report) {
  const trimmed = text.trim();
  if (trimmed.startsWith('not ')) {
    const inner = parseMediaCondition(trimmed.slice(4), report);
    return inner == null ? null : negateMedia(inner);
  }
  const parts = splitMediaParens(trimmed);
  if (parts == null) {
    report(`unsupported media query "${text}"`);
    return null;
  }
  let result = null;
  let joiner = null;
  for (const part of parts) {
    if (part === 'and' || part === 'or') {
      joiner = part;
      continue;
    }
    const term = parseMediaInParens(part, report);
    if (term == null) {
      return null;
    }
    if (result == null) {
      result = term;
    } else if (joiner === 'or') {
      result = dedupe([...result, ...term]);
    } else {
      result = andAll(result, term);
    }
  }
  return result ?? [ALWAYS];
}

function splitMediaParens(text) {
  const parts = [];
  let i = 0;
  while (i < text.length) {
    if (/\s/.test(text[i])) {
      i++;
      continue;
    }
    if (text[i] === '(') {
      let depth = 0;
      const start = i;
      for (; i < text.length; i++) {
        if (text[i] === '(') {
          depth++;
        } else if (text[i] === ')') {
          depth--;
          if (depth === 0) {
            i++;
            break;
          }
        }
      }
      if (depth !== 0) {
        return null;
      }
      parts.push(text.slice(start, i));
      continue;
    }
    const word = /^(and|or|not)\b/.exec(text.slice(i));
    if (word == null) {
      return null;
    }
    parts.push(word[1]);
    i += word[1].length;
  }
  return parts;
}

function parseMediaInParens(part, report) {
  const inner = part.slice(1, -1).trim();
  if (inner.startsWith('(') || inner.startsWith('not ')) {
    return parseMediaCondition(inner, report);
  }
  // Range syntax: `width >= 600px`, `400px <= width <= 700px`
  const range =
    /^(.+?)\s*(<=|>=|<|>|=)\s*(.+?)(?:\s*(<=|>=|<|>|=)\s*(.+))?$/.exec(inner);
  if (range != null && !inner.includes(':')) {
    const [, a, op1, b, op2, c] = range;
    if (op2 == null) {
      if (isFeatureName(a)) {
        return mediaFeature(a.trim(), op1, b.trim(), report);
      }
      return mediaFeature(b.trim(), flip(op1), a.trim(), report);
    }
    const low = mediaFeature(b.trim(), flip(op1), a.trim(), report);
    const high = mediaFeature(b.trim(), op2, c.trim(), report);
    return low == null || high == null ? null : andAll(low, high);
  }
  const colon = inner.indexOf(':');
  if (colon < 0) {
    return mediaFeature(inner, null, null, report);
  }
  let name = inner.slice(0, colon).trim();
  const value = inner.slice(colon + 1).trim();
  let op = '=';
  if (name.startsWith('min-')) {
    name = name.slice(4);
    op = '>=';
  } else if (name.startsWith('max-')) {
    name = name.slice(4);
    op = '<=';
  }
  return mediaFeature(name, op, value, report);
}

function isFeatureName(text) {
  return /^[a-z-]+$/.test(text.trim());
}

function flip(op) {
  return {'<': '>', '>': '<', '<=': '>=', '>=': '<=', '=': '='}[op];
}

function mediaFeature(name, op, value, report) {
  if (name.startsWith('-webkit-')) {
    const unprefixed = name.slice('-webkit-'.length);
    if (unprefixed === 'device-pixel-ratio') {
      return mediaFeature('resolution', op, `${value}dppx`, report);
    }
    if (unprefixed.startsWith('min-device-pixel-ratio')) {
      return mediaFeature('resolution', '>=', `${value}dppx`, report);
    }
    if (unprefixed.startsWith('max-device-pixel-ratio')) {
      return mediaFeature('resolution', '<=', `${value}dppx`, report);
    }
  }
  if (name === 'device-width' || name === 'device-height') {
    return mediaFeature(name.slice('device-'.length), op, value, report);
  }
  if (name in STATIC_MEDIA_FEATURES) {
    const test = STATIC_MEDIA_FEATURES[name];
    const matches = typeof test === 'function' ? test(value) : test;
    return matches ? [ALWAYS] : [];
  }
  if (!NATIVE_MEDIA_FEATURES.has(name)) {
    report(`unsupported media feature "${name}"`);
    return null;
  }
  if (op == null) {
    // Boolean context: the feature is not its "none" value
    return [{...ALWAYS, media: [[name, '?', 0]]}];
  }
  const numeric = mediaValue(name, value);
  if (numeric == null) {
    report(`unsupported media feature value "${name}: ${value}"`);
    return null;
  }
  return [{...ALWAYS, media: [[name, op, numeric]]}];
}

function mediaValue(name, value) {
  switch (name) {
    case 'width':
    case 'height': {
      const match = /^([+-]?(?:\d+\.?\d*|\.\d+))(px|em|rem)?$/.exec(value);
      if (match == null) {
        return null;
      }
      const amount = Number(match[1]);
      return match[2] === 'em' || match[2] === 'rem' ? amount * 16 : amount;
    }
    case 'aspect-ratio': {
      const [w, h] = value.split('/').map(part => Number(part.trim()));
      return h == null ? w : w / h;
    }
    case 'resolution': {
      const match = /^([+-]?(?:\d+\.?\d*|\.\d+))(dppx|x|dpi|dpcm)$/.exec(value);
      if (match == null) {
        return null;
      }
      const amount = Number(match[1]);
      return match[2] === 'dpi'
        ? amount / 96
        : match[2] === 'dpcm'
          ? (amount * 2.54) / 96
          : amount;
    }
    default:
      return /^[a-z-]+$/.test(value) ? value : null;
  }
}

const NEGATED_OP = {
  '=': '!=',
  '!=': '=',
  '>=': '<',
  '<=': '>',
  '>': '<=',
  '<': '>=',
  '?': '!?',
  '!?': '?',
};

function negateMedia(disjunction) {
  let result = [ALWAYS];
  for (const term of disjunction) {
    if (term.media == null) {
      // A term that always matches negates to never
      return [];
    }
    result = andAll(
      result,
      term.media.map(([name, op, value]) => ({
        ...ALWAYS,
        media: [[name, NEGATED_OP[op], value]],
      })),
    );
  }
  return result;
}

// --- @supports and @container ----------------------------------------------------------

/**
 * `@supports` decided at build time: a declaration is supported when the
 * lowering below turns it into a React Native prop.
 */
function parseSupports(key, supportsDeclaration, report) {
  const text = key.replace(/^@supports\s*/i, '').trim();
  const result = evaluateSupports(text, supportsDeclaration, report);
  return result == null ? [] : result ? [ALWAYS] : [];
}

function evaluateSupports(text, supportsDeclaration, report) {
  const trimmed = text.trim();
  if (trimmed.startsWith('not ')) {
    const inner = evaluateSupports(
      trimmed.slice(4),
      supportsDeclaration,
      report,
    );
    return inner == null ? null : !inner;
  }
  const parts = splitMediaParens(trimmed.replace(/selector\(/g, '(selector '));
  if (parts == null) {
    report(`unsupported @supports condition "${text}"`);
    return null;
  }
  let result = null;
  let joiner = null;
  for (const part of parts) {
    if (part === 'and' || part === 'or') {
      joiner = part;
      continue;
    }
    const inner = part.slice(1, -1).trim();
    let value;
    if (inner.startsWith('(') || inner.startsWith('not ')) {
      value = evaluateSupports(inner, supportsDeclaration, report);
    } else if (inner.startsWith('selector ')) {
      const probe = [];
      parseSelector(inner.slice('selector '.length), message =>
        probe.push(message),
      );
      value = probe.length === 0;
    } else {
      const colon = inner.indexOf(':');
      value =
        colon > 0 &&
        supportsDeclaration(
          inner.slice(0, colon).trim(),
          inner.slice(colon + 1).trim(),
        );
    }
    if (value == null) {
      return null;
    }
    result =
      result == null
        ? value
        : joiner === 'or'
          ? result || value
          : result && value;
  }
  return result ?? true;
}

/**
 * `@container [<name>] <condition>`: size features of the nearest query
 * container, evaluated natively after layout.
 */
function parseContainer(key, report) {
  const text = key.replace(/^@container\s*/i, '').trim();
  const named = /^([a-zA-Z_][\w-]*)\s+(.*)$/.exec(text);
  let name = null;
  let condition = text;
  if (named != null && named[1] !== 'not') {
    name = named[1];
    condition = named[2];
  }
  const media = parseMediaCondition(condition, report);
  if (media == null) {
    return [];
  }
  // The at-rule reads one container, which must answer every feature of the
  // query, its alternatives included: a block-axis feature anywhere needs a
  // `size` container
  const blockAxis = media.some(
    term => term.media?.some(([feature]) => feature !== 'width') ?? false,
  );
  const result = [];
  for (const term of media) {
    if (term.media == null) {
      result.push(ALWAYS);
      continue;
    }
    if (
      term.media.some(
        ([feature]) =>
          !['width', 'height', 'aspect-ratio', 'orientation'].includes(feature),
      )
    ) {
      report(`unsupported container feature in "${key}"`);
      continue;
    }
    result.push({
      ...ALWAYS,
      container: term.media.map(([feature, op, value]) => [
        name,
        feature,
        op,
        value,
        key,
        blockAxis,
      ]),
    });
  }
  return result;
}

/**
 * Parses any condition key a StyleX value can use. `context` supplies
 * `report(message)` and `supportsDeclaration(property, value)`.
 */
function parseCondition(key, context) {
  if (key.startsWith('@media')) {
    return parseMedia(key, context.report);
  }
  if (key.startsWith('@supports')) {
    return parseSupports(key, context.supportsDeclaration, context.report);
  }
  if (key.startsWith('@container')) {
    return parseContainer(key, context.report);
  }
  if (key.startsWith(':') || key.startsWith('[')) {
    return parseSelector(key, context.report);
  }
  context.report(`unsupported condition "${key}"`);
  return [];
}

module.exports = {
  ALWAYS,
  RELATION,
  STATE,
  andAll,
  conditionPriority,
  decodeWhenKey,
  encodeWhenKey,
  parseCondition,
  propertyPriority,
};
