/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "AccessibilityProps.h"

#include <react/renderer/components/view/accessibilityPropsConversions.h>
#include <react/renderer/components/view/propsConversions.h>
#include <react/renderer/core/propsConversions.h>
#include <react/renderer/debug/debugStringConvertibleUtils.h>

#include <cctype>
#include <cstdlib>

namespace facebook::react {

struct AccessibilityProps::AriaOverlay {
  // Authored native prop values, kept so removing an `aria-*` or `id` prop
  // restores them and partial updates preserve active overrides.
  std::string nativeLabel;
  AccessibilityLabelledBy nativeLabelledBy{};
  AccessibilityLiveRegion nativeLiveRegion{AccessibilityLiveRegion::None};
  bool nativeViewIsModal{false};
  bool nativeElementsHidden{false};
  ImportantForAccessibility nativeImportantForAccessibility{
      ImportantForAccessibility::Auto};
  std::optional<AccessibilityState> nativeState{std::nullopt};
  AccessibilityValue nativeValue{};
  std::optional<std::string> nativeId;

  // Authored web/ARIA overrides.
  std::optional<std::string> ariaLabel;
  std::optional<AccessibilityLabelledBy> ariaLabelledBy;
  std::optional<AccessibilityLiveRegion> ariaLive;
  std::optional<bool> ariaModal;
  std::optional<bool> ariaHidden;
  std::optional<bool> ariaBusy;
  std::optional<AccessibilityState::CheckedState> ariaChecked;
  std::optional<bool> ariaDisabled;
  std::optional<bool> ariaExpanded;
  std::optional<bool> ariaSelected;
  std::optional<int> ariaValueMin;
  std::optional<int> ariaValueMax;
  std::optional<int> ariaValueNow;
  std::optional<std::string> ariaValueText;
  std::optional<std::string> id;

  bool hasAnyOverride() const {
    return ariaLabel.has_value() || ariaLabelledBy.has_value() ||
        ariaLive.has_value() || ariaModal.has_value() ||
        ariaHidden.has_value() || ariaBusy.has_value() ||
        ariaChecked.has_value() || ariaDisabled.has_value() ||
        ariaExpanded.has_value() || ariaSelected.has_value() ||
        ariaValueMin.has_value() || ariaValueMax.has_value() ||
        ariaValueNow.has_value() || ariaValueText.has_value() || id.has_value();
  }

  void applyProp(
      const PropsParserContext& context,
      RawPropsPropNameHash hash,
      const RawValue& value);
};

namespace {

// An ARIA boolean as JS or markup writes it: a boolean or `"true"` / `"false"`.
std::optional<bool> parseAriaBoolean(const RawValue& value) {
  if (!value.hasValue()) {
    return std::nullopt;
  }
  if (value.hasType<bool>()) {
    return (bool)value;
  }
  if (value.hasType<std::string>()) {
    const auto text = (std::string)value;
    if (text == "true") {
      return true;
    }
    if (text == "false") {
      return false;
    }
  }
  return std::nullopt;
}

std::optional<int> parseAriaInteger(const RawValue& value) {
  if (!value.hasValue()) {
    return std::nullopt;
  }
  if (value.hasType<int>()) {
    return (int)value;
  }
  if (value.hasType<double>()) {
    return static_cast<int>((double)value);
  }
  if (value.hasType<std::string>()) {
    const auto text = (std::string)value;
    char* end = nullptr;
    const double number = std::strtod(text.c_str(), &end);
    if (end != text.c_str() && *end == '\0') {
      return static_cast<int>(number);
    }
  }
  return std::nullopt;
}

std::optional<std::string> parseAriaString(const RawValue& value) {
  if (!value.hasValue() || !value.hasType<std::string>()) {
    return std::nullopt;
  }
  return (std::string)value;
}

std::optional<AccessibilityState::CheckedState> parseAriaChecked(
    const RawValue& value) {
  if (!value.hasValue()) {
    return std::nullopt;
  }
  if (value.hasType<bool>()) {
    return (bool)value ? AccessibilityState::Checked
                       : AccessibilityState::Unchecked;
  }
  if (value.hasType<std::string>()) {
    const auto text = (std::string)value;
    if (text == "mixed") {
      return AccessibilityState::Mixed;
    }
    if (text == "true") {
      return AccessibilityState::Checked;
    }
    if (text == "false") {
      return AccessibilityState::Unchecked;
    }
  }
  return std::nullopt;
}

std::optional<AccessibilityLiveRegion> parseAriaLive(const RawValue& value) {
  if (!value.hasValue() || !value.hasType<std::string>()) {
    return std::nullopt;
  }
  const auto text = (std::string)value;
  if (text == "polite") {
    return AccessibilityLiveRegion::Polite;
  }
  if (text == "assertive") {
    return AccessibilityLiveRegion::Assertive;
  }
  return AccessibilityLiveRegion::None;
}

// Matches `ariaLabelledBy.split(/\s*,\s*/g)` in View.js.
std::optional<AccessibilityLabelledBy> parseAriaLabelledBy(
    const RawValue& value) {
  if (!value.hasValue()) {
    return std::nullopt;
  }
  AccessibilityLabelledBy result;
  if (value.hasType<std::vector<std::string>>()) {
    result.value = (std::vector<std::string>)value;
    return result;
  }
  if (value.hasType<std::string>()) {
    const auto text = (std::string)value;
    size_t segmentStart = 0;
    for (size_t i = 0; i < text.size(); ++i) {
      if (text[i] == ',') {
        size_t segmentEnd = i;
        while (segmentEnd > segmentStart &&
               std::isspace(static_cast<unsigned char>(text[segmentEnd - 1]))) {
          --segmentEnd;
        }
        result.value.push_back(
            text.substr(segmentStart, segmentEnd - segmentStart));
        while (i + 1 < text.size() &&
               std::isspace(static_cast<unsigned char>(text[i + 1]))) {
          ++i;
        }
        segmentStart = i + 1;
      }
    }
    result.value.push_back(text.substr(segmentStart));
    return result;
  }
  return std::nullopt;
}

bool isWebOverlayKey(RawPropsPropNameHash hash) {
  switch (hash) {
    case CONSTEXPR_RAW_PROPS_KEY_HASH("id"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-label"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-labelledby"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-live"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-modal"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-hidden"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-busy"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-checked"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-disabled"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-expanded"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-selected"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-valuemin"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-valuemax"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-valuenow"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-valuetext"):
      return true;
    default:
      return false;
  }
}

} // namespace

void AccessibilityProps::AriaOverlay::applyProp(
    const PropsParserContext& context,
    RawPropsPropNameHash hash,
    const RawValue& value) {
  static const auto defaults = AccessibilityProps{};
  switch (hash) {
    case CONSTEXPR_RAW_PROPS_KEY_HASH("accessibilityLabel"):
      fromRawValue(context, value, nativeLabel, defaults.accessibilityLabel);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("accessibilityLabelledBy"):
      fromRawValue(
          context, value, nativeLabelledBy, defaults.accessibilityLabelledBy);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("accessibilityLiveRegion"):
      fromRawValue(
          context, value, nativeLiveRegion, defaults.accessibilityLiveRegion);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("accessibilityViewIsModal"):
      fromRawValue(
          context, value, nativeViewIsModal, defaults.accessibilityViewIsModal);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("accessibilityElementsHidden"):
      fromRawValue(
          context,
          value,
          nativeElementsHidden,
          defaults.accessibilityElementsHidden);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("importantForAccessibility"):
      fromRawValue(
          context,
          value,
          nativeImportantForAccessibility,
          defaults.importantForAccessibility);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("accessibilityState"):
      fromRawValue(context, value, nativeState, defaults.accessibilityState);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("accessibilityValue"):
      fromRawValue(context, value, nativeValue, defaults.accessibilityValue);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("nativeID"): {
      std::string parsed;
      fromRawValue(context, value, parsed, std::string{});
      nativeId = std::move(parsed);
      return;
    }
    case CONSTEXPR_RAW_PROPS_KEY_HASH("id"):
      id = parseAriaString(value);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-label"):
      ariaLabel = parseAriaString(value);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-labelledby"):
      ariaLabelledBy = parseAriaLabelledBy(value);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-live"):
      ariaLive = parseAriaLive(value);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-modal"):
      ariaModal = parseAriaBoolean(value);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-hidden"):
      ariaHidden = parseAriaBoolean(value);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-busy"):
      ariaBusy = parseAriaBoolean(value);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-checked"):
      ariaChecked = parseAriaChecked(value);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-disabled"):
      ariaDisabled = parseAriaBoolean(value);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-expanded"):
      ariaExpanded = parseAriaBoolean(value);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-selected"):
      ariaSelected = parseAriaBoolean(value);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-valuemin"):
      ariaValueMin = parseAriaInteger(value);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-valuemax"):
      ariaValueMax = parseAriaInteger(value);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-valuenow"):
      ariaValueNow = parseAriaInteger(value);
      return;
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-valuetext"):
      ariaValueText = parseAriaString(value);
      return;
    default:
      return;
  }
}

// Derive accessibilityTraits from the resolved role and accessibilityState
// members. This makes accessibilityTraits the single source of truth.
// See: github.com/facebook/react-native/issues/57515
static AccessibilityTraits deriveAccessibilityTraits(
    std::optional<Role> role,
    const std::string& accessibilityRole,
    const std::optional<AccessibilityState>& accessibilityState) {
  AccessibilityTraits traits = AccessibilityTraits::None;
  if (role.value_or(Role::None) != Role::None) {
    fromString(toString(*role), traits);
  } else if (!accessibilityRole.empty()) {
    fromString(accessibilityRole, traits);
  }

  const auto state = accessibilityState.value_or(AccessibilityState{});
  // `selected` is optional: an unset value means the component is not
  // selectable at all, which is distinct from an explicit `false`. Neither
  // contributes the Selected trait, so both coalesce to `false` here.
  if (state.selected.value_or(false)) {
    traits = traits | AccessibilityTraits::Selected;
  }
  if (state.disabled) {
    traits = traits | AccessibilityTraits::NotEnabled;
  }

  return traits;
}

AccessibilityProps::AriaOverlay AccessibilityProps::makeMutableOverlay(
    const std::string* nativeId) const {
  if (ariaOverlay_ != nullptr) {
    auto overlay = *ariaOverlay_;
    if (nativeId != nullptr && !overlay.nativeId.has_value()) {
      overlay.nativeId = *nativeId;
    }
    return overlay;
  }
  AriaOverlay overlay;
  overlay.nativeLabel = accessibilityLabel;
  overlay.nativeLabelledBy = accessibilityLabelledBy;
  overlay.nativeLiveRegion = accessibilityLiveRegion;
  overlay.nativeViewIsModal = accessibilityViewIsModal;
  overlay.nativeElementsHidden = accessibilityElementsHidden;
  overlay.nativeImportantForAccessibility = importantForAccessibility;
  overlay.nativeState = accessibilityState;
  overlay.nativeValue = accessibilityValue;
  if (nativeId != nullptr) {
    overlay.nativeId = *nativeId;
  }
  return overlay;
}

void AccessibilityProps::resolveAndCommitOverlay(
    AriaOverlay&& overlay,
    std::string* nativeId) {
  accessibilityLabel = overlay.ariaLabel.value_or(overlay.nativeLabel);
  accessibilityLabelledBy =
      overlay.ariaLabelledBy.value_or(overlay.nativeLabelledBy);
  accessibilityLiveRegion = overlay.ariaLive.value_or(overlay.nativeLiveRegion);
  accessibilityViewIsModal =
      overlay.ariaModal.value_or(overlay.nativeViewIsModal);
  accessibilityElementsHidden =
      overlay.ariaHidden.value_or(overlay.nativeElementsHidden);
  importantForAccessibility = overlay.ariaHidden == true
      ? ImportantForAccessibility::NoHideDescendants
      : overlay.nativeImportantForAccessibility;

  if (overlay.nativeState.has_value() || overlay.ariaBusy.has_value() ||
      overlay.ariaChecked.has_value() || overlay.ariaDisabled.has_value() ||
      overlay.ariaExpanded.has_value() || overlay.ariaSelected.has_value()) {
    AccessibilityState state =
        overlay.nativeState.value_or(AccessibilityState{});
    if (overlay.ariaBusy.has_value()) {
      state.busy = *overlay.ariaBusy;
    }
    if (overlay.ariaChecked.has_value()) {
      state.checked = *overlay.ariaChecked;
    }
    if (overlay.ariaDisabled.has_value()) {
      state.disabled = *overlay.ariaDisabled;
    }
    if (overlay.ariaExpanded.has_value()) {
      state.expanded = *overlay.ariaExpanded;
    }
    if (overlay.ariaSelected.has_value()) {
      state.selected = *overlay.ariaSelected;
    }
    accessibilityState = state;
  } else {
    accessibilityState = std::nullopt;
  }

  AccessibilityValue value = overlay.nativeValue;
  if (overlay.ariaValueMin.has_value()) {
    value.min = overlay.ariaValueMin;
  }
  if (overlay.ariaValueMax.has_value()) {
    value.max = overlay.ariaValueMax;
  }
  if (overlay.ariaValueNow.has_value()) {
    value.now = overlay.ariaValueNow;
  }
  if (overlay.ariaValueText.has_value()) {
    value.text = overlay.ariaValueText;
  }
  accessibilityValue = std::move(value);
  accessibilityTraits =
      deriveAccessibilityTraits(role, accessibilityRole, accessibilityState);

  if (nativeId != nullptr) {
    *nativeId = overlay.id.value_or(overlay.nativeId.value_or(*nativeId));
  }

  if (overlay.hasAnyOverride()) {
    ariaOverlay_ = std::make_shared<const AriaOverlay>(std::move(overlay));
  } else {
    ariaOverlay_ = nullptr;
  }
}

void AccessibilityProps::applyWebPropsFromRawProps(
    const PropsParserContext& context,
    const RawProps& rawProps,
    std::string* nativeId) {
  if (ariaOverlay_ == nullptr) {
    bool foundWebProp = false;
    rawProps.forEachItem([&](std::string_view name, const RawValue& /*value*/) {
      if (!foundWebProp && isWebOverlayKey(RAW_PROPS_KEY_HASH(name))) {
        foundWebProp = true;
      }
    });
    if (!foundWebProp) {
      return;
    }
  }

  auto overlay = makeMutableOverlay(nativeId);
  rawProps.forEachItem([&](std::string_view name, const RawValue& value) {
    overlay.applyProp(context, RAW_PROPS_KEY_HASH(name), value);
  });
  resolveAndCommitOverlay(std::move(overlay), nativeId);
}

void AccessibilityProps::updateOverlayProp(
    const PropsParserContext& context,
    RawPropsPropNameHash hash,
    const RawValue& value,
    std::string* nativeId) {
  auto overlay = makeMutableOverlay(nativeId);
  overlay.applyProp(context, hash, value);
  resolveAndCommitOverlay(std::move(overlay), nativeId);
}

bool AccessibilityProps::isAriaHidden() const {
  return ariaOverlay_ != nullptr && ariaOverlay_->ariaHidden == true;
}

bool AccessibilityProps::hasWebPropOverrides() const {
  return ariaOverlay_ != nullptr;
}

AccessibilityProps::AccessibilityProps(
    const PropsParserContext& context,
    const AccessibilityProps& sourceProps,
    const RawProps& rawProps,
    DeferWebPropsTag)
    : accessible(convertRawProp(
          context,
          rawProps,
          "accessible",
          sourceProps.accessible,
          false)),
      accessibilityState(convertRawProp(
          context,
          rawProps,
          "accessibilityState",
          sourceProps.accessibilityState,
          {})),
      accessibilityLabel(convertRawProp(
          context,
          rawProps,
          "accessibilityLabel",
          sourceProps.accessibilityLabel,
          "")),
      accessibilityOrder(convertRawProp(
          context,
          rawProps,
          "experimental_accessibilityOrder",
          sourceProps.accessibilityOrder,
          {})),
      accessibilityLabelledBy(convertRawProp(
          context,
          rawProps,
          "accessibilityLabelledBy",
          sourceProps.accessibilityLabelledBy,
          {})),
      accessibilityLiveRegion(convertRawProp(
          context,
          rawProps,
          "accessibilityLiveRegion",
          sourceProps.accessibilityLiveRegion,
          AccessibilityLiveRegion::None)),
      accessibilityHint(convertRawProp(
          context,
          rawProps,
          "accessibilityHint",
          sourceProps.accessibilityHint,
          "")),
      accessibilityLanguage(convertRawProp(
          context,
          rawProps,
          "accessibilityLanguage",
          sourceProps.accessibilityLanguage,
          "")),
      accessibilityLargeContentTitle(convertRawProp(
          context,
          rawProps,
          "accessibilityLargeContentTitle",
          sourceProps.accessibilityLargeContentTitle,
          "")),
      accessibilityValue(convertRawProp(
          context,
          rawProps,
          "accessibilityValue",
          sourceProps.accessibilityValue,
          {})),
      accessibilityActions(convertRawProp(
          context,
          rawProps,
          "accessibilityActions",
          sourceProps.accessibilityActions,
          {})),
      accessibilityShowsLargeContentViewer(convertRawProp(
          context,
          rawProps,
          "accessibilityShowsLargeContentViewer",
          sourceProps.accessibilityShowsLargeContentViewer,
          false)),
      accessibilityViewIsModal(convertRawProp(
          context,
          rawProps,
          "accessibilityViewIsModal",
          sourceProps.accessibilityViewIsModal,
          false)),
      accessibilityElementsHidden(convertRawProp(
          context,
          rawProps,
          "accessibilityElementsHidden",
          sourceProps.accessibilityElementsHidden,
          false)),
      accessibilityIgnoresInvertColors(convertRawProp(
          context,
          rawProps,
          "accessibilityIgnoresInvertColors",
          sourceProps.accessibilityIgnoresInvertColors,
          false)),
      accessibilityRespondsToUserInteraction(convertRawProp(
          context,
          rawProps,
          "accessibilityRespondsToUserInteraction",
          sourceProps.accessibilityRespondsToUserInteraction,
          true)),
      onAccessibilityTap(convertRawProp(
          context,
          rawProps,
          "onAccessibilityTap",
          sourceProps.onAccessibilityTap,
          {})),
      onAccessibilityMagicTap(convertRawProp(
          context,
          rawProps,
          "onAccessibilityMagicTap",
          sourceProps.onAccessibilityMagicTap,
          {})),
      onAccessibilityEscape(convertRawProp(
          context,
          rawProps,
          "onAccessibilityEscape",
          sourceProps.onAccessibilityEscape,
          {})),
      onAccessibilityAction(convertRawProp(
          context,
          rawProps,
          "onAccessibilityAction",
          sourceProps.onAccessibilityAction,
          {})),
      importantForAccessibility(convertRawProp(
          context,
          rawProps,
          "importantForAccessibility",
          sourceProps.importantForAccessibility,
          ImportantForAccessibility::Auto)),
      testId(
          convertRawProp(context, rawProps, "testID", sourceProps.testId, "")),
      ariaOverlay_(sourceProps.ariaOverlay_) {
  // It is a (severe!) perf deoptimization to request props out-of-order.
  // Thus, since we need to request the same prop twice here
  // (accessibilityRole) we "must" do them subsequently here to prevent
  // a regression. It is reasonable to ask if the `at` function can be improved
  // somehow, sometime in the future.
  auto* accessibilityRoleValue = rawProps.at("accessibilityRole");
  auto* roleValue = rawProps.at("role");

  if (accessibilityRoleValue == nullptr) {
    accessibilityRole = sourceProps.accessibilityRole;
  } else if (accessibilityRoleValue->hasValue()) {
    fromRawValue(context, *accessibilityRoleValue, accessibilityRole);
  }

  if (roleValue == nullptr) {
    role = sourceProps.role;
  } else if (roleValue->hasValue()) {
    fromRawValue(context, *roleValue, role);
  }

  accessibilityTraits =
      deriveAccessibilityTraits(role, accessibilityRole, accessibilityState);
}

AccessibilityProps::AccessibilityProps(
    const PropsParserContext& context,
    const AccessibilityProps& sourceProps,
    const RawProps& rawProps)
    : AccessibilityProps(context, sourceProps, rawProps, DeferWebPropsTag{}) {
  if (rawProps.hasUnparsedKeys() || sourceProps.ariaOverlay_ != nullptr) {
    applyWebPropsFromRawProps(context, rawProps, nullptr);
  }
}

void AccessibilityProps::setProp(
    const PropsParserContext& context,
    RawPropsPropNameHash hash,
    const char* /*propName*/,
    const RawValue& value) {
  static auto defaults = AccessibilityProps{};

  switch (hash) {
    RAW_SET_PROP_SWITCH_CASE_BASIC(accessible);
    case CONSTEXPR_RAW_PROPS_KEY_HASH("accessibilityState"): {
      fromRawValue(
          context, value, accessibilityState, defaults.accessibilityState);
      if (ariaOverlay_ != nullptr) {
        updateOverlayProp(context, hash, value, nullptr);
      } else {
        accessibilityTraits = deriveAccessibilityTraits(
            role, accessibilityRole, accessibilityState);
      }
      return;
    }
    case CONSTEXPR_RAW_PROPS_KEY_HASH("accessibilityLabel"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("accessibilityLabelledBy"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("accessibilityLiveRegion"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("accessibilityValue"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("accessibilityViewIsModal"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("accessibilityElementsHidden"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("importantForAccessibility"): {
      if (ariaOverlay_ != nullptr) {
        updateOverlayProp(context, hash, value, nullptr);
        return;
      }
      switch (hash) {
        RAW_SET_PROP_SWITCH_CASE_BASIC(accessibilityLabel);
        RAW_SET_PROP_SWITCH_CASE_BASIC(accessibilityLabelledBy);
        RAW_SET_PROP_SWITCH_CASE_BASIC(accessibilityLiveRegion);
        RAW_SET_PROP_SWITCH_CASE_BASIC(accessibilityValue);
        RAW_SET_PROP_SWITCH_CASE_BASIC(accessibilityViewIsModal);
        RAW_SET_PROP_SWITCH_CASE_BASIC(accessibilityElementsHidden);
        RAW_SET_PROP_SWITCH_CASE_BASIC(importantForAccessibility);
      }
      return;
    }
      RAW_SET_PROP_SWITCH_CASE(
          accessibilityOrder, "experimental_accessibilityOrder");
      RAW_SET_PROP_SWITCH_CASE_BASIC(accessibilityHint);
      RAW_SET_PROP_SWITCH_CASE_BASIC(accessibilityLanguage);
      RAW_SET_PROP_SWITCH_CASE_BASIC(accessibilityShowsLargeContentViewer);
      RAW_SET_PROP_SWITCH_CASE_BASIC(accessibilityLargeContentTitle);
      RAW_SET_PROP_SWITCH_CASE_BASIC(accessibilityActions);
      RAW_SET_PROP_SWITCH_CASE_BASIC(accessibilityIgnoresInvertColors);
      RAW_SET_PROP_SWITCH_CASE_BASIC(accessibilityRespondsToUserInteraction);
      RAW_SET_PROP_SWITCH_CASE_BASIC(onAccessibilityTap);
      RAW_SET_PROP_SWITCH_CASE_BASIC(onAccessibilityMagicTap);
      RAW_SET_PROP_SWITCH_CASE_BASIC(onAccessibilityEscape);
      RAW_SET_PROP_SWITCH_CASE_BASIC(onAccessibilityAction);
    case CONSTEXPR_RAW_PROPS_KEY_HASH("role"): {
      fromRawValue(context, value, role, defaults.role);
      accessibilityTraits = deriveAccessibilityTraits(
          role, accessibilityRole, accessibilityState);
      return;
    }
      RAW_SET_PROP_SWITCH_CASE(testId, "testID");
    case CONSTEXPR_RAW_PROPS_KEY_HASH("accessibilityRole"): {
      std::string roleString;
      if (value.hasValue()) {
        fromRawValue(context, value, roleString);
      }
      accessibilityRole = roleString;
      accessibilityTraits = deriveAccessibilityTraits(
          role, accessibilityRole, accessibilityState);
      return;
    }
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-label"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-labelledby"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-live"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-modal"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-hidden"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-busy"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-checked"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-disabled"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-expanded"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-selected"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-valuemin"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-valuemax"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-valuenow"):
    case CONSTEXPR_RAW_PROPS_KEY_HASH("aria-valuetext"):
      updateOverlayProp(context, hash, value, nullptr);
      return;
  }
}

#pragma mark - DebugStringConvertible

#if RN_DEBUG_STRING_CONVERTIBLE

SharedDebugStringConvertibleList AccessibilityProps::getDebugProps() const {
  const auto& defaultProps = AccessibilityProps();
  return SharedDebugStringConvertibleList{
      debugStringConvertibleItem(
          "accessibilityRole",
          accessibilityRole,
          defaultProps.accessibilityRole),
      debugStringConvertibleItem(
          "accessible", accessible, defaultProps.accessible),
      debugStringConvertibleItem(
          "accessibilityActions",
          accessibilityActions,
          defaultProps.accessibilityActions),
      debugStringConvertibleItem(
          "accessibilityState",
          accessibilityState,
          defaultProps.accessibilityState),
      debugStringConvertibleItem(
          "accessibilityElementsHidden",
          accessibilityElementsHidden,
          defaultProps.accessibilityElementsHidden),
      debugStringConvertibleItem(
          "accessibilityHint",
          accessibilityHint,
          defaultProps.accessibilityHint),
      debugStringConvertibleItem(
          "accessibilityLabel",
          accessibilityLabel,
          defaultProps.accessibilityLabel),
      debugStringConvertibleItem(
          "accessibilityLiveRegion",
          accessibilityLiveRegion,
          defaultProps.accessibilityLiveRegion),
      debugStringConvertibleItem(
          "importantForAccessibility",
          importantForAccessibility,
          defaultProps.importantForAccessibility),
      debugStringConvertibleItem("testID", testId, defaultProps.testId),
  };
}
#endif // RN_DEBUG_STRING_CONVERTIBLE

} // namespace facebook::react
