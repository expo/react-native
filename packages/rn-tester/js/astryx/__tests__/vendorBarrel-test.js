/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @format
 * @noflow
 */

// The vendored Astryx sources run unmodified on the StyleX runtime, so a
// StyleX API they call at module scope that the runtime lacks takes the whole
// library down at import time — `stylex.when.ancestor` did exactly that at
// 0.5.0. Loading the barrel evaluates every component module once.
describe('the vendored Astryx barrel', () => {
  it('loads every component module', () => {
    // The barrel exports getters that require each module on first read, so
    // every export has to be read for every module to load
    const failures = [];
    const warn = console.warn.bind(console);
    const diagnostics = jest
      .spyOn(console, 'warn')
      .mockImplementation((message, ...args) => {
        // Metro reports unsupported declarations during compilation. Jest
        // invokes StyleX's fallback compiler as the module loads.
        if (typeof message !== 'string' || !message.startsWith('[StyleX] ')) {
          warn(message, ...args);
        }
      });
    let core;
    try {
      core = require('../vendor/index.ts');
      for (const name of Object.keys(core)) {
        try {
          core[name];
        } catch (e) {
          failures.push(`${name}: ${e.message.split('\n')[0]}`);
        }
      }
    } finally {
      diagnostics.mockRestore();
    }
    expect(failures).toEqual([]);
    expect(typeof core.Button).toBe('function');
    expect(typeof core.Layout).toBe('function');
    expect(typeof core.Table).toBe('function');
    expect(Object.keys(core).length).toBeGreaterThan(100);
  });
});
