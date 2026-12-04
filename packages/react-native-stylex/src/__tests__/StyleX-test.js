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

describe('the runtime', () => {
  let stylex;
  let rootTokens;
  let environment;

  beforeEach(() => {
    jest.resetModules();
    rootTokens = null;
    environment = null;
    // Native modules, and StyleX's with only the functions these tests
    // observe: `props()` merges in JavaScript
    global.__turboModuleProxy = () => null;
    jest.doMock('../NativeStyleX', () => ({
      __esModule: true,
      default: {
        install: () => ({
          setRootTokens: tokens => {
            rootTokens = tokens;
          },
          setEnvironment: value => {
            environment = value;
          },
        }),
      },
    }));
    stylex = require('../StyleX');
  });

  afterEach(() => {
    delete global.__turboModuleProxy;
  });

  test('props() returns the same object for the same styles', () => {
    const styles = stylex.create({
      a: {width: 1},
      b: {height: 2},
      c: {opacity: 0.5},
    });
    const first = stylex.props(styles.a, styles.b);
    expect(first.style).toEqual({width: 1, height: 2});
    expect(stylex.props(styles.a, styles.b)).toBe(first);
    // Falsy arguments and nesting do not change the merge
    expect(stylex.props(false, [styles.a, null, [styles.b]], undefined)).toBe(
      first,
    );
    expect(stylex.props(styles.b, styles.a)).not.toBe(first);
    expect(stylex.props(styles.c)).toBe(stylex.props(styles.c));
    expect(stylex.props()).toEqual({});
  });

  test('a dynamic style compiles once per distinct style', () => {
    let scale = 1;
    const shared = {width: 1};
    const styles = stylex.create({
      sized: width => ({width, height: width}),
      fromObject: input => ({width: input.width}),
      fromClosure: factor => ({width: factor * scale}),
      mutating: width => {
        shared.width = width;
        return shared;
      },
    });
    // The function runs on every call: it may read more than its arguments
    expect(stylex.props(styles.fromClosure(10)).style.width).toBe(10);
    scale = 2;
    expect(stylex.props(styles.fromClosure(10)).style.width).toBe(20);
    // A function that returns one object it changes is compared by value
    expect(stylex.props(styles.mutating(5)).style.width).toBe(5);
    expect(stylex.props(styles.mutating(6)).style.width).toBe(6);
    expect(styles.sized(10)).toBe(styles.sized(10));
    expect(stylex.props(styles.sized(10)).style.width).toBe(10);
    expect(stylex.props(styles.sized('50%')).style.width).toBe('50%');
    // An object argument is read on every call, as it may have changed
    const input = {width: 10};
    const first = styles.fromObject(input);
    expect(styles.fromObject(input)).toBe(first);
    input.width = 20;
    expect(stylex.props(styles.fromObject(input)).style.width).toBe(20);
    expect(styles.fromObject({width: 20})).not.toBe(first);
  });

  test('defineVars registers root defaults and createTheme declares the whole group', () => {
    const vars = stylex.defineVars({accent: 'blue', '--gap': '8px'});
    expect(vars['--gap']).toBe('var(--gap)');
    const accent = /^var\((--[^)]+)\)$/.exec(vars.accent)[1];
    expect(rootTokens).toEqual({[accent]: 'blue', '--gap': '8px'});
    // As on the web, a theme resets the variables it does not override
    const theme = stylex.createTheme(vars, {accent: 'red'});
    expect(stylex.props(theme).nativeStyle.t).toEqual({
      [accent]: 'red',
      '--gap': '8px',
    });
  });

  test('markers and when.* name each other', () => {
    const card = stylex.defineMarker();
    const key = stylex.when.ancestor(':hover', card);
    const styles = stylex.create({reader: {opacity: {default: 1, [key]: 0.5}}});
    expect(stylex.props(card).nativeStyle).toEqual({m: [card.marker]});
    expect(stylex.props(styles.reader).nativeStyle.v).toEqual([
      [[0, 0, [[0, card.marker, 1, 0]]], {opacity: 0.5}],
    ]);
    expect(stylex.props(stylex.defaultMarker()).nativeStyle).toEqual({
      m: ['default'],
    });
  });

  test('variant patches carry values as the view config sends them', () => {
    const styles = stylex.create({
      a: {backgroundColor: {default: 'red', ':hover': 'blue'}},
    });
    const [[, patch]] = stylex.props(styles.a).nativeStyle.v;
    expect(typeof patch.backgroundColor).toBe('number');
  });

  test('the environment reaches the native side', () => {
    expect(environment).toEqual(
      expect.objectContaining({
        colorScheme: expect.any(String),
        reducedMotion: false,
      }),
    );
    stylex.unstable_setEnvironment({colorScheme: 'dark'});
    expect(environment).toEqual({colorScheme: 'dark'});
  });

  test('compiled definitions are named by file and export', () => {
    const vars = stylex.__defineVarsAt('pkg:tokens.stylex#colors', {
      accent: 'blue',
    });
    const consts = stylex.__defineConstsAt('pkg:tokens.stylex#sizes', {
      gap: 8,
      '--edge': '2px',
    });
    expect(consts).toEqual({gap: 8, '--edge': '2px'});
    const accent = compile.customPropertyName(
      'pkg:tokens.stylex#colors',
      'accent',
    );
    const gap = compile.customPropertyName('pkg:tokens.stylex#sizes', 'gap');
    expect(vars.accent).toBe(`var(${accent})`);
    expect(rootTokens).toEqual(
      expect.objectContaining({[accent]: 'blue', [gap]: '8', '--edge': '2px'}),
    );
  });

  test('an imported constant in a shorthand compiles with its value', () => {
    stylex.__defineConstsAt('pkg:sizes.stylex#sizes', {grow: '1 0 auto'});
    const name = compile.customPropertyName('pkg:sizes.stylex#sizes', 'grow');
    const raw = {flex: `var(${name})`, width: 10};
    const compiled = compile.compileNamespace(raw, {
      report() {},
      supportsDeclaration: () => true,
    });
    const namespace = stylex.__namespace(compiled.keys, compiled.entries, raw);
    expect(stylex.props(namespace).style).toEqual({
      flexGrow: 1,
      flexShrink: 0,
      flexBasis: 'auto',
      width: 10,
    });
  });

  test('defineConsts, firstThatWorks and types are plain values', () => {
    expect(stylex.defineConsts({a: 1})).toEqual({a: 1});
    expect(stylex.firstThatWorks('sticky', 'relative')).toEqual([
      'sticky',
      'relative',
    ]);
    expect(stylex.types.color('red')).toBe('red');
    const styles = stylex.create({
      a: {position: stylex.firstThatWorks('sticky', 'relative')},
    });
    expect(stylex.props(styles.a).style.position).toBe('relative');
  });
});
