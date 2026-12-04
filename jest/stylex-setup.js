/**
 * @flow strict
 * @format
 */

'use strict';

const path = require('node:path');

// The StyleX workspace uses React Native internals directly.
const STYLEX_SOURCE =
  path.join(
    __dirname, '../packages/react-native-stylex/src',
  ) + path.sep;
const warn = console.warn.bind(console);
// $FlowFixMe[cannot-write]
console.warn = (...args /*: Array<unknown> */) => {
  const [message] = args;
  if (
    typeof message === 'string' &&
    message.startsWith("Deep imports from the 'react-native' package") &&
    message.includes(STYLEX_SOURCE)
  ) {
    return;
  }
  warn(...args);
};
