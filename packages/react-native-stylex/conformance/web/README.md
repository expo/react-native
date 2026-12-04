# StyleX conformance: the Chrome oracle

`oracle.mjs` renders the corpus in `../cases.js` in Chrome and writes `../expected-chrome.json`, which the React Native runner compares against. The official `@stylexjs/babel-plugin` 0.19.2 compiles the corpus with its production defaults (`dev: false`, `runtimeInjection: false`, default `styleResolution`, `unstable_moduleResolution: {type: 'commonJS'}`), and `processStylexRules` turns the collected rules into the page's CSS. esbuild bundles the result with React DOM.

```sh
(cd conformance/web && npm install)   # once
node conformance/web/oracle.mjs
```

Chrome is the Chrome for Testing build that the pinned `playwright-core` (1.65.2) was released with, Chromium revision 1255, read from `~/Library/Caches/ms-playwright`. The script launches it only through Playwright, headless, with `--use-mock-keychain --password-store=basic`. Without these flags Chrome reads its storage key from the macOS login keychain, and an unanswered keychain prompt can deadlock the keychain for the whole Mac. Do not launch the Chrome binary directly.

## Page

The page is in standards mode. Its CSS is `* { margin: 0; padding: 0; box-sizing: content-box; } body { margin: 0; }` followed by the StyleX CSS. The case mounts in a block `div` at the top-left of `<body>`, as wide as the viewport. Every scenario gets a new page because hover, focus and the input modality behind `:focus-visible` belong to the page. The pointer is a desktop mouse (`hover: hover`, `pointer: fine`, no touch), and `deviceScaleFactor` is 1. Before measuring, the script waits two animation frames, then finishes transitions and finite animations and holds infinite animations at their start, so values do not depend on timing.

## Scenario fields

A scenario is `{name, ...fields}`. An unknown field or a bad value stops the run with an error. The defaults below come from `../environment.js`, which the React Native runner reads too, so both render each scenario in the same environment.

| Field | Effect |
| --- | --- |
| `viewport: {width, height}` | Viewport size; default `{width: 400, height: 800}` |
| `colorScheme: 'light' \| 'dark'` | `prefers-color-scheme`; default `'light'` |
| `reducedMotion: boolean` | `prefers-reduced-motion: reduce` when true; default false |
| `contrast: 'more' \| 'no-preference'` | `prefers-contrast`; default `'no-preference'` |
| `hover: id` | Moves the mouse to the element's center and keeps it there |
| `press: id` | Moves the mouse to the element's center and holds the left button while measuring |
| `focusVisible: id` | `focus({focusVisible: true})`; fails unless the element matches `:focus-visible` |
| `focus: id` | `focus({focusVisible: false})`; fails unless the element matches `:focus` and not `:focus-visible` |
| `direction: 'ltr' \| 'rtl'` | Sets `dir` on the mount container and on `<html>`, because StyleX scopes the values it flips (such as `float: 'start'`) to `html[dir='rtl']` |

A scenario sets at most one of `hover` and `press`, and at most one of `focus` and `focusVisible`. Focus is applied before the mouse. `hover` and `press` fail if the element's center is outside the viewport or covered by another element.

## Output

```json
{
  "chrome": "159.0.8154.6",
  "cases": {
    "<case name>": {
      "<scenario name>": {
        "<element id>": {
          "rect": {"x": 12, "y": 17, "width": 200, "height": 20},
          "style": {"display": "block", "background-color": "rgb(200, 0, 0)", "...": "..."},
          "srgb": {"background-color": [200, 0, 0, 1]}
        }
      }
    }
  }
}
```

`chrome` is `browser.version()`. Cases and scenarios appear in corpus order. The elements are those with an `id` inside the case, in document order. `rect` is `getBoundingClientRect()` relative to `#root`'s rect, in CSS pixels rounded to 2 decimals. `style` holds `getComputedStyle()` values, exactly as Chrome returns them, for the properties in `styleProperties` in `oracle.mjs`. `srgb` holds the background color as Chrome's own canvas converts it to 8-bit sRGB, so colors in any space compare as the browser draws them. `../compare.js` holds React Native's measurements against these: the Fantom test fails on any difference, and `../compare.mjs` writes the checks out from a Fantom log.
