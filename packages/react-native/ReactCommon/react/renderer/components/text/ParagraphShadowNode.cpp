/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "ParagraphShadowNode.h"
#include <react/renderer/components/view/CloneWithLayoutMetrics.h>

#include <react/renderer/components/text/TextMinContent.h>
#include <limits>
#include <optional>

#include <react/renderer/components/text/InlineElementMetrics.h>
#include <react/renderer/components/text/WhiteSpaceConstraints.h>

#include <cmath>

#include <react/debug/react_native_assert.h>
#include <react/featureflags/ReactNativeFeatureFlags.h>
#include <react/renderer/attributedstring/AttributedStringBox.h>
#include <react/renderer/components/view/ViewShadowNode.h>
#include <react/renderer/components/view/conversions.h>
#include <react/renderer/graphics/rounding.h>
#include <react/renderer/telemetry/TransactionTelemetry.h>
#include <react/renderer/textlayoutmanager/TextLayoutContext.h>
#include <react/utils/FloatComparison.h>

#include <react/renderer/components/text/ParagraphState.h>

#define assert_valid_size(size, layoutConstraints)  \
  react_native_assert(                              \
      (size).width + kDefaultEpsilon >=             \
          (layoutConstraints).minimumSize.width &&  \
      (size).width - kDefaultEpsilon <=             \
          (layoutConstraints).maximumSize.width &&  \
      (size).height + kDefaultEpsilon >=            \
          (layoutConstraints).minimumSize.height && \
      (size).height - kDefaultEpsilon <=            \
          (layoutConstraints).maximumSize.height)

namespace facebook::react {
using Content = ParagraphShadowNode::Content;

// NOLINTNEXTLINE(facebook-hte-CArray, modernize-avoid-c-arrays)
const char ParagraphComponentName[] = "Paragraph";

/* static */ ShadowNodeTraits ParagraphShadowNode::BaseTraits() {
  auto traits = ConcreteViewShadowNode::BaseTraits();
  traits.set(ShadowNodeTraits::Trait::LeafYogaNode);
  traits.set(ShadowNodeTraits::Trait::MeasurableYogaNode);
  traits.set(ShadowNodeTraits::Trait::BaselineYogaNode);
  // A paragraph folds the inherited text cascade beneath its own TextProps
  // (see getContent), so it is a cascade consumer.
  traits.set(ShadowNodeTraits::Trait::TextCascadeConsumer);
  // Root <Text>'s user-agent stylesheet declares `all: 'initial'`: old
  // React Native's "<Text> is a style boundary" contract, kept for
  // pixel-identical compatibility and expressed as the cascade's native UA
  // origin. Authored `all` resolves against this declaration in
  // BaseViewProps::isInheritanceBoundary — `unset`/`inherit` switch the
  // boundary off, `revert` rolls back to it. Nested <Text> renders as
  // virtual text (no ParagraphShadowNode), so the declaration reaches
  // exactly the roots.
  traits.set(ShadowNodeTraits::Trait::UACascadeBoundary);

#ifdef ANDROID
  // Unsetting `FormsStackingContext` trait is essential on Android where we
  // can't mount views inside `TextView`. `PreparedLayoutTextView` is a
  // `ViewGroup`, so inline views can be mounted inside of it and clipped.
  // T221699219: This should be removed when PreparedLayoutTextView is rolled
  // out.
  if (!ReactNativeFeatureFlags::enablePreparedTextLayout()) {
    traits.unset(ShadowNodeTraits::Trait::FormsStackingContext);
  }
#endif

  return traits;
}

void ParagraphShadowNode::initialize() noexcept {
#ifdef ANDROID
  if (getConcreteProps().isSelectable) {
    traits_.set(ShadowNodeTraits::Trait::KeyboardFocusable);
  }
#endif
}

ParagraphShadowNode::ParagraphShadowNode(
    const ShadowNodeFragment& fragment,
    const ShadowNodeFamily::Shared& family,
    ShadowNodeTraits traits)
    : ConcreteViewShadowNode(fragment, family, traits) {
  initialize();
}

ParagraphShadowNode::ParagraphShadowNode(
    const ShadowNode& sourceShadowNode,
    const ShadowNodeFragment& fragment)
    : ConcreteViewShadowNode(sourceShadowNode, fragment) {
  // A clone the configure pass later skips (unchanged cascade) must keep the
  // cascade its source was stamped with.
  inheritedCascade_ = static_cast<const ParagraphShadowNode&>(sourceShadowNode)
                          .inheritedCascade_;
  initialize();
  // A revision with neither new props nor new children (e.g. one Yoga cloned
  // because a sibling changed) renders the same content, so keep the
  // attributed string and the layouts measured for it instead of rebuilding
  // and re-measuring them. `getContent` drops both if the layout context they
  // were built for no longer matches.
  //
  // Content with attachments is not kept: they point at the children the
  // content was built from, and `layout` replaces those children with laid-out
  // clones, so in a later revision the pointers would outlive the nodes.
  if (fragment.props == nullptr && fragment.children == nullptr) {
    const auto& source =
        static_cast<const ParagraphShadowNode&>(sourceShadowNode);
    // The lines measured for the source describe the same content. A clone
    // with new props or children waits for its own layout, which a hidden
    // paragraph never gets.
    linesMeasurements_ = source.linesMeasurements_;
    if (source.content_.has_value() && source.content_->attachments.empty()) {
      content_ = source.content_;
      // A layout is later matched by its measured size alone (see
      // `findUsableLayout`). Text that fits its font size to the constraints
      // can measure the same under different constraints with a different
      // font size, so its layouts are not kept.
      //
      // Only the layout the source used is kept (`layout` drops the others).
      // Every layout holds a JNI global reference on Android, so carrying all
      // of them would let them pile up across revisions when only the
      // constraints change, until the global reference table overflows.
      if (!source.content_->paragraphAttributes.adjustsFontSizeToFit &&
          !source.measuredLayouts_.empty()) {
        measuredLayouts_.push_back(source.measuredLayouts_.back());
      }
    }
  }
}

bool ParagraphShadowNode::shouldNewRevisionDirtyMeasurement(
    const ShadowNode& /*sourceShadowNode*/,
    const ShadowNodeFragment& fragment) const {
  return fragment.props != nullptr;
}

LayoutDirection ParagraphShadowNode::resolvedLayoutDirection() const {
  return YGNodeLayoutGetDirection(&yogaNode_) == YGDirectionRTL
      ? LayoutDirection::RightToLeft
      : LayoutDirection::LeftToRight;
}

void ParagraphShadowNode::dropContentBuiltForAnotherContext(
    const LayoutContext& layoutContext) const {
  if (!content_.has_value()) {
    return;
  }
  const auto& baseTextAttributes =
      content_->attributedString.getBaseTextAttributes();
  // The content is built from this node's props and children, and it is only
  // carried over to revisions that have neither new props nor new children
  // (see the copy constructor). The only other inputs are the font size
  // multiplier from the layout context and the layout direction Yoga resolves
  // from the parent, and those can change without new props or children, so
  // they are the two things to check here.
  if (baseTextAttributes.fontSizeMultiplier !=
          layoutContext.fontSizeMultiplier ||
      baseTextAttributes.layoutDirection != resolvedLayoutDirection()) {
    content_.reset();
    measuredLayouts_.clear();
  }
}

const Content& ParagraphShadowNode::getContent(
    const LayoutContext& layoutContext) const {
  dropContentBuiltForAnotherContext(layoutContext);
  if (content_.has_value()) {
    return content_.value();
  }

  ensureUnsealed();

  auto textAttributes = TextAttributes::defaultTextAttributes();
  if (ReactNativeFeatureFlags::enableStringChildren() &&
      !getTraits().check(ShadowNodeTraits::Trait::InheritanceBoundary) &&
      inheritedCascade_ != nullptr) {
    // Web-like inheritance from ancestor elements. <Text> ships with
    // `all: 'initial'` in its user-agent style — the compatibility boundary,
    // in the web's own vocabulary — so a default <Text> never reaches here;
    // an authored `all: 'unset'` opts in.
    textAttributes = *inheritedCascade_;
  }
  textAttributes.fontSizeMultiplier = layoutContext.fontSizeMultiplier;
  textAttributes.apply(getConcreteProps().textAttributes);
  textAttributes.layoutDirection = resolvedLayoutDirection();
  auto attributedString = AttributedString{};
  auto attachments = Attachments{};
  buildAttributedString(textAttributes, *this, attributedString, attachments);
  attributedString.setBaseTextAttributes(textAttributes);

  content_ = Content{
      .attributedString = std::move(attributedString),
      .paragraphAttributes = getConcreteProps().paragraphAttributes,
      .attachments = std::move(attachments)};

  return content_.value();
}

Content ParagraphShadowNode::getContentWithMeasuredAttachments(
    const LayoutContext& layoutContext,
    const LayoutConstraints& layoutConstraints) const {
  auto content = getContent(layoutContext);

  if (content.attachments.empty()) {
    // Base case: No attachments, nothing to do.
    return content;
  }

  auto localLayoutConstraints = layoutConstraints;
  // Having enforced minimum size for text fragments doesn't make much sense.
  localLayoutConstraints.minimumSize = Size{0, 0};

  auto& fragments = content.attributedString.getFragments();

  for (const auto& attachment : content.attachments) {
    auto laytableShadowNode =
        dynamic_cast<const LayoutableShadowNode*>(attachment.shadowNode);

    if (laytableShadowNode == nullptr) {
      continue;
    }

    // A measurement root takes its min/max from the constraints, not from
    // its own style — see `constraintsHonoringOwnBounds` for the bug that
    // is. The zeroed minimum above stays right for the RUN; the attachment's
    // own stated bounds must survive it.
    auto size = laytableShadowNode->measure(
        layoutContext,
        constraintsHonoringOwnBounds(
            *attachment.shadowNode, localLayoutConstraints));

    // Rounding to *next* value on the pixel grid.
    size.width += 0.01f;
    size.height += 0.01f;
    size = roundToPixel<&ceil>(size, layoutContext.pointScaleFactor);

    auto fragmentLayoutMetrics = LayoutMetrics{};
    fragmentLayoutMetrics.pointScaleFactor = layoutContext.pointScaleFactor;
    fragmentLayoutMetrics.frame.size = size;
    fragments[attachment.fragmentIndex].parentShadowView.layoutMetrics =
        fragmentLayoutMetrics;
    // A View inside a `<Text>` has always sat on the line by its bottom edge,
    // and keeps doing so: that is the baseline of a box with no line boxes.
    fragments[attachment.fragmentIndex].atomicInlineBaseline = size.height;
  }

  return content;
}

void ParagraphShadowNode::setTextLayoutManager(
    std::shared_ptr<const TextLayoutManager> textLayoutManager) {
  ensureUnsealed();
  textLayoutManager_ = std::move(textLayoutManager);
}

template <typename ParagraphStateT>
void ParagraphShadowNode::updateStateIfNeeded(
    const Content& content,
    const MeasuredPreparedTextLayout& layout) {
  ensureUnsealed();

  auto& state = static_cast<const ParagraphStateT&>(getStateData());

  react_native_assert(textLayoutManager_);

  bool pointScaleFactorChanged =
      ReactNativeFeatureFlags::fixTextLayoutOnPixelDensityChange() &&
      state.measuredLayout.pointScaleFactor != layout.pointScaleFactor;

  if (!pointScaleFactorChanged &&
      state.measuredLayout.measurement.size == layout.measurement.size &&
      state.attributedString == content.attributedString &&
      state.paragraphAttributes == content.paragraphAttributes) {
    return;
  }

  setStateData(
      ParagraphStateT{
          content.attributedString,
          content.paragraphAttributes,
          textLayoutManager_,
          layout});
}

void ParagraphShadowNode::updateStateIfNeeded(const Content& content) {
  ensureUnsealed();

  auto& state = getStateData();

  react_native_assert(textLayoutManager_);
#ifdef ANDROID
  if (state.attributedString == content.attributedString) {
    return;
  }

  setStateData(
      ParagraphState{
          content.attributedString,
          content.paragraphAttributes,
          textLayoutManager_});
#else
  auto layoutSize = getLayoutMetrics().getContentFrame().size;
  if (state.attributedString == content.attributedString &&
      state.layoutSize == layoutSize) {
    return;
  }

  setStateData(
      ParagraphState{
          .attributedString = content.attributedString,
          .paragraphAttributes = content.paragraphAttributes,
          .layoutManager = textLayoutManager_,
          .layoutSize = layoutSize});
#endif
}

const MeasuredPreparedTextLayout* ParagraphShadowNode::findUsableLayout(
    Float pointScaleFactor) {
  const MeasuredPreparedTextLayout* ret = nullptr;

  if constexpr (TextLayoutManagerExtended::supportsPreparedTextLayout()) {
    // We consider the layout to be reusable, if our content measurement,
    // combined with padding/border (not snapped) exactly corresponds to the
    // measurement of the node, before layout rounding. We may not find a
    // compatible layout, such as if Yoga already knew the dimensions (an
    // exact width/height was given), or if our content measurement was
    // adjusted by a constraint (like min-size).
    auto expectedSize = rawContentSize();
    // Newest first, so that a layout measured for this revision wins over an
    // equally sized one carried over from a previous revision.
    for (auto it = measuredLayouts_.rbegin(); it != measuredLayouts_.rend();
         ++it) {
      const auto& prevLayout = **it;
      if (prevLayout.pointScaleFactor == pointScaleFactor &&
          floatEquality(
              prevLayout.measurement.size.width, expectedSize.width) &&
          floatEquality(
              prevLayout.measurement.size.height, expectedSize.height)) {
        ret = &prevLayout;
        break;
      }
    }
  }

  return ret;
}

Size ParagraphShadowNode::rawContentSize() {
  return Size{
      .width = YGNodeLayoutGetRawWidth(&yogaNode_) -
          layoutMetrics_.contentInsets.left -
          layoutMetrics_.contentInsets.right,
      .height = YGNodeLayoutGetRawHeight(&yogaNode_) -
          layoutMetrics_.contentInsets.top -
          layoutMetrics_.contentInsets.bottom};
}

#pragma mark - LayoutableShadowNode

Size ParagraphShadowNode::measureContent(
    const LayoutContext& layoutContext,
    const LayoutConstraints& outerLayoutConstraints) const {
  // Discard layouts prepared for content from a previous revision.
  dropContentBuiltForAnotherContext(layoutContext);

  // `white-space: nowrap` and `pre` mean the line breaker gets unbounded width
  // and the paragraph overflows instead of reflowing. Applied before the cache
  // key is taken, so a paragraph never serves a wrapped measurement to a
  // `nowrap` request or the reverse.
  const auto layoutConstraints = constraintsForWhiteSpace(
      getConcreteProps().inheritedWhiteSpace, outerLayoutConstraints);

  // Yoga's automatic-minimum probe (css-flexbox-1 §4.5) measures with no
  // width and expects a text's min-content: its longest unbreakable word, as
  // a browser's text engine answers. TextKit, Android's layout and the
  // deterministic measurer break a word that does not fit between its
  // characters instead, and a `<button>` in a tight row would wrap its label
  // one letter to a line. The answer is made here, where every platform's
  // paragraph and every inline run measures: the widest of the longest words,
  // each measured alone, and the height of the text wrapped to it.
  if (layoutConstraints.maximumSize.width <= 0) {
    if (auto minContent = measureMinContent(layoutContext, layoutConstraints)) {
      return *minContent;
    }
  }

  if constexpr (TextLayoutManagerExtended::supportsPreparedTextLayout()) {
    // Layouts carried over from a previous revision may have been prepared
    // at another pixel density, which they can't be reused for.
    for (const auto& layout : measuredLayouts_) {
      if (layout->layoutConstraints == layoutConstraints &&
          layout->pointScaleFactor == layoutContext.pointScaleFactor) {
        return layout->measurement.size;
      }
    }
  }

  auto content =
      getContentWithMeasuredAttachments(layoutContext, layoutConstraints);

  TextLayoutContext textLayoutContext{
      .pointScaleFactor = layoutContext.pointScaleFactor,
      .surfaceId = getSurfaceId(),
  };

  if constexpr (TextLayoutManagerExtended::supportsPreparedTextLayout()) {
    if (ReactNativeFeatureFlags::enablePreparedTextLayout()) {
      TextLayoutManagerExtended tme(*textLayoutManager_);

      auto preparedLayout = tme.prepareLayout(
          content.attributedString,
          content.paragraphAttributes,
          textLayoutContext,
          layoutConstraints);
      auto measurement = tme.measurePreparedLayout(
          preparedLayout, textLayoutContext, layoutConstraints);

      measuredLayouts_.push_back(
          std::make_shared<const MeasuredPreparedTextLayout>(
              MeasuredPreparedTextLayout{
                  .layoutConstraints = layoutConstraints,
                  .pointScaleFactor = layoutContext.pointScaleFactor,
                  .measurement = measurement,
                  // PreparedTextLayout is not trivially copyable on all
                  // platforms
                  // NOLINTNEXTLINE(performance-move-const-arg)
                  .preparedTextLayout = std::move(preparedLayout)}));
      assert_valid_size(measurement.size, layoutConstraints);
      return measurement.size;
    }
  }

  auto size = textLayoutManager_
                  ->measure(
                      AttributedStringBox{std::move(content.attributedString)},
                      content.paragraphAttributes,
                      textLayoutContext,
                      layoutConstraints)
                  .size;
  assert_valid_size(size, layoutConstraints);
  return size;
}

std::optional<Size> ParagraphShadowNode::measureMinContent(
    const LayoutContext& layoutContext,
    const LayoutConstraints& layoutConstraints) const {
  // The attachments are measured unbounded so each reserves its own width;
  // their boxes are words of the probe
  auto unbounded = layoutConstraints;
  unbounded.maximumSize.width = std::numeric_limits<Float>::infinity();
  auto content = getContentWithMeasuredAttachments(layoutContext, unbounded);
  TextLayoutContext textLayoutContext{
      .pointScaleFactor = layoutContext.pointScaleFactor,
      .surfaceId = getSurfaceId(),
  };
  return measureTextMinContent(
      *textLayoutManager_,
      content.attributedString,
      content.paragraphAttributes,
      textLayoutContext,
      layoutConstraints);
}

Float ParagraphShadowNode::lastLineBaseline(
    const LayoutContext& layoutContext,
    Size size) const {
  auto layoutMetrics = getLayoutMetrics();
  auto layoutConstraints =
      LayoutConstraints{size, size, layoutMetrics.layoutDirection};
  auto content =
      getContentWithMeasuredAttachments(layoutContext, layoutConstraints);

  if constexpr (TextLayoutManagerExtended::supportsLineMeasurement()) {
    auto lines = TextLayoutManagerExtended(*textLayoutManager_)
                     .measureLines(
                         AttributedStringBox{content.attributedString},
                         content.paragraphAttributes,
                         size);
    if (lines.empty()) {
      return 0;
    }
    const auto& line = lines.back();
    return line.frame.origin.y + line.ascender;
  } else {
    return baseline(layoutContext, size);
  }
}

Float ParagraphShadowNode::baseline(
    const LayoutContext& layoutContext,
    Size size) const {
  auto layoutMetrics = getLayoutMetrics();
  auto layoutConstraints =
      LayoutConstraints{size, size, layoutMetrics.layoutDirection};
  auto content =
      getContentWithMeasuredAttachments(layoutContext, layoutConstraints);

  AttributedStringBox attributedStringBox{std::move(content.attributedString)};

  if constexpr (TextLayoutManagerExtended::supportsLineMeasurement()) {
    auto lines =
        TextLayoutManagerExtended(*textLayoutManager_)
            .measureLines(
                attributedStringBox, content.paragraphAttributes, size);
    return LineMeasurement::baseline(lines);
  } else {
    LOG(WARNING)
        << "Baseline alignment is not supported by the current platform";
    return 0;
  }
}

void ParagraphShadowNode::layout(LayoutContext layoutContext) {
  ensureUnsealed();

  auto layoutMetrics = getLayoutMetrics();

  auto size = ReactNativeFeatureFlags::enablePreparedTextLayout()
      ? rawContentSize()
      : layoutMetrics.getContentFrame().size;

  LayoutConstraints layoutConstraints{
      .minimumSize = size,
      .maximumSize = size,
      .layoutDirection = layoutMetrics.layoutDirection};
  auto content =
      getContentWithMeasuredAttachments(layoutContext, layoutConstraints);

  // Content's attachment pointers borrow from this paragraph's children.
  // Keep that tree intact until every measurement and attachment layout has
  // finished. Build replacement paths separately, preserving each DOM family.
  auto paragraphShadowNode = this;
  auto paragraphOwningShadowNode = std::shared_ptr<ShadowNode>{};
  auto publishLayoutChildren = [&]() {
    if (paragraphShadowNode != this) {
      children_ = paragraphShadowNode->children_;
      // Publish content derived from the new tree as well. A sealed paragraph
      // can be measured again by an ancestor, so rebuild while still mutable
      // rather than leaving a cold cache that would require unsealing it.
      content_.reset();
      getContent(layoutContext);
    }
  };

  // Give nested inline elements (a nested `<Text>`, `<b>`, `<span>`) a real
  // box to report from `getBoundingClientRect()`. Nothing here feeds back into
  // measuring or painting, so authored `<Text>` keeps its layout.
  //
  // Only when there IS such an element: this is a second full text layout of
  // the whole paragraph, and most `<Text>` elements contain nothing but their
  // own string and have no box to report. The predicate is the same one the
  // anonymous-run path applies, and it is a scan of the fragments rather than
  // a layout.
  //
  // Behind the flag: upstream `<Text>` reports no per-element boxes, so an
  // app that has not opted into string children does not pay for them.
  if (ReactNativeFeatureFlags::enableStringChildren() &&
      hasStampableInlineElements(*this, content.attributedString)) {
    TextLayoutContext inlineMetricsContext{
        .pointScaleFactor = layoutContext.pointScaleFactor,
        .surfaceId = getSurfaceId(),
        .needsFragmentRects = true,
    };
    auto measurement = textLayoutManager_->measure(
        AttributedStringBox{content.attributedString},
        content.paragraphAttributes,
        inlineMetricsContext,
        layoutConstraints);
    auto pending = stampInlineElementMetrics(
        *this,
        content.attributedString,
        measurement.fragmentRects,
        layoutMetrics.contentInsets.left != 0 || layoutMetrics.contentInsets.top != 0
            ? Point{layoutMetrics.contentInsets.left, layoutMetrics.contentInsets.top}
            : Point{0, 0},
        layoutMetrics);

    // An element whose node is sealed cannot be stamped in place; it comes
    // back here to be applied by cloning the path to it, the same way
    // `ViewShadowNode` applies the ones from an anonymous run. Sealed is the
    // ordinary case — a node is unsealed only on the layout that follows its
    // own clone — so dropping these leaves a nested `<Text>` or `<b>`
    // reporting an all-zero box from `getBoundingClientRect()`.
    // One pass for all of them: `cloneTree` searches the subtree for its
    // family and rebuilds the spine down to it, so a call per element is
    // quadratic in the number of elements in the paragraph.
    LayoutMetricsByFamily stampsByFamily;
    for (const auto& stamp : pending) {
      stampsByFamily[stamp.family] = stamp.metrics;
    }
    if (!stampsByFamily.empty()) {
      auto replaced = cloneWithLayoutMetrics(*this, stampsByFamily);
      if (replaced != nullptr) {
        paragraphOwningShadowNode = std::move(replaced);
        paragraphShadowNode =
            static_cast<ParagraphShadowNode*>(paragraphOwningShadowNode.get());
      }
    }
  }

  auto measuredLayout = findUsableLayout(layoutContext.pointScaleFactor);

  if constexpr (
      TextLayoutManagerExtended::supportsPreparedTextLayout() &&
      std::is_constructible_v<
          ParagraphState,
          decltype(content.attributedString),
          decltype(content.paragraphAttributes),
          decltype(textLayoutManager_),
          decltype(*measuredLayout)>) {
    if (ReactNativeFeatureFlags::enablePreparedTextLayout()) {
      // We may not have a reusable layout, like if Yoga knew exact dimensions
      // for the paragraph. Measure now, if this is the case.
      // T223634461: This would ideally happen lazily, in case the view may be
      // culled
      if (measuredLayout == nullptr) {
        measureContent(layoutContext, layoutConstraints);
        measuredLayout = findUsableLayout(layoutContext.pointScaleFactor);
      }
      react_native_assert(measuredLayout);
      updateStateIfNeeded<ParagraphState>(content, *measuredLayout);

      // Only this layout can be reused by a later revision (see the copy
      // constructor), so drop the others measured for this one.
      std::erase_if(measuredLayouts_, [&](const auto& layout) {
        return layout.get() != measuredLayout;
      });

    } else if (ReactNativeFeatureFlags::fixTextLayoutOnPixelDensityChange()) {
      MeasuredPreparedTextLayout unpreparedLayout;
      unpreparedLayout.pointScaleFactor = layoutContext.pointScaleFactor;
      updateStateIfNeeded<ParagraphState>(content, unpreparedLayout);
    } else {
      updateStateIfNeeded(content);
    }
  } else {
    updateStateIfNeeded(content);
  }

  TextLayoutContext textLayoutContext{
      .pointScaleFactor = layoutContext.pointScaleFactor,
      .surfaceId = getSurfaceId(),
  };
  // The state update above already captured the attributed string and
  // nothing below reads it, so the box can take it instead of copying it.
  AttributedStringBox attributedStringBox{std::move(content.attributedString)};

  if (getConcreteProps().onTextLayout) {
    if constexpr (TextLayoutManagerExtended::supportsLineMeasurement()) {
      linesMeasurements_ = std::make_shared<const LinesMeasurements>(
          TextLayoutManagerExtended(*textLayoutManager_)
              .measureLines(
                  attributedStringBox, content.paragraphAttributes, size));
      getConcreteEventEmitter().onTextLayout(*linesMeasurements_);
    } else {
      LOG(WARNING) << "onTextLayout is not supported by the current platform";
    }
  }

  if (content.attachments.empty()) {
    // No attachments to layout.
    publishLayoutChildren();
    return;
  }

  // Only measure if attachments are not empty.
  auto measurement = (measuredLayout != nullptr)
      ? measuredLayout->measurement
      : textLayoutManager_->measure(
            attributedStringBox,
            content.paragraphAttributes,
            textLayoutContext,
            layoutConstraints);

  react_native_assert(
      content.attachments.size() == measurement.attachments.size());

  for (size_t i = 0; i < content.attachments.size(); i++) {
    auto& attachment = content.attachments.at(i);

    if (dynamic_cast<const LayoutableShadowNode*>(attachment.shadowNode) ==
        nullptr) {
      // Not a layoutable `ShadowNode`, no need to lay it out.
      continue;
    }

    auto clonedShadowNode = std::shared_ptr<ShadowNode>{};

    paragraphOwningShadowNode = paragraphShadowNode->cloneTree(
        attachment.shadowNode->getFamily(),
        [&](const ShadowNode& oldShadowNode) {
          clonedShadowNode = oldShadowNode.clone({});
          return clonedShadowNode;
        });
    paragraphShadowNode =
        static_cast<ParagraphShadowNode*>(paragraphOwningShadowNode.get());

    auto& layoutableShadowNode =
        dynamic_cast<LayoutableShadowNode&>(*clonedShadowNode);
    const auto& attachmentMeasurement = measurement.attachments[i];
    if (attachmentMeasurement.isClipped) {
      layoutableShadowNode.setLayoutMetrics(
          LayoutMetrics{.frame = {}, .displayType = DisplayType::None});
      continue;
    }

    auto attachmentFrame = attachmentMeasurement.frame;
    attachmentFrame.origin.x += layoutMetrics.contentInsets.left;
    attachmentFrame.origin.y += layoutMetrics.contentInsets.top;

    auto attachmentSize = roundToPixel<&ceil>(
        attachmentFrame.size, layoutMetrics.pointScaleFactor);
    auto attachmentOrigin = roundToPixel<&round>(
        attachmentFrame.origin, layoutMetrics.pointScaleFactor);
    auto attachmentLayoutContext = layoutContext;
    auto attachmentLayoutConstrains = LayoutConstraints{
        attachmentSize, attachmentSize, layoutConstraints.layoutDirection};

    // Laying out the `ShadowNode` and the subtree starting from it.
    layoutableShadowNode.layoutTree(
        attachmentLayoutContext, attachmentLayoutConstrains);

    // Altering the origin of the `ShadowNode` (which is defined by text
    // layout, not by internal styles and state).
    auto attachmentLayoutMetrics = layoutableShadowNode.getLayoutMetrics();
    attachmentLayoutMetrics.frame.origin = attachmentOrigin;
    layoutableShadowNode.setLayoutMetrics(attachmentLayoutMetrics);
  }

  publishLayoutChildren();
}

} // namespace facebook::react
