/**
 * Autolinking: the package's native code is one pure C++ TurboModule,
 * `StyleX`, whose `install()` connects the native registry and resolver to
 * the app's UIManager.
 *
 * @format
 */

'use strict';

module.exports = {
  dependency: {
    platforms: {
      android: {
        cxxModuleCMakeListsModuleName: 'react_native_stylex',
        cxxModuleCMakeListsPath: 'cpp/CMakeLists.txt',
        cxxModuleHeaderName: 'StyleXModule',
      },
      ios: {},
    },
  },
};
