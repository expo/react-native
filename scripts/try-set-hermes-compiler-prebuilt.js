/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

// @flow
const {execFileSync} = require('node:child_process');
const fs = require('node:fs');
const path = require('node:path');

function main() /*: void */ {
  const manifestPath = path.join(__dirname, '../packages/react-native/package.json');
  const manifest = JSON.parse(fs.readFileSync(manifestPath, 'utf8'));
  const version = manifest.dependencies['hermes-compiler'];

  if (version !== '0.0.0') {
    console.log(`Hermes compiler version set to ${version}. Keeping it.`);
    return;
  }

  const latest = JSON.parse(
    execFileSync('npm', ['view', 'hermes-compiler@latest-v1', 'version', '--json'], {
      encoding: 'utf8',
    }),
  );
  console.log(`Hermes compiler version not set. Using ${latest}.`);
  manifest.dependencies['hermes-compiler'] = latest;
  fs.writeFileSync(manifestPath, JSON.stringify(manifest, null, 2) + '\n');
}

main();
