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

/**
 * Holds React Native's rendering of the conformance corpus against Chrome's.
 *
 * `corpus` lists each case's name and scenario names as cases.js defines them;
 * `actual[case][scenario]` is what the React Native runner recorded: the
 * elements it measured, every `nativeID` it rendered, or an error. Every case
 * and scenario must be on both sides, with the same elements, so a corpus
 * change without a new oracle run fails. For each element Chrome measured, it
 * compares the box (to half a pixel: React Native lays out on the device-pixel
 * grid, which is 1 here), the background color (Chrome's own sRGB conversion,
 * to one step per 8-bit channel) and the opacity. Fantom's rendered output
 * carries no border colors or radii, so borders are checked through the boxes
 * they size.
 */

const RECT_TOLERANCE = 0.5;
const CHANNEL_TOLERANCE = 1;
const ALPHA_TOLERANCE = 0.006;

function compare(expected, actual, corpus) {
  const results = [];
  const check = (where, property, pass, chrome, reactNative) => {
    results.push({...where, property, pass, chrome, reactNative});
  };

  for (const {name, scenarios} of corpus) {
    for (const scenario of scenarios) {
      const where = {case: name, scenario, id: '*'};
      if (expected.cases[name]?.[scenario] == null) {
        check(
          where,
          'oracle',
          false,
          'missing: run web/oracle.mjs',
          'in the corpus',
        );
      }
      if (actual[name]?.[scenario] == null) {
        check(where, 'render', false, 'in the corpus', 'missing');
      }
    }
  }

  for (const [caseName, scenarios] of Object.entries(expected.cases)) {
    for (const [scenarioName, elements] of Object.entries(scenarios)) {
      const scenarioWhere = {case: caseName, scenario: scenarioName, id: '*'};
      const inCorpus = corpus.some(
        entry =>
          entry.name === caseName && entry.scenarios.includes(scenarioName),
      );
      if (!inCorpus) {
        check(scenarioWhere, 'oracle', false, 'measured', 'not in the corpus');
        continue;
      }
      if (Object.keys(elements).length === 0) {
        check(scenarioWhere, 'oracle', false, 'elements', 'none measured');
      }
      const run = actual[caseName]?.[scenarioName];
      if (run == null) {
        continue;
      }
      if (run.error != null) {
        check(scenarioWhere, 'render', false, 'rendered', run.error);
        continue;
      }
      const seen = new Set();
      for (const id of run.rendered ?? []) {
        if (seen.has(id)) {
          check(
            {...scenarioWhere, id},
            'render',
            false,
            'one element',
            'several',
          );
        }
        seen.add(id);
        if (!(id in elements)) {
          check(
            {...scenarioWhere, id},
            'render',
            false,
            'not measured',
            'rendered',
          );
        }
      }
      for (const [id, chrome] of Object.entries(elements)) {
        const where = {case: caseName, scenario: scenarioName, id};
        const native = run.measured?.[id];
        if (native == null) {
          check(where, 'render', false, 'present', 'missing');
          continue;
        }
        for (const key of ['x', 'y', 'width', 'height']) {
          const a = chrome.rect[key];
          const b = native.rect[key];
          check(where, key, Math.abs(a - b) <= RECT_TOLERANCE, a, b);
        }
        check(
          where,
          'background-color',
          sameColor(
            chrome.srgb['background-color'],
            parseRnColor(native.props.backgroundColor),
          ),
          chrome.srgb['background-color'],
          native.props.backgroundColor ?? 'transparent',
        );
        const opacity = Number(native.props.opacity ?? 1);
        check(
          where,
          'opacity',
          Math.abs(Number(chrome.style.opacity) - opacity) < 0.001,
          chrome.style.opacity,
          opacity,
        );
      }
    }
  }
  return results;
}

function describeFailure(result) {
  return (
    `${result.case} / ${result.scenario} / #${result.id} ${result.property}: ` +
    `Chrome ${JSON.stringify(result.chrome)}, React Native ${JSON.stringify(result.reactNative)}`
  );
}

function summarize(results) {
  const failed = results.filter(result => !result.pass);
  const elements = new Set(results.map(r => `${r.case}/${r.scenario}/${r.id}`));
  const failedElements = new Set(
    failed.map(r => `${r.case}/${r.scenario}/${r.id}`),
  );
  return (
    `${results.length - failed.length} of ${results.length} checks pass; ` +
    `${elements.size - failedElements.size} of ${elements.size} elements match in every check`
  );
}

function parseRnColor(value) {
  if (value == null) {
    return [0, 0, 0, 0];
  }
  const match = /^rgba\((\d+), (\d+), (\d+), ([\d.]+)\)$/.exec(String(value));
  return match == null
    ? null
    : [Number(match[1]), Number(match[2]), Number(match[3]), Number(match[4])];
}

function sameColor(a, b) {
  if (a == null || b == null) {
    return false;
  }
  // Fully transparent colors are all the same color
  if (a[3] === 0 && b[3] === 0) {
    return true;
  }
  return (
    Math.abs(a[0] - b[0]) <= CHANNEL_TOLERANCE &&
    Math.abs(a[1] - b[1]) <= CHANNEL_TOLERANCE &&
    Math.abs(a[2] - b[2]) <= CHANNEL_TOLERANCE &&
    Math.abs(a[3] - b[3]) <= ALPHA_TOLERANCE
  );
}

module.exports = {compare, describeFailure, summarize};
