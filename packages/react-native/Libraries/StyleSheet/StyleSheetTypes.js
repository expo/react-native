/**
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 *
 * @flow strict-local
 * @format
 */

'use strict';

import type {WithAnimatedValue} from '../Animated/createAnimatedComponent';
import type {ImageResizeMode} from './../Image/ImageResizeMode';
import type {
  ____DangerouslyImpreciseStyle_InternalOverrides,
  ____ImageStyle_InternalOverrides,
  ____ShadowStyle_InternalOverrides,
  ____TextStyle_InternalOverrides,
  ____ViewStyle_InternalOverrides,
} from './private/_StyleSheetTypesOverrides';
import type {____TransformStyle_Internal} from './private/_TransformStyle';
import type {ColorValue} from './StyleSheet';

export type {____TransformStyle_Internal};

declare export opaque type NativeColorValue;
export type ____ColorValue_Internal = null | string | number | NativeColorValue;
export type ColorArrayValue = null | ReadonlyArray<____ColorValue_Internal>;
export type PointValue = {
  x: number,
  y: number,
};
export type EdgeInsetsValue = {
  top: number,
  left: number,
  right: number,
  bottom: number,
};

export type DimensionValue = number | string | 'auto' | null;

export type CursorValue = 'auto' | 'pointer';

/**
 * React Native's layout system is based on Flexbox and is powered both
 * on iOS and Android by an open source project called `Yoga`:
 * https://github.com/facebook/yoga
 *
 * The implementation in Yoga is slightly different from what the
 * Flexbox spec defines - for example, we chose more sensible default
 * values. Since our layout docs are generated from the comments in this
 * file, please keep a brief comment describing each prop type.
 *
 * These properties are a subset of our styles that are consumed by the layout
 * algorithm and affect the positioning and sizing of views.
 */
type ____LayoutStyle_Internal = Readonly<{
  /** `display` sets the display type of this component.
   *
   *  It works similarly to `display` in CSS. 'flex' (the default) makes the
   *  element a flex container; 'block' makes it a CSS block container (a true
   *  block formatting context under the text-children feature, otherwise
   *  emulated on flex); 'inline' makes it an atomic inline-level box that
   *  flows in a block container's inline formatting context (in a flex
   *  container it is blockified into a regular flex item, as on web);
   *  'none' hides it; 'contents' removes the box itself.
   */
  display?:
    | 'none'
    | 'flex'
    | 'block'
    // A block container that establishes a block formatting context of its
    // own (css-display-3 §2), which keeps its children's margins inside it
    | 'flow-root'
    | 'inline'
    // Inline-level boxes that establish a formatting context of their own
    // (css-display-3 §2): inline-outer with flex or flow-root inner. Both are
    // atomic — they sit in a line like a word but lay their contents out
    // themselves — and both are implemented natively; they were missing here,
    // so authoring either was a type error even though it worked.
    | 'inline-flex'
    | 'inline-block'
    // CSS Grid (css-grid-2). `grid` is block-level, `inline-grid` is the
    // inline-level form; the inner display is grid either way.
    | 'grid'
    | 'inline-grid'
    // css-grid-3: tracks in one axis, a flowed stacking axis. `grid-lanes` is
    // block-level, `inline-grid-lanes` the inline-level form.
    | 'grid-lanes'
    | 'inline-grid-lanes'
    | 'contents',

  /** `float` takes a box out of the normal flow and packs it against one side
   *  of its block container, per CSS2 §9.5. Honored inside `display:'block'`
   *  containers only (flex containers ignore it, as on the web).
   */
  float?: 'none' | 'left' | 'right' | 'inline-start' | 'inline-end',

  /** Where an inline-level box sits against the line it is on (CSS2 §10.8.1).
   *  It belongs here rather than with the text properties because it places a
   *  BOX: an `inline-block` View, or an HTML element backed by one, is aligned
   *  by it exactly as a `<Text>` is.
   */
  verticalAlign?: 'auto' | 'top' | 'bottom' | 'middle',

  /** `clear` places a box below any preceding floats on the given side(s)
   *  (CSS2 §9.5.2). Honored inside `display:'block'` containers only.
   */
  clear?: 'none' | 'left' | 'right' | 'both' | 'inline-start' | 'inline-end',

  /** `width` sets the width of this component.
   *
   *  It works similarly to `width` in CSS, but in React Native you
   *  must use points or percentages. Ems and other units are not supported.
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/width for more details.
   */
  width?: DimensionValue,

  /** `height` sets the height of this component.
   *
   *  It works similarly to `height` in CSS, but in React Native you
   *  must use points or percentages. Ems and other units are not supported.
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/height for more details.
   */
  height?: DimensionValue,

  /** `bottom` is the number of logical pixels to offset the bottom edge of
   *  this component.
   *
   *  It works similarly to `bottom` in CSS, but in React Native you
   *  must use points or percentages. Ems and other units are not supported.
   *
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/bottom
   *  for more details of how `bottom` affects layout.
   */
  bottom?: DimensionValue,

  /**
   * When the direction is `ltr`, `end` is equivalent to `right`.
   * When the direction is `rtl`, `end` is equivalent to `left`.
   *
   * This style takes precedence over the `left` and `right` styles.
   */
  end?: DimensionValue,

  /** `left` is the number of logical pixels to offset the left edge of
   *  this component.
   *
   *  It works similarly to `left` in CSS, but in React Native you
   *  must use points or percentages. Ems and other units are not supported.
   *
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/left
   *  for more details of how `left` affects layout.
   */
  left?: DimensionValue,

  /** `right` is the number of logical pixels to offset the right edge of
   *  this component.
   *
   *  It works similarly to `right` in CSS, but in React Native you
   *  must use points or percentages. Ems and other units are not supported.
   *
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/right
   *  for more details of how `right` affects layout.
   */
  right?: DimensionValue,

  /**
   * When the direction is `ltr`, `start` is equivalent to `left`.
   * When the direction is `rtl`, `start` is equivalent to `right`.
   *
   * This style takes precedence over the `left`, `right`, and `end` styles.
   */
  start?: DimensionValue,

  /** `top` is the number of logical pixels to offset the top edge of
   *  this component.
   *
   *  It works similarly to `top` in CSS, but in React Native you
   *  must use points or percentages. Ems and other units are not supported.
   *
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/top
   *  for more details of how `top` affects layout.
   */
  top?: DimensionValue,

  /** `inset` is a shorthand that corresponds to the top, right, bottom, and/or left properties.
   *
   *  It works similarly to `inset` in CSS, but in React Native you
   *  must use points or percentages. Ems and other units are not supported.
   *
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/inset
   *  for more details of how `inset` affects layout.
   */
  inset?: DimensionValue,

  /** `insetBlock` is a shorthand that corresponds to the `insetBlockStart` and `insetBlockEnd` properties.
   *
   *  It works similarly to `inset-block` in CSS, but in React Native you
   *  must use points or percentages. Ems and other units are not supported.
   *
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/inset-block
   *  for more details of how `inset-block` affects layout.
   */
  insetBlock?: DimensionValue,

  /** `insetBlockEnd` is a logical property that sets the length that an
   *  element is offset in the block direction from its ending edge.
   *
   *  It works similarly to `inset-block-end` in CSS, but in React Native you
   *  must use points or percentages. Ems and other units are not supported.
   *
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/inset-block-end
   *  for more details of how `inset-block-end` affects layout.
   */
  insetBlockEnd?: DimensionValue,

  /** `insetBlockStart` is a logical property that sets the length that an
   *  element is offset in the block direction from its starting edge.
   *
   *  It works similarly to `inset-block-start` in CSS, but in React Native you
   *  must use points or percentages. Ems and other units are not supported.
   *
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/inset-block-start
   *  for more details of how `inset-block-start` affects layout.
   */
  insetBlockStart?: DimensionValue,

  /** `insetInline` is a shorthand that corresponds to the `insetInlineStart` and `insetInlineEnd` properties.
   *
   *  It works similarly to `inset-inline` in CSS, but in React Native you
   *  must use points or percentages. Ems and other units are not supported.
   *
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/inset-inline
   *  for more details of how `inset-inline` affects layout.
   */
  insetInline?: DimensionValue,

  /** `insetInlineEnd` is a logical property that sets the length that an
   *  element is offset in the starting inline direction.
   *
   *  It works similarly to `inset-inline-end` in CSS, but in React Native you
   *  must use points or percentages. Ems and other units are not supported.
   *
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/inset-inline-end
   *  for more details of how `inset-inline-end` affects layout.
   */
  insetInlineEnd?: DimensionValue,

  /** `insetInlineStart` is a logical property that sets the length that an
   *  element is offset in the starting inline direction.
   *
   *  It works similarly to `inset-inline-start` in CSS, but in React Native you
   *  must use points or percentages. Ems and other units are not supported.
   *
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/inset-inline-start
   *  for more details of how `inset-inline-start` affects layout.
   */
  insetInlineStart?: DimensionValue,

  /** `minWidth` is the minimum width for this component, in logical pixels.
   *
   *  It works similarly to `min-width` in CSS, but in React Native you
   *  must use points or percentages. Ems and other units are not supported.
   *
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/min-width
   *  for more details.
   */
  minWidth?: DimensionValue,

  /** `maxWidth` is the maximum width for this component, in logical pixels.
   *
   *  It works similarly to `max-width` in CSS, but in React Native you
   *  must use points or percentages. Ems and other units are not supported.
   *
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/max-width
   *  for more details.
   */
  maxWidth?: DimensionValue,

  /** `minHeight` is the minimum height for this component, in logical pixels.
   *
   *  It works similarly to `min-height` in CSS, but in React Native you
   *  must use points or percentages. Ems and other units are not supported.
   *
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/min-height
   *  for more details.
   */
  minHeight?: DimensionValue,

  /** `maxHeight` is the maximum height for this component, in logical pixels.
   *
   *  It works similarly to `max-height` in CSS, but in React Native you
   *  must use points or percentages. Ems and other units are not supported.
   *
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/max-height
   *  for more details.
   */
  maxHeight?: DimensionValue,

  /** Setting `margin` has the same effect as setting each of
   *  `marginTop`, `marginLeft`, `marginBottom`, and `marginRight`.
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/margin
   *  for more details.
   */
  margin?: DimensionValue,

  /** Setting `marginBlock` has the same effect as setting both
   *  `marginTop` and `marginBottom`.
   */
  marginBlock?: DimensionValue,

  /** `marginBlockEnd` works like `margin-block-end`in CSS. Because React
   *  Native doesn not support `writing-mode` this is always mapped to
   *  `margin-bottom`. See https://developer.mozilla.org/en-US/docs/Web/CSS/margin-block-end
   *  for more details.
   */
  marginBlockEnd?: DimensionValue,

  /** `marginBlockEnd` works like `margin-block-end`in CSS. Because React
   *  Native doesn not support `writing-mode` this is always mapped to
   *  `margin-top`. See https://developer.mozilla.org/en-US/docs/Web/CSS/margin-block-end
   *  for more details.
   */
  marginBlockStart?: DimensionValue,

  /** `marginBottom` works like `margin-bottom` in CSS.
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/margin-block-start
   *  for more details.
   */
  marginBottom?: DimensionValue,

  /**
   * When direction is `ltr`, `marginEnd` is equivalent to `marginRight`.
   * When direction is `rtl`, `marginEnd` is equivalent to `marginLeft`.
   */
  marginEnd?: DimensionValue,

  /** Setting `marginHorizontal` has the same effect as setting
   *  both `marginLeft` and `marginRight`.
   */
  marginHorizontal?: DimensionValue,

  /** Setting `marginInline` has the same effect as setting
   *  both `marginLeft` and `marginRight`.
   */
  marginInline?: DimensionValue,

  /**
   * When direction is `ltr`, `marginInlineEnd` is equivalent to `marginRight`.
   * When direction is `rtl`, `marginInlineEnd` is equivalent to `marginLeft`.
   */
  marginInlineEnd?: DimensionValue,

  /**
   * When direction is `ltr`, `marginInlineStart` is equivalent to `marginLeft`.
   * When direction is `rtl`, `marginInlineStart` is equivalent to `marginRight`.
   */
  marginInlineStart?: DimensionValue,

  /** `marginLeft` works like `margin-left` in CSS.
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/margin-left
   *  for more details.
   */
  marginLeft?: DimensionValue,

  /** `marginRight` works like `margin-right` in CSS.
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/margin-right
   *  for more details.
   */
  marginRight?: DimensionValue,

  /**
   * When direction is `ltr`, `marginStart` is equivalent to `marginLeft`.
   * When direction is `rtl`, `marginStart` is equivalent to `marginRight`.
   */
  marginStart?: DimensionValue,

  /** `marginTop` works like `margin-top` in CSS.
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/margin-top
   *  for more details.
   */
  marginTop?: DimensionValue,

  /** Setting `marginVertical` has the same effect as setting both
   *  `marginTop` and `marginBottom`.
   */
  marginVertical?: DimensionValue,

  /** Setting `padding` has the same effect as setting each of
   *  `paddingTop`, `paddingBottom`, `paddingLeft`, and `paddingRight`.
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/padding
   *  for more details.
   */
  padding?: DimensionValue,

  /** Setting `paddingBlock` is like setting both of
   *  `paddingTop` and `paddingBottom`.
   * See https://developer.mozilla.org/en-US/docs/Web/CSS/padding-block
   * for more details.
   */
  paddingBlock?: DimensionValue,

  /** `paddingBlockEnd` works like `padding-bottom` in CSS.
   * See https://developer.mozilla.org/en-US/docs/Web/CSS/padding-block-end
   * for more details.
   */
  paddingBlockEnd?: DimensionValue,

  /** `paddingBlockStart` works like `padding-top` in CSS.
   * See https://developer.mozilla.org/en-US/docs/Web/CSS/padding-block-start
   * for more details.
   */
  paddingBlockStart?: DimensionValue,

  /** `paddingBottom` works like `padding-bottom` in CSS.
   * See https://developer.mozilla.org/en-US/docs/Web/CSS/padding-bottom
   * for more details.
   */
  paddingBottom?: DimensionValue,

  /**
   * When direction is `ltr`, `paddingEnd` is equivalent to `paddingRight`.
   * When direction is `rtl`, `paddingEnd` is equivalent to `paddingLeft`.
   */
  paddingEnd?: DimensionValue,

  /** Setting `paddingHorizontal` is like setting both of
   *  `paddingLeft` and `paddingRight`.
   */
  paddingHorizontal?: DimensionValue,

  /** Setting `paddingInline` is like setting both of
   *  `paddingLeft` and `paddingRight`.
   */
  paddingInline?: DimensionValue,

  /**
   * When direction is `ltr`, `paddingInlineEnd` is equivalent to `paddingRight`.
   * When direction is `rtl`, `paddingInlineEnd` is equivalent to `paddingLeft`.
   */
  paddingInlineEnd?: DimensionValue,

  /**
   * When direction is `ltr`, `paddingInlineStart` is equivalent to `paddingLeft`.
   * When direction is `rtl`, `paddingInlineStart` is equivalent to `paddingRight`.
   */
  paddingInlineStart?: DimensionValue,

  /** `paddingLeft` works like `padding-left` in CSS.
   * See https://developer.mozilla.org/en-US/docs/Web/CSS/padding-left
   * for more details.
   */
  paddingLeft?: DimensionValue,

  /** `paddingRight` works like `padding-right` in CSS.
   * See https://developer.mozilla.org/en-US/docs/Web/CSS/padding-right
   * for more details.
   */
  paddingRight?: DimensionValue,

  /**
   * When direction is `ltr`, `paddingStart` is equivalent to `paddingLeft`.
   * When direction is `rtl`, `paddingStart` is equivalent to `paddingRight`.
   */
  paddingStart?: DimensionValue,

  /** `paddingTop` works like `padding-top` in CSS.
   * See https://developer.mozilla.org/en-US/docs/Web/CSS/padding-top
   * for more details.
   */
  paddingTop?: DimensionValue,

  /** Setting `paddingVertical` is like setting both of
   *  `paddingTop` and `paddingBottom`.
   */
  paddingVertical?: DimensionValue,

  /** `borderWidth` works like `border-width` in CSS.
   * See https://developer.mozilla.org/en-US/docs/Web/CSS/border-width
   * for more details.
   */
  borderWidth?: number,

  /** `borderBlockEndWidth` works like `border-block-end-width` in CSS.
   * See https://developer.mozilla.org/en-US/docs/Web/CSS/border-block-end-width
   * for more details.
   */
  borderBlockEndWidth?: number,

  /** `borderBlockStartWidth` works like `border-block-start-width` in CSS.
   * See https://developer.mozilla.org/en-US/docs/Web/CSS/border-block-start-width
   * for more details.
   */
  borderBlockStartWidth?: number,

  /** `borderBlockWidth` works like `border-block-width` in CSS.
   * See https://developer.mozilla.org/en-US/docs/Web/CSS/border-block-width
   * for more details.
   */
  borderBlockWidth?: number,

  /** `borderBottomWidth` works like `border-bottom-width` in CSS.
   * See https://developer.mozilla.org/en-US/docs/Web/CSS/border-bottom-width
   * for more details.
   */
  borderBottomWidth?: number,

  /**
   * When direction is `ltr`, `borderEndWidth` is equivalent to `borderRightWidth`.
   * When direction is `rtl`, `borderEndWidth` is equivalent to `borderLeftWidth`.
   */
  borderEndWidth?: number,

  /** `borderInlineEndWidth` works like `border-inline-end-width` in CSS.
   * See https://developer.mozilla.org/en-US/docs/Web/CSS/border-inline-end-width
   * for more details.
   */
  borderInlineEndWidth?: number,

  /** `borderInlineStartWidth` works like `border-inline-start-width` in CSS.
   * See https://developer.mozilla.org/en-US/docs/Web/CSS/border-inline-start-width
   * for more details.
   */
  borderInlineStartWidth?: number,

  /** `borderInlineWidth` works like `border-inline-width` in CSS.
   * See https://developer.mozilla.org/en-US/docs/Web/CSS/border-inline-width
   * for more details.
   */
  borderInlineWidth?: number,

  /** `borderLeftWidth` works like `border-left-width` in CSS.
   * See https://developer.mozilla.org/en-US/docs/Web/CSS/border-left-width
   * for more details.
   */
  borderLeftWidth?: number,

  /** `borderRightWidth` works like `border-right-width` in CSS.
   * See https://developer.mozilla.org/en-US/docs/Web/CSS/border-right-width
   * for more details.
   */
  borderRightWidth?: number,

  /**
   * When direction is `ltr`, `borderStartWidth` is equivalent to `borderLeftWidth`.
   * When direction is `rtl`, `borderStartWidth` is equivalent to `borderRightWidth`.
   */
  borderStartWidth?: number,

  /** `borderTopWidth` works like `border-top-width` in CSS.
   * See https://developer.mozilla.org/en-US/docs/Web/CSS/border-top-width
   * for more details.
   */
  borderTopWidth?: number,

  /** `position` in React Native is similar to regular CSS, but
   *  everything is set to `relative` by default.
   *
   *  If you want to position a child using specific numbers of logical
   *  pixels relative to its parent, set the child to have `absolute`
   *  position.
   *
   *  If you want to position a child relative to something
   *  that is not its parent, set the child to have `absolute` position and the
   *  nodes between to have `static` position.
   *
   *  Note that `static` is only available on the new renderer.
   *
   *  See https://github.com/facebook/yoga
   *  for more details on how `position` differs between React Native
   *  and CSS.
   */
  position?: 'absolute' | 'relative' | 'static',

  /** `flexDirection` controls which directions children of a container go.
   *  `row` goes left to right, `column` goes top to bottom, and you may
   *  be able to guess what the other two do. It works like `flex-direction`
   *  in CSS, except the default is `column`.
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/flex-direction
   *  for more details.
   */
  flexDirection?: 'row' | 'row-reverse' | 'column' | 'column-reverse',

  /** `flexWrap` controls whether children can wrap around after they
   *  hit the end of a flex container.
   *  It works like `flex-wrap` in CSS (default: nowrap).
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/flex-wrap
   *  for more details.
   */
  flexWrap?: 'wrap' | 'nowrap' | 'wrap-reverse',

  /** `justifyContent` aligns children in the main direction.
   *  For example, if children are flowing vertically, `justifyContent`
   *  controls how they align vertically.
   *  It works like `justify-content` in CSS (default: flex-start).
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/justify-content
   *  for more details.
   */
  justifyContent?:
    | 'flex-start'
    | 'flex-end'
    // css-align-3 `start`/`end`, the keywords CSS Grid is specified in terms
    // of: they resolve against the writing mode rather than the flex
    // direction. `stretch` is grid's initial behaviour for auto tracks.
    | 'start'
    | 'end'
    | 'center'
    | 'stretch'
    | 'space-between'
    | 'space-around'
    | 'space-evenly',

  /** `alignItems` aligns children in the cross direction.
   *  For example, if children are flowing vertically, `alignItems`
   *  controls how they align horizontally.
   *  It works like `align-items` in CSS (default: stretch).
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/align-items
   *  for more details.
   */
  alignItems?:
    | 'flex-start'
    | 'flex-end'
    | 'start'
    | 'end'
    | 'center'
    | 'stretch'
    | 'baseline',

  /** `alignSelf` controls how a child aligns in the cross direction,
   *  overriding the `alignItems` of the parent. It works like `align-self`
   *  in CSS (default: auto).
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/align-self
   *  for more details.
   */
  alignSelf?:
    | 'auto'
    | 'flex-start'
    | 'flex-end'
    | 'start'
    | 'end'
    | 'center'
    | 'stretch'
    | 'baseline',

  /** `alignContent` controls how rows align in the cross direction,
   *  overriding the `alignContent` of the parent.
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/align-content
   *  for more details.
   */
  alignContent?:
    | 'flex-start'
    | 'flex-end'
    | 'start'
    | 'end'
    | 'center'
    | 'stretch'
    | 'space-between'
    | 'space-around'
    | 'space-evenly',

  /** `overflow` controls how children are measured and displayed.
   *  `overflow: hidden` causes views to be clipped while `overflow: scroll`
   *  causes views to be measured independently of their parents main axis.
   *  It works like `overflow` in CSS (default: visible).
   *  See https://developer.mozilla.org/en/docs/Web/CSS/overflow
   *  for more details.
   *  `overflow: visible` only works on iOS. On Android, all views will clip
   *  their children.
   */
  overflow?: 'visible' | 'hidden' | 'scroll',

  /** In React Native `flex` does not work the same way that it does in CSS.
   *  `flex` is a number rather than a string, and it works
   *  according to the `Yoga` library
   *  at https://github.com/facebook/yoga
   *
   *  When `flex` is a positive number, it makes the component flexible
   *  and it will be sized proportional to its flex value. So a
   *  component with `flex` set to 2 will take twice the space as a
   *  component with `flex` set to 1.
   *
   *  When `flex` is 0, the component is sized according to `width`
   *  and `height` and it is inflexible.
   *
   *  When `flex` is -1, the component is normally sized according
   *  `width` and `height`. However, if there's not enough space,
   *  the component will shrink to its `minWidth` and `minHeight`.
   *
   * flexGrow, flexShrink, and flexBasis work the same as in CSS.
   */
  flex?: number,
  flexGrow?: number,
  flexShrink?: number,
  flexBasis?: number | string,

  /**
   * Aspect ratio control the size of the undefined dimension of a node.
   *
   * - On a node with a set width/height aspect ratio control the size of the unset dimension
   * - On a node with a set flex basis aspect ratio controls the size of the node in the cross axis
   *   if unset
   * - On a node with a measure function aspect ratio works as though the measure function measures
   *   the flex basis
   * - On a node with flex grow/shrink aspect ratio controls the size of the node in the cross axis
   *   if unset
   * - Aspect ratio takes min/max dimensions into account
   *
   * Supports a number or a ratio, e.g.:
   * - aspectRatio: '1 / 1'
   * - aspectRatio: '1'
   * - aspectRatio: '1'
   */
  aspectRatio?: number | string,

  /**
   * Box sizing controls whether certain size properties apply to the node's
   * content box or border box. The size properties in question include `width`,
   * `height`, `minWidth`, `minHeight`, `maxWidth`, `maxHeight`, and `flexBasis`.
   *
   * e.g: Say a node has 10px of padding and 10px of borders on all
   * sides and a defined `width` and `height` of 100px and 50px. Then the total
   * size of the node (content area + padding + border) would be 100px by 50px
   * under `boxSizing: border-box` and 120px by 70px under
   * `boxSizing: content-box`.
   */
  boxSizing?: 'border-box' | 'content-box',

  /** `zIndex` controls which components display on top of others.
   *  Normally, you don't use `zIndex`. Components render according to
   *  their order in the document tree, so later components draw over
   *  earlier ones. `zIndex` may be useful if you have animations or custom
   *  modal interfaces where you don't want this behavior.
   *
   *  It works like the CSS `z-index` property - components with a larger
   *  `zIndex` will render on top. Think of the z-direction like it's
   *  pointing from the phone into your eyeball.
   *  See https://developer.mozilla.org/en-US/docs/Web/CSS/z-index for
   *  more details.
   */
  zIndex?: number,

  /** `direction` specifies the directional flow of the user interface.
   *  The default is `inherit`, except for root node which will have
   *  value based on the current locale.
   *  See https://yogalayout.dev/docs/layout-direction
   *  for more details.
   *  @platform ios
   */
  direction?: 'inherit' | 'ltr' | 'rtl',

  /**
   * In React Native, gap works the same way it does in CSS.
   * If there are two or more children in a container, they will be separated from each other
   * by the value of the gap - but the children will not be separated from the edges of their parent container.
   * For horizontal gaps, use columnGap, for vertical gaps, use rowGap, and to apply both at the same time, it's gap.
   * When align-content or justify-content are set to space-between or space-around, the separation
   * between children may be larger than the gap value.
   * See https://developer.mozilla.org/en-US/docs/Web/CSS/gap for more details.
   */
  /**
   * CSS Grid track lists (css-grid-2 §7). Written as CSS, so the syntax that
   * works on the web works here:
   *
   *   gridTemplateColumns: 'repeat(auto-fill, minmax(120px, 1fr))'
   *   gridTemplateColumns: '100px 1fr 2fr'
   *   gridTemplateRows: 'repeat(3, minmax(60px, auto))'
   *
   * Supported sizing functions: <length>, <percentage>, <flex> (fr), auto,
   * max-content, minmax(), fit-content(), and repeat() including auto-fill
   * and auto-fit.
   *
   * Not yet supported: min-content as a MAXIMUM (it behaves as auto), named
   * grid lines, and grid-template-areas.
   */
  gridTemplateColumns?: number | string,
  gridTemplateRows?: number | string,
  /**
   * How auto-placed items flow (css-grid-2 §8.5). `column` fills down a
   * column before moving to the next; `dense` lets a later item backfill a
   * hole an earlier spanning item left behind.
   */
  /**
   * Named areas (css-grid-2 §7.3), written as the CSS rows:
   *
   *   gridTemplateAreas: '"header header" "sidebar main"'
   *
   * A `.` is a null cell. A ragged template, or a name that does not form a
   * rectangle, makes the whole declaration invalid and is ignored.
   */
  gridTemplateAreas?: string,
  /**
   * Places this item into a named area of its parent's template. A name the
   * template does not define falls back to automatic placement.
   */
  gridArea?: string,
  /**
   * The tie threshold for grid lanes placement (css-grid-3 §4.2). Candidate
   * positions within this distance of the shortest one count as equally good,
   * and tied positions fill in document order — which stops lanes that differ
   * by a pixel or two from filling out of order.
   *
   *   'normal'    1em (the initial value)
   *   16          a length in points
   *   '10%'       relative to the grid-axis content box
   *   'infinite'  every position ties, so items fill strictly in order
   */
  flowTolerance?: number | string,
  gridAutoFlow?: 'row' | 'row dense' | 'column' | 'column dense',
  /**
   * Sizes for implicit tracks — those created by items placed outside the
   * explicit grid (css-grid-2 §7.5).
   */
  gridAutoColumns?: number | string,
  gridAutoRows?: number | string,
  /**
   * Grid item placement (css-grid-2 §8): a line number, which may be
   * negative to count from the end, or `span <n>`.
   *
   *   gridColumnStart: 2          gridColumnEnd: -1
   *   gridColumnEnd: 'span 2'
   *
   * Line 0 is invalid and behaves as `auto`; a span below 1 clamps to 1.
   */
  gridColumnStart?: number | string,
  gridColumnEnd?: number | string,
  gridRowStart?: number | string,
  gridRowEnd?: number | string,
  /**
   * A flex or grid item's place in its container's order-modified document
   * order: items are laid out by ascending `order`, equal values in document
   * order. Ignored in block layout, as on the web.
   */
  order?: number,
  /**
   * Default in-track alignment for a grid container's items, on the inline
   * axis (css-align-3). `justifySelf` overrides it for one item.
   */
  justifyItems?: 'start' | 'end' | 'center' | 'stretch',
  justifySelf?: 'start' | 'end' | 'center' | 'stretch',
  rowGap?: number | string,
  columnGap?: number | string,
  gap?: number | string,
}>;

/**
 * These props can be used to dynamically generate shadows on views, images, text, etc.
 *
 * Because they are dynamically generated, they may cause performance regressions. Static
 * shadow image asset may be a better way to go for optimal performance.
 *
 * Shadow-related properties are not fully supported on Android.
 * To add a drop shadow to a view use the [`elevation` property](docs/viewstyleproptypes.html#elevation) (Android 5.0+).
 * To customize the color use the [`shadowColor` property](docs/shadow-props.html#shadowColor) (Android 9.0+).
 */
export type ____ShadowStyle_InternalCore = Readonly<{
  /**
   * Sets the drop shadow color
   * @platform ios
   */
  shadowColor?: ____ColorValue_Internal,
  /**
   * Sets the drop shadow offset
   * @platform ios
   */
  shadowOffset?: Readonly<{
    width?: number,
    height?: number,
  }>,
  /**
   * Sets the drop shadow opacity (multiplied by the color's alpha component)
   * @platform ios
   */
  shadowOpacity?: number,
  /**
   * Sets the drop shadow blur radius
   * @platform ios
   */
  shadowRadius?: number,
}>;

export type ____ShadowStyle_Internal = Readonly<{
  ...____ShadowStyle_InternalCore,
  ...____ShadowStyle_InternalOverrides,
}>;

export type FilterFunction =
  | {brightness: number | string}
  | {blur: number | string}
  | {contrast: number | string}
  | {grayscale: number | string}
  | {hueRotate: number | string}
  | {invert: number | string}
  | {opacity: number | string}
  | {saturate: number | string}
  | {sepia: number | string}
  | {dropShadow: DropShadowValue | string};

export type DropShadowValue = {
  offsetX: number | string,
  offsetY: number | string,
  standardDeviation?: number | string,
  color?: ____ColorValue_Internal,
};

type LinearGradientValue = {
  type: 'linear-gradient',
  // Angle or direction enums
  direction?: string,
  colorStops: ReadonlyArray<{
    color: ____ColorValue_Internal,
    positions?: ReadonlyArray<string>,
  }>,
};

type RadialExtent =
  'closest-corner' | 'closest-side' | 'farthest-corner' | 'farthest-side';
export type RadialGradientPosition =
  | {
      top: number | string,
      left: number | string,
    }
  | {
      top: number | string,
      right: number | string,
    }
  | {
      bottom: number | string,
      left: number | string,
    }
  | {
      bottom: number | string,
      right: number | string,
    };

export type RadialGradientShape = 'circle' | 'ellipse';
export type RadialGradientSize =
  | RadialExtent
  | {
      x: string | number,
      y: string | number,
    };

type RadialGradientValue = {
  type: 'radial-gradient',
  shape: RadialGradientShape,
  size: RadialGradientSize,
  position: RadialGradientPosition,
  colorStops: ReadonlyArray<{
    color: ____ColorValue_Internal,
    positions?: ReadonlyArray<string>,
  }>,
};

type ConicGradientValue = {
  type: 'conic-gradient',
  from?: string,
  position?: RadialGradientPosition,
  colorStops: ReadonlyArray<
    | {
        color: ____ColorValue_Internal,
        positions?: ReadonlyArray<string>,
      }
    | {
        color?: null,
        positions: Readonly<[string]>,
      },
  >,
};

type URLBackgroundImageValue = {
  type: 'url',
  uri: string | number,
};

export type GradientBackgroundImageValue =
  LinearGradientValue | RadialGradientValue | ConicGradientValue;

export type BackgroundImageValue =
  GradientBackgroundImageValue | URLBackgroundImageValue;

export type BackgroundSizeValue = {
  x: string | number,
  y: string | number,
};

export type BackgroundRepeatKeyword =
  'repeat' | 'space' | 'round' | 'no-repeat';

export type BackgroundPositionValue =
  | {
      top: number | string,
      left: number | string,
    }
  | {
      top: number | string,
      right: number | string,
    }
  | {
      bottom: number | string,
      left: number | string,
    }
  | {
      bottom: number | string,
      right: number | string,
    };

export type BackgroundRepeatValue = {
  x: BackgroundRepeatKeyword,
  y: BackgroundRepeatKeyword,
};

export type BoxShadowValue = {
  offsetX: number | string,
  offsetY: number | string,
  color?: ____ColorValue_Internal,
  blurRadius?: number | string,
  spreadDistance?: number | string,
  inset?: boolean,
};

type ____BlendMode_Internal =
  | 'normal'
  | 'multiply'
  | 'screen'
  | 'overlay'
  | 'darken'
  | 'lighten'
  | 'color-dodge'
  | 'color-burn'
  | 'hard-light'
  | 'soft-light'
  | 'difference'
  | 'exclusion'
  | 'hue'
  | 'saturation'
  | 'color'
  | 'luminosity'
  | 'plus-lighter';

/**
 * The properties CSS calls *inherited*: they are set on an element and apply to
 * every descendant that does not override them.
 *
 * They live on the VIEW style rather than the text style because that is where
 * they are set. `<View style={{fontSize: 20}}>` styles the text inside it, which
 * is the whole point of an inherited property, and `BaseViewProps` reads exactly
 * this list off any view. A `<Text>` still has them, because a TextStyle is a
 * ViewStyle.
 *
 * Keep this list in step with the `inherited*` props in `BaseViewProps.h`; a
 * property here that the native side does not read is silently ignored.
 */
export type ____InheritableTextStyle_Internal = Readonly<{
  /**
   * CSS Color HDR's `dynamic-range-limit`: how bright HDR content may draw.
   * Inherited. With `enableColorSpaces`.
   */
  dynamicRangeLimit?: 'no-limit' | 'constrained' | 'standard',
  /**
   * The CSS-wide shorthand that resets the properties above.
   *
   * Scoped to the inherited properties, which is why it lives with them:
   * `initial` drops to the initial value, `revert` rolls back to the
   * user-agent origin, and `unset`/`inherit` erase the cascaded value from
   * every origin — which for an inherited property means inherit, and is
   * therefore the author's switch for turning OFF a user-agent boundary such
   * as the one `<Text>` establishes.
   *
   * `inherit` resolves the same as `unset` here rather than being missing:
   * for inherited properties the two agree (css-cascade-4 §7.3).
   */
  all?: 'initial' | 'inherit' | 'unset' | 'revert',
  color?: ____ColorValue_Internal,
  fontFamily?: string,
  fontSize?: number,
  /**
   * A font size in `em`: a multiple of the inherited font size, as CSS
   * defines `em` (css-values-4 5.1.1). Resolved against the parent's computed
   * size, so it composes through nesting the way the web does. Use `fontSize`
   * for an absolute size.
   */
  fontSizeEm?: number,
  /**
   * A font size in `rem`: a multiple of the ROOT element's font size
   * (css-values-4 5.1.1). Unlike `fontSizeEm` it does not compound through
   * nesting — every `rem` in a tree names the same size, whatever it is nested
   * inside.
   *
   * On the root element itself there is no root above it to name, so the spec's
   * rule applies: `rem` there resolves against font-size's initial value, which
   * is the platform's body text size.
   */
  fontSizeRem?: number,
  fontStyle?: 'normal' | 'italic',
  /**
   * Specifies font weight. The values 'normal' and 'bold' are supported
   * for most fonts. Not all fonts have a variant for each of the numeric
   * values, in that case the closest one is chosen.
   */
  fontWeight?: ____FontWeight_Internal,
  fontVariant?: ____FontVariantArray_Internal | string,
  letterSpacing?: number,
  lineHeight?: number,
  textAlign?:
    'auto' | 'left' | 'right' | 'center' | 'justify' | 'start' | 'end',
  textTransform?: 'none' | 'capitalize' | 'uppercase' | 'lowercase',
}>;

export type ____ViewStyle_InternalBase = Readonly<{
  backfaceVisibility?: 'visible' | 'hidden',
  /**
   * `transition` (css-transitions-1), as the four longhands. When a declared
   * property's value changes, the renderer animates from the previous value —
   * off the JavaScript thread, driven by the platform display link, gated
   * behind `useSharedAnimatedBackend`. Comma-separated lists zip by index, and
   * shorter lists repeat, exactly as on the web.
   *
   * Transitionable so far: `opacity`, `background-color`, `border-color`,
   * `transform` (and `all`, meaning that set). Other property names are
   * accepted and ignored: the value still applies, immediately.
   */
  transitionProperty?: string,
  transitionDuration?: string | number,
  transitionDelay?: string | number,
  transitionTimingFunction?: string,
  /**
   * `animation` (css-animations-1), run by the same renderer engine as
   * transitions. `animationKeyframes` is a JSON string of pre-resolved stops
   * (`[{offset, opacity?, backgroundColor?, borderColor?, transform?}, ...]`)
   * — a CSS-in-JS style layer serializes its `@keyframes` rules into it.
   * Animatable properties match the transitionable set.
   */
  animationKeyframes?: string,
  animationDuration?: string | number,
  animationDelay?: string | number,
  animationTimingFunction?: string,
  animationIterationCount?: string | number,
  animationDirection?: 'normal' | 'reverse' | 'alternate' | 'alternate-reverse',
  animationFillMode?: 'none' | 'forwards' | 'backwards' | 'both',
  backgroundColor?: ____ColorValue_Internal,
  borderColor?: ____ColorValue_Internal,
  /**
   * On iOS 13+, it is possible to change the corner curve of borders.
   * @platform ios
   */
  borderCurve?: 'circular' | 'continuous',
  borderBottomColor?: ____ColorValue_Internal,
  borderEndColor?: ____ColorValue_Internal,
  borderLeftColor?: ____ColorValue_Internal,
  borderRightColor?: ____ColorValue_Internal,
  borderStartColor?: ____ColorValue_Internal,
  borderTopColor?: ____ColorValue_Internal,
  borderBlockColor?: ____ColorValue_Internal,
  borderBlockEndColor?: ____ColorValue_Internal,
  borderBlockStartColor?: ____ColorValue_Internal,
  borderInlineColor?: ____ColorValue_Internal,
  borderInlineEndColor?: ____ColorValue_Internal,
  borderInlineStartColor?: ____ColorValue_Internal,
  borderRadius?: number | string,
  borderBottomEndRadius?: number | string,
  borderBottomLeftRadius?: number | string,
  borderBottomRightRadius?: number | string,
  borderBottomStartRadius?: number | string,
  borderEndEndRadius?: number | string,
  borderEndStartRadius?: number | string,
  borderStartEndRadius?: number | string,
  borderStartStartRadius?: number | string,
  borderTopEndRadius?: number | string,
  borderTopLeftRadius?: number | string,
  borderTopRightRadius?: number | string,
  borderTopStartRadius?: number | string,
  borderStyle?: 'solid' | 'dotted' | 'dashed',
  borderWidth?: number,
  borderBottomWidth?: number,
  borderEndWidth?: number,
  borderLeftWidth?: number,
  borderRightWidth?: number,
  borderStartWidth?: number,
  borderTopWidth?: number,
  borderBlockWidth?: number,
  borderBlockEndWidth?: number,
  borderBlockStartWidth?: number,
  borderInlineWidth?: number,
  borderInlineEndWidth?: number,
  borderInlineStartWidth?: number,
  opacity?: number,
  outlineColor?: ____ColorValue_Internal,
  outlineOffset?: number,
  outlineStyle?: 'solid' | 'dotted' | 'dashed',
  outlineWidth?: number,
  /**
   * Sets the elevation of a view, using Android's underlying
   * [elevation API](https://developer.android.com/training/material/shadows-clipping.html#Elevation).
   * This adds a drop shadow to the item and affects z-order for overlapping views.
   * Only supported on Android 5.0+, has no effect on earlier versions.
   *
   * @platform android
   */
  elevation?: number,
  /**
   * Controls whether the View can be the target of touch events.
   */
  pointerEvents?: 'auto' | 'none' | 'box-none' | 'box-only',
  cursor?: CursorValue,
  boxShadow?: ReadonlyArray<BoxShadowValue> | string,
  filter?: ReadonlyArray<FilterFunction> | string,
  mixBlendMode?: ____BlendMode_Internal,
  backgroundImage?: ReadonlyArray<BackgroundImageValue> | string,
  experimental_backgroundImage?: ReadonlyArray<BackgroundImageValue> | string,
  backgroundSize?: ReadonlyArray<BackgroundSizeValue> | string,
  experimental_backgroundSize?: ReadonlyArray<BackgroundSizeValue> | string,
  backgroundPosition?: ReadonlyArray<BackgroundPositionValue> | string,
  experimental_backgroundPosition?:
    ReadonlyArray<BackgroundPositionValue> | string,
  backgroundRepeat?: ReadonlyArray<BackgroundRepeatValue> | string,
  experimental_backgroundRepeat?: ReadonlyArray<BackgroundRepeatValue> | string,
  isolation?: 'auto' | 'isolate',
  /**
   * `white-space` (css-text-3 §3). A shorthand over three independent
   * behaviours — whether segment breaks survive, whether runs of spaces and
   * tabs survive, and whether a line that does not fit wraps:
   *
   *     value          newlines    spaces/tabs   wraps
   *     normal         collapse    collapse      yes
   *     pre            preserve    preserve      no
   *     nowrap         collapse    collapse      no
   *     pre-wrap       preserve    preserve      yes
   *     pre-line       preserve    collapse      yes
   *     break-spaces   preserve    preserve      yes
   *
   * `break-spaces` behaves as `pre-wrap`; they differ only in whether a run of
   * preserved spaces at a wrap point hangs past the edge or wraps, and hanging
   * is what both platform text engines do.
   *
   * Applies to Views and to the text inside them. It has NO effect on
   * `<Text>`, on either platform: `<Text>` already preserves whitespace and
   * newlines as authored, and has no collapsing pass for `pre` to turn off.
   * Only the no-wrapping half would mean anything there, and it is not
   * implemented rather than implemented on one platform. A `<Text>` style
   * still accepts it, because a TextStyle is a ViewStyle, and there it is
   * ignored.
   *
   * Declared here, on the VIEW style, for that reason: it applies to the block
   * container, and `BaseViewProps` reads it as an inherited property
   * alongside `lineHeight` and `textAlign`.
   */
  whiteSpace?:
    'normal' | 'pre' | 'pre-wrap' | 'pre-line' | 'nowrap' | 'break-spaces',

  /**
   * `overflow-wrap` (css-text-3 §5.5): whether a run of characters with no
   * break opportunity may be broken to keep a line in its box, and whether
   * those breaks count in the text's min-content size. `break-word` breaks
   * only a line that would otherwise overflow and keeps the longest word as
   * the minimum; `anywhere` makes the widest glyph the minimum. Inherited,
   * declared on the view style like `whiteSpace`. `wordWrap` is its alias.
   */
  overflowWrap?: 'normal' | 'break-word' | 'anywhere',
  wordWrap?: 'normal' | 'break-word' | 'anywhere',
  /**
   * `text-overflow` and `line-clamp`, on the block that holds the text: an
   * ellipsis where one line of `nowrap` text is clipped, or at most this many
   * lines with an ellipsis on the last. Not inherited.
   */
  textOverflow?: 'clip' | 'ellipsis',
  lineClamp?: number,

  /**
   * Whether a box whose text WRAPS shrinks to its longest line instead of
   * standing at the width it was given.
   *
   * Shrink-to-fit takes `min(max-content, available)`, and max-content is the
   * whole run on one line — so once the text wraps the box IS the available
   * width, with whatever the last line did not use left empty inside it
   * (css-sizing-3 §5.2.2). That is what every browser does and it is right for
   * a paragraph in a column. It is wrong for anything shaped AROUND its text:
   * a chat balloon at a 280.67-point limit stands 280.67 points wide with 28
   * points of empty fill after the last word, where the platform's own balloon
   * is 252.62 — its longest line.
   *
   * So: an opt-in, and inherited like `white-space` and `line-height`, because
   * it is the same kind of property — it says how the run's lines relate to
   * the box around them. The box is never WIDER than it would otherwise be,
   * and the lines are the same lines: the run is measured at the full limit
   * and reports what it used.
   *
   * The name says `experimental_` because CSS has no property for it —
   * `fit-content` is the same clamp and `min-content` is the longest word.
   */
  experimental_hugsWrappedLines?: boolean,

  /**
   * The platform's own name for this text's ROLE, from which the platform
   * supplies the font.
   *
   * Not a size and not a weight, which is the point. `title1` or `headline` is
   * a question the OS answers with a whole font — size, weight, family and
   * leading together, and whatever else it attaches to that role in a later
   * release. A stylesheet that states 28pt semibold instead is copying today's
   * answer and will keep giving it after the platform has moved on.
   *
   * It supplies only what nothing else has decided: an explicit `fontSize` or
   * `fontWeight` still wins, so this is the initial value rather than an
   * override. Inherited like the other text properties here — the role belongs
   * to the element, and the text inside it is a run that has to receive it.
   *
   * ONE key for both platforms, resolved differently on each: iOS asks
   * `preferredFontForTextStyle:` for the same name, and Android maps it onto
   * Material's scale and asks the app's theme. The vocabulary is iOS's because
   * it is React Native's existing `dynamicTypeRamp`; the mapping to Material
   * lives on the Android side, where the two scales differ.
   *
   * A host that cannot resolve a role — a test host with neither UIKit nor an
   * Android theme — leaves the text at whatever else decided its size.
   */
  dynamicTypeRamp?:
    | 'caption2'
    | 'caption1'
    | 'footnote'
    | 'subheadline'
    | 'callout'
    | 'body'
    | 'headline'
    | 'title3'
    | 'title2'
    | 'title1'
    | 'largeTitle',

  /**
   * The `em` factor for this element's own font-size, used only where the text
   * role this element names resolves to nothing.
   *
   * A factor rather than a size, because `font-size: 2em` resolves against the
   * size the element INHERITED (css-values-4 §5.1.1) and only the renderer has
   * that. Sending the product meant sending `2 × root`, which is `rem`: right
   * for a heading at the top of a document and wrong for one inside anything
   * that had restyled its text.
   *
   * Separate from `fontSize` on purpose. An author writes `fontSize`, and a
   * user-agent value sitting in that property would beat the platform's role on
   * every device — so the sheet writes this instead and the renderer decides
   * which applies. That is what lets the sheet state a size unconditionally
   * rather than branching on which host it is running on.
   */
  uaFontSizeEm?: number,

  /**
   * The user-agent stylesheet's own font-weight, on the same condition as
   * `uaFontSizeEm`.
   *
   * Both platforms carry weight at the BOTTOM of their heading scale — every
   * iOS Title is regular — so the web's `bold` must not be stated outright, or
   * it would override the platform on exactly the elements a role exists to
   * style.
   */
  uaFontWeight?: ____FontWeight_Internal,

  /**
   * The `em` factor for this element's block margin, resolved by the renderer
   * against the font-size the element is actually drawn at.
   *
   * For the user-agent stylesheet, which is the only thing that writes it.
   * `h1 { margin-block: 0.67em }` cannot be multiplied out in JavaScript once
   * the size comes from the platform, because nothing in JavaScript knows what
   * `preferredFontForTextStyle:` is going to answer — so the factor travels and
   * the renderer finishes the multiplication.
   *
   * Separate from `marginBlock` on purpose: an author who states a margin
   * states `marginBlock`, and the renderer leaves this one alone when they
   * have. That is how a user-agent default gives way to an author's here.
   */
  uaMarginBlockEm?: number,

  /**
   * The same declaration stated in `rem` — resolved against the ROOT element's
   * font size instead of this element's own.
   *
   * `em` and `rem` differ only in which size they multiply, and an element
   * states one or the other. The renderer asserts against both being set,
   * because a declaration that meant both would have no answer.
   */
  uaMarginBlockRem?: number,
}>;

export type ____ViewStyle_InternalCore = Readonly<{
  ...$Exact<____InheritableTextStyle_Internal>,
  ...$Exact<____LayoutStyle_Internal>,
  ...$Exact<____ShadowStyle_Internal>,
  ...$Exact<____TransformStyle_Internal>,
  ...____ViewStyle_InternalBase,
}>;

/** @build-types emit-as-interface react-native-web compatibility */
export type ViewStyle = Readonly<{
  ...____ViewStyle_InternalCore,
  ...____ViewStyle_InternalOverrides,
}>;

export type FontStyleType = {
  fontFamily: string,
  fontWeight: ____FontWeight_Internal,
};

export type FontStyleMap = {
  ultraLight: FontStyleType,
  thin: FontStyleType,
  light: FontStyleType,
  regular: FontStyleType,
  medium: FontStyleType,
  semibold: FontStyleType,
  bold: FontStyleType,
  heavy: FontStyleType,
  black: FontStyleType,
};

export type ____FontWeight_Internal =
  | 'normal'
  | 'bold'
  | '100'
  | '200'
  | '300'
  | '400'
  | '500'
  | '600'
  | '700'
  | '800'
  | '900'
  | 100
  | 200
  | 300
  | 400
  | 500
  | 600
  | 700
  | 800
  | 900
  | 'ultralight'
  | 'thin'
  | 'light'
  | 'medium'
  | 'regular'
  | 'semibold'
  | 'condensedBold'
  | 'condensed'
  | 'heavy'
  | 'black';

export type ____FontVariant_Internal =
  | 'small-caps'
  | 'oldstyle-nums'
  | 'lining-nums'
  | 'tabular-nums'
  | 'common-ligatures'
  | 'no-common-ligatures'
  | 'discretionary-ligatures'
  | 'no-discretionary-ligatures'
  | 'historical-ligatures'
  | 'no-historical-ligatures'
  | 'contextual'
  | 'no-contextual'
  | 'proportional-nums'
  | 'stylistic-one'
  | 'stylistic-two'
  | 'stylistic-three'
  | 'stylistic-four'
  | 'stylistic-five'
  | 'stylistic-six'
  | 'stylistic-seven'
  | 'stylistic-eight'
  | 'stylistic-nine'
  | 'stylistic-ten'
  | 'stylistic-eleven'
  | 'stylistic-twelve'
  | 'stylistic-thirteen'
  | 'stylistic-fourteen'
  | 'stylistic-fifteen'
  | 'stylistic-sixteen'
  | 'stylistic-seventeen'
  | 'stylistic-eighteen'
  | 'stylistic-nineteen'
  | 'stylistic-twenty';

export type ____FontVariantArray_Internal =
  ReadonlyArray<____FontVariant_Internal>;

export type ____FontVariationSettings_Internal =
  string | Readonly<{[axis: string]: number}>;

type ____TextStyle_InternalBase = Readonly<{
  /**
   * Controls how wrapped text contributes its width to layout. `longest-line`
   * uses the width of the longest rendered line instead of the wrapping
   * constraint.
   *
   * @default `'auto'`
   */
  experimental_textWidthMode?: 'auto' | 'longest-line',
  /**
   * Specifies OpenType font variation axis values using CSS syntax or an
   * object keyed by four-character axis tags. An empty string or object resets
   * inherited variation settings. On Android, this requires API level 26 or
   * later.
   */
  fontVariationSettings?: ____FontVariationSettings_Internal,
  textShadowOffset?: Readonly<{
    width: number,
    height: number,
  }>,
  textShadowRadius?: number,
  textShadowColor?: ____ColorValue_Internal,
  textAlignVertical?: 'auto' | 'top' | 'bottom' | 'center',
  includeFontPadding?: boolean,
  textDecorationLine?:
    'none' | 'underline' | 'line-through' | 'underline line-through',
  textDecorationStyle?: 'solid' | 'double' | 'dotted' | 'dashed' | 'wavy',
  textDecorationColor?: ____ColorValue_Internal,
  userSelect?: 'auto' | 'text' | 'none' | 'contain' | 'all',
  writingDirection?: 'auto' | 'ltr' | 'rtl',
}>;

export type ____TextStyle_InternalCore = Readonly<{
  ...$Exact<ViewStyle>,
  ...____TextStyle_InternalBase,
}>;

/** @build-types emit-as-interface react-native-web compatibility */
export type TextStyle = Readonly<{
  ...____TextStyle_InternalCore,
  ...____TextStyle_InternalOverrides,
}>;

export type ____ImageStyle_InternalCore = Readonly<{
  ...$Exact<ViewStyle>,
  resizeMode?: ImageResizeMode,
  objectFit?: 'cover' | 'contain' | 'fill' | 'scale-down' | 'none',
  tintColor?: ____ColorValue_Internal,
  overlayColor?: ColorValue,
  overflow?: 'visible' | 'hidden',
}>;

/** @build-types emit-as-interface react-native-web compatibility */
export type ImageStyle = Readonly<{
  ...____ImageStyle_InternalCore,
  ...____ImageStyle_InternalOverrides,
}>;

export type ____DangerouslyImpreciseStyle_InternalCore = Readonly<{
  ...$Exact<TextStyle>,
  resizeMode?: ImageResizeMode,
  objectFit?: 'cover' | 'contain' | 'fill' | 'scale-down' | 'none',
  tintColor?: ____ColorValue_Internal,
  overlayColor?: ColorValue,
  dynamicRangeLimit?: 'no-limit' | 'constrained' | 'standard',
}>;

export type ____DangerouslyImpreciseStyle_Internal = Readonly<{
  ...____DangerouslyImpreciseStyle_InternalCore,
  ...____DangerouslyImpreciseStyle_InternalOverrides,
  ...
}>;

export type StyleProp<out T> =
  null | void | T | false | '' | ReadonlyArray<StyleProp<T>>;

export type ____DangerouslyImpreciseStyleProp_Internal = StyleProp<
  Partial<____DangerouslyImpreciseStyle_Internal>,
>;

export type ____DangerouslyImpreciseAnimatedStyleProp_Internal =
  WithAnimatedValue<StyleProp<Partial<____DangerouslyImpreciseStyle_Internal>>>;

export type ____ViewStyleProp_Internal = StyleProp<
  Readonly<Partial<ViewStyle>>,
>;
export type ____TextStyleProp_Internal = StyleProp<
  Readonly<Partial<TextStyle>>,
>;
export type ____ImageStyleProp_Internal = StyleProp<
  Readonly<Partial<ImageStyle>>,
>;

export type ____Styles_Internal = {
  readonly [key: string]: Partial<____DangerouslyImpreciseStyle_Internal>,
  ...
};

// A depth limiter, to avoid TS2589 in TypeScript. This and
// ____FlattenStyleProp_Helper should be considered internal.
type FlattenDepthLimiter = [void, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9];
type ____FlattenStyleProp_Helper<
  out TStyleProp extends StyleProp<unknown>,
  Depth extends Values<FlattenDepthLimiter> = 9,
> = Depth extends 0
  ? empty
  : TStyleProp extends null | void | false | ''
    ? empty // When TStyleProp is an array, recurse with decremented Depth
    : TStyleProp extends ReadonlyArray<infer V>
      ? ____FlattenStyleProp_Helper<
          V,
          // $FlowFixMe[incompatible-use]
          Depth extends number ? FlattenDepthLimiter[Depth] : 0,
        >
      : TStyleProp;

export type ____FlattenStyleProp_Internal<
  out TStyleProp extends StyleProp<unknown>,
> =
  ____FlattenStyleProp_Helper<TStyleProp> extends empty // $FlowFixMe[unclear-type]
    ? any
    : ____FlattenStyleProp_Helper<TStyleProp>;
