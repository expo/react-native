/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "ViewShadowNode.h"

#include <react/renderer/components/text/TextNodeShadowNode.h>

#include "CloneWithLayoutMetrics.h"

#include <react/renderer/components/view/ViewPropsOf.h>
#include <yoga/algorithm/Baseline.h>
#include <variant>

#include <react/featureflags/ReactNativeFeatureFlags.h>
#include <react/renderer/attributedstring/TextAttributes.h>
#include <react/renderer/attributedstring/TextRoleMetrics.h>
#include <react/renderer/components/view/BaseViewProps.h>
#include <react/renderer/components/view/ElementBoxShadowNode.h>
#include <cmath>
#include <functional>
#include <limits>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>
// Included for its `extern` declaration, not just for the type: a `const` at
// namespace scope has internal linkage unless a prior `extern` declaration is
// visible, so without this the component name below would not be exported and
// the component view would fail to link against it.
#include <react/renderer/components/view/ElementButtonShadowNode.h>
#include <react/renderer/components/view/ElementCheckboxShadowNode.h>
#include <react/renderer/components/view/ElementColorInputShadowNode.h>
#include <react/renderer/components/view/ElementDateInputShadowNode.h>
#include <react/renderer/components/view/ElementFileInputShadowNode.h>
#include <react/renderer/components/view/ElementProgressShadowNode.h>
#include <react/renderer/components/view/ElementRadioShadowNode.h>
#include <react/renderer/components/view/ElementRangeShadowNode.h>
#include <react/renderer/components/view/ElementSelectShadowNode.h>
#include <react/renderer/components/view/ElementTextAreaShadowNode.h>
#include <react/renderer/components/view/ElementTextInputShadowNode.h>
#include <react/renderer/components/view/HostPlatformViewTraitsInitializer.h>
#include <react/renderer/components/view/InlineTextContentAccessor.h>
#include <react/renderer/components/view/primitives.h>
#include <react/renderer/core/ConcreteState.h>
#include <react/renderer/core/LayoutConstraints.h>
#include <react/renderer/core/LayoutContext.h>
#include <react/renderer/core/LayoutableShadowNode.h>

#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

namespace facebook::react {

namespace {

// Background, border edges, box shadows and gradient stops: on Android every
// one asks for the window's mode under the limit
bool hasHighDynamicRangeColor(const ViewProps& viewProps) {
  if (viewProps.backgroundColor &&
      isHighDynamicRangeColor(*viewProps.backgroundColor)) {
    return true;
  }
  for (const auto& shadow : viewProps.boxShadow) {
    if (shadow.color && isHighDynamicRangeColor(*shadow.color)) {
      return true;
    }
  }
  for (const auto& image : viewProps.backgroundImage) {
    // An image layer has no stops: the platform reads how bright its pixels
    // are as it draws them
    const auto* stops = std::visit(
        [](const auto& layer) -> const std::vector<ColorStop>* {
          if constexpr (std::is_same_v<
                            std::decay_t<decltype(layer)>,
                            URLBackgroundImage>) {
            return nullptr;
          } else {
            return &layer.colorStops;
          }
        },
        image);
    if (stops == nullptr) {
      continue;
    }
    for (const auto& stop : *stops) {
      if (stop.color && isHighDynamicRangeColor(*stop.color)) {
        return true;
      }
    }
  }
  const auto& borders = viewProps.borderColors;
  for (const auto* edge :
       {&borders.all,
        &borders.left,
        &borders.top,
        &borders.right,
        &borders.bottom,
        &borders.start,
        &borders.end,
        &borders.horizontal,
        &borders.vertical,
        &borders.block,
        &borders.blockStart,
        &borders.blockEnd}) {
    if (edge->has_value() && **edge && isHighDynamicRangeColor(***edge)) {
      return true;
    }
  }
  return false;
}

} // namespace

namespace {
/*
 * These read the NODE's style, not `props.yogaStyle`, and the distinction is
 * not cosmetic. The flow-relative names — `marginBlock`, `paddingInline` — are
 * not stored in `yogaStyle` at all; they are separate alias fields that
 * `YogaLayoutableShadowNode::applyAliasedProps` folds onto the node's style,
 * with PRECEDENCE over the physical edges. Asking `props.yogaStyle` therefore
 * misses exactly the spellings an author of an HTML-element tree is most likely
 * to have written, and a user-agent default would overwrite them.
 *
 * `updateYogaProps` runs from the Yoga base's constructor, before `initialize`,
 * so by the time these are called the aliases are already applied.
 */

/** Whether the author stated horizontal padding of their own, on any edge. */
bool authoredHorizontalPadding(const yoga::Style& style) {
  for (auto edge :
       {yoga::Edge::Start,
        yoga::Edge::End,
        yoga::Edge::Left,
        yoga::Edge::Right,
        yoga::Edge::Horizontal,
        yoga::Edge::All}) {
    if (style.padding(edge).isDefined()) {
      return true;
    }
  }
  return false;
}

/** Whether the author stated a block margin of their own, on any edge. */
bool authoredBlockMargin(const yoga::Style& style) {
  for (auto edge :
       {yoga::Edge::Top,
        yoga::Edge::Bottom,
        yoga::Edge::Vertical,
        yoga::Edge::All}) {
    if (style.margin(edge).isDefined()) {
      return true;
    }
  }
  return false;
}
} // namespace

// NOLINTNEXTLINE(facebook-hte-CArray,modernize-avoid-c-arrays)
const char ViewComponentName[] = "View";

// NOLINTNEXTLINE(facebook-hte-CArray,modernize-avoid-c-arrays)
// Not JSX-addressable: the renderer swaps an element onto this component when
// its display generates a box (ElementBoxShadowNode.h).
const char ElementBoxComponentName[] = "element-box";

// NOLINTNEXTLINE(facebook-hte-CArray,modernize-avoid-c-arrays)
// The interactive flavor of the box, carrying a press event emitter that the
// plain box deliberately does not (ElementButtonShadowNode.h).
const char ElementButtonComponentName[] = "element-button";

// NOLINTNEXTLINE(facebook-hte-CArray,modernize-avoid-c-arrays)
// `<input type="range">`: the platform slider (ElementRangeShadowNode.h).
const char ElementRangeComponentName[] = "element-range";

// NOLINTNEXTLINE(facebook-hte-CArray,modernize-avoid-c-arrays)
// `<input type="checkbox">`: a UISwitch on iOS, a CheckBox on Android — each
// platform's own control for a boolean (ElementCheckboxShadowNode.h).
const char ElementCheckboxComponentName[] = "element-checkbox";

// NOLINTNEXTLINE(facebook-hte-CArray,modernize-avoid-c-arrays)
// `<input>` in its textual forms: a UITextField on iOS, an EditText on Android
// (ElementTextInputShadowNode.h).
const char ElementTextInputComponentName[] = "element-text-input";

// NOLINTNEXTLINE(facebook-hte-CArray,modernize-avoid-c-arrays)
// `<textarea>`: a UITextView on iOS, a multi-line EditText on Android
// (ElementTextAreaShadowNode.h).
const char ElementTextAreaComponentName[] = "element-textarea";

// NOLINTNEXTLINE(facebook-hte-CArray,modernize-avoid-c-arrays)
// `<progress>` and `<meter>`, which share one control
// (ElementProgressShadowNode.h).
const char ElementProgressComponentName[] = "element-progress";

// NOLINTNEXTLINE(facebook-hte-CArray,modernize-avoid-c-arrays)
// `<select>`: a pop-up UIMenu on iOS, a Spinner on Android
// (ElementSelectShadowNode.h).
const char ElementSelectComponentName[] = "element-select";

// NOLINTNEXTLINE(facebook-hte-CArray,modernize-avoid-c-arrays)
// `<input type="radio">`: a RadioButton on Android, drawn on iOS because UIKit
// has no radio (ElementRadioShadowNode.h).
const char ElementRadioComponentName[] = "element-radio";

// NOLINTNEXTLINE(facebook-hte-CArray,modernize-avoid-c-arrays)
// `<input type="date">`, `"time"` and `"datetime-local"`: a compact
// UIDatePicker on iOS, the platform picker dialogs on Android
// (ElementDateInputShadowNode.h).
const char ElementDateInputComponentName[] = "element-date-input";

// NOLINTNEXTLINE(facebook-hte-CArray,modernize-avoid-c-arrays)
// `<input type="color">`: the system picker on iOS, a swatch grid on Android,
// which has none (ElementColorInputShadowNode.h).
const char ElementColorInputComponentName[] = "element-color-input";

// NOLINTNEXTLINE(facebook-hte-CArray,modernize-avoid-c-arrays)
// `<input type="file">`: the system document picker on both
// (ElementFileInputShadowNode.h).
const char ElementFileInputComponentName[] = "element-file-input";

#if defined(__APPLE__) && defined(__aarch64__) && defined(NDEBUG)
// Memory budgets. Every View in every shadow-tree generation is one of these,
// so growth here is a per-node cost on whole trees. If a deliberate change
// trips one, re-measure the sizes and move the bound consciously.
//
// Checked in optimised builds (`NDEBUG`) only. A debug build's standard-library
// types are larger (hardened containers, no empty-base collapsing), so a
// ceiling measured in Release says nothing about a Debug build, and holding a
// Debug build to it would stop it from compiling.
//
// The ceilings are per-OS: iOS types are larger (SharedColor carries a platform
// color object there, not a packed int32), so the same structs measure bigger
// under an iphoneos or iphonesimulator target.
// The ViewShadowNode ceilings include 72 bytes for upstream owner-size keys
// in Yoga's nine cached measurements.
#if TARGET_OS_OSX || (!TARGET_OS_IPHONE && !TARGET_OS_TV && !TARGET_OS_WATCH)
// 1024 + 24 for the min-content memo in `yoga::LayoutResults`, which spares
// the automatic-minimum probe from walking a subtree once per ancestor pass
static_assert(
    sizeof(ViewShadowNode) <= 1120,
    "ViewShadowNode grew past its memory budget");
static_assert(
    sizeof(TextAttributes) <= 248,
    "TextAttributes grew; it is copied and compared throughout the text stack");
static_assert(
    sizeof(ViewProps) <= 1672,
    "ViewProps grew; every mounted View holds one, plus one per pending "
    "generation during commits");
#else
// 1080 + 24 for the min-content memo in `yoga::LayoutResults`, which spares
// the automatic-minimum probe from walking a subtree once per ancestor pass
static_assert(
    sizeof(ViewShadowNode) <= 1176,
    "ViewShadowNode grew past its memory budget");
static_assert(
    // Sized for the numeric `baselineShift` (symbolic list
    // markers centre their ink with it; it will also carry
    // `vertical-align: <length>`). One Float plus alignment padding — moved
    // consciously, per the note above.
    //
    // Sized for the em and rem font sizes and `vertical-align`
    // (`fontSizeEm`, `fontSizeRem`, `uaFontSizeEm`, `verticalAlign`): three
    // Floats and a one-byte optional enum, so that a size declared relative to
    // the inherited or the root font size can be resolved where the cascade
    // is. Measured on an iphonesimulator Release build.
    //
    // Sized for `href`: a `std::string`, 24 bytes, so that a
    // link inside a paragraph can say where it points: a link is a RANGE OF
    // GLYPHS, and the fragment's attributes are the only thing that travels
    // with a range. The struct already carries `fontFamily` on the same terms.
    //
    // The cost is footprint, not work: an empty string is stored inline, so a
    // fragment without a link allocates nothing and copies nothing extra
    // beyond the 24 bytes.
    //
    // The obvious alternative DOES NOT WORK, and is written down here because
    // it is the first thing anyone will reach for — this author included, who
    // built it before finding out.
    //
    // The destination belongs to the ELEMENT rather than to each of its
    // fragments, so reading it from `Fragment::parentShadowView`'s props would
    // cost nothing per fragment. But those props are always null:
    // `shadowViewFromShadowNode` in `BaseTextShadowNode.cpp` clears `props` and
    // `state` deliberately, to avoid retain cycles. Measured, not assumed — a
    // probe over the fragments of a real paragraph printed `props=0x0` for
    // every one, with `componentHandle` populated beside it, which is why the
    // event emitter reachable through the same ShadowView is not evidence that
    // the props are.
    //
    // A fragment's own attributes are therefore the only thing that travels
    // with a range of glyphs, which makes this the right home and not a
    // shortcut.
    //
    // Sized for `overflowWrap`: a one-byte optional enum that lands in a new
    // alignment group, so the struct grows by eight. It is inherited text
    // state (css-text-3 §5.5) and decides whether a paragraph's min-content
    // width is its longest word or its widest grapheme.
    sizeof(TextAttributes) <= 384,
    "TextAttributes grew; it is copied and compared throughout the text stack");
// Measured on an iphoneos Release build. The largest parts are the cascaded
// border colors (480 bytes: fifteen optional SharedColor edges), the Yoga base
// (400: the Yoga style and the logical lengths CSS adds to it), the
// accessibility props (320), the cascaded corner shapes (208), the border
// radii (160) and the transform (152).
static_assert(
    sizeof(ViewProps) <= 2368,
    "ViewProps grew; every mounted View holds one, plus one per pending "
    "generation during commits");
#endif
#endif

template <
    const char* concreteComponentName,
    typename ViewPropsT,
    typename ViewEventEmitterT>
void AbstractViewShadowNode<
    concreteComponentName,
    ViewPropsT,
    ViewEventEmitterT>::initialize() noexcept {
  auto& viewProps = static_cast<const ViewProps&>(*this->props_);

  // Only a View with an HDR color consumes the cascade, so no other View adds
  // dependents to its ancestors
  if (ReactNativeFeatureFlags::enableColorSpaces() &&
      hasHighDynamicRangeColor(viewProps)) {
    this->traits_.set(ShadowNodeTraits::Trait::TextCascadeConsumer);
  } else {
    this->traits_.unset(ShadowNodeTraits::Trait::TextCascadeConsumer);
  }

  auto hasBorder = [&]() {
    for (auto edge : yoga::ordinals<yoga::Edge>()) {
      if (viewProps.yogaStyle.border(edge).isDefined()) {
        return true;
      }
    }
    return viewProps.borderBlockWidth.isDefined() ||
        viewProps.borderBlockStartWidth.isDefined() ||
        viewProps.borderBlockEndWidth.isDefined() ||
        viewProps.borderInlineWidth.isDefined() ||
        viewProps.borderInlineStartWidth.isDefined() ||
        viewProps.borderInlineEndWidth.isDefined();
  };

  bool formsStackingContext = !viewProps.collapsable ||
      viewProps.pointerEvents == PointerEventsMode::BoxOnly ||
      viewProps.pointerEvents == PointerEventsMode::None ||
      !viewProps.nativeId.empty() || viewProps.accessible ||
      viewProps.opacity != 1.0 || viewProps.transform != Transform{} ||
      (viewProps.zIndex.has_value() &&
       viewProps.yogaStyle.positionType() != yoga::PositionType::Static) ||
      viewProps.yogaStyle.display() == yoga::Display::None ||
      viewProps.getClipsContentToBounds() || viewProps.events.bits.any() ||
      isColorMeaningful(viewProps.shadowColor) ||
      viewProps.accessibilityElementsHidden ||
      viewProps.accessibilityViewIsModal ||
      viewProps.accessibilityLiveRegion != AccessibilityLiveRegion::None ||
      viewProps.importantForAccessibility != ImportantForAccessibility::Auto ||
      viewProps.removeClippedSubviews || viewProps.cursor != Cursor::Auto ||
      viewProps.onSafeAreaInsetsChange || !viewProps.filter.empty() ||
      viewProps.mixBlendMode != BlendMode::Normal ||
      viewProps.isolation == Isolation::Isolate ||
      HostPlatformViewTraitsInitializer::formsStackingContext(viewProps) ||
      !viewProps.accessibilityOrder.empty() ||
      !viewProps.accessibilityLabel.empty() ||
      (!viewProps.accessibilityRole.empty() &&
       viewProps.accessibilityRole != "none") ||
      viewProps.role.value_or(Role::None) != Role::None ||
      (viewProps.accessibilityState.has_value() &&
       viewProps.accessibilityState->isMeaningful()) ||
      !viewProps.accessibilityActions.empty() ||
      viewProps.onAccessibilityEscape || viewProps.onAccessibilityMagicTap ||
      viewProps.accessibilityShowsLargeContentViewer ||
      viewProps.accessibilityIgnoresInvertColors;

  bool formsView = formsStackingContext ||
      isColorMeaningful(viewProps.backgroundColor) || hasBorder() ||
      !viewProps.testId.empty() || !viewProps.boxShadow.empty() ||
      !viewProps.backgroundImage.empty() ||
      HostPlatformViewTraitsInitializer::formsView(viewProps) ||
      viewProps.outlineWidth > 0;

  if (!this->getAnonymousTextContentChildren().empty()) {
    // Text-bearing Views paint their runs and must not be flattened away.
    formsView = true;
    formsStackingContext = true;
  }

  if (!viewProps.transitions().empty() || viewProps.animation().has_value()) {
    /*
     * A node the transitions engine animates keeps its view at both ends of
     * the flight. Paint frames are written to the mounted view, and a layout
     * transition finds the commit that started it by the view's own update, so
     * a node flattened at either end (a fade in to an opacity of 1, a grid with
     * nothing to paint) leaves nothing on screen to animate, and the change
     * lands at once. Opacity and transform apply to the whole subtree, so a
     * node animating either also keeps the stacking context that its values
     * other than 1 and the identity form.
     */
    formsView = true;
    const auto& transitions = viewProps.transitions();
    bool animatesSubtree =
        findTransition(transitions, TransitionProperty::Opacity) != nullptr ||
        findTransition(transitions, TransitionProperty::Transform) != nullptr;
    if (viewProps.animation().has_value()) {
      for (const auto& keyframe : viewProps.animation()->keyframes) {
        animatesSubtree |=
            keyframe.opacity.has_value() || keyframe.transform.has_value();
      }
    }
    if (animatesSubtree) {
      formsStackingContext = true;
    }
  }

  if constexpr (std::is_same_v<ViewPropsT, ElementBoxProps>) {
    /*
     * A box carrying a material PAINTS, so it has to survive flattening.
     *
     * The rules above are a list of the ways a view can be visible, and
     * `-apple-visual-effect` is one of them — but it lives on the element's own
     * props rather than on `ViewProps`, so it was not among them and a box
     * whose only visible property was its material was flattened away. Nothing
     * warns: the shadow node is correct, the prop reaches it, and there is
     * simply no view left for the material to be installed on.
     *
     * Found on the chat composer's bar. `<div appleVisualEffect="...">` with
     * layout styles alone drew nothing; adding `overflow: 'hidden'` made it
     * appear, which is the tell — that is `getClipsContentToBounds()` on the
     * list above, forcing a view for an unrelated reason. Measured in dark
     * mode, the bar's surface read (0, 0, 0) against the page and (15, 16, 17)
     * once a view existed.
     */
    const auto& boxProps = static_cast<const ElementBoxProps&>(*this->props_);
    if (!boxProps.appleVisualEffect.empty()) {
      formsView = true;
    }
    /*
     * And a box that asks for the platform's PEEK has to survive it too.
     *
     * `wantsContextMenu` installs an interaction, and an interaction is
     * installed on a VIEW — so a box with no other reason to exist was
     * flattened away and had nowhere to put one. Found on a chat balloon, whose
     * box paints nothing itself: the surface is a child.
     */
    if (boxProps.wantsContextMenu) {
      formsView = true;
      /*
       * BOTH flags, and the second one is not decoration.
       *
       * A node that forms a view without forming a stacking context gets a view
       * of its own and its CHILDREN are mounted into the nearest stacking
       * context above it — so a box that took the flag and installed the
       * interaction was CHILDLESS, with the balloon and its text sitting beside
       * it in the row, and nothing inside it to touch. The radio rule below
       * sets both for the same reason.
       */
      formsStackingContext = true;
    }
  }

  bool holdsRadio = false;
  if (HostPlatformViewTraitsInitializer::treatsRadioRowsAsListRows()) {
    /*
     * A row holding an `<input type="radio">` is a row, and has to survive as
     * one.
     *
     * On iOS a run of radios is presented as the platform's grouped list, and
     * what the list hosts in each cell is the ROW — the element the author
     * wrote around the control, with its label and whatever else it holds.
     * Fabric flattens a view that draws nothing, and a row usually draws
     * nothing, so the row an author wrote was simply not in the view tree by
     * the time anything looked for it: the walk landed on the container above
     * and made one section the size of the screen.
     *
     * The alternative was to have authors write `collapsable={false}` on every
     * row, which is a renderer's implementation detail appearing in markup for
     * a reason nothing about the markup explains. `<input type="radio">` is all
     * anyone should have to write.
     *
     * BOTH traits, as the text-content check above sets both. Forming a view
     * without forming a stacking context is not the same thing: the row
     * survived, but the mounting layer put it somewhere else — each row alone
     * inside a wrapper of its own, so no two rows were ever siblings and no run
     * was ever more than one row long. A row is a row among its siblings or it
     * is not a row.
     *
     * Stated as a child scan for the same reason the text-content check is:
     * this runs where the children are already known, and the answer cannot
     * come from the props of the node itself. It is not a fallback for views
     * that would otherwise flatten, because the same answer decides the row's
     * user-agent PADDING below — and a row that draws a background already
     * forms a view, so a scan skipped on that ground would leave exactly those
     * rows unpadded.
     *
     * It runs only where the platform actually presents radios as a list.
     * Elsewhere — Android, which has a real `RadioButton` — the row is an
     * ordinary row, and neither the forced view nor the scan that decides it
     * buys anything.
     */
    for (const auto& child : this->getChildren()) {
      if (child->getComponentHandle() == ElementRadioShadowNode::Handle()) {
        formsView = true;
        formsStackingContext = true;
        holdsRadio = true;
        break;
      }
    }
  }

  // ONLY where a radio was actually found. Hanging this off `formsView` instead
  // reached every view that draws anything at all, and indented the whole page.
  if (holdsRadio) {
    this->applyRadioRowPaddingIfNeeded();
  }

  // Asked HERE, at the one moment the Yoga style holds only what the element
  // itself declared: `initialize()` runs from the constructor, before any
  // configure pass has had the chance to write a user-agent margin over it.
  this->authoredBlockMargin_ = authoredBlockMargin(this->yogaNode_.style());

  // Whether this element reads the cascade for a LENGTH. See the trait: it is
  // how the configure walk knows to hand a cascade to a node with no text in
  // it, which the dependents optimisation would otherwise skip.
  if (std::isfinite(viewProps.uaMarginBlockEm) ||
      std::isfinite(viewProps.uaMarginBlockRem)) {
    this->traits_.set(ShadowNodeTraits::Trait::ResolvesRelativeLength);
  } else {
    this->traits_.unset(ShadowNodeTraits::Trait::ResolvesRelativeLength);
  }

  // A first answer from what is knowable this early — a role resolves to a
  // platform size without needing a cascade, which is every heading. Anything
  // resolving against a font size instead is corrected by the configure pass,
  // which is the first moment that size exists.
  this->applyRelativeBlockMarginIfNeeded(
      std::numeric_limits<Float>::quiet_NaN(),
      std::numeric_limits<Float>::quiet_NaN());

  if (ReactNativeFeatureFlags::enableStringChildren() &&
      viewProps.displayInline) {
    // Atomic `display:'inline'` boxes are positioned by their container's
    // inline-attachment layout (stamped layout metrics); flattening one away
    // would hoist its children out of the stamped frame, so it must own a
    // host view.
    formsView = true;
    formsStackingContext = true;
  }

  if (formsView) {
    this->traits_.set(ShadowNodeTraits::Trait::FormsView);
  } else {
    this->traits_.unset(ShadowNodeTraits::Trait::FormsView);
  }

  if (formsStackingContext) {
    this->traits_.set(ShadowNodeTraits::Trait::FormsStackingContext);
  } else {
    this->traits_.unset(ShadowNodeTraits::Trait::FormsStackingContext);
  }

  if (!viewProps.collapsableChildren) {
    this->traits_.set(ShadowNodeTraits::Trait::ChildrenFormStackingContext);
  } else {
    this->traits_.unset(ShadowNodeTraits::Trait::ChildrenFormStackingContext);
  }
}

/*
 * The user-agent padding for a row that holds a radio.
 *
 * Applied here rather than in `updateYogaProps`, because that runs from the
 * Yoga base's constructor — before the initial tree's children are appended, so
 * a row looked childless there. Both of this function's callers run after the
 * base constructor has already written the style, so writing over it is the
 * last word; and every props change builds a NEW node, whose `initialize()`
 * re-applies it.
 *
 * A DEFAULT, not an override: a row that states its own horizontal padding
 * keeps it, exactly as a user-agent stylesheet gives way to an author's.
 */
/*
 * The heading margin, resolved against the size the heading is drawn at.
 *
 * `h1 { margin-block: 0.67em }` is one multiplication, but neither operand used
 * to be available in the same place. The sheet knows the factor and not the
 * size — the platform decides that from the text role. The text layer learns
 * the size and has no business setting margins. So the sheet sends the FACTOR
 * (`uaMarginBlockEm`), the text layer publishes the SIZE (`TextRoleMetrics`),
 * and they meet here, in the only layer that writes margins.
 *
 * Before this, the sheet stated the product and computed it against the size
 * the WEB would have used: an `<h1>` drawn at Title 1's 28pt carried the 22.8pt
 * margin belonging to 34pt. The type came from the platform and the rhythm
 * around it did not.
 *
 * ## What it does NOT do
 *
 * It does not take spacing from the platform. Neither iOS nor Android states
 * what the gap above a heading should be, and inventing one from a system
 * metric would be a guess wearing a native badge. The FACTOR here is the web's,
 * unchanged; only the size it multiplies is the platform's. `em` means what it
 * has always meant, and finally has the right value to resolve against.
 *
 * ## Falling back
 *
 * Where the platform published nothing — Fantom, or any host with no type scale
 * — this resolves against the font-size the cascade carried, which on such a
 * host is the web ladder's. Same code path, same factor, and the answer comes
 * out as the web's ladder. The fallback is not a degraded mode; it is the
 * correct result for a host with no platform to ask.
 *
 * ## Precedence
 *
 * A default, not an override. An author who writes `marginBlock` (or
 * `marginTop`, or `margin`) keeps it untouched — `uaMarginBlockEm` is a
 * separate property that only the user-agent sheet writes, so an author's
 * margin and this one can never be confused for one another. That separation is
 * what lets a user-agent value lose to an author's here, which is the
 * precedence a UA sheet has on the web and which merging both into one `style`
 * cannot express.
 */
template <
    const char* concreteComponentName,
    typename ViewPropsT,
    typename ViewEventEmitterT>
void AbstractViewShadowNode<
    concreteComponentName,
    ViewPropsT,
    ViewEventEmitterT>::
    applyRelativeBlockMarginIfNeeded(Float emBase, Float remBase) {
  const auto& viewProps = static_cast<const ViewPropsT&>(*this->props_);
  const Float emFactor = viewProps.uaMarginBlockEm;
  const Float remFactor = viewProps.uaMarginBlockRem;
  // `isfinite` rather than `isnan`: unstated is the common exit, and an
  // infinite factor — reachable from an author writing `Infinity` — would
  // otherwise produce a margin Yoga cannot lay out. A NEGATIVE factor is left
  // alone, because a negative margin is meaningful CSS.
  const bool hasEm = std::isfinite(emFactor);
  const bool hasRem = std::isfinite(remFactor);
  if (!hasEm && !hasRem) {
    return;
  }
  react_native_assert(
      !(hasEm && hasRem) &&
      "a user-agent block margin is stated in one unit or the other");
  if (this->authoredBlockMargin_) {
    return;
  }

  /*
   * `rem` names one size for the whole document, so there is nothing about
   * THIS element to consult: the base arrives from the root and the only
   * fallback is the initial value the root itself starts from.
   */
  Float fontSize = std::numeric_limits<Float>::quiet_NaN();
  if (hasRem) {
    fontSize = remBase;
  } else {
    /*
     * `em` is this element's own computed font size. In order of authority:
     *
     *  1. what the platform says this role is — the case this exists for, and
     *     the only one that tracks the user's text-size setting. The cascade
     *     cannot supply this one: where a platform role answers, the cascade
     *     deliberately carries NO size, so that the platform's own font is
     *     asked for downstream and brings its weight and leading with it;
     *  2. the size the CASCADE computed for this element — the spec's answer,
     *     and the only one that sees an ancestor's `font-size`. The sheet's
     *     own stand-in for an unresolved role is already folded into it, so
     *     this step covers that case too rather than repeating it;
     *  3. the element's own declaration, for the one call that happens before
     *     a cascade exists (see `initialize`);
     *  4. the renderer's default, for an element that states none of these.
     *
     * Every step is a real font-size for this element, so the margin is `em`
     * against something true at each one.
     */
    if (viewProps.inheritedDynamicTypeRamp.has_value()) {
      if (const auto published =
              TextRoleMetrics::sizeOf(*viewProps.inheritedDynamicTypeRamp)) {
        fontSize = *published;
      }
    }
    if (std::isnan(fontSize)) {
      fontSize = emBase;
    }
    if (std::isnan(fontSize)) {
      fontSize = viewProps.inheritedFontSize;
    }
  }
  if (std::isnan(fontSize) || fontSize <= 0) {
    fontSize = TextAttributes::initialFontSize();
  }

  const Float margin = (hasRem ? remFactor : emFactor) * fontSize;
  auto style = this->yogaNode_.style();
  style.setMargin(yoga::Edge::Top, yoga::StyleLength::points(margin));
  style.setMargin(yoga::Edge::Bottom, yoga::StyleLength::points(margin));
  this->yogaNode_.setStyle(style);
}

template <
    const char* concreteComponentName,
    typename ViewPropsT,
    typename ViewEventEmitterT>
void AbstractViewShadowNode<
    concreteComponentName,
    ViewPropsT,
    ViewEventEmitterT>::applyRadioRowPaddingIfNeeded() {
  const auto padding = HostPlatformViewTraitsInitializer::radioRowPadding();
  if (padding.start == 0 && padding.end == 0) {
    return;
  }
  auto style = this->yogaNode_.style();
  if (authoredHorizontalPadding(style)) {
    return;
  }
  style.setPadding(yoga::Edge::Start, yoga::StyleLength::points(padding.start));
  style.setPadding(yoga::Edge::End, yoga::StyleLength::points(padding.end));
  this->yogaNode_.setStyle(style);
}

template <
    const char* concreteComponentName,
    typename ViewPropsT,
    typename ViewEventEmitterT>
void AbstractViewShadowNode<
    concreteComponentName,
    ViewPropsT,
    ViewEventEmitterT>::
    appendChild(const std::shared_ptr<const ShadowNode>& child) {
  BaseShadowNode::appendChild(child);
  // See the header: a row holding a radio has to survive flattening, and this
  // is the moment the initial tree learns it holds one.
  if (HostPlatformViewTraitsInitializer::treatsRadioRowsAsListRows() &&
      child->getComponentHandle() == ElementRadioShadowNode::Handle()) {
    this->traits_.set(ShadowNodeTraits::Trait::FormsView);
    this->traits_.set(ShadowNodeTraits::Trait::FormsStackingContext);
    this->applyRadioRowPaddingIfNeeded();
  }
}

template <
    const char* concreteComponentName,
    typename ViewPropsT,
    typename ViewEventEmitterT>
void AbstractViewShadowNode<
    concreteComponentName,
    ViewPropsT,
    ViewEventEmitterT>::layout(LayoutContext layoutContext) {
  YogaLayoutableShadowNode::layout(layoutContext);
  layoutInlineAttachments(layoutContext);
  updateTextRunStateIfNeeded(layoutContext.fontSizeMultiplier);
  updateDynamicRangeLimitStateIfNeeded();
}

template <
    const char* concreteComponentName,
    typename ViewPropsT,
    typename ViewEventEmitterT>
void AbstractViewShadowNode<
    concreteComponentName,
    ViewPropsT,
    ViewEventEmitterT>::
    setInheritedCascade(
        const std::shared_ptr<const TextAttributes>& /*cascade*/) {
  // `layout` is skipped for a node whose own layout didn't change, so a
  // container's new limit has to reach the color here. `isPublished()`, not
  // the seal: a release build has no seal.
  if (!this->isPublished()) {
    updateDynamicRangeLimitStateIfNeeded();
  }
}

template <
    const char* concreteComponentName,
    typename ViewPropsT,
    typename ViewEventEmitterT>
std::optional<DynamicRangeLimit>
AbstractViewShadowNode<concreteComponentName, ViewPropsT, ViewEventEmitterT>::
    effectiveDynamicRangeLimit() const {
  if (!this->getTraits().check(ShadowNodeTraits::Trait::TextCascadeConsumer)) {
    return std::nullopt;
  }
  const auto& viewProps = static_cast<const ViewProps&>(*this->props_);
  if (viewProps.inheritedDynamicRangeLimit.has_value()) {
    return viewProps.inheritedDynamicRangeLimit;
  }
  const auto& received = this->receivedCascade();
  if (ReactNativeFeatureFlags::enableStringChildren() && received != nullptr &&
      received->dynamicRangeLimit.has_value()) {
    return received->dynamicRangeLimit;
  }
  return DynamicRangeLimit::NoLimit;
}

template <
    const char* concreteComponentName,
    typename ViewPropsT,
    typename ViewEventEmitterT>
void AbstractViewShadowNode<
    concreteComponentName,
    ViewPropsT,
    ViewEventEmitterT>::updateDynamicRangeLimitStateIfNeeded() {
  const auto limit = effectiveDynamicRangeLimit();
  // A View with no HDR color and no text runs stays stateless
  if (!limit.has_value() && this->state_ == nullptr) {
    return;
  }
  if (this->state_ == nullptr) {
    this->ensureUnsealed();
    this->state_ = std::make_shared<const ConcreteState<ViewState>>(
        std::make_shared<const ViewState>(ViewState({}, {}, limit)),
        this->getFamilyShared());
    return;
  }
  const auto& current = this->getStateData();
  if (current.dynamicRangeLimit == limit) {
    return;
  }
  this->ensureUnsealed();
  this->setStateData(ViewState(current.textRuns, current.layoutManager, limit));
}

namespace {

// A view the mounting layer mounts among a View's children, with what decides
// where it lands among them
struct MountedView {
  int orderIndex;
  bool isStatic;
  size_t childIndex;
  // A `display: inline` element's own box (its background, border, radius),
  // whose text is in the run rather than in the box
  bool isInlineDecoration;
};

/*
 * Collects the views the mounting layer mounts for `node`, the child at
 * `childIndex`, mirroring view flattening in `sliceChildShadowNodeViewPairs`:
 * a node that forms a view mounts as one, and a flattened node's children
 * mount in its place.
 */
void collectMountedViews(
    const ShadowNode& node,
    bool parentChildrenFormStackingContext,
    size_t childIndex,
    std::vector<MountedView>& mountedViews) {
  const auto traits = node.getTraits();
  if (traits.check(ShadowNodeTraits::Trait::Hidden)
#ifdef ANDROID
      && (traits.check(ShadowNodeTraits::Trait::BlockifiedText) ||
          ReactNativeFeatureFlags::useTraitHiddenOnAndroid())
#endif
  ) {
    return;
  }
  const bool forceFlatten =
      traits.check(ShadowNodeTraits::Trait::ForceFlattenView);
  const bool isConcreteView =
      (traits.check(ShadowNodeTraits::Trait::FormsView) ||
       parentChildrenFormStackingContext) &&
      !forceFlatten;
  const bool areChildrenFlattened =
      (!traits.check(ShadowNodeTraits::Trait::FormsStackingContext) &&
       !parentChildrenFormStackingContext) ||
      forceFlatten;
  if (isConcreteView) {
    const auto* layoutableNode =
        traits.check(ShadowNodeTraits::Trait::YogaLayoutableKind)
        ? static_cast<const LayoutableShadowNode*>(&node)
        : dynamic_cast<const LayoutableShadowNode*>(&node);
    mountedViews.push_back(
        {.orderIndex = node.getOrderIndex(),
         .isStatic = layoutableNode != nullptr &&
             layoutableNode->getLayoutMetrics().positionType ==
                 PositionType::Static,
         .childIndex = childIndex,
         .isInlineDecoration =
             YogaLayoutableShadowNode::isInlineFlowContent(node)});
  }
  if (areChildrenFlattened) {
    const bool childrenFormStackingContext =
        traits.check(ShadowNodeTraits::Trait::ChildrenFormStackingContext);
    for (const auto& child : node.getChildren()) {
      collectMountedViews(
          *child, childrenFormStackingContext, childIndex, mountedViews);
    }
  }
}

/*
 * For each run, the number of the View's mounted views that paint below it,
 * which is where the platforms place the run among them.
 *
 * The mounting layer mounts views with `position: 'static'` before the rest
 * and then stable-sorts everything by `zIndex`. A run paints like a
 * non-static view with no `zIndex`: above every static view and every view
 * with a negative `zIndex`, among the other views in document order, and
 * below every view with a positive `zIndex`.
 *
 * An inline element's own box is the exception: its text is drawn by the run,
 * not by the box, so a box painted above the run hid the text it decorates
 * (an inline `<code>`'s grey background over its own name, in Astryx's AI
 * Chat). Its background is below the line's text (CSS2 Appendix E paints an
 * inline box's background before its text), so it paints below every run.
 */
std::vector<int> paintPositionsOfRuns(
    const ShadowNode& view,
    const std::vector<size_t>& runChildIndices) {
  std::vector<MountedView> mountedViews;
  const bool childrenFormStackingContext = view.getTraits().check(
      ShadowNodeTraits::Trait::ChildrenFormStackingContext);
  const auto& children = view.getChildren();
  for (size_t i = 0; i < children.size(); i++) {
    collectMountedViews(
        *children[i], childrenFormStackingContext, i, mountedViews);
  }

  std::vector<int> positions;
  positions.reserve(runChildIndices.size());
  for (auto runChildIndex : runChildIndices) {
    int position = 0;
    for (const auto& mountedView : mountedViews) {
      if (mountedView.orderIndex < 0 ||
          (mountedView.orderIndex == 0 &&
           (mountedView.isStatic || mountedView.isInlineDecoration ||
            mountedView.childIndex < runChildIndex))) {
        position++;
      }
    }
    positions.push_back(position);
  }
  return positions;
}

} // namespace

template <
    const char* concreteComponentName,
    typename ViewPropsT,
    typename ViewEventEmitterT>
void AbstractViewShadowNode<
    concreteComponentName,
    ViewPropsT,
    ViewEventEmitterT>::updateTextRunStateIfNeeded(Float fontSizeMultiplier) {
  if (!ReactNativeFeatureFlags::enableStringChildren()) {
    return;
  }

  const auto& anonymousBoxes = this->getAnonymousTextContentChildren();

  // Zero-cost hot path: a View that has never carried anonymous text runs
  // keeps a null `ViewState`, exactly like a plain View. State is allocated
  // lazily on the first runs (the null -> non-null transition below); once
  // allocated it persists — possibly emptied when text is removed — for the
  // node's life.
  if (anonymousBoxes.empty() &&
      (this->state_ == nullptr || this->getStateData().textRuns.empty())) {
    return;
  }

  this->ensureUnsealed();

  auto textRuns = std::vector<ViewState::TextRun>{};
  auto layoutManager = std::weak_ptr<const TextLayoutManager>{};
  const auto paintPositions =
      paintPositionsOfRuns(*this, this->getAnonymousTextContentChildIndices());
  textRuns.reserve(anonymousBoxes.size());
  for (size_t i = 0; i < anonymousBoxes.size(); i++) {
    const auto& box = anonymousBoxes[i];
    const auto* contentAccessor =
        dynamic_cast<const InlineTextContentAccessor*>(box.get());
    if (contentAccessor == nullptr) {
      continue;
    }
    if (layoutManager.expired()) {
      layoutManager = contentAccessor->getContentTextLayoutManager();
    }
    const auto documentOrder =
        i < paintPositions.size() ? paintPositions[i] : static_cast<int>(i);
    const auto contentFrame = box->getLayoutMetrics().frame;
    auto contentString =
        contentAccessor->getContentAttributedString(fontSizeMultiplier);
    auto accessibilityContent =
        contentAccessor->getInlineAccessibilityContent(contentString);

    // An `outside` list marker (css-lists-3 §3.2) is painted rather than
    // measured with the content, which is what lets the content hang past it:
    // it sits in the gutter the list's `padding-inline-start` reserves, to the
    // inline-start side of the content box, so every line of the item —
    // continuations included — starts at the content edge.
    const auto marker = contentAccessor->getOutsideMarker();
    if (marker.present) {
      // Sit the marker's glyphs on the content's first-line baseline rather
      // than top-aligning the boxes, because a symbolic marker renders at
      // kSymbolicMarkerFontScale and its own line is far shorter than the
      // content's. The content baseline (`LayoutableShadowNode::baseline`)
      // already includes the box's baseline-shift reserve, so nothing else is
      // added. When either baseline is unavailable, top-align the boxes below
      // that reserve.
      Float markerY =
          contentFrame.origin.y + contentString.baselineShiftInkOverflow().top;
      if (marker.baseline > 0) {
        if (const auto* layoutable =
                dynamic_cast<const LayoutableShadowNode*>(box.get())) {
          const auto contentBaseline =
              layoutable->baseline(LayoutContext{}, contentFrame.size);
          if (contentBaseline > 0) {
            markerY = contentFrame.origin.y + contentBaseline - marker.baseline;
          }
        }
      }
      textRuns.push_back(
          ViewState::TextRun{
              .attributedString = marker.attributedString,
              .accessibilityContent = {},
              .frame =
                  Rect{
                      .origin =
                          {contentFrame.origin.x - marker.size.width, markerY},
                      .size = marker.size},
              .documentOrder = documentOrder});
    }

    textRuns.push_back(
        ViewState::TextRun{
            .attributedString = std::move(contentString),
            .accessibilityContent = std::move(accessibilityContent),
            .frame = contentFrame,
            .paragraphAttributes =
                contentAccessor->getContentParagraphAttributes(),
            .documentOrder = documentOrder,
            // Leave the marker run above untagged: it shares this box's tag
            // and would collide in the run-layout handoff registry
            .runTag = box->getTag(),
            .isSelectable = contentAccessor->isContentSelectable()});
  }

  if (this->state_ == nullptr) {
    // First runs on a previously-stateless View: allocate the state on demand,
    // seeded from the family like `createInitialState` would (there is no
    // prior state to chain from).
    this->state_ = std::make_shared<const ConcreteState<ViewState>>(
        std::make_shared<const ViewState>(ViewState(
            std::move(textRuns),
            std::move(layoutManager),
            effectiveDynamicRangeLimit())),
        this->getFamilyShared());
  } else if (this->getStateData().textRuns != textRuns) {
    this->setStateData(ViewState(
        std::move(textRuns),
        std::move(layoutManager),
        this->getStateData().dynamicRangeLimit));
  }
}

template <
    const char* concreteComponentName,
    typename ViewPropsT,
    typename ViewEventEmitterT>
void AbstractViewShadowNode<
    concreteComponentName,
    ViewPropsT,
    ViewEventEmitterT>::layoutInlineAttachments(LayoutContext layoutContext) {
  if (!ReactNativeFeatureFlags::enableStringChildren()) {
    return;
  }
  const auto& boxes = this->getAnonymousTextContentChildren();
  if (boxes.empty()) {
    return;
  }

  // Clone-and-position each atomic inline (non-Yoga children), such as the
  // replaced `<img>` and atomic `display: 'inline'` elements, at its exact
  // offset within the run. The run box resolves each attachment's frame via
  // its line layout; the attachment is placed at the box origin plus that
  // frame, so it sits in its line and follows wrapping, like an atomic inline
  // in a web line box.
  auto* current = this;
  auto owning = std::shared_ptr<ShadowNode>{};

  for (const auto& box : boxes) {
    // Plain string-child runs contain only `#text` nodes, which carry neither
    // stampable inline elements nor atomic inline attachments.
    bool hasOnlyTextNodes = true;
    for (const auto& child : box->getChildren()) {
      if (child->getComponentHandle() != TextNodeShadowNode::Handle()) {
        hasOnlyTextNodes = false;
        break;
      }
    }
    if (hasOnlyTextNodes) {
      continue;
    }

    const auto boxFrame = box->getLayoutMetrics().frame;
    const auto* accessor =
        dynamic_cast<const InlineTextContentAccessor*>(box.get());

    // Give the run's inline elements (`<b>`, `<span>`, …) a real box to report
    // from `getBoundingClientRect()`, and a frame for the mounting layer to
    // compose a nested attachment onto. Goes through the accessor so this
    // module keeps no text dependency.
    // The origins stamped on this pass, keyed by family. A sealed element is
    // stamped by cloning the path to it, so the node reached through `box`
    // still carries its previous frame; the attachment pass below reads the
    // stamped origin from here instead.
    std::unordered_map<const ShadowNodeFamily*, Point> stampedOrigins;
    if (accessor != nullptr) {
      // Elements whose nodes are unsealed are stamped in place; the rest come
      // back here to be applied by cloning the path to them, as the
      // attachment loop below repositions an atomic inline. Without this, an
      // inline element keeps reporting its previous line's rect after a resize
      // rewraps the run around it.
      // One pass for all of them: `cloneTree` searches the subtree for its
      // family and rebuilds the spine down to it, so a call per element is
      // quadratic in the number of elements in the run.
      const auto pendingStamps = accessor->stampInlineElementMetrics(
          layoutContext, boxFrame.origin, this->getLayoutMetrics());
      if (!pendingStamps.empty()) {
        LayoutMetricsByFamily stampsByFamily;
        stampsByFamily.reserve(pendingStamps.size());
        stampedOrigins.reserve(pendingStamps.size());
        for (const auto& stamp : pendingStamps) {
          stampedOrigins[stamp.family] = stamp.metrics.frame.origin;
          stampsByFamily[stamp.family] = stamp.metrics;
        }
        auto replaced = cloneWithLayoutMetrics(*current, stampsByFamily);
        if (replaced != nullptr) {
          owning = std::move(replaced);
          current = static_cast<AbstractViewShadowNode*>(owning.get());
        }
      }
      accessor->dispatchTextLayoutIfNeeded(layoutContext);
    }

    const auto placements = accessor != nullptr
        ? accessor->getInlineAttachmentPlacements(layoutContext)
        : std::vector<InlineAttachmentPlacement>{};

    // Attachment candidates are every atomic inline in this inline formatting
    // context, at any depth. An inline box does not establish a formatting
    // context of its own: its children participate in the same one as the box
    // (CSS2 §9.4.2, css-inline-3 §2.1), so `<a><img></a>` puts the image on
    // this run's line exactly as a bare `<img>` does. The text side agrees:
    // `BaseTextShadowNode::buildAttributedString` recurses through nested
    // inline elements, so a nested `<img>` is measured and given an
    // attachment frame.
    //
    // Two kinds of inline box flow their contents into this run, and both are
    // descended into: an inline *text* element (`<a>`, `<span>`, `<b>`,
    // `<label>`, a nested `<Text>`), and a span-like `display: inline` Yoga
    // box. `InlineElementMetrics` decides what is stampable with the same
    // union. Anything that is itself an atomic inline (a replaced element, or a
    // box that establishes its own formatting context) is a leaf. `<img>`
    // carries `InlineText` as well, so it is the `InlineReplaced` check rather
    // than the trait that keeps it a leaf.
    //
    // An inline box mounts as a view at the frame stamped on it, so a
    // candidate inside one is placed relative to that frame: `parentOrigin` is
    // where the candidate's parent sits in this View's coordinate space.
    //
    // The cascade a candidate inherits is the box's with each inline box's
    // inheritable props folded in on the way down; it is handed to the clone
    // made below, the node this revision mounts.
    struct AttachmentCandidate {
      std::shared_ptr<const ShadowNode> node;
      Point parentOrigin;
      std::shared_ptr<const TextAttributes> cascade;
    };
    std::vector<AttachmentCandidate> attachmentCandidates;
    const auto* layoutableBox =
        YogaLayoutableShadowNode::asYogaLayoutable(*box);
    const auto* storedCascade =
        layoutableBox != nullptr ? layoutableBox->getStoredCascade() : nullptr;
    const auto boxCascade =
        storedCascade != nullptr && *storedCascade != nullptr
        ? *storedCascade
        : YogaLayoutableShadowNode::defaultCascadeTextAttributes();
    const auto flowsIntoThisRun = [](const ShadowNode& node) {
      if (node.getTraits().check(ShadowNodeTraits::Trait::InlineReplaced) ||
          YogaLayoutableShadowNode::isAtomicInline(node)) {
        return false;
      }
      const auto flows = YogaLayoutableShadowNode::isInlineLevelContent(node);
      // Structural invariant: "flows its contents into this run" and "is itself
      // an atomic inline" are exclusive and exhaustive over inline-level
      // content. If a node were both, its contents would be placed on this line
      // *and* it would be placed as a box — the same content laid out twice.
      react_native_assert(
          !(flows && YogaLayoutableShadowNode::isAtomicInline(node)) &&
          "an inline box cannot both flow its contents and be an atomic inline");
      return flows;
    };
    auto collectCandidates =
        [&](auto& self,
            const ShadowNode& parent,
            Point parentOrigin,
            const std::shared_ptr<const TextAttributes>& cascade) -> void {
      for (const auto& child : parent.getChildren()) {
        if (flowsIntoThisRun(*child)) {
          auto childOrigin = parentOrigin;
          auto childCascade = cascade;
          if (const auto* childViewProps = viewPropsOf(*child);
              childViewProps != nullptr &&
              childViewProps->hasInheritedTextProps) {
            auto next = std::make_shared<TextAttributes>(*cascade);
            childViewProps->applyInheritedTextAttributes(*next);
            childCascade = std::move(next);
          }
          // Only a box with a frame offsets its contents; a `#text` node
          // has no frame for the mounting layer to compose. Prefer the
          // origin stamped on this pass, and fall back to the node for an
          // element this run did not stamp.
          if (const auto* layoutableChild = child->asLayoutable()) {
            const auto stamped = !stampedOrigins.empty()
                ? stampedOrigins.find(&child->getFamily())
                : stampedOrigins.end();
            const auto origin = stamped != stampedOrigins.end()
                ? stamped->second
                : layoutableChild->getLayoutMetrics().frame.origin;
            childOrigin.x += origin.x;
            childOrigin.y += origin.y;
          }
          self(self, *child, childOrigin, childCascade);
        } else {
          attachmentCandidates.push_back({child, parentOrigin, cascade});
        }
      }
    };
    collectCandidates(collectCandidates, *box, Point{0, 0}, boxCascade);

    if (attachmentCandidates.empty()) {
      continue;
    }

    // One attachment can be looked up per candidate; a linear scan per
    // candidate is O(attachments²) in an attachment-heavy run.
    std::unordered_map<const ShadowNodeFamily*, const Rect*> placementsByFamily;
    placementsByFamily.reserve(placements.size());
    for (const auto& placement : placements) {
      placementsByFamily.emplace(placement.family, &placement.frame);
    }

    for (const auto& [runChild, parentOrigin, cascade] : attachmentCandidates) {
      const auto* layoutable = runChild->asLayoutable();
      if (layoutable == nullptr) {
        continue;
      }

      // The line layout's frame for this attachment is authoritative for both
      // offset and size; fall back to the box origin and a fresh measure only
      // if the platform layout manager reported no attachment frame.
      const Rect* attachmentFrame = nullptr;
      if (auto it = placementsByFamily.find(&runChild->getFamily());
          it != placementsByFamily.end()) {
        attachmentFrame = it->second;
      }

      // Treat a reported placement as proof that this candidate is an
      // attachment, since the line layout measured it into the run. A backing
      // component need not declare the traits: the expo-image `<img>` carries
      // neither InlineReplaced nor an inline display, and gating on them would
      // drop the frame the run reserved for it and mount the picture at the
      // line's start. The traits decide only for candidates the layout did
      // not place.
      if (attachmentFrame == nullptr &&
          !runChild->getTraits().check(
              ShadowNodeTraits::Trait::InlineReplaced) &&
          !YogaLayoutableShadowNode::isAtomicInline(*runChild)) {
        continue;
      }

      auto attachmentSize = attachmentFrame != nullptr &&
              (attachmentFrame->size.width != 0 ||
               attachmentFrame->size.height != 0)
          ? attachmentFrame->size
          : layoutable->getLayoutMetrics().frame.size;
      if (attachmentSize.width == 0 && attachmentSize.height == 0) {
        attachmentSize = layoutable->measure(
            layoutContext,
            LayoutConstraints{
                .minimumSize = {0, 0},
                .maximumSize = {
                    std::numeric_limits<Float>::infinity(),
                    std::numeric_limits<Float>::infinity()}});
      }
      // Text layout can report a negative extent for a clipped attachment.
      attachmentSize.width = std::max(Float{0}, attachmentSize.width);
      attachmentSize.height = std::max(Float{0}, attachmentSize.height);

      auto attachmentOrigin = Point{
          boxFrame.origin.x - parentOrigin.x,
          boxFrame.origin.y - parentOrigin.y};
      if (attachmentFrame != nullptr) {
        attachmentOrigin.x += attachmentFrame->origin.x;
        attachmentOrigin.y += attachmentFrame->origin.y;
      }

      owning = current->cloneTree(
          runChild->getFamily(), [&](const ShadowNode& oldShadowNode) {
            auto cloned = oldShadowNode.clone({});
            auto& clonedLayoutable =
                dynamic_cast<LayoutableShadowNode&>(*cloned);
            // Before its layout configures it from what it received
            if (auto* clonedYogaLayoutable =
                    dynamic_cast<YogaLayoutableShadowNode*>(cloned.get())) {
              clonedYogaLayoutable->receiveCascade(cascade);
            }
            clonedLayoutable.layoutTree(
                layoutContext,
                LayoutConstraints{
                    .minimumSize = attachmentSize,
                    .maximumSize = attachmentSize});
            auto metrics = clonedLayoutable.getLayoutMetrics();
            metrics.frame.origin = attachmentOrigin;
            clonedLayoutable.setLayoutMetrics(metrics);
            return cloned;
          });
      if (owning != nullptr) {
        current = static_cast<AbstractViewShadowNode*>(owning.get());
      }
    }
  }

  if (current != this) {
    // Keep the in-flow children Yoga already laid out. Cloning a path to an
    // attachment can also clone unrelated siblings while it adopts Yoga
    // children. Only the run children carry geometry from this pass.
    std::unordered_set<const ShadowNodeFamily*> runFamilies;
    for (const auto& box : boxes) {
      for (const auto& child : box->getChildren()) {
        runFamilies.insert(&child->getFamily());
      }
    }
    auto children =
        std::make_shared<std::vector<std::shared_ptr<const ShadowNode>>>(
            this->getChildren());
    const auto& placedChildren = current->getChildren();
    react_native_assert(children->size() == placedChildren.size());
    for (size_t index = 0; index < children->size(); index++) {
      if (runFamilies.contains(&(*children)[index]->getFamily())) {
        (*children)[index] = placedChildren[index];
      }
    }
    this->children_ = std::move(children);
  }
}

namespace {

/*
 * CSS2 §10.8.1 says an atomic inline aligns by "the baseline of its last line
 * box in the normal flow". Line boxes are not only the box's own: they live
 * wherever the flow puts them, including inside descendant blocks, which is
 * what these two functions walk to find.
 *
 * Every rule below is pinned to Safari (17 cases, `getBoundingClientRect` on
 * an inline-block of a fixed 60x40 in a 60px line, so the box is free to
 * float and every answer is distinguishable):
 *
 *  - text one, two, or N levels down behaves exactly like text directly in
 *    the box (48 / 48 / 48 for 10pt, 29 / 29 / 29 for 30pt);
 *  - the LAST line box wins even when it overflows the box's own height
 *    (two stacked blocks, 30pt then 10pt: baseline 45 inside a 40pt box);
 *  - a child with no line box is SKIPPED, not fatal — a trailing empty block
 *    falls back to the previous block's line box (29, not the bottom edge);
 *  - out-of-flow children never contribute: `position: absolute` and `float`
 *    both give the bottom edge (18), the same as an empty box;
 *  - a CLIPPED descendant contributes its own bottom margin edge rather than
 *    the line box inside it (23, between the line box's 29 and the box's own
 *    bottom edge at 18) — the same rule the box itself obeys, applied one
 *    level down. But only if it has one at all: a clipped EMPTY block gives
 *    the bottom edge (18), so clipping does not conjure a baseline;
 *  - offsets accumulate through padding and margins (a 12pt margin on the
 *    inner block moves the baseline by exactly 12).
 */

/*
 * Whether `node`'s subtree contains a line box at all — the question a
 * clipped box has to answer before it can offer its bottom edge.
 */
bool subtreeHasLineBox(
    const YogaLayoutableShadowNode& node,
    const LayoutContext& layoutContext);

/*
 * The baseline of the last in-flow line box in `node`'s subtree, in `node`'s
 * own coordinate space, or nullopt when the subtree has none.
 */
std::optional<Float> lastInFlowLineBoxBaseline(
    const YogaLayoutableShadowNode& node,
    const LayoutContext& layoutContext) {
  // An elided anonymous box is not a Yoga child, but it is exactly where this
  // container's line boxes live: the container IS the run's block container.
  if (auto* box = node.elidedInlineRun()) {
    const auto contentFrame = node.getLayoutMetrics().getContentFrame();
    return contentFrame.origin.y +
        box->lastLineBaseline(layoutContext, contentFrame.size);
  }

  const auto& children = node.getYogaLayoutableChildren();
  for (auto it = children.rbegin(); it != children.rend(); ++it) {
    const auto& child = *it;
    if (child == nullptr) {
      continue;
    }

    // Out of flow: absolutely positioned boxes and floats are not in the
    // normal flow, so their line boxes are not the ones being asked about.
    const auto* yogaProps =
        dynamic_cast<const YogaStylableProps*>(child->getProps().get());
    if (yogaProps != nullptr) {
      const auto& style = yogaProps->yogaStyle;
      if (style.positionType() == yoga::PositionType::Absolute ||
          style.floatSide() != yoga::FloatSide::None) {
        continue;
      }
    }

    const auto* layoutableChild =
        dynamic_cast<const LayoutableShadowNode*>(child.get());
    if (layoutableChild == nullptr) {
      continue;
    }
    const auto childFrame = layoutableChild->getLayoutMetrics().frame;

    // A clipped box aligns by its bottom margin edge whatever is inside it —
    // the same escape hatch CSS2 gives the atomic inline itself, for the same
    // reason: a line box that can be scrolled or cropped out of sight is a
    // meaningless thing to align to. It still has to HAVE one, though.
    const auto* viewProps = viewPropsOf(*child);
    if (viewProps != nullptr && viewProps->getClipsContentToBounds()) {
      if (subtreeHasLineBox(*child, layoutContext)) {
        return childFrame.origin.y + childFrame.size.height;
      }
      continue;
    }

    // A node with line boxes of its own — the anonymous inline formatting
    // context a View wraps its inline content in, or a node that reports its
    // own baseline, such as a paragraph or a text input — IS where line boxes
    // live, and its own `baseline()` is that line box's.
    if (child->getTraits().check(ShadowNodeTraits::Trait::AnonymousBox) ||
        child->getTraits().check(ShadowNodeTraits::Trait::BaselineYogaNode)) {
      return childFrame.origin.y +
          layoutableChild->lastLineBaseline(layoutContext, childFrame.size);
    }

    // Anything else is a box that may contain line boxes further down. A
    // child that yields nothing is skipped rather than answered for, so a
    // trailing empty block falls back to its predecessor.
    if (auto inner = lastInFlowLineBoxBaseline(*child, layoutContext)) {
      return childFrame.origin.y + *inner;
    }
  }
  return std::nullopt;
}

bool subtreeHasLineBox(
    const YogaLayoutableShadowNode& node,
    const LayoutContext& layoutContext) {
  if (node.getTraits().check(ShadowNodeTraits::Trait::AnonymousBox) ||
      node.getTraits().check(ShadowNodeTraits::Trait::BaselineYogaNode)) {
    return true;
  }
  return lastInFlowLineBoxBaseline(node, layoutContext).has_value();
}

/*
 * `node` laid out on a clone at `size`, exactly as
 * `ParagraphShadowNode::baseline` lays out its content. A baseline is asked
 * DURING the parent's measure pass, when the node's own children still carry
 * stale metrics — reading them directly returned a baseline of zero, which
 * pushed the box a full descent below the line instead of onto it.
 */
template <typename ShadowNodeT>
std::shared_ptr<ShadowNodeT> layOutCloneAt(
    const ShadowNodeT& node,
    const LayoutContext& layoutContext,
    Size size) {
  auto laidOut = std::static_pointer_cast<ShadowNodeT>(node.clone({}));
  auto localLayoutContext = layoutContext;
  localLayoutContext.affectedNodes = nullptr;
  laidOut->layoutTree(
      localLayoutContext,
      LayoutConstraints{
          .minimumSize = size,
          .maximumSize = size,
          .layoutDirection = node.getLayoutMetrics().layoutDirection});
  return laidOut;
}

} // namespace

template <
    const char* concreteComponentName,
    typename ViewPropsT,
    typename ViewEventEmitterT>
Float AbstractViewShadowNode<
    concreteComponentName,
    ViewPropsT,
    ViewEventEmitterT>::baseline(const LayoutContext& layoutContext, Size size)
    const {
  const auto& viewProps =
      static_cast<const ViewPropsT&>(*this->getProps().get());
  if (viewProps.displayBlock ||
      viewProps.yogaStyle.display() != yoga::Display::Flex) {
    return YogaLayoutableShadowNode::baseline(layoutContext, size);
  }

  // CSS Flexbox §8.5 exports the first flex line's participating baseline,
  // or its first item's baseline. Yoga already selects that item and adds
  // its laid-out offset, including alignment and padding. Clipping does not
  // replace it with the bottom edge; that rule is an inline-block's.
  return yoga::calculateBaseline(
      &layOutCloneAt(*this, layoutContext, size)->yogaNode_);
}

template <
    const char* concreteComponentName,
    typename ViewPropsT,
    typename ViewEventEmitterT>
Float AbstractViewShadowNode<
    concreteComponentName,
    ViewPropsT,
    ViewEventEmitterT>::
    lastLineBaseline(const LayoutContext& layoutContext, Size size) const {
  // CSS2 §10.8.1: an inline-block's baseline is the baseline of its last
  // in-flow line box; with no line boxes it is the bottom margin edge. The
  // line boxes live in the anonymous IFC box this View wraps its inline
  // content in, so the baseline is that box's own baseline plus wherever the
  // box sits inside this one (padding, borders, preceding blocks).
  //
  // The same rule has a second escape hatch: a box whose `overflow` is not
  // `visible` also aligns by its bottom edge, whatever its content. Clipping
  // makes the last line box a meaningless thing to align to — it can be
  // scrolled or cropped out of sight entirely, which would drag the whole line
  // with it. `getClipsContentToBounds()` is exactly `overflow != visible`.
  //
  // The spec says bottom *margin* edge; this returns the bottom border edge,
  // which is the same thing here because an atomic inline is measured and
  // mounted as its border box — margin sits outside the frame the attachment
  // uses, so adding it would offset the baseline from the box actually drawn.
  // The no-line-boxes fallback below returns the same edge for the same reason.
  const auto& viewProps =
      static_cast<const ViewPropsT&>(*this->getProps().get());
  if (viewProps.getClipsContentToBounds()) {
    return size.height;
  }

  auto baseline = lastInFlowLineBoxBaseline(
      *layOutCloneAt(*this, layoutContext, size), layoutContext);
  return baseline.has_value() ? *baseline : size.height;
}

// Explicitly instantiate the concrete specializations so their member
// definitions above are emitted here (and linkable from other translation
// units): `<View>`, the intrinsic `<div>`, and `<button>`.
//
// The template arguments have to match the `using` declarations EXACTLY,
// event emitter included — an instantiation that differs in one argument is a
// different class, and the link fails with every member of it undefined rather
// than with anything that names the mismatch.
template class AbstractViewShadowNode<ViewComponentName, ViewProps>;
template class AbstractViewShadowNode<
    ElementBoxComponentName,
    ElementBoxProps,
    ElementBoxEventEmitter>;
template class AbstractViewShadowNode<
    ElementButtonComponentName,
    ElementButtonProps,
    ElementButtonEventEmitter>;

} // namespace facebook::react
