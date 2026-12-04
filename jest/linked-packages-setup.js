/**
 * @flow strict
 * @format
 */

'use strict';

const path = require('node:path');

// Drops React Native's deep-import warning for the StyleX package linked into
// node_modules: Babel sees the link's real path, outside node_modules, as the
// app's own code, while an installed copy is a dependency, which never warns
const LINKED_PACKAGE =
  path.join(
    path.dirname(require.resolve('@react-native/stylex/package.json')),
    'src',
  ) + path.sep;
const warn = console.warn.bind(console);
// $FlowFixMe[cannot-write]
console.warn = (...args /*: Array<unknown> */) => {
  const [message] = args;
  if (
    typeof message === 'string' &&
    message.startsWith("Deep imports from the 'react-native' package") &&
    message.includes(LINKED_PACKAGE)
  ) {
    return;
  }
  warn(...args);
};
