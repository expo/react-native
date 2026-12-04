/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @fantom_flags enableStringChildren:true enableYogaDisplayBlock:true enableNativeCSSParsing:true
 * @noflow
 * @format
 */

/**
 * Renders the StyleX conformance corpus (conformance/cases.js) on React
 * Native and holds it against Chrome's rendering (expected-chrome.json) with
 * conformance/compare.js: the test fails on any difference, and on a
 * case, scenario or element only one side has. It also prints what it
 * measured as `STYLEX_CONFORMANCE <json>` lines, which
 * conformance/compare.mjs reads to write the checks out.
 *
 * Each scenario's environment comes from conformance/environment.js,
 * as the oracle's does.
 */

import '@react-native/fantom/src/setUpDefaultReactNativeEnvironment';
import '@react-native/expo-intrinsics-poc';

import {cases, setJSX} from '../../conformance/cases';
import {compare, describeFailure, summarize} from '../../conformance/compare';
import {environmentOf} from '../../conformance/environment';
import expected from '../../conformance/expected-chrome.json';
import * as stylex from '../../src';
import * as Fantom from '@react-native/fantom';
import * as React from 'react';
import {View} from 'react-native';

const PROPS = [
  'nativeID',
  'backgroundColor',
  'opacity',
  'borderTopColor',
  'borderColor',
  'borderTopLeftRadius',
  'borderTopRightRadius',
  'borderBottomLeftRadius',
  'borderBottomRightRadius',
  'borderRadius',
  'transform',
];

const mouse = {pointerId: 1, pointerType: 'mouse'};

// The corpus's elements through the StyleX JSX runtime, which renders
// pseudo-element boxes
const runtime = stylex.createJSXRuntime();
setJSX((type, config, ...children) => {
  const {key, ...props} = config ?? {};
  if (children.length === 1) {
    props.children = children[0];
  } else if (children.length > 1) {
    props.children = children;
  }
  return (children.length > 1 ? runtime.jsxs : runtime.jsx)(type, props, key);
});

// The props of each element with a `nativeID`, and every ID in tree order,
// repeats included
function propsById(json, out, ids) {
  if (json == null || typeof json !== 'object') {
    return out;
  }
  if (Array.isArray(json)) {
    json.forEach(child => propsById(child, out, ids));
    return out;
  }
  const props = json.props ?? {};
  if (props.nativeID != null) {
    out[props.nativeID] = props;
    ids.push(props.nativeID);
  }
  propsById(json.children, out, ids);
  return out;
}

test('conformance corpus', () => {
  const corpus = cases.map(testCase => ({
    name: testCase.name,
    scenarios: testCase.scenarios.map(scenario => scenario.name),
  }));
  console.log('STYLEX_CONFORMANCE ' + JSON.stringify({corpus}));
  const actual = {};
  for (const testCase of cases) {
    actual[testCase.name] = {};
    for (const scenario of testCase.scenarios) {
      const ids = Object.keys(
        expected.cases[testCase.name]?.[scenario.name] ?? {},
      );
      const environment = environmentOf(scenario);
      stylex.unstable_setEnvironment({
        colorScheme: environment.colorScheme,
        reducedMotion: environment.reducedMotion,
        contrast: environment.contrast,
        rtl: environment.direction === 'rtl',
        hover: 'hover',
        anyHover: 'hover',
        pointer: 'fine',
        anyPointer: 'fine',
      });
      const root = Fantom.createRoot({
        viewportWidth: environment.viewport.width,
        viewportHeight: environment.viewport.height,
        devicePixelRatio: 1,
      });
      let run;
      try {
        // The browser's `dir` on the case's container
        Fantom.runTask(() =>
          root.render(
            <View style={{direction: environment.direction}}>
              <testCase.Component />
            </View>,
          ),
        );
        const element = id => root.document.getElementById(id);
        if (scenario.hover != null) {
          Fantom.dispatchNativeEvent(
            element(scenario.hover),
            'pointerEnter',
            mouse,
          );
        }
        if (scenario.press != null) {
          Fantom.dispatchNativeEvent(
            element(scenario.press),
            'pointerEnter',
            mouse,
          );
          Fantom.dispatchNativeEvent(
            element(scenario.press),
            'pointerDown',
            mouse,
          );
        }
        if (scenario.focus != null) {
          // A focus that follows a press is not visible
          Fantom.dispatchNativeEvent(
            element(scenario.focus),
            'pointerDown',
            mouse,
          );
          Fantom.dispatchNativeEvent(
            element(scenario.focus),
            'pointerUp',
            mouse,
          );
          Fantom.dispatchNativeEvent(element(scenario.focus), 'focus', {});
        }
        if (scenario.focusVisible != null) {
          Fantom.dispatchNativeEvent(
            element(scenario.focusVisible),
            'focus',
            {},
          );
        }
        const rootRect = element('root').getBoundingClientRect();
        const renderedIds = [];
        const props = propsById(
          root.getRenderedOutput({props: PROPS}).toJSON(),
          {},
          renderedIds,
        );
        const measured = {};
        for (const id of ids) {
          const node = element(id);
          if (node == null) {
            measured[id] = null;
            continue;
          }
          const rect = node.getBoundingClientRect();
          measured[id] = {
            rect: {
              x: Math.round((rect.x - rootRect.x) * 100) / 100,
              y: Math.round((rect.y - rootRect.y) * 100) / 100,
              width: Math.round(rect.width * 100) / 100,
              height: Math.round(rect.height * 100) / 100,
            },
            props: props[id] ?? {},
          };
        }
        run = {measured, rendered: renderedIds};
      } catch (e) {
        run = {error: String(e)};
      } finally {
        if (scenario.press != null) {
          Fantom.dispatchNativeEvent(
            root.document.getElementById(scenario.press),
            'pointerUp',
            mouse,
          );
        }
        root.destroy();
      }
      actual[testCase.name][scenario.name] = run;
      console.log(
        'STYLEX_CONFORMANCE ' +
          JSON.stringify({
            case: testCase.name,
            scenario: scenario.name,
            ...run,
          }),
      );
    }
  }
  stylex.unstable_setEnvironment({
    colorScheme: 'light',
    reducedMotion: false,
    contrast: 'no-preference',
    rtl: false,
  });
  const results = compare(expected, actual, corpus);
  console.log(summarize(results));
  expect(results.filter(result => !result.pass).map(describeFailure)).toEqual(
    [],
  );
});
