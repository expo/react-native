/**
 * The page side of the oracle: `oracle.mjs` bundles this file with the corpus
 * and drives it through `window.oracle`, one case and scenario per page.
 *
 * @format
 * @noflow
 */

import {cases} from '../cases.js';
import {createElement} from 'react';
import {flushSync} from 'react-dom';
import {createRoot} from 'react-dom/client';

const container = document.querySelector('[data-oracle-mount]');

window.oracle = {
  corpus() {
    return cases.map(({name, scenarios}) => ({name, scenarios}));
  },

  mount(caseIndex, direction) {
    if (direction != null) {
      // Set the direction on <html> too because StyleX scopes the rules of
      // the values it flips, like `float: 'start'`, to `html[dir='rtl']`
      document.documentElement.dir = direction;
      container.dir = direction;
    }
    let renderError = null;
    const root = createRoot(container, {
      onUncaughtError(e) {
        renderError ??= e;
      },
    });
    flushSync(() => root.render(createElement(cases[caseIndex].Component)));
    if (renderError != null) {
      throw new Error(
        `The case threw while rendering: ${renderError.message ?? renderError}`,
      );
    }
    const first = container.firstElementChild;
    if (container.childElementCount !== 1 || first.id !== 'root') {
      throw new Error(
        'A case must render one outermost element, with id="root", but this ' +
          `one rendered ${container.childElementCount} top-level element(s)` +
          `${first == null ? '' : `, the first with id="${first.id}"`}.`,
      );
    }
  },

  focus(id, focusVisible) {
    find(id).focus({focusVisible, preventScroll: true});
  },

  center(id) {
    const element = find(id);
    const rect = element.getBoundingClientRect();
    const x = rect.x + rect.width / 2;
    const y = rect.y + rect.height / 2;
    if (!element.contains(document.elementFromPoint(x, y))) {
      throw new Error(
        `The mouse cannot reach #${id}: its center (${x}, ${y}) is outside ` +
          'the viewport or covered by another element. Make the element ' +
          'visible at its center, or enlarge the scenario viewport.',
      );
    }
    return {x, y};
  },

  settle() {
    // Measure transitions and finite animations at their end, and infinite
    // animations at their start, so values do not depend on timing
    for (const animation of document.getAnimations()) {
      if (animation.effect?.getComputedTiming().endTime === Infinity) {
        animation.pause();
        animation.currentTime = 0;
      } else {
        animation.finish();
      }
    }
  },

  checkFocus(id, focusVisible) {
    const element = find(id);
    const focused = element.matches(':focus');
    const visible = element.matches(':focus-visible');
    if (!focused || visible !== focusVisible) {
      throw new Error(
        `Expected #${id} to match :focus ${focusVisible ? 'and' : 'but not'} ` +
          `:focus-visible, but :focus is ${focused} and :focus-visible is ` +
          `${visible}. Make the element focusable (for example with ` +
          'tabIndex) and keep other scenario fields from moving focus.',
      );
    }
  },

  measure(properties) {
    const origin = container.firstElementChild.getBoundingClientRect();
    const elements = {};
    for (const element of container.querySelectorAll('[id]')) {
      if (element.id === '' || Object.hasOwn(elements, element.id)) {
        throw new Error(
          `The case has an empty or repeated id="${element.id}". ` +
            'Give each measured element a unique, nonempty id.',
        );
      }
      const rect = element.getBoundingClientRect();
      const style = getComputedStyle(element);
      elements[element.id] = {
        rect: {
          x: round(rect.x - origin.x),
          y: round(rect.y - origin.y),
          width: round(rect.width),
          height: round(rect.height),
        },
        style: Object.fromEntries(
          properties.map(property => [
            property,
            style.getPropertyValue(property),
          ]),
        ),
        // Chrome's own sRGB conversion of each color, read back from a canvas,
        // so wide-gamut and mixed colors are checked against the browser
        // rather than against a second implementation of the same math
        srgb: Object.fromEntries(
          properties
            .filter(property => property.endsWith('color'))
            .map(property => [
              property,
              toSrgb(style.getPropertyValue(property)),
            ]),
        ),
      };
    }
    return elements;
  },
};

const canvas = document.createElement('canvas');
canvas.width = 1;
canvas.height = 1;
const context = canvas.getContext('2d', {willReadFrequently: true});

// A computed color as 8-bit sRGB channels and alpha, unpremultiplied
function toSrgb(color) {
  context.clearRect(0, 0, 1, 1);
  context.fillStyle = 'rgba(0, 0, 0, 0)';
  context.fillStyle = color;
  context.fillRect(0, 0, 1, 1);
  const [r, g, b, a] = context.getImageData(0, 0, 1, 1).data;
  return [r, g, b, Math.round((a / 255) * 1000) / 1000];
}

function find(id) {
  const element = container.querySelector(`#${CSS.escape(id)}`);
  if (element == null) {
    throw new Error(`The case has no element with id="${id}".`);
  }
  return element;
}

function round(value) {
  return Math.round(value * 100) / 100;
}
