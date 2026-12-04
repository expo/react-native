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

/**
 * StyleX on React Native.
 *
 * `stylex.create()` compiles each namespace to the props React Native reads,
 * at build time when the compiler (babel-plugin.js) can evaluate it and at
 * module load otherwise. `stylex.props()` merges compiled namespaces into
 * `{style, nativeStyle}` and caches each merge on the namespaces it merged, so
 * a render that passes the same styles gets the same object back: no
 * allocation, and nothing for React's prop diff to compare.
 *
 * What depends on state the element only has once it is mounted (interaction
 * states, custom properties inherited from ancestors, markers, media features,
 * position among siblings) travels in `nativeStyle` and is resolved by Fabric
 * (NativeStyle.cpp), so it changes without a React render.
 */

import type {NativeStylePayload} from 'react-native/Libraries/Components/View/ViewPropTypes';
import type {ViewStyleProp} from 'react-native/Libraries/StyleSheet/StyleSheet';

import NativeStyleX from './NativeStyleX';
import {
  AccessibilityInfo,
  Appearance,
  I18nManager,
  Platform,
} from 'react-native';
// The attributes React Native's style props parse with, which no public module exports
import ReactNativeStyleAttributes from 'react-native/Libraries/Components/View/ReactNativeStyleAttributes';

const compile = require('./compile');
const {encodeWhenKey} = require('./conditions');

/**
 * What `stylex.props()` returns: React Native props to spread on a host
 * component. `nativeStyle` is present only when the styles need the native
 * primitives.
 */
export type PropsResult = {
  readonly style?: ViewStyleProp,
  readonly nativeStyle?: NativeStylePayload,
};

/**
 * The whole result, which the JSX runtime reads: a text input's
 * `placeholderTextColor` and `selectionColor`, and the pseudo-element boxes
 * `$$before` and `$$after` with their `$$content`. A host component ignores
 * these, so the type of `props()` leaves them out.
 */
export type ElementPropsResult = {
  ...PropsResult,
  readonly placeholderTextColor?: unknown,
  readonly selectionColor?: unknown,
  readonly $$before?: ElementPropsResult,
  readonly $$after?: ElementPropsResult,
  readonly $$content?: ?string,
  // Whether the styles answer a press, and the displays the element's style
  // and its base give it, for the JSX runtime
  readonly $$press?: boolean,
  readonly $$display?: ?string,
  readonly $$baseDisplay?: ?string,
};

/** `stylex.create()`'s namespaces after compilation. */
export type CompiledNamespace = {
  $$rn: 1,
  // The ID the native registry knows the namespace by
  id: number,
  keys: Array<string>,
  entries: {readonly [key: string]: unknown},
  $p: ElementPropsResult | void,
  $n: WeakMap<CompiledNamespace, CacheNode> | void,
  // A dynamic style's call: its template and the values of its slots
  $d?: CompiledNamespace,
  $v?: Array<unknown>,
  // Whether it was compiled here and travels with the props
  $t?: boolean,
  // A marker's name, which `when.*` reads
  marker?: string | void,
  ...
};

/**
 * A namespace, in the one shape every namespace has: `props()` reads its
 * fields from slots Hermes caches by shape, and Hermes caches no lookup of a
 * property an object lacks.
 */
function namespaceObject(
  id: number,
  keys: Array<string>,
  entries: {readonly [key: string]: unknown},
  transient: boolean,
): CompiledNamespace {
  return {
    $$rn: 1,
    id,
    keys,
    entries,
    $p: undefined,
    $n: undefined,
    $d: undefined,
    $t: transient,
    marker: undefined,
  };
}

// --- Native registry --------------------------------------------------------------

type NativeRegistry = {
  register: (namespaces: unknown) => void,
  transient: (payload: unknown) => unknown,
  props: (handle: number) => ?{readonly [key: string]: unknown},
  combine: (ids: ReadonlyArray<number>) => unknown,
  base: (initial: {...}, handles: ReadonlyArray<number>) => number,
  element: (handle: number, base: number) => unknown,
};

/**
 * The functions of the package's native module (`cpp/NativeStyleBinding.cpp`),
 * null where it or Fabric is absent, as in Jest.
 */
type NativeBinding = {
  readonly registerStyles: (table: unknown) => void,
  readonly combineStyles: (ids: ReadonlyArray<number>) => unknown,
  readonly registerStyleBase: (
    initial: {...},
    handles: ReadonlyArray<number>,
  ) => number,
  readonly elementStyle: (handle: number, base: number) => unknown,
  readonly styleProps: (handle: number) => ?{readonly [key: string]: unknown},
  readonly styleAnswersPress: (
    style: unknown,
    omit: ReadonlyArray<unknown>,
  ) => boolean,
  readonly styleProperties: (handle: number) => {readonly [key: string]: true},
  readonly transientStyle: (payload: unknown) => unknown,
  readonly styleRegistryStats: () => {readonly [key: string]: number},
  readonly setRootTokens: (tokens: {readonly [key: string]: unknown}) => void,
  readonly setEnvironment: (environment: {
    readonly [key: string]: unknown,
  }) => void,
};

const binding: ?NativeBinding = nativeBinding();

function nativeBinding(): ?NativeBinding {
  if (global.__turboModuleProxy == null && global.nativeModuleProxy == null) {
    // No native modules, as in Jest: `props()` merges in JavaScript
    return null;
  }
  // A Metro build compiles styles to handles only the native registry knows:
  // without it, they cannot resolve
  if (NativeStyleX == null) {
    throw new Error(
      '[StyleX] The app was built without the native module of @react-native/stylex, ' +
        'which resolves compiled styles. Run `pod install` (iOS) or a Gradle sync (Android) ' +
        'after installing the package, then rebuild the app.',
    );
  }
  // $FlowFixMe[incompatible-exact] the module returns these functions
  const installed: ?NativeBinding = NativeStyleX.install();
  if (installed == null) {
    throw new Error(
      '[StyleX] The native module of @react-native/stylex could not install: the app ' +
        'runs without the New Architecture, or another library set the UIManager props hook. ' +
        'StyleX needs Fabric and the props hook.',
    );
  }
  return installed;
}

/**
 * The native registry of compiled styles (`cpp/NativeStyleRegistry.cpp`):
 * namespaces by ID, and each combination `props()` merges, compiled once and
 * known by its handle. Null without the native module, where `props()` merges
 * in JavaScript.
 */
const native: NativeRegistry | null = nativeRegistry();

function nativeRegistry(): NativeRegistry | null {
  const combine = binding?.combineStyles;
  if (binding == null || typeof combine !== 'function') {
    return null;
  }
  return {
    register: binding.registerStyles,
    transient: binding.transientStyle,
    props: binding.styleProps,
    combine,
    base: binding.registerStyleBase,
    element: binding.elementStyle,
  };
}

/** The native module's functions, for tests. */
export function __nativeBinding(): ?NativeBinding {
  return binding;
}

/** Whether `props()` returns handles of natively compiled styles. */
export const __native: boolean = native != null;

// Namespaces created since the last registration, which the next combination
// sends in one call
let unregistered: Array<[number, Array<string>, {...}]> = [];
// The IDs of namespaces created at runtime; the compiler's are positive
let runtimeIdSequence = 0;

function registerPending(): void {
  if (native != null && unregistered.length > 0) {
    const batch = unregistered;
    unregistered = [];
    native.register(batch);
  }
}

// A combination's result from the native registry: the handle, or the handle
// and what the element needs besides it
function fromNative(value: unknown): ElementPropsResult {
  if (typeof value === 'number') {
    const handle: ElementPropsResult = {nativeStyle: value};
    // $FlowFixMe[incompatible-variance] frozen in development
    return __DEV__ ? Object.freeze(handle) : handle;
  }
  const descriptor: {
    h: number,
    before?: {h: number, content: ?string},
    after?: {h: number, content: ?string},
    press?: boolean,
    display?: string,
    baseDisplay?: string,
    // $FlowFixMe[incompatible-type] the registry's descriptor
  } = value;
  const result: {[key: string]: unknown} = {nativeStyle: descriptor.h};
  if (descriptor.before != null) {
    result.$$before = {
      nativeStyle: descriptor.before.h,
      $$content: descriptor.before.content,
    };
  }
  if (descriptor.after != null) {
    result.$$after = {
      nativeStyle: descriptor.after.h,
      $$content: descriptor.after.content,
    };
  }
  if (descriptor.press === true) {
    result.$$press = true;
  }
  if (descriptor.display != null) {
    result.$$display = descriptor.display;
  }
  if (descriptor.baseDisplay != null) {
    result.$$baseDisplay = descriptor.baseDisplay;
  }
  // $FlowFixMe[incompatible-indexer] a props result, built field by field
  // $FlowFixMe[incompatible-type]
  return __DEV__ ? deepFreeze(result) : result;
}

// The namespaces modules registered, by ID, and the results of their static
// `props()` calls, for the merge in JavaScript where the registry is absent
const moduleNamespaces: Map<number, CompiledNamespace> = new Map();
type ModuleTable = {
  n: Array<[number, Array<string>, {...}]>,
  c: Array<[number, Array<number>]>,
};

/**
 * A module's compiled styles, from the build-time compiler: its namespaces
 * and its static combinations, as JSON. The native registry takes the text in
 * one call and parses a namespace when a combination first needs it.
 */
export function __module(table: string): void {
  if (native != null) {
    native.register(table);
    return;
  }
  const parsed: ModuleTable = JSON.parse(table);
  for (const [id, keys, entries] of parsed.n) {
    moduleNamespaces.set(id, namespaceObject(id, keys, entries, false));
  }
}

const EMPTY_ENTRIES: {...} = Object.freeze({});
const EMPTY_KEYS: Array<string> = [];

/** A namespace the build-time compiler compiled, by its ID. */
export function __ns(id: number): CompiledNamespace {
  let compiled = moduleNamespaces.get(id);
  if (compiled == null) {
    // The registry holds its entries; JavaScript needs only its identity
    compiled = namespaceObject(id, EMPTY_KEYS, EMPTY_ENTRIES, false);
    moduleNamespaces.set(id, compiled);
  }
  return compiled;
}

/**
 * A dynamic style the build-time compiler made a template of: `values`
 * computes what the template's slots take, which travel beside the handle.
 * `style` is the function as written, for the merge in JavaScript.
 */
export function __dynamicStyle(
  id: number,
  values: (...args: Array<unknown>) => Array<unknown>,
  style: ?(...args: Array<unknown>) => unknown,
): (...args: Array<unknown>) => unknown {
  if (native == null) {
    // $FlowFixMe[incompatible-type] present wherever the registry is absent
    return dynamicNamespace(style, 'dynamic');
  }
  const template = __ns(id);
  return function () {
    return {$$rn: 1, $d: template, $v: values.apply(null, arguments)};
  };
}

/**
 * A `props()` call the build-time compiler merged: the handle of the
 * combination of `ids`, and what the element needs besides it (`extras`).
 */
export function __static(
  handle: number,
  ids: ReadonlyArray<number>,
  extras?: {readonly [key: string]: unknown},
): ElementPropsResult {
  if (ids.length === 0) {
    return EMPTY;
  }
  if (native != null) {
    const result =
      extras != null ? {...extras, nativeStyle: handle} : {nativeStyle: handle};
    // $FlowFixMe[incompatible-indexer] a props result with the compiler's extras
    // $FlowFixMe[incompatible-type]
    return __DEV__ ? deepFreeze(result) : result;
  }
  return propsOf.apply(null, ids.map(__ns));
}

const staticProps: Map<number, ?{readonly [key: string]: unknown}> = new Map();
const styleProperties: Map<number, {readonly [key: string]: true}> = new Map();

/** Properties declared unconditionally, including references to tokens. */
export function __styleProperties(
  nativeStyle: unknown,
): ?{readonly [key: string]: true} {
  const handle = Array.isArray(nativeStyle) ? nativeStyle[0] : nativeStyle;
  if (binding == null || typeof handle !== 'number') {
    return null;
  }
  let properties = styleProperties.get(handle);
  if (properties === undefined) {
    properties = binding.styleProperties(handle);
    styleProperties.set(handle, properties);
  }
  return properties;
}

/**
 * The props a `props()` result's styles set unconditionally, for code that
 * reads style values in JavaScript (a pressable's resting opacity, an image's
 * size): the native registry's on request, once per handle, or the result's
 * `style` where styles merge in JavaScript. Colors are packed integers.
 */
export function unstable_staticStyle(
  result: ?{readonly nativeStyle?: unknown, readonly style?: unknown, ...},
): ?{readonly [key: string]: unknown} {
  const nativeStyle = result?.nativeStyle;
  const handle = Array.isArray(nativeStyle) ? nativeStyle[0] : nativeStyle;
  if (native == null || typeof handle !== 'number') {
    // $FlowFixMe[incompatible-type] a style object where props() merges in JavaScript
    return result?.style;
  }
  let props = staticProps.get(handle);
  if (props === undefined) {
    props = native.props(handle);
    staticProps.set(handle, props);
  }
  return props;
}

/**
 * The style a handle gives an element over the base its tag's defaults make,
 * for the JSX runtime: what `props()` returns for it.
 */
export function __elementStyle(
  handle: number | null,
  base: number,
): ElementPropsResult {
  // $FlowFixMe[incompatible-use] only called when the registry exists
  return fromNative(native.element(handle ?? emptyHandle(), base));
}

let empty: number | null = null;

// The handle of no styles, which an unstyled element takes over its base
function emptyHandle(): number {
  if (empty == null) {
    // $FlowFixMe[incompatible-use] only called when the registry exists
    const handle = native.combine([]);
    // A combination of nothing has no extras: the registry gives its handle
    empty = typeof handle === 'number' ? handle : 0;
  }
  return empty;
}

/** Registers an element base for the JSX runtime; returns its ID. */
export function __elementBase(
  initial: {...},
  handles: ReadonlyArray<number>,
): number {
  registerPending();
  // $FlowFixMe[incompatible-use] only called when the registry exists
  return native.base(initial, handles);
}

// --- Diagnostics ------------------------------------------------------------------

const reported: Set<string> = new Set();

function report(message: string): void {
  if (__DEV__ && !reported.has(message)) {
    reported.add(message);
    console.warn(`[StyleX] ${message}`);
  }
}

// --- create ------------------------------------------------------------------------

/**
 * `stylex.create()`. The build-time compiler replaces calls it can evaluate with
 * their compiled namespaces; this compiles the rest when their module loads.
 */
export function create<T extends {readonly [key: string]: unknown}>(
  namespaces: T,
): T {
  const result: {[key: string]: unknown} = {};
  for (const name of Object.keys(namespaces)) {
    const value = namespaces[name];
    result[name] =
      typeof value === 'function'
        ? // $FlowFixMe[incompatible-use] a dynamic style is any function of its arguments
          dynamicNamespace(value, name)
        : compileNamespace(value, name);
  }
  // $FlowFixMe[incompatible-return] compiled namespaces stand in for styles
  // $FlowFixMe[incompatible-type] the namespaces stand in for the styles
  return result;
}

function compileNamespace(
  raw: unknown,
  name: string,
  transient: boolean = false,
): CompiledNamespace {
  if (raw == null || typeof raw !== 'object') {
    report(`stylex.create(): namespace "${name}" is not an object`);
    return namespace({keys: [], entries: {}}, transient);
  }
  return namespace(
    compile.compileNamespace(raw, {
      report: (message: string) => report(`${name}.${message}`),
      supportsDeclaration,
    }),
    transient,
  );
}

/**
 * The runtime form of a compiled namespace. `$p` caches `props()` of the
 * namespace alone; `$n` maps the next namespace of a merge to its own cache.
 */
// A transient namespace (a dynamic style compiled here) is never registered:
// it travels with the props that use it
function namespace(
  compiled: {keys: Array<string>, entries: {...}},
  transient: boolean = false,
): CompiledNamespace {
  runtimeIdSequence -= 1;
  const id = runtimeIdSequence;
  if (native != null && !transient) {
    unregistered.push([id, compiled.keys, compiled.entries]);
  }
  return namespaceObject(
    id,
    compiled.keys,
    compiled.entries,
    transient && native != null,
  );
}

/**
 * Compiled namespaces from the build-time compiler. `raw` comes with a style
 * that uses an imported definition in a shorthand: a constant inlines there,
 * so the style compiles again with the constants' values.
 */
export function __namespace(
  keys: Array<string>,
  entries: {...},
  raw?: unknown,
): CompiledNamespace {
  if (raw != null) {
    const inlined = inlineConstants(raw);
    if (inlined !== raw) {
      return compileNamespace(inlined, 'namespace');
    }
  }
  return namespace({keys, entries});
}

// The constants of compiled `defineConsts`, by the custom property names
// importing files refer to them by
const constantValues: Map<string, string> = new Map();

// `value` with each `var()` reference to a constant replaced by its value, or
// `value` itself when it has none
function inlineConstants(value: unknown): unknown {
  if (typeof value === 'string') {
    if (!value.includes('var(')) {
      return value;
    }
    let result = value;
    for (const [name, constant] of constantValues) {
      result = result.split(`var(${name})`).join(constant);
    }
    return result;
  }
  if (value == null || typeof value !== 'object') {
    return value;
  }
  let changed = false;
  const copy: {[key: string]: unknown} | Array<unknown> = Array.isArray(value)
    ? []
    : {};
  for (const key of Object.keys(value)) {
    // $FlowFixMe[invalid-computed-prop]
    const inner = inlineConstants(value[key]);
    changed = changed || inner !== value[key];
    // $FlowFixMe[prop-missing]
    // $FlowFixMe[incompatible-use] an object or array copied key by key
    copy[key] = inner;
  }
  return changed ? copy : value;
}

// What a dynamic style last returned, and its namespace
type DynamicCache = {
  args: Array<unknown> | null,
  style: unknown,
  last: CompiledNamespace | null,
};

/**
 * A dynamic style (`(width) => ({width})`). Each call runs the function, as
 * it may read more than its arguments, and returns the last call's namespace
 * when the style it computes is the same, so `props()` finds its merge in the
 * cache. The last style is kept as a copy, so a function that changes and
 * returns one object is still compared.
 */
function dynamicNamespace(
  fn: (...args: Array<unknown>) => unknown,
  name: string,
): (...args: Array<unknown>) => CompiledNamespace {
  const cache: DynamicCache = {args: null, style: null, last: null};
  // $FlowFixMe[incompatible-type] the cache holds the namespace once compiled
  return function () {
    const style = fn.apply(null, arguments);
    if (cache.last != null && sameStyle(cache.style, style)) {
      return cache.last;
    }
    cache.style = copyStyle(style);
    // Each distinct value makes a namespace: it travels with the props
    // instead of joining the registry for good
    cache.last = compileNamespace(style, name, true);
    return cache.last;
  };
}

// Whether two raw styles declare the same values in the same order, which
// decides which of two keys for one property wins
function sameStyle(a: unknown, b: unknown): boolean {
  if (Object.is(a, b)) {
    return typeof a !== 'object' || a === null;
  }
  if (
    a == null ||
    b == null ||
    typeof a !== 'object' ||
    typeof b !== 'object'
  ) {
    return false;
  }
  if (Array.isArray(a) !== Array.isArray(b)) {
    return false;
  }
  const keys = Object.keys(a);
  const otherKeys = Object.keys(b);
  if (keys.length !== otherKeys.length) {
    return false;
  }
  for (let i = 0; i < keys.length; i++) {
    // $FlowFixMe[invalid-computed-prop] both are objects here
    if (keys[i] !== otherKeys[i] || !sameStyle(a[keys[i]], b[keys[i]])) {
      return false;
    }
  }
  return true;
}

function copyStyle(value: unknown): unknown {
  if (value == null || typeof value !== 'object') {
    return value;
  }
  if (Array.isArray(value)) {
    return value.map(copyStyle);
  }
  const copy: {[key: string]: unknown} = {};
  for (const key of Object.keys(value)) {
    copy[key] = copyStyle(value[key]);
  }
  return copy;
}

/** A dynamic style the build-time compiler found in a `create()` call. */
export function __dynamic(
  fn: (...args: Array<unknown>) => unknown,
): (...args: Array<unknown>) => CompiledNamespace {
  return dynamicNamespace(fn, 'dynamic');
}

// --- props ------------------------------------------------------------------------

const EMPTY: ElementPropsResult = {};
Object.freeze(EMPTY);

/**
 * `stylex.props()`: the RN props for the given styles, merged as StyleX merges
 * them. The result is cached on the namespaces and must not be mutated.
 */
// Typed through `props`, whose body reads `arguments`: a rest parameter
// would allocate an array on every call
export const props: (...styles: ReadonlyArray<StyleXStyles>) => PropsResult =
  // $FlowFixMe[incompatible-type] the element keys are for the JSX runtime
  propsOf;

function propsOf(): ElementPropsResult {
  const count = arguments.length;
  if (count === 1) {
    const only = arguments[0];
    if (
      only != null &&
      typeof only === 'object' &&
      only.$$rn === 1 &&
      only.$d === undefined &&
      only.$t !== true
    ) {
      return only.$p ?? single(only);
    }
  }
  let node: CacheNode | null = null;
  sawDynamic = false;
  sawTransient = false;
  for (let i = 0; i < count; i++) {
    node = descend(node, arguments[i]);
  }
  if (node == null) {
    return EMPTY;
  }
  if (sawTransient) {
    // A dynamic style compiled here travels with the props, unmemoized
    const list: Array<CompiledNamespace> = [];
    for (let i = 0; i < count; i++) {
      collect(list, arguments[i]);
    }
    return transientProps(list, sawDynamic ? dynamicValues(arguments) : null);
  }
  if (node.$p === undefined) {
    const list: Array<CompiledNamespace> = [];
    for (let i = 0; i < count; i++) {
      collect(list, arguments[i]);
    }
    node.$p = merge(list);
  }
  const values = sawDynamic ? dynamicValues(arguments) : null;
  if (values != null) {
    // The handle with the values of its templates' slots, in order
    // $FlowFixMe[incompatible-use] filled above
    // $FlowFixMe[incompatible-type] a handle where templates are merged
    const handle: number = node.$p.nativeStyle;
    return {...node.$p, nativeStyle: [handle, ...values]};
  }
  // $FlowFixMe[incompatible-type] filled above
  return node.$p;
}

// Whether the last `descend` pass met a dynamic style, and one compiled here
let sawDynamic = false;
let sawTransient = false;

// The props of namespaces among which some were compiled here: the
// registered ones by ID and the others whole, which the native side compiles
// into a bounded cache by their content
function transientProps(
  list: Array<CompiledNamespace>,
  values: Array<unknown> | null,
): ElementPropsResult {
  registerPending();
  const items: Array<unknown> = [];
  for (let i = 0; i < list.length; i++) {
    const compiled = list[i];
    // $FlowFixMe[prop-missing] set on namespaces compiled here
    items.push(
      compiled.$t === true ? [compiled.keys, compiled.entries] : compiled.id,
    );
  }
  const payload: {[key: string]: unknown} = {ns: items};
  // What the element needs besides its style, from the registry, which
  // compiles the combination now
  // $FlowFixMe[incompatible-use] only called when the registry exists
  const descriptor = native.transient(payload);
  if (values != null) {
    payload.v = values;
  }
  const result: {[key: string]: unknown} = {nativeStyle: payload};
  if (descriptor != null && typeof descriptor === 'object') {
    for (const which of ['before', 'after']) {
      // $FlowFixMe[invalid-computed-prop] the registry's descriptor
      // $FlowFixMe[incompatible-type]
      const box: ?{content: ?string, display: ?string} = descriptor[which];
      if (box != null) {
        result[which === 'before' ? '$$before' : '$$after'] = {
          nativeStyle: {ns: items, p: which},
          $$content: box.content,
          $$display: box.display,
        };
      }
    }
    // $FlowFixMe[prop-missing] the registry's descriptor
    if (descriptor.press === true) {
      result.$$press = true;
    }
    // $FlowFixMe[prop-missing] the registry's descriptor
    if (descriptor.display != null) {
      result.$$display = descriptor.display;
    }
  }
  // $FlowFixMe[incompatible-indexer] a props result, built field by field
  // $FlowFixMe[incompatible-type]
  return result;
}

// The values of the dynamic styles among `styles`, in order, or null
function dynamicValues(styles: $ArrayLike<unknown>): Array<unknown> | null {
  let values: Array<unknown> | null = null;
  const visit = (style: unknown) => {
    if (style == null || typeof style !== 'object') {
      return;
    }
    if (Array.isArray(style)) {
      style.forEach(visit);
      return;
    }
    if (style.$v != null) {
      values ??= [];
      // $FlowFixMe[incompatible-type] a dynamic style's values
      for (const value of style.$v) {
        values.push(value);
      }
    }
  };
  for (let i = 0; i < styles.length; i++) {
    visit(styles[i]);
  }
  return values;
}

type CacheNode = {
  $p: ElementPropsResult | void,
  $n: WeakMap<CompiledNamespace, CacheNode> | void,
  ...
};

function single(only: CompiledNamespace): ElementPropsResult {
  const result = merge([only]);
  only.$p = result;
  return result;
}

// The cache node after `style`: the namespace itself first, then each next
// namespace keyed in the previous one's map. Arrays and falsy entries take no
// node, as `props()` flattens and skips them.
function descend(node: CacheNode | null, style: unknown): CacheNode | null {
  // The common case first: a namespace, then a dynamic style's instance
  // $FlowFixMe[incompatible-use] checked by the namespace tag
  // $FlowFixMe[incompatible-type]
  let compiled: CompiledNamespace | null = style?.$$rn === 1 ? style : null;
  if (compiled === null) {
    if (Array.isArray(style)) {
      let current = node;
      for (let i = 0; i < style.length; i++) {
        current = descend(current, style[i]);
      }
      return current;
    }
    if (style != null && style !== false && style !== true && style !== '') {
      report(
        'stylex.props(): pass only stylex.create() styles; got ' +
          JSON.stringify(style).slice(0, 80),
      );
    }
    return node;
  }
  // Compared strictly: Hermes compiles a strict comparison inline, and a
  // loose one with an object through its general equality
  if (compiled.$d !== undefined) {
    // The cache follows the template; the values travel beside the handle
    sawDynamic = true;
    compiled = compiled.$d;
  }
  if (compiled.$t === true) {
    sawTransient = true;
  }
  if (node === null) {
    return compiled;
  }
  // `??=` tests for null and undefined without the general equality
  // $FlowFixMe[incompatible-type] `??=` leaves a map
  const next: WeakMap<CompiledNamespace, CacheNode> = (node.$n ??=
    new WeakMap());
  // $FlowFixMe[incompatible-type] refined above: a namespace
  let child = next.get(compiled);
  if (child === undefined) {
    child = {$p: undefined, $n: undefined};
    // $FlowFixMe[incompatible-type] refined above: a namespace
    next.set(compiled, child);
  }
  return child;
}

function collect(list: Array<CompiledNamespace>, style: unknown): void {
  if (style == null || typeof style !== 'object') {
    return;
  }
  if (Array.isArray(style)) {
    for (let i = 0; i < style.length; i++) {
      collect(list, style[i]);
    }
    return;
  }
  if (style.$$rn === 1) {
    // $FlowFixMe[incompatible-type] a compiled namespace, checked by `$$rn`
    // $FlowFixMe[incompatible-variance]
    list.push(style.$d ?? style);
  }
}

function merge(list: Array<CompiledNamespace>): ElementPropsResult {
  if (native != null) {
    registerPending();
    const ids: Array<number> = [];
    for (let i = 0; i < list.length; i++) {
      ids.push(list[i].id);
    }
    return fromNative(native.combine(ids));
  }
  const result = compile.mergeEntries(list, finishPatch);
  if (result.style != null && result.style.animationKeyframes != null) {
    result.style.animationKeyframes = finishKeyframes(
      result.style.animationKeyframes,
    );
  }
  return __DEV__ ? deepFreeze(result) : result;
}

/**
 * A native patch's values as React Native's view config would send them; the
 * native side applies patches without the view config's processing.
 */
function finishPatch(patch: {[key: string]: unknown}): {
  [key: string]: unknown,
} {
  const out: {[key: string]: unknown} = {};
  for (const key of Object.keys(patch)) {
    const value = patch[key];
    const attribute = ReactNativeStyleAttributes[key];
    if (
      value != null &&
      attribute != null &&
      typeof attribute === 'object' &&
      typeof attribute.process === 'function' &&
      !(typeof value === 'string' && isNativeString(value))
    ) {
      // $FlowFixMe[not-a-function] a style attribute with a `process` function
      out[key] = attribute.process(value);
    } else {
      out[key] = value;
    }
  }
  return out;
}

function isNativeString(value: string): boolean {
  return (
    value.includes('var(') ||
    value.includes('light-dark(') ||
    /currentcolor/i.test(value) ||
    /\d(?:em|vw|vh|vmin|vmax|svw|svh|lvw|lvh|dvw|dvh)\b/.test(value)
  );
}

// Bounded, as runtime keyframes can be created without end
const finishedKeyframes: Map<string, string> = new Map();
const FINISHED_KEYFRAMES_LIMIT = 256;

// Keyframe stops reach the native animation backend without the view config,
// so their colors are converted here once per keyframes
function finishKeyframes(json: unknown): unknown {
  if (typeof json !== 'string') {
    return json;
  }
  let finished = finishedKeyframes.get(json);
  if (finished == null) {
    const stops: Array<{[key: string]: unknown}> = JSON.parse(json);
    finished = JSON.stringify(
      stops.map(stop => {
        const out: {[key: string]: unknown} = {};
        for (const key of Object.keys(stop)) {
          const value = stop[key];
          out[key] =
            key === 'transform' || key === 'offset'
              ? value
              : finishValue(key, value);
        }
        return out;
      }),
    );
    if (finishedKeyframes.size >= FINISHED_KEYFRAMES_LIMIT) {
      finishedKeyframes.clear();
    }
    finishedKeyframes.set(json, finished);
  }
  return finished;
}

function finishValue(key: string, value: unknown): unknown {
  const attribute = ReactNativeStyleAttributes[key];
  if (
    value != null &&
    attribute != null &&
    typeof attribute === 'object' &&
    typeof attribute.process === 'function'
  ) {
    return attribute.process(value);
  }
  return value;
}

function deepFreeze<T>(value: T): T {
  if (value != null && typeof value === 'object' && !Object.isFrozen(value)) {
    Object.freeze(value);
    for (const key of Object.keys(value)) {
      // $FlowFixMe[incompatible-use]
      deepFreeze(value[key]);
    }
  }
  return value;
}

/** A `props()` result merged at build time, finished for this platform. */
export function __props(merged: {
  readonly [key: string]: unknown,
}): ElementPropsResult {
  // $FlowFixMe[incompatible-type] a merge result from compile.js
  const result: {[key: string]: unknown} = {...merged};
  const nativeStyle = result.nativeStyle;
  if (nativeStyle != null && typeof nativeStyle === 'object') {
    // $FlowFixMe[incompatible-use]
    // $FlowFixMe[incompatible-type] the payload the compiler built
    const variants: ?Array<[unknown, {[key: string]: unknown}]> = nativeStyle.v;
    if (variants != null) {
      result.nativeStyle = {
        ...nativeStyle,
        v: variants.map(([condition, patch]) => [
          condition,
          finishPatch(patch),
        ]),
      };
    }
  }
  const style = result.style;
  if (
    style != null &&
    typeof style === 'object' &&
    style.animationKeyframes != null
  ) {
    result.style = {
      ...style,
      animationKeyframes: finishKeyframes(style.animationKeyframes),
    };
  }
  // $FlowFixMe[incompatible-indexer] a merged result from the compiler
  // $FlowFixMe[incompatible-type]
  return __DEV__ ? deepFreeze(result) : result;
}

/**
 * `stylex.attrs()`. On the web it serializes for non-React renderers; React
 * Native has only props, so it returns what `props()` does.
 */
export const attrs: (...styles: ReadonlyArray<StyleXStyles>) => PropsResult =
  // $FlowFixMe[incompatible-type] the element keys are for the JSX runtime
  propsOf;

// --- Tokens -----------------------------------------------------------------------

let varSequence = 0;

// The values `defineVars` declared, by custom property name, which a theme
// restores for the variables it does not override
const rawDefaults: {[key: string]: unknown} = {};

/** The authored default of a custom property, before native compilation. */
export function __rawRootToken(name: string): unknown {
  return rawDefaults[name];
}

/**
 * `stylex.defineVars()`: references to custom properties whose defaults apply
 * at the root of every surface, as `:root` declarations do on the web. A key
 * that starts with `--` is the property's own name. The defaults go to the
 * native side, which substitutes them where no ancestor overrides them.
 */
export function defineVars<T extends {readonly [key: string]: unknown}>(
  tokens: T,
): T {
  return defineVarsNamed(tokens, key =>
    key.startsWith('--') ? key : `--x${(varSequence++).toString(36)}-${key}`,
  );
}

/**
 * `defineVars` in a file the compiler could not evaluate: names from `scope`
 * (the file and the export), the ones an importing file computes.
 */
export function __defineVarsAt<T extends {readonly [key: string]: unknown}>(
  scope: string,
  tokens: T,
): T {
  return defineVarsNamed(tokens, key => compile.customPropertyName(scope, key));
}

function defineVarsNamed<T extends {readonly [key: string]: unknown}>(
  tokens: T,
  nameOf: (key: string) => string,
): T {
  const references: {[key: string]: string} = {};
  const defaults: {[key: string]: unknown} = {};
  for (const key of Object.keys(tokens)) {
    const name = nameOf(key);
    references[key] = `var(${name})`;
    rawDefaults[name] = unwrapType(tokens[key]);
    defaults[name] = tokenDefault(tokens[key], name);
  }
  registerRootTokens(defaults);
  // $FlowFixMe[incompatible-return] var() references stand in for the values
  // $FlowFixMe[incompatible-type] var() references stand in for the values
  return references;
}

/** Root defaults compiled at build time: `{name: value}` for the native side. */
export function __defineVars<T extends {readonly [key: string]: unknown}>(
  references: T,
  defaults: {[key: string]: unknown},
  raw: {[key: string]: unknown},
): T {
  for (const name of Object.keys(raw)) {
    rawDefaults[name] = raw[name];
  }
  registerRootTokens(defaults);
  return references;
}

function tokenDefault(value: unknown, name: string): unknown {
  const compiled = compile.compileNamespace(
    {[name]: unwrapType(value)},
    {
      report: (message: string) => report(`defineVars: ${message}`),
      supportsDeclaration,
    },
  );
  // $FlowFixMe[incompatible-use]
  return compiled.entries[name]?.tk ?? null;
}

let rootTokens: {[key: string]: unknown} = {};

function registerRootTokens(defaults: {[key: string]: unknown}): void {
  rootTokens = {...rootTokens, ...defaults};
  binding?.setRootTokens?.(rootTokens);
}

/** The root defaults registered so far, by custom property name. */
export function __rootTokens(): {readonly [key: string]: unknown} {
  return rootTokens;
}

/**
 * `stylex.createTheme()`: a namespace that overrides `vars`'s custom properties
 * for the subtree of the element it is applied to.
 */
export function createTheme(
  vars: {readonly [key: string]: unknown},
  overrides: {readonly [key: string]: unknown},
): CompiledNamespace {
  // As on the web, the themed element declares every variable of the group:
  // the ones the theme does not override take their defaults again, so themes
  // do not compound when nested
  const declarations: {[key: string]: unknown} = {};
  for (const key of Object.keys(vars)) {
    const reference = vars[key];
    const name =
      typeof reference === 'string'
        ? /^var\((--[^,)]+)/.exec(reference)?.[1]
        : null;
    if (name == null) {
      continue;
    }
    declarations[name] = Object.hasOwn(overrides, key)
      ? unwrapType(overrides[key])
      : (rawDefaults[name] ?? null);
  }
  for (const key of Object.keys(overrides)) {
    if (!Object.hasOwn(vars, key)) {
      report(`createTheme(): "${key}" is not a variable of the given vars`);
    }
  }
  return compileNamespace(declarations, 'createTheme');
}

/** `stylex.defineConsts()`: constants, used as they are. */
export function defineConsts<T extends {readonly [key: string]: unknown}>(
  constants: T,
): T {
  return Object.freeze({...constants});
}

/**
 * `defineConsts` in a compiled file. An importing file refers to a constant
 * by the custom property name its file and export give it, as it does to a
 * variable, so the constants are also root defaults under those names.
 */
export function __defineConstsAt<T extends {readonly [key: string]: unknown}>(
  scope: string,
  constants: T,
): T {
  const defaults: {[key: string]: unknown} = {};
  for (const key of Object.keys(constants)) {
    const value = constants[key];
    if (typeof value === 'string' || typeof value === 'number') {
      const name = compile.customPropertyName(scope, key);
      constantValues.set(name, String(value));
      defaults[name] = tokenDefault(value, name);
    }
  }
  registerRootTokens(defaults);
  return Object.freeze({...constants});
}

// `stylex.types.*` wrap a value with the syntax it registers on the web; React
// Native types values by the property that uses them, so the wrapper only
// carries the value
function typed(value: unknown): unknown {
  return value;
}

function unwrapType(value: unknown): unknown {
  return value;
}

export const types: {[key: string]: (value: unknown) => unknown} = {
  angle: typed,
  color: typed,
  url: typed,
  image: typed,
  integer: typed,
  lengthPercentage: typed,
  length: typed,
  percentage: typed,
  number: typed,
  resolution: typed,
  time: typed,
  transformFunction: typed,
  transformList: typed,
};

// --- Keyframes, fallbacks and the rest -----------------------------------------------

/**
 * `stylex.keyframes()`: a name that, used as `animationName`, runs the frames
 * on the native animation backend.
 */
export function keyframes(frames: {
  readonly [key: string]: {readonly [key: string]: unknown},
}): string {
  return compile.compileKeyframes(frames, {
    report: (message: string) => report(`keyframes: ${message}`),
    supportsDeclaration,
  });
}

/**
 * `stylex.firstThatWorks()`: the candidates in order of preference; the
 * compiler takes the first one React Native supports.
 */
export function firstThatWorks<T>(...values: Array<T>): Array<T> {
  return values;
}

/**
 * `stylex.positionTry()`. Anchor positioning has no React Native counterpart:
 * the name it returns makes `positionTryFallbacks` report as unsupported.
 */
export function positionTry(_declarations: {
  readonly [key: string]: unknown,
}): string {
  report('positionTry(): React Native has no anchor positioning');
  return '--rn-position-try';
}

/**
 * `stylex.viewTransitionClass()`. React Native runs view transitions through
 * the `<ViewTransition>` component's own animation props, so the class has no
 * effect.
 */
export function viewTransitionClass(_declarations: {
  readonly [key: string]: unknown,
}): string {
  report(
    'viewTransitionClass(): React Native view transitions take their animation from ViewTransition props',
  );
  return 'rn-view-transition';
}

/** `stylex.env`: compile-time constants from the compiler's `env` option. */
export const env: {readonly [key: string]: unknown} = Object.freeze({});

export function unstable_conditional<T>(value: T): T {
  return value;
}

/** `stylex.unstable_defineVarsNested()`: `defineVars` over a nested object. */
export function unstable_defineVarsNested<
  T extends {readonly [key: string]: unknown},
>(tokens: T): T {
  // $FlowFixMe[incompatible-return]
  // $FlowFixMe[incompatible-type] references stand in for the nested values
  return mapNested(tokens, '', flat => defineVars(flat));
}

export function unstable_defineConstsNested<
  T extends {readonly [key: string]: unknown},
>(constants: T): T {
  return constants;
}

export function unstable_createThemeNested(
  vars: {readonly [key: string]: unknown},
  overrides: {readonly [key: string]: unknown},
): CompiledNamespace {
  const flatVars: {[key: string]: unknown} = {};
  const flatOverrides: {[key: string]: unknown} = {};
  flatten(vars, '', flatVars);
  flatten(overrides, '', flatOverrides);
  return createTheme(flatVars, flatOverrides);
}

function flatten(
  value: unknown,
  prefix: string,
  out: {[key: string]: unknown},
): void {
  if (value != null && typeof value === 'object' && !isConditional(value)) {
    for (const key of Object.keys(value)) {
      // $FlowFixMe[incompatible-use]
      flatten(value[key], prefix === '' ? key : `${prefix}.${key}`, out);
    }
  } else {
    out[prefix] = value;
  }
}

function isConditional(value: {...}): boolean {
  return Object.hasOwn(value, 'default');
}

function mapNested(
  tokens: {readonly [key: string]: unknown},
  prefix: string,
  define: (flat: {[key: string]: unknown}) => {readonly [key: string]: unknown},
): {readonly [key: string]: unknown} {
  const flat: {[key: string]: unknown} = {};
  flatten(tokens, prefix, flat);
  const references = define(flat);
  const result: {[key: string]: unknown} = {};
  for (const path of Object.keys(references)) {
    const parts = path.split('.');
    let target = result;
    for (let i = 0; i < parts.length - 1; i++) {
      // $FlowFixMe[incompatible-type]
      target = target[parts[i]] ??= {};
    }
    target[parts[parts.length - 1]] = references[path];
  }
  return result;
}

// --- Markers ---------------------------------------------------------------------------

let markerSequence = 0;

/**
 * `stylex.defineMarker()`: a namespace that marks the element it is applied
 * to, for `stylex.when.*` conditions on its relatives.
 */
export function defineMarker(): CompiledNamespace {
  markerSequence += 1;
  return markerNamespace(`m${markerSequence}`);
}

/** A marker compiled at build time, under its build-time id. */
export function __marker(id: string): CompiledNamespace {
  return markerNamespace(id);
}

function markerNamespace(id: string): CompiledNamespace {
  const compiled = namespace(
    compile.compileNamespace({$$marker: id}, {report, supportsDeclaration}),
  );
  compiled.marker = id;
  return compiled;
}

const DEFAULT_MARKER: CompiledNamespace = markerNamespace('default');

export function defaultMarker(): CompiledNamespace {
  return DEFAULT_MARKER;
}

function markerIdOf(marker: unknown): string {
  if (marker != null && typeof marker === 'object') {
    // $FlowFixMe[prop-missing]
    const id = marker.marker;
    if (typeof id === 'string') {
      return id;
    }
  }
  return 'default';
}

function whenKey(
  relation: string,
): (pseudo?: string, marker?: unknown) => string {
  return (pseudo, marker) =>
    encodeWhenKey(relation, markerIdOf(marker), pseudo);
}

/** `stylex.when.*`: condition keys on a marked relative's state. */
export const when: {
  ancestor: (pseudo?: string, marker?: unknown) => string,
  descendant: (pseudo?: string, marker?: unknown) => string,
  siblingBefore: (pseudo?: string, marker?: unknown) => string,
  siblingAfter: (pseudo?: string, marker?: unknown) => string,
  anySibling: (pseudo?: string, marker?: unknown) => string,
} = {
  ancestor: whenKey('ancestor'),
  descendant: whenKey('descendant'),
  siblingBefore: whenKey('siblingBefore'),
  siblingAfter: whenKey('siblingAfter'),
  anySibling: whenKey('anySibling'),
};

// --- @supports ---------------------------------------------------------------------------

function supportsDeclaration(property: string, value: string): boolean {
  const probe: Array<string> = [];
  compile.compileNamespace(
    {[property]: value},
    {report: (message: string) => probe.push(message), supportsDeclaration},
  );
  return probe.length === 0;
}

// --- Environment ---------------------------------------------------------------------

/**
 * The media features the native side evaluates that only JavaScript knows: the
 * app's color scheme (which `Appearance.setColorScheme()` can override),
 * reduced motion and the layout direction. Sent when this module loads and
 * whenever they change.
 */
function sendEnvironment(): void {
  if (binding?.setEnvironment == null) {
    return;
  }
  binding.setEnvironment({
    colorScheme: Appearance.getColorScheme() === 'dark' ? 'dark' : 'light',
    reducedMotion: reducedMotion,
    rtl: I18nManager.getConstants().isRTL === true,
    touch: Platform.OS === 'ios' || Platform.OS === 'android',
  });
}

let reducedMotion = false;

function watchEnvironment(): void {
  Appearance.addChangeListener(sendEnvironment);
  AccessibilityInfo.isReduceMotionEnabled?.()?.then?.(
    (enabled: boolean) => {
      reducedMotion = enabled === true;
      sendEnvironment();
    },
    () => {},
  );
  AccessibilityInfo.addEventListener?.('reduceMotionChanged', enabled => {
    reducedMotion = enabled === true;
    sendEnvironment();
  });
  sendEnvironment();
}

try {
  watchEnvironment();
} catch (e) {
  report(`could not watch the color scheme and motion settings: ${String(e)}`);
}

/** Overrides the environment the native side evaluates media features with. */
export function unstable_setEnvironment(environment: {
  readonly [key: string]: unknown,
}): void {
  binding?.setEnvironment?.(environment);
}

// --- legacyMerge ----------------------------------------------------------------------

/** `stylex.legacyMerge`, Meta's deprecated call form: `props()`'s style. */
export function legacyMerge(): ?ViewStyleProp {
  return props.apply(null, arguments).style;
}

export type StyleXStyles = unknown;
export type StaticStyles = unknown;
