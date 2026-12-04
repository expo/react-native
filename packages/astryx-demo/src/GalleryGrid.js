/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @format
 * @noflow
 */

import {PageViewportContext} from '../../rn-tester/js/astryx/overlay/TopLayerElement';
import {
  GALLERY_COLUMNS,
  galleryFoldTracks,
  galleryTilePlacement,
} from './galleryLayout';
import {useGalleryDivision} from './sizeClass';
import * as React from 'react';
import {useWindowDimensions} from 'react-native';

const PAGE_PADDING = 16;
const GAP = 12;
const GRID_STYLE = {display: 'grid', gap: GAP};

/** One scrolling grid: two columns on either side of the native hinge region. */
export default function GalleryGrid({
  children,
  columns = GALLERY_COLUMNS,
  division,
}) {
  const viewport = React.useContext(PageViewportContext);
  const window = useWindowDimensions();
  const reported = useGalleryDivision();
  const tracks = galleryFoldTracks(viewport, division ?? reported);
  const width = (viewport?.width ?? window.width) - 2 * PAGE_PADDING;
  const count =
    typeof columns === 'number'
      ? columns
      : Math.max(
          1,
          Math.min(
            columns.max,
            Math.floor((width + GAP) / (columns.minWidth + GAP)),
          ),
        );
  return (
    <div
      style={{
        ...GRID_STYLE,
        gridTemplateColumns: tracks ?? `repeat(${count}, minmax(0, 1fr))`,
      }}>
      {React.Children.map(children, (child, index) => (
        <div
          style={
            tracks == null ? TILE : {...TILE, ...galleryTilePlacement(index)}
          }>
          {child}
        </div>
      ))}
    </div>
  );
}

const TILE = {minWidth: 0};
