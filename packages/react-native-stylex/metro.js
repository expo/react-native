/**
 * Metro configuration for apps that use the package:
 *
 *   module.exports = withStyleX(getDefaultConfig(__dirname));
 *
 * It resolves `@stylexjs/stylex` to this package's runtime, watches the
 * package's directory, and invalidates Metro's transform cache when the
 * compiler changes.
 *
 * @format
 * @noflow
 */

'use strict';

const crypto = require('node:crypto');
const fs = require('node:fs');
const path = require('node:path');

const RUNTIME = path.join(__dirname, 'src', 'index.js');
const COMPILER_FILES = [
  'babel-plugin.js',
  'compile.js',
  'conditions.js',
  'values.js',
];

function withStyleX(config) {
  const resolveRequest = config.resolver?.resolveRequest;
  return {
    ...config,
    cacheVersion: `${config.cacheVersion ?? ''}:stylex-${compilerHash()}`,
    watchFolders: [...(config.watchFolders ?? []), __dirname],
    resolver: {
      ...config.resolver,
      resolveRequest(context, moduleName, platform) {
        if (moduleName === '@stylexjs/stylex') {
          return {type: 'sourceFile', filePath: RUNTIME};
        }
        return resolveRequest != null
          ? resolveRequest(context, moduleName, platform)
          : context.resolveRequest(context, moduleName, platform);
      },
    },
  };
}

function compilerHash() {
  const hash = crypto.createHash('md5');
  for (const file of COMPILER_FILES) {
    hash.update(fs.readFileSync(path.join(__dirname, 'src', file)));
  }
  return hash.digest('hex').slice(0, 12);
}

module.exports = {withStyleX};
