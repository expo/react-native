/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <react/renderer/attributedstring/ParagraphAttributes.h>

#include <memory>
#include <vector>

#include <react/renderer/attributedstring/AttributedString.h>
#include <react/renderer/core/LayoutMetrics.h>
#include <react/renderer/graphics/Rect.h>

namespace facebook::react {

class TextLayoutManager;
class ShadowNodeFamily;
struct LayoutContext;

/*
 * The placement of an atomic inline, such as an inline replaced element
 * (`<img>`), within an anonymous IFC box: the attachment's family (stable
 * across clones, so the owning View can match it back to its own child) and
 * the attachment frame relative to the box's content origin, as resolved by
 * the line layout.
 */
struct InlineAttachmentPlacement {
  const ShadowNodeFamily *family;
  Rect frame;
};

/*
 * Implemented by anonymous inline-formatting-context boxes so their containing
 * View can place and paint their contents without depending on the text
 * module, which implements them.
 */
class InlineTextContentAccessor {
 public:
  virtual ~InlineTextContentAccessor() = default;

  /*
   * `fontSizeMultiplier`: the accessibility font scale the content was
   * measured under (LayoutContext.fontSizeMultiplier). The published string
   * must carry it so it compares equal to — and renders identically to —
   * what measurement laid out.
   */
  virtual AttributedString getContentAttributedString(Float fontSizeMultiplier) const = 0;

  virtual std::shared_ptr<const TextLayoutManager> getContentTextLayoutManager() const = 0;

  // Resolved frames of this run's atomic inlines, so the owning View can
  // position each one at its place in the run's lines rather than at the box
  // origin.
  virtual std::vector<InlineAttachmentPlacement> getInlineAttachmentPlacements(
      const LayoutContext &layoutContext) const = 0;
  virtual const ParagraphAttributes &getContentParagraphAttributes() const = 0;
  virtual bool isContentSelectable() const
  {
    return false;
  }
  virtual void dispatchTextLayoutIfNeeded(const LayoutContext & /*layoutContext*/) const {}
};

} // namespace facebook::react
