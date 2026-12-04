/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "YogaLayoutableShadowNode.h"

#include <react/renderer/components/view/InlineTextContentAccessor.h>
#include <react/renderer/components/view/ViewPropsOf.h>

#include <cxxreact/TraceSection.h>
#include <folly/container/small_vector.h>
#include <glog/logging.h>
#include <logger/react_native_log.h>
#include <react/debug/flags.h>
#include <react/debug/react_native_assert.h>
#include <react/featureflags/ReactNativeFeatureFlags.h>
#include <react/renderer/components/view/BaseViewProps.h>
#include <react/renderer/components/view/ElementBoxShadowNode.h>
#include <react/renderer/components/view/LayoutConformanceShadowNode.h>
#include <react/renderer/components/view/ListStyle.h>
#include <react/renderer/components/view/ViewProps.h>
#include <react/renderer/components/view/conversions.h>
#include <react/renderer/core/ComponentDescriptor.h>
#include <react/renderer/core/LayoutConstraints.h>
#include <react/renderer/core/LayoutContext.h>
#include <react/renderer/debug/DebugStringConvertibleItem.h>
#include <react/renderer/dom/NodeNameProvider.h>
#include <react/utils/FloatComparison.h>
#include <yoga/Yoga.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <string_view>

namespace facebook::react {

namespace {
/*
 * The factor the text beside a relative LENGTH is actually drawn at.
 *
 * The reader's text-size setting belongs to the device, not to any element, so
 * it arrives on the layout context and this is all there is to it.
 *
 * `allowFontScaling` and `maxFontSizeMultiplier` would narrow it — an element
 * that opts out of scaling must not grow a margin past text that stopped
 * growing — but both are `<Text>` properties and neither reaches the element
 * cascade, so nothing here could read them today except as code that never
 * runs. If they are ever cascaded, this function is where they belong.
 */
Float usedFontScale(Float contextMultiplier) {
  return (!std::isnan(contextMultiplier) && contextMultiplier > 0)
      ? contextMultiplier
      : 1.0f;
}
} // namespace

static int FabricDefaultYogaLog(
    const YGConfigConstRef /*unused*/,
    const YGNodeConstRef /*unused*/,
    YGLogLevel level,
    const char* format,
    va_list args) {
  va_list args_copy;
  va_copy(args_copy, args);

  // Adding 1 to add space for terminating null character.
  int size_s = vsnprintf(nullptr, 0, format, args);
  auto size = static_cast<size_t>(size_s);
  std::vector<char> buffer(size);

  vsnprintf(buffer.data(), size, format, args_copy);
  switch (level) {
    case YGLogLevelError:
      react_native_log_error(buffer.data());
      break;
    case YGLogLevelFatal:
      react_native_log_fatal(buffer.data());
      break;
    case YGLogLevelWarn:
      react_native_log_warn(buffer.data());
      break;
    case YGLogLevelInfo:
    case YGLogLevelDebug:
    case YGLogLevelVerbose:
    default:
      react_native_log_info(buffer.data());
  }

  return size_s;
}

constinit thread_local LayoutContext threadLocalLayoutContext;

/*
 * The text attributes a node starts from when no ancestor has set any.
 *
 * The defaults come from `TextAttributes::defaultTextAttributes()`, the same
 * place `<Text>` takes them from, which keeps `<View>{'hi'}</View>` and
 * `<View><Text>hi</Text></View>` the same size.
 */
const std::shared_ptr<const TextAttributes>&
YogaLayoutableShadowNode::defaultCascadeTextAttributes() {
  static const auto instance = [] {
    auto initial = TextAttributes::defaultTextAttributes();
    // `color`'s initial value is `CanvasText` (css-color-4 §3.1): the colour
    // the platform draws text in by default, which follows the appearance.
    // Left unset so each platform resolves it where it draws — `labelColor` on
    // iOS, the theme's `textColorPrimary` on Android — instead of freezing a
    // colour here. `<Text>` does not start from these values: its own
    // defaults keep React Native's black.
    initial.foregroundColor = {};
    return std::make_shared<const TextAttributes>(std::move(initial));
  }();
  return instance;
}

// Whether the inheritable text props that feed the element-tree cascade
// differ between two revisions of a View's props.
// A change here must re-run the cascade into descendant IFCs even though none
// of these keys is a Yoga layout style. Extend this as the inherited set
// grows.
static bool inheritableTextPropsDiffer(
    const BaseViewProps& a,
    const BaseViewProps& b) {
  // Toggling an inheritance boundary rewires what the whole subtree inherits.
  if (a.cascadeReset != b.cascadeReset) {
    return true;
  }
  if (a.inheritedColor != b.inheritedColor ||
      a.inheritedFontFamily != b.inheritedFontFamily ||
      a.inheritedFontWeight != b.inheritedFontWeight ||
      a.inheritedFontStyle != b.inheritedFontStyle ||
      a.inheritedFontVariant != b.inheritedFontVariant ||
      a.inheritedTextAlign != b.inheritedTextAlign ||
      a.inheritedTextTransform != b.inheritedTextTransform ||
      a.inheritedWhiteSpace != b.inheritedWhiteSpace ||
      a.inheritedDynamicTypeRamp != b.inheritedDynamicTypeRamp ||
      a.inheritedDynamicRangeLimit != b.inheritedDynamicRangeLimit) {
    return true;
  }
  // NaN-aware compares for the optional-by-NaN Float props.
  const std::pair<Float, Float> floatPairs[] = {
      {a.inheritedFontSize, b.inheritedFontSize},
      {a.inheritedFontSizeEm, b.inheritedFontSizeEm},
      {a.inheritedFontSizeRem, b.inheritedFontSizeRem},
      {a.inheritedLetterSpacing, b.inheritedLetterSpacing},
      {a.inheritedLineHeight, b.inheritedLineHeight}};
  for (const auto& [x, y] : floatPairs) {
    const bool xNan = std::isnan(x);
    const bool yNan = std::isnan(y);
    if (xNan || yNan) {
      if (xNan != yNan) {
        return true;
      }
    } else if (x != y) {
      return true;
    }
  }
  return false;
}

// Whether `child` is an inline-level box (`display:'inline'`, neither
// absolutely positioned nor floated) — the union of atomic inline boxes and
// span-like inline flow content. Defined with the other classification
// predicates below.
static bool isInlineLevelBox(const ShadowNode& child);

// Whether the author's own `display` makes `child` block-level regardless of
// its UA default (css-display-3 §2's blockification, from the other
// direction): `display: 'block'` on an element whose trait says inline takes
// it out of inline flow.
static bool authorDisplayBlockifies(const ShadowNode& child);

// Every clone gets its own Yoga config, and `setConfig()` re-aligns the
// layout's `configVersion` with it, so that field says nothing about whether
// two nodes carry the same layout. Everything else has to match.
static bool hasSameLayoutResults(
    const yoga::Node& yogaNode,
    const yoga::Node& otherYogaNode) {
  auto layout = yogaNode.getLayout();
  layout.configVersion = otherYogaNode.getLayout().configVersion;
  return layout == otherYogaNode.getLayout();
}

YogaLayoutableShadowNode::YogaLayoutableShadowNode(
    const ShadowNodeFragment& fragment,
    const ShadowNodeFamily::Shared& family,
    ShadowNodeTraits traits)
    : LayoutableShadowNode(fragment, family, traits),
      yogaConfig_(FabricDefaultYogaLog),
      yogaNode_(&initializeYogaConfig(yogaConfig_)) {
  traits_.set(ShadowNodeTraits::Trait::YogaLayoutableKind);
  YGNodeSetContext(&yogaNode_, this);

  if (getTraits().check(ShadowNodeTraits::Trait::MeasurableYogaNode)) {
    react_native_assert(
        getTraits().check(ShadowNodeTraits::Trait::LeafYogaNode));

    YGNodeSetMeasureFunc(&yogaNode_, yogaNodeMeasureCallbackConnector);
  }

  if (getTraits().check(ShadowNodeTraits::Trait::BaselineYogaNode)) {
    YGNodeSetBaselineFunc(
        &yogaNode_,
        YogaLayoutableShadowNode::yogaNodeBaselineCallbackConnector);
  }

  updateYogaProps();
  updateYogaChildren();

  // Asked once per node construction, so both halves are kept cheap: the
  // boundary query is a virtual on Props rather than an RTTI cast, and the
  // trait check runs first because a node that is neither a user-agent
  // boundary nor carrying an `all` declaration is the overwhelming majority.
  if (props_ != nullptr &&
      props_->isInheritanceBoundary(
          getTraits().check(ShadowNodeTraits::Trait::UACascadeBoundary)) &&
      ReactNativeFeatureFlags::enableStringChildren()) {
    traits_.set(ShadowNodeTraits::Trait::InheritanceBoundary);
  }

  ensureConsistency();
}

YogaLayoutableShadowNode::YogaLayoutableShadowNode(
    const ShadowNode& sourceShadowNode,
    const ShadowNodeFragment& fragment)
    : LayoutableShadowNode(sourceShadowNode, fragment),
      yogaConfig_(FabricDefaultYogaLog),
      yogaNode_(
          static_cast<const YogaLayoutableShadowNode&>(sourceShadowNode)
              .yogaNode_),
      // The cascade has to survive cloning. `measure()` lays out a CLONE, so
      // without this an atomic inline measured its own text with default
      // attributes — a 15pt cascade came out at the 14pt default, which is
      // both the wrong glyph size and the wrong baseline to align by.
      receivedTextAttributes_(
          static_cast<const YogaLayoutableShadowNode&>(sourceShadowNode)
              .receivedTextAttributes_),
      yogaChildrenNeedInlineRebuild_(
          static_cast<const YogaLayoutableShadowNode&>(sourceShadowNode)
              .yogaChildrenNeedInlineRebuild_) {
  // Note, cloned `yoga::Node` instance (copied using copy-constructor)
  // inherits dirty flag, measure function, and other properties being set
  // originally in the `YogaLayoutableShadowNode` constructor above.
  react_native_assert(
      YGNodeIsDirty(
          &static_cast<const YogaLayoutableShadowNode&>(sourceShadowNode)
               .yogaNode_) == YGNodeIsDirty(&yogaNode_) &&
      "Yoga node must inherit dirty flag.");
  if (!getTraits().check(ShadowNodeTraits::Trait::LeafYogaNode) &&
      !fragment.children) {
    // Children unchanged: copy the filtered list directly from the source,
    // skipping per-child dynamic_pointer_cast. When fragment.children is set,
    // updateYogaChildren() below rebuilds the vector from the new children
    // list — populating it here would be immediately discarded.
    yogaLayoutableChildren_ =
        static_cast<const YogaLayoutableShadowNode&>(sourceShadowNode)
            .yogaLayoutableChildren_;
  }

  YGConfigConstRef previousConfig =
      &static_cast<const YogaLayoutableShadowNode&>(sourceShadowNode)
           .yogaConfig_;

  // An unowned source can be appended and laid out again after this clone is
  // committed (React does this when it shows a hidden subtree again), so it
  // must not keep owning the children it now shares with this clone.
  auto& sourceYogaNode =
      static_cast<const YogaLayoutableShadowNode&>(sourceShadowNode).yogaNode_;
  if (YGNodeGetOwner(&sourceYogaNode) == nullptr) {
    updateYogaChildrenOwnersIfNeeded(sourceYogaNode);
  }

  YGNodeSetContext(&yogaNode_, this);
  yogaNode_.setOwner(nullptr);
  YGNodeSetConfig(
      &yogaNode_, &initializeYogaConfig(yogaConfig_, previousConfig));
  updateYogaChildrenOwnersIfNeeded(yogaNode_);

  // We do not need to reconfigure this subtree before the next layout pass if
  // the previous node with the same props and children has already been
  // configured.
  if (!fragment.props && !fragment.children) {
    yogaTreeHasBeenConfigured_ =
        static_cast<const YogaLayoutableShadowNode&>(sourceShadowNode)
            .yogaTreeHasBeenConfigured_;
  }

  /*
   * And WHICH ENVIRONMENT this node's own `env()`s were resolved against, which
   * a clone must inherit or it can never be skipped again.
   *
   * `environmentGeneration_` is what `configureYogaTree`'s skip asks each child
   * — "were you configured against the environment we are in now?" — and it was
   * default-initialised to zero on every clone. So: a node is configured and
   * records generation N; anything clones it (the ownership adoption below is
   * the common one, and it clones every child of a cloned parent); the clone
   * says zero; the next pass refuses to skip it, configures it, and clones it
   * again. A cycle that sustains itself and costs the whole subtree every
   * commit.
   *
   * Measured at thirty thousand messages, appending one: of ~450,000 refusals
   * to skip, 416,508 were this one and every other cause was ZERO —
   *
   *     WHY configured=33492 cascade=0 scale=0 font=0 rtl=0 env=416508 errata=0
   *
   * — and 122,793 children were then cloned to take ownership, which is what
   * destroyed structural sharing for `progressState`, the commit hooks and the
   * layout walk alike.
   *
   * The condition is `!fragment.props` and NOT the pair above it, because this
   * records something about THIS node's own props rather than about its
   * subtree: new props have not had their `env()` dependencies resolved, so a
   * clone that replaces them must go back to zero and be resolved again. New
   * CHILDREN say nothing about this node's own `env()`s.
   */
  if (!fragment.props) {
    environmentGeneration_ =
        static_cast<const YogaLayoutableShadowNode&>(sourceShadowNode)
            .environmentGeneration_;
  }

  if (fragment.props) {
    updateYogaProps();
    const auto* before = viewPropsOf(sourceShadowNode);
    const auto* after = viewPropsOf(*this);
    if (before != nullptr && after != nullptr &&
        before->environmentSafeAreaInsets() !=
            after->environmentSafeAreaInsets()) {
      // The declaration can change every descendant's env() without changing
      // this node's own Yoga style. Ensure layout visits the new environment.
      yogaNode_.markDirtyAndPropagate();
    }
  }

  // Inheritable text props (the `color`/`fontSize` cascade) touch no Yoga
  // style, so a change to them alone would not dirty layout — yet descendant
  // anonymous IFC boxes must re-measure and re-cascade. Dirty this node so a
  // layout pass runs and `configureYogaTree` re-propagates the cascade. The
  // dirty flag is picked up by the parent's `updateYogaChildren` (which
  // compares child dirtiness) and propagated to the surface root, so
  // `layoutIfNeeded` actually runs the pass.
  if (ReactNativeFeatureFlags::enableStringChildren() && fragment.props) {
    const auto* oldProps = viewPropsOf(sourceShadowNode);
    const auto* newProps = viewPropsOf(*this);
    if (newProps != nullptr) {
      // The boundary is a per-node fact resolved from the authored `all` and
      // the element's UA declaration (UACascadeBoundary rides along in the
      // traits copied from the source revision, immutable per class); keep
      // the resolved trait in sync on the revision that changed props.
      if (newProps->isInheritanceBoundary(
              getTraits().check(ShadowNodeTraits::Trait::UACascadeBoundary))) {
        traits_.set(ShadowNodeTraits::Trait::InheritanceBoundary);
      } else {
        traits_.unset(ShadowNodeTraits::Trait::InheritanceBoundary);
      }
    }
    // One-load fast path: when neither revision sets any inheritable text
    // prop or boundary — almost every View — nothing can differ. And when
    // something does differ, dirty only if some descendant text actually
    // DEPENDS on this node's cascade; with no dependents there is no observer,
    // and the whole subtree walk the dirtying would cause is skipped.
    if (oldProps != nullptr && newProps != nullptr &&
        (oldProps->hasInheritedTextProps || newProps->hasInheritedTextProps ||
         oldProps->cascadeReset != newProps->cascadeReset) &&
        getTraits().check(
            ShadowNodeTraits::Trait::SubtreeHasCascadeDependents) &&
        inheritableTextPropsDiffer(*oldProps, *newProps)) {
      yogaNode_.setDirty(true);
    }
  }

  if (fragment.children) {
    /*
     * A clone that REPLACES children rebuilds only those children.
     *
     * `cloneMultipleRecursive` copies the parent's children vector and swaps
     * the one entry on the path to an animated node, so the new list has the
     * same size and differs in a handful of places. `updateYogaChildren()`
     * cannot know that: it scans every child for foreign yoga owners, detaches
     * the whole list, and rebuilds it — three passes over every sibling to
     * change one of them.
     *
     * Nothing notices until the siblings are many and the caller is an
     * animation. `AnimationBackend` commits the shadow tree on EVERY FRAME, so
     * a native-driven animation inside a large container pays those passes
     * 120 times a second and its cost scales with how many siblings the
     * animated node happens to have. Measured on a chat transcript holding
     * 100,000 mounted rows: a 745ms send animation took 6,061ms, with
     * `updateYogaChildren` accounting for 1,285 of the 1,336 samples inside
     * the clone.
     *
     * A list that is the same length and differs only by replacement is
     * exactly what `replaceChild` is for, and it keeps the yoga tree correct
     * one child at a time. The scan is a plain pointer compare — no refcounts,
     * no yoga work — so the fast path stays cheap even when it fails.
     *
     * Deliberately NOT taken when this node owns anonymous text boxes: those
     * are generated FROM the children, so a replacement can change which runs
     * exist and the full rebuild is the only thing that gets it right.
     */
    const auto& sourceNode =
        static_cast<const YogaLayoutableShadowNode&>(sourceShadowNode);
    const auto& oldChildren = sourceNode.getChildren();
    const auto& newChildren = getChildren();
    bool replacedInPlace = false;
    const bool inlineLayoutEnabled =
        ReactNativeFeatureFlags::enableStringChildren() &&
        getAnonymousTextContentFactory() != nullptr;
    if (sourceNode.anonymousTextContentChildren_.empty() &&
        !getTraits().check(ShadowNodeTraits::Trait::LeafYogaNode) &&
        oldChildren.size() == newChildren.size() &&
        // Indices into `children_` and `yogaLayoutableChildren_` only line up
        // when nothing has been filtered out of the latter.
        sourceNode.yogaLayoutableChildren_.size() == oldChildren.size() &&
        sourceNode.yogaLayoutableChildren_.size() ==
            YGNodeGetChildCount(&yogaNode_)) {
      replacedInPlace = true;
      for (size_t i = 0; i < newChildren.size(); i++) {
        if (oldChildren[i] == newChildren[i]) {
          continue;
        }
        // Both sides must be layoutable for `replaceChild` to keep the yoga
        // list in step; anything else changes the SHAPE and wants the rebuild.
        const auto* newLayoutable =
            YogaLayoutableShadowNode::asYogaLayoutable(*newChildren[i]);
        if (YogaLayoutableShadowNode::asYogaLayoutable(*oldChildren[i]) ==
                nullptr ||
            newLayoutable == nullptr) {
          replacedInPlace = false;
          break;
        }
        // Leave a child another node already owns to the rebuild, which
        // clones it (`adoptYogaChild`). Commit branching and the shared
        // animated backend both reach here with such a child, and adopting it
        // in place failed the ownership assertion below.
        if (YGNodeGetOwner(&newLayoutable->yogaNode_) != nullptr) {
          replacedInPlace = false;
          break;
        }
        // Leave a child that became inline-level, or stopped being one, to
        // the rebuild, which builds the runs it joins or leaves. In place, a
        // box restyled to `display: inline-flex` as its parent was cloned
        // stayed a block child and filled its container's width.
        if (inlineLayoutEnabled &&
            isInlineLevelContent(*oldChildren[i]) !=
                isInlineLevelContent(*newChildren[i])) {
          replacedInPlace = false;
          break;
        }
      }
    }
    if (replacedInPlace) {
      /*
       * The YOGA side only. `replaceChild` would route through
       * `ShadowNode::replaceChild`, which calls `cloneChildrenIfShared()` and
       * copies the whole children vector back — the very cost being avoided —
       * to write a child that `children_` already holds, because it came in
       * on the fragment.
       */
      yogaLayoutableChildren_ = sourceNode.yogaLayoutableChildren_;
      bool isClean = !yogaNode_.isDirty();
      const bool isHidden = yogaNode_.style().display() == yoga::Display::None;
      for (size_t i = 0; i < newChildren.size(); i++) {
        if (oldChildren[i] == newChildren[i]) {
          continue;
        }
        auto& newLayoutable = const_cast<YogaLayoutableShadowNode&>(
            *YogaLayoutableShadowNode::asYogaLayoutable(*newChildren[i]));
        // A fresh clone owns no parent yet; anything else is a node from
        // another tree and must not be adopted here.
        react_native_assert(
            YGNodeGetOwner(&newLayoutable.yogaNode_) == nullptr);
        const auto& oldYogaChild = yogaLayoutableChildren_[i]->yogaNode_;
        auto& newYogaChild = newLayoutable.yogaNode_;
        if (isClean && !isHidden) {
          isClean = !newYogaChild.isDirty() &&
              newYogaChild.style() == oldYogaChild.style() &&
              hasSameLayoutResults(newYogaChild, oldYogaChild);
        }
        newYogaChild.setOwner(&yogaNode_);
        yogaNode_.replaceChild(&newYogaChild, i);
        yogaLayoutableChildren_[i] =
            std::static_pointer_cast<const YogaLayoutableShadowNode>(
                newChildren[i]);
      }
      yogaNode_.setDirty(!isClean);
      updateCascadeDependentsTrait();
    } else {
      updateYogaChildren();
    }
  } else if (!fragment.props &&
             !static_cast<const YogaLayoutableShadowNode&>(sourceShadowNode)
                  .anonymousTextContentChildren_.empty()) {
    const auto& source =
        static_cast<const YogaLayoutableShadowNode&>(sourceShadowNode);
    // An exact clone may be created during absolute layout, after Yoga laid
    // out the in-flow runs. Give it its own boxes with the same measurements.
    measuresOwnInlineRun_ = source.measuresOwnInlineRun_;
    anonymousTextContentChildIndices_ =
        source.anonymousTextContentChildIndices_;
    anonymousTextContentChildren_.reserve(
        source.anonymousTextContentChildren_.size());
    size_t childIndex = 0;
    for (const auto& box : source.anonymousTextContentChildren_) {
      auto clone = std::static_pointer_cast<YogaLayoutableShadowNode>(
          box->clone({.state = box->getState()}));
      clone->yogaNode_.setDirty(box->yogaNode_.isDirty());
      if (!measuresOwnInlineRun_) {
        while (yogaLayoutableChildren_[childIndex].get() != box.get()) {
          childIndex++;
        }
        clone->yogaNode_.setOwner(&yogaNode_);
        yogaNode_.replaceChild(&clone->yogaNode_, childIndex);
        yogaLayoutableChildren_[childIndex++] = clone;
      }
      anonymousTextContentChildren_.push_back(std::move(clone));
    }
  } else if (!static_cast<const YogaLayoutableShadowNode&>(sourceShadowNode)
                  .anonymousTextContentChildren_.empty()) {
    // Anonymous boxes are owned exclusively by one shadow-node revision:
    // rebuild rather than share the source's.
    updateYogaChildren();
    // The rebuilt boxes start with NO inherited text attributes, and waiting
    // for the next configure pass to stamp them is NOT enough: this clone can
    // be created DURING the layout walk itself — the walk clones nodes to
    // write layout metrics — which runs after the pass's configure already
    // finished, and `updateTextRunStateIfNeeded` then publishes the fresh
    // boxes' DEFAULT attributes in that same pass. On screen, whole runs of
    // text drop to the default font until some later pass repairs them. The
    // cascade lives on the SOURCE's boxes (they are the consumers that store
    // it), so the rebuilt boxes take it from there now, exactly as
    // configureYogaTree's anonymous-box pass would.
    if (ReactNativeFeatureFlags::enableStringChildren()) {
      const auto& sourceNode =
          static_cast<const YogaLayoutableShadowNode&>(sourceShadowNode);
      std::shared_ptr<const TextAttributes> cascade =
          defaultCascadeTextAttributes();
      for (const auto& oldBox : sourceNode.anonymousTextContentChildren_) {
        if (const auto* oldLayoutable =
                YogaLayoutableShadowNode::asYogaLayoutable(*oldBox)) {
          if (const auto* stored = oldLayoutable->getStoredCascade()) {
            cascade = *stored;
            break;
          }
        }
      }
      for (const auto& box : anonymousTextContentChildren_) {
        auto* layoutableBox = YogaLayoutableShadowNode::asYogaLayoutable(*box);
        if (layoutableBox == nullptr) {
          continue;
        }
        auto& mutableBox =
            const_cast<YogaLayoutableShadowNode&>(*layoutableBox);
        mutableBox.receivedTextAttributes_ = cascade;
        mutableBox.setInheritedCascade(cascade);
        stampRunParagraphAttributes(mutableBox, *cascade);
      }
    }

    // Still force a reconfigure so the next pass re-runs the full cascade
    // over the rebuilt boxes and reassigns list markers and depths.
    yogaTreeHasBeenConfigured_ = false;
  }

  ensureConsistency();
}

void YogaLayoutableShadowNode::completeClone(
    const ShadowNode& /*sourceShadowNode*/,
    const ShadowNodeFragment& fragment) {
  if (getTraits().check(ShadowNodeTraits::Trait::MeasurableYogaNode) &&
      // New children means we must always dirty to visit. Otherwise, ask the
      // Node if the new revision invalidates measurement.
      (fragment.children ||
       shouldNewRevisionDirtyMeasurement(*this, fragment))) {
    yogaNode_.setDirty(true);
  }
}

void YogaLayoutableShadowNode::dirtyLayout() {
  yogaNode_.setDirty(true);
}

bool YogaLayoutableShadowNode::getIsLayoutClean() const {
  return !YGNodeIsDirty(&yogaNode_);
}

#pragma mark - Mutating Methods

void YogaLayoutableShadowNode::enableMeasurement() {
  ensureUnsealed();

  YGNodeSetMeasureFunc(
      &yogaNode_, YogaLayoutableShadowNode::yogaNodeMeasureCallbackConnector);
}

void YogaLayoutableShadowNode::appendYogaChild(
    const YogaLayoutableShadowNode::Shared& childNode) {
  // The caller must check this before calling this method.
  react_native_assert(
      !getTraits().check(ShadowNodeTraits::Trait::LeafYogaNode));

  ensureYogaChildrenLookFine();

  yogaLayoutableChildren_.push_back(childNode);
  yogaNode_.insertChild(&childNode->yogaNode_, YGNodeGetChildCount(&yogaNode_));

  ensureYogaChildrenLookFine();
}

void YogaLayoutableShadowNode::adoptYogaChild(size_t index) {
  ensureUnsealed();
  ensureYogaChildrenLookFine();

  // The caller must check this before calling this method.
  react_native_assert(
      !getTraits().check(ShadowNodeTraits::Trait::LeafYogaNode));

  auto& childNode =
      *YogaLayoutableShadowNode::asYogaLayoutable(*getChildren().at(index));

  if (YGNodeGetOwner(&childNode.yogaNode_) == nullptr) {
    // The child node is not owned.
    childNode.yogaNode_.setOwner(&yogaNode_);
    // At this point the child yoga node must be already inserted by the caller.
    // react_native_assert(layoutableChildNode.yogaNode_.isDirty());
  } else {
    // The child is owned by some other node, we need to clone that.
    // TODO: At this point, React has wrong reference to the node. (T138668036)
    auto clonedChildNode = childNode.clone({});

    // Replace the child node with a newly cloned one in the children list.
    replaceChild(childNode, clonedChildNode, index);
  }

  ensureYogaChildrenLookFine();
}

void YogaLayoutableShadowNode::appendChild(
    const std::shared_ptr<const ShadowNode>& childNode) {
  ensureUnsealed();
  ensureConsistency();

  // Calling the base class (`ShadowNode`) method.
  LayoutableShadowNode::appendChild(childNode);

  if (getTraits().check(ShadowNodeTraits::Trait::LeafYogaNode)) {
    // This node is a declared leaf.
    return;
  }

  if (ReactNativeFeatureFlags::enableStringChildren() &&
      getAnonymousTextContentFactory() != nullptr &&
      (isInlineLevelContent(*childNode) ||
       // Generates no box, but the content it hoists into a run does.
       isTransparentInlineBox(*childNode) ||
       !anonymousTextContentChildren_.empty())) {
    // Inline-level content joined (or its runs may have shifted). The Yoga
    // children need rebuilding with fresh anonymous boxes — but doing it per
    // append is O(children) each and O(n²) for the whole construction, so it
    // is deferred: one rebuild, at the start of the next configure pass.
    //
    // In a flex container an inline-level box is blockified instead
    // (css-display-3 §2.7). Flagging the rebuild there is harmless:
    // `configureYogaTree` re-runs and takes the same blockifying path.
    yogaNode_.setDirty(true);
    yogaChildrenNeedInlineRebuild_ = true;
    // Inline content means anonymous boxes will exist — consumers. The
    // dependents bit is normally computed by the (now deferred) rebuild, but
    // ancestors OR it in as they adopt this node, which happens before the
    // deferred rebuild runs; it must be visible immediately.
    traits_.set(ShadowNodeTraits::Trait::SubtreeHasCascadeDependents);
    return;
  }

  if (yogaChildrenNeedInlineRebuild_) {
    // A pending rebuild covers this child's Yoga plumbing — but its cascade
    // dependents must surface now, for the same adoption-ordering reason.
    if (ReactNativeFeatureFlags::enableStringChildren()) {
      if (const auto* layoutableChild =
              YogaLayoutableShadowNode::asYogaLayoutable(*childNode)) {
        const auto childTraits = layoutableChild->getTraits();
        if (!childTraits.check(ShadowNodeTraits::Trait::InheritanceBoundary) &&
            (childTraits.check(ShadowNodeTraits::Trait::TextCascadeConsumer) ||
             childTraits.check(
                 ShadowNodeTraits::Trait::ResolvesRelativeLength) ||
             childTraits.check(
                 ShadowNodeTraits::Trait::SubtreeHasCascadeDependents))) {
          traits_.set(ShadowNodeTraits::Trait::SubtreeHasCascadeDependents);
        }
      }
    }
    return;
  }

  if (auto yogaLayoutableChild =
          YogaLayoutableShadowNode::asYogaLayoutable(childNode)) {
    // Here we don't have information about the previous structure of the node
    // (if it that existed before), so we don't have anything to compare the
    // Yoga node with (like a previous version of this node). Therefore we must
    // dirty the node.
    yogaNode_.setDirty(true);

    // Appending the Yoga node.
    appendYogaChild(yogaLayoutableChild);

    ensureYogaChildrenLookFine();
    ensureYogaChildrenAlignment();

    // Adopting the Yoga node.
    adoptYogaChild(getChildren().size() - 1);

    // Fabric appends children one by one after construction, so the
    // cascade-dependents bit computed by updateYogaChildren (which ran with no
    // children) must be OR-ed in here. Appends only add — the full recompute
    // on any children-changing clone handles removal.
    if (ReactNativeFeatureFlags::enableStringChildren() &&
        !getTraits().check(
            ShadowNodeTraits::Trait::SubtreeHasCascadeDependents)) {
      const auto childTraits = yogaLayoutableChild->getTraits();
      if (!childTraits.check(ShadowNodeTraits::Trait::InheritanceBoundary) &&
          (childTraits.check(ShadowNodeTraits::Trait::TextCascadeConsumer) ||
           childTraits.check(ShadowNodeTraits::Trait::ResolvesRelativeLength) ||
           childTraits.check(
               ShadowNodeTraits::Trait::SubtreeHasCascadeDependents))) {
        traits_.set(ShadowNodeTraits::Trait::SubtreeHasCascadeDependents);
      }
    }

    ensureConsistency();
  }
}

void YogaLayoutableShadowNode::replaceChild(
    const ShadowNode& oldChild,
    const std::shared_ptr<const ShadowNode>& newChild,
    size_t suggestedIndex) {
  LayoutableShadowNode::replaceChild(oldChild, newChild, suggestedIndex);

  ensureUnsealed();
  ensureYogaChildrenLookFine();

  auto layoutableOldChild =
      YogaLayoutableShadowNode::asYogaLayoutable(oldChild);
  auto layoutableNewChild =
      YogaLayoutableShadowNode::asYogaLayoutable(newChild);

  if (layoutableOldChild == nullptr && layoutableNewChild == nullptr) {
    // No need to mutate yogaLayoutableChildren_
    return;
  }

  bool suggestedIndexAccurate =
      suggestedIndex < yogaLayoutableChildren_.size() &&
      yogaLayoutableChildren_[suggestedIndex].get() == layoutableOldChild;

  auto oldChildIter = suggestedIndexAccurate
      ? yogaLayoutableChildren_.begin() + suggestedIndex
      : std::find_if(
            yogaLayoutableChildren_.begin(),
            yogaLayoutableChildren_.end(),
            [&](const YogaLayoutableShadowNode::Shared& layoutableChild) {
              return layoutableChild.get() == layoutableOldChild;
            });
  auto oldChildIndex = oldChildIter - yogaLayoutableChildren_.begin();

  if (oldChildIter == yogaLayoutableChildren_.end()) {
    // oldChild does not exist as part of our node
    return;
  }

  if (layoutableNewChild) {
    // Both children are layoutable, replace the old one with the new one
    react_native_assert(
        YGNodeGetOwner(&layoutableNewChild->yogaNode_) == nullptr);
    layoutableNewChild->yogaNode_.setOwner(&yogaNode_);
    yogaNode_.replaceChild(&layoutableNewChild->yogaNode_, oldChildIndex);
    *oldChildIter = layoutableNewChild;
  } else {
    // Layoutable child replaced with non layoutable child. Remove the
    // previous child from the layoutable children list.
    yogaNode_.removeChild(oldChildIndex);
    yogaLayoutableChildren_.erase(oldChildIter);
  }

  ensureYogaChildrenLookFine();
}

bool YogaLayoutableShadowNode::doesOwn(
    const YogaLayoutableShadowNode& child) const {
  return YGNodeGetOwner(&child.yogaNode_) == &yogaNode_;
}

std::vector<yoga::Node*> YogaLayoutableShadowNode::ownedYogaChildren() const {
  std::vector<yoga::Node*> owned;
  for (auto* childYogaNode : yogaNode_.getChildren()) {
    if (YGNodeGetOwner(childYogaNode) == &yogaNode_) {
      owned.push_back(childYogaNode);
    }
  }
  return owned;
}

void YogaLayoutableShadowNode::reclaimYogaChildren(
    const std::vector<yoga::Node*>& children) const {
  for (auto* childYogaNode : children) {
    childYogaNode->setOwner(&yogaNode_);
  }
}

bool YogaLayoutableShadowNode::shouldNewRevisionDirtyMeasurement(
    const ShadowNode& /*sourceShadowNode*/,
    const ShadowNodeFragment& /*fragment*/) const {
  return true;
}

// Detects the ABA scenario where a freshly-allocated `yogaNode_` happens
// to land at the same address a previous parent occupied. After such a
// realloc, any Yoga child whose owner pointer still equals `&yogaNode_`
// is a stale match — yoga would mistake it for "owned by us" and skip the
// clone-on-write check. We rewrite those spurious owner pointers to a
// recognisable sentinel so the next `YGNodeGetOwner(child) == this` check
// correctly returns false and yoga clones the child as it would for any
// foreign tree.
//
// No-op in the common case: right after a clone, children's owner
// pointers still reference the source node, not us.
/*static*/ void YogaLayoutableShadowNode::updateYogaChildrenOwnersIfNeeded(
    yoga::Node& yogaNode) {
  // Magic constant intentionally recognisable in debuggers when the address
  // pops up. `reinterpret_cast` is not constexpr, so this is a runtime-
  // initialised function-local static.
  // NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast)
  static auto* const kDetachedYogaNodeOwnerSentinel =
      reinterpret_cast<yoga::Node*>(0xBADC0FFEE0DDF000ULL);
  // NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast)
  for (auto& childYogaNode : yogaNode.getChildren()) {
    if (YGNodeGetOwner(childYogaNode) == &yogaNode) {
      childYogaNode->setOwner(kDetachedYogaNodeOwnerSentinel);
    }
  }
}

void YogaLayoutableShadowNode::updateYogaChildren() {
  if (getTraits().check(ShadowNodeTraits::Trait::LeafYogaNode)) {
    return;
  }

  ensureUnsealed();
  yogaChildrenNeedInlineRebuild_ = false;

  const auto inlineLayoutEnabled =
      ReactNativeFeatureFlags::enableStringChildren() &&
      getAnonymousTextContentFactory() != nullptr;

  bool isClean = !YGNodeIsDirty(&yogaNode_) &&
      getChildren().size() == YGNodeGetChildCount(&yogaNode_);

  // A `display: none` node is laid out with zero size whatever its children
  // are, so its children can't make its layout stale. Yoga never cleans the
  // descendants of a hidden node either, so a child that was created or
  // changed while the node was hidden stays dirty until the node is shown.
  // Comparing children here would dirty the hidden node, and every ancestor
  // up to the root, on every commit that clones it. Showing the node again
  // changes its style, which dirties it in `updateYogaProps`.
  bool isHidden = yogaNode_.style().display() == yoga::Display::None;

  auto oldYogaChildren = isClean && !isHidden ? yogaNode_.getChildren()
                                              : std::vector<yoga::Node*>{};

  /*
   * Which children are SHARED WITH ANOTHER TREE: carried over from the
   * previous commit, sealed, and with yoga nodes owned by the committed
   * tree's node. Laying such a child out from this parent would write metrics
   * into the other tree's node — an `Attempt to mutate a sealed object` abort
   * in Debug, and silently corrupted old-tree metrics in Release, where the
   * seal is compiled out — so the loop below clones each one before adopting
   * it, keeping its state.
   */
  folly::small_vector<bool> childrenSharedWithAnotherTree;
  childrenSharedWithAnotherTree.reserve(getChildren().size());
  for (const auto& child : getChildren()) {
    const auto* yogaChild = YogaLayoutableShadowNode::asYogaLayoutable(*child);
    const auto* owner =
        yogaChild != nullptr ? YGNodeGetOwner(&yogaChild->yogaNode_) : nullptr;
    childrenSharedWithAnotherTree.push_back(
        owner != nullptr && owner != &yogaNode_);
  }

  yogaNode_.setChildren({});
  yogaLayoutableChildren_.clear();
  anonymousTextContentChildren_.clear();
  anonymousTextContentChildIndices_.clear();
  yogaLayoutableChildren_.reserve(getChildren().size());

  // Contiguous inline-level content — text nodes and inline-level boxes — is
  // wrapped in anonymous boxes, each establishing an inline formatting
  // context, by the text module's factory (CSS2 §9.2.1.1).
  // `inlineRunStart` is the index of the run's first child, so the mounting
  // layer can interleave the per-run paint views with mounted children in
  // document order.
  size_t inlineRunStart = 0;
  std::vector<std::shared_ptr<const ShadowNode>> inlineRun;
  auto appendToInlineRun = [&](size_t childIndex) {
    if (inlineRun.empty()) {
      inlineRunStart = childIndex;
    }
    inlineRun.push_back(getChildren()[childIndex]);
  };
  auto flushInlineRun = [&]() {
    if (!inlineRun.empty()) {
      // Structural invariant: a run contains inline-level content and nothing
      // else. A block-level child in here would be laid out by the text engine
      // as though it were part of a line, which produces geometry that looks
      // plausible and is wrong.
      // `maybe_unused`: the assertion below is the only reader, and it
      // compiles away in production builds.
      for ([[maybe_unused]] const auto& runChild : inlineRun) {
        react_native_assert(
            isInlineLevelContent(*runChild) &&
            "only inline-level content may join an inline run");
      }
      appendAnonymousTextContentChild(std::move(inlineRun), inlineRunStart);
      inlineRun.clear();
      isClean = false;
    }
  };

  const bool containerIsBlock =
      static_cast<const YogaStylableProps&>(*props_).displayBlock;

  for (size_t i = 0; i < getChildren().size(); i++) {
    const auto childTraits = getChildren()[i]->getTraits();
    if (childTraits.check(ShadowNodeTraits::Trait::BlockifiedText) &&
        childTraits.check(ShadowNodeTraits::Trait::Hidden)) {
      continue;
    }
    // An inline *replaced* element (e.g. <img>) is layoutable but flows inside
    // the current run as an attachment, never as a block Yoga child. It still
    // mounts (differ-driven) and is positioned by the owning View's
    // attachment-layout pass.
    //
    // In a BLOCK container only. A flex container blockifies its inline-level
    // children into flex items (css-flexbox-1 §4, css-display-3 §2.7), so an
    // <img> in a flex row is an ordinary item that honours `gap` and
    // `alignItems`. The trait states the element's UA default, not an
    // unconditional fate: an author `display: 'block'` blockifies an inline
    // replaced element out of inline flow (css-display-3 §2), and it lays out
    // as an ordinary block-level Yoga child below — which is also what lets
    // <img>'s box-chrome composite fill its wrapper's content box by flex.
    if (inlineLayoutEnabled && containerIsBlock &&
        getChildren()[i]->getTraits().check(
            ShadowNodeTraits::Trait::InlineReplaced) &&
        !authorDisplayBlockifies(*getChildren()[i])) {
      appendToInlineRun(i);
      continue;
    }
    // Generates no box, so it must not interrupt the run: it joins as an
    // inline flow box, which puts the content it wraps on the same line with
    // its inherited text styles applied (css-display-3 §3.1).
    if (inlineLayoutEnabled && containerIsBlock &&
        isTransparentInlineBox(*getChildren()[i])) {
      appendToInlineRun(i);
      continue;
    }
    if (auto yogaLayoutableChild =
            YogaLayoutableShadowNode::asYogaLayoutable(getChildren()[i])) {
      if (inlineLayoutEnabled && containerIsBlock &&
          isInlineLevelBox(*yogaLayoutableChild)) {
        // `display:'inline'` element in a block container: an inline-level
        // box that joins the current run, never a block-level Yoga child —
        // either an *atomic* inline (an attachment in the run's lines) or,
        // when un-sized with all-inline contents, a *span-like* inline box
        // whose contents flow into the run (isInlineFlowContent). In flex
        // containers it falls through below and is blockified into a regular
        // flex item (css-display-3 §2.7).
        appendToInlineRun(i);
        continue;
      }
      // Box-generation rules for run contiguity (each verified against
      // Safari): a `display:'none'` child generates NO box and never
      // interrupts inline content — the surrounding text runs stay contiguous
      // in both block and flex containers. An absolutely-positioned child is
      // out-of-flow: in a block container it does not interrupt the IFC
      // (CSS2 §9.2.1.1 anonymous boxes form around in-flow block-level boxes
      // only), but in a flex container it does separate text-run sequences
      // (css-flexbox-1 §4). Either way the child remains an ordinary Yoga
      // child (Display::None is skipped by layout; absolute children are
      // positioned by absolute layout), only the run flush is skipped.
      const auto& childStyle =
          static_cast<const YogaStylableProps&>(*yogaLayoutableChild->props_)
              .yogaStyle;
      const bool interruptsInlineContent = !inlineLayoutEnabled ||
          !(childStyle.display() == yoga::Display::None ||
            (containerIsBlock &&
             childStyle.positionType() == yoga::PositionType::Absolute));
      if (interruptsInlineContent) {
        flushInlineRun();
      }
      if (childrenSharedWithAnotherTree[i]) {
        // See the note above the detach: this child belongs to another tree,
        // and the detach hid that from `adoptYogaChild`. Clone it here, with
        // the same fragment `cloneChildInPlace` uses, so the adoption below
        // takes the fresh copy.
        auto clonedChild = yogaLayoutableChild->clone(
            {.props = ShadowNodeFragment::propsPlaceholder(),
             .children = ShadowNodeFragment::childrenPlaceholder(),
             .state = yogaLayoutableChild->getState()});
        replaceChild(
            *yogaLayoutableChild, clonedChild, static_cast<ssize_t>(i));
        yogaLayoutableChild =
            YogaLayoutableShadowNode::asYogaLayoutable(getChildren()[i]);
      }
      appendYogaChild(yogaLayoutableChild);
      adoptYogaChild(i);

      if (isClean && !isHidden) {
        auto yogaChildIndex = yogaLayoutableChildren_.size() - 1;
        auto& oldYogaChildNode = *oldYogaChildren.at(yogaChildIndex);
        auto& newYogaChildNode =
            yogaLayoutableChildren_.at(yogaChildIndex)->yogaNode_;

        // A clean child styled the same can still carry another layout, e.g. a
        // revision zeroed out under a `display: none` clone of this node.
        isClean = isClean && !newYogaChildNode.isDirty() &&
            (newYogaChildNode.style() == oldYogaChildNode.style()) &&
            hasSameLayoutResults(newYogaChildNode, oldYogaChildNode);
      }
    } else if (inlineLayoutEnabled && isInlineTextContent(*getChildren()[i])) {
      const auto& child = getChildren()[i];
      const std::string_view childComponentName{child->getComponentName()};
      if ((containerIsBlock &&
           !child->getTraits().check(
               ShadowNodeTraits::Trait::BlockifiedText)) ||
          childComponentName == "#text" ||
          child->getTraits().check(ShadowNodeTraits::Trait::InlineReplaced)) {
        // Text always joins the current run; in block containers inline
        // *elements* join it too (single inline formatting context,
        // CSS2 §9.2.1.1). An inline replaced element that reaches this branch
        // is not Yoga-layoutable, so it can only flow in the run as an
        // attachment.
        appendToInlineRun(i);
      } else {
        // Inline text *element* in a flex container: blockified into its own
        // anonymous item, exactly as on web (css-flexbox-1 §4).
        flushInlineRun();
        appendToInlineRun(i);
        flushInlineRun();
      }
    }
  }
  flushInlineRun();

  if (!anonymousTextContentChildren_.empty()) {
    // Text-bearing containers paint their runs and must not be flattened
    // away by view flattening.
    traits_.set(ShadowNodeTraits::Trait::FormsView);
    traits_.set(ShadowNodeTraits::Trait::FormsStackingContext);
  }

  /*
   * An anonymous box exists to keep inline content apart from block-level
   * SIBLINGS (CSS2 §9.2.1.1). A block container whose children are all inline
   * has no such siblings — its inline content forms line boxes in the
   * container itself — so the box is a node with no job: a shadow node, a Yoga
   * node, and a configure pass per text-bearing container.
   *
   * Measure the run on this node instead and keep the box off the Yoga tree.
   * It stays alive as the run's content object (painting, attachments and the
   * cascade all still go through it), it simply stops being laid out
   * separately.
   */
  measuresOwnInlineRun_ = false;
  if (ReactNativeFeatureFlags::enableStringChildren() && containerIsBlock &&
      anonymousTextContentChildren_.size() == 1 &&
      yogaLayoutableChildren_.size() == 1 &&
      yogaLayoutableChildren_[0] == anonymousTextContentChildren_[0]) {
    yogaNode_.setChildren({});
    yogaLayoutableChildren_.clear();
    measuresOwnInlineRun_ = true;
    enableMeasurement();
    YGNodeSetBaselineFunc(
        &yogaNode_,
        YogaLayoutableShadowNode::yogaNodeBaselineCallbackConnector);
  } else {
    // The container measured its own run on a previous revision and no longer
    // qualifies. Yoga forbids a measure function on a node with children, and
    // the baseline function answered for that run: kept, it reports the box's
    // bottom where Yoga would read the children, and a flex container's
    // `baseline()`, which asks Yoga, is asked again by Yoga without end.
    if (!getTraits().check(ShadowNodeTraits::Trait::MeasurableYogaNode) &&
        YGNodeHasMeasureFunc(&yogaNode_)) {
      YGNodeSetMeasureFunc(&yogaNode_, nullptr);
    }
    if (!getTraits().check(ShadowNodeTraits::Trait::BaselineYogaNode) &&
        YGNodeHasBaselineFunc(&yogaNode_)) {
      YGNodeSetBaselineFunc(&yogaNode_, nullptr);
    }
  }

  react_native_assert(
      yogaLayoutableChildren_.size() == YGNodeGetChildCount(&yogaNode_));

  // Hiding the last inline run removes its Yoga child and invalidates the
  // painted run state even if every remaining child kept its layout.
  if (isClean && !isHidden) {
    isClean = oldYogaChildren.size() == yogaLayoutableChildren_.size();
  }
  yogaNode_.setDirty(!isClean);
  updateCascadeDependentsTrait();
}

/*
 * A node has cascade dependents when a consumer below it — a paragraph, an
 * anonymous IFC box, a picture or a View with an HDR color — inherits through
 * it; a child that is an inheritance boundary contributes nothing. When the
 * bit is unset, an inheritable-prop change here dirties nothing and the
 * cascade never walks in.
 */
void YogaLayoutableShadowNode::updateCascadeDependentsTrait() {
  if (!ReactNativeFeatureFlags::enableStringChildren()) {
    return;
  }
  bool hasDependents = !anonymousTextContentChildren_.empty();
  if (!hasDependents) {
    for (const auto& child : yogaLayoutableChildren_) {
      const auto childTraits = child->getTraits();
      if (childTraits.check(ShadowNodeTraits::Trait::InheritanceBoundary)) {
        continue;
      }
      if (childTraits.check(ShadowNodeTraits::Trait::TextCascadeConsumer) ||
          childTraits.check(ShadowNodeTraits::Trait::ResolvesRelativeLength) ||
          childTraits.check(
              ShadowNodeTraits::Trait::SubtreeHasCascadeDependents)) {
        hasDependents = true;
        break;
      }
    }
  }
  if (hasDependents) {
    traits_.set(ShadowNodeTraits::Trait::SubtreeHasCascadeDependents);
  } else {
    traits_.unset(ShadowNodeTraits::Trait::SubtreeHasCascadeDependents);
  }
}

static YogaLayoutableShadowNode::AnonymousTextContentFactory&
anonymousTextContentFactorySingleton() {
  static YogaLayoutableShadowNode::AnonymousTextContentFactory factory =
      nullptr;
  return factory;
}

void YogaLayoutableShadowNode::setAnonymousTextContentFactory(
    AnonymousTextContentFactory factory) {
  anonymousTextContentFactorySingleton() = factory;
}

YogaLayoutableShadowNode::AnonymousTextContentFactory
YogaLayoutableShadowNode::getAnonymousTextContentFactory() {
  return anonymousTextContentFactorySingleton();
}

static bool isInlineLevelBox(const ShadowNode& child) {
  // An otherwise block-level element opted inline via `display:'inline'`
  // (YogaStylableProps::displayInline). CSS2 §9.7 blockifies in two cases and
  // both are excluded here: an absolutely-positioned box, and a FLOATED one.
  // Each must stay an ordinary Yoga child so the code that places it — the
  // absolute pass, or the float band search — can see it at all.
  //
  // An inline ELEMENT reaches this only once it is box-backed. It is inline by
  // the `InlineText` trait otherwise, and the trait cannot test props, so the
  // blockification the trait would need happens earlier, when the element
  // picks its backing (`resolveInlineElementComponent`). Both halves are
  // required: box-backing alone leaves `display:'inline'` in the style and the
  // box rejoins the run here, and this test alone never sees a text-backed
  // element.
  const auto* props =
      dynamic_cast<const YogaStylableProps*>(child.getProps().get());
  return props != nullptr && props->displayInline &&
      props->yogaStyle.positionType() != yoga::PositionType::Absolute &&
      props->yogaStyle.floatSide() == yoga::FloatSide::None;
}

bool YogaLayoutableShadowNode::isInlineTextContent(const ShadowNode& child) {
  // Inline-level text content joins a text run rather than becoming its own
  // block/flex item. Identified by the InlineText trait — set by #text, Text,
  // every inline text intrinsic (<b>/<i>/<span>/<u>/… and the unknown fallback,
  // all TextShadowNode subclasses), and the inline replaced <img> — so a new
  // intrinsic flows inline with no change here, and components/view needs no
  // components/text include.
  /*
   * Note: an absolutely-positioned inline element never reaches here. Its
   * position blockifies it (css-display-3 §2.7) and the element resolves to
   * the BOX backing before layout sees it, which is where that rule is
   * applied — see `resolveInlineElementComponent`. It cannot be applied here:
   * an inline element is backed by a text shadow node whose props carry no
   * position, so this function has nothing to test.
   */
  return child.getTraits().check(ShadowNodeTraits::Trait::InlineText);
}

static bool displaysAsContents(const ShadowNode& child) {
  // Absolutely-positioned boxes are excluded: they are out of flow, and a run
  // holds in-flow content only. Such a box stays an ordinary Yoga child so
  // absolute layout can position it.
  const auto* props =
      dynamic_cast<const YogaStylableProps*>(child.getProps().get());
  return props != nullptr &&
      props->yogaStyle.display() == yoga::Display::Contents &&
      props->yogaStyle.positionType() != yoga::PositionType::Absolute;
}

static bool authorDisplayBlockifies(const ShadowNode& child) {
  const auto* props =
      dynamic_cast<const YogaStylableProps*>(child.getProps().get());
  return props != nullptr && props->displayBlock;
}

bool YogaLayoutableShadowNode::isAtomicInline(const ShadowNode& child) {
  return isInlineLevelBox(child) && !isInlineFlowContent(child);
}

bool YogaLayoutableShadowNode::isInlineLevelContent(const ShadowNode& child) {
  // The union, in one place. The header says why asking for half of it is the
  // easy mistake to make.
  return isInlineTextContent(child) || isInlineLevelBox(child) ||
      isTransparentInlineBox(child);
}

bool YogaLayoutableShadowNode::isTransparentInlineBox(const ShadowNode& child) {
  // A `display:'contents'` element generates no box of its own; its children
  // are laid out as though they were children of its parent
  // (css-display-3 §3.1). Yoga applies that rule for block and flex layout by
  // hoisting the children itself, but the run scan in `updateYogaChildren`
  // walks *shadow* children and would see a block-level element interrupting
  // a run it should be invisible to.
  //
  // A box whose content is entirely inline-level satisfies the rule by joining
  // the run as an inline flow box: the text engine descends into it, so its
  // content lands on the same line and still inherits its text styles, and the
  // box contributes nothing of its own. With block-level children among them
  // that does not hold — those need to become Yoga children of the grandparent
  // — so such a box stays an ordinary child and Yoga's hoisting handles it.
  if (!displaysAsContents(child) || child.getChildren().empty()) {
    return false;
  }
  // Nested transparent boxes are inline-level content in their own right, so
  // this descends through them.
  for (const auto& grandChild : child.getChildren()) {
    if (!isInlineLevelContent(*grandChild)) {
      return false;
    }
  }
  return true;
}

bool YogaLayoutableShadowNode::isInlineFlowContent(const ShadowNode& child) {
  // A span-like inline box: `display:'inline'` on an otherwise block-level
  // element whose size is auto and whose contents are all inline-level — its
  // contents flow into the surrounding IFC, exactly like a <span>
  // (Safari-pinned). A *sized* inline View stays an atomic inline box instead:
  // an RN View is an opaque native box, closer to a replaced element, so the
  // web's "non-replaced inline boxes ignore width/height" rule is
  // deliberately not applied.
  if (isTransparentInlineBox(child)) {
    // Generates no box at all, so there is nothing to size and no decoration
    // to paint: its content always flows into the surrounding line.
    return true;
  }
  if (!isInlineLevelBox(child)) {
    return false;
  }
  if (YogaLayoutableShadowNode::asYogaLayoutable(child) == nullptr) {
    return false;
  }
  const auto& props = static_cast<const YogaStylableProps&>(*child.getProps());
  // `inline-flex`/`inline-block` are inline-level but establish a formatting
  // context, so they are atomic by definition: their contents are flex items /
  // block boxes of their own and can never join the surrounding inline flow.
  if (props.displayInlineAtomic) {
    return false;
  }
  if (!props.yogaStyle.dimension(yoga::Dimension::Width).isAuto() ||
      !props.yogaStyle.dimension(yoga::Dimension::Height).isAuto()) {
    return false;
  }
  for (const auto& grandChild : child.getChildren()) {
    // Inline-level content flows: text and inline elements (trait) and nested
    // inline boxes — span-like or atomic (a span containing an <img> flows on
    // web). Block-level content inside an inline box would require
    // block-in-inline splitting (CSS2 §9.2.1.1); such boxes — and ones with
    // absolutely-positioned children — fall back to atomic inline.
    if (!isInlineLevelContent(*grandChild)) {
      return false;
    }
  }
  return true;
}

void YogaLayoutableShadowNode::appendAnonymousTextContentChild(
    std::vector<std::shared_ptr<const ShadowNode>>&& runChildren,
    size_t firstChildIndex) {
  auto box = getAnonymousTextContentFactory()(std::move(runChildren), *this);
  if (box == nullptr) {
    // The run generates no box (e.g. whitespace-only anonymous flex item).
    return;
  }
  // Structural invariant: the factory must produce an anonymous IFC box, a
  // Yoga leaf that measures its own run. A non-anonymous or non-leaf box
  // would accrue stray Yoga children.
  react_native_assert(
      box->getTraits().check(ShadowNodeTraits::Trait::AnonymousBox));
  react_native_assert(
      box->getTraits().check(ShadowNodeTraits::Trait::LeafYogaNode));

  anonymousTextContentChildIndices_.push_back(firstChildIndex);

  if (static_cast<const YogaStylableProps&>(*props_).displayBlock) {
    // Anonymous block boxes always fill the containing block on web; pin
    // stretch so `alignItems` overrides cannot shrink-wrap the run.
    auto boxStyle = box->yogaNode_.style();
    boxStyle.setAlignSelf(yoga::Align::Stretch);
    box->yogaNode_.setStyle(boxStyle);
  } else {
    // In a FLEX container this box is an anonymous flex item (a text-run
    // sequence, or a single blockified inline text element — css-flexbox-1
    // §4), and a flex item's `flex-shrink` initial value is 1 (§7.3). React
    // Native's own default is 0, and text carries no Yoga style to say
    // otherwise (TextProps is not YogaStylable), so without this the item
    // could never yield: a long run beside a fixed-width sibling in a flex row
    // would overflow and clip at the row's edge where every browser wraps its
    // text.
    auto boxStyle = box->yogaNode_.style();
    boxStyle.setFlexShrink(yoga::FloatOptional{1.0f});
    box->yogaNode_.setStyle(boxStyle);
  }

  yogaLayoutableChildren_.push_back(box);
  yogaNode_.insertChild(&box->yogaNode_, YGNodeGetChildCount(&yogaNode_));
  box->yogaNode_.setOwner(&yogaNode_);
  // Structural invariant: the box must be a Yoga child of its owning
  // container, which the attachment layout assumes.
  react_native_assert(box->yogaNode_.getOwner() == &yogaNode_);
  anonymousTextContentChildren_.push_back(std::move(box));
  // Structural invariant: the index vector (where each run starts among the
  // children, used to interleave paint views with mounted children) is parallel
  // to the box vector — they are cleared together and must grow together, or
  // run paint order desyncs.
  react_native_assert(
      anonymousTextContentChildIndices_.size() ==
      anonymousTextContentChildren_.size());
}

void YogaLayoutableShadowNode::updateYogaProps(
    const EnvironmentValues& environmentValues) {
  ensureUnsealed();

  auto& props = static_cast<const YogaStylableProps&>(*props_);
  // `env()` first, so everything downstream — the aliases, the block and inline
  // adjustments below, the RTL swap in `configureYogaTree` — sees a style whose
  // lengths are all real numbers, exactly as if the author had written them.
  auto styleResult =
      applyAliasedProps(props.resolveEnvironment(environmentValues), props);

  if (props.displayBlock) {
    if (ReactNativeFeatureFlags::enableYogaDisplayBlock()) {
      // A CSS block container: block-level children stack in the block
      // direction with block sizing rather than as flex items. The algorithm
      // lives in Yoga's `calculateBlockLayout`.
      styleResult.setDisplay(yoga::Display::Block);
      styleResult.setFormattingContextRoot(props.displayFlowRoot);
    } else if (ReactNativeFeatureFlags::enableStringChildren()) {
      // Without the native block layout, emulate it on Yoga's flex primitives
      // so the elements that are blocks by default still stack: vertical
      // stacking with full-width children
      styleResult.setFlexDirection(yoga::FlexDirection::Column);
      styleResult.setAlignItems(yoga::Align::Stretch);
    }
  }

  // Resetting `dirty` flag only if `yogaStyle` portion of `Props` was
  // changed.
  if (!YGNodeIsDirty(&yogaNode_) && (styleResult != yogaNode_.style())) {
    yogaNode_.setDirty(true);
  }

  yogaNode_.setStyle(styleResult);
  // A style rebuilt from the props lacks what `configureYogaTree` applies to
  // it, such as the left and right swap in RTL, so the node needs configuring
  // again.
  yogaTreeHasBeenConfigured_ = false;
  if (getTraits().check(ShadowNodeTraits::ViewKind)) {
    auto& viewProps = static_cast<const ViewProps&>(*props_);
    // https://developer.mozilla.org/en-US/docs/Web/CSS/Containing_block#identifying_the_containing_block
    bool alwaysFormsContainingBlock =
        viewProps.transform != Transform::Identity() ||
        !viewProps.filter.empty();
    YGNodeSetAlwaysFormsContainingBlock(&yogaNode_, alwaysFormsContainingBlock);
  }

  switch (YGNodeStyleGetOverflow(&yogaNode_)) {
    case YGOverflowVisible:
      ShadowNode::traits_.unset(ShadowNodeTraits::Trait::FormsContentClip);
      break;
    case YGOverflowHidden:
    case YGOverflowScroll:
    case YGOverflowClip:
      ShadowNode::traits_.set(ShadowNodeTraits::Trait::FormsContentClip);
      break;
  }

  if (YGNodeStyleGetDisplay(&yogaNode_) == YGDisplayContents) {
    ShadowNode::traits_.set(ShadowNodeTraits::ForceFlattenView);
  } else {
    ShadowNode::traits_.unset(ShadowNodeTraits::ForceFlattenView);
  }
}

/*static*/ yoga::Style YogaLayoutableShadowNode::applyAliasedProps(
    const yoga::Style& baseStyle,
    const YogaStylableProps& props) {
  yoga::Style result{baseStyle};

  // Aliases with precedence
  if (props.insetInlineEnd.isDefined()) {
    result.setPosition(yoga::Edge::End, props.insetInlineEnd);
  }
  if (props.insetInlineStart.isDefined()) {
    result.setPosition(yoga::Edge::Start, props.insetInlineStart);
  }
  if (props.marginInline.isDefined()) {
    result.setMargin(yoga::Edge::Horizontal, props.marginInline);
  }
  if (props.marginInlineStart.isDefined()) {
    result.setMargin(yoga::Edge::Start, props.marginInlineStart);
  }
  if (props.marginInlineEnd.isDefined()) {
    result.setMargin(yoga::Edge::End, props.marginInlineEnd);
  }
  if (props.marginBlock.isDefined()) {
    result.setMargin(yoga::Edge::Vertical, props.marginBlock);
  }
  if (props.paddingInline.isDefined()) {
    result.setPadding(yoga::Edge::Horizontal, props.paddingInline);
  }
  if (props.paddingInlineStart.isDefined()) {
    result.setPadding(yoga::Edge::Start, props.paddingInlineStart);
  }
  if (props.paddingInlineEnd.isDefined()) {
    result.setPadding(yoga::Edge::End, props.paddingInlineEnd);
  }
  if (props.paddingBlock.isDefined()) {
    result.setPadding(yoga::Edge::Vertical, props.paddingBlock);
  }
  // Yoga has no block-start or block-end edge. Setting the physical edges
  // makes these win over `paddingTop` and `paddingBottom`, as Yoga's `Start`
  // and `End` win over `Left` and `Right`.
  if (props.paddingBlockStart.isDefined()) {
    result.setPadding(yoga::Edge::Top, props.paddingBlockStart);
  }
  if (props.paddingBlockEnd.isDefined()) {
    result.setPadding(yoga::Edge::Bottom, props.paddingBlockEnd);
  }
  if (props.borderBlockWidth.isDefined()) {
    result.setBorder(yoga::Edge::Vertical, props.borderBlockWidth);
  }
  if (props.borderInlineWidth.isDefined()) {
    result.setBorder(yoga::Edge::Horizontal, props.borderInlineWidth);
  }
  if (props.borderInlineStartWidth.isDefined()) {
    result.setBorder(yoga::Edge::Start, props.borderInlineStartWidth);
  }
  if (props.borderInlineEndWidth.isDefined()) {
    result.setBorder(yoga::Edge::End, props.borderInlineEndWidth);
  }

  // Aliases without precedence
  if (result.position(yoga::Edge::Bottom).isUndefined()) {
    result.setPosition(yoga::Edge::Bottom, props.insetBlockEnd);
  }
  if (result.position(yoga::Edge::Top).isUndefined()) {
    result.setPosition(yoga::Edge::Top, props.insetBlockStart);
  }
  if (result.margin(yoga::Edge::Top).isUndefined()) {
    result.setMargin(yoga::Edge::Top, props.marginBlockStart);
  }
  if (result.margin(yoga::Edge::Bottom).isUndefined()) {
    result.setMargin(yoga::Edge::Bottom, props.marginBlockEnd);
  }
  if (result.border(yoga::Edge::Top).isUndefined()) {
    result.setBorder(yoga::Edge::Top, props.borderBlockStartWidth);
  }
  if (result.border(yoga::Edge::Bottom).isUndefined()) {
    result.setBorder(yoga::Edge::Bottom, props.borderBlockEndWidth);
  }

  return result;
}

namespace {

/*
 * The DOM tag a node reports, or empty for one that does not carry a name.
 */
std::string domNameOf(const ShadowNode& node) {
  const auto* provider =
      dynamic_cast<const NodeNameProvider*>(node.getProps().get());
  return provider != nullptr ? provider->domNodeName() : std::string{};
}

/*
 * The anonymous IFC box a list item wraps its inline content in, or nullptr if
 * it has none (an item whose content is all block-level, say).
 */
YogaLayoutableShadowNode* markerBoxOf(const YogaLayoutableShadowNode& item) {
  // An item whose content is all inline measures its own run, and its box is
  // not among the Yoga children at all.
  if (auto* box = item.elidedInlineRun()) {
    return box;
  }
  // Otherwise the anonymous IFC box is a Yoga child, never a shadow-tree
  // child, so this walks the layoutable children rather than `getChildren()`.
  for (const auto& child : item.getYogaLayoutableChildren()) {
    if (child->getTraits().check(ShadowNodeTraits::Trait::AnonymousBox)) {
      return const_cast<YogaLayoutableShadowNode*>(child.get());
    }
  }
  return nullptr;
}

ListMarkerSink* markerSinkOf(const YogaLayoutableShadowNode& item) {
  return dynamic_cast<ListMarkerSink*>(markerBoxOf(item));
}

} // namespace

/*
 * Hands an anonymous box the paragraph attributes this block decided for its
 * text (`text-overflow`, `line-clamp`), beside the cascade it is configured
 * with. The attributes depend on this node's own props and on the cascade's
 * `white-space`, both of which are known wherever the cascade is handed over,
 * so every handoff site calls this. A no-op for anything but a text run.
 */
void YogaLayoutableShadowNode::stampRunParagraphAttributes(
    YogaLayoutableShadowNode& box,
    const TextAttributes& cascade) const {
  auto* accessor = dynamic_cast<InlineTextContentAccessor*>(&box);
  if (accessor == nullptr) {
    return;
  }
  if (const auto* baseViewProps = viewPropsOf(*this)) {
    accessor->setContentParagraphAttributes(
        baseViewProps->runParagraphAttributes(cascade));
  }
}

/*
 * Generates a list item's marker (css-lists-3 §3). This runs on the list
 * CONTAINER, not the item, for one reason: a marker's text depends on the
 * item's position among its siblings, and a shadow node has no parent pointer,
 * so an item cannot count itself. The container has its children in order.
 *
 * It runs before layout, so the marker is part of what the item measures.
 */
std::optional<ListMarker> YogaLayoutableShadowNode::nextListMarkerIfChanged(
    const YogaLayoutableShadowNode& child) {
  if (domNameOf(child) != "li") {
    return std::nullopt;
  }

  const auto* sink = markerSinkOf(child);
  if (sink == nullptr) {
    // Nothing to put a marker on: the item has no inline content of its own.
    return std::nullopt;
  }

  const auto ordinal = listContext_.nextOrdinal++;
  auto marker = ListMarker{
      .text = listMarkerText(listContext_.type, ordinal),
      .outside = listContext_.position == ListStylePosition::Outside,
      .symbolic = isSymbolicListStyleType(listContext_.type)};

  if (sink->getListMarker() == marker) {
    return std::nullopt;
  }
  return marker;
}

void YogaLayoutableShadowNode::assignListMarker(
    YogaLayoutableShadowNode& item,
    const ListMarker& marker) {
  auto* box = markerBoxOf(item);
  dynamic_cast<ListMarkerSink&>(*box).setListMarker(marker);
  // The item lays its marker out, measuring an `inside` one with its content
  // and publishing an `outside` one beside it, so Yoga's cached layout is
  // stale the moment the marker changes: the item's own when it measures its
  // run, the box's otherwise.
  auto& measured = item.elidedInlineRun() == box ? item : *box;
  measured.yogaNode_.markDirtyAndPropagate();
}

/*
 * Reads the list properties off this node's own props, once per layout, so the
 * per-child work above is a lookup rather than a parse.
 */
void YogaLayoutableShadowNode::prepareListContext(int depth) {
  listContext_ = ListContext{};
  const auto* boxProps = dynamic_cast<const ElementBoxProps*>(getProps().get());
  if (boxProps == nullptr) {
    return;
  }
  const auto name = boxProps->domNodeName();
  const auto ordered = name == "ol";
  // `<menu>` is a list of commands and the HTML Standard renders it exactly
  // as `<ul>` (html.css groups them for both margins and the disc marker).
  if (!ordered && name != "ul" && name != "menu") {
    return;
  }

  listContext_.isList = true;
  // An unordered list with no authored type takes the UA bullet for its depth
  // — disc, then circle, then square — which is how `ul ul { … }` in a UA
  // stylesheet behaves without needing an ancestor walk.
  const auto fallback =
      ordered ? ListStyleType::Decimal : nestedBulletForDepth(depth);
  listContext_.type =
      listStyleTypeFromString(boxProps->listStyleTypeValue, fallback);
  listContext_.position = listStylePositionFromString(
      boxProps->listStylePositionValue, ListStylePosition::Outside);
  // `<ol start>` seeds the counter; unordered lists always count from 1.
  listContext_.nextOrdinal = ordered ? boxProps->start : 1;
}

void YogaLayoutableShadowNode::configureYogaTree(
    float pointScaleFactor,
    Float fontSizeMultiplier,
    YGErrata defaultErrata,
    bool swapLeftAndRight,
    const EnvironmentValues& inheritedEnvironment) {
  ensureUnsealed();

  const auto* viewProps = viewPropsOf(*this);
  const auto environmentValues = viewProps != nullptr
      ? viewProps->resolveEnvironment(inheritedEnvironment)
      : inheritedEnvironment;

  if (yogaChildrenNeedInlineRebuild_) {
    // The one deferred rebuild for all the inline appends since construction.
    updateYogaChildren();
    ensureConsistency();
  }

  prepareListContext(listDepth_);

  // Set state on our own Yoga node
  YGErrata errata = resolveErrata(defaultErrata);
  YGConfigSetErrata(&yogaConfig_, errata);
  YGConfigSetPointScaleFactor(&yogaConfig_, pointScaleFactor);

  // A measurable node's measurement depends on `fontSizeMultiplier`, but unlike
  // `pointScaleFactor` it is not part of the Yoga config, so a change does not
  // invalidate Yoga's layout cache. Dirty the node when it changes to force
  // re-measurement. We propagate up to the root so an unchanged, still-cached
  // ancestor isn't skipped by `calculateLayoutInternal` before reaching us. An
  // owner that is already dirty stops it; the child loop below covers that.
  if (getTraits().check(ShadowNodeTraits::Trait::MeasurableYogaNode) &&
      !floatEquality(
          getLayoutMetrics().fontSizeMultiplier, fontSizeMultiplier)) {
    yogaNode_.markDirtyAndPropagate();
  }

  // An `env()` in this node's style resolves HERE, which is the first moment in
  // a layout pass that both the unresolved style and the surface's environment
  // are in hand — and it is before Yoga is asked anything, so the value is an
  // input to the first layout rather than a correction to it.
  //
  // Re-running `updateYogaProps` rather than patching the style in place,
  // because the style Yoga holds is derived from props by more than one step
  // (the logical aliases, the block and inline-atomic adjustments) and writing
  // over the finished article would have to repeat all of them. Guarded on the
  // environment having actually moved, so the ordinary case — every layout
  // after the first, with nothing rotated — costs one comparison.
  //
  // Recorded on EVERY node and not only on the ones with an `env()` in them,
  // because the skip test below asks each child what environment it was
  // configured against: a node that never answered would look stale forever and
  // its whole subtree would reconfigure on every single layout.
  if (environmentGeneration_ != environmentValues.generation) {
    environmentGeneration_ = environmentValues.generation;
    if (!static_cast<const YogaStylableProps&>(*props_)
             .environmentDependencies.empty()) {
      updateYogaProps(environmentValues);
    }
  }

  // TODO: `swapLeftAndRight` modified backing props and cannot be undone
  if (swapLeftAndRight) {
    swapStyleLeftAndRight();
  }

  yogaTreeHasBeenConfigured_ = true;

  // Element-tree cascade of inheritable text attributes: fold this node's
  // inheritable props into the effective attributes assigned by our parent,
  // then hand the result to children below. Nothing but consumers stores the
  // result (setInheritedCascade below); Views carry only the received pointer
  // the change detection compares against.
  //
  // The flag is read once: the getter is a cross-module call ending in a
  // sequentially-consistent atomic load, and the child loop below asks per
  // child.
  const bool stringChildrenEnabled =
      ReactNativeFeatureFlags::enableStringChildren();

  auto effectiveCascade = receivedTextAttributes_;
  if (stringChildrenEnabled) {
    if (const auto* baseViewProps = viewPropsOf(*this);
        baseViewProps != nullptr && baseViewProps->hasInheritedTextProps) {
      // Copy-on-write: only a node that actually carries inheritable props
      // establishes a new cascade object; everyone else keeps sharing.
      auto next = std::make_shared<TextAttributes>(*effectiveCascade);
      baseViewProps->applyInheritedTextAttributes(*next);
      effectiveCascade = std::move(next);
    }

    if (getTraits().check(ShadowNodeTraits::Trait::TextCascadeConsumer)) {
      setInheritedCascade(effectiveCascade);
    }
  }

  /*
   * The base an `em` LENGTH on this element multiplies: its own computed font
   * size, at the scale it is actually DRAWN at.
   *
   * Not the same `em` as the one on `font-size` itself, which is the INHERITED
   * size — that one is resolved inside the fold, where the parent's value is
   * still in hand. Two rules, one unit, one step apart (css-values-4 §5.1.1).
   *
   * ## Why a length scales here and a font-size does not
   *
   * The user's text-size setting arrives as a multiplier that the TEXT layer
   * applies when it draws. A font-size therefore must be left unscaled — it
   * will be scaled later, and scaling it here would apply the setting twice.
   * A margin has no such later step: layout is the last word on it, so its
   * base has to be the size the text beside it ends up at.
   *
   * A heading needs no such step here: it resolves through `TextRoleMetrics`,
   * whose sizes are published already scaled.
   */
  const Float usedScale = usedFontScale(fontSizeMultiplier);
  const Float emBase = effectiveCascade->fontSize * usedScale;
  /*
   * `rem` is the ROOT element's size, which here is font-size's initial value:
   * the root is the surface root, and an app has no way to state a size on it
   * (`DOM-CSS-LIMITATION(rem-root-is-the-unstylable-surface-root)`), so it
   * cannot differ from that value and is read rather than carried.
   */
  const Float remBase = TextAttributes::initialFontSize() * usedScale;
  applyCascadeDependentStyles(emBase, remBase);

  // Recursively propagate the configuration to child nodes. If a child was
  // already configured as part of a previous ShadowTree generation, we only
  // need to reconfigure it if the context values passed to the Node have
  // changed.
  for (size_t i = 0; i < yogaLayoutableChildren_.size(); i++) {
    const auto& child = *yogaLayoutableChildren_[i];
    auto childLayoutMetrics = child.getLayoutMetrics();
    auto childErrata = YGConfigGetErrata(&child.yogaConfig_);

    // The layout-context skip guard below is not enough on its own: when an
    // ancestor's inheritable text prop changes but a descendant subtree is
    // otherwise unchanged (same props, same layout context), the new cascade
    // value must still reach its anonymous IFC boxes. A changed cascade is
    // detected by comparing against what this child was handed last time. A
    // boundary child (`all: 'initial'`) restarts from the defaults, so it is
    // handed those; a child with no consumer anywhere below it has nothing
    // that could observe the cascade, so it neither compares nor receives.
    const auto childTraits = child.getTraits();
    const bool childIsBoundary =
        childTraits.check(ShadowNodeTraits::Trait::InheritanceBoundary);
    const auto& cascadeForChild =
        childIsBoundary ? defaultCascadeTextAttributes() : effectiveCascade;
    const bool childObservesCascade = childIsBoundary ||
        childTraits.check(ShadowNodeTraits::Trait::TextCascadeConsumer) ||
        // A relative LENGTH reads the cascade without any text to show for it.
        childTraits.check(ShadowNodeTraits::Trait::ResolvesRelativeLength) ||
        childTraits.check(ShadowNodeTraits::Trait::SubtreeHasCascadeDependents);
    const bool cascadeChanged = stringChildrenEnabled && childObservesCascade &&
        child.receivedTextAttributes_ != cascadeForChild &&
        !(*child.receivedTextAttributes_ == *cascadeForChild);

    const auto* childViewProps = viewPropsOf(child);
    const auto childEnvironment = childViewProps != nullptr
        ? childViewProps->resolveEnvironment(environmentValues)
        : environmentValues;
    if (child.yogaTreeHasBeenConfigured_ && !cascadeChanged &&
        childLayoutMetrics.pointScaleFactor == pointScaleFactor &&
        floatEquality(
            childLayoutMetrics.fontSizeMultiplier, fontSizeMultiplier) &&
        childLayoutMetrics.wasLeftAndRightSwapped == swapLeftAndRight &&
        // A subtree configured against a different environment has stale
        // `env()`s in it, however unchanged it is in every other respect. The
        // comparison is against the child's own record rather than a flag on
        // this node, because the walk reaches a child by more than one route.
        child.environmentGeneration_ == childEnvironment.generation &&
        childErrata == child.resolveErrata(errata)) {
      continue;
    }

    /*
     * Two different questions, and both have to be yes.
     *
     * `doesOwn` asks whether the child is in this node's LAYOUT tree, which is
     * all a Yoga owner pointer can answer. Whether the child is exclusively
     * OURS — safe to write through a `const_cast` — is a fact about the shadow
     * revision, and the node itself is the only thing that knows it.
     *
     * Asking only the first is how a published node got mutated here: a cloned
     * container adopts its unchanged children into its Yoga tree, so the owner
     * pointer says yes while those children are still the sealed ones the
     * committed revision is holding. `receivedTextAttributes_`, `listDepth_`
     * and `markDirtyAndPropagate()` all landed in shared state, and the
     * recursion below then aborted on the assert — in debug. In release
     * nothing was sealed at all and it simply corrupted quietly.
     *
     * Published means someone else may hold it, so the else-branch clones,
     * which is what
     * copy-on-write is for. It cannot race: an unpublished node is unreachable
     * by any other commit, because a commit reaches nodes only through a
     * published revision and everything in one is published.
     */
    if (doesOwn(child) && !child.isPublished()) {
      auto& mutableChild = const_cast<YogaLayoutableShadowNode&>(child);
      if (childObservesCascade) {
        mutableChild.receivedTextAttributes_ = cascadeForChild;
        stampRunParagraphAttributes(mutableChild, *cascadeForChild);
      }
      // Nesting depth, so a nested `<ul>` can take the next UA bullet without
      // walking ancestors it has no pointer to.
      mutableChild.listDepth_ = listDepth_ + (listContext_.isList ? 1 : 0);
      // An anonymous IFC box measures and paints from the cascade. A cascade
      // change that does not alter size (e.g. `color`) leaves Yoga's cached
      // layout valid, so the box would never be revisited and its containing
      // View would never republish the run. Dirty it to force a re-measure and
      // a state republish with the new attributes.
      if (cascadeChanged &&
          mutableChild.getTraits().check(
              ShadowNodeTraits::Trait::AnonymousBox)) {
        mutableChild.yogaNode_.markDirtyAndPropagate();
      }
      mutableChild.configureYogaTree(
          pointScaleFactor,
          fontSizeMultiplier,
          child.resolveErrata(errata),
          swapLeftAndRight,
          environmentValues);
    } else {
      auto& clonedChild = cloneChildInPlace(i);
      if (childObservesCascade) {
        clonedChild.receivedTextAttributes_ = cascadeForChild;
        stampRunParagraphAttributes(clonedChild, *cascadeForChild);
      }
      clonedChild.listDepth_ = listDepth_ + (listContext_.isList ? 1 : 0);
      clonedChild.configureYogaTree(
          pointScaleFactor,
          fontSizeMultiplier,
          errata,
          swapLeftAndRight,
          environmentValues);
    }

    // An in-place clone can come back dirty without dirtying this node, from
    // `setSize()` in a descriptor's `adopt()` or from `completeClone()`.
    // Apply the rule of `updateYogaChildren()` so Yoga doesn't skip it.
    const auto& updatedYogaNode = yogaLayoutableChildren_[i]->yogaNode_;
    if (updatedYogaNode.isDirty() && !yogaNode_.isDirty() &&
        yogaNode_.style().display() != yoga::Display::None) {
      yogaNode_.setDirty(true);
    }
  }

  // An elided anonymous box is not among the Yoga children the loop above
  // walks, so it would never be configured and the cascade would stop dead at
  // the container: its text would fall back to the default font. Configure it
  // here with the cascade its container resolved.
  if (auto* boxPtr = elidedInlineRun()) {
    auto& box = *boxPtr;
    box.ensureUnsealed();
    box.receivedTextAttributes_ = effectiveCascade;
    stampRunParagraphAttributes(box, *effectiveCascade);
    box.listDepth_ = listDepth_ + (listContext_.isList ? 1 : 0);
    box.configureYogaTree(
        pointScaleFactor,
        fontSizeMultiplier,
        errata,
        swapLeftAndRight,
        environmentValues);
  }

  // An anonymous IFC box is a Yoga LEAF: the inline content it wraps —
  // including atomic inlines like `inline-block` and `<img>` — hangs off it as
  // SHADOW children, never as Yoga children. The loop above walks
  // `yogaLayoutableChildren_`, so without this the cascade stopped dead at the
  // anonymous box and an atomic inline's text fell back to the default font,
  // rendering visibly smaller than the text around it.
  //
  // A child a committed revision still holds is left untouched; it takes the
  // cascade on the clone its containing View's attachment layout makes of it
  // (`layoutInlineAttachments`).
  if (ReactNativeFeatureFlags::enableStringChildren() &&
      getTraits().check(ShadowNodeTraits::Trait::AnonymousBox)) {
    for (const auto& child : getChildren()) {
      auto* layoutableChild =
          YogaLayoutableShadowNode::asYogaLayoutable(*child);
      if (layoutableChild == nullptr || layoutableChild->isPublished()) {
        continue;
      }
      const_cast<YogaLayoutableShadowNode&>(*layoutableChild)
          .receiveCascade(effectiveCascade);
    }
  }

  // Markers are assigned in their own pass, once every child is configured:
  // the anonymous box a marker attaches to is created during the child's own
  // configuration, and the loop above deliberately skips children whose
  // configuration is unchanged — which would drop items out of the count.
  //
  // A marker changes while its item does not when the list's style changes or
  // an item before it comes or goes, so the item can be one the loop above
  // skipped, and not this node's to write. The new marker then goes on a
  // clone, configured as the loop configures one.
  if (listContext_.isList) {
    for (size_t i = 0; i < yogaLayoutableChildren_.size(); i++) {
      const auto& child = *yogaLayoutableChildren_[i];
      const auto marker = nextListMarkerIfChanged(child);
      if (!marker) {
        continue;
      }
      if (doesOwn(child) && !child.isPublished()) {
        assignListMarker(const_cast<YogaLayoutableShadowNode&>(child), *marker);
      } else {
        auto& clonedChild = cloneChildInPlace(i);
        clonedChild.listDepth_ = listDepth_ + 1;
        clonedChild.configureYogaTree(
            pointScaleFactor,
            fontSizeMultiplier,
            errata,
            swapLeftAndRight,
            environmentValues);
        assignListMarker(clonedChild, *marker);
      }
      // Yoga reaches the item only through a dirty list, and nothing else need
      // dirty it: `list-style-type` is not a Yoga style, and a clone starts out
      // dirty, so dirtying what measures its marker stops at the item.
      yogaNode_.markDirtyAndPropagate();
    }
  }
}

YGErrata YogaLayoutableShadowNode::resolveErrata(YGErrata defaultErrata) const {
  // This runs for every child on every layout, and almost no node is a
  // LayoutConformance node, so a failing `dynamic_cast` would be the common
  // case. The class is final and its component name is defined once, in
  // LayoutConformanceShadowNode.cpp, so comparing component handles is
  // equivalent.
  if (getComponentHandle() == LayoutConformanceShadowNode::Handle()) {
    const auto& layoutConformanceNode =
        static_cast<const LayoutConformanceShadowNode&>(*this);
    switch (layoutConformanceNode.getConcreteProps().mode) {
      case LayoutConformance::Strict:
        // CSS Flexbox §4.5 automatic minimum sizing is the spec-compliant
        // behaviour, so strict conformance should adopt it — but its probe
        // walks measure callbacks with `AtMost 0`, which can surface latent
        // bugs in platform measure overrides. Gate the rollout behind a
        // feature flag so the behaviour can be ramped independently of strict
        // conformance: when enabled, clear every errata bit (fully
        // spec-compliant); when disabled (default), keep
        // `MinSizeUndefinedInsteadOfAuto` set so strict subtrees preserve
        // today's behaviour and the auto-min probe stays explicitly opt-in
        // via `YogaConfig` setup.
        return ReactNativeFeatureFlags::enableFlexboxAutoMinSizeInStrictMode()
            ? YGErrataNone
            : YGErrataMinSizeUndefinedInsteadOfAuto;
      case LayoutConformance::Compatibility:
        return YGErrataAll;
    }
  }

  // An anonymous inline run is its box's own text, not a flex item
  // (css-flexbox-1 §4 makes items of a flex container's children, and a block
  // container's text is not one), so the automatic minimum below is not its:
  // the run wraps at the width its box gives it. With the minimum, a run
  // stood at its longest word past its box's `max-width`, and a message a
  // third of a point too wide for its balloon's column landed on one line
  // where the composer had shown it on two. The run's content still reaches
  // the box's own minimum through the probe, which walks into it. The bit is
  // set here rather than left as it came: a parent hands its children the
  // errata it resolved for itself, with the bit already cleared.
  if (dynamic_cast<const InlineTextContentAccessor*>(this) != nullptr) {
    return defaultErrata | YGErrataMinSizeUndefinedInsteadOfAuto;
  }

  // The web's automatic minimum size (css-flexbox-1 §4.5): a flex item does
  // not shrink below its content unless it says so (`min-width: 0`, or an
  // overflow that is not visible). Yoga keeps the legacy errata that leaves an
  // unset minimum at nothing; with it, a row that ran out of room squeezed a
  // toolbar's tabs and a wizard's step labels to nothing where a browser
  // overflows, and a `<button>` had to refuse to shrink at all to keep its
  // label whole. The fork's web layout turns the minimum on with its other
  // web behaviours.
  //
  // It also shares a line's free space the way css-flexbox-1 §9.7 does, by
  // every flexible item's factor. Yoga's legacy first pass divides each
  // item's share by a total that drops as the items before it freeze, so an
  // item frozen at its minimum hands the next a larger share, which can
  // freeze it too: a settings dialog's row of section buttons froze every
  // button at its padding, the line then had room to spare, and every button
  // went back to its full label.
  //
  // And it places an absolutely positioned box against the web's containing
  // block (CSS2 §10.1, css-position-3 §4.1): the padding box of its nearest
  // positioned ancestor, which its percentages are of, with the box at the
  // content edge where it states no inset. Yoga's legacy errata take the
  // percentages of the content box and leave the box at the padding edge: a
  // tab's hover pill, `inset: 0` with `width: 100%`, stopped short of the tab's
  // label by its padding.
  if (ReactNativeFeatureFlags::enableYogaDisplayBlock()) {
    return defaultErrata &
        ~(YGErrataMinSizeUndefinedInsteadOfAuto |
          YGErrataFlexFirstPassUsesRunningTotals |
          YGErrataAbsolutePercentAgainstInnerSize |
          YGErrataAbsolutePositionWithoutInsetsExcludesPadding);
  }
  return defaultErrata;
}

void YogaLayoutableShadowNode::receiveCascade(
    const std::shared_ptr<const TextAttributes>& cascade) {
  ensureUnsealed();
  receivedTextAttributes_ = cascade;
  if (getTraits().check(ShadowNodeTraits::Trait::TextCascadeConsumer)) {
    setInheritedCascade(cascade);
  }
}

YogaLayoutableShadowNode& YogaLayoutableShadowNode::cloneChildInPlace(
    size_t layoutableChildIndex) {
  ensureUnsealed();

  const auto& childNode = *yogaLayoutableChildren_[layoutableChildIndex];

  // TODO: Why does this not use `ShadowNodeFragment::statePlaceholder()` like
  // `adoptYogaChild()`?
  auto clonedChildNode = childNode.clone(
      {.props = ShadowNodeFragment::propsPlaceholder(),
       .children = ShadowNodeFragment::childrenPlaceholder(),
       .state = childNode.getState()});

  if (childNode.getTraits().check(ShadowNodeTraits::Trait::AnonymousBox)) {
    auto box = std::static_pointer_cast<YogaLayoutableShadowNode>(
        std::move(clonedChildNode));
    // The run is in the Yoga tree only. Keep the two lists of boxes in sync.
    auto run = std::find_if(
        anonymousTextContentChildren_.begin(),
        anonymousTextContentChildren_.end(),
        [&](const auto& candidate) { return candidate.get() == &childNode; });
    react_native_assert(run != anonymousTextContentChildren_.end());
    box->yogaNode_.setDirty(childNode.yogaNode_.isDirty());
    box->yogaNode_.setOwner(&yogaNode_);
    yogaNode_.replaceChild(&box->yogaNode_, layoutableChildIndex);
    yogaLayoutableChildren_[layoutableChildIndex] = box;
    *run = std::move(box);
    return **run;
  }

  replaceChild(childNode, clonedChildNode, layoutableChildIndex);
  return static_cast<YogaLayoutableShadowNode&>(*clonedChildNode);
}

void YogaLayoutableShadowNode::setSize(Size size) const {
  ensureUnsealed();

  auto style = yogaNode_.style();
  style.setDimension(
      yoga::Dimension::Width, yoga::StyleSizeLength::points(size.width));
  style.setDimension(
      yoga::Dimension::Height, yoga::StyleSizeLength::points(size.height));
  yogaNode_.setStyle(style);
  yogaNode_.setDirty(true);
}

void YogaLayoutableShadowNode::setPadding(RectangleEdges<Float> padding) const {
  ensureUnsealed();

  auto style = yogaNode_.style();

  auto leftPadding = yoga::StyleLength::points(padding.left);
  auto topPadding = yoga::StyleLength::points(padding.top);
  auto rightPadding = yoga::StyleLength::points(padding.right);
  auto bottomPadding = yoga::StyleLength::points(padding.bottom);

  if (leftPadding != style.padding(yoga::Edge::Left) ||
      topPadding != style.padding(yoga::Edge::Top) ||
      rightPadding != style.padding(yoga::Edge::Right) ||
      bottomPadding != style.padding(yoga::Edge::Bottom)) {
    style.setPadding(yoga::Edge::Top, yoga::StyleLength::points(padding.top));
    style.setPadding(yoga::Edge::Left, yoga::StyleLength::points(padding.left));
    style.setPadding(
        yoga::Edge::Right, yoga::StyleLength::points(padding.right));
    style.setPadding(
        yoga::Edge::Bottom, yoga::StyleLength::points(padding.bottom));
    yogaNode_.setStyle(style);
    yogaNode_.setDirty(true);
  }
}

void YogaLayoutableShadowNode::setPositionType(
    YGPositionType positionType) const {
  ensureUnsealed();

  auto style = yogaNode_.style();
  style.setPositionType(yoga::scopedEnum(positionType));
  yogaNode_.setStyle(style);
  yogaNode_.setDirty(true);
}

void YogaLayoutableShadowNode::layoutTree(
    LayoutContext layoutContext,
    LayoutConstraints layoutConstraints) {
  ensureUnsealed();

  TraceSection s1("YogaLayoutableShadowNode::layoutTree");

  bool swapLeftAndRight = layoutContext.swapLeftAndRightInRTL &&
      layoutConstraints.layoutDirection == LayoutDirection::RightToLeft;

  {
    TraceSection s2("YogaLayoutableShadowNode::configureYogaTree");
    configureYogaTree(
        layoutContext.pointScaleFactor,
        layoutContext.fontSizeMultiplier,
        YGErrataAll /*defaultErrata*/,
        swapLeftAndRight,
        layoutContext.environmentValues);
  }

  auto minimumSize = layoutConstraints.minimumSize;
  auto maximumSize = layoutConstraints.maximumSize;

  // The caller must ensure that layout constraints make sense.
  // Values cannot be NaN.
  react_native_assert(!std::isnan(minimumSize.width));
  react_native_assert(!std::isnan(minimumSize.height));
  react_native_assert(!std::isnan(maximumSize.width));
  react_native_assert(!std::isnan(maximumSize.height));
  // Values cannot be negative.
  react_native_assert(minimumSize.width >= 0);
  react_native_assert(minimumSize.height >= 0);
  react_native_assert(maximumSize.width >= 0);
  react_native_assert(maximumSize.height >= 0);
  // Minimum size cannot be infinity.
  react_native_assert(!std::isinf(minimumSize.width));
  react_native_assert(!std::isinf(minimumSize.height));

  // Yoga C++ API (and `YGNodeCalculateLayout` function particularly)
  // does not allow to specify sizing modes (see
  // https://www.w3.org/TR/css-sizing-3/#auto-box-sizes) explicitly. Instead,
  // it infers these from styles associated with the root node. To pass the
  // actual layout constraints to Yoga we represent them as
  // `(min/max)(Height/Width)` style properties. Also, we pass `ownerWidth` &
  // `ownerHeight` to allow proper calculation of relative (e.g. specified in
  // percents) style values.

  auto& yogaStyle = yogaNode_.style();

  auto ownerWidth = yogaFloatFromFloat(maximumSize.width);
  auto ownerHeight = yogaFloatFromFloat(maximumSize.height);

  yogaStyle.setMaxDimension(
      yoga::Dimension::Width, yoga::StyleSizeLength::points(maximumSize.width));

  yogaStyle.setMaxDimension(
      yoga::Dimension::Height,
      yoga::StyleSizeLength::points(maximumSize.height));

  yogaStyle.setMinDimension(
      yoga::Dimension::Width, yoga::StyleSizeLength::points(minimumSize.width));

  yogaStyle.setMinDimension(
      yoga::Dimension::Height,
      yoga::StyleSizeLength::points(minimumSize.height));

  auto direction =
      yogaDirectionFromLayoutDirection(layoutConstraints.layoutDirection);

  threadLocalLayoutContext = layoutContext;

  {
    TraceSection s3("YogaLayoutableShadowNode::YGNodeCalculateLayout");
    YGNodeCalculateLayout(&yogaNode_, ownerWidth, ownerHeight, direction);
  }

  // Update layout metrics for root node. Updated for children in
  // YogaLayoutableShadowNode::layout
  if (yogaNode_.getHasNewLayout()) {
    auto layoutMetrics = layoutMetricsFromYogaNode(yogaNode_);
    layoutMetrics.pointScaleFactor = layoutContext.pointScaleFactor;
    layoutMetrics.fontSizeMultiplier = layoutContext.fontSizeMultiplier;
    layoutMetrics.wasLeftAndRightSwapped = swapLeftAndRight;
    setLayoutMetrics(layoutMetrics);
    yogaNode_.setHasNewLayout(false);
  }

  layout(layoutContext);
}

static EdgeInsets calculateOverflowInset(
    Rect contentFrame,
    Rect contentBounds) {
  auto size = contentFrame.size;
  auto overflowInset = EdgeInsets{};
  overflowInset.left = std::min(contentBounds.getMinX(), Float{0.0});
  overflowInset.top = std::min(contentBounds.getMinY(), Float{0.0});
  overflowInset.right =
      -std::max(contentBounds.getMaxX() - size.width, Float{0.0});
  overflowInset.bottom =
      -std::max(contentBounds.getMaxY() - size.height, Float{0.0});
  return overflowInset;
}

/*
 * Where the container's own inline run sits inside its content box.
 *
 * `align-content` on a block container (css-align-3 §5.3) treats the contents
 * as a SINGLE alignment subject. Yoga implements that for a container with
 * Yoga children by offsetting them, but a container whose content is BARE TEXT
 * has none: the run is an elided anonymous box that Yoga never sees, so the
 * offset had nothing to move and the text stayed at the block-start edge.
 *
 * That is every `<button>` whose label is text, which is most of them. The
 * user-agent sheet gives a button `align-content: center` and a 44pt minimum
 * touch height, and its label is ~34pt of content — so the 10pt of slack all
 * fell below the words and the label sat visibly high in the pill.
 *
 * The run is measured again here rather than remembered from Yoga's measure
 * pass, which would have cost a field on `LayoutResults` — a struct every Yoga
 * node in every tree carries, and one already at its memory budget. The
 * measurement is the same question Yoga just asked, with the same constraints,
 * so the text measure cache answers it; and nothing reaches this at all unless
 * the container asked to be aligned.
 */
Rect YogaLayoutableShadowNode::alignedInlineRunFrame(
    YogaLayoutableShadowNode& box,
    const LayoutContext& layoutContext) const {
  auto contentFrame = getLayoutMetrics().getContentFrame();

  const auto align = yogaNode_.style().alignContent();
  // The positional values, plus the distribution values that collapse onto
  // them for a single subject — the same set the Yoga block path aligns by.
  const bool toCenter = align == yoga::Align::Center ||
      align == yoga::Align::SpaceAround || align == yoga::Align::SpaceEvenly;
  const bool toEnd = align == yoga::Align::FlexEnd;
  if (!toCenter && !toEnd) {
    return contentFrame;
  }

  auto constraints = LayoutConstraints{};
  constraints.maximumSize = Size{
      .width = contentFrame.size.width,
      .height = std::numeric_limits<Float>::infinity()};
  constraints.layoutDirection = getLayoutMetrics().layoutDirection;
  constraints.floatExclusions = floatExclusions();
  const auto runSize = box.measureContent(layoutContext, constraints);

  const Float freeSpace = contentFrame.size.height - runSize.height;
  // Only ever moves the run DOWN, for the reason the Yoga path gives: content
  // taller than its box stays anchored at the block-start edge rather than
  // spilling out of the top, where it could not be scrolled back into view.
  if (!(freeSpace > 0)) {
    return contentFrame;
  }

  contentFrame.origin.y += toEnd ? freeSpace : freeSpace / 2;
  contentFrame.size.height = runSize.height;
  return contentFrame;
}

void YogaLayoutableShadowNode::layout(LayoutContext layoutContext) {
  // Reading data from a dirtied node does not make sense.
  react_native_assert(!YGNodeIsDirty(&yogaNode_));

  // An elided anonymous box gets no frame from Yoga, because it is not a Yoga
  // child. It fills this container's content box — that is what being the
  // container's own inline formatting context means — and everything
  // downstream (run publishing, fragment rects, attachment placement) reads
  // that frame. `align-content` is the one thing that moves it off the
  // block-start edge.
  if (auto* boxPtr = elidedInlineRun()) {
    auto& box = *boxPtr;
    box.yogaNode_.setLayoutDirection(yogaNode_.getLayout().direction());
    auto boxMetrics = getLayoutMetrics();
    boxMetrics.frame = alignedInlineRunFrame(box, layoutContext);
    box.ensureUnsealed();
    box.setLayoutMetrics(boxMetrics);
  }

  const auto& yogaChildren = yogaNode_.getChildren();
  for (size_t childIndex = 0; childIndex < yogaChildren.size(); childIndex++) {
    auto* childYogaNode = yogaChildren[childIndex];
    auto* childNodePtr = &shadowNodeFromContext(childYogaNode);

    // Verifying that the Yoga node belongs to the ShadowNode.
    react_native_assert(&childNodePtr->yogaNode_ == childYogaNode);

    if (childYogaNode->getHasNewLayout()) {
      childYogaNode->setHasNewLayout(false);

      // Reading data from a dirtied node does not make sense.
      react_native_assert(!childYogaNode->isDirty());

      // We must copy layout metrics from Yoga node only once (when the parent
      // node exclusively ownes the child node).
      react_native_assert(YGNodeGetOwner(childYogaNode) == &yogaNode_);

      /*
       * The last line of defence for structural sharing: a child that is
       * still SEALED here is shared with a committed tree, and writing its
       * metrics would mutate that tree — an `Attempt to mutate a sealed
       * object` abort in Debug, and in Release (where the seal is compiled
       * out) silently corrupted old-generation metrics. The contract that is
       * supposed to prevent this — Yoga's clone-node callback plus
       * `configureYogaTree`'s ownership adoption — recognises foreign
       * children BY their yoga owner, and interleaved generations (a React
       * commit racing a state-progression commit, as an image `onLoad`
       * handler's setState produces) can launder a shared child through an
       * owner-resetting detach so that it arrives here wearing this parent's
       * ownership. Clone it in place, exactly as the callback would have,
       * and lay out the clone. `isPublished()`, not the seal: a release
       * build has no seal.
       */
      if (childNodePtr->isPublished() && !this->isPublished()) {
        auto& clonedChild = cloneChildInPlace(childIndex);
        childYogaNode = &clonedChild.yogaNode_;
        childYogaNode->setHasNewLayout(false);
        childNodePtr = &clonedChild;
      }
      auto& childNode = *childNodePtr;

      // `setLayoutMetrics` below enforces the seal when the metrics change.
      // Identical metrics on a node shared with a sealed tree are a no-op,
      // not a mutation.

      auto newLayoutMetrics = layoutMetricsFromYogaNode(*childYogaNode);
      newLayoutMetrics.pointScaleFactor = layoutContext.pointScaleFactor;
      newLayoutMetrics.fontSizeMultiplier = layoutContext.fontSizeMultiplier;
      // Store the swap that `configureYogaTree` applied, which comes from the
      // root, not this node's direction. Otherwise a `direction` override never
      // matches the skip check there and is configured again on every pass.
      newLayoutMetrics.wasLeftAndRightSwapped =
          layoutMetrics_.wasLeftAndRightSwapped;

      // Child node's layout has changed. When a node is added to
      // `affectedNodes`, onLayout event is called on the component. Comparing
      // `newLayoutMetrics.frame` with `childNode.getLayoutMetrics().frame` to
      // detect if layout has not changed is not advised, please refer to
      // D22999891 for details.
      if (layoutContext.affectedNodes != nullptr) {
        layoutContext.affectedNodes->push_back(&childNode);
      }

      childNode.setLayoutMetrics(newLayoutMetrics);

      if (newLayoutMetrics.displayType != DisplayType::None) {
        childNode.layout(layoutContext);
      }
    }
  }

  if (YGNodeStyleGetOverflow(&yogaNode_) == YGOverflowVisible) {
    // Note that the parent node's overflow layout is NOT affected by its
    // transform matrix. That transform matrix is applied on the parent node
    // as well as all of its child nodes, which won't cause changes on the
    // overflowInset values. A special note on the scale transform -- the
    // scaled layout may look like it's causing overflowInset changes, but
    // it's purely cosmetic and will be handled by pixel density conversion
    // logic later when render the view. The actual overflowInset value is not
    // changed as if the transform is not happening here.
    auto contentBounds = getContentBounds();
    layoutMetrics_.overflowInset =
        calculateOverflowInset(layoutMetrics_.frame, contentBounds);
  } else {
    layoutMetrics_.overflowInset = {};
  }
}

Rect YogaLayoutableShadowNode::getContentBounds() const {
  auto contentBounds = Rect{};

  for (auto childYogaNode : yogaNode_.getChildren()) {
    auto& childNode = shadowNodeFromContext(childYogaNode);

    // Verifying that the Yoga node belongs to the ShadowNode.
    react_native_assert(&childNode.yogaNode_ == childYogaNode);

    auto layoutMetricsWithOverflowInset = childNode.getLayoutMetrics();
    if (layoutMetricsWithOverflowInset.displayType != DisplayType::None) {
      auto hitSlop = childNode.getTraits().check(ShadowNodeTraits::ViewKind)
          ? static_cast<const ViewProps&>(*childNode.getProps()).hitSlop
          : EdgeInsets{};

      // The contentBounds should always union with existing child node layout
      // + overflowInset. The transform may in a deferred animation and not
      // applied yet.
      contentBounds.unionInPlace(insetBy(
          layoutMetricsWithOverflowInset.frame,
          layoutMetricsWithOverflowInset.overflowInset));
      contentBounds.unionInPlace(
          outsetBy(layoutMetricsWithOverflowInset.frame, hitSlop));

      auto childTransform = childNode.getTransform();
      if (childTransform != Transform::Identity()) {
        // The child node's transform matrix will affect the parent node's
        // contentBounds. We need to union with child node's after transform
        // layout here.
        contentBounds.unionInPlace(insetBy(
            layoutMetricsWithOverflowInset.frame * childTransform,
            layoutMetricsWithOverflowInset.overflowInset * childTransform));
        contentBounds.unionInPlace(outsetBy(
            layoutMetricsWithOverflowInset.frame * childTransform, hitSlop));
      }
    }
  }

  return contentBounds;
}

#pragma mark - Yoga Connectors

YGNodeRef YogaLayoutableShadowNode::yogaNodeCloneCallbackConnector(
    YGNodeConstRef /*oldYogaNode*/,
    YGNodeConstRef parentYogaNode,
    size_t childIndex) {
  TraceSection s("YogaLayoutableShadowNode::yogaNodeCloneCallbackConnector");

  auto& parentNode = shadowNodeFromContext(parentYogaNode);
  return &parentNode.cloneChildInPlace(childIndex).yogaNode_;
}

Float YogaLayoutableShadowNode::baseline(
    const LayoutContext& layoutContext,
    Size size) const {
  // With the anonymous box elided, the run's baseline is this container's:
  // the box is where the line boxes live, and Yoga has no child to ask.
  if (auto* box = elidedInlineRun()) {
    // Yoga asks during layout, before shadow-node layout metrics are updated.
    // Use the current Yoga insets and the measured size passed by the callback.
    const auto& layout = yogaNode_.getLayout();
    const auto inset = [&](yoga::PhysicalEdge edge) {
      return layout.border(edge) + layout.padding(edge);
    };
    const auto top = inset(yoga::PhysicalEdge::Top);
    return top +
        box->baseline(
            layoutContext,
            {.width = size.width - inset(yoga::PhysicalEdge::Left) -
                 inset(yoga::PhysicalEdge::Right),
             .height = size.height - top - inset(yoga::PhysicalEdge::Bottom)});
  }
  return LayoutableShadowNode::baseline(layoutContext, size);
}

Size YogaLayoutableShadowNode::measureContent(
    const LayoutContext& layoutContext,
    const LayoutConstraints& layoutConstraints) const {
  // The elided anonymous box: this container is the run's block container, so
  // it measures the run the box would have measured.
  if (auto* boxPtr = elidedInlineRun()) {
    auto& box = *boxPtr;
    // The box resolves logical edges from its own Yoga node's LAID OUT
    // direction, and an elided box is never laid out. Hand it this
    // container's, which Yoga has already resolved by the time it asks us to
    // measure.
    box.yogaNode_.setLayoutDirection(yogaNode_.getLayout().direction());
    return box.measureContent(layoutContext, layoutConstraints);
  }
  return LayoutableShadowNode::measureContent(layoutContext, layoutConstraints);
}

std::vector<FloatExclusion> YogaLayoutableShadowNode::floatExclusions() const {
  const auto& inherited = yogaNode_.getLayout().inheritedFloats();
  std::vector<FloatExclusion> exclusions;
  exclusions.reserve(inherited.size());
  for (const auto& placed : inherited) {
    // A float eats into the side it packs against, and leaves the other
    // alone; the band is already in this node's coordinates.
    const bool left = placed.side == yoga::FloatSide::Left;
    exclusions.push_back(
        FloatExclusion{
            .blockStart = placed.blockStart,
            .blockEnd = placed.blockEnd,
            .leftInset = left ? placed.inlineExtent : 0.0f,
            .rightInset = left ? 0.0f : placed.inlineExtent});
  }
  return exclusions;
}

YGSize YogaLayoutableShadowNode::yogaNodeMeasureCallbackConnector(
    YGNodeConstRef yogaNode,
    float width,
    YGMeasureMode widthMode,
    float height,
    YGMeasureMode heightMode) {
  TraceSection s("YogaLayoutableShadowNode::yogaNodeMeasureCallbackConnector");

  auto& shadowNode = shadowNodeFromContext(yogaNode);
  // Measuring may write to the node, so it must not be a committed one.
  shadowNode.ensureUnsealed();

  auto minimumSize = Size{.width = 0, .height = 0};
  auto maximumSize = Size{
      .width = std::numeric_limits<Float>::infinity(),
      .height = std::numeric_limits<Float>::infinity()};

  switch (widthMode) {
    case YGMeasureModeUndefined:
      break;
    case YGMeasureModeExactly:
      minimumSize.width = floatFromYogaFloat(width);
      maximumSize.width = floatFromYogaFloat(width);
      break;
    case YGMeasureModeAtMost:
      maximumSize.width = floatFromYogaFloat(width);
      break;
  }

  switch (heightMode) {
    case YGMeasureModeUndefined:
      break;
    case YGMeasureModeExactly:
      minimumSize.height = floatFromYogaFloat(height);
      maximumSize.height = floatFromYogaFloat(height);
      break;
    case YGMeasureModeAtMost:
      maximumSize.height = floatFromYogaFloat(height);
      break;
  }

  // The floats this content sits beside, handed down by the block container
  // that placed them and already in this node's coordinates. Carried in the
  // constraints so a measurement taken beside a float is never served from
  // cache for the same box away from one.
  auto size = shadowNode.measureContent(
      threadLocalLayoutContext,
      {.minimumSize = minimumSize,
       .maximumSize = maximumSize,
       .floatExclusions = shadowNode.floatExclusions()});

#ifdef REACT_NATIVE_DEBUG
  bool widthInBounds = size.width + kDefaultEpsilon >= minimumSize.width &&
      size.width - kDefaultEpsilon <= maximumSize.width;
  // An inline run may be taller than the room it was given (see
  // InlineContentShadowNode::measureContent): a line box keeps its height and
  // overflows, as on the web, so only its lower bound is checked
  const bool runMayOverflowHeight =
      shadowNode.getTraits().check(ShadowNodeTraits::Trait::AnonymousBox);
  bool heightInBounds = size.height + kDefaultEpsilon >= minimumSize.height &&
      (runMayOverflowHeight ||
       size.height - kDefaultEpsilon <= maximumSize.height);

  if (!widthInBounds || !heightInBounds) {
    LOG(ERROR) << shadowNode.getComponentDescriptor().getComponentName()
               << " returned an invalid measurement. Min: ["
               << minimumSize.width << "," << minimumSize.height << "] Max: ["
               << maximumSize.width << "," << maximumSize.height
               << "] Actual: [" << size.width << "," << size.height << "]";
  }
#endif

  return YGSize{
      yogaFloatFromFloat(size.width), yogaFloatFromFloat(size.height)};
}

float YogaLayoutableShadowNode::yogaNodeBaselineCallbackConnector(
    YGNodeConstRef yogaNode,
    float width,
    float height) {
  TraceSection s("YogaLayoutableShadowNode::yogaNodeBaselineCallbackConnector");

  auto& shadowNode = shadowNodeFromContext(yogaNode);
  auto baseline = shadowNode.baseline(
      threadLocalLayoutContext,
      {.width = floatFromYogaFloat(width),
       .height = floatFromYogaFloat(height)});

  return yogaFloatFromFloat(baseline);
}

YogaLayoutableShadowNode& YogaLayoutableShadowNode::shadowNodeFromContext(
    YGNodeConstRef yogaNode) {
  // The context is only set by the constructors of this class, to `this`.
  return *static_cast<YogaLayoutableShadowNode*>(YGNodeGetContext(yogaNode));
}

yoga::Config& YogaLayoutableShadowNode::initializeYogaConfig(
    yoga::Config& config,
    YGConfigConstRef previousConfig) {
  YGConfigSetCloneNodeFunc(
      &config, YogaLayoutableShadowNode::yogaNodeCloneCallbackConnector);
  if (previousConfig != nullptr) {
    YGConfigSetPointScaleFactor(
        &config, YGConfigGetPointScaleFactor(previousConfig));
    YGConfigSetErrata(&config, YGConfigGetErrata(previousConfig));
  }

  if (ReactNativeFeatureFlags::fixYogaFlexBasisFitContentInMainAxis()) {
    YGConfigSetExperimentalFeatureEnabled(
        &config, YGExperimentalFeatureFixFlexBasisFitContent, true);
  }

  // With the web's block layout comes the web's percentage heights: a
  // percentage resolves only against a definite containing-block height and
  // computes to `auto` otherwise, where Yoga resolves it against the
  // available height. A `height: 100%` box under an auto-height parent (an
  // Astryx Section inside a column) would otherwise take the column's free
  // space. See WebPercentageHeights in CalculateLayout.cpp.
  // And the web's flex basis: a length is the flex base size even in a row
  // sized by its content, such as a horizontal scroll view's. See
  // WebDefiniteFlexBasis in CalculateLayout.cpp.
  // And a container sized by its content is as large as its content where it
  // fits, so its flexible items do not grow into the space it was offered.
  // See WebFitContentMainSize in CalculateLayout.cpp.
  if (ReactNativeFeatureFlags::enableYogaDisplayBlock()) {
    YGConfigSetExperimentalFeatureEnabled(
        &config, YGExperimentalFeatureWebPercentageHeights, true);
    YGConfigSetExperimentalFeatureEnabled(
        &config, YGExperimentalFeatureWebDefiniteFlexBasis, true);
    YGConfigSetExperimentalFeatureEnabled(
        &config, YGExperimentalFeatureWebFitContentMainSize, true);
  }

  return config;
}

#pragma mark - RTL left and right swapping

void YogaLayoutableShadowNode::swapStyleLeftAndRight() {
  ensureUnsealed();

  swapLeftAndRightInYogaStyleProps();
  swapLeftAndRightInViewProps();
}

void YogaLayoutableShadowNode::swapLeftAndRightInYogaStyleProps() {
  auto yogaStyle = yogaNode_.style();

  // Swap Yoga node values, position, padding and margin.

  if (yogaStyle.position(yoga::Edge::Left).isDefined()) {
    yogaStyle.setPosition(
        yoga::Edge::Start, yogaStyle.position(yoga::Edge::Left));
    yogaStyle.setPosition(yoga::Edge::Left, yoga::StyleLength::undefined());
  }

  if (yogaStyle.position(yoga::Edge::Right).isDefined()) {
    yogaStyle.setPosition(
        yoga::Edge::End, yogaStyle.position(yoga::Edge::Right));
    yogaStyle.setPosition(yoga::Edge::Right, yoga::StyleLength::undefined());
  }

  if (yogaStyle.padding(yoga::Edge::Left).isDefined()) {
    yogaStyle.setPadding(
        yoga::Edge::Start, yogaStyle.padding(yoga::Edge::Left));
    yogaStyle.setPadding(yoga::Edge::Left, yoga::StyleLength::undefined());
  }

  if (yogaStyle.padding(yoga::Edge::Right).isDefined()) {
    yogaStyle.setPadding(yoga::Edge::End, yogaStyle.padding(yoga::Edge::Right));
    yogaStyle.setPadding(yoga::Edge::Right, yoga::StyleLength::undefined());
  }

  if (yogaStyle.margin(yoga::Edge::Left).isDefined()) {
    yogaStyle.setMargin(yoga::Edge::Start, yogaStyle.margin(yoga::Edge::Left));
    yogaStyle.setMargin(yoga::Edge::Left, yoga::StyleLength::undefined());
  }

  if (yogaStyle.margin(yoga::Edge::Right).isDefined()) {
    yogaStyle.setMargin(yoga::Edge::End, yogaStyle.margin(yoga::Edge::Right));
    yogaStyle.setMargin(yoga::Edge::Right, yoga::StyleLength::undefined());
  }

  if (yogaStyle.border(yoga::Edge::Left).isDefined()) {
    yogaStyle.setBorder(yoga::Edge::Start, yogaStyle.border(yoga::Edge::Left));
    yogaStyle.setBorder(yoga::Edge::Left, yoga::StyleLength::undefined());
  }

  if (yogaStyle.border(yoga::Edge::Right).isDefined()) {
    yogaStyle.setBorder(yoga::Edge::End, yogaStyle.border(yoga::Edge::Right));
    yogaStyle.setBorder(yoga::Edge::Right, yoga::StyleLength::undefined());
  }

  yogaNode_.setStyle(yogaStyle);
}

void YogaLayoutableShadowNode::swapLeftAndRightInViewProps() {
  if (getTraits().check(ShadowNodeTraits::ViewKind)) {
    const auto& original = static_cast<const ViewProps&>(*props_);
    if (!original.borderRadii.topLeft && !original.borderRadii.bottomLeft &&
        !original.borderRadii.topRight && !original.borderRadii.bottomRight &&
        !original.borderColors.left && !original.borderColors.right &&
        !original.borderStyles.left && !original.borderStyles.right) {
      return;
    }
    const auto& descriptor = getComponentDescriptor();
    const PropsParserContext context{
        getSurfaceId(), *descriptor.getContextContainer()};
    props_ = descriptor.cloneProps(context, props_, RawProps{});
    auto& props =
        const_cast<ViewProps&>(static_cast<const ViewProps&>(*props_));

    // Swap border node values, borderRadii, borderColors and borderStyles.
    if (props.borderRadii.topLeft.has_value()) {
      props.borderRadii.topStart = props.borderRadii.topLeft;
      props.borderRadii.topLeft.reset();
    }

    if (props.borderRadii.bottomLeft.has_value()) {
      props.borderRadii.bottomStart = props.borderRadii.bottomLeft;
      props.borderRadii.bottomLeft.reset();
    }

    if (props.borderRadii.topRight.has_value()) {
      props.borderRadii.topEnd = props.borderRadii.topRight;
      props.borderRadii.topRight.reset();
    }

    if (props.borderRadii.bottomRight.has_value()) {
      props.borderRadii.bottomEnd = props.borderRadii.bottomRight;
      props.borderRadii.bottomRight.reset();
    }

    if (props.borderColors.left.has_value()) {
      props.borderColors.start = props.borderColors.left;
      props.borderColors.left.reset();
    }

    if (props.borderColors.right.has_value()) {
      props.borderColors.end = props.borderColors.right;
      props.borderColors.right.reset();
    }

    if (props.borderStyles.left.has_value()) {
      props.borderStyles.start = props.borderStyles.left;
      props.borderStyles.left.reset();
    }

    if (props.borderStyles.right.has_value()) {
      props.borderStyles.end = props.borderStyles.right;
      props.borderStyles.right.reset();
    }
  }
}

#pragma mark - Consistency Ensuring Helpers

void YogaLayoutableShadowNode::ensureConsistency() const {
  ensureYogaChildrenLookFine();
  ensureYogaChildrenAlignment();
}

void YogaLayoutableShadowNode::ensureYogaChildrenLookFine() const {
#if defined(REACT_NATIVE_DEBUG)
  // Checking that the shapes of Yoga node children object look fine.
  // This is the only heuristic that might produce false-positive results
  // (really broken dangled nodes might look fine). This is useful as an early
  // signal that something went wrong.
  auto& yogaChildren = yogaNode_.getChildren();

  for (const auto& yogaChild : yogaChildren) {
    react_native_assert(yogaChild->getContext());
    react_native_assert(yogaChild->getChildren().size() < 16384);
    if (!yogaChild->getChildren().empty()) {
      react_native_assert(!yogaChild->hasMeasureFunc());
    }
  }
#endif
}

void YogaLayoutableShadowNode::ensureYogaChildrenAlignment() const {
#if defined(REACT_NATIVE_DEBUG)
  // If the node is not a leaf node, checking that:
  // - All children are `YogaLayoutableShadowNode` subclasses.
  // - All Yoga children are owned/connected to corresponding children of
  //   this node.

  auto& yogaChildren = yogaNode_.getChildren();
  auto& children = yogaLayoutableChildren_;

  if (getTraits().check(ShadowNodeTraits::Trait::LeafYogaNode)) {
    react_native_assert(yogaChildren.empty());
    return;
  }

  react_native_assert(yogaChildren.size() == children.size());

  for (size_t i = 0; i < children.size(); i++) {
    auto& yogaChild = yogaChildren.at(i);
    auto& child = children.at(i);
    react_native_assert(
        yogaChild->getContext() ==
        YogaLayoutableShadowNode::asYogaLayoutable(*child));
  }
#endif
}

} // namespace facebook::react
