/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 * @noflow
 * @format
 */

'use strict';

const {withStyleX} = require('@react-native/stylex/metro');
const path = require('node:path');

const packageRoot = path.dirname(
  require.resolve('@react-native/stylex/package.json'),
);
const applicationManifest = path.resolve(__dirname, '../../package.json');

function withLinkedStyleX(config) {
  const linked = withStyleX(config);
  const resolve = linked.resolver.resolveRequest;
  return {
    ...linked,
    resolver: {
      ...linked.resolver,
      resolveRequest(context, moduleName, platform) {
        if (
          context.originModulePath.startsWith(packageRoot + path.sep) &&
          !moduleName.startsWith('.') &&
          !path.isAbsolute(moduleName)
        ) {
          return context.resolveRequest(
            {...context, originModulePath: applicationManifest},
            moduleName,
            platform,
          );
        }
        return resolve(context, moduleName, platform);
      },
    },
  };
}

module.exports = {withLinkedStyleX};
