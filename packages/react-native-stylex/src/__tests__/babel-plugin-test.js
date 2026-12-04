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

const plugin = require('../babel-plugin');
const babel = require('@babel/core');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');

// A throwaway package, so names that hash the file's path within its package
// do not depend on this checkout
const root = fs.mkdtempSync(path.join(os.tmpdir(), 'stylex-plugin-'));
fs.writeFileSync(
  path.join(root, 'package.json'),
  JSON.stringify({name: 'fixture'}),
);

// `options.caller` names the bundler, as Metro does; the rest are the plugin's
function transform(file, source, options = {}) {
  const {caller, ...pluginOptions} = options;
  const filename = path.join(root, file);
  fs.writeFileSync(filename, source);
  const warnings = [];
  const warn = jest
    .spyOn(console, 'warn')
    .mockImplementation(message => warnings.push(message));
  try {
    const {code} = babel.transformSync(source, {
      filename,
      babelrc: false,
      configFile: false,
      caller: caller != null ? {name: caller} : undefined,
      plugins: ['@babel/plugin-syntax-jsx', [plugin, pluginOptions]],
    });
    return {code, warnings};
  } finally {
    warn.mockRestore();
  }
}

afterAll(() => {
  fs.rmSync(root, {recursive: true, force: true});
});

test('static namespaces compile, and the rest compile at runtime', () => {
  const {code} = transform(
    'create.js',
    `import * as stylex from '@stylexjs/stylex';
     const size = 10;
     export const styles = stylex.create({
       box: {width: size * 2, color: {default: 'red', ':hover': 'blue'}},
       dynamic: (width) => ({width}),
       runtime: {width: globalThis.unknown},
     });`,
  );
  expect(code).toContain('import * as _stylex$rn from "@stylexjs/stylex"');
  // A compiled namespace is its ID; the module registers its entries in one call
  const id = /"box": _stylex\$rn\.__ns\((\d+)\)/.exec(code)[1];
  const table = JSON.parse(
    JSON.parse(/_stylex\$rn\.__module\(("(?:[^"\\]|\\.)*")\)/.exec(code)[1]),
  );
  const box = table.n.find(([namespaceId]) => namespaceId === Number(id));
  expect(box[1]).toEqual(['width', 'color']);
  expect(box[2].width.f.s).toEqual({width: 20});
  // A dynamic style is a template whose slot a custom property fills: the
  // function computes only the value
  const template =
    /"dynamic": _stylex\$rn\.__dynamicStyle\((\d+), width => \[width\]/.exec(
      code,
    )[1];
  const slots = table.n.find(
    ([namespaceId]) => namespaceId === Number(template),
  );
  expect(slots[3]).toBe(1);
  expect(slots[2].width.f.r).toEqual({width: `var(--d${template}_0)`});
  expect(code).toMatch(/"runtime": _stylex\$rn\.create\(\{\s*"runtime": \{/);
});

test('props() of compiled namespaces is merged at build time', () => {
  const {code} = transform(
    'props.js',
    `import * as stylex from '@stylexjs/stylex';
     function Box({active, wide}) {
       return [
         stylex.props(styles.base),
         stylex.props(styles.base, active && styles.active, wide ? styles.wide : null),
         stylex.props(styles.base, pick()),
       ];
     }
     const styles = stylex.create({
       base: {width: 10},
       active: {opacity: 0.5},
       wide: {width: 20},
     });`,
  );
  // One result for the plain call and four for the two conditions, each the
  // handle of its combination, which the module registers
  expect(code.match(/[=] _stylex\$rn\.__static\(/g)).toHaveLength(5);
  const table = JSON.parse(
    JSON.parse(/_stylex\$rn\.__module\(("(?:[^"\\]|\\.)*")\)/.exec(code)[1]),
  );
  // Base alone is one combination, for the plain call and both conditions false
  expect(table.c).toHaveLength(4);
  expect(code).toMatch(
    /active \? wide \? _stylexProps\d+ : _stylexProps\d+ : wide \?/,
  );
  // An argument it cannot see through stays a runtime merge
  expect(code).toContain('stylex.props(styles.base, pick())');
});

test("a Metro bundle passes a static result's handle as the attribute, unless a branch is empty", () => {
  const {code} = transform(
    'attribute.js',
    `import * as stylex from '@stylexjs/stylex';
     const styles = stylex.create({base: {width: 1}, a: {width: 2}, b: {width: 3}});
     export const f = (on) => [
       <View {...stylex.props(on ? styles.a : styles.b)} />,
       <View {...stylex.props(styles.base)} {...stylex.props(on && styles.a)} />,
     ];`,
    {caller: 'metro'},
  );
  expect(code).toMatch(/<View nativeStyle=\{on \? \d+ : \d+\} \/>/);
  // The empty branch spreads nothing, so the earlier handle stands
  expect(code).toMatch(
    /<View nativeStyle=\{\d+\} \{\.\.\.on \? _stylexProps\w* : _stylexProps\w*\} \/>/,
  );
});

test('an edited style gets a new ID, so Fast Refresh updates its views', () => {
  const idOf = width =>
    /"box": _stylex\$rn\.__ns\((\d+)\)/.exec(
      transform(
        'edited.js',
        `import * as stylex from '@stylexjs/stylex';
         export const styles = stylex.create({box: {width: ${width}}});`,
      ).code,
    )[1];
  expect(idOf(40)).toBe(idOf(40));
  expect(idOf(45)).not.toBe(idOf(40));
  // A dynamic style's template too, when only a constant it folds changes
  const templateOf = width =>
    /__dynamicStyle\((\d+),/.exec(
      transform(
        'edited-template.js',
        `import * as stylex from '@stylexjs/stylex';
         const WIDTH = ${width};
         export const styles = stylex.create({sized: height => ({width: WIDTH, height})});`,
      ).code,
    )[1];
  expect(templateOf(40)).toBe(templateOf(40));
  expect(templateOf(45)).not.toBe(templateOf(40));
});

test("a template's slot names leave an authored custom property alone", () => {
  const {code} = transform(
    'authored-slot.js',
    `import * as stylex from '@stylexjs/stylex';
     export const styles = stylex.create({sized: width => ({width, height: 'var(--dSLOT_0)'})});`,
  );
  const id = /__dynamicStyle\((\d+),/.exec(code)[1];
  const table = JSON.parse(
    JSON.parse(/_stylex\$rn\.__module\(("(?:[^"\\]|\\.)*")\)/.exec(code)[1]),
  );
  const template = table.n.find(([namespaceId]) => namespaceId === Number(id));
  expect(template[2].width.f.r).toEqual({width: `var(--d${id}_0)`});
  expect(template[2].height.f.r).toEqual({height: 'var(--dSLOT_0)'});
});

test("a template's slot names leave authored keys alone, and an explicit undefined compiles", () => {
  const {code} = transform(
    'authored-keys.js',
    `import * as stylex from '@stylexjs/stylex';
     export const styles = stylex.create({
       declared: width => ({width, '--dSLOT_0': '7px'}),
       queried: width => ({width, height: {default: 1, '@container card--dSLOT_0 (min-width: 10px)': 2}}),
       unset: width => ({width, height: undefined}),
       escaped: width => ({width, '--d\\u0053LOT_0': '7px'}),
     });`,
  );
  const table = JSON.parse(
    JSON.parse(/_stylex\$rn\.__module\(("(?:[^"\\]|\\.)*")\)/.exec(code)[1]),
  );
  const ids = [...code.matchAll(/__dynamicStyle\((\d+),/g)].map(match =>
    Number(match[1]),
  );
  expect(ids).toHaveLength(3);
  const [declared, queried, escaped] = ids.map(id =>
    table.n.find(([namespaceId]) => namespaceId === id),
  );
  expect(declared[1]).toContain('--dSLOT_0');
  expect(JSON.stringify(queried[2])).toContain('card--dSLOT_0');
  // The key the source spells with an escape, decoded
  expect(escaped[1]).toContain('--dSLOT_0');
  // An explicit undefined unsets nothing a template can say: the style
  // compiles when it runs
  expect(code).toMatch(/"unset": _stylex\$rn\.__dynamic\(/);
});

test('variables are named by key or by file, export and key, the same in every file', () => {
  const {code: tokens} = transform(
    'tokens.stylex.js',
    `import * as stylex from '@stylexjs/stylex';
     export const colors = stylex.defineVars({accent: 'blue', '--gap': '8px'});
     export const card = stylex.defineMarker();`,
  );
  const accent = /accent: "var\((--x[a-z0-9]+)\)"/.exec(tokens)[1];
  expect(tokens).toContain('"--gap": "var(--gap)"');
  const marker = /__marker\("(m[a-z0-9]+)"\)/.exec(tokens)[1];

  const {code: user} = transform(
    'user.js',
    `import * as stylex from '@stylexjs/stylex';
     import {colors, card} from './tokens.stylex';
     export const styles = stylex.create({
       box: {
         color: colors.accent,
         padding: colors['--gap'],
         opacity: {default: 1, [stylex.when.ancestor(':hover', card)]: 0.5},
       },
     });`,
  );
  expect(user).toContain(`var(${accent})`);
  expect(user).toContain('var(--gap)');
  expect(user).toContain(marker);
});

test('an importer names members without reading the defining file', () => {
  // A platform file names its definitions as the file it stands in for
  const {code: ios} = transform(
    'theme.stylex.ios.js',
    `import * as stylex from '@stylexjs/stylex';
     export const colors = stylex.defineVars({accent: 'blue'});
     export const sizes = stylex.defineConsts({gap: 8});`,
  );
  const accent = /accent: "var\((--x[a-z0-9]+)\)"/.exec(ios)[1];
  expect(ios).toMatch(
    /__defineConstsAt\("fixture:theme\.stylex#sizes", \{\s*gap: 8\s*\}\)/,
  );
  const gap = plugin.varName(
    path.join(root, 'theme.stylex.js'),
    'sizes',
    'gap',
  );

  // No generic file exists: the importer reads none
  const {code: user} = transform(
    'theme-user.js',
    `import * as stylex from '@stylexjs/stylex';
     import {colors, sizes} from './theme.stylex';
     export const styles = stylex.create({
       box: {color: colors.accent, width: sizes.gap},
       wide: {[sizes.wideQuery]: {width: 1}},
     });`,
  );
  expect(user).toContain(`var(${accent})`);
  expect(user).toContain(`var(${gap})`);
  // A constant used as a condition is left to the runtime, which has its value
  expect(user).toMatch(/"wide": _stylex\$rn\.create\(/);

  // In a shorthand, the raw style goes along for the runtime to inline a
  // constant, and no props() is merged at build time
  const {code: shorthand} = transform(
    'theme-shorthand.js',
    `import * as stylex from '@stylexjs/stylex';
     import {sizes} from './theme.stylex';
     const styles = stylex.create({box: {flex: sizes.gap}});
     export const props = stylex.props(styles.box);`,
  );
  expect(shorthand).toMatch(
    /__namespace\(\["flex"\], \{[\s\S]*\}, \{\s*flex: "var\(--x[a-z0-9]+\)"\s*\}\)/,
  );
  expect(shorthand).toContain('stylex.props(styles.box)');
});

test('an object a file changes is not folded', () => {
  const {code} = transform(
    'mutable.js',
    `import * as stylex from '@stylexjs/stylex';
     const size = {width: 10};
     size.width = 20;
     const fixed = {width: 30};
     export const styles = stylex.create({
       changed: {width: size.width},
       read: {width: fixed.width},
     });`,
  );
  expect(code).toMatch(/"changed": _stylex\$rn\.create\(/);
  expect(code).toContain('width: 30');

  // A spread copy shares the nested objects
  const {code: spread} = transform(
    'spread.js',
    `import * as stylex from '@stylexjs/stylex';
     const source = {box: {width: 10}};
     const alias = {...source};
     alias.box.width = 20;
     export const styles = stylex.create({read: {width: source.box.width}});`,
  );
  expect(spread).toMatch(/"read": _stylex\$rn\.create\(/);
});

test('a dynamic style keeps the bindings of its free names', () => {
  const {code} = transform(
    'dynamic.js',
    `import * as stylex from '@stylexjs/stylex';
     const args = {offset: 20};
     export const styles = stylex.create({box: x => ({width: x + args.offset})});`,
  );
  expect(code).toMatch(/__dynamicStyle\(\d+, x => \[x \+ args\.offset\]/);
});

test('the runtime import takes a name no binding in the file has', () => {
  const {code} = transform(
    'shadow.js',
    `import * as stylex from '@stylexjs/stylex';
     function f(_stylex$rn) {
       return stylex.create({box: {width: 1}});
     }`,
  );
  expect(code).toContain('import * as _stylex$rn2 from "@stylexjs/stylex"');
  expect(code).toContain('_stylex$rn2.__ns(');
});

test('what React Native cannot express is a build warning with its location', () => {
  const {warnings} = transform(
    'warn.js',
    `import * as stylex from '@stylexjs/stylex';
     export const styles = stylex.create({
       box: {clipPath: 'circle(50%)'},
     });`,
  );
  expect(warnings).toHaveLength(1);
  expect(warnings[0]).toMatch(
    /warn\.js:3:\d+: box\.clipPath: clipPath is not supported/,
  );
});

test('a file that does not import StyleX is left alone', () => {
  const source = `const stylex = {create: x => x}; export default stylex.create({a: {}});`;
  expect(transform('other.js', source).code).not.toContain('_stylex$rn');
});
