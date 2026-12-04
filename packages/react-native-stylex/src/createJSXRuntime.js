/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @flow
 * @format
 */

'use strict';

import type {ElementPropsResult} from './StyleX';

import {
  __elementBase,
  __elementStyle,
  __native,
  __nativeBinding,
} from './StyleX';
import * as React from 'react';
import {StyleSheet} from 'react-native';
// The intrinsic elements' user-agent styles, in their view configs, which no
// public module exports
import * as ReactNativeViewConfigRegistry from 'react-native/Libraries/Renderer/shims/ReactNativeViewConfigRegistry';
import {
  Fragment as ReactFragment,
  jsx as untypedJsx,
  jsxs as untypedJsxs,
} from 'react/jsx-runtime';

// $FlowFixMe[incompatible-type] Flow 0.343 types the factories as the uncallable `React.CreateElement`
const reactJsx: JSXFactory = untypedJsx;
// $FlowFixMe[incompatible-type] as above
const reactJsxs: JSXFactory = untypedJsxs;

type Adapter = {
  readonly component: React.ComponentType<any>,
  // Whether the element's children are its content (`<svg>`) rather than
  // noise a mapped component would render as text (`<input>`)
  readonly keepChildren?: boolean,
};

type RuntimeOptions = {
  // Styles applied beneath an intrinsic element's own, like a reset sheet:
  // `'*'` for every element, then the element's tag
  readonly defaults?: {
    readonly [tag: string]: ?{
      readonly style?: unknown,
      readonly nativeStyle?: unknown,
      ...
    },
  },
  // Components that stand in for intrinsic elements
  readonly elements?: {readonly [tag: string]: Adapter},
};

type JSXFactory = (
  type: unknown,
  props: {readonly [key: string]: unknown},
  key?: unknown,
) => React.MixedElement;

export type JSXRuntime = {
  jsx: JSXFactory,
  jsxs: JSXFactory,
  jsxDEV: JSXFactory,
  Fragment: typeof ReactFragment,
};

/**
 * A JSX runtime for code written against intrinsic elements (`<div>`,
 * `<span>`) and StyleX. It does what a spread of `stylex.props()` cannot do by
 * itself:
 *
 * - The web's initial values where React Native's differ: an element's width
 *   and height size its content box, it is not positioned until a style says
 *   so, and a border side with a style but no width is `medium` (3px). They
 *   sit beneath the element's defaults and its own style, as initial values
 *   sit beneath the user-agent sheet and the author's on the web.
 * - Default styles per element, like a reset sheet.
 * - `::before` and `::after` boxes.
 * - `aria-disabled` and `aria-checked` as React Native's accessibility state.
 * - A `<button>` whose styles answer `:hover` or `:active` turns the
 *   platform's press feedback off: a touch reports as a hover on its way to a
 *   press, so those styles draw the press themselves.
 * - Components that stand in for elements.
 *
 * The combined styles are cached per style object, so a render that passes
 * the same `stylex.props()` result gets the same array.
 */
export function createJSXRuntime(options: RuntimeOptions = {}): JSXRuntime {
  const elements = options.elements ?? {};
  const defaults = options.defaults ?? {};

  function create(
    factory: typeof reactJsx,
    type: unknown,
    props: {readonly [key: string]: unknown},
    key?: unknown,
  ): React.MixedElement {
    if (typeof type !== 'string') {
      // $FlowFixMe[incompatible-call]
      return factory(type, props, key);
    }
    let hostProps: {readonly [key: string]: unknown} = props;
    if (
      props['aria-disabled'] != null ||
      props['aria-checked'] != null ||
      props.disabled != null
    ) {
      hostProps = withAccessibilityState(hostProps);
    }
    const handle = hostProps.nativeStyle;
    // A handle, a handle with its dynamic styles' values, namespaces that
    // travel whole, or nothing
    const native =
      __native &&
      (handle == null ||
        typeof handle === 'number' ||
        (Array.isArray(handle) && typeof handle[0] === 'number') ||
        // $FlowFixMe[incompatible-use] checked as an object
        (typeof handle === 'object' && Array.isArray(handle.ns)));
    hostProps = native
      ? withNativeBase(hostProps, nativeBaseFor(type))
      : withBase(hostProps, baseFor(type));
    if (Array.isArray(hostProps.$$stylexPriority)) {
      const {$$stylexPriority: omit, ...rest} = hostProps;
      const style = rest.nativeStyle;
      hostProps = native
        ? {
            ...rest,
            nativeStyle: {style, omit},
            $$display: omit.includes('display') ? undefined : rest.$$display,
            $$press:
              rest.$$press === true &&
              __nativeBinding()?.styleAnswersPress(
                Array.isArray(style) ? style[0] : style,
                omit,
              ) === true,
          }
        : rest;
    }
    if (
      type === 'button' &&
      (native
        ? hostProps.$$press === true
        : answersPress(hostProps.nativeStyle))
    ) {
      // Styles that answer the finger draw the press; the platform's own
      // feedback, on another clock, would fight them
      hostProps = {...hostProps, authorStatesPressFeedback: true};
    }
    let children = hostProps.children;
    let multiple = factory === reactJsxs;
    if (hostProps.$$press != null) {
      const {$$press: _press, ...rest} = hostProps;
      hostProps = rest;
    }
    if (hostProps.$$before != null || hostProps.$$after != null) {
      const {$$before, $$after, ...rest} = hostProps;
      const list: Array<unknown> = [];
      const box = native ? nativePseudoBase() : null;
      if ($$before != null) {
        list.push(pseudoElement($$before, 'before', box));
      }
      if (Array.isArray(children)) {
        list.push(...children);
      } else if (children != null) {
        list.push(children);
      }
      if ($$after != null) {
        list.push(pseudoElement($$after, 'after', box));
      }
      children = list;
      multiple = true;
      hostProps = {...rest, children};
    }
    // $FlowFixMe[invalid-computed-prop] any tag may have an adapter
    const adapter = elements[type];
    if (adapter != null) {
      if (adapter.keepChildren !== true) {
        const {children: _ignored, ...withoutChildren} = hostProps;
        return reactJsx(adapter.component, withoutChildren, key);
      }
      // $FlowFixMe[incompatible-call]
      return (multiple ? reactJsxs : reactJsx)(
        adapter.component,
        hostProps,
        key,
      );
    }
    // $FlowFixMe[incompatible-call]
    return (multiple ? reactJsxs : reactJsx)(type, hostProps, key);
  }

  // The initial values, then the defaults for every element and for the tag
  const bases: Map<string, Base> = new Map();
  function baseFor(type: string): Base {
    let base = bases.get(type);
    if (base == null) {
      const style = {
        ...INITIAL_VALUES,
        ...defaults['*']?.style,
        // $FlowFixMe[invalid-computed-prop] any tag may have defaults
        ...defaults[type]?.style,
      };
      base = {style, byStyle: new WeakMap()};
      bases.set(type, base);
    }
    return base;
  }

  // The base of a pseudo-element box: the user-agent style of the `span` it
  // renders as, which the renderer gives it in JavaScript mode; the author's
  // defaults match elements, not pseudo-elements
  let pseudoBase: ?NativeBase = null;
  function nativePseudoBase(): NativeBase {
    if (pseudoBase == null) {
      const id = __elementBase(userAgentStyleOf('span'), []);
      const unstyled = __elementStyle(null, id);
      pseudoBase = {
        id,
        display: unstyled.$$baseDisplay,
        byHandle: new Map([[null, unstyled]]),
      };
    }
    return pseudoBase;
  }

  // With the native registry: the initial values and defaults as a base the
  // registry puts an element's style over, and the element's style over it
  // by the element's handle
  const nativeBases: Map<string, NativeBase> = new Map();
  function nativeBaseFor(type: string): NativeBase {
    let base = nativeBases.get(type);
    if (base == null) {
      const handles: Array<number> = [];
      // $FlowFixMe[invalid-computed-prop] any tag may have defaults
      for (const layer of [defaults['*'], defaults[type]]) {
        const handle = layer?.nativeStyle;
        if (typeof handle === 'number') {
          handles.push(handle);
        }
      }
      // The user-agent style sits beneath the initial values, as the renderer
      // puts it beneath the element's style
      const initial = {...userAgentStyleOf(type), ...INITIAL_VALUES};
      const id = __elementBase(initial, handles);
      // The element style of no styles, whose base display serves styles
      // whose display JavaScript has no other way to know (namespaces that
      // travel whole)
      const unstyled = __elementStyle(null, id);
      base = {
        id,
        display: unstyled.$$baseDisplay,
        byHandle: new Map([[null, unstyled]]),
      };
      nativeBases.set(type, base);
    }
    return base;
  }

  return {
    jsx: (type, props, key) => create(reactJsx, type, props, key),
    jsxs: (type, props, key) => create(reactJsxs, type, props, key),
    jsxDEV: (type, props, key) => create(reactJsx, type, props, key),
    Fragment: ReactFragment,
  };
}

// `aria-disabled`, `disabled` and `aria-checked` as the accessibility state
// React Native's host views read, which `:disabled` and `:checked` match on
function withAccessibilityState(props: {readonly [key: string]: unknown}): {
  readonly [key: string]: unknown,
} {
  const disabled =
    props.disabled === true ||
    props['aria-disabled'] === true ||
    props['aria-disabled'] === 'true';
  const checked = props['aria-checked'];
  // $FlowFixMe[cannot-spread-indexer]
  const state: {[key: string]: unknown} = {...props.accessibilityState};
  if (disabled) {
    state.disabled = true;
  }
  if (checked != null) {
    state.checked =
      checked === 'mixed' ? 'mixed' : checked === true || checked === 'true';
  }
  return {...props, accessibilityState: state};
}

const INITIAL_VALUES = {boxSizing: 'content-box', position: 'static'};

// The hover and active bits of a variant condition (conditions.js `STATE`)
// eslint-disable-next-line no-bitwise
const PRESS_STATES = 1 | 2;

const answersPressCache: WeakMap<{...}, boolean> = new WeakMap();

function answersPress(nativeStyle: unknown): boolean {
  if (nativeStyle == null || typeof nativeStyle !== 'object') {
    return false;
  }
  let answer = answersPressCache.get(nativeStyle);
  if (answer == null) {
    const variants: ?ReadonlyArray<[ReadonlyArray<number>, unknown]> =
      // $FlowFixMe[incompatible-use] a payload's variants
      // $FlowFixMe[incompatible-type] the payload the compiler built
      nativeStyle.v;
    answer =
      // eslint-disable-next-line no-bitwise
      variants?.some(([condition]) => (condition[0] & PRESS_STATES) !== 0) ===
      true;
    answersPressCache.set(nativeStyle, answer);
  }
  return answer;
}

type NativeBase = {
  id: number,
  display: ?string,
  // The element's style over the base, by the element's handle
  byHandle: Map<number | null, ElementPropsResult>,
};

function withNativeBase(
  props: {readonly [key: string]: unknown},
  base: NativeBase,
): {readonly [key: string]: unknown} {
  const whole = props.nativeStyle;
  if (whole != null && typeof whole === 'object' && !Array.isArray(whole)) {
    // Namespaces that travel whole take the base by its ID, and its display
    // beneath their own
    return {
      ...props,
      nativeStyle: {...whole, b: base.id},
      $$uaStyleInNativeStyle: true,
      $$baseDisplay: base.display,
    };
  }
  const nativeStyle: number | ReadonlyArray<unknown> | null =
    // $FlowFixMe[incompatible-type] checked by the caller
    props.nativeStyle ?? null;
  const handle: number | null = Array.isArray(nativeStyle)
    ? // $FlowFixMe[incompatible-type] a handle
      nativeStyle[0]
    : nativeStyle;
  let style = base.byHandle.get(handle);
  if (style == null) {
    style = __elementStyle(handle, base.id);
    base.byHandle.set(handle, style);
  }
  return {
    ...props,
    // The element's handle, with the dynamic styles' values the props carried
    nativeStyle: Array.isArray(nativeStyle)
      ? [style.nativeStyle, ...nativeStyle.slice(1)]
      : style.nativeStyle,
    // The base holds the element's user-agent style, which the renderer
    // would otherwise put in its `style` (ReactFabric `applyUAStyle`)
    $$uaStyleInNativeStyle: true,
    // The displays the element's style and its base give it, for the
    // components that choose a host by display: the style's wins over
    // React's `style`, and React's over the base's
    $$display: style.$$display,
    $$baseDisplay: style.$$baseDisplay,
  };
}

// The style an element type's view config gives it beneath the author's
function userAgentStyleOf(type: string): {...} {
  try {
    // $FlowFixMe[prop-missing] the fork's view configs carry a UA style
    return ReactNativeViewConfigRegistry.get(type)?.uaStyle ?? {};
  } catch {
    // A tag no view config is registered for: a component stands in for it
    return {};
  }
}

type Base = {
  style: {readonly [key: string]: unknown},
  // The element's style over the base, by the element's style
  byStyle: WeakMap<{...}, ReadonlyArray<unknown>>,
};

function withBase(
  props: {readonly [key: string]: unknown},
  base: Base,
): {readonly [key: string]: unknown} {
  const style = props.style;
  if (style == null) {
    return {...props, style: base.style};
  }
  if (typeof style !== 'object') {
    return props;
  }
  // $FlowFixMe[incompatible-call] style objects and arrays
  let combined = base.byStyle.get(style);
  if (combined == null) {
    combined = [base.style, style];
    const medium = mediumBorders(base.style, style);
    if (medium != null) {
      combined.push(medium);
    }
    // $FlowFixMe[incompatible-call]
    base.byStyle.set(style, combined);
  }
  return {...props, style: combined};
}

// The widths a styled border side takes when no layer sets one
// (css-backgrounds-3 §3.3: `medium`, which every browser draws as 3px)
const BORDER_SIDES: ReadonlyArray<[string, ReadonlyArray<string>]> = [
  [
    'borderTopWidth',
    [
      'borderWidth',
      'borderBlockWidth',
      'borderTopWidth',
      'borderBlockStartWidth',
    ],
  ],
  [
    'borderBottomWidth',
    [
      'borderWidth',
      'borderBlockWidth',
      'borderBottomWidth',
      'borderBlockEndWidth',
    ],
  ],
  [
    'borderInlineStartWidth',
    [
      'borderWidth',
      'borderInlineWidth',
      'borderLeftWidth',
      'borderStartWidth',
      'borderInlineStartWidth',
    ],
  ],
  [
    'borderInlineEndWidth',
    [
      'borderWidth',
      'borderInlineWidth',
      'borderRightWidth',
      'borderEndWidth',
      'borderInlineEndWidth',
    ],
  ],
];

function mediumBorders(
  base: {readonly [key: string]: unknown},
  style: {readonly [key: string]: unknown} | ReadonlyArray<unknown>,
): ?{[key: string]: number} {
  const flat: {[key: string]: unknown} = {
    ...base,
    // $FlowFixMe[incompatible-type] a style of any host component
    ...StyleSheet.flatten(style),
  };
  const borderStyle = flat.borderStyle;
  if (
    borderStyle == null ||
    borderStyle === 'none' ||
    borderStyle === 'hidden'
  ) {
    return null;
  }
  const medium: {[side: string]: number} = {};
  let any = false;
  for (const [side, setters] of BORDER_SIDES) {
    if (!setters.some(setter => flat[setter] != null)) {
      medium[side] = 3;
      any = true;
    }
  }
  return any ? medium : null;
}

/**
 * A `::before` or `::after` box (css-pseudo-4 §2.4): an inline child holding
 * the `content` text, first or last among the element's children.
 */
function pseudoElement(
  box: unknown,
  which: string,
  base: ?NativeBase,
): React.MixedElement {
  // $FlowFixMe[incompatible-type] a props result
  const result: ElementPropsResult = box;
  const content = result.$$content;
  const children =
    typeof content === 'string' && content !== '' ? content : null;
  const boxStyle = result.nativeStyle;
  if (
    base != null &&
    (typeof boxStyle === 'number' ||
      // $FlowFixMe[incompatible-use] checked as an object
      (boxStyle != null &&
        typeof boxStyle === 'object' &&
        Array.isArray(boxStyle.ns)))
  ) {
    // The registry marked the box's style as generated
    return reactJsx(
      'span',
      withNativeBase(
        {nativeStyle: boxStyle, $$display: result.$$display, children},
        base,
      ),
      which,
    );
  }
  return reactJsx(
    'span',
    {
      style: result.style,
      // Marked as generated: selectors do not count it among the children
      // $FlowFixMe[not-an-object] a payload where props() merges in JavaScript
      nativeStyle: {...result.nativeStyle, g: true},
      children,
    },
    which,
  );
}
