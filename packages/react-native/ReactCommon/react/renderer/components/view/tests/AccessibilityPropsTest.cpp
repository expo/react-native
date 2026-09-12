/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>

#include <react/renderer/components/view/AccessibilityPrimitives.h>
#include <react/renderer/components/view/ViewProps.h>
#include <react/renderer/core/RawProps.h>
#include <react/renderer/core/RawPropsParser.h>

namespace facebook::react {

namespace {

// AccessibilityProps is a mixin rather than a Props descendant, so it is
// parsed through ViewProps, the concrete type that inherits it.
ViewProps parse(
    const folly::dynamic& rawPropsValue,
    const ViewProps& sourceProps = ViewProps()) {
  ContextContainer contextContainer{};
  PropsParserContext parserContext{-1, contextContainer};

  auto raw = RawProps(rawPropsValue);
  auto parser = RawPropsParser();
  parser.prepare<ViewProps>();
  raw.parse(parser);

  return {parserContext, sourceProps, raw};
}

ViewProps parseWithIteratorSetter(
    const folly::dynamic& rawPropsValue,
    const ViewProps& sourceProps = ViewProps()) {
  ContextContainer contextContainer{};
  PropsParserContext parserContext{-1, contextContainer};

  auto raw = RawProps(rawPropsValue);
  ViewProps props(sourceProps);
  raw.forEachItem([&](std::string_view name, const RawValue& value) {
    props.setProp(parserContext, RAW_PROPS_KEY_HASH(name), name.data(), value);
  });
  return props;
}

void runBothParsers(
    const std::function<
        void(ViewProps (*)(const folly::dynamic&, const ViewProps&))>& testFn) {
  testFn(&parse);
  testFn(&parseWithIteratorSetter);
}

bool hasTrait(AccessibilityTraits traits, AccessibilityTraits expected) {
  return (traits & expected) == expected;
}

} // namespace

TEST(AccessibilityPropsTest, derives_traits_from_role) {
  auto props = parse(folly::dynamic::object("role", "button"));

  EXPECT_TRUE(hasTrait(props.accessibilityTraits, AccessibilityTraits::Button));
}

TEST(AccessibilityPropsTest, derives_adjustable_trait_from_slider_role) {
  auto props = parse(folly::dynamic::object("role", "slider"));

  EXPECT_TRUE(
      hasTrait(props.accessibilityTraits, AccessibilityTraits::Adjustable));
}

TEST(AccessibilityPropsTest, derives_traits_from_accessibility_role) {
  auto props = parse(folly::dynamic::object("accessibilityRole", "image"));

  EXPECT_TRUE(hasTrait(props.accessibilityTraits, AccessibilityTraits::Image));
}

TEST(AccessibilityPropsTest, role_takes_precedence_over_accessibility_role) {
  auto props = parse(
      folly::dynamic::object("role", "button")("accessibilityRole", "image"));

  EXPECT_TRUE(hasTrait(props.accessibilityTraits, AccessibilityTraits::Button));
  EXPECT_FALSE(hasTrait(props.accessibilityTraits, AccessibilityTraits::Image));
}

// The selected/disabled bits used to be applied by RCTViewComponentView on top
// of the role-derived bitmask, which meant they were lost whenever the traits
// were rewritten. They are now folded in at the props layer.
TEST(AccessibilityPropsTest, folds_selected_state_into_role_traits) {
  auto props = parse(
      folly::dynamic::object("role", "button")(
          "accessibilityState", folly::dynamic::object("selected", true)));

  EXPECT_TRUE(hasTrait(props.accessibilityTraits, AccessibilityTraits::Button));
  EXPECT_TRUE(
      hasTrait(props.accessibilityTraits, AccessibilityTraits::Selected));
}

TEST(AccessibilityPropsTest, folds_disabled_state_into_role_traits) {
  auto props = parse(
      folly::dynamic::object("role", "button")(
          "accessibilityState", folly::dynamic::object("disabled", true)));

  EXPECT_TRUE(hasTrait(props.accessibilityTraits, AccessibilityTraits::Button));
  EXPECT_TRUE(
      hasTrait(props.accessibilityTraits, AccessibilityTraits::NotEnabled));
}

TEST(AccessibilityPropsTest, omits_state_traits_when_state_is_absent) {
  auto props = parse(folly::dynamic::object("role", "button"));

  EXPECT_FALSE(
      hasTrait(props.accessibilityTraits, AccessibilityTraits::Selected));
  EXPECT_FALSE(
      hasTrait(props.accessibilityTraits, AccessibilityTraits::NotEnabled));
}

// A recycled view is re-parsed against the previous mount's props as source.
// Clearing selected must drop the trait rather than leave it latched on.
TEST(AccessibilityPropsTest, clearing_selected_state_drops_the_trait) {
  auto selected = parse(
      folly::dynamic::object("role", "button")(
          "accessibilityState", folly::dynamic::object("selected", true)));
  ASSERT_TRUE(
      hasTrait(selected.accessibilityTraits, AccessibilityTraits::Selected));

  auto cleared = parse(
      folly::dynamic::object("role", "button")(
          "accessibilityState", folly::dynamic::object("selected", false)),
      selected);

  EXPECT_TRUE(
      hasTrait(cleared.accessibilityTraits, AccessibilityTraits::Button));
  EXPECT_FALSE(
      hasTrait(cleared.accessibilityTraits, AccessibilityTraits::Selected));
}

TEST(AccessibilityPropsTest, inherits_role_traits_when_raw_props_are_absent) {
  auto source = parse(folly::dynamic::object("role", "button"));

  auto props = parse(folly::dynamic::object("nativeID", "abc"), source);

  EXPECT_TRUE(hasTrait(props.accessibilityTraits, AccessibilityTraits::Button));
}

// `selected` is tri-state. A host platform needs to tell "this component is
// selectable and currently unselected" (explicit `false`) apart from "this
// component is not selectable at all" (unset), because the two map to
// different accessibility APIs. Windows, for example, only implements
// ISelectionItemProvider for the former.
// See: github.com/facebook/react-native/issues/46988

TEST(
    AccessibilityPropsTest,
    keeps_unset_selected_distinct_from_explicit_false) {
  auto unset = parse(
      folly::dynamic::object("accessibilityState", folly::dynamic::object()));
  auto explicitlyFalse = parse(
      folly::dynamic::object(
          "accessibilityState", folly::dynamic::object("selected", false)));
  auto explicitlyTrue = parse(
      folly::dynamic::object(
          "accessibilityState", folly::dynamic::object("selected", true)));

  ASSERT_TRUE(unset.accessibilityState.has_value());
  ASSERT_TRUE(explicitlyFalse.accessibilityState.has_value());
  ASSERT_TRUE(explicitlyTrue.accessibilityState.has_value());

  EXPECT_FALSE(unset.accessibilityState->selected.has_value());
  EXPECT_EQ(explicitlyFalse.accessibilityState->selected, std::optional(false));
  EXPECT_EQ(explicitlyTrue.accessibilityState->selected, std::optional(true));
}

TEST(AccessibilityPropsTest, omitted_state_leaves_selected_unset) {
  auto props = parse(folly::dynamic::object("nativeID", "abc"));

  EXPECT_FALSE(props.accessibilityState.has_value());
}

// Props diffing drives mounting, so the two states must not compare equal —
// otherwise toggling between them would never reach the host view.
TEST(AccessibilityPropsTest, unset_and_explicitly_false_selected_differ) {
  auto unset = AccessibilityState{};
  auto explicitlyFalse = AccessibilityState{.selected = false};

  EXPECT_FALSE(unset == explicitlyFalse);
}

// Guards the silent-conversion hazard: `std::optional<bool>` is contextually
// convertible to `bool`, so a bare `if (state.selected)` still compiles but
// tests engagement rather than value. That would apply the Selected trait to
// an explicitly unselected component.
TEST(AccessibilityPropsTest, explicitly_false_selected_omits_selected_trait) {
  auto props = parse(
      folly::dynamic::object("role", "button")(
          "accessibilityState", folly::dynamic::object("selected", false)));

  EXPECT_TRUE(hasTrait(props.accessibilityTraits, AccessibilityTraits::Button));
  EXPECT_FALSE(
      hasTrait(props.accessibilityTraits, AccessibilityTraits::Selected));
}

TEST(AccessibilityPropsTest, unset_selected_omits_selected_trait) {
  auto props = parse(
      folly::dynamic::object("role", "button")(
          "accessibilityState", folly::dynamic::object()));

  EXPECT_TRUE(hasTrait(props.accessibilityTraits, AccessibilityTraits::Button));
  EXPECT_FALSE(
      hasTrait(props.accessibilityTraits, AccessibilityTraits::Selected));
}

TEST(AccessibilityPropsTest, maps_aria_label_and_restores_native_on_removal) {
  runBothParsers([](auto parseFn) {
    auto both = parseFn(
        folly::dynamic::object("aria-label", "aria")(
            "accessibilityLabel", "native"),
        ViewProps());
    EXPECT_EQ(both.accessibilityLabel, "aria");

    auto updatedNative =
        parseFn(folly::dynamic::object("accessibilityLabel", "native2"), both);
    EXPECT_EQ(updatedNative.accessibilityLabel, "aria");

    auto removedAria =
        parseFn(folly::dynamic::object("aria-label", nullptr), updatedNative);
    EXPECT_EQ(removedAria.accessibilityLabel, "native2");
  });
}

TEST(AccessibilityPropsTest, maps_aria_labelledby_splitting_on_commas) {
  runBothParsers([](auto parseFn) {
    auto props = parseFn(
        folly::dynamic::object("aria-labelledby", "first , second,third"),
        ViewProps());
    EXPECT_EQ(
        props.accessibilityLabelledBy.value,
        (std::vector<std::string>{"first", "second", "third"}));

    auto cleared =
        parseFn(folly::dynamic::object("aria-labelledby", nullptr), props);
    EXPECT_TRUE(cleared.accessibilityLabelledBy.value.empty());
  });
}

TEST(AccessibilityPropsTest, maps_aria_live_including_off_and_restores_native) {
  runBothParsers([](auto parseFn) {
    auto off = parseFn(
        folly::dynamic::object("aria-live", "off")(
            "accessibilityLiveRegion", "assertive"),
        ViewProps());
    EXPECT_EQ(off.accessibilityLiveRegion, AccessibilityLiveRegion::None);

    auto polite = parseFn(folly::dynamic::object("aria-live", "polite"), off);
    EXPECT_EQ(polite.accessibilityLiveRegion, AccessibilityLiveRegion::Polite);

    auto restored =
        parseFn(folly::dynamic::object("aria-live", nullptr), polite);
    EXPECT_EQ(
        restored.accessibilityLiveRegion, AccessibilityLiveRegion::Assertive);
  });
}

TEST(AccessibilityPropsTest, maps_aria_modal_and_aria_hidden) {
  runBothParsers([](auto parseFn) {
    auto modal =
        parseFn(folly::dynamic::object("aria-modal", true), ViewProps());
    EXPECT_TRUE(modal.accessibilityViewIsModal);

    auto hidden = parseFn(
        folly::dynamic::object("importantForAccessibility", "yes")(
            "aria-hidden", true),
        ViewProps());
    EXPECT_TRUE(hidden.accessibilityElementsHidden);
    EXPECT_EQ(
        hidden.importantForAccessibility,
        ImportantForAccessibility::NoHideDescendants);

    auto unhidden =
        parseFn(folly::dynamic::object("aria-hidden", false), hidden);
    EXPECT_FALSE(unhidden.accessibilityElementsHidden);
    EXPECT_EQ(
        unhidden.importantForAccessibility, ImportantForAccessibility::Yes);

    auto removed =
        parseFn(folly::dynamic::object("aria-hidden", nullptr), hidden);
    EXPECT_FALSE(removed.accessibilityElementsHidden);
    EXPECT_EQ(
        removed.importantForAccessibility, ImportantForAccessibility::Yes);
  });
}

TEST(
    AccessibilityPropsTest,
    merges_aria_state_props_with_accessibility_state_and_resets_when_removed) {
  runBothParsers([](auto parseFn) {
    auto ariaOnly = parseFn(
        folly::dynamic::object("aria-busy", true)("aria-checked", "mixed")(
            "aria-disabled", true)("aria-expanded", false)(
            "aria-selected", true),
        ViewProps());
    ASSERT_TRUE(ariaOnly.accessibilityState.has_value());
    EXPECT_TRUE(ariaOnly.accessibilityState->busy);
    EXPECT_EQ(ariaOnly.accessibilityState->checked, AccessibilityState::Mixed);
    EXPECT_TRUE(ariaOnly.accessibilityState->disabled);
    EXPECT_EQ(ariaOnly.accessibilityState->expanded, std::optional(false));
    EXPECT_EQ(ariaOnly.accessibilityState->selected, std::optional(true));
    EXPECT_TRUE(
        hasTrait(ariaOnly.accessibilityTraits, AccessibilityTraits::Selected));
    EXPECT_TRUE(hasTrait(
        ariaOnly.accessibilityTraits, AccessibilityTraits::NotEnabled));

    auto cleared = parseFn(
        folly::dynamic::object("aria-busy", nullptr)("aria-checked", nullptr)(
            "aria-disabled", nullptr)("aria-expanded", nullptr)(
            "aria-selected", nullptr),
        ariaOnly);
    EXPECT_FALSE(cleared.accessibilityState.has_value());
    EXPECT_FALSE(
        hasTrait(cleared.accessibilityTraits, AccessibilityTraits::Selected));
    EXPECT_FALSE(
        hasTrait(cleared.accessibilityTraits, AccessibilityTraits::NotEnabled));

    auto merged = parseFn(
        folly::dynamic::object("aria-selected", true)(
            "accessibilityState",
            folly::dynamic::object("busy", true)("selected", false)),
        ViewProps());
    ASSERT_TRUE(merged.accessibilityState.has_value());
    EXPECT_TRUE(merged.accessibilityState->busy);
    EXPECT_EQ(merged.accessibilityState->selected, std::optional(true));

    auto afterStateUpdate = parseFn(
        folly::dynamic::object(
            "accessibilityState",
            folly::dynamic::object("busy", false)("disabled", true)),
        merged);
    ASSERT_TRUE(afterStateUpdate.accessibilityState.has_value());
    EXPECT_FALSE(afterStateUpdate.accessibilityState->busy);
    EXPECT_TRUE(afterStateUpdate.accessibilityState->disabled);
    EXPECT_EQ(
        afterStateUpdate.accessibilityState->selected, std::optional(true));

    auto afterAriaRemoved = parseFn(
        folly::dynamic::object("aria-selected", nullptr), afterStateUpdate);
    ASSERT_TRUE(afterAriaRemoved.accessibilityState.has_value());
    EXPECT_TRUE(afterAriaRemoved.accessibilityState->disabled);
    EXPECT_FALSE(afterAriaRemoved.accessibilityState->selected.has_value());
  });
}

TEST(AccessibilityPropsTest, merges_aria_value_props_with_accessibility_value) {
  runBothParsers([](auto parseFn) {
    auto merged = parseFn(
        folly::dynamic::object("aria-valuenow", 42)("aria-valuetext", "42%")(
            "accessibilityValue",
            folly::dynamic::object("min", 0)("max", 100)("now", 10)),
        ViewProps());
    EXPECT_EQ(merged.accessibilityValue.min, std::optional(0));
    EXPECT_EQ(merged.accessibilityValue.max, std::optional(100));
    EXPECT_EQ(merged.accessibilityValue.now, std::optional(42));
    EXPECT_EQ(
        merged.accessibilityValue.text, std::optional<std::string>("42%"));

    auto removed = parseFn(
        folly::dynamic::object("aria-valuenow", nullptr)(
            "aria-valuetext", nullptr),
        merged);
    EXPECT_EQ(removed.accessibilityValue.now, std::optional(10));
    EXPECT_FALSE(removed.accessibilityValue.text.has_value());
  });
}

TEST(AccessibilityPropsTest, maps_id_to_native_id_and_restores_native_id) {
  runBothParsers([](auto parseFn) {
    auto both = parseFn(
        folly::dynamic::object("id", "from-id")("nativeID", "from-native"),
        ViewProps());
    EXPECT_EQ(both.nativeId, "from-id");

    auto updatedNative =
        parseFn(folly::dynamic::object("nativeID", "from-native-2"), both);
    EXPECT_EQ(updatedNative.nativeId, "from-id");

    auto removedId =
        parseFn(folly::dynamic::object("id", nullptr), updatedNative);
    EXPECT_EQ(removedId.nativeId, "from-native-2");

    auto idOnly = parseFn(folly::dynamic::object("id", "only"), ViewProps());
    EXPECT_EQ(idOnly.nativeId, "only");
    auto idCleared = parseFn(folly::dynamic::object("id", nullptr), idOnly);
    EXPECT_EQ(idCleared.nativeId, "");
  });
}

} // namespace facebook::react
