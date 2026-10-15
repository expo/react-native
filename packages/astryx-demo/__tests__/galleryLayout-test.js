/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @format
 * @noflow
 */

import ReactNativeStyleAttributes from '../../react-native/Libraries/Components/View/ReactNativeStyleAttributes';
import {galleryFoldTracks, galleryTilePlacement} from '../src/galleryLayout';

const GAP = 12;

// The gallery's viewport and the hinge region the split policy reports on an
// iPhone Duo partly folded in portrait with the sidebar hidden, in points
const DUO_VIEWPORT = {x: 0, width: 867};
const DUO_HINGE = {x: 455.5, width: 40};

test('keeps every tile out of the hinge region of a partly folded Duo', () => {
  const tracks = galleryFoldTracks(DUO_VIEWPORT, DUO_HINGE);
  expect(tracks).not.toBeNull();
  const spans = trackSpans(tracks, DUO_VIEWPORT.x + 16);
  // The middle track covers the hinge
  expect(spans[2].start).toBeLessThanOrEqual(DUO_HINGE.x);
  expect(spans[2].end).toBeGreaterThanOrEqual(DUO_HINGE.x + DUO_HINGE.width);
  const placed = placeTiles(16, spans.length);
  expect(new Set(placed.map(({column}) => column))).toEqual(
    new Set([1, 2, 4, 5]),
  );
  for (const {index, column, row} of placed) {
    const span = spans[column - 1];
    expect({index, overlapsHinge: overlapsHinge(span)}).toEqual({
      index,
      overlapsHinge: false,
    });
    // Four tiles share each row
    expect(row).toBe(Math.floor(index / 4) + 1);
  }
});

// Track start and end positions from a list of pixel track sizes
function trackSpans(
  tracks: string,
  start: number,
): Array<{start: number, end: number}> {
  const spans = [];
  let position = start;
  for (const size of tracks.split(' ').map(parseFloat)) {
    spans.push({start: position, end: position + size});
    position += size + GAP;
  }
  return spans;
}

// Places tiles as the native grid does: React Native sends only the style
// properties in its attribute table, and the grid auto-places, row by row
// (css-grid-2 §8.5), a tile whose placement does not arrive
function placeTiles(
  count: number,
  columns: number,
): Array<{index: number, column: number, row: number}> {
  const placed = [];
  let cursor = 0;
  for (let index = 0; index < count; index++) {
    const native = Object.fromEntries(
      Object.entries(galleryTilePlacement(index)).filter(
        ([property]) => ReactNativeStyleAttributes[property] != null,
      ),
    );
    if (native.gridColumnStart != null && native.gridRowStart != null) {
      placed.push({
        index,
        column: native.gridColumnStart,
        row: native.gridRowStart,
      });
    } else {
      placed.push({
        index,
        column: (cursor % columns) + 1,
        row: Math.floor(cursor / columns) + 1,
      });
      cursor++;
    }
  }
  return placed;
}

function overlapsHinge(span: {start: number, end: number}): boolean {
  return span.end > DUO_HINGE.x && span.start < DUO_HINGE.x + DUO_HINGE.width;
}
