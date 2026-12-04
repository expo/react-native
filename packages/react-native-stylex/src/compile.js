/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @noflow
 * @format
 */

/* eslint-disable no-bitwise -- the name hash and the edge sets use bitwise arithmetic */

'use strict';

/**
 * StyleX namespaces compiled to React Native, and their merge.
 *
 * `compileNamespace` turns one namespace (`stylex.create({a: {...}})`'s `a`) into
 * a table from StyleX key to an entry: the RN props its unconditional value
 * lowers to, and the variants its conditions lower to. The build-time compiler
 * runs it on every namespace it can evaluate; the runtime runs it on the rest.
 *
 * `mergeEntries` is what `stylex.props()` computes on a cache miss, following
 * StyleX's cascade (`styleResolution: 'property-specificity'`): the last
 * namespace to set a key wins it whole, and the surviving keys apply in order of
 * StyleX's rule priority, so a longhand outranks a shorthand whatever the order
 * the namespaces came in.
 *
 * The result holds plain RN props (`style`) and, when anything needs the native
 * primitives, a `nativeStyle` payload:
 *
 *   v: [[condition, patch], ...]  variants in ascending priority, applied by
 *                                 the native side over the authored props when
 *                                 their condition holds
 *   r: {prop: expression}         unconditional values the native side
 *                                 finishes (custom properties, light-dark(),
 *                                 viewport and font-relative units)
 *   t: {'--name': value}          custom properties this element declares for
 *                                 its subtree
 *   m: [markerId, ...]            markers on this element, for `when.*`
 *
 * A condition is `[require, forbid, relations, media, nth, container]`, as in
 * conditions.js, with trailing nulls dropped.
 */

const {
  ALWAYS,
  andAll,
  conditionPriority,
  decodeWhenKey,
  parseCondition,
  propertyPriority,
} = require('./conditions');
const {
  findFunction,
  foldColors,
  foldMathFunctions,
  isNativeExpression,
  parseColor,
  parseLength,
  parseTransform,
  serializeColor,
  splitTopLevel,
} = require('./values');

// StyleX's aliases under 'property-specificity' (babel-plugin `aliases`): the
// key a property merges under
const ALIASES = {
  blockSize: 'height',
  inlineSize: 'width',
  minBlockSize: 'minHeight',
  minInlineSize: 'minWidth',
  maxBlockSize: 'maxHeight',
  maxInlineSize: 'maxWidth',
  borderHorizontalWidth: 'borderInlineWidth',
  borderHorizontalStyle: 'borderInlineStyle',
  borderHorizontalColor: 'borderInlineColor',
  borderVerticalWidth: 'borderBlockWidth',
  borderVerticalStyle: 'borderBlockStyle',
  borderVerticalColor: 'borderBlockColor',
  borderBlockStartColor: 'borderTopColor',
  borderBlockEndColor: 'borderBottomColor',
  borderBlockStartStyle: 'borderTopStyle',
  borderBlockEndStyle: 'borderBottomStyle',
  borderBlockStartWidth: 'borderTopWidth',
  borderBlockEndWidth: 'borderBottomWidth',
  borderStartColor: 'borderInlineStartColor',
  borderEndColor: 'borderInlineEndColor',
  borderStartStyle: 'borderInlineStartStyle',
  borderEndStyle: 'borderInlineEndStyle',
  borderStartWidth: 'borderInlineStartWidth',
  borderEndWidth: 'borderInlineEndWidth',
  borderTopStartRadius: 'borderStartStartRadius',
  borderTopEndRadius: 'borderStartEndRadius',
  borderBottomStartRadius: 'borderEndStartRadius',
  borderBottomEndRadius: 'borderEndEndRadius',
  marginBlockStart: 'marginTop',
  marginBlockEnd: 'marginBottom',
  marginStart: 'marginInlineStart',
  marginEnd: 'marginInlineEnd',
  marginHorizontal: 'marginInline',
  marginVertical: 'marginBlock',
  overflowBlock: 'overflowY',
  overflowInline: 'overflowX',
  paddingBlockStart: 'paddingTop',
  paddingBlockEnd: 'paddingBottom',
  paddingStart: 'paddingInlineStart',
  paddingEnd: 'paddingInlineEnd',
  paddingHorizontal: 'paddingInline',
  paddingVertical: 'paddingBlock',
  insetBlockStart: 'top',
  insetBlockEnd: 'bottom',
  start: 'insetInlineStart',
  end: 'insetInlineEnd',
  gridGap: 'gap',
  gridRowGap: 'rowGap',
  gridColumnGap: 'columnGap',
};

// Shorthands StyleX itself rejects, with the longhands to use instead
const REJECTED_SHORTHANDS = {
  all: 'it has no longhands to use instead',
  animation: 'use animationName, animationDuration and the other longhands',
  background: 'use backgroundColor, backgroundImage and the other longhands',
  border: 'use borderWidth, borderStyle and borderColor',
  borderInline:
    'use borderInlineWidth, borderInlineStyle and borderInlineColor',
  borderBlock: 'use borderBlockWidth, borderBlockStyle and borderBlockColor',
  borderTop: 'use borderTopWidth, borderTopStyle and borderTopColor',
  borderRight: 'use borderRightWidth, borderRightStyle and borderRightColor',
  borderBottom:
    'use borderBottomWidth, borderBottomStyle and borderBottomColor',
  borderLeft: 'use borderLeftWidth, borderLeftStyle and borderLeftColor',
  borderInlineStart:
    'use borderInlineStartWidth, borderInlineStartStyle and borderInlineStartColor',
  borderInlineEnd:
    'use borderInlineEndWidth, borderInlineEndStyle and borderInlineEndColor',
  borderHorizontal:
    'use borderInlineWidth, borderInlineStyle and borderInlineColor',
  borderVertical: 'use borderBlockWidth, borderBlockStyle and borderBlockColor',
  borderBlockStart: 'use borderTopWidth, borderTopStyle and borderTopColor',
  borderBlockEnd:
    'use borderBottomWidth, borderBottomStyle and borderBottomColor',
  borderStart:
    'use borderInlineStartWidth, borderInlineStartStyle and borderInlineStartColor',
  borderEnd:
    'use borderInlineEndWidth, borderInlineEndStyle and borderInlineEndColor',
};

// Properties whose value is a length (or a percentage of one)
const LENGTH_PROPERTIES = new Set([
  'width',
  'height',
  'minWidth',
  'minHeight',
  'maxWidth',
  'maxHeight',
  'top',
  'right',
  'bottom',
  'left',
  'inset',
  'insetBlock',
  'insetInline',
  'insetInlineStart',
  'insetInlineEnd',
  'margin',
  'marginTop',
  'marginRight',
  'marginBottom',
  'marginLeft',
  'marginBlock',
  'marginInline',
  'marginInlineStart',
  'marginInlineEnd',
  'padding',
  'paddingTop',
  'paddingRight',
  'paddingBottom',
  'paddingLeft',
  'paddingBlock',
  'paddingInline',
  'paddingInlineStart',
  'paddingInlineEnd',
  'gap',
  'rowGap',
  'columnGap',
  'flexBasis',
  'borderWidth',
  'borderTopWidth',
  'borderRightWidth',
  'borderBottomWidth',
  'borderLeftWidth',
  'borderBlockWidth',
  'borderInlineWidth',
  'borderInlineStartWidth',
  'borderInlineEndWidth',
  'borderRadius',
  'borderTopLeftRadius',
  'borderTopRightRadius',
  'borderBottomLeftRadius',
  'borderBottomRightRadius',
  'borderStartStartRadius',
  'borderStartEndRadius',
  'borderEndStartRadius',
  'borderEndEndRadius',
  'fontSize',
  'letterSpacing',
  'lineHeight',
  'outlineWidth',
  'outlineOffset',
]);

// Properties whose number is not a length
const UNITLESS_PROPERTIES = new Set([
  'opacity',
  'flex',
  'flexGrow',
  'flexShrink',
  'zIndex',
  'aspectRatio',
  'fontWeight',
  'animationIterationCount',
  'lineHeight',
  'lineClamp',
]);

// Properties passed through as React Native reads them, possibly renamed
const PASSTHROUGH = new Set([
  'alignContent',
  'alignItems',
  'alignSelf',
  'justifyContent',
  'justifyItems',
  'justifySelf',
  'flexDirection',
  'flexWrap',
  'display',
  'position',
  'direction',
  'boxSizing',
  'backfaceVisibility',
  'pointerEvents',
  'userSelect',
  'verticalAlign',
  'whiteSpace',
  'overflowWrap',
  'textOverflow',
  'textTransform',
  'textDecorationLine',
  'textDecorationStyle',
  'fontStyle',
  'objectFit',
  'mixBlendMode',
  'isolation',
  'cursor',
  'float',
  'clear',
  'listStyleType',
  'listStylePosition',
  'outlineStyle',
  'gridTemplateColumns',
  'gridTemplateRows',
  'gridTemplateAreas',
  'gridAutoColumns',
  'gridAutoRows',
  'gridAutoFlow',
  'gridArea',
  'gridColumn',
  'gridRow',
  'gridColumnStart',
  'gridColumnEnd',
  'gridRowStart',
  'gridRowEnd',
  'transitionProperty',
  'transitionDuration',
  'transitionDelay',
  'transitionTimingFunction',
  'animationDuration',
  'animationDelay',
  'animationTimingFunction',
  'animationDirection',
  'animationFillMode',
  'backgroundImage',
  'backgroundSize',
  'backgroundPosition',
  'backgroundRepeat',
  'filter',
  'boxShadow',
  'transformOrigin',
  'fontFamily',
  'borderStyle',
]);

// React Native's name for a StyleX property, where they differ
const RN_NAMES = {
  overflowX: 'overflow',
  overflowY: 'overflow',
  borderInlineStyle: 'borderStyle',
  borderBlockStyle: 'borderStyle',
  borderTopStyle: 'borderStyle',
  borderRightStyle: 'borderStyle',
  borderBottomStyle: 'borderStyle',
  borderLeftStyle: 'borderStyle',
  borderInlineStartStyle: 'borderStyle',
  borderInlineEndStyle: 'borderStyle',
};

/**
 * Properties with no React Native counterpart, and the reason given when one
 * is used. Hints that change no pixels are listed so their absence is
 * explained, not silent.
 */
const UNSUPPORTED = {
  accentColor: 'React Native controls take their tint from props',
  anchorName: 'React Native has no anchor positioning',
  appearance: 'React Native controls have no native appearance to reset',
  backdropFilter: 'React Native has no backdrop filter',
  backgroundAttachment: 'React Native has no background attachment',
  backgroundBlendMode: 'React Native has no background blend modes',
  backgroundClip: 'React Native has no background clipping',
  backgroundOrigin: 'React Native has no background origin',
  blockOverflow: 'React Native has no block overflow',
  breakAfter: 'React Native does not paginate',
  breakBefore: 'React Native does not paginate',
  breakInside: 'React Native does not paginate',
  captionSide: 'React Native has no tables',
  clipPath: 'React Native has no clip paths',
  columnCount: 'React Native has no multi-column layout',
  columnRule: 'React Native has no multi-column layout',
  columns: 'React Native has no multi-column layout',
  contain: 'a rendering hint React Native has no use for',
  containIntrinsicSize: 'React Native has no size containment',
  contentVisibility: 'a rendering hint React Native has no use for',
  counterIncrement: 'React Native has no generated counters',
  counterReset: 'React Native has no generated counters',
  emptyCells: 'React Native has no tables',
  fieldSizing: 'React Native text inputs size by their props',
  forcedColorAdjust: 'React Native has no forced colors mode',
  hyphens: 'React Native text has no hyphenation control',
  imageRendering: 'React Native images choose their own resampling',
  inset: null,
  maskImage: 'React Native has no masks',
  mask: 'React Native has no masks',
  maskSize: 'React Native has no masks',
  maskPosition: 'React Native has no masks',
  maskRepeat: 'React Native has no masks',
  offsetPath: 'React Native has no motion paths',
  order: 'React Native has no flex order; reorder the children',
  overflowAnchor: 'React Native has no scroll anchoring',
  overscrollBehavior: 'set bounces or overScrollMode on the scroll view',
  positionAnchor: 'React Native has no anchor positioning',
  positionArea: 'React Native has no anchor positioning',
  positionTry: 'React Native has no anchor positioning',
  positionTryFallbacks: 'React Native has no anchor positioning',
  positionTryOrder: 'React Native has no anchor positioning',
  positionVisibility: 'React Native has no anchor positioning',
  printColorAdjust: 'React Native does not print',
  quotes: 'React Native has no generated quotes',
  resize: 'React Native views cannot be resized by the user',
  rotate: null,
  scale: null,
  scrollBehavior: 'scroll views animate through their scrollTo options',
  scrollMargin: 'React Native has no scroll snapping margins',
  scrollPadding: 'React Native has no scroll snapping padding',
  scrollSnapAlign: 'use snapToInterval or snapToOffsets on the scroll view',
  scrollSnapStop: 'use snapToInterval or snapToOffsets on the scroll view',
  scrollSnapType: 'use snapToInterval or snapToOffsets on the scroll view',
  scrollbarColor: 'React Native scroll indicators take their style from props',
  scrollbarGutter: 'React Native scroll indicators take no space',
  scrollbarWidth: 'React Native scroll indicators take their style from props',
  shapeOutside: 'React Native floats are rectangles',
  tableLayout: 'React Native has no tables',
  tabSize: 'React Native text has no tab stops',
  textAlignLast: 'React Native text has no last-line alignment',
  textEmphasis: 'React Native text has no emphasis marks',
  textIndent: 'React Native text has no first-line indent',
  textRendering: 'a rendering hint React Native has no use for',
  textUnderlineOffset: 'React Native has no underline offset',
  textUnderlinePosition: 'React Native has no underline position',
  textWrap: 'React Native text has no balancing or pretty wrapping',
  textWrapMode: 'React Native text has no balancing or pretty wrapping',
  textWrapStyle: 'React Native text has no balancing or pretty wrapping',
  touchAction: 'React Native gestures are set by responders',
  translate: null,
  unicodeBidi: 'React Native text uses the platform bidi algorithm',
  viewTransitionClass: 'use the fork ViewTransition props',
  viewTransitionName: 'use the fork ViewTransition props',
  visibility: 'use display: none or opacity: 0',
  willChange: 'a rendering hint React Native has no use for',
  wordBreak: 'React Native text wraps at word boundaries',
  wordSpacing: 'React Native text has no word spacing',
  writingMode: 'React Native lays out horizontal text only',
  zoom: 'React Native has no zoom',
};
delete UNSUPPORTED.inset;
delete UNSUPPORTED.rotate;
delete UNSUPPORTED.scale;
delete UNSUPPORTED.translate;

const GLOBAL_KEYWORDS = new Set([
  'inherit',
  'initial',
  'unset',
  'revert',
  'revert-layer',
]);

const KEYFRAMES_PREFIX = '@rn-keyframes:';

// --- Lowering one declaration ---------------------------------------------------

/**
 * A declaration lowered for React Native: `s` holds constant RN props, `r`
 * expressions the native side finishes, and `p` values that wait for the
 * element's font size (`{em: factor}`), which the merge folds when the merged
 * style sets a constant `fontSize`. `x` holds the props for a pseudo-element
 * or an RN prop outside `style`.
 */
function fragment() {
  return {s: null, r: null, p: null};
}

function setStatic(target, prop, value) {
  target.s ??= {};
  target.s[prop] = value;
}

function setNative(target, prop, value) {
  target.r ??= {};
  target.r[prop] = value;
}

function setPending(target, prop, factor) {
  target.p ??= {};
  target.p[prop] = factor;
}

/**
 * Lowers `property: value` (value a string, number or null) into `target`.
 * Returns false and reports when React Native cannot express it.
 */
function lowerDeclaration(target, property, value, context) {
  if (property === 'WebkitLineClamp') {
    property = 'lineClamp';
  }
  if (value === null) {
    // StyleX's `null` unsets the property; RN resets it to its default
    for (const prop of rnProps(property)) {
      setStatic(target, prop, null);
    }
    return true;
  }
  if (Array.isArray(value)) {
    // Fallbacks (`firstThatWorks`): the first one React Native accepts
    for (const candidate of value) {
      const probe = fragment();
      if (
        lowerDeclaration(probe, property, candidate, {
          ...context,
          report: () => {},
        })
      ) {
        Object.assign(target, mergeFragments(target, probe));
        return true;
      }
    }
    context.report(
      `no value of ${property} is supported: ${JSON.stringify(value)}`,
    );
    return false;
  }
  if (typeof value === 'number') {
    return lowerNumber(target, property, value, context);
  }
  if (typeof value !== 'string') {
    context.report(`unsupported value for ${property}: ${String(value)}`);
    return false;
  }
  let text = value.trim();
  if (GLOBAL_KEYWORDS.has(text)) {
    // `inherit` and `unset` on an inherited property let the text cascade
    // supply it; `initial` is React Native's default. Either way the prop is
    // cleared.
    for (const prop of rnProps(property)) {
      setStatic(target, prop, null);
    }
    return true;
  }
  if (isNativeExpression(text)) {
    return lowerNativeExpression(target, property, text, context);
  }
  if (/(?:calc|min|max|clamp)\(/i.test(text)) {
    const folded = foldMathFunctions(text, null);
    if (folded == null) {
      if (text.includes('%') && LENGTH_PROPERTIES.has(property)) {
        return lowerNativeExpression(target, property, text, context);
      }
      context.report(
        `${property}: "${text}" mixes units React Native layout cannot combine`,
      );
      return false;
    }
    text = folded;
  }
  return lowerString(target, property, text, context);
}

function mergeFragments(a, b) {
  return {
    s: a.s || b.s ? {...a.s, ...b.s} : null,
    r: a.r || b.r ? {...a.r, ...b.r} : null,
    p: a.p || b.p ? {...a.p, ...b.p} : null,
  };
}

// The RN props a StyleX property sets, for clearing them
function rnProps(property) {
  switch (property) {
    case 'textDecoration':
      return [
        'textDecorationLine',
        'textDecorationStyle',
        'textDecorationColor',
      ];
    case 'flex':
      return ['flexGrow', 'flexShrink', 'flexBasis'];
    case 'transition':
      return [
        'transitionProperty',
        'transitionDuration',
        'transitionTimingFunction',
        'transitionDelay',
      ];
    case 'outline':
      return ['outlineWidth', 'outlineStyle', 'outlineColor'];
    case 'placeContent':
      return ['alignContent', 'justifyContent'];
    case 'placeItems':
      return ['alignItems', 'justifyItems'];
    case 'placeSelf':
      return ['alignSelf', 'justifySelf'];
    case 'animationName':
      return ['animationKeyframes'];
    case 'textShadow':
      return ['textShadowOffset', 'textShadowRadius', 'textShadowColor'];
    case 'fontVariantNumeric':
      return ['fontVariant'];
    case 'font':
      return [
        'fontStyle',
        'fontWeight',
        'fontSize',
        'lineHeight',
        'fontFamily',
      ];
    default:
      return [RN_NAMES[property] ?? property];
  }
}

function lowerNumber(target, property, value, context) {
  if (property === 'lineHeight') {
    // StyleX leaves a number on `line-height` unitless: a multiple of the
    // element's font size
    setPending(target, 'lineHeight', value);
    return true;
  }
  if (property === 'fontWeight') {
    setStatic(target, 'fontWeight', String(value));
    return true;
  }
  if (
    LENGTH_PROPERTIES.has(property) ||
    UNITLESS_PROPERTIES.has(property) ||
    property === 'flex'
  ) {
    if (property === 'flex') {
      setStatic(target, 'flexGrow', value);
      setStatic(target, 'flexShrink', 1);
      setStatic(target, 'flexBasis', '0%');
      return true;
    }
    setStatic(target, property, value);
    return true;
  }
  if (
    property === 'transitionDuration' ||
    property === 'transitionDelay' ||
    property === 'animationDuration' ||
    property === 'animationDelay'
  ) {
    setStatic(target, property, `${value}ms`);
    return true;
  }
  return lowerString(target, property, String(value), context);
}

function lowerNativeExpression(target, property, text, context) {
  // A single `em` length on a property other than `font-size` waits for the
  // merged font size; everything else is finished natively
  const em = /^([+-]?(?:\d+\.?\d*|\.\d+))em$/.exec(text);
  if (
    em != null &&
    property !== 'fontSize' &&
    LENGTH_PROPERTIES.has(property)
  ) {
    setPending(target, property, Number(em[1]));
    return true;
  }
  if (property === 'transform' || property === 'fontFamily') {
    if (!text.includes('var(')) {
      return lowerString(target, property, text, context);
    }
  }
  if (property in UNSUPPORTED || property in REJECTED_SHORTHANDS) {
    return lowerString(target, property, text, context);
  }
  const expanded = expandShorthand(property, text);
  if (expanded != null) {
    let ok = true;
    for (const [longhand, part] of expanded) {
      ok = lowerDeclaration(target, longhand, part, context) && ok;
    }
    return ok;
  }
  const rn = RN_NAMES[property] ?? property;
  if (!isKnownProperty(property)) {
    return lowerString(target, property, text, context);
  }
  setNative(target, rn, text);
  return true;
}

function isKnownProperty(property) {
  return (
    LENGTH_PROPERTIES.has(property) ||
    UNITLESS_PROPERTIES.has(property) ||
    PASSTHROUGH.has(property) ||
    isColorProperty(property) ||
    property === 'transform' ||
    property in RN_NAMES
  );
}

function isColorProperty(property) {
  return property === 'color' || property.endsWith('Color');
}

/**
 * Multi-value shorthands as the longhands React Native reads. A shorthand
 * React Native reads as written (one value) returns null.
 */
function expandShorthand(property, text) {
  const parts = splitTopLevel(text, ' ');
  const box = BOX_SHORTHANDS[property];
  if (box != null && parts.length > 1) {
    const [top, right = top, bottom = top, left = right] = parts;
    if (box.length === 2) {
      return parts.length === 2
        ? [
            [box[0], parts[0]],
            [box[1], parts[1]],
          ]
        : null;
    }
    if (parts.length === 2 && box.pair != null) {
      return [
        [box.pair[0], top],
        [box.pair[1], right],
      ];
    }
    return [
      [box[0], top],
      [box[1], right],
      [box[2], bottom],
      [box[3], left],
    ];
  }
  if (property === 'borderRadius' && parts.length > 1) {
    if (text.includes('/')) {
      return null;
    }
    const [tl, tr = tl, br = tl, bl = tr] = parts;
    return [
      ['borderTopLeftRadius', tl],
      ['borderTopRightRadius', tr],
      ['borderBottomRightRadius', br],
      ['borderBottomLeftRadius', bl],
    ];
  }
  if (property === 'gap' && parts.length === 2) {
    return [
      ['rowGap', parts[0]],
      ['columnGap', parts[1]],
    ];
  }
  if (property === 'overflow' && parts.length === 2) {
    return [
      ['overflowX', parts[0]],
      ['overflowY', parts[1]],
    ];
  }
  return null;
}

// Box shorthands: the longhands for 1-4 values, and the pair React Native
// reads for two values
const BOX_SHORTHANDS = {
  margin: Object.assign(
    ['marginTop', 'marginRight', 'marginBottom', 'marginLeft'],
    {
      pair: ['marginBlock', 'marginInline'],
    },
  ),
  padding: Object.assign(
    ['paddingTop', 'paddingRight', 'paddingBottom', 'paddingLeft'],
    {pair: ['paddingBlock', 'paddingInline']},
  ),
  inset: Object.assign(['top', 'right', 'bottom', 'left'], {
    pair: ['insetBlock', 'insetInline'],
  }),
  borderWidth: Object.assign(
    [
      'borderTopWidth',
      'borderRightWidth',
      'borderBottomWidth',
      'borderLeftWidth',
    ],
    {pair: ['borderBlockWidth', 'borderInlineWidth']},
  ),
  borderColor: Object.assign(
    [
      'borderTopColor',
      'borderRightColor',
      'borderBottomColor',
      'borderLeftColor',
    ],
    {pair: ['borderBlockColor', 'borderInlineColor']},
  ),
  borderStyle: ['borderStyle', 'borderStyle', 'borderStyle', 'borderStyle'],
  marginBlock: ['marginTop', 'marginBottom'],
  marginInline: ['marginInlineStart', 'marginInlineEnd'],
  paddingBlock: ['paddingTop', 'paddingBottom'],
  paddingInline: ['paddingInlineStart', 'paddingInlineEnd'],
  insetBlock: ['top', 'bottom'],
  insetInline: ['insetInlineStart', 'insetInlineEnd'],
  borderBlockWidth: ['borderTopWidth', 'borderBottomWidth'],
  borderInlineWidth: ['borderInlineStartWidth', 'borderInlineEndWidth'],
  borderBlockColor: ['borderTopColor', 'borderBottomColor'],
  borderInlineColor: ['borderInlineStartColor', 'borderInlineEndColor'],
};

function lowerString(target, property, text, context) {
  if (property in UNSUPPORTED) {
    context.report(`${property} is not supported: ${UNSUPPORTED[property]}`);
    return false;
  }
  if (property in REJECTED_SHORTHANDS) {
    context.report(
      `${property} is not supported by StyleX: ${REJECTED_SHORTHANDS[property]}`,
    );
    return false;
  }
  const expanded = expandShorthand(property, text);
  if (expanded != null) {
    let ok = true;
    for (const [longhand, part] of expanded) {
      if (longhand === 'borderStyle' && part !== expanded[0][1]) {
        context.report(
          'borderStyle: React Native draws one style on every side',
        );
        ok = false;
        continue;
      }
      ok = lowerDeclaration(target, longhand, part, context) && ok;
    }
    return ok;
  }
  if (isColorProperty(property)) {
    return lowerColor(target, property, text, context);
  }
  if (LENGTH_PROPERTIES.has(property)) {
    return lowerLength(target, property, text, context);
  }
  switch (property) {
    case 'opacity': {
      const opacity = text.endsWith('%')
        ? parseFloat(text) / 100
        : Number(text);
      if (Number.isNaN(opacity)) {
        break;
      }
      setStatic(target, 'opacity', opacity);
      return true;
    }
    case 'flexGrow':
    case 'flexShrink':
    case 'zIndex':
    case 'animationIterationCount': {
      if (text === 'auto' && property === 'zIndex') {
        setStatic(target, 'zIndex', null);
        return true;
      }
      if (text === 'infinite') {
        setStatic(target, property, text);
        return true;
      }
      const number = Number(text);
      if (Number.isNaN(number)) {
        break;
      }
      setStatic(target, property, number);
      return true;
    }
    case 'fontWeight': {
      const weights = {
        normal: '400',
        bold: '700',
        lighter: '300',
        bolder: '700',
      };
      setStatic(target, 'fontWeight', weights[text] ?? text);
      return true;
    }
    case 'aspectRatio': {
      if (text === 'auto') {
        setStatic(target, 'aspectRatio', null);
        return true;
      }
      const [w, h] = text.split('/').map(part => Number(part.trim()));
      if (Number.isNaN(w) || (h != null && (Number.isNaN(h) || h === 0))) {
        break;
      }
      setStatic(target, 'aspectRatio', h == null ? w : w / h);
      return true;
    }
    case 'flex': {
      const parts = splitTopLevel(text, ' ');
      if (text === 'none') {
        setStatic(target, 'flexGrow', 0);
        setStatic(target, 'flexShrink', 0);
        setStatic(target, 'flexBasis', 'auto');
        return true;
      }
      if (text === 'auto') {
        setStatic(target, 'flexGrow', 1);
        setStatic(target, 'flexShrink', 1);
        setStatic(target, 'flexBasis', 'auto');
        return true;
      }
      const numbers = parts.filter(part =>
        /^[+-]?(?:\d+\.?\d*|\.\d+)$/.test(part),
      );
      const basis = parts.find(part => !numbers.includes(part));
      setStatic(
        target,
        'flexGrow',
        numbers.length > 0 ? Number(numbers[0]) : 1,
      );
      setStatic(
        target,
        'flexShrink',
        numbers.length > 1 ? Number(numbers[1]) : 1,
      );
      if (basis != null) {
        return lowerLength(target, 'flexBasis', basis, context);
      }
      setStatic(target, 'flexBasis', numbers.length > 0 ? '0%' : 'auto');
      return true;
    }
    case 'flexFlow': {
      for (const part of splitTopLevel(text, ' ')) {
        setStatic(
          target,
          /wrap/.test(part) ? 'flexWrap' : 'flexDirection',
          part,
        );
      }
      return true;
    }
    case 'placeContent':
    case 'placeItems':
    case 'placeSelf': {
      const parts = splitTopLevel(text, ' ');
      const [align, justify = parts[0]] = parts;
      const names = {
        placeContent: ['alignContent', 'justifyContent'],
        placeItems: ['alignItems', 'justifyItems'],
        placeSelf: ['alignSelf', 'justifySelf'],
      }[property];
      setStatic(target, names[0], align);
      setStatic(target, names[1], justify);
      return true;
    }
    case 'display':
      setStatic(target, property, text === '-webkit-box' ? 'block' : text);
      return true;
    case 'overflow':
    case 'overflowX':
    case 'overflowY': {
      const map = {
        clip: 'hidden',
        auto: 'scroll',
        hidden: 'hidden',
        scroll: 'scroll',
        visible: 'visible',
      };
      if (!(text in map)) {
        break;
      }
      if (property !== 'overflow') {
        // React Native clips both axes or neither; the axis that clips wins
        setStatic(target, 'overflow', map[text]);
        return true;
      }
      setStatic(target, 'overflow', map[text]);
      return true;
    }
    case 'transform': {
      const transform = parseTransform(text, null);
      if (transform == null) {
        context.report(`transform "${text}" has no React Native equivalent`);
        return false;
      }
      setStatic(target, 'transform', transform);
      return true;
    }
    case 'translate':
    case 'rotate':
    case 'scale': {
      const transform = individualTransform(property, text);
      if (transform == null) {
        break;
      }
      // Composed into `transform` by the merge, before it (css-transforms-2 §6)
      setStatic(target, `$${property}`, transform);
      return true;
    }
    case 'textDecoration': {
      for (const part of splitTopLevel(text, ' ')) {
        if (/^(none|underline|overline|line-through)$/.test(part)) {
          setStatic(target, 'textDecorationLine', part);
        } else if (/^(solid|double|dotted|dashed|wavy)$/.test(part)) {
          setStatic(target, 'textDecorationStyle', part);
        } else {
          lowerColor(target, 'textDecorationColor', part, context);
        }
      }
      return true;
    }
    case 'textShadow': {
      if (text === 'none') {
        setStatic(target, 'textShadowRadius', 0);
        setStatic(target, 'textShadowColor', null);
        return true;
      }
      const shadow = parseShadow(text);
      if (shadow == null) {
        break;
      }
      setStatic(target, 'textShadowOffset', {
        width: shadow.x,
        height: shadow.y,
      });
      setStatic(target, 'textShadowRadius', shadow.blur);
      if (shadow.color != null) {
        setStatic(target, 'textShadowColor', shadow.color);
      }
      return true;
    }
    case 'outline': {
      if (text === 'none' || text === '0') {
        setStatic(target, 'outlineWidth', 0);
        return true;
      }
      for (const part of splitTopLevel(text, ' ')) {
        if (
          /^(none|solid|dashed|dotted|double|groove|ridge|inset|outset|auto)$/.test(
            part,
          )
        ) {
          setStatic(target, 'outlineStyle', part === 'auto' ? 'solid' : part);
        } else if (parseLength(part, null) != null) {
          lowerLength(target, 'outlineWidth', part, context);
        } else {
          lowerColor(target, 'outlineColor', part, context);
        }
      }
      return true;
    }
    case 'transition': {
      const items = splitTopLevel(text, ',').map(item =>
        splitTopLevel(item, ' '),
      );
      const properties = [];
      const durations = [];
      const delays = [];
      const easings = [];
      for (const parts of items) {
        let property_ = 'all';
        const times = [];
        let easing = 'ease';
        for (const part of parts) {
          if (/^[+-]?(?:\d+\.?\d*|\.\d+)m?s$/.test(part)) {
            times.push(part);
          } else if (
            /^(ease|ease-in|ease-out|ease-in-out|linear|step-start|step-end)$/.test(
              part,
            ) ||
            /^(cubic-bezier|steps|linear)\(/.test(part)
          ) {
            easing = part;
          } else if (part !== 'allow-discrete' && part !== 'normal') {
            property_ = part;
          }
        }
        properties.push(property_);
        durations.push(times[0] ?? '0s');
        delays.push(times[1] ?? '0s');
        easings.push(easing);
      }
      setStatic(target, 'transitionProperty', properties.join(', '));
      setStatic(target, 'transitionDuration', durations.join(', '));
      setStatic(target, 'transitionDelay', delays.join(', '));
      setStatic(target, 'transitionTimingFunction', easings.join(', '));
      return true;
    }
    case 'animationName': {
      // A compiled keyframes name holds JSON, commas included, so a list
      // splits only where the next name starts
      const names = text.includes(KEYFRAMES_PREFIX)
        ? text.split(new RegExp(`,\\s*(?=${KEYFRAMES_PREFIX})`))
        : splitTopLevel(text, ',');
      if (text === 'none') {
        setStatic(target, 'animationKeyframes', null);
        return true;
      }
      if (names.length > 1) {
        context.report(
          'animationName: the native animation backend runs one animation per view',
        );
      }
      if (!names[0].startsWith(KEYFRAMES_PREFIX)) {
        context.report(
          `animationName "${names[0]}" is not a stylex.keyframes() name`,
        );
        return false;
      }
      setStatic(
        target,
        'animationKeyframes',
        names[0].slice(KEYFRAMES_PREFIX.length),
      );
      return true;
    }
    case 'fontVariant':
    case 'fontVariantNumeric':
    case 'fontVariantCaps':
    case 'fontVariantLigatures': {
      if (text === 'normal') {
        setStatic(target, 'fontVariant', []);
        return true;
      }
      setStatic(target, 'fontVariant', splitTopLevel(text, ' '));
      return true;
    }
    case 'fontFamily': {
      setStatic(target, 'fontFamily', text);
      return true;
    }
    case 'font':
      return lowerFont(target, text, context);
    case 'textAlign': {
      const map = {start: 'left', end: 'right', 'match-parent': 'auto'};
      setStatic(target, 'textAlign', map[text] ?? text);
      return true;
    }
    case 'boxShadow':
    case 'filter':
    case 'backgroundImage':
      setStatic(target, property, foldColors(text));
      return true;
    case 'content':
      // Read by the JSX runtime for a pseudo-element's text
      setStatic(target, '$content', parseContent(text));
      return true;
    case 'containerType':
    case 'containerName':
    case 'container':
      return lowerContainer(target, property, text);
    case 'colorScheme':
      // Inherited, and read by the native side where `light-dark()` resolves
      setStatic(target, '$colorScheme', text);
      return true;
    case 'position':
      if (text === 'fixed') {
        context.report(
          'position: fixed is laid out as absolute: React Native has no viewport-fixed boxes',
        );
        setStatic(target, 'position', 'absolute');
        return true;
      }
      if (text === 'sticky') {
        context.report(
          'position: sticky is not supported; use a ScrollView sticky header',
        );
        setStatic(target, 'position', 'relative');
        return true;
      }
      setStatic(target, 'position', text);
      return true;
    case 'transitionBehavior':
      return true;
    default:
      if (PASSTHROUGH.has(property)) {
        setStatic(target, RN_NAMES[property] ?? property, text);
        return true;
      }
      if (property in RN_NAMES) {
        if (
          RN_NAMES[property] === 'borderStyle' &&
          property !== 'borderStyle'
        ) {
          // Lowered, with a note: the one style styles every side
          context.report(
            'React Native has one border style for all sides, so this styles every side',
          );
        }
        setStatic(target, RN_NAMES[property], text);
        return true;
      }
      context.report(`${property} is not supported by React Native`);
      return false;
  }
  context.report(`unsupported value for ${property}: "${text}"`);
  return false;
}

function lowerLength(target, property, text, context) {
  if (
    text === 'auto' ||
    text === 'max-content' ||
    text === 'min-content' ||
    text === 'fit-content' ||
    text === 'stretch' ||
    text === 'none' ||
    text === 'normal'
  ) {
    if (
      text === 'normal' &&
      (property === 'lineHeight' || property === 'letterSpacing')
    ) {
      setStatic(target, property, null);
      return true;
    }
    if (text === 'none' && property.startsWith('max')) {
      setStatic(target, property, null);
      return true;
    }
    if (text === 'normal' && (property === 'gap' || property.endsWith('Gap'))) {
      setStatic(target, property, 0);
      return true;
    }
    setStatic(target, property, text === 'min-content' ? 'fit-content' : text);
    return true;
  }
  if (text.endsWith('%')) {
    const amount = parseFloat(text);
    if (Number.isNaN(amount)) {
      return false;
    }
    if (property === 'lineHeight') {
      setPending(target, 'lineHeight', amount / 100);
      return true;
    }
    if (property === 'fontSize') {
      context.report(
        'fontSize: percentages of the inherited size are not supported',
      );
      return false;
    }
    setStatic(target, property, `${amount}%`);
    return true;
  }
  if (property === 'lineHeight' && /^[+-]?(?:\d+\.?\d*|\.\d+)$/.test(text)) {
    setPending(target, 'lineHeight', Number(text));
    return true;
  }
  if (property === 'fontSize') {
    const sizes = {
      'xx-small': 9,
      'x-small': 10,
      small: 13,
      medium: 16,
      large: 18,
      'x-large': 24,
      'xx-large': 32,
      'xxx-large': 48,
    };
    if (text in sizes) {
      setStatic(target, 'fontSize', sizes[text]);
      return true;
    }
  }
  if (property.endsWith('Width') && property.startsWith('border')) {
    const widths = {thin: 1, medium: 3, thick: 5};
    if (text in widths) {
      setStatic(target, property, widths[text]);
      return true;
    }
  }
  const length = parseLength(text, null);
  if (length == null) {
    context.report(
      `${property}: "${text}" is not a length React Native supports`,
    );
    return false;
  }
  setStatic(target, property, length);
  return true;
}

function lowerColor(target, property, text, context) {
  const rn = RN_NAMES[property] ?? property;
  if (text === 'currentcolor' || text === 'currentColor') {
    if (property === 'color') {
      setStatic(target, 'color', null);
      return true;
    }
    // The native side resolves `currentcolor` against the element's color
    setNative(target, rn, 'currentcolor');
    return true;
  }
  if (/currentcolor/i.test(text)) {
    // A color function of the element's color, which the native side knows
    setNative(target, rn, text);
    return true;
  }
  const color = parseColor(text);
  if (color == null) {
    context.report(`${property}: "${text}" is not a color`);
    return false;
  }
  setStatic(target, rn, serializeColor(color));
  return true;
}

function lowerFont(target, text, context) {
  // `font: [style] [variant] [weight] size[/line-height] family`
  const match =
    /^((?:(?:italic|oblique|normal|small-caps|bold|bolder|lighter|\d{3})\s+)*)([^\s/]+)(?:\s*\/\s*(\S+))?\s+(.+)$/.exec(
      text,
    );
  if (match == null) {
    context.report(
      `font: "${text}" is not a font shorthand React Native supports`,
    );
    return false;
  }
  const [, prefix, size, lineHeight, family] = match;
  setStatic(target, 'fontStyle', 'normal');
  setStatic(target, 'fontWeight', '400');
  for (const part of prefix.trim().split(/\s+/).filter(Boolean)) {
    if (part === 'italic' || part === 'oblique') {
      setStatic(target, 'fontStyle', 'italic');
    } else if (
      /^\d{3}$/.test(part) ||
      part === 'bold' ||
      part === 'bolder' ||
      part === 'lighter'
    ) {
      lowerString(target, 'fontWeight', part, context);
    }
  }
  lowerLength(target, 'fontSize', size, context);
  if (lineHeight != null) {
    lowerLength(target, 'lineHeight', lineHeight, context);
  } else {
    setStatic(target, 'lineHeight', null);
  }
  setStatic(target, 'fontFamily', family);
  return true;
}

function lowerContainer(target, property, text) {
  if (property === 'container') {
    const [names, type] = text.split('/').map(part => part.trim());
    if (type == null) {
      setStatic(target, '$containerType', names);
      return true;
    }
    setStatic(target, '$containerName', names);
    setStatic(target, '$containerType', type);
    return true;
  }
  setStatic(
    target,
    property === 'containerType' ? '$containerType' : '$containerName',
    text,
  );
  return true;
}

function parseContent(text) {
  if (text === 'none' || text === 'normal') {
    return null;
  }
  const quoted = /^(["'])(.*)\1$/s.exec(text);
  if (quoted != null) {
    return quoted[2].replace(/\\([0-9a-fA-F]{1,6})\s?/g, (_, hex) =>
      String.fromCodePoint(parseInt(hex, 16)),
    );
  }
  return '';
}

function parseShadow(text) {
  const parts = splitTopLevel(text, ' ');
  const lengths = [];
  let color = null;
  for (const part of parts) {
    const length = parseLength(part, null);
    if (length != null) {
      lengths.push(length);
    } else {
      const parsed = parseColor(part);
      if (parsed == null) {
        return null;
      }
      color = serializeColor(parsed);
    }
  }
  if (lengths.length < 2) {
    return null;
  }
  return {x: lengths[0], y: lengths[1], blur: lengths[2] ?? 0, color};
}

function individualTransform(property, text) {
  if (text === 'none') {
    return [];
  }
  const parts = splitTopLevel(text, ' ');
  switch (property) {
    case 'translate':
      return parseTransform(`translate(${parts.slice(0, 2).join(', ')})`, null);
    case 'scale':
      return parseTransform(`scale(${parts.slice(0, 2).join(', ')})`, null);
    case 'rotate':
      return parts.length === 1
        ? parseTransform(`rotate(${parts[0]})`, null)
        : null;
  }
  return null;
}

// --- Conditional values ------------------------------------------------------------

/**
 * Flattens a StyleX value into its alternatives: `{default: a, ':hover': b,
 * '@media (min-width: 600px)': {default: c, ':hover': d}}` gives four, each
 * with its condition (a disjunction) and its added priority.
 */
function flattenConditional(value, condition, priority, context, out) {
  if (value == null || typeof value !== 'object' || Array.isArray(value)) {
    out.push({condition, priority, value});
    return out;
  }
  for (const key of Object.keys(value)) {
    const inner = value[key];
    if (key === 'default') {
      flattenConditional(inner, condition, priority, context, out);
      continue;
    }
    const parsed = parseCondition(key, context);
    if (parsed.length === 0) {
      continue;
    }
    flattenConditional(
      inner,
      andAll(condition, parsed),
      priority + conditionPriority(key),
      context,
      out,
    );
  }
  return out;
}

function isAlways(disjunction) {
  return (
    disjunction.length === 1 &&
    disjunction[0].require === 0 &&
    disjunction[0].forbid === 0 &&
    disjunction[0].relations == null &&
    disjunction[0].media == null &&
    disjunction[0].nth == null &&
    disjunction[0].container == null
  );
}

/** A conjunction in the payload's array form. */
function encodeCondition(term) {
  const encoded = [
    term.require,
    term.forbid,
    term.relations,
    term.media,
    term.nth,
    term.container,
  ];
  while (encoded.length > 2 && encoded[encoded.length - 1] == null) {
    encoded.pop();
  }
  return encoded;
}

// --- Namespaces ------------------------------------------------------------------------

/**
 * Compiles one namespace. `context.report(message)` receives what React
 * Native cannot express; the declaration is left out.
 */
function compileNamespace(raw, context) {
  const keys = [];
  const entries = {};
  const add = (key, entry) => {
    if (!(key in entries)) {
      keys.push(key);
    }
    entries[key] = entry;
  };
  for (const rawKey of Object.keys(raw)) {
    const value = raw[rawKey];
    const where = message => context.report(`${rawKey}: ${message}`);
    const scoped = {...context, report: where};
    if (rawKey.startsWith('::')) {
      if (value == null || typeof value !== 'object') {
        where('a pseudo-element takes a style object');
        continue;
      }
      for (const property of Object.keys(value)) {
        const key = `${rawKey} ${ALIASES[property] ?? property}`;
        add(
          key,
          compileProperty(
            ALIASES[property] ?? property,
            value[property],
            scoped,
            rawKey,
          ),
        );
      }
      continue;
    }
    if (rawKey.startsWith('--')) {
      add(rawKey, compileCustomProperty(rawKey, value, scoped));
      continue;
    }
    if (rawKey === '$$marker') {
      // Keyed by the marker, so markers of several namespaces all apply
      add(`$$marker ${value}`, {t: 0, m: value});
      continue;
    }
    if (rawKey.startsWith(':') || rawKey.startsWith('@')) {
      where(
        'conditions go inside a property value, as `{color: {default: ..., ":hover": ...}}`',
      );
      continue;
    }
    const property = ALIASES[rawKey] ?? rawKey;
    add(property, compileProperty(property, value, scoped, null));
  }
  return {keys, entries};
}

function compileProperty(property, value, context, pseudoElement) {
  const tier = propertyPriority(property) + (pseudoElement != null ? 5000 : 0);
  const alternatives = flattenConditional(value, [ALWAYS], 0, context, []);
  // The unconditional value is the highest-priority alternative whose
  // condition always holds (a default, or an `@supports` decided here)
  let base = null;
  let basePriority = -1;
  const variants = [];
  for (const alternative of alternatives) {
    // A `null` alternative declares nothing: under its condition the
    // property keeps what applies without it
    if (alternative.value === null) {
      continue;
    }
    const target = fragment();
    if (!lowerDeclaration(target, property, alternative.value, context)) {
      continue;
    }
    if (isAlways(alternative.condition)) {
      if (alternative.priority >= basePriority) {
        base = target;
        basePriority = alternative.priority;
      }
      continue;
    }
    for (const term of alternative.condition) {
      variants.push([
        tier + alternative.priority,
        encodeCondition(term),
        target,
      ]);
    }
  }
  // `b`: the extra priority of the condition the base holds under, as an
  // `@supports` the compiler decides
  const entry = {t: tier, f: base, v: variants.length > 0 ? variants : null};
  if (base != null && basePriority > 0) {
    entry.b = basePriority;
  }
  if (pseudoElement != null) {
    entry.pe = pseudoElement;
  }
  return entry;
}

/**
 * A custom property declaration. Its value is kept as CSS text for the native
 * side to substitute; a conditional value keeps its alternatives in priority
 * order, `[[condition, value], ...]`, with `null` for the unconditional one.
 */
function compileCustomProperty(name, value, context) {
  if (value == null || typeof value !== 'object' || Array.isArray(value)) {
    return {t: 1, tk: tokenText(value)};
  }
  const alternatives = flattenConditional(value, [ALWAYS], 0, context, []);
  const list = [];
  for (const alternative of alternatives.sort(
    (a, b) => a.priority - b.priority,
  )) {
    if (isAlways(alternative.condition)) {
      list.push([null, tokenText(alternative.value)]);
      continue;
    }
    for (const term of alternative.condition) {
      list.push([encodeCondition(term), tokenText(alternative.value)]);
    }
  }
  return {t: 1, tk: list};
}

function tokenText(value) {
  if (value == null) {
    return null;
  }
  if (Array.isArray(value)) {
    return String(value[0]);
  }
  if (typeof value === 'number') {
    return String(value);
  }
  return foldColors(String(value));
}

// --- References ------------------------------------------------------------------------

/**
 * Whether a `var()` reference as `property`'s value lowers as the value it
 * stands for would: a property of one component, which the native side
 * converts whole. A shorthand, a list or a transform is lowered by parsing
 * its value, which a reference hides.
 */
function takesReference(property) {
  const name = ALIASES[property] ?? property;
  if (name in BOX_SHORTHANDS || name === 'gap' || name === 'borderRadius') {
    return false;
  }
  return (
    LENGTH_PROPERTIES.has(name) ||
    (UNITLESS_PROPERTIES.has(name) && name !== 'flex') ||
    PASSTHROUGH.has(name) ||
    name.endsWith('Color')
  );
}

// --- Names -----------------------------------------------------------------------------

/**
 * The custom property name of `key` in a `defineVars` or `defineConsts` that
 * `scope` (the defining file and export) identifies: the key itself when it
 * starts with `--`, else a hash, so an importing file computes the same name
 * from the import alone.
 */
function customPropertyName(scope, key) {
  if (key.startsWith('--')) {
    return key;
  }
  return `--x${hash(`${scope}.${key}`)}`;
}

// FNV-1a, 32 bits, in base 36
function hash(text) {
  let value = 0x811c9dc5;
  for (let i = 0; i < text.length; i++) {
    value ^= text.charCodeAt(i);
    value = Math.imul(value, 0x01000193) >>> 0;
  }
  return value.toString(36);
}

// --- Merging ---------------------------------------------------------------------------

/**
 * Merges compiled namespaces (in `props()` order) into a props result. `finish`
 * converts the native patches' values the way React Native's view config would
 * (colors to numbers and the like); the build-time compiler passes none.
 */
function mergeEntries(namespaces, finish) {
  const merged = new Map();
  for (const namespace of namespaces) {
    for (const key of namespace.keys) {
      merged.delete(key);
      merged.set(key, namespace.entries[key]);
    }
  }
  const ordered = [];
  for (const [key, entry] of merged) {
    if (entry != null) {
      ordered.push([key, entry]);
    }
  }
  ordered.sort((a, b) => rank(a[1]) - rank(b[1]));

  const own = newBox();
  const pseudoElements = new Map();
  let tokens = null;
  let markers = null;
  for (const [key, entry] of ordered) {
    if (entry.tk !== undefined) {
      tokens ??= {};
      tokens[key] = entry.tk;
      continue;
    }
    if (entry.m != null) {
      markers ??= [];
      markers.push(entry.m);
      continue;
    }
    let box = own;
    if (entry.pe != null) {
      box = pseudoElements.get(entry.pe);
      if (box == null) {
        box = newBox();
        pseudoElements.set(entry.pe, box);
      }
    }
    if (entry.f != null) {
      applyFragment(box, entry.f, rank(entry));
    }
    if (entry.v != null) {
      for (const variant of entry.v) {
        box.variants.push(variant);
      }
    }
  }

  const result = finishBox(own, finish);
  if (tokens != null || markers != null) {
    const nativeStyle = {...(result.nativeStyle ?? null)};
    if (tokens != null) {
      nativeStyle.t = tokens;
    }
    if (markers != null) {
      nativeStyle.m = markers;
    }
    result.nativeStyle = nativeStyle;
  }
  for (const [name, box] of pseudoElements) {
    const finished = finishBox(box, finish);
    if (name === '::placeholder') {
      const color = finished.style?.color;
      if (color != null) {
        result.placeholderTextColor = color;
      }
    } else if (name === '::selection') {
      const color = finished.style?.backgroundColor ?? finished.style?.color;
      if (color != null) {
        result.selectionColor = color;
      }
    } else {
      result[
        name === '::before'
          ? '$$before'
          : name === '::after'
            ? '$$after'
            : `$$${name.slice(2)}`
      ] = finished;
    }
  }
  return result;
}

// The priority of an entry's unconditional value
function rank(entry) {
  return entry.t + (entry.b ?? 0);
}

function newBox() {
  return {style: {}, native: {}, pending: {}, ranks: {}, variants: []};
}

// Edge coverage and Yoga precedence of the box props, so a prop from a
// higher-priority StyleX rule displaces one Yoga would otherwise prefer
const T = 1;
const B = 2;
const L = 4;
const R = 8;
const S = 16;
const E = 32;
const HORIZONTAL = L | R | S | E;
const ALL = T | B | HORIZONTAL;
const EDGE_PROPS = {};
for (const [prefix, suffix] of [
  ['margin', ''],
  ['padding', ''],
  ['border', 'Width'],
  ['border', 'Color'],
]) {
  const name = part => `${prefix}${part}${suffix}`;
  EDGE_PROPS[name('')] = {group: name(''), edges: ALL, rank: 0};
  EDGE_PROPS[name('Block')] = {group: name(''), edges: T | B, rank: 1};
  EDGE_PROPS[name('Vertical')] = {group: name(''), edges: T | B, rank: 1};
  EDGE_PROPS[name('Inline')] = {group: name(''), edges: HORIZONTAL, rank: 1};
  EDGE_PROPS[name('Horizontal')] = {
    group: name(''),
    edges: HORIZONTAL,
    rank: 1,
  };
  EDGE_PROPS[name('Left')] = {group: name(''), edges: L, rank: 2};
  EDGE_PROPS[name('Right')] = {group: name(''), edges: R, rank: 2};
  EDGE_PROPS[name('Top')] = {group: name(''), edges: T, rank: 3};
  EDGE_PROPS[name('Bottom')] = {group: name(''), edges: B, rank: 3};
  EDGE_PROPS[name('Start')] = {group: name(''), edges: S, rank: 3};
  EDGE_PROPS[name('End')] = {group: name(''), edges: E, rank: 3};
  EDGE_PROPS[name('InlineStart')] = {group: name(''), edges: S, rank: 3};
  EDGE_PROPS[name('InlineEnd')] = {group: name(''), edges: E, rank: 3};
  EDGE_PROPS[name('BlockStart')] = {group: name(''), edges: T, rank: 3};
  EDGE_PROPS[name('BlockEnd')] = {group: name(''), edges: B, rank: 3};
}
Object.assign(EDGE_PROPS, {
  inset: {group: 'inset', edges: ALL, rank: 0},
  insetBlock: {group: 'inset', edges: T | B, rank: 1},
  insetInline: {group: 'inset', edges: HORIZONTAL, rank: 1},
  left: {group: 'inset', edges: L, rank: 2},
  right: {group: 'inset', edges: R, rank: 2},
  top: {group: 'inset', edges: T, rank: 3},
  bottom: {group: 'inset', edges: B, rank: 3},
  insetInlineStart: {group: 'inset', edges: S, rank: 3},
  insetInlineEnd: {group: 'inset', edges: E, rank: 3},
});

function applyFragment(box, fragment_, priority) {
  for (const source of [fragment_.s, fragment_.r, fragment_.p]) {
    if (source == null) {
      continue;
    }
    for (const prop of Object.keys(source)) {
      displaceOutranked(box, prop);
      delete box.style[prop];
      delete box.native[prop];
      delete box.pending[prop];
      box.ranks[prop] = priority;
    }
  }
  if (fragment_.s != null) {
    Object.assign(box.style, fragment_.s);
  }
  if (fragment_.r != null) {
    Object.assign(box.native, fragment_.r);
  }
  if (fragment_.p != null) {
    Object.assign(box.pending, fragment_.p);
  }
}

// Removes the props of the same box group that cover only edges `prop` also
// covers but that Yoga would prefer to it
function displaceOutranked(box, prop) {
  const edge = EDGE_PROPS[prop];
  if (edge == null) {
    return;
  }
  for (const target of [box.style, box.native, box.pending]) {
    for (const other of Object.keys(target)) {
      const otherEdge = EDGE_PROPS[other];
      if (
        otherEdge != null &&
        otherEdge.group === edge.group &&
        otherEdge.rank > edge.rank &&
        (otherEdge.edges & ~edge.edges) === 0
      ) {
        delete target[other];
      }
    }
  }
}

function finishBox(box, finish) {
  const style = box.style;
  const native = box.native;
  const variants = box.variants.sort((a, b) => a[0] - b[0]);

  // The font size the `em` values and unitless line heights resolve against:
  // a constant that no variant changes
  const fontSize = style.fontSize;
  const fontSizeIsFixed =
    typeof fontSize === 'number' &&
    !variants.some(
      ([, , f]) => f.s?.fontSize !== undefined || f.r?.fontSize !== undefined,
    );
  for (const prop of Object.keys(box.pending)) {
    const factor = box.pending[prop];
    if (fontSizeIsFixed) {
      style[prop] = round(factor * fontSize);
    } else {
      native[prop] = `${factor}em`;
    }
  }

  composeIndividualTransforms(style);

  const result = {};
  if (Object.keys(style).length > 0) {
    if (
      '$content' in style ||
      '$containerType' in style ||
      '$containerName' in style ||
      '$colorScheme' in style
    ) {
      extractMeta(style, result);
    }
    if (Object.keys(style).length > 0) {
      result.style = style;
    }
  }
  const nativeStyle = {};
  if (result.$$container != null) {
    nativeStyle.c = result.$$container;
    delete result.$$container;
  }
  if (result.$$colorScheme != null) {
    nativeStyle.s = result.$$colorScheme;
    delete result.$$colorScheme;
  }
  if (Object.keys(native).length > 0) {
    nativeStyle.r = native;
  }
  if (variants.length > 0) {
    const encoded = encodeVariants(
      variants,
      box,
      fontSizeIsFixed ? fontSize : null,
      finish,
    );
    if (encoded.length > 0) {
      nativeStyle.v = encoded;
    }
  }
  if (Object.keys(nativeStyle).length > 0) {
    result.nativeStyle = nativeStyle;
  }
  return result;
}

function extractMeta(style, result) {
  if ('$content' in style) {
    result.$$content = style.$content;
    delete style.$content;
  }
  if ('$colorScheme' in style) {
    result.$$colorScheme = style.$colorScheme;
    delete style.$colorScheme;
  }
  if ('$containerType' in style || '$containerName' in style) {
    const type = style.$containerType;
    delete style.$containerType;
    const names = style.$containerName;
    delete style.$containerName;
    // Read by the native side, which evaluates `@container` against the
    // container in effect: a variant may change a `normal` type
    result.$$container = {
      t: type ?? 'normal',
      n: names == null || names === 'none' ? [] : names.split(/\s+/),
    };
  }
}

function composeIndividualTransforms(style) {
  if (
    !('$translate' in style) &&
    !('$rotate' in style) &&
    !('$scale' in style)
  ) {
    return;
  }
  const composed = [
    ...(style.$translate ?? []),
    ...(style.$rotate ?? []),
    ...(style.$scale ?? []),
    ...(Array.isArray(style.transform) ? style.transform : []),
  ];
  delete style.$translate;
  delete style.$rotate;
  delete style.$scale;
  style.transform = composed;
}

/**
 * The variants as the native payload carries them. Consecutive variants with
 * the same condition share one patch. A patch also takes over the box props
 * of lower priority that Yoga would prefer to its own.
 */
function encodeVariants(variants, box, fontSize, finish) {
  const encoded = [];
  let previousKey = null;
  for (const [priority, condition, variantFragment] of variants) {
    const patch = {};
    for (const source of [variantFragment.s, variantFragment.r]) {
      if (source == null) {
        continue;
      }
      for (const prop of Object.keys(source)) {
        // The unconditional declaration of the prop applies under the
        // variant's condition too, and wins when its priority is higher, as
        // a longhand does over a conditional shorthand
        if ((box.ranks[prop] ?? -1) > priority) {
          continue;
        }
        patch[prop] = source[prop];
        takeOverOutranked(box, prop, source[prop], priority, patch);
      }
    }
    if (variantFragment.p != null) {
      for (const prop of Object.keys(variantFragment.p)) {
        if ((box.ranks[prop] ?? -1) > priority) {
          continue;
        }
        const factor = variantFragment.p[prop];
        patch[prop] =
          fontSize != null ? round(factor * fontSize) : `${factor}em`;
      }
    }
    composeIndividualTransforms(patch);
    // A variant whose every prop the base outranks changes nothing
    if (Object.keys(patch).length === 0) {
      continue;
    }
    const finished = finish != null ? finish(patch) : patch;
    const key = JSON.stringify(condition);
    if (key === previousKey) {
      Object.assign(encoded[encoded.length - 1][1], finished);
    } else {
      encoded.push([condition, finished]);
      previousKey = key;
    }
  }
  return encoded;
}

function takeOverOutranked(box, prop, value, priority, patch) {
  const edge = EDGE_PROPS[prop];
  if (edge == null) {
    return;
  }
  for (const target of [box.style, box.native]) {
    for (const other of Object.keys(target)) {
      const otherEdge = EDGE_PROPS[other];
      if (
        otherEdge != null &&
        otherEdge.group === edge.group &&
        otherEdge.rank > edge.rank &&
        (otherEdge.edges & ~edge.edges) === 0 &&
        (box.ranks[other] ?? 0) < priority &&
        !(other in patch)
      ) {
        patch[other] = value;
      }
    }
  }
}

function round(value) {
  return Math.round(value * 10000) / 10000;
}

// --- Keyframes -------------------------------------------------------------------------

/**
 * `stylex.keyframes()`: the stops as the native animation backend reads them,
 * `[{offset, ...props}]` sorted by offset, behind a prefix that marks the
 * string as keyframes when it reaches `animationName`. Transforms stay CSS
 * text, which the backend parses; colors are converted by `finish`.
 */
function compileKeyframes(frames, context, finish) {
  const stops = [];
  for (const key of Object.keys(frames)) {
    const offsets = splitTopLevel(key, ',').map(part =>
      part === 'from' ? 0 : part === 'to' ? 1 : parseFloat(part) / 100,
    );
    const target = fragment();
    const declarations = frames[key] ?? {};
    for (const property of Object.keys(declarations)) {
      const normalized = ALIASES[property] ?? property;
      const value = declarations[property];
      if (normalized === 'transform' && typeof value === 'string') {
        setStatic(target, 'transform', value);
        continue;
      }
      lowerDeclaration(target, normalized, value, context);
    }
    if (target.r != null) {
      context.report(
        'keyframes: values the native side resolves are not supported in keyframes',
      );
    }
    const props = {...target.s};
    if (target.p != null) {
      for (const prop of Object.keys(target.p)) {
        if (typeof props.fontSize === 'number') {
          props[prop] = target.p[prop] * props.fontSize;
        }
      }
    }
    for (const offset of offsets) {
      if (!Number.isNaN(offset)) {
        stops.push({...(finish != null ? finish(props) : props), offset});
      }
    }
  }
  stops.sort((a, b) => a.offset - b.offset);
  return KEYFRAMES_PREFIX + JSON.stringify(stops);
}

module.exports = {
  ALIASES,
  KEYFRAMES_PREFIX,
  REJECTED_SHORTHANDS,
  UNSUPPORTED,
  compileKeyframes,
  compileNamespace,
  customPropertyName,
  decodeWhenKey,
  takesReference,
  findFunction,
  isKnownProperty,
  mergeEntries,
};
