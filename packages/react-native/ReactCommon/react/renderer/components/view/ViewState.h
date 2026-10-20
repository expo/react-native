/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <vector>

#include <react/renderer/attributedstring/AttributedString.h>
#include <react/renderer/attributedstring/ParagraphAttributes.h>
#include <react/renderer/components/view/InlineAccessibilityContent.h>
#include <react/renderer/core/ReactPrimitives.h>
#include <react/renderer/graphics/DynamicRangeLimit.h>
#include <react/renderer/graphics/Rect.h>

#ifdef RN_SERIALIZABLE_STATE
#include <folly/dynamic.h>
#include <react/renderer/mapbuffer/MapBuffer.h>
#endif

namespace facebook::react {

class TextLayoutManager;

/*
 * State for the <View> component: the laid-out text runs of its anonymous
 * inline formatting contexts. Empty for Views
 * with no bare text content.
 */
class ViewState final {
 public:
  struct TextRun {
    AttributedString attributedString;
    InlineAccessibilityContent accessibilityContent;
    Rect frame;

    /*
     * The line limit and ellipsis the run was measured with, so the paint and
     * the hit-test lay it out the same way (`text-overflow`, `line-clamp`).
     */
    ParagraphAttributes paragraphAttributes;

    /*
     * Number of the View's mounted views that paint below this run, which is
     * where the mounting layer places the run's paint view among them (CSS
     * painting order), rather than drawing all text on top.
     */
    int documentOrder{0};

    /*
     * The anonymous box's tag for content runs, which keys the registry that
     * hands a run's measured layout over to the mounting layer; 0 for runs
     * that opt out of the handoff (outside list markers share their box's tag
     * with the content run and would collide, and their layouts are trivial).
     */
    Tag runTag{0};

    // Set when an anonymous run wraps a selectable virtual <Text> so the
    // owning View enables copy/selection even without `userSelect: 'text'`.
    bool isSelectable{false};

    bool operator==(const TextRun &other) const
    {
      return attributedString == other.attributedString && accessibilityContent == other.accessibilityContent &&
          frame == other.frame && paragraphAttributes == other.paragraphAttributes &&
          documentOrder == other.documentOrder && runTag == other.runTag && isSelectable == other.isSelectable;
    }
    bool operator!=(const TextRun &other) const
    {
      return !(*this == other);
    }
  };

  std::vector<TextRun> textRuns;

  /*
   * Connection to the platform text rendering infrastructure used to paint
   * the runs (mirrors ParagraphState::layoutManager).
   */
  std::weak_ptr<const TextLayoutManager> layoutManager;

  // The effective `dynamic-range-limit` of a View with an HDR color, for the
  // mounting layer to bound the layer's or the window's range with; empty for
  // a View without one
  std::optional<DynamicRangeLimit> dynamicRangeLimit{};

  ViewState() = default;
  ViewState(
      std::vector<TextRun> textRuns,
      std::weak_ptr<const TextLayoutManager> layoutManager,
      std::optional<DynamicRangeLimit> dynamicRangeLimit = std::nullopt)
      : textRuns(std::move(textRuns)), layoutManager(std::move(layoutManager)), dynamicRangeLimit(dynamicRangeLimit)
  {
  }

#ifdef RN_SERIALIZABLE_STATE
  /*
   * Android serializes Fabric state across JNI (RN_SERIALIZABLE_STATE). The text
   * runs are computed natively during layout (ViewShadowNode), never pushed back
   * from the Java layer, so reconstruction from `data` is a no-op that preserves
   * the previously computed runs. The runs reach the Java layer through
   * `getMapBuffer`, not through this dynamic payload.
   */
  ViewState(const ViewState &previousState, folly::dynamic /*data*/)
      : textRuns(previousState.textRuns),
        layoutManager(previousState.layoutManager),
        dynamicRangeLimit(previousState.dynamicRangeLimit)
  {
  }

  folly::dynamic getDynamic() const
  {
    return folly::dynamic::object();
  }

  /*
   * Serializes the text runs to a MapBuffer for the Android mounting layer to
   * paint. Top level:
   *   0 -> list of run MapBuffers.
   * Each run:
   *   0 attributedString (standard AttributedString MapBuffer, consumed by
   *     TextLayoutManager.getOrCreateSpannableForText),
   *   1..4 frame left/top/width/height in dips,
   *   5 documentOrder (paint order relative to mounted child views),
   *   6 list of accessibility leaves (`InlineAccessibilityContent`), each:
   *     0 kind, 1 tag, 2 label, 3 role, 4 hint, 5 language, 6 disabled,
   *     7 selected, 8 checked, 9 fragment indices, 10 live region, 11 busy,
   *     12 expanded (0 unset, 1 collapsed, 2 expanded), 13..15 value
   *     min/max/now and 16 value text when set, 17 actions (0 name, 1 label),
   *     18 attachment tags the leaf presents,
   *   7 tags of every inline attachment the run lays out.
   *     Both read by ReactViewManager.readInlineAccessibilityItems.
   *   8 maximum number of lines (0 for no limit) and 9 the ellipsize mode, in
   *     the enum's order, the run's paragraph attributes.
   */
  // Top-level key 1: the effective `dynamic-range-limit`, in the enum's order
  constexpr static MapBuffer::Key VS_KEY_DYNAMIC_RANGE_LIMIT = 1;

  MapBuffer getMapBuffer() const;
#endif
};

} // namespace facebook::react
