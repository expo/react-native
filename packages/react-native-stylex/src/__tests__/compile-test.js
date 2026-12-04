/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @noflow
 * @format
 */

'use strict';

const compile = require('../compile');
const {
  STATE,
  conditionPriority,
  encodeWhenKey,
  parseCondition,
} = require('../conditions');
const {
  foldMath,
  parseColor,
  parseTransform,
  serializeColor,
} = require('../values');

function lower(...namespaces) {
  const reports = [];
  const context = {
    report: message => reports.push(message),
    supportsDeclaration: () => true,
  };
  const result = compile.mergeEntries(
    namespaces.map(namespace => compile.compileNamespace(namespace, context)),
    null,
  );
  return {result, reports};
}

function style(...namespaces) {
  return lower(...namespaces).result.style ?? {};
}

describe('values', () => {
  test('lengths, units and math fold to points', () => {
    expect(
      style({
        width: '10px',
        height: '1.5rem',
        minWidth: '1in',
        maxWidth: '12pt',
      }),
    ).toEqual({
      width: 10,
      height: 24,
      minWidth: 96,
      maxWidth: 16,
    });
    expect(
      style({width: 'calc(100px + 2rem)', height: 'clamp(10px, 100px, 60px)'}),
    ).toEqual({
      width: 132,
      height: 60,
    });
    expect(style({width: '50%', marginTop: 'calc(10% * 2)'})).toEqual({
      width: '50%',
      marginTop: '20%',
    });
    expect(foldMath('calc(50% - 8px)', null)).toBe(null);
    // `em` waits for the font size beside it, and a unitless line height
    // multiplies it
    expect(style({fontSize: 20, marginTop: '1.5em', lineHeight: 1.5})).toEqual({
      fontSize: 20,
      marginTop: 30,
      lineHeight: 30,
    });
    // ...and is finished natively when no constant font size is merged in
    expect(
      lower({marginTop: '1.5em', width: '10vw'}).result.nativeStyle.r,
    ).toEqual({
      marginTop: '1.5em',
      width: '10vw',
    });
  });

  test('forwards text overflow for clipping and ellipsizing', () => {
    expect(
      style({
        overflow: 'hidden',
        overflowWrap: 'anywhere',
        textOverflow: 'ellipsis',
        whiteSpace: 'nowrap',
      }),
    ).toEqual({
      overflow: 'hidden',
      overflowWrap: 'anywhere',
      textOverflow: 'ellipsis',
      whiteSpace: 'nowrap',
    });
  });

  test('defers mixed percentage lengths to Yoga', () => {
    expect(lower({width: 'calc(100% - 8px)'}).result.nativeStyle.r).toEqual({
      width: 'calc(100% - 8px)',
    });
  });

  test('forwards line clamping to the native block', () => {
    expect(
      style({
        display: '-webkit-box',
        overflow: 'hidden',
        WebkitLineClamp: 2,
      }),
    ).toEqual({display: 'block', overflow: 'hidden', lineClamp: 2});
  });

  test('colors convert to sRGB as css-color-4 and -5 define them', () => {
    const rgba = text => serializeColor(parseColor(text));
    expect(rgba('rebeccapurple')).toBe('rgba(102, 51, 153, 1)');
    expect(rgba('#0064E033')).toBe('rgba(0, 100, 224, 0.2)');
    // Alpha is 8-bit, as React Native's colors are: 50% is 128 of 255
    expect(rgba('rgb(255 0 0 / 50%)')).toBe('rgba(255, 0, 0, 0.502)');
    expect(rgba('hsl(120 100% 25% / 0.5)')).toBe('rgba(0, 128, 0, 0.502)');
    // The values Chrome's canvas reads back for the same colors
    expect(rgba('oklch(0.7 0.1 200)')).toBe('rgba(64, 177, 183, 1)');
    expect(rgba('lab(50% 40 59.5)')).toBe('rgba(191, 87, 0, 1)');
    expect(rgba('color-mix(in srgb, rgb(255, 0, 0) 25%, rgb(0, 0, 255))')).toBe(
      'rgba(64, 0, 191, 1)',
    );
    expect(rgba('color-mix(in oklch, rgb(255, 0, 0), rgb(0, 0, 255))')).toBe(
      'rgba(186, 0, 194, 1)',
    );
    // Mixing is premultiplied, and a shortfall below 100% becomes transparency
    expect(rgba('color-mix(in srgb, red 50%, transparent)')).toBe(
      'rgba(255, 0, 0, 0.5)',
    );
    expect(
      style({animationName: `${compile.KEYFRAMES_PREFIX}[{"offset":0}]`}),
    ).toEqual({
      animationKeyframes: '[{"offset":0}]',
    });
    expect(rgba('color-mix(in srgb, red 30%, blue 30%)')).toBe(
      'rgba(128, 0, 128, 0.6)',
    );
    expect(parseColor('currentcolor')).toBe(null);
  });

  test('transforms become React Native transform arrays', () => {
    expect(
      parseTransform('translate(10px, 20%) rotate(45deg) scale(1.5)', null),
    ).toEqual([
      {translateX: 10},
      {translateY: '20%'},
      {rotate: '45deg'},
      {scale: 1.5},
    ]);
    expect(parseTransform('rotate(0.25turn) skewX(10deg)', null)).toEqual([
      {rotate: '90deg'},
      {skewX: '10deg'},
    ]);
    expect(parseTransform('perspective(none)', null)).toBe(null);
    expect(
      style({translate: '10px 5px', rotate: '10deg', transform: 'scale(2)'}),
    ).toEqual({
      transform: [
        {translateX: 10},
        {translateY: 5},
        {rotate: '10deg'},
        {scale: 2},
      ],
    });
  });

  test('shorthands expand where React Native reads only longhands', () => {
    expect(style({padding: '1px 2px 3px 4px'})).toEqual({
      paddingTop: 1,
      paddingRight: 2,
      paddingBottom: 3,
      paddingLeft: 4,
    });
    expect(style({margin: '5px 10px', gap: '4px 8px'})).toEqual({
      marginBlock: 5,
      marginInline: 10,
      rowGap: 4,
      columnGap: 8,
    });
    expect(style({borderRadius: '2px 4px'})).toEqual({
      borderTopLeftRadius: 2,
      borderTopRightRadius: 4,
      borderBottomRightRadius: 2,
      borderBottomLeftRadius: 4,
    });
    expect(style({flex: 1, transition: 'opacity 200ms ease-in'})).toEqual({
      flexGrow: 1,
      flexShrink: 1,
      flexBasis: '0%',
      transitionProperty: 'opacity',
      transitionDuration: '200ms',
      transitionDelay: '0s',
      transitionTimingFunction: 'ease-in',
    });
    expect(style({font: 'italic 700 16px/1.5 Inter, sans-serif'})).toEqual({
      fontStyle: 'italic',
      fontWeight: '700',
      fontSize: 16,
      lineHeight: 24,
      fontFamily: 'Inter, sans-serif',
    });
    expect(
      style({aspectRatio: '16 / 9', marginStart: 3, blockSize: 7}),
    ).toEqual({
      aspectRatio: 16 / 9,
      marginInlineStart: 3,
      height: 7,
    });
  });

  test('what React Native cannot express is reported and left out', () => {
    const {result, reports} = lower({
      clipPath: 'circle(50%)',
      border: '1px solid red',
      opacity: 0.5,
    });
    expect(result.style).toEqual({opacity: 0.5});
    expect(reports).toEqual([
      'clipPath: clipPath is not supported: React Native has no clip paths',
      'border: border is not supported by StyleX: use borderWidth, borderStyle and borderColor',
    ]);
  });
});

describe('conditions', () => {
  const report = () => {};
  const parse = key =>
    parseCondition(key, {report, supportsDeclaration: () => true});

  test('priorities follow StyleX', () => {
    // The table spells two of them in camel case, so the hyphenated keys
    // take the default
    expect(conditionPriority(':focus-visible')).toBe(40);
    expect(conditionPriority(':focus')).toBe(150);
    expect(conditionPriority(':active')).toBeGreaterThan(
      conditionPriority(':hover'),
    );
    expect(conditionPriority(':nth-child(2)')).toBeGreaterThan(
      conditionPriority(':last-child'),
    );
    expect(conditionPriority('@media (min-width: 1px)')).toBe(200);
    expect(conditionPriority(encodeWhenKey('ancestor', 'm1', ':hover'))).toBe(
      11.3,
    );
  });

  test('selectors parse to state bits, positions and relations', () => {
    expect(parse(':hover:not(:disabled)')).toEqual([
      expect.objectContaining({require: STATE.hover, forbid: STATE.disabled}),
    ]);
    expect(parse(':is(:disabled, [aria-disabled="true"])')).toEqual([
      expect.objectContaining({require: STATE.disabled, forbid: 0}),
    ]);
    expect(parse(':is([dir="rtl"] *)')).toEqual([
      expect.objectContaining({require: STATE.rtl}),
    ]);
    expect(parse(':has(:focus-visible)')).toEqual([
      expect.objectContaining({require: STATE.hasFocusVisible}),
    ]);
    expect(parse(':nth-child(2n+1)')[0].nth).toEqual([[2, 1, 0]]);
    expect(parse(':nth-last-of-type(odd)')[0].nth).toEqual([[2, 1, 3]]);
    expect(parse(':not(:nth-child(3))')[0].nth).toEqual([[0, 3, 4]]);
    expect(
      parse(encodeWhenKey('siblingBefore', 'm2', ':focus'))[0].relations,
    ).toEqual([[2, 'm2', STATE.focus, 0]]);
    expect(parse(':visited')).toEqual([]);
  });

  test('media queries parse to the features the native side evaluates', () => {
    expect(
      parse('@media (min-width: 600px) and (orientation: landscape)')[0].media,
    ).toEqual([
      ['width', '>=', 600],
      ['orientation', '=', 'landscape'],
    ]);
    expect(parse('@media (400px <= width <= 700px)')[0].media).toEqual([
      ['width', '>=', 400],
      ['width', '<=', 700],
    ]);
    expect(parse('@media not (prefers-reduced-motion)')[0].media).toEqual([
      ['prefers-reduced-motion', '!?', 0],
    ]);
    // A list is a disjunction; `print` never matches and `screen` always does
    expect(
      parse('@media print, (max-width: 30em)').map(term => term.media),
    ).toEqual([[['width', '<=', 480]]]);
    expect(parse('@media screen')).toEqual([
      expect.objectContaining({media: null}),
    ]);
    expect(parse('@media (scripting: none)')).toEqual([]);
  });
});

describe('merging', () => {
  test('the last namespace wins a key, and null unsets it', () => {
    expect(style({color: 'red'}, {color: 'blue'})).toEqual({
      color: 'rgba(0, 0, 255, 1)',
    });
    expect(style({color: 'red'}, {color: null})).toEqual({});
    // A later plain value replaces a conditional one whole
    const merged = lower(
      {opacity: {default: 1, ':hover': 0.5}},
      {opacity: 0.8},
    ).result;
    expect(merged.style.opacity).toBe(0.8);
    expect(merged.nativeStyle).toBeUndefined();
  });

  test('a longhand outranks a shorthand in whatever order they come', () => {
    expect(style({paddingTop: 2}, {padding: 8})).toEqual({
      padding: 8,
      paddingTop: 2,
    });
    // A higher-priority box prop displaces the longhands Yoga would prefer
    expect(style({padding: '1px 2px 3px 4px'}, {paddingInline: 10})).toEqual({
      paddingTop: 1,
      paddingBottom: 3,
      paddingInline: 10,
    });
    // ...and a variant takes over the ones it outranks
    const {result} = lower({
      padding: '1px 2px 3px 4px',
      paddingInline: {default: 5, ':hover': 9},
    });
    expect(result.nativeStyle.v).toEqual([
      [[STATE.hover, 0], {paddingInline: 9}],
    ]);
  });

  test('variants are sorted by priority and share a patch per condition', () => {
    const {result} = lower({
      color: {default: 'red', ':active': 'blue', ':hover': 'green'},
      opacity: {default: 1, ':hover': 0.5},
    });
    expect(result.nativeStyle.v).toEqual([
      [[STATE.hover, 0], {color: 'rgba(0, 128, 0, 1)', opacity: 0.5}],
      [[STATE.active, 0], {color: 'rgba(0, 0, 255, 1)'}],
    ]);
  });

  test('custom properties, markers and pseudo-elements', () => {
    const {result} = lower(
      {
        '--size': '12px',
        '--tone': {
          default: 'red',
          '@media (prefers-color-scheme: dark)': 'white',
        },
        width: 'var(--size)',
        backgroundColor: 'light-dark(white, black)',
        colorScheme: 'light dark',
        '::placeholder': {color: 'gray'},
        '::before': {content: '"*"', width: 4},
      },
      {$$marker: 'm7'},
    );
    expect(result.nativeStyle).toEqual({
      r: {width: 'var(--size)', backgroundColor: 'light-dark(white, black)'},
      s: 'light dark',
      t: {
        '--size': '12px',
        '--tone': [
          [null, 'red'],
          [[0, 0, null, [['prefers-color-scheme', '=', 'dark']]], 'white'],
        ],
      },
      m: ['m7'],
    });
    expect(result.placeholderTextColor).toBe('rgba(128, 128, 128, 1)');
    expect(result.$$before).toEqual({$$content: '*', style: {width: 4}});
  });

  test('a conditional null declares nothing under its condition', () => {
    // As the official compiler emits only the default rule
    const {result} = lower({opacity: {default: 0.4, ':hover': null}});
    expect(result.style).toEqual({opacity: 0.4});
    expect(result.nativeStyle).toBeUndefined();
    expect(lower({opacity: {default: null, ':hover': 0.5}}).result).toEqual({
      nativeStyle: {v: [[[STATE.hover, 0], {opacity: 0.5}]]},
    });
  });

  test('a variant leaves a prop to the base declaration that outranks it', () => {
    // `flex` on hover is priority 2130, `flexGrow` 3000: Chrome keeps grow 3
    const {result} = lower({flexGrow: 3, flex: {':hover': '1 1 0%'}});
    expect(result.style).toEqual({flexGrow: 3});
    expect(result.nativeStyle.v).toEqual([
      [[STATE.hover, 0], {flexShrink: 1, flexBasis: '0%'}],
    ]);
    // A variant of the same key outranks its default
    expect(
      lower({flexGrow: {default: 3, ':hover': 5}}).result.nativeStyle.v,
    ).toEqual([[[STATE.hover, 0], {flexGrow: 5}]]);
  });

  test('a condition decided at build time keeps its priority', () => {
    // `@supports` adds 30 to the default's 3000; the ancestor relation 11.3
    const key = encodeWhenKey('ancestor', 'm1', ':hover');
    const {result} = lower({
      opacity: {default: 0.3, '@supports (display: flex)': 0.6, [key]: 0.9},
    });
    expect(result.style).toEqual({opacity: 0.6});
    expect(result.nativeStyle).toBeUndefined();
  });

  test('a conditional color scheme is a variant the native side reads', () => {
    const {result} = lower({colorScheme: {default: 'light', ':hover': 'dark'}});
    expect(result.nativeStyle).toEqual({
      s: 'light',
      v: [[[STATE.hover, 0], {$colorScheme: 'dark'}]],
    });
  });

  test('which properties take a reference as they would its value', () => {
    expect(
      ['width', 'marginTop', 'opacity', 'backgroundColor', 'display'].map(
        compile.takesReference,
      ),
    ).toEqual([true, true, true, true, true]);
    expect(
      [
        'flex',
        'margin',
        'padding',
        'gap',
        'borderRadius',
        'transform',
        'border',
      ].map(compile.takesReference),
    ).toEqual([false, false, false, false, false, false, false]);
  });

  test('each @container rule is one query, with the axes it reads', () => {
    const [term] = parseCondition('@container card (min-width: 100px)', {
      report() {},
    });
    expect(term.container).toEqual([
      ['card', 'width', '>=', 100, '@container card (min-width: 100px)', false],
    ]);
    const alternatives = parseCondition(
      '@container (width > 10px) or (height > 10px)',
      {
        report() {},
      },
    );
    // An alternative on the block axis needs a size container for both
    expect(alternatives.map(t => t.container[0][5])).toEqual([true, true]);
  });

  test('the markers of several namespaces all apply', () => {
    expect(
      lower({$$marker: 'm1'}, {$$marker: 'm2'}).result.nativeStyle,
    ).toEqual({
      m: ['m1', 'm2'],
    });
  });

  test('a query container carries its type and names', () => {
    expect(lower({container: 'card / inline-size'}).result.nativeStyle).toEqual(
      {
        c: {t: 'inline-size', n: ['card']},
      },
    );
  });

  test('em values wait on a font size that a variant changes', () => {
    const {result} = lower({
      fontSize: {default: 10, ':hover': 20},
      marginTop: '2em',
    });
    expect(result.nativeStyle.r).toEqual({marginTop: '2em'});
  });
});

test('keyframes compile to the stops the native animation backend reads', () => {
  const name = compile.compileKeyframes(
    {
      to: {opacity: 1, transform: 'scale(2)'},
      from: {opacity: 0, width: '1rem'},
    },
    {report: () => {}, supportsDeclaration: () => true},
    null,
  );
  expect(name.startsWith(compile.KEYFRAMES_PREFIX)).toBe(true);
  expect(JSON.parse(name.slice(compile.KEYFRAMES_PREFIX.length))).toEqual([
    {opacity: 0, width: 16, offset: 0},
    {opacity: 1, transform: 'scale(2)', offset: 1},
  ]);
  expect(style({animationName: name}).animationKeyframes).toBe(
    name.slice(compile.KEYFRAMES_PREFIX.length),
  );
});
