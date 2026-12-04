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
 * Compares a Fantom log of the conformance runner against Chrome's results,
 * as StyleXConformance-itest.js itself does, and writes the checks as JSON.
 *
 *   node conformance/compare.mjs <fantom log> [--json <out>]
 *
 * The log holds the `STYLEX_CONFORMANCE` lines the runner prints: the corpus
 * and one line per case and scenario. Prints each failed check and a summary,
 * and exits non-zero when any check fails.
 */

import comparison from './compare.js';
import fs from 'node:fs';
import path from 'node:path';
import process from 'node:process';

const here = import.meta.dirname;
const [logPath, ...rest] = process.argv.slice(2);
if (logPath == null) {
  console.error('Usage: node compare.mjs <fantom log> [--json <out>]');
  process.exit(2);
}
const jsonOut = rest[0] === '--json' ? rest[1] : null;

const expected = JSON.parse(
  fs.readFileSync(path.join(here, 'expected-chrome.json'), 'utf8'),
);
const actual = {};
let corpus = null;
for (const line of fs.readFileSync(logPath, 'utf8').split('\n')) {
  const index = line.indexOf('STYLEX_CONFORMANCE ');
  if (index < 0) {
    continue;
  }
  const entry = JSON.parse(
    line.slice(index + 'STYLEX_CONFORMANCE '.length).replace(/'$/, ''),
  );
  if (entry.corpus != null) {
    corpus = entry.corpus;
    continue;
  }
  actual[entry.case] ??= {};
  actual[entry.case][entry.scenario] = entry;
}
if (corpus == null) {
  console.error(
    `${logPath} has no corpus line: run StyleXConformance-itest.js again`,
  );
  process.exit(2);
}

const results = comparison.compare(expected, actual, corpus);
for (const result of results.filter(r => !r.pass)) {
  console.log(`✗ ${comparison.describeFailure(result)}`);
}
console.log(comparison.summarize(results));
if (jsonOut != null) {
  fs.writeFileSync(
    jsonOut,
    JSON.stringify({chrome: expected.chrome, results}, null, 2) + '\n',
  );
}
process.exit(results.every(r => r.pass) ? 0 : 1);
