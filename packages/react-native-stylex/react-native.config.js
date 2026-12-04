/**
 * Autolinking: the package's native code is one pure C++ TurboModule,
 * `StyleX`, whose `install()` connects the native registry and resolver to
 * the app's UIManager.
 *
 * @format
 * @noflow
 */

'use strict';

module.exports = {
  dependency: {
    platforms: {
      android: {
        // A pure C++ module: no Gradle project, only the CMake list in its
        // source directory
        sourceDir: 'cpp',
        cxxModuleCMakeListsModuleName: 'react_native_stylex',
        cxxModuleCMakeListsPath: 'CMakeLists.txt',
        cxxModuleHeaderName: 'StyleXModule',
      },
      ios: {},
    },
  },
};
