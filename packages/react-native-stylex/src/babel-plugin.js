/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @noflow
 * @format
 */

/* eslint-disable no-bitwise -- combinations of conditions are enumerated as bit masks */

'use strict';

/**
 * The StyleX compiler for React Native: a Babel plugin that does at build time
 * what `@stylexjs/stylex` can for native.
 *
 * - `stylex.create()` namespaces it can evaluate become compiled namespaces
 *   (the RN props, variants, custom property references and their priorities),
 *   so the runtime only merges them. A namespace it cannot evaluate is
 *   compiled when its module loads, and a dynamic style when it is called.
 * - `stylex.props()` over namespaces it compiled, with at most three
 *   conditional arguments, becomes a lookup of results merged here.
 * - `defineVars`, `defineMarker`, `keyframes`, `when.*`, `firstThatWorks`,
 *   `defineConsts`, `types.*` and `env` are evaluated here. A variable's or a
 *   constant's name is its key when the key starts with `--`, and otherwise a
 *   hash of the file's path in its package (without extension or platform
 *   suffix), the export and the key. An importing file computes a member of
 *   a `.stylex` import as `var(<name>)` from the import alone, never reading
 *   the defining file, so its output does not depend on another file's
 *   contents; constants are root defaults under their names for that reason.
 *
 * What React Native cannot express is reported as a build warning with its
 * location, and left out of the compiled style.
 */

const compile = require('./compile');
const {encodeWhenKey} = require('./conditions');
const fs = require('node:fs');
const path = require('node:path');

const SOURCES = new Set(['@stylexjs/stylex', 'react-native/stylex']);
const RUNTIME = '_stylex$rn';
const STYLEX_FILE = /\.stylex(?:\.[cm]?[jt]sx?)?$/;

// Calls whose result the evaluator computes
const NOT_CONFIDENT = Symbol('not confident');

module.exports = function styleXReactNative(babel) {
  const t = babel.types;
  // Metro bundles for Fabric, where `props()` returns handles; Jest's
  // transform runs the merge in JavaScript
  const metro = babel.caller?.(caller => caller?.name === 'metro') === true;
  return {
    name: 'stylex-react-native',
    visitor: {
      Program: {
        enter(programPath, state) {
          const filename = state.filename ?? state.file.opts.filename ?? '';
          const imports = collectImports(programPath);
          if (imports == null) {
            return;
          }
          const context = {
            t,
            filename,
            imports,
            runtime: runtimeName(programPath),
            importedNames: new Set(),
            env: state.opts?.env ?? {},
            metro,
            warnings: [],
            namespaces: new Map(),
            hoisted: [],
            // The module's namespaces and static combinations, registered
            // with the native registry in one call
            table: [],
            combinations: [],
            combinationHandles: new Set(),
            creates: 0,
            programPath,
            usedRuntime: false,
          };
          // Definitions first, so `props()` finds every namespace the file
          // compiles wherever its `create()` sits
          programPath.traverse({
            CallExpression(callPath) {
              transformCall(callPath, context, false);
            },
          });
          programPath.traverse({
            CallExpression(callPath) {
              transformCall(callPath, context, true);
            },
          });
          const prologue = [];
          if (context.table.length > 0 || context.combinations.length > 0) {
            prologue.push(
              t.expressionStatement(
                t.callExpression(runtimeMember(context, '__module'), [
                  t.stringLiteral(
                    JSON.stringify({n: context.table, c: context.combinations}),
                  ),
                ]),
              ),
            );
          }
          if (prologue.length > 0 || context.hoisted.length > 0) {
            const body = programPath.get('body');
            const lastImport = body.filter(p => p.isImportDeclaration()).pop();
            const declarations = [
              ...prologue,
              ...context.hoisted.map(([id, init]) =>
                t.variableDeclaration('const', [
                  t.variableDeclarator(id, init),
                ]),
              ),
            ];
            if (lastImport != null) {
              lastImport.insertAfter(declarations);
            } else {
              programPath.unshiftContainer('body', declarations);
            }
          }
          if (context.usedRuntime) {
            programPath.unshiftContainer(
              'body',
              t.importDeclaration(
                [t.importNamespaceSpecifier(t.identifier(context.runtime))],
                t.stringLiteral('@stylexjs/stylex'),
              ),
            );
          }
          if (context.warnings.length > 0 && state.opts?.silent !== true) {
            for (const warning of context.warnings) {
              console.warn(`[StyleX] ${filename}${warning}`);
            }
          }
        },
      },
    },
  };
};

// --- Imports -------------------------------------------------------------------

// The name of the runtime import this plugin adds: one no identifier in the
// file has, so no binding of the file can capture the generated calls
function runtimeName(programPath) {
  const names = new Set();
  programPath.traverse({
    Identifier(identifierPath) {
      names.add(identifierPath.node.name);
    },
  });
  let name = RUNTIME;
  for (let i = 2; names.has(name); i++) {
    name = `${RUNTIME}${i}`;
  }
  return name;
}

/**
 * The local names the file gives `@stylexjs/stylex`: a namespace (`stylex`) and
 * named imports (`create`), or null when it does not import it.
 */
function collectImports(programPath) {
  const namespaces = new Set();
  const named = new Map();
  for (const statement of programPath.get('body')) {
    if (!statement.isImportDeclaration()) {
      continue;
    }
    if (!SOURCES.has(statement.node.source.value)) {
      continue;
    }
    for (const specifier of statement.node.specifiers) {
      if (
        specifier.type === 'ImportNamespaceSpecifier' ||
        specifier.type === 'ImportDefaultSpecifier'
      ) {
        namespaces.add(specifier.local.name);
      } else if (specifier.type === 'ImportSpecifier') {
        const imported =
          specifier.imported.type === 'Identifier'
            ? specifier.imported.name
            : specifier.imported.value;
        named.set(specifier.local.name, imported);
      }
    }
  }
  if (namespaces.size === 0 && named.size === 0) {
    return null;
  }
  return {namespaces, named};
}

/**
 * The StyleX API a callee names (`create`, `when.ancestor`, `types.color`), or
 * null. Checks that the identifier is the import, not a shadowing binding.
 */
function apiName(calleePath, context) {
  const node = calleePath.node;
  if (node.type === 'Identifier') {
    const imported = context.imports.named.get(node.name);
    if (imported != null && isImportBinding(calleePath, node.name)) {
      return imported;
    }
    return null;
  }
  if (node.type === 'MemberExpression' && !node.computed) {
    const parts = [];
    let current = node;
    while (current.type === 'MemberExpression' && !current.computed) {
      parts.unshift(current.property.name);
      current = current.object;
    }
    if (current.type !== 'Identifier') {
      return null;
    }
    if (
      context.imports.namespaces.has(current.name) &&
      isImportBinding(calleePath, current.name)
    ) {
      return parts.join('.');
    }
    const imported = context.imports.named.get(current.name);
    if (imported != null && isImportBinding(calleePath, current.name)) {
      return [imported, ...parts].join('.');
    }
  }
  return null;
}

function isImportBinding(nodePath, name) {
  const binding = nodePath.scope.getBinding(name);
  return binding != null && binding.kind === 'module';
}

// --- Calls ---------------------------------------------------------------------------

function transformCall(callPath, context, propsPass) {
  const name = apiName(callPath.get('callee'), context);
  if (name == null) {
    return;
  }
  if (propsPass !== (name === 'props' || name === 'attrs')) {
    return;
  }
  switch (name) {
    case 'create':
      transformCreate(callPath, context);
      return;
    case 'props':
    case 'attrs':
      transformProps(callPath, context);
      return;
    case 'defineVars':
      transformDefineVars(callPath, context);
      return;
    case 'defineConsts': {
      const value = evaluate(callPath.get('arguments.0'), context);
      replaceWithRuntimeCall(callPath, context, '__defineConstsAt', [
        context.t.stringLiteral(definitionScope(callPath, context)),
        value !== NOT_CONFIDENT
          ? context.t.valueToNode(value)
          : callPath.node.arguments[0],
      ]);
      return;
    }
    case 'defineMarker':
      replaceWithRuntimeCall(callPath, context, '__marker', [
        context.t.stringLiteral(
          markerId(context.filename, exportNameOf(callPath)),
        ),
      ]);
      return;
    case 'keyframes':
    case 'when.ancestor':
    case 'when.descendant':
    case 'when.siblingBefore':
    case 'when.siblingAfter':
    case 'when.anySibling':
    case 'firstThatWorks': {
      const value = evaluate(callPath, context);
      if (value !== NOT_CONFIDENT) {
        callPath.replaceWith(context.t.valueToNode(value));
      }
      return;
    }
  }
}

function replaceWithRuntimeCall(callPath, context, helper, args) {
  context.usedRuntime = true;
  callPath.replaceWith(
    context.t.callExpression(
      context.t.memberExpression(
        context.t.identifier(context.runtime),
        context.t.identifier(helper),
      ),
      args,
    ),
  );
}

function runtimeMember(context, helper) {
  context.usedRuntime = true;
  return context.t.memberExpression(
    context.t.identifier(context.runtime),
    context.t.identifier(helper),
  );
}

function location(nodePath) {
  const start = nodePath.node.loc?.start;
  return start != null ? `:${start.line}:${start.column + 1}` : '';
}

/**
 * `create({name: {...}})`: each namespace the evaluator can read is compiled
 * here; the others stay for the runtime to compile.
 */
function transformCreate(callPath, context) {
  const t = context.t;
  const argument = callPath.get('arguments.0');
  if (argument == null || !argument.isObjectExpression()) {
    return;
  }
  const properties = [];
  const compiled = new Map();
  let anyCompiled = false;
  context.creates += 1;
  const createIndex = context.creates;
  for (const property of argument.get('properties')) {
    if (!property.isObjectProperty() || property.node.computed) {
      return;
    }
    const key = property.node.key;
    const name = key.type === 'Identifier' ? key.name : key.value;
    if (typeof name !== 'string') {
      return;
    }
    const valuePath = property.get('value');
    if (
      valuePath.isArrowFunctionExpression() ||
      valuePath.isFunctionExpression()
    ) {
      const template = dynamicTemplate(
        valuePath,
        context,
        `${createIndex}.${name}`,
      );
      if (template != null) {
        // A template the module registers, whose dynamic values custom
        // properties carry: the function computes only the values
        properties.push(
          t.objectProperty(
            t.stringLiteral(name),
            t.callExpression(runtimeMember(context, '__dynamicStyle'), [
              t.numericLiteral(template.id),
              template.values,
              // The style itself, for the resolver in JavaScript where the
              // native registry is absent (Jest); not in production builds
              t.conditionalExpression(
                t.identifier('__DEV__'),
                t.cloneNode(valuePath.node),
                t.nullLiteral(),
              ),
            ]),
          ),
        );
        continue;
      }
      // A dynamic style compiles when it is called with its values; the
      // function goes as written, so its free names keep their bindings
      properties.push(
        t.objectProperty(
          t.stringLiteral(name),
          t.callExpression(runtimeMember(context, '__dynamic'), [
            valuePath.node,
          ]),
        ),
      );
      continue;
    }
    const value = evaluate(valuePath, context);
    if (value === NOT_CONFIDENT || value == null || typeof value !== 'object') {
      properties.push(
        t.objectProperty(
          t.stringLiteral(name),
          t.memberExpression(
            t.callExpression(runtimeMember(context, 'create'), [
              t.objectExpression([
                t.objectProperty(t.stringLiteral(name), valuePath.node),
              ]),
            ]),
            t.stringLiteral(name),
            true,
          ),
        ),
      );
      continue;
    }
    const where = location(property);
    const namespace = compile.compileNamespace(value, {
      report: message => context.warnings.push(`${where}: ${name}.${message}`),
      supportsDeclaration: (prop, declared) =>
        supportsDeclaration(prop, declared),
    });
    anyCompiled = true;
    if (hidesImportedValue(value, null, context.importedNames)) {
      // An imported constant inlines into a shorthand, which only its value
      // lowers right: the raw style goes along for the runtime to compile
      // again once it knows the value, and no props() merges it here
      const args = [
        t.valueToNode(namespace.keys),
        t.valueToNode(compact(namespace.entries)),
        t.valueToNode(value),
      ];
      properties.push(
        t.objectProperty(
          t.stringLiteral(name),
          t.callExpression(runtimeMember(context, '__namespace'), args),
        ),
      );
      continue;
    }
    // Registered with the module's table, and known by an ID of its place and
    // its content: an edit, as Fast Refresh applies it, makes new handles
    const entries = compact(namespace.entries);
    namespace.id = hash52(
      `ns:${fileKey(context.filename)}#${createIndex}.${name}:${JSON.stringify([namespace.keys, entries])}`,
    );
    context.table.push([namespace.id, namespace.keys, entries]);
    compiled.set(name, namespace);
    properties.push(
      t.objectProperty(
        t.stringLiteral(name),
        t.callExpression(runtimeMember(context, '__ns'), [
          t.numericLiteral(namespace.id),
        ]),
      ),
    );
  }
  void anyCompiled;
  const declarator = callPath.parentPath;
  if (
    declarator.isVariableDeclarator() &&
    declarator.node.id.type === 'Identifier'
  ) {
    const binding = declarator.scope.getBinding(declarator.node.id.name);
    if (binding != null && binding.constant) {
      context.namespaces.set(binding, compiled);
    }
  }
  callPath.replaceWith(t.objectExpression(properties));
}

// The ID in a template's slot names until the template's content gives one
const SLOT = 'SLOT';

/**
 * A dynamic style `(a, b) => ({prop: expression, ...})` as a template: each
 * value the evaluator cannot read becomes `var(--d<id>_<slot>)`, declared on
 * the element with the value the call computes, as StyleX does on the web.
 * Returns {id, slots, values} with `values` the function of the same
 * parameters that returns the slots' values, or null when the style is not
 * a template: a body with statements, a spread or computed key, or a slot in
 * a property a reference cannot stand for (a multi-value shorthand).
 */
function dynamicTemplate(functionPath, context, name) {
  const t = context.t;
  let body = functionPath.get('body');
  if (body.isBlockStatement()) {
    const statements = body.get('body');
    if (statements.length !== 1 || !statements[0].isReturnStatement()) {
      return null;
    }
    body = statements[0].get('argument');
  }
  if (body == null || !body.isObjectExpression()) {
    return null;
  }
  const slots = [];
  const build = (objectPath, property) => {
    const result = {};
    for (const entry of objectPath.get('properties')) {
      if (!entry.isObjectProperty() || entry.node.computed) {
        return null;
      }
      const key = entry.node.key;
      const keyName = key.type === 'Identifier' ? key.name : key.value;
      if (typeof keyName !== 'string') {
        return null;
      }
      // The decoded key, which the source may spell with escapes
      authored.push(keyName);
      const valuePath = entry.get('value');
      if (valuePath.isObjectExpression()) {
        // A pseudo-element's object holds properties; a property's, and a
        // condition's within it, hold the property's conditional values
        const inner = build(
          valuePath,
          keyName.startsWith('::') ? null : (property ?? keyName),
        );
        if (inner == null) {
          return null;
        }
        result[keyName] = inner;
        continue;
      }
      const value = evaluate(valuePath, context);
      if (value !== NOT_CONFIDENT) {
        result[keyName] = value;
        // `undefined` serializes to nothing
        const text = JSON.stringify(value);
        if (typeof text === 'string') {
          authored.push(text);
        }
        continue;
      }
      const target = property ?? keyName;
      if (!compile.takesReference(target)) {
        return null;
      }
      // Named for the template's ID once its content gives one
      result[keyName] = `var(--d${placeholder}_${slots.length})`;
      slots.push(t.cloneNode(valuePath.node));
    }
    return result;
  };
  // A placeholder for the slots' ID that nothing authored spells: not the
  // style's source, which holds its keys and conditions, nor a value it reads
  // from elsewhere. Only the generated slot names then take the ID.
  const source = functionPath.toString();
  let placeholder = SLOT;
  let authored = [source];
  let raw = build(body, null);
  while (
    raw != null &&
    authored.some(text => text.includes(`--d${placeholder}_`))
  ) {
    placeholder += 'X';
    authored = [source];
    slots.length = 0;
    raw = build(body, null);
  }
  if (raw == null || slots.length === 0) {
    return null;
  }
  const warnings = [];
  const namespace = compile.compileNamespace(raw, {
    report: message => warnings.push(message),
    supportsDeclaration,
  });
  if (warnings.length > 0) {
    return null;
  }
  // An ID of the template's place and lowered content, as a namespace's is,
  // and the slot names it gives
  const content = JSON.stringify([namespace.keys, compact(namespace.entries)]);
  const id = hash52(`dyn:${fileKey(context.filename)}#${name}:${content}`);
  const [keys, entries] = JSON.parse(
    content.replaceAll(`--d${placeholder}_`, `--d${id}_`),
  );
  // A fourth field: how many values the template's slots take
  context.table.push([id, keys, entries, slots.length]);
  const values = t.arrowFunctionExpression(
    functionPath.node.params.map(param => t.cloneNode(param)),
    t.arrayExpression(slots),
  );
  return {id, slots: slots.length, values};
}

// The compiled entries without their empty fields, which the runtime reads as
// absent anyway
function compact(value) {
  if (Array.isArray(value)) {
    return value.map(compact);
  }
  if (value == null || typeof value !== 'object') {
    return value;
  }
  const result = {};
  for (const key of Object.keys(value)) {
    if (value[key] != null) {
      result[key] = compact(value[key]);
    }
  }
  return result;
}

function supportsDeclaration(property, value) {
  const probe = [];
  compile.compileNamespace(
    {[property]: value},
    {report: message => probe.push(message), supportsDeclaration},
  );
  return probe.length === 0;
}

/**
 * `props(styles.a, cond && styles.b)` over namespaces compiled in this file:
 * every combination of the conditional arguments is merged here, and the call
 * becomes a choice among them.
 */
function transformProps(callPath, context) {
  const t = context.t;
  const choices = [];
  const fixed = [];
  const args = callPath.get('arguments');
  const parts = [];
  for (const arg of args) {
    const part = staticArgument(arg, context);
    if (part == null) {
      return;
    }
    parts.push(part);
    if (part.test != null) {
      choices.push(part);
    } else {
      fixed.push(part);
    }
  }
  if (choices.length > 3) {
    return;
  }
  const results = [];
  const handles = [];
  let handlesOnly = true;
  const hoistedBefore = context.hoisted.length;
  for (let mask = 0; mask < 1 << choices.length; mask++) {
    const list = [];
    for (const part of parts) {
      const index = choices.indexOf(part);
      const pick =
        index < 0
          ? part.whenTrue
          : (mask >> index) & 1
            ? part.whenTrue
            : part.whenFalse;
      if (pick != null) {
        list.push(pick);
      }
    }
    const ids = list.map(namespace => namespace.id);
    // The combination's handle, as the native registry hashes it
    const handle = ids.length > 0 ? hash52(`c:${ids.join(',')}`) : 0;
    const callArgs = [t.numericLiteral(handle), t.valueToNode(ids)];
    if (ids.length > 0) {
      if (!context.combinationHandles.has(handle)) {
        context.combinationHandles.add(handle);
        context.combinations.push([handle, ids]);
      }
      const extras = staticExtras(handle, compile.mergeEntries(list, null));
      if (extras != null) {
        callArgs.push(t.valueToNode(extras));
        handlesOnly = false;
      }
    }
    if (ids.length === 0) {
      // An empty branch spreads nothing, leaving an earlier spread's handle;
      // an attribute would set it to undefined
      handlesOnly = false;
    }
    handles.push(t.numericLiteral(handle));
    const id = callPath.scope.generateUidIdentifier('stylexProps');
    context.hoisted.push([
      id,
      t.callExpression(runtimeMember(context, '__static'), callArgs),
    ]);
    results.push(id);
  }
  // A choice tree over the conditions, each evaluated once per branch taken
  const build = (index, mask) => {
    if (index === choices.length) {
      return t.cloneNode(results[mask]);
    }
    return t.conditionalExpression(
      t.cloneNode(choices[index].test),
      build(index + 1, mask | (1 << index)),
      build(index + 1, mask),
    );
  };
  void fixed;
  // Spread into a host element in a Metro bundle, a result that is only a
  // handle in every branch is the element's `nativeStyle` attribute itself: no
  // object to spread on each render
  const spread = callPath.parentPath;
  if (context.metro && handlesOnly && spread.isJSXSpreadAttribute()) {
    const choose = (index, mask) =>
      index === choices.length
        ? t.cloneNode(handles[mask])
        : t.conditionalExpression(
            t.cloneNode(choices[index].test),
            choose(index + 1, mask | (1 << index)),
            choose(index + 1, mask),
          );
    spread.replaceWith(
      t.jsxAttribute(
        t.jsxIdentifier('nativeStyle'),
        t.jsxExpressionContainer(choose(0, 0)),
      ),
    );
    // The attribute needs none of the results this call hoisted
    context.hoisted.length = hoistedBefore;
    return;
  }
  callPath.replaceWith(build(0, 0));
}

// What an element needs from a static combination besides its handle: its
// pseudo-element boxes, under the handles the native registry gives them, and
// whether its styles answer a press (NativeStyleRegistry.cpp)
function staticExtras(handle, merged) {
  const extras = {};
  for (const [key, which] of [
    ['$$before', 'before'],
    ['$$after', 'after'],
  ]) {
    if (merged[key] != null) {
      extras[key] = {
        nativeStyle: hash52(`p:${handle},${which}`),
        $$content: merged[key].$$content ?? null,
      };
    }
  }
  if (merged.nativeStyle?.v?.some(([condition]) => (condition[0] & 3) !== 0)) {
    extras.$$press = true;
  }
  return Object.keys(extras).length > 0 ? extras : null;
}

// An argument of `props()` as {whenTrue, whenFalse, test}: a compiled
// namespace or nothing, chosen by `test` when it is conditional
function staticArgument(argPath, context) {
  const node = argPath.node;
  if (
    node.type === 'NullLiteral' ||
    (node.type === 'BooleanLiteral' && node.value === false) ||
    (node.type === 'Identifier' && node.name === 'undefined')
  ) {
    return {whenTrue: null, whenFalse: null, test: null};
  }
  if (node.type === 'LogicalExpression' && node.operator === '&&') {
    const namespace = namespaceOf(argPath.get('right'), context);
    if (namespace == null || !isPureTest(node.left)) {
      return null;
    }
    return {whenTrue: namespace, whenFalse: null, test: node.left};
  }
  if (node.type === 'ConditionalExpression') {
    const consequent = staticArgument(argPath.get('consequent'), context);
    const alternate = staticArgument(argPath.get('alternate'), context);
    if (
      consequent == null ||
      alternate == null ||
      consequent.test != null ||
      alternate.test != null ||
      !isPureTest(node.test)
    ) {
      return null;
    }
    return {
      whenTrue: consequent.whenTrue,
      whenFalse: alternate.whenTrue,
      test: node.test,
    };
  }
  const namespace = namespaceOf(argPath, context);
  return namespace == null
    ? null
    : {whenTrue: namespace, whenFalse: null, test: null};
}

function isPureTest(node) {
  switch (node.type) {
    case 'Identifier':
    case 'BooleanLiteral':
    case 'NumericLiteral':
    case 'StringLiteral':
      return true;
    case 'MemberExpression':
      return !node.computed && isPureTest(node.object);
    case 'UnaryExpression':
      return node.operator === '!' && isPureTest(node.argument);
    case 'BinaryExpression':
      return (
        [
          '===',
          '!==',
          '==',
          '!=',
          '<',
          '>',
          '<=',
          '>=',
          '+',
          '-',
          '*',
          '/',
          '%',
        ].includes(node.operator) &&
        isPureTest(node.left) &&
        isPureTest(node.right)
      );
    default:
      return false;
  }
}

function namespaceOf(argPath, context) {
  const node = argPath.node;
  if (
    node.type !== 'MemberExpression' ||
    node.object.type !== 'Identifier' ||
    (node.computed && node.property.type !== 'StringLiteral')
  ) {
    return null;
  }
  const binding = argPath.scope.getBinding(node.object.name);
  const compiled = binding != null ? context.namespaces.get(binding) : null;
  if (compiled == null) {
    return null;
  }
  const name = node.computed ? node.property.value : node.property.name;
  return compiled.get(name) ?? null;
}

/**
 * `defineVars({...})`: references named by key (`--x` keys) or by a hash of
 * the file, export and key, and the defaults the runtime registers.
 */
function transformDefineVars(callPath, context) {
  const t = context.t;
  const value = evaluate(callPath.get('arguments.0'), context);
  if (value === NOT_CONFIDENT || value == null || typeof value !== 'object') {
    // Named at runtime, by the names an importing file computes
    replaceWithRuntimeCall(callPath, context, '__defineVarsAt', [
      t.stringLiteral(definitionScope(callPath, context)),
      callPath.node.arguments[0],
    ]);
    return;
  }
  const exportName = exportNameOf(callPath);
  const references = {};
  const compiledDefaults = {};
  const rawDefaults = {};
  const where = location(callPath);
  for (const key of Object.keys(value)) {
    const name = varName(context.filename, exportName, key);
    references[key] = `var(${name})`;
    rawDefaults[name] = value[key];
    const compiled = compile.compileNamespace(
      {[name]: value[key]},
      {
        report: message =>
          context.warnings.push(`${where}: defineVars: ${message}`),
        supportsDeclaration,
      },
    );
    compiledDefaults[name] = compiled.entries[name]?.tk ?? null;
  }
  replaceWithRuntimeCall(callPath, context, '__defineVars', [
    t.valueToNode(references),
    t.valueToNode(compiledDefaults),
    t.valueToNode(rawDefaults),
  ]);
}

function exportNameOf(callPath) {
  const declarator = callPath.parentPath;
  if (
    declarator.isVariableDeclarator() &&
    declarator.node.id.type === 'Identifier'
  ) {
    return declarator.node.id.name;
  }
  return 'default';
}

// --- Names ---------------------------------------------------------------------------

function varName(filename, exportName, key) {
  return compile.customPropertyName(`${fileKey(filename)}#${exportName}`, key);
}

function definitionScope(callPath, context) {
  return `${fileKey(context.filename)}#${exportNameOf(callPath)}`;
}

function markerId(filename, exportName) {
  return `m${hash(`${fileKey(filename)}#${exportName}`)}`;
}

// FNV-1a, 64 bits, cut to the 52 bits a JavaScript number holds exactly: the
// IDs and handles of the native registry (NativeStyleRegistry::hash)
function hash52(text) {
  let value = 0xcbf29ce484222325n;
  for (let i = 0; i < text.length; i++) {
    value ^= BigInt(text.charCodeAt(i) & 0xff);
    value = (value * 0x100000001b3n) & 0xffffffffffffffffn;
  }
  return Number(value & 0xfffffffffffffn);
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

const packageRoots = new Map();

// The file's path within its package, so names do not depend on where the
// project sits on disk
function fileKey(filename) {
  let directory = path.dirname(filename);
  const visited = [];
  let root = null;
  while (true) {
    if (packageRoots.has(directory)) {
      root = packageRoots.get(directory);
      break;
    }
    visited.push(directory);
    const manifest = path.join(directory, 'package.json');
    if (fs.existsSync(manifest)) {
      let name = path.basename(directory);
      try {
        name = JSON.parse(fs.readFileSync(manifest, 'utf8')).name ?? name;
      } catch (e) {}
      root = {directory, name};
      break;
    }
    const parent = path.dirname(directory);
    if (parent === directory) {
      root = {directory, name: ''};
      break;
    }
    directory = parent;
  }
  for (const entry of visited) {
    packageRoots.set(entry, root);
  }
  const relative = path
    .relative(root.directory, filename)
    .split(path.sep)
    .join('/');
  // Platform files share the names of the file they stand in for, as Metro
  // resolves an import of `tokens.stylex` to `tokens.stylex.ios.js`
  return `${root.name}:${relative
    .replace(/\.(?:[cm]?[jt]sx?)$/, '')
    .replace(/\.(?:ios|android|native|web|windows|macos)$/, '')}`;
}

// --- Evaluation ----------------------------------------------------------------------

/**
 * Evaluates an expression to a constant, or NOT_CONFIDENT. Follows `const`
 * bindings in the file and, for imports from `.stylex` files, computes
 * variable references and marker ids from the export and key.
 */
function evaluate(nodePath, context, seen = new Set()) {
  const node = nodePath.node;
  if (node == null) {
    return NOT_CONFIDENT;
  }
  switch (node.type) {
    case 'StringLiteral':
    case 'NumericLiteral':
    case 'BooleanLiteral':
      return node.value;
    case 'NullLiteral':
      return null;
    case 'TemplateLiteral': {
      let result = '';
      const expressions = nodePath.get('expressions');
      for (let i = 0; i < node.quasis.length; i++) {
        result += node.quasis[i].value.cooked;
        if (i < expressions.length) {
          const value = evaluate(expressions[i], context, seen);
          if (
            value === NOT_CONFIDENT ||
            (typeof value === 'object' && value != null)
          ) {
            return NOT_CONFIDENT;
          }
          result += String(value);
        }
      }
      return result;
    }
    case 'UnaryExpression': {
      const argument = evaluate(nodePath.get('argument'), context, seen);
      if (argument === NOT_CONFIDENT) {
        return NOT_CONFIDENT;
      }
      switch (node.operator) {
        case '-':
          return -argument;
        case '+':
          return +argument;
        case '!':
          return !argument;
      }
      return NOT_CONFIDENT;
    }
    case 'BinaryExpression': {
      const left = evaluate(nodePath.get('left'), context, seen);
      const right = evaluate(nodePath.get('right'), context, seen);
      if (left === NOT_CONFIDENT || right === NOT_CONFIDENT) {
        return NOT_CONFIDENT;
      }
      switch (node.operator) {
        case '+':
          return left + right;
        case '-':
          return left - right;
        case '*':
          return left * right;
        case '/':
          return left / right;
      }
      return NOT_CONFIDENT;
    }
    case 'TSAsExpression':
    case 'TSSatisfiesExpression':
    case 'TSNonNullExpression':
    case 'TypeCastExpression':
    case 'AsExpression':
    case 'AsConstExpression':
    case 'ParenthesizedExpression':
      return evaluate(nodePath.get('expression'), context, seen);
    case 'ObjectExpression': {
      const result = {};
      for (const property of nodePath.get('properties')) {
        if (property.isSpreadElement()) {
          const spread = evaluate(property.get('argument'), context, seen);
          if (
            spread === NOT_CONFIDENT ||
            spread == null ||
            typeof spread !== 'object'
          ) {
            return NOT_CONFIDENT;
          }
          Object.assign(result, spread);
          continue;
        }
        if (!property.isObjectProperty()) {
          return NOT_CONFIDENT;
        }
        let key;
        if (property.node.computed) {
          key = evaluate(property.get('key'), context, seen);
          // A reference is no key: a constant used as a condition (an
          // imported media query) is left to the runtime, which has its value
          if (
            key === NOT_CONFIDENT ||
            (typeof key === 'string' && key.startsWith('var('))
          ) {
            return NOT_CONFIDENT;
          }
        } else {
          key =
            property.node.key.type === 'Identifier'
              ? property.node.key.name
              : property.node.key.value;
        }
        const value = evaluate(property.get('value'), context, seen);
        if (value === NOT_CONFIDENT) {
          return NOT_CONFIDENT;
        }
        result[String(key)] = value;
      }
      return result;
    }
    case 'ArrayExpression': {
      const result = [];
      for (const element of nodePath.get('elements')) {
        const value = evaluate(element, context, seen);
        if (value === NOT_CONFIDENT) {
          return NOT_CONFIDENT;
        }
        result.push(value);
      }
      return result;
    }
    case 'Identifier':
      return evaluateIdentifier(nodePath, context, seen);
    case 'MemberExpression': {
      const imported = importedMember(nodePath, context);
      if (imported !== undefined) {
        return imported;
      }
      if (
        node.object.type === 'Identifier' &&
        !node.computed &&
        context.imports.namespaces.has(node.object.name) &&
        node.property.name === 'env'
      ) {
        return context.env;
      }
      const object = evaluate(nodePath.get('object'), context, seen);
      if (
        object === NOT_CONFIDENT ||
        object == null ||
        typeof object !== 'object'
      ) {
        return NOT_CONFIDENT;
      }
      const key = node.computed
        ? evaluate(nodePath.get('property'), context, seen)
        : node.property.name;
      if (key === NOT_CONFIDENT || !(key in object)) {
        return NOT_CONFIDENT;
      }
      return object[key];
    }
    case 'CallExpression':
      return evaluateCall(nodePath, context, seen);
    default:
      return NOT_CONFIDENT;
  }
}

function evaluateIdentifier(nodePath, context, seen) {
  const name = nodePath.node.name;
  if (name === 'undefined') {
    return undefined;
  }
  const binding = nodePath.scope.getBinding(name);
  if (binding == null || seen.has(binding)) {
    return NOT_CONFIDENT;
  }
  if (binding.kind === 'module') {
    return NOT_CONFIDENT;
  }
  if (
    !binding.constant ||
    !binding.path.isVariableDeclarator() ||
    binding.path.node.init == null
  ) {
    return NOT_CONFIDENT;
  }
  const init = binding.path.get('init');
  if (
    (init.isObjectExpression() || init.isArrayExpression()) &&
    !onlyRead(binding)
  ) {
    return NOT_CONFIDENT;
  }
  seen.add(binding);
  const value = evaluate(binding.path.get('init'), context, seen);
  seen.delete(binding);
  return value;
}

/*
 * Whether an object or array a `const` holds is only read: every reference
 * reads a member, without writing it, calling a method on it or passing it
 * on, or spreads the object into another. Otherwise the value it has where a
 * style reads it may differ from its initializer.
 */
function onlyRead(binding) {
  for (const reference of binding.referencePaths) {
    let outer = reference;
    while (
      outer.parentPath.isMemberExpression() &&
      outer.parentPath.node.object === outer.node
    ) {
      outer = outer.parentPath;
    }
    const parent = outer.parentPath;
    if (outer === reference) {
      // A spread copies the object's own values; a nested object would
      // escape through the copy
      if (
        parent.isSpreadElement() &&
        parent.parentPath.isObjectExpression() &&
        binding.path.get('init').isObjectExpression() &&
        binding.path.node.init.properties.every(
          property =>
            property.type === 'ObjectProperty' &&
            property.value.type !== 'ObjectExpression' &&
            property.value.type !== 'ArrayExpression' &&
            property.value.type !== 'Identifier' &&
            property.value.type !== 'MemberExpression' &&
            property.value.type !== 'CallExpression',
        )
      ) {
        continue;
      }
      return false;
    }
    if (
      (parent.isAssignmentExpression() || parent.isForXStatement()) &&
      parent.node.left === outer.node
    ) {
      return false;
    }
    if (
      parent.isUpdateExpression() ||
      parent.isUnaryExpression({operator: 'delete'}) ||
      parent.isVariableDeclarator() ||
      parent.isAssignmentExpression() ||
      parent.isReturnStatement() ||
      ((parent.isCallExpression() || parent.isNewExpression()) &&
        (parent.node.callee === outer.node || !isStyleXCall(parent)))
    ) {
      return false;
    }
  }
  return true;
}

// Whether a call is to `@stylexjs/stylex`, which reads its arguments only
function isStyleXCall(callPath) {
  let callee = callPath.get('callee');
  while (callee.isMemberExpression()) {
    callee = callee.get('object');
  }
  if (!callee.isIdentifier()) {
    return false;
  }
  const binding = callee.scope.getBinding(callee.node.name);
  return (
    binding?.kind === 'module' &&
    SOURCES.has(binding.path.parentPath?.node.source?.value)
  );
}

function evaluateCall(callPath, context, seen) {
  // A definition this plugin already compiled
  const callee = callPath.node.callee;
  if (
    callee.type === 'MemberExpression' &&
    callee.object.type === 'Identifier' &&
    callee.object.name === context.runtime &&
    !callee.computed
  ) {
    const first = callPath.get('arguments.0');
    if (callee.property.name === '__marker' && first.isStringLiteral()) {
      return {$$markerId: first.node.value};
    }
    if (callee.property.name === '__defineVars') {
      return evaluate(first, context, seen);
    }
    if (callee.property.name === '__defineConstsAt') {
      return evaluate(callPath.get('arguments.1'), context, seen);
    }
    return NOT_CONFIDENT;
  }
  const name = apiName(callPath.get('callee'), context);
  if (name == null) {
    return NOT_CONFIDENT;
  }
  const isWhen = name.startsWith('when.');
  const args = callPath
    .get('arguments')
    .map((arg, i) =>
      isWhen && i === 1
        ? evaluateMarker(arg, context, seen)
        : evaluate(arg, context, seen),
    );
  if (args.some(arg => arg === NOT_CONFIDENT)) {
    return NOT_CONFIDENT;
  }
  const where = location(callPath);
  switch (name) {
    case 'keyframes':
      return compile.compileKeyframes(
        args[0] ?? {},
        {
          report: message =>
            context.warnings.push(`${where}: keyframes: ${message}`),
          supportsDeclaration,
        },
        null,
      );
    case 'firstThatWorks':
      return args;
    case 'defineConsts':
    case 'unstable_conditional':
      return args[0];
    case 'defaultMarker':
      return {$$markerId: 'default'};
    case 'defineMarker':
      return {$$markerId: markerId(context.filename, exportNameOf(callPath))};
    case 'when.ancestor':
    case 'when.descendant':
    case 'when.siblingBefore':
    case 'when.siblingAfter':
    case 'when.anySibling': {
      const [pseudo, marker] = args;
      const id = marker?.$$markerId ?? 'default';
      return encodeWhenKey(name.slice('when.'.length), id, pseudo);
    }
  }
  if (name.startsWith('types.')) {
    return args[0];
  }
  return NOT_CONFIDENT;
}

/**
 * Whether a raw style uses a reference to an imported definition as a value
 * of a property that does not take a reference as it would the value: a
 * constant there must be inlined, and only the runtime has its value.
 */
function hidesImportedValue(value, property, importedNames) {
  if (typeof value === 'string') {
    if (property == null || compile.takesReference(property)) {
      return false;
    }
    for (const name of importedNames) {
      if (value.includes(`var(${name})`)) {
        return true;
      }
    }
    return false;
  }
  if (value == null || typeof value !== 'object') {
    return false;
  }
  if (Array.isArray(value)) {
    return value.some(item =>
      hidesImportedValue(item, property, importedNames),
    );
  }
  for (const key of Object.keys(value)) {
    // A condition keeps the property; a pseudo-element or a property key
    // names a new one
    const isCondition =
      key === 'default' || key.startsWith(':') || key.startsWith('@');
    const next = isCondition && !key.startsWith('::') ? property : key;
    if (hidesImportedValue(value[key], next, importedNames)) {
      return true;
    }
  }
  return false;
}

/**
 * The marker `when.*` names: a marker this file defines, or one imported from
 * a `.stylex` file, whose id the import alone gives.
 */
function evaluateMarker(markerPath, context, seen) {
  if (markerPath.isIdentifier()) {
    const imported = importedBinding(
      markerPath,
      markerPath.node.name,
      context.filename,
    );
    if (imported !== undefined) {
      return imported === NOT_CONFIDENT
        ? NOT_CONFIDENT
        : {$$markerId: markerId(imported.file, imported.exportName)};
    }
  }
  return evaluate(markerPath, context, seen);
}

/**
 * `colors.accent` where `colors` is imported from a `.stylex` file: the
 * reference to the custom property `defineVars` or `defineConsts` declares
 * there. Undefined when the member is not such an import.
 */
function importedMember(memberPath, context) {
  const node = memberPath.node;
  if (node.object.type !== 'Identifier') {
    return undefined;
  }
  const imported = importedBinding(
    memberPath,
    node.object.name,
    context.filename,
  );
  if (imported === undefined || imported === NOT_CONFIDENT) {
    return imported;
  }
  const key = node.computed
    ? memberPath.get('property').isStringLiteral()
      ? node.property.value
      : NOT_CONFIDENT
    : node.property.name;
  if (key === NOT_CONFIDENT) {
    return NOT_CONFIDENT;
  }
  const name = varName(imported.file, imported.exportName, key);
  context.importedNames.add(name);
  return `var(${name})`;
}

/**
 * The file and export a name imported from a `.stylex` file refers to,
 * NOT_CONFIDENT for an import of it the names cannot follow, or undefined
 * when the name is not imported from one.
 */
function importedBinding(nodePath, name, filename) {
  const binding = nodePath.scope.getBinding(name);
  if (binding == null || binding.kind !== 'module') {
    return undefined;
  }
  const declaration = binding.path.parentPath;
  if (declaration == null || !declaration.isImportDeclaration()) {
    return undefined;
  }
  const source = declaration.node.source.value;
  if (!STYLEX_FILE.test(source)) {
    return undefined;
  }
  const specifier = binding.path.node;
  if (specifier.type !== 'ImportSpecifier') {
    return NOT_CONFIDENT;
  }
  const file = resolveImport(filename, source);
  if (file == null) {
    return NOT_CONFIDENT;
  }
  return {
    file,
    exportName:
      specifier.imported.type === 'Identifier'
        ? specifier.imported.name
        : specifier.imported.value,
  };
}

/**
 * The path a `.stylex` import names, for its name: a relative import as
 * written, which needs no file system, and a package import as Node resolves
 * it. Extensions and platform suffixes do not change names.
 */
function resolveImport(filename, source) {
  if (source.startsWith('.')) {
    return path.resolve(path.dirname(filename), source);
  }
  try {
    return require.resolve(source, {paths: [path.dirname(filename)]});
  } catch (e) {
    return null;
  }
}

module.exports.varName = varName;
module.exports.markerId = markerId;
