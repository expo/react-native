/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <react/cxxstableapi/UmbrellaGuard.h>

#include <yoga/style/Style.h>

#include <react/renderer/components/view/EnvironmentDependency.h>
#include <react/renderer/core/Props.h>
#include <react/renderer/core/PropsParserContext.h>
#include <react/renderer/debug/DebugStringConvertible.h>

namespace facebook::react {

/*
 * `vertical-align` as it applies to an atomic inline; `Baseline` is CSS's
 * initial value
 */
enum class AtomicInlineVerticalAlign : uint8_t {
  Baseline,
  Top,
  Bottom,
  Middle,
};

class YogaStylableProps : public Props {
 public:
  YogaStylableProps() = default;
  YogaStylableProps(
      const PropsParserContext &context,
      const YogaStylableProps &sourceProps,
      const RawProps &rawProps,
      const std::function<bool(const std::string &)> &filterObjectKeys = nullptr);

  void
  setProp(const PropsParserContext &context, RawPropsPropNameHash hash, const char *propName, const RawValue &value);

  /*
   * The style with every `env()` on it resolved against `environmentValues`.
   *
   * Returns `yogaStyle` untouched when there are none, which is almost always,
   * so a caller can ask unconditionally without paying for a copy.
   */
  yoga::Style resolveEnvironment(const EnvironmentValues &environmentValues) const;

#pragma mark - Props

  /*
   * Declared FIRST because `yogaStyle`'s initialiser fills it: the conversion
   * that parses the style is also what discovers the `env()`s in it, and
   * members are initialised in declaration order.
   */
  std::vector<EnvironmentDependency> environmentDependencies{};

  yoga::Style yogaStyle{};

  // Duplicates of existing properties with different names, taking
  // precedence. E.g. "marginBlock" instead of "marginVertical"
  yoga::Style::Length insetInlineStart;
  yoga::Style::Length insetInlineEnd;

  yoga::Style::Length marginInline;
  yoga::Style::Length marginInlineStart;
  yoga::Style::Length marginInlineEnd;
  yoga::Style::Length marginBlock;

  yoga::Style::Length paddingInline;
  yoga::Style::Length paddingInlineStart;
  yoga::Style::Length paddingInlineEnd;
  yoga::Style::Length paddingBlock;

  yoga::Style::Length borderBlockWidth;
  yoga::Style::Length borderInlineWidth;
  yoga::Style::Length borderInlineStartWidth;
  yoga::Style::Length borderInlineEndWidth;

  // BlockEnd/BlockStart map to top/bottom (no writing mode), but we preserve
  // Yoga's precedence and prefer specific edges (e.g. top) to ones which are
  // flow relative (e.g. blockStart).
  yoga::Style::Length insetBlockStart;
  yoga::Style::Length insetBlockEnd;

  yoga::Style::Length marginBlockStart;
  yoga::Style::Length marginBlockEnd;

  yoga::Style::Length paddingBlockStart;
  yoga::Style::Length paddingBlockEnd;

  yoga::Style::Length borderBlockStartWidth;
  yoga::Style::Length borderBlockEndWidth;

  /*
   * True when style `display` is 'block'. Yoga lays the View out as a CSS
   * block container (`yoga::Display::Block`) when `enableYogaDisplayBlock` is
   * on; the parsed `yogaStyle.display()` stays Flex so that turning the flag
   * off leaves the View exactly as it was.
   */
  bool displayBlock{false};

  /*
   * True when style `display` is 'flow-root': a block container that
   * establishes a block formatting context of its own (css-display-3 §2), so
   * its children's margins do not collapse through its edges. `displayBlock`
   * is true too.
   */
  bool displayFlowRoot{false};

  /*
   * True when style `display` is 'inline' (CSS inline-level box). Inline-ness
   * is resolved at box generation, never in Yoga: in a block container the
   * element becomes an atomic inline-level box flowing in the parent's inline
   * formatting context; in a flex container it is blockified into a regular
   * flex item (css-display-3 §2.7).
   */
  bool displayInline{false};
  /*
   * `display:'inline-flex'`/`'inline-block'`: inline-level, but establishing a
   * formatting context, so the box is always atomic and its contents never
   * fold into the surrounding inline flow the way a span-like `inline` does.
   */
  bool displayInlineAtomic{false};

  /*
   * `vertical-align`, for an inline-level box.
   *
   * How an atomic inline sits on its line (CSS2 §10.8.1): `baseline` — the
   * initial value — puts the box's own baseline on the line's, `top` and
   * `bottom` align it with the line box's edges, `middle` centres it on the
   * line's middle.
   *
   * A property of the BOX rather than of the text, which is why it lives here
   * and not in `TextAttributes`: it says where this box goes, not how any
   * glyph is drawn. It reaches the line through the fragment the box
   * contributes (`AttributedString::Fragment::atomicInlineVerticalAlign`) and
   * is honoured by each engine when it places the attachment.
   */
  AtomicInlineVerticalAlign verticalAlign{AtomicInlineVerticalAlign::Baseline};

  /*
   * Whether `justifyContent` / `alignContent` were explicitly authored, so
   * `display: 'grid'` and `'grid-lanes'` apply CSS's default `stretch` only
   * when the author omitted them regardless of property order or updates.
   */
  bool hasExplicitJustifyContent{false};
  bool hasExplicitAlignContent{false};

#if RN_DEBUG_STRING_CONVERTIBLE

#pragma mark - DebugStringConvertible (Partial)

  SharedDebugStringConvertibleList getDebugProps() const override;

#endif

 private:
  void convertRawPropAliases(
      const PropsParserContext &context,
      const YogaStylableProps &sourceProps,
      const RawProps &rawProps);
};

} // namespace facebook::react
