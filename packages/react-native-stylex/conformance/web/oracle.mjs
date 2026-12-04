/**
 * Renders the StyleX conformance corpus in Chrome, compiled by the official
 * StyleX Babel plugin, and writes the boxes and computed styles of every
 * element with an `id` to ../expected-chrome.json. See README.md.
 *
 * @format
 */

import * as babel from '@babel/core';
import presetReact from '@babel/preset-react';
import stylexBabelPlugin from '@stylexjs/babel-plugin';
import * as esbuild from 'esbuild';
import {existsSync} from 'node:fs';
import {readFile, writeFile} from 'node:fs/promises';
import path from 'node:path';
import process from 'node:process';
import {chromium} from 'playwright-core';

import environment from '../environment.js';

const webDirectory = import.meta.dirname;
const conformanceDirectory = path.dirname(webDirectory);
const outputPath = path.join(conformanceDirectory, 'expected-chrome.json');
const pageOrigin = 'http://stylex-conformance.example';

// Keep Chrome out of the macOS login keychain: an unanswered keychain access
// prompt can deadlock the keychain for the whole Mac
const chromeArguments = ['--use-mock-keychain', '--password-store=basic'];

const stylexOptions = {
  dev: false,
  runtimeInjection: false,
  unstable_moduleResolution: {type: 'commonJS', rootDir: conformanceDirectory},
};

const baseCSS =
  '* { margin: 0; padding: 0; box-sizing: content-box; } body { margin: 0; }';

const styleProperties = [
  'display',
  'position',
  'opacity',
  'color',
  'background-color',
  'background-image',
  'border-top-width',
  'border-right-width',
  'border-bottom-width',
  'border-left-width',
  'border-top-color',
  'border-right-color',
  'border-bottom-color',
  'border-left-color',
  'border-top-style',
  'border-top-left-radius',
  'border-top-right-radius',
  'border-bottom-left-radius',
  'border-bottom-right-radius',
  'padding-top',
  'padding-right',
  'padding-bottom',
  'padding-left',
  'margin-top',
  'margin-right',
  'margin-bottom',
  'margin-left',
  'width',
  'height',
  'transform',
  'box-shadow',
  'outline-width',
  'outline-style',
  'outline-color',
  'outline-offset',
  'font-size',
  'line-height',
  'font-weight',
  'letter-spacing',
  'z-index',
  'overflow-x',
  'overflow-y',
  'flex-direction',
  'align-items',
  'justify-content',
  'gap',
  'row-gap',
  'column-gap',
  'transition-property',
  'transition-duration',
  'animation-name',
];

const {DEFAULT_VIEWPORT: defaultViewport, environmentOf} = environment;

const scenarioFields = {
  name: [isNonEmptyString, 'a nonempty string'],
  viewport: [
    value =>
      value != null &&
      Object.keys(value).sort().join() === 'height,width' &&
      Number.isInteger(value.width) &&
      value.width > 0 &&
      Number.isInteger(value.height) &&
      value.height > 0,
    '{width, height} in positive whole CSS pixels',
  ],
  colorScheme: [
    value => value === 'light' || value === 'dark',
    '"light" or "dark"',
  ],
  reducedMotion: [value => typeof value === 'boolean', 'true or false'],
  contrast: [
    value => value === 'more' || value === 'no-preference',
    '"more" or "no-preference"',
  ],
  hover: [isNonEmptyString, 'an element id'],
  press: [isNonEmptyString, 'an element id'],
  focusVisible: [isNonEmptyString, 'an element id'],
  focus: [isNonEmptyString, 'an element id'],
  direction: [value => value === 'ltr' || value === 'rtl', '"ltr" or "rtl"'],
};

async function main() {
  const pageFiles = await buildPageFiles();
  const executablePath = chromium.executablePath();
  if (!existsSync(executablePath)) {
    throw new Error(
      `Chrome is not installed at ${executablePath}, where playwright-core ` +
        'looks for the browser build it was released with. Pin ' +
        'playwright-core in package.json to the version that matches the ' +
        'build in ~/Library/Caches/ms-playwright, then run `npm install` ' +
        'again.',
    );
  }
  const browser = await chromium.launch({
    executablePath,
    headless: true,
    args: chromeArguments,
  });
  try {
    const context = await browser.newContext({
      viewport: defaultViewport,
      deviceScaleFactor: 1,
      hasTouch: false,
      isMobile: false,
    });
    await context.route(`${pageOrigin}/**`, route => {
      const file = pageFiles[new URL(route.request().url()).pathname];
      return file == null ? route.fulfill({status: 404}) : route.fulfill(file);
    });

    const corpus = await readCorpus(context);
    validateCorpus(corpus);
    const output = {chrome: browser.version(), cases: {}};
    let scenarioCount = 0;
    let elementCount = 0;
    for (const [caseIndex, {name, scenarios}] of corpus.entries()) {
      output.cases[name] = {};
      for (const scenario of scenarios) {
        let elements;
        try {
          elements = await measureScenario(context, caseIndex, scenario);
        } catch (e) {
          throw new Error(
            `Case "${name}", scenario "${scenario.name}" failed: ${e.message}`,
            {cause: e},
          );
        }
        output.cases[name][scenario.name] = elements;
        scenarioCount++;
        elementCount += Object.keys(elements).length;
      }
    }

    await writeFile(outputPath, JSON.stringify(output, null, 2) + '\n');
    console.log(
      `Wrote ${path.relative(process.cwd(), outputPath)} with Chrome ` +
        `${output.chrome}: ${corpus.length} cases, ${scenarioCount} ` +
        `scenarios, ${elementCount} elements`,
    );
  } finally {
    await browser.close();
  }
}

async function measureScenario(context, caseIndex, scenario) {
  // Use a new page for each scenario because hover, focus and the input
  // modality that decides :focus-visible belong to the page, not the case
  const page = await context.newPage();
  try {
    const settings = environmentOf(scenario);
    await page.setViewportSize(settings.viewport);
    await page.emulateMedia({
      colorScheme: settings.colorScheme,
      reducedMotion: settings.reducedMotion ? 'reduce' : 'no-preference',
      contrast: settings.contrast,
    });
    await page.goto(`${pageOrigin}/`);
    await page.evaluate(
      ([index, direction]) => window.oracle.mount(index, direction),
      [caseIndex, settings.direction],
    );
    await nextFrame(page);

    const focusTarget = scenario.focusVisible ?? scenario.focus;
    const focusVisible = scenario.focusVisible != null;
    if (focusTarget != null) {
      await page.evaluate(
        ([id, visible]) => window.oracle.focus(id, visible),
        [focusTarget, focusVisible],
      );
    }
    const pointerTarget = scenario.press ?? scenario.hover;
    if (pointerTarget != null) {
      const {x, y} = await page.evaluate(
        id => window.oracle.center(id),
        pointerTarget,
      );
      await page.mouse.move(x, y);
      if (scenario.press != null) {
        await page.mouse.down();
      }
    }
    await nextFrame(page);

    const elements = await page.evaluate(
      ([properties, focusTarget, focusVisible]) => {
        window.oracle.settle();
        if (focusTarget != null) {
          window.oracle.checkFocus(focusTarget, focusVisible);
        }
        return window.oracle.measure(properties);
      },
      [styleProperties, focusTarget, focusVisible],
    );
    if (scenario.press != null) {
      await page.mouse.up();
    }
    return elements;
  } finally {
    await page.close();
  }
}

async function buildPageFiles() {
  const rules = [];
  const compileErrors = [];
  let result;
  try {
    result = await esbuild.build({
      entryPoints: [path.join(webDirectory, 'page.js')],
      bundle: true,
      write: false,
      format: 'iife',
      platform: 'browser',
      define: {'process.env.NODE_ENV': '"production"'},
      logLevel: 'silent',
      plugins: [
        {
          name: 'stylex-conformance',
          setup(build) {
            // Resolve the corpus's packages from web/node_modules rather than
            // from the node_modules of the monorepo around it
            build.onResolve({filter: /^[^./]/}, args => {
              if (
                args.pluginData?.fromWebDirectory ||
                args.importer.includes('/node_modules/')
              ) {
                return undefined;
              }
              return build.resolve(args.path, {
                kind: args.kind,
                resolveDir: webDirectory,
                pluginData: {fromWebDirectory: true},
              });
            });
            build.onLoad({filter: /\.[cm]?jsx?$/}, async args => {
              if (args.path.includes('/node_modules/')) {
                return undefined;
              }
              try {
                const {code, metadata} = await compile(args.path);
                rules.push(...metadata.stylex);
                return {contents: code, loader: 'js'};
              } catch (e) {
                compileErrors.push(e);
                throw e;
              }
            });
          },
        },
      ],
    });
  } catch (e) {
    // Report the plugin's own error, which esbuild would otherwise rewrap
    throw compileErrors[0] ?? e;
  }
  return {
    '/': {contentType: 'text/html', body: pageHTML},
    '/styles.css': {
      contentType: 'text/css',
      body: `${baseCSS}\n${stylexBabelPlugin.processStylexRules(rules)}\n`,
    },
    '/page.js': {
      contentType: 'text/javascript',
      body: result.outputFiles[0].text,
    },
  };
}

const pageHTML = `<!doctype html>
<html>
  <head>
    <meta charset="utf-8">
    <link rel="stylesheet" href="/styles.css">
  </head>
  <body><div data-oracle-mount></div><script src="/page.js"></script></body>
</html>
`;

async function compile(filename) {
  return babel.transformAsync(await readFile(filename, 'utf8'), {
    filename,
    babelrc: false,
    configFile: false,
    sourceType: 'module',
    presets: [[presetReact, {runtime: 'automatic'}]],
    plugins: [[stylexBabelPlugin, stylexOptions]],
  });
}

async function readCorpus(context) {
  const page = await context.newPage();
  const pageErrors = [];
  page.on('pageerror', e => pageErrors.push(e));
  try {
    await page.goto(`${pageOrigin}/`);
    if (!(await page.evaluate(() => 'oracle' in window))) {
      throw new Error(
        'The corpus threw while loading in Chrome: ' +
          `${pageErrors[0]?.message ?? 'unknown error'}`,
      );
    }
    const desktopPointer = await page.evaluate(
      () =>
        matchMedia('(hover: hover) and (pointer: fine)').matches &&
        !matchMedia('(any-pointer: coarse)').matches &&
        navigator.maxTouchPoints === 0,
    );
    if (!desktopPointer) {
      throw new Error(
        'Chrome does not report a desktop pointer (hover: hover, pointer: ' +
          'fine, no touch), so :hover and pointer media queries would not ' +
          'match as on a desktop. Check the browser context options.',
      );
    }
    return await page.evaluate(() => window.oracle.corpus());
  } finally {
    await page.close();
  }
}

function validateCorpus(corpus) {
  const caseNames = new Set();
  for (const {name, scenarios} of corpus) {
    if (!isNonEmptyString(name) || caseNames.has(name)) {
      throw new Error(
        `The corpus has an empty or repeated case name "${name}". ` +
          'Give each case a unique, nonempty name.',
      );
    }
    caseNames.add(name);
    if (!Array.isArray(scenarios) || scenarios.length === 0) {
      throw new Error(`Case "${name}" has no scenarios. Add at least one.`);
    }
    const scenarioNames = new Set();
    for (const scenario of scenarios) {
      validateScenario(scenario, `Case "${name}", scenario "${scenario.name}"`);
      if (scenarioNames.has(scenario.name)) {
        throw new Error(
          `Case "${name}" has more than one scenario named ` +
            `"${scenario.name}". Give each scenario a unique name.`,
        );
      }
      scenarioNames.add(scenario.name);
    }
  }
}

function validateScenario(scenario, label) {
  if (!Object.hasOwn(scenario, 'name')) {
    throw new Error(`${label} has no name. Add a \`name\` field.`);
  }
  for (const [field, value] of Object.entries(scenario)) {
    if (!Object.hasOwn(scenarioFields, field)) {
      throw new Error(
        `${label} has the unknown field \`${field}\`. The supported fields ` +
          `are ${Object.keys(scenarioFields).join(', ')}.`,
      );
    }
    const [isValid, expected] = scenarioFields[field];
    if (!isValid(value)) {
      throw new Error(
        `${label} sets \`${field}\` to ${JSON.stringify(value)}; expected ` +
          `${expected}.`,
      );
    }
  }
  if (scenario.hover != null && scenario.press != null) {
    throw new Error(
      `${label} sets both \`hover\` and \`press\`. Use one: \`press\` ` +
        'already hovers the pressed element.',
    );
  }
  if (scenario.focus != null && scenario.focusVisible != null) {
    throw new Error(
      `${label} sets both \`focus\` and \`focusVisible\`. Use one.`,
    );
  }
}

function isNonEmptyString(value) {
  return typeof value === 'string' && value !== '';
}

function nextFrame(page) {
  return page.evaluate(
    () =>
      new Promise(resolve =>
        requestAnimationFrame(() => requestAnimationFrame(resolve)),
      ),
  );
}

await main();
