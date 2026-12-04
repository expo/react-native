/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @noflow
 * @format
 */

/**
 * The StyleX conformance corpus. Each case renders the same StyleX component in
 * Chrome (compiled by @stylexjs/babel-plugin) and on React Native (compiled by
 * react-native's StyleX compiler), and the harness compares the boxes and the
 * computed styles of the elements with an `id`.
 *
 * Every case's outermost element has `{...at('root')}`; rects are measured relative
 * to it. No case measures text, so every coordinate is a fact about CSS rather
 * than about a font. `scenarios` lists the states each case is measured in.
 *
 * JSX goes through `h`, which is React's `createElement` in the browser; the
 * React Native runner swaps in the StyleX JSX runtime with `setJSX`, which
 * renders `::before` and `::after` boxes as React Native has no generated
 * content of its own.
 *
 * @jsxRuntime classic
 * @jsx h
 */

import {
  cardMarker,
  colors,
  consts,
  rowMarker,
  sizes,
  spacing,
} from './tokens.stylex';
import * as stylex from '@stylexjs/stylex';
import * as React from 'react';

let h = React.createElement;

export function setJSX(createElement) {
  h = createElement;
}

// Names a measured element: `id` for the browser, `nativeID` for React Native,
// whose `getElementById` reads it
function at(name) {
  return {id: name, nativeID: name};
}

const RED = 'rgb(200, 0, 0)';
const GREEN = 'rgb(0, 128, 0)';
const BLUE = 'rgb(0, 0, 255)';
const GRAY = 'rgb(128, 128, 128)';

const box = stylex.create({
  root: {
    display: 'flex',
    flexDirection: 'column',
    width: 200,
    padding: 10,
    borderWidth: 2,
    borderStyle: 'solid',
    borderColor: 'rgb(10, 20, 30)',
    backgroundColor: 'rgb(240, 240, 240)',
  },
  child: {
    height: 20,
    marginTop: 5,
    backgroundColor: RED,
  },
});

// --- Merging -------------------------------------------------------------------

const merge = stylex.create({
  root: {display: 'flex', flexDirection: 'column', width: 200},
  padding8: {padding: 8, backgroundColor: GRAY},
  paddingTop2: {paddingTop: 2},
  paddingInline20: {paddingInline: 20},
  red: {height: 10, backgroundColor: RED},
  blue: {backgroundColor: BLUE},
  unset: {backgroundColor: null},
  hoverRed: {height: 10, backgroundColor: {default: GRAY, ':hover': RED}},
  plainGreen: {backgroundColor: GREEN},
});

const shorthands = stylex.create({
  root: {position: 'relative', width: 200, height: 120},
  fourPadding: {
    display: 'flex',
    padding: '1px 2px 3px 4px',
    borderWidth: '1px 2px 3px 4px',
    borderStyle: 'solid',
    borderColor: GRAY,
  },
  twoMargin: {margin: '5px 10px', height: 10, backgroundColor: RED},
  radii: {
    width: 40,
    height: 40,
    borderRadius: '2px 4px 6px 8px',
    backgroundColor: BLUE,
  },
  inset: {
    position: 'absolute',
    inset: '10px 20px 30px 40px',
    backgroundColor: GREEN,
  },
  inner: {width: 10, height: 10, backgroundColor: BLUE},
  overrideBlock: {
    padding: '1px 2px 3px 4px',
    paddingBlock: 9,
    height: 10,
    backgroundColor: RED,
  },
});

const logical = stylex.create({
  root: {
    display: 'flex',
    flexDirection: 'column',
    width: 200,
    position: 'relative',
  },
  inline: {
    paddingInline: 6,
    paddingBlock: 3,
    marginInlineStart: 12,
    borderInlineStartWidth: 4,
    borderStyle: 'solid',
    borderColor: RED,
    blockSize: 10,
    inlineSize: 50,
    backgroundColor: GRAY,
  },
  abs: {
    position: 'absolute',
    insetInlineStart: 30,
    insetBlockStart: 40,
    width: 10,
    height: 10,
    backgroundColor: BLUE,
  },
});

const dynamic = stylex.create({
  root: {display: 'flex', flexDirection: 'column', width: 200},
  sized: (width, color) => ({width, height: 10, backgroundColor: color}),
});

// --- Variables ----------------------------------------------------------------------

const tokens = stylex.create({
  root: {width: 120, padding: spacing['--gap']},
  child: {height: 10, backgroundColor: colors.accent},
  wide: {width: spacing['--wide'], height: 10, backgroundColor: colors.mixed},
  alias: {width: 10, height: spacing['--alias'], backgroundColor: RED},
  typed: {width: sizes.box, height: sizes.responsive, backgroundColor: BLUE},
  fallback: {
    width: 'var(--undefined-width, 25px)',
    height: 10,
    backgroundColor: `var(--undefined-color, ${GREEN})`,
  },
  local: {
    '--local-size': '35px',
    width: 'var(--local-size)',
    height: 10,
    backgroundColor: RED,
  },
  calc: {
    width: `calc(${spacing['--gap']} * 4)`,
    height: 10,
    backgroundColor: BLUE,
  },
  scheme: {height: 10, backgroundColor: colors.scheme},
});

const theme = stylex.createTheme(colors, {accent: 'rgb(200, 30, 30)'});
const otherTheme = stylex.createTheme(colors, {surface: 'rgb(1, 2, 3)'});
const spacingTheme = stylex.createTheme(spacing, {'--gap': '2px'});

const constants = stylex.create({
  root: {width: 200},
  child: {
    height: 10,
    backgroundColor: {default: consts.danger, [consts.wideScreen]: GREEN},
  },
});

const fallbacks = stylex.create({
  root: {width: 200},
  child: {
    position: stylex.firstThatWorks('sticky', 'relative'),
    height: 10,
    width: stylex.firstThatWorks('calc(10px + 20px)', '25px'),
    backgroundColor: RED,
  },
});

// --- Values ------------------------------------------------------------------------------

const values = stylex.create({
  root: {display: 'flex', flexDirection: 'column', width: 300},
  calc: {
    width: 'calc(50px + 2rem)',
    height: 'max(5px, 10px)',
    backgroundColor: RED,
  },
  clamp: {
    width: 'clamp(10px, 100px, 60px)',
    height: 'min(20px, 10px)',
    backgroundColor: BLUE,
  },
  percent: {width: '50%', height: 10, backgroundColor: GREEN},
  rem: {width: '3rem', height: '0.625rem', backgroundColor: GRAY},
  em: {fontSize: 20, width: '2em', height: '0.5em', backgroundColor: RED},
  emInherited: {width: '2em', height: 10, backgroundColor: BLUE},
  emParent: {fontSize: 8},
  viewport: {width: '10vw', height: '2vh', backgroundColor: GREEN},
  colorMixSrgb: {
    height: 10,
    backgroundColor: 'color-mix(in srgb, rgb(255, 0, 0) 25%, rgb(0, 0, 255))',
  },
  colorMixOklch: {
    height: 10,
    backgroundColor: 'color-mix(in oklch, rgb(255, 0, 0), rgb(0, 0, 255))',
  },
  oklch: {height: 10, backgroundColor: 'oklch(0.7 0.1 200)'},
  lab: {height: 10, backgroundColor: 'lab(50% 40 59.5)'},
  hslAlpha: {height: 10, backgroundColor: 'hsl(120 100% 25% / 0.5)'},
  lightDark: {
    height: 10,
    backgroundColor: 'light-dark(rgb(255, 255, 255), rgb(0, 0, 0))',
  },
  opacity: {height: 10, opacity: 0.25, backgroundColor: RED},
  transform: {
    width: 20,
    height: 20,
    transform: 'translateX(10px) rotate(45deg) scale(1.5)',
    backgroundColor: BLUE,
  },
  // Off to one side, so it moves with any part of its parent's transform
  offCenter: {width: 4, height: 4, marginLeft: 14, backgroundColor: RED},
  aspect: {width: 40, aspectRatio: '2 / 1', backgroundColor: GREEN},
});

// --- Interaction states --------------------------------------------------------------------

const states = stylex.create({
  root: {display: 'flex', flexDirection: 'column', width: 100, padding: 5},
  target: {
    height: 20,
    backgroundColor: {default: BLUE, ':hover': GREEN, ':active': RED},
    opacity: {default: 1, ':active': 0.5},
  },
  focusable: {
    height: 20,
    backgroundColor: {default: GRAY, ':focus': BLUE},
    borderTopWidth: {default: 0, ':focus-visible': 4},
    borderStyle: 'solid',
    borderColor: RED,
  },
  group: {
    padding: {default: 2, ':focus-within': 6},
    backgroundColor: {
      default: 'rgb(240, 240, 240)',
      ':has(:focus-visible)': RED,
    },
  },
  disabled: {
    height: 10,
    backgroundColor: {
      default: GREEN,
      ':is(:disabled,[aria-disabled="true"])': GRAY,
    },
  },
  notHover: {
    height: 10,
    backgroundColor: {default: RED, ':not(:hover)': BLUE},
  },
  hoverMedia: {
    height: 10,
    backgroundColor: {
      default: GRAY,
      '@media (hover: hover)': {default: BLUE, ':hover': GREEN},
    },
  },
});

// --- Structure -------------------------------------------------------------------------------

const structure = stylex.create({
  root: {display: 'flex', flexDirection: 'column', width: 100},
  item: {
    height: 10,
    backgroundColor: {
      default: GRAY,
      ':first-child': RED,
      ':last-child': BLUE,
      ':nth-child(3)': GREEN,
    },
    width: {default: 50, ':nth-child(2n)': 80, ':only-child': 30},
  },
  notFirst: {
    height: 10,
    marginTop: {default: 0, ':not(:first-child)': 4},
    backgroundColor: RED,
  },
  empty: {
    height: 10,
    width: {default: 40, ':empty': 20},
    backgroundColor: BLUE,
  },
});

// --- Markers -------------------------------------------------------------------------------------

const markers = stylex.create({
  root: {display: 'flex', flexDirection: 'column', width: 120, padding: 4},
  card: {padding: 4, backgroundColor: 'rgb(240, 240, 240)'},
  reader: {
    height: 10,
    backgroundColor: {
      default: GRAY,
      [stylex.when.ancestor(':hover', cardMarker)]: RED,
    },
  },
  defaultReader: {
    height: 10,
    backgroundColor: {default: GRAY, [stylex.when.ancestor(':hover')]: GREEN},
  },
  hasHovered: {
    padding: 4,
    backgroundColor: {
      default: 'rgb(250, 250, 250)',
      [stylex.when.descendant(':hover', rowMarker)]: BLUE,
    },
  },
  row: {height: 10, backgroundColor: GRAY},
  afterHovered: {
    height: 10,
    backgroundColor: {
      default: GRAY,
      [stylex.when.siblingBefore(':hover', rowMarker)]: GREEN,
    },
  },
  beforeHovered: {
    height: 10,
    backgroundColor: {
      default: GRAY,
      [stylex.when.siblingAfter(':hover', rowMarker)]: RED,
    },
  },
  anyHovered: {
    height: 10,
    backgroundColor: {
      default: GRAY,
      [stylex.when.anySibling(':hover', rowMarker)]: BLUE,
    },
  },
});

// --- Media, supports and container queries ------------------------------------------------------

const media = stylex.create({
  root: {display: 'flex', flexDirection: 'column', width: 200},
  width: {
    height: 10,
    width: {
      default: 50,
      '@media (min-width: 600px)': 100,
      '@media (min-width: 900px)': 150,
    },
    backgroundColor: RED,
  },
  range: {
    height: 10,
    width: {default: 20, '@media (400px <= width <= 700px)': 40},
    backgroundColor: BLUE,
  },
  scheme: {
    height: 10,
    backgroundColor: {
      default: 'rgb(255, 255, 255)',
      '@media (prefers-color-scheme: dark)': 'rgb(0, 0, 0)',
    },
  },
  motion: {
    height: 10,
    width: {default: 30, '@media (prefers-reduced-motion: reduce)': 60},
    backgroundColor: GREEN,
  },
  orientation: {
    height: 10,
    width: {default: 30, '@media (orientation: landscape)': 70},
    backgroundColor: GRAY,
  },
  not: {
    height: 10,
    width: {default: 30, '@media not (min-width: 600px)': 45},
    backgroundColor: RED,
  },
  supports: {
    height: 10,
    width: {default: 30, '@supports (display: flex)': 55},
    backgroundColor: BLUE,
  },
  container: {
    containerType: 'inline-size',
    width: 180,
    padding: 2,
    backgroundColor: 'rgb(240, 240, 240)',
  },
  inContainer: {
    height: 10,
    width: {default: 30, '@container (min-width: 150px)': 90},
    backgroundColor: GREEN,
  },
});

// --- Pseudo-elements ------------------------------------------------------------------------------

const pseudo = stylex.create({
  root: {display: 'flex', flexDirection: 'row', width: 200},
  withBefore: {
    display: 'flex',
    flexDirection: 'row',
    '::before': {
      content: '""',
      display: 'block',
      width: 15,
      height: 10,
      backgroundColor: RED,
    },
    '::after': {
      content: '""',
      display: 'block',
      width: 25,
      height: 10,
      backgroundColor: BLUE,
    },
  },
  child: {width: 20, height: 10, backgroundColor: GREEN},
});

function Disabled() {
  return (
    <div
      {...at('ariaDisabled')}
      aria-disabled="true"
      {...stylex.props(states.disabled)}
    />
  );
}

// --- Cascade edges --------------------------------------------------------------------

const edges = stylex.create({
  root: {display: 'flex', flexDirection: 'column', width: 200},
  row: {display: 'flex', flexDirection: 'row', width: 200, height: 10},
  // `flex` on hover (priority 2130) leaves `flexGrow` (3000) to the longhand
  grow: {
    flexGrow: 3,
    flex: {':hover': '1 1 0%'},
    height: 10,
    backgroundColor: RED,
  },
  rest: {flexGrow: 1, flexBasis: 0, height: 10, backgroundColor: BLUE},
  // A conditional null declares nothing under its condition
  nullHover: {
    height: 10,
    opacity: {default: 0.4, ':hover': null},
    backgroundColor: GRAY,
  },
  // `em` takes the font size a variant sets
  em: {
    height: 10,
    fontSize: {default: 10, ':hover': 20},
    width: '2em',
    backgroundColor: GREEN,
  },
  composed: {padding: 4, backgroundColor: 'rgb(240, 240, 240)'},
  readsCard: {
    height: 10,
    width: {default: 20, [stylex.when.ancestor(':hover', cardMarker)]: 60},
    backgroundColor: RED,
  },
  readsRow: {
    height: 10,
    width: {default: 20, [stylex.when.ancestor(':hover', rowMarker)]: 80},
    backgroundColor: BLUE,
  },
  // A container query reads the container's content box, 90 wide inside a
  // 110-wide padding box
  padded: {
    containerType: 'inline-size',
    containerName: 'probe',
    width: 90,
    paddingInline: 10,
    backgroundColor: 'rgb(240, 240, 240)',
  },
  probe: {
    height: 10,
    width: {default: 10, '@container probe (min-width: 100px)': 50},
    backgroundColor: GRAY,
  },
});

// --- References and selectors -----------------------------------------------------------

const red = stylex.createTheme(colors, {accent: 'rgb(200, 0, 0)'});

const references = stylex.create({
  root: {display: 'flex', flexDirection: 'column', width: 200},
  // One value three ways: a literal, an imported constant, a themed variable
  literal: {width: 30, height: 10, backgroundColor: 'rgb(200, 0, 0)'},
  constant: {
    width: consts.boxWidth,
    height: 10,
    backgroundColor: consts.danger,
  },
  themed: {width: sizes.box, height: 10, backgroundColor: colors.accent},
  // A constant inlines into a shorthand: basis auto takes the width
  row: {display: 'flex', flexDirection: 'row', width: 200, height: 10},
  growAuto: {
    flex: consts.growAuto,
    width: 50,
    height: 10,
    backgroundColor: RED,
  },
  growRest: {flex: 1, height: 10, backgroundColor: BLUE},
  // `currentcolor` through a custom property and inside a color function
  tint: {
    color: BLUE,
    '--tint': 'currentcolor',
    backgroundColor: 'var(--tint)',
    height: 10,
  },
  mix: {
    color: BLUE,
    backgroundColor: 'color-mix(in srgb, currentcolor 50%, rgb(255, 255, 255))',
    height: 10,
  },
  // A declaration in a reference cycle is invalid; the reader's fallback applies
  cycle: {
    '--cyc': 'var(--cyc, 10px)',
    width: 'var(--cyc, 20px)',
    height: 10,
    backgroundColor: GRAY,
  },
  // A keyword constant in a one-value property: `medium` is 3. Every side is
  // styled, as React Native has one border style for all of them.
  bordered: {
    height: 10,
    borderStyle: 'solid',
    borderWidth: 0,
    borderTopWidth: consts.borderMedium,
    borderColor: GRAY,
    backgroundColor: GREEN,
  },
});

const selectors = stylex.create({
  root: {display: 'flex', flexDirection: 'column', width: 200},
  card: {padding: 4, backgroundColor: 'rgb(240, 240, 240)'},
  // `@supports` decided at build time keeps its 30 over the relation's 11.3
  ranked: {
    height: 10,
    backgroundColor: GRAY,
    opacity: {
      default: 0.3,
      '@supports (display: flex)': 0.6,
      [stylex.when.ancestor(':hover', cardMarker)]: 0.9,
    },
  },
  scheme: {
    height: 10,
    colorScheme: {default: 'light', ':hover': 'dark'},
    backgroundColor: 'light-dark(rgb(255, 0, 0), rgb(0, 0, 255))',
  },
  // Generated content is no child: not for `:first-child`, nor for `:empty`
  withBefore: {
    display: 'flex',
    flexDirection: 'column',
    '::before': {
      content: '""',
      display: 'block',
      height: 2,
      backgroundColor: GREEN,
    },
  },
  first: {
    height: 10,
    width: {default: 20, ':first-child': 50},
    backgroundColor: BLUE,
  },
  empty: {
    height: 10,
    width: {default: 10, ':empty': 40},
    backgroundColor: RED,
    '::before': {
      content: '""',
      display: 'block',
      height: 2,
      backgroundColor: GREEN,
    },
  },
  // The nearest container named `probe` has no block axis: the outer answers
  outer: {
    containerType: 'size',
    containerName: 'probe',
    width: 200,
    height: 150,
  },
  inner: {
    containerType: 'inline-size',
    containerName: 'probe',
    width: 200,
    height: 30,
  },
  tall: {
    height: 10,
    width: {default: 10, '@container probe (min-height: 100px)': 50},
    backgroundColor: GRAY,
  },
  // Each nested rule reads its own container: the width rule the 60-wide
  // inner one, which fails it
  nestOuter: {
    containerType: 'size',
    containerName: 'nest',
    width: 200,
    height: 150,
  },
  nestInner: {
    containerType: 'inline-size',
    containerName: 'nest',
    width: 60,
    height: 30,
  },
  nested: {
    height: 10,
    width: {
      default: 20,
      '@container nest (min-width: 100px)': {
        default: 20,
        '@container nest (min-height: 100px)': 40,
      },
    },
    backgroundColor: BLUE,
  },
  // A container name a variant sets
  renamed: {
    containerType: 'inline-size',
    containerName: {default: 'old', ':hover': 'swap'},
    width: 200,
    height: 20,
    backgroundColor: 'rgb(240, 240, 240)',
  },
  renamedReader: {
    height: 10,
    width: {default: 10, '@container swap (min-width: 100px)': 50},
    backgroundColor: RED,
  },
});

export const cases = [
  {
    name: 'box-basics',
    Component: () => (
      <div {...at('root')} {...stylex.props(box.root)}>
        <div {...at('child')} {...stylex.props(box.child)} />
      </div>
    ),
    scenarios: [{name: 'rest'}],
  },
  {
    name: 'merge-order-and-specificity',
    Component: () => (
      <div {...at('root')} {...stylex.props(merge.root)}>
        <div
          {...at('longhandFirst')}
          {...stylex.props(merge.paddingTop2, merge.padding8)}>
          <div {...at('a')} {...stylex.props(merge.red)} />
        </div>
        <div
          {...at('shorthandLater')}
          {...stylex.props(merge.padding8, merge.paddingInline20)}>
          <div {...at('b')} {...stylex.props(merge.red)} />
        </div>
        <div {...at('lastWins')} {...stylex.props(merge.red, merge.blue)} />
        <div {...at('nullUnsets')} {...stylex.props(merge.red, merge.unset)} />
        <div
          {...at('falsy')}
          {...stylex.props(merge.red, false, null, undefined, [merge.blue])}
        />
        <div
          {...at('conditionalReplaced')}
          {...stylex.props(merge.hoverRed, merge.plainGreen)}
        />
      </div>
    ),
    scenarios: [{name: 'rest'}, {name: 'hover', hover: 'conditionalReplaced'}],
  },
  {
    name: 'multi-value-shorthands',
    Component: () => (
      <div {...at('root')} {...stylex.props(shorthands.root)}>
        <div {...at('fourPadding')} {...stylex.props(shorthands.fourPadding)}>
          <div {...at('inner')} {...stylex.props(shorthands.inner)} />
        </div>
        <div {...at('twoMargin')} {...stylex.props(shorthands.twoMargin)} />
        <div {...at('radii')} {...stylex.props(shorthands.radii)} />
        <div
          {...at('overrideBlock')}
          {...stylex.props(shorthands.overrideBlock)}
        />
        <div {...at('inset')} {...stylex.props(shorthands.inset)} />
      </div>
    ),
    scenarios: [{name: 'rest'}],
  },
  {
    name: 'logical-properties',
    Component: () => (
      <div {...at('root')} {...stylex.props(logical.root)}>
        <div {...at('inline')} {...stylex.props(logical.inline)} />
        <div {...at('abs')} {...stylex.props(logical.abs)} />
      </div>
    ),
    scenarios: [{name: 'rest'}, {name: 'rtl', direction: 'rtl'}],
  },
  {
    name: 'dynamic-styles',
    Component: () => (
      <div {...at('root')} {...stylex.props(dynamic.root)}>
        <div {...at('number')} {...stylex.props(dynamic.sized(70, RED))} />
        <div {...at('percent')} {...stylex.props(dynamic.sized('25%', BLUE))} />
      </div>
    ),
    scenarios: [{name: 'rest'}],
  },
  {
    name: 'variables-and-themes',
    Component: () => (
      <div {...at('root')} {...stylex.props(tokens.root)}>
        <div {...at('plain')} {...stylex.props(tokens.child)} />
        <div {...at('themed')} {...stylex.props(theme)}>
          <div {...at('inner')} {...stylex.props(tokens.child)} />
          <div {...at('nested')} {...stylex.props(otherTheme)}>
            <div {...at('nestedInner')} {...stylex.props(tokens.child)} />
          </div>
        </div>
        <div {...at('wide')} {...stylex.props(tokens.wide)} />
        <div {...at('alias')} {...stylex.props(tokens.alias)} />
        <div {...at('spacingThemed')} {...stylex.props(spacingTheme)}>
          <div {...at('aliasThemed')} {...stylex.props(tokens.alias)} />
        </div>
        <div {...at('typed')} {...stylex.props(tokens.typed)} />
        <div {...at('fallback')} {...stylex.props(tokens.fallback)} />
        <div {...at('local')} {...stylex.props(tokens.local)} />
        <div {...at('calc')} {...stylex.props(tokens.calc)} />
        <div {...at('scheme')} {...stylex.props(tokens.scheme)} />
      </div>
    ),
    scenarios: [
      {name: 'rest'},
      {name: 'dark', colorScheme: 'dark'},
      {name: 'wide', viewport: {width: 700, height: 800}},
    ],
  },
  {
    name: 'constants-and-fallbacks',
    Component: () => (
      <div {...at('root')} {...stylex.props(constants.root)}>
        <div {...at('constant')} {...stylex.props(constants.child)} />
        <div {...at('fallback')} {...stylex.props(fallbacks.child)} />
      </div>
    ),
    scenarios: [
      {name: 'rest'},
      {name: 'wide', viewport: {width: 700, height: 800}},
    ],
  },
  {
    name: 'values',
    Component: () => (
      <div {...at('root')} {...stylex.props(values.root)}>
        <div {...at('calc')} {...stylex.props(values.calc)} />
        <div {...at('clamp')} {...stylex.props(values.clamp)} />
        <div {...at('percent')} {...stylex.props(values.percent)} />
        <div {...at('rem')} {...stylex.props(values.rem)} />
        <div {...at('em')} {...stylex.props(values.em)} />
        <div {...stylex.props(values.emParent)}>
          <div {...at('emInherited')} {...stylex.props(values.emInherited)} />
        </div>
        <div {...at('viewport')} {...stylex.props(values.viewport)} />
        <div {...at('colorMixSrgb')} {...stylex.props(values.colorMixSrgb)} />
        <div {...at('colorMixOklch')} {...stylex.props(values.colorMixOklch)} />
        <div {...at('oklch')} {...stylex.props(values.oklch)} />
        <div {...at('lab')} {...stylex.props(values.lab)} />
        <div {...at('hslAlpha')} {...stylex.props(values.hslAlpha)} />
        <div {...at('lightDark')} {...stylex.props(values.lightDark)} />
        <div {...at('opacity')} {...stylex.props(values.opacity)} />
        <div {...at('transform')} {...stylex.props(values.transform)}>
          <div {...at('transformed')} {...stylex.props(values.offCenter)} />
        </div>
        <div {...at('aspect')} {...stylex.props(values.aspect)} />
      </div>
    ),
    scenarios: [{name: 'rest'}, {name: 'dark', colorScheme: 'dark'}],
  },
  {
    name: 'interaction-states',
    Component: () => (
      <div {...at('root')} {...stylex.props(states.root)}>
        <div {...at('target')} {...stylex.props(states.target)} />
        <div {...at('group')} {...stylex.props(states.group)}>
          <div
            {...at('focusable')}
            tabIndex={0}
            {...stylex.props(states.focusable)}
          />
        </div>
        <Disabled />
        <div {...at('notHover')} {...stylex.props(states.notHover)} />
        <div {...at('hoverMedia')} {...stylex.props(states.hoverMedia)} />
      </div>
    ),
    scenarios: [
      {name: 'rest'},
      {name: 'hover', hover: 'target'},
      {name: 'press', press: 'target'},
      {name: 'focus', focus: 'focusable'},
      {name: 'focus-visible', focusVisible: 'focusable'},
      {name: 'hover-not', hover: 'notHover'},
      {name: 'hover-media', hover: 'hoverMedia'},
    ],
  },
  {
    name: 'structure',
    Component: () => (
      <div {...at('root')} {...stylex.props(structure.root)}>
        <div {...at('list')} {...stylex.props(structure.root)}>
          <div {...at('i1')} {...stylex.props(structure.item)} />
          <div {...at('i2')} {...stylex.props(structure.item)} />
          <div {...at('i3')} {...stylex.props(structure.item)} />
          <div {...at('i4')} {...stylex.props(structure.item)} />
        </div>
        <div {...stylex.props(structure.root)}>
          <div {...at('only')} {...stylex.props(structure.item)} />
        </div>
        <div {...stylex.props(structure.root)}>
          <div {...at('n1')} {...stylex.props(structure.notFirst)} />
          <div {...at('n2')} {...stylex.props(structure.notFirst)} />
        </div>
        <div {...at('empty')} {...stylex.props(structure.empty)} />
        <div {...at('notEmpty')} {...stylex.props(structure.empty)}>
          <div />
        </div>
      </div>
    ),
    scenarios: [{name: 'rest'}],
  },
  {
    name: 'markers',
    Component: () => (
      <div {...at('root')} {...stylex.props(markers.root)}>
        <div {...at('card')} {...stylex.props(markers.card, cardMarker)}>
          <div {...at('reader')} {...stylex.props(markers.reader)} />
        </div>
        <div
          {...at('defaultCard')}
          {...stylex.props(markers.card, stylex.defaultMarker())}>
          <div
            {...at('defaultReader')}
            {...stylex.props(markers.defaultReader)}
          />
        </div>
        <div {...at('outsider')} {...stylex.props(markers.reader)} />
        <div {...at('list')} {...stylex.props(markers.hasHovered)}>
          <div {...at('before')} {...stylex.props(markers.beforeHovered)} />
          <div {...at('row')} {...stylex.props(markers.row, rowMarker)} />
          <div {...at('after')} {...stylex.props(markers.afterHovered)} />
          <div {...at('any')} {...stylex.props(markers.anyHovered)} />
        </div>
      </div>
    ),
    scenarios: [
      {name: 'rest'},
      {name: 'hover-card', hover: 'card'},
      {name: 'hover-default', hover: 'defaultCard'},
      {name: 'hover-row', hover: 'row'},
    ],
  },
  {
    name: 'media-supports-container',
    Component: () => (
      <div {...at('root')} {...stylex.props(media.root)}>
        <div {...at('width')} {...stylex.props(media.width)} />
        <div {...at('range')} {...stylex.props(media.range)} />
        <div {...at('scheme')} {...stylex.props(media.scheme)} />
        <div {...at('motion')} {...stylex.props(media.motion)} />
        <div {...at('orientation')} {...stylex.props(media.orientation)} />
        <div {...at('not')} {...stylex.props(media.not)} />
        <div {...at('supports')} {...stylex.props(media.supports)} />
        <div {...at('container')} {...stylex.props(media.container)}>
          <div {...at('inContainer')} {...stylex.props(media.inContainer)} />
        </div>
      </div>
    ),
    scenarios: [
      {name: 'rest'},
      {name: 'tablet', viewport: {width: 650, height: 800}},
      {name: 'desktop', viewport: {width: 1000, height: 700}},
      {name: 'dark', colorScheme: 'dark'},
      {name: 'reduced-motion', reducedMotion: true},
    ],
  },
  {
    name: 'cascade-edges',
    Component: () => (
      <div {...at('root')} {...stylex.props(edges.root)}>
        <div {...at('row')} {...stylex.props(edges.row)}>
          <div {...at('grow')} {...stylex.props(edges.grow)} />
          <div {...at('rest')} {...stylex.props(edges.rest)} />
        </div>
        <div {...at('nullHover')} {...stylex.props(edges.nullHover)} />
        <div {...at('em')} {...stylex.props(edges.em)} />
        <div
          {...at('composed')}
          {...stylex.props(edges.composed, cardMarker, rowMarker)}>
          <div {...at('readsCard')} {...stylex.props(edges.readsCard)} />
          <div {...at('readsRow')} {...stylex.props(edges.readsRow)} />
        </div>
        <div {...at('padded')} {...stylex.props(edges.padded)}>
          <div {...at('probe')} {...stylex.props(edges.probe)} />
        </div>
      </div>
    ),
    scenarios: [
      {name: 'rest'},
      {name: 'hover-grow', hover: 'grow'},
      {name: 'hover-null', hover: 'nullHover'},
      {name: 'hover-em', hover: 'em'},
      {name: 'hover-composed', hover: 'composed'},
    ],
  },
  {
    name: 'references',
    Component: () => (
      <div {...at('root')} {...stylex.props(references.root)}>
        <div {...at('literal')} {...stylex.props(references.literal)} />
        <div {...at('constant')} {...stylex.props(references.constant)} />
        <div {...stylex.props(red)}>
          <div {...at('themed')} {...stylex.props(references.themed)} />
        </div>
        <div {...at('row')} {...stylex.props(references.row)}>
          <div {...at('growAuto')} {...stylex.props(references.growAuto)} />
          <div {...at('growRest')} {...stylex.props(references.growRest)} />
        </div>
        <div {...at('tint')} {...stylex.props(references.tint)} />
        <div {...at('mix')} {...stylex.props(references.mix)} />
        <div {...at('cycle')} {...stylex.props(references.cycle)} />
        <div {...at('bordered')} {...stylex.props(references.bordered)} />
      </div>
    ),
    scenarios: [{name: 'rest'}],
  },
  {
    name: 'selectors',
    Component: () => (
      <div {...at('root')} {...stylex.props(selectors.root)}>
        <div {...at('card')} {...stylex.props(selectors.card, cardMarker)}>
          <div {...at('ranked')} {...stylex.props(selectors.ranked)} />
        </div>
        <div {...at('scheme')} {...stylex.props(selectors.scheme)} />
        <div {...at('withBefore')} {...stylex.props(selectors.withBefore)}>
          <div {...at('first')} {...stylex.props(selectors.first)} />
          <div {...at('second')} {...stylex.props(selectors.first)} />
        </div>
        <div {...at('empty')} {...stylex.props(selectors.empty)} />
        <div {...at('outer')} {...stylex.props(selectors.outer)}>
          <div {...at('inner')} {...stylex.props(selectors.inner)}>
            <div {...at('tall')} {...stylex.props(selectors.tall)} />
          </div>
        </div>
        <div {...at('nestOuter')} {...stylex.props(selectors.nestOuter)}>
          <div {...at('nestInner')} {...stylex.props(selectors.nestInner)}>
            <div {...at('nested')} {...stylex.props(selectors.nested)} />
          </div>
        </div>
        <div {...at('renamed')} {...stylex.props(selectors.renamed)}>
          <div
            {...at('renamedReader')}
            {...stylex.props(selectors.renamedReader)}
          />
        </div>
      </div>
    ),
    scenarios: [
      {name: 'rest'},
      {name: 'hover-card', hover: 'card'},
      {name: 'hover-scheme', hover: 'scheme'},
      {name: 'hover-renamed', hover: 'renamed'},
    ],
  },
  {
    name: 'pseudo-elements',
    Component: () => (
      <div {...at('root')} {...stylex.props(pseudo.root)}>
        <div {...at('host')} {...stylex.props(pseudo.withBefore)}>
          <div {...at('child')} {...stylex.props(pseudo.child)} />
        </div>
      </div>
    ),
    scenarios: [{name: 'rest'}],
  },
];
