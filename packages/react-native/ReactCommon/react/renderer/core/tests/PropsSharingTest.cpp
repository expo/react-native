/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <atomic>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <folly/dynamic.h>
#include <gtest/gtest.h>

#include <react/featureflags/ReactNativeFeatureFlags.h>
#include <react/featureflags/ReactNativeFeatureFlagsDefaults.h>
#include <react/renderer/components/view/ViewComponentDescriptor.h>
#include <react/renderer/components/view/ViewProps.h>
#include <react/renderer/core/ComponentDescriptor.h>
#include <react/renderer/core/LayoutConstraints.h>
#include <react/renderer/core/LayoutContext.h>
#include <react/renderer/core/PropsParserContext.h>
#include <react/renderer/core/RawProps.h>

namespace facebook::react {

namespace {

class PropsSharingFeatureFlagsProvider
    : public ReactNativeFeatureFlagsDefaults {
 public:
  PropsSharingFeatureFlagsProvider(bool iteratorSetter, bool shareProps)
      : iteratorSetter_(iteratorSetter), shareProps_(shareProps) {}

  bool enableCppPropsIteratorSetter() override {
    return iteratorSetter_;
  }

  bool enableSharedIdenticalProps() override {
    return shareProps_;
  }

 private:
  bool iteratorSetter_;
  bool shareProps_;
};

class PropsSharingTest : public ::testing::Test {
 protected:
  void SetUp() override {
    ReactNativeFeatureFlags::dangerouslyReset();
  }

  void TearDown() override {
    ReactNativeFeatureFlags::dangerouslyReset();
  }

  void configureFlags(bool iteratorSetter, bool shareProps) {
    ReactNativeFeatureFlags::dangerouslyReset();
    ReactNativeFeatureFlags::override(
        std::make_unique<PropsSharingFeatureFlagsProvider>(
            iteratorSetter, shareProps));
  }

  static ViewComponentDescriptor makeDescriptor() {
    auto contextContainer = std::make_shared<ContextContainer>();
    ComponentDescriptorParameters params{
        .eventDispatcher = EventDispatcher::Shared{},
        .contextContainer = contextContainer,
        .flavor = nullptr};
    return ViewComponentDescriptor{params};
  }
};

} // namespace

TEST_F(
    PropsSharingTest,
    SharesIdenticalPrimitivePayloadsOnPushAndClassicPaths) {
  for (bool iteratorSetter : {true, false}) {
    configureFlags(iteratorSetter, true);
    auto descriptor = makeDescriptor();
    ContextContainer contextContainer{};
    PropsParserContext context{1, contextContainer};

    folly::dynamic raw = folly::dynamic::object("opacity", 0.5)("width", 120)(
        "flexDirection", "row")("collapsable", false)("nativeID", nullptr);

    auto first = descriptor.cloneProps(context, nullptr, RawProps(raw));
    auto second = descriptor.cloneProps(context, nullptr, RawProps(raw));

    EXPECT_EQ(first.get(), second.get());

    const auto& viewProps = static_cast<const ViewProps&>(*first);
    EXPECT_FLOAT_EQ(viewProps.opacity, 0.5f);
    EXPECT_FALSE(viewProps.collapsable);
    EXPECT_EQ(viewProps.yogaStyle.flexDirection(), yoga::FlexDirection::Row);
  }
}

TEST_F(PropsSharingTest, RTLLayoutKeepsTheOtherViewsPhysicalBorder) {
  configureFlags(true, true);
  auto descriptor = makeDescriptor();
  const PropsParserContext context{1, *descriptor.getContextContainer()};
  auto makeView = [&](Tag tag) {
    auto family = descriptor.createFamily({tag, 1, nullptr});
    folly::dynamic raw = folly::dynamic::object("borderTopLeftRadius", 8);
    auto props = descriptor.cloneProps(context, nullptr, RawProps(raw));
    return std::static_pointer_cast<ViewShadowNode>(
        descriptor.createShadowNode({.props = props}, family));
  };
  auto first = makeView(2);
  auto second = makeView(3);
  ASSERT_EQ(first->getProps(), second->getProps());

  first->layoutTree(
      {.swapLeftAndRightInRTL = true},
      {.maximumSize = {100, 100},
       .layoutDirection = LayoutDirection::RightToLeft});

  EXPECT_NE(first->getProps(), second->getProps());
  EXPECT_TRUE(first->getConcreteProps().borderRadii.topStart.has_value());
  EXPECT_TRUE(second->getConcreteProps().borderRadii.topLeft.has_value());
  EXPECT_FALSE(second->getConcreteProps().borderRadii.topStart.has_value());
}

TEST_F(PropsSharingTest, DoesNotShareWhenFlagIsDisabled) {
  configureFlags(true, false);
  auto descriptor = makeDescriptor();
  ContextContainer contextContainer{};
  PropsParserContext context{1, contextContainer};

  folly::dynamic raw = folly::dynamic::object("opacity", 0.5)("width", 100);
  auto first = descriptor.cloneProps(context, nullptr, RawProps(raw));
  auto second = descriptor.cloneProps(context, nullptr, RawProps(raw));

  EXPECT_NE(first.get(), second.get());
}

TEST_F(PropsSharingTest, LayeredInputsKeepTheirOwnShadowedValues) {
  for (bool iteratorSetter : {true, false}) {
    configureFlags(iteratorSetter, true);
    auto descriptor = makeDescriptor();
    PropsParserContext context{1, *descriptor.getContextContainer()};

    auto clone = [&](const std::shared_ptr<folly::dynamic>& shadowed) {
      RawProps rawProps(folly::dynamic::object("opacity", 0.25));
      rawProps.style(folly::dynamic::object("opacity", 0.75), true, shadowed);
      return descriptor.cloneProps(context, nullptr, std::move(rawProps));
    };
    auto firstShadowed = std::make_shared<folly::dynamic>();
    auto secondShadowed = std::make_shared<folly::dynamic>();
    auto first = clone(firstShadowed);
    auto second = clone(secondShadowed);

    EXPECT_NE(first.get(), second.get());
    EXPECT_FLOAT_EQ(static_cast<const ViewProps&>(*first).opacity, 0.75f);
    ASSERT_TRUE(firstShadowed->isObject());
    ASSERT_TRUE(secondShadowed->isObject());
    EXPECT_EQ(firstShadowed->at("opacity").getDouble(), 0.25);
    EXPECT_EQ(secondShadowed->at("opacity").getDouble(), 0.25);
  }
}

TEST_F(PropsSharingTest, DistinguishesSurfaceIdValuesTypesAndClones) {
  configureFlags(true, true);
  auto descriptor = makeDescriptor();
  ContextContainer contextContainer{};
  PropsParserContext surface1{1, contextContainer};
  PropsParserContext surface2{2, contextContainer};

  folly::dynamic rawA =
      folly::dynamic::object("padding", 10)("paddingLeft", 20);
  folly::dynamic rawC =
      folly::dynamic::object("padding", 10)("paddingLeft", 25);
  folly::dynamic rawBool = folly::dynamic::object("arbitraryProp", true);
  folly::dynamic rawNum = folly::dynamic::object("arbitraryProp", 1);
  folly::dynamic rawStr = folly::dynamic::object("arbitraryProp", "1");
  folly::dynamic rawNull = folly::dynamic::object("arbitraryProp", nullptr);

  auto pSurface1 = descriptor.cloneProps(surface1, nullptr, RawProps(rawA));
  auto pSurface2 = descriptor.cloneProps(surface2, nullptr, RawProps(rawA));
  EXPECT_NE(pSurface1.get(), pSurface2.get());

  auto pDifferentVal = descriptor.cloneProps(surface1, nullptr, RawProps(rawC));
  EXPECT_NE(pSurface1.get(), pDifferentVal.get());

  auto pBool = descriptor.cloneProps(surface1, nullptr, RawProps(rawBool));
  auto pNum = descriptor.cloneProps(surface1, nullptr, RawProps(rawNum));
  auto pStr = descriptor.cloneProps(surface1, nullptr, RawProps(rawStr));
  auto pNull = descriptor.cloneProps(surface1, nullptr, RawProps(rawNull));
  EXPECT_NE(pBool.get(), pNum.get());
  EXPECT_NE(pBool.get(), pStr.get());
  EXPECT_NE(pBool.get(), pNull.get());
  EXPECT_NE(pNum.get(), pStr.get());
  EXPECT_NE(pNum.get(), pNull.get());
  EXPECT_NE(pStr.get(), pNull.get());

  auto firstLarge = descriptor.cloneProps(
      surface1,
      nullptr,
      RawProps(
          folly::dynamic::object("arbitraryProp", int64_t{9007199254740992})));
  auto nextLarge = descriptor.cloneProps(
      surface1,
      nullptr,
      RawProps(
          folly::dynamic::object("arbitraryProp", int64_t{9007199254740993})));
  EXPECT_NE(firstLarge.get(), nextLarge.get());

  // Cloning with a non-null sourceProps always produces a fresh object.
  auto pCloned = descriptor.cloneProps(surface1, pSurface1, RawProps(rawA));
  EXPECT_NE(pSurface1.get(), pCloned.get());
}

TEST_F(PropsSharingTest, BailsOutOnObjectsArraysNaNAndOversizedPayloads) {
  configureFlags(true, true);
  auto descriptor = makeDescriptor();
  ContextContainer contextContainer{};
  PropsParserContext context{1, contextContainer};

  folly::dynamic withObject = folly::dynamic::object("opacity", 0.8)(
      "hitSlop", folly::dynamic::object("top", 4)("bottom", 4));
  auto obj1 = descriptor.cloneProps(context, nullptr, RawProps(withObject));
  auto obj2 = descriptor.cloneProps(context, nullptr, RawProps(withObject));
  EXPECT_NE(obj1.get(), obj2.get());
  EXPECT_FLOAT_EQ(static_cast<const ViewProps&>(*obj1).opacity, 0.8f);
  EXPECT_FLOAT_EQ(static_cast<const ViewProps&>(*obj1).hitSlop.top, 4.0f);

  folly::dynamic withArray = folly::dynamic::object("opacity", 0.7)(
      "accessibilityActions",
      folly::dynamic::array(folly::dynamic::object("name", "tap")));
  auto arr1 = descriptor.cloneProps(context, nullptr, RawProps(withArray));
  auto arr2 = descriptor.cloneProps(context, nullptr, RawProps(withArray));
  EXPECT_NE(arr1.get(), arr2.get());
  EXPECT_FLOAT_EQ(static_cast<const ViewProps&>(*arr1).opacity, 0.7f);

  folly::dynamic withNaN = folly::dynamic::object(
      "opacity", std::numeric_limits<double>::quiet_NaN());
  auto nan1 = descriptor.cloneProps(context, nullptr, RawProps(withNaN));
  auto nan2 = descriptor.cloneProps(context, nullptr, RawProps(withNaN));
  EXPECT_NE(nan1.get(), nan2.get());

  folly::dynamic oversized = folly::dynamic::object(
      "nativeID", std::string(1500, 'x'))("opacity", 0.4);
  auto big1 = descriptor.cloneProps(context, nullptr, RawProps(oversized));
  auto big2 = descriptor.cloneProps(context, nullptr, RawProps(oversized));
  EXPECT_NE(big1.get(), big2.get());
  EXPECT_FLOAT_EQ(static_cast<const ViewProps&>(*big1).opacity, 0.4f);
  EXPECT_EQ(static_cast<const ViewProps&>(*big1).nativeId.size(), 1500u);
}

TEST_F(PropsSharingTest, ReleasesExpiredEntriesAndBoundsCacheSize) {
  configureFlags(true, true);
  auto descriptor = makeDescriptor();
  ContextContainer contextContainer{};
  PropsParserContext context{1, contextContainer};

  std::weak_ptr<const Props> weakRef;
  {
    folly::dynamic raw = folly::dynamic::object("opacity", 0.25);
    auto props = descriptor.cloneProps(context, nullptr, RawProps(raw));
    weakRef = props;
    EXPECT_FALSE(weakRef.expired());
  }
  EXPECT_TRUE(weakRef.expired());

  // Exceed the 4096-entry cache bound with expired entries, then with live
  // entries, and verify sharing still works afterwards.
  for (int i = 0; i < 4200; ++i) {
    folly::dynamic raw = folly::dynamic::object("width", i);
    auto p = descriptor.cloneProps(context, nullptr, RawProps(raw));
    EXPECT_NE(p, nullptr);
  }

  std::vector<Props::Shared> live;
  live.reserve(4200);
  for (int i = 0; i < 4200; ++i) {
    folly::dynamic raw = folly::dynamic::object("height", i);
    live.push_back(descriptor.cloneProps(context, nullptr, RawProps(raw)));
  }

  folly::dynamic repeated = folly::dynamic::object("opacity", 0.6)("width", 42);
  auto r1 = descriptor.cloneProps(context, nullptr, RawProps(repeated));
  auto r2 = descriptor.cloneProps(context, nullptr, RawProps(repeated));
  EXPECT_EQ(r1.get(), r2.get());
}

TEST_F(PropsSharingTest, ConcurrentClonePropsIsThreadSafe) {
  configureFlags(true, true);
  auto descriptor = makeDescriptor();
  ContextContainer contextContainer{};
  PropsParserContext context{1, contextContainer};

  constexpr int kThreads = 8;
  constexpr int kIterations = 200;
  std::vector<std::thread> threads;
  std::atomic<bool> failed{false};

  threads.reserve(kThreads);
  for (int t = 0; t < kThreads; ++t) {
    threads.emplace_back([&, t]() {
      std::vector<Props::Shared> retained;
      retained.reserve(16);
      for (int i = 0; i < kIterations; ++i) {
        int bucket = i % 16;
        folly::dynamic raw = folly::dynamic::object("width", bucket * 10)(
            "opacity", 0.1 * (bucket % 10))(
            "nativeID",
            i % 5 == 0 ? "unique-" + std::to_string(t) + "-" + std::to_string(i)
                       : "shared-" + std::to_string(bucket));
        auto p = descriptor.cloneProps(context, nullptr, RawProps(raw));
        if (!p ||
            std::abs(
                static_cast<const ViewProps&>(*p).opacity -
                static_cast<float>(0.1 * (bucket % 10))) > 1e-4f) {
          failed.store(true, std::memory_order_relaxed);
        }
        if (retained.size() < 16) {
          retained.push_back(std::move(p));
        } else {
          retained[bucket] = std::move(p);
        }
      }
    });
  }

  for (auto& thread : threads) {
    thread.join();
  }
  EXPECT_FALSE(failed.load());
}

TEST_F(PropsSharingTest, SharesIdenticalAriaPropsAndKeepsClonesIndependent) {
  for (bool iteratorSetter : {true, false}) {
    configureFlags(iteratorSetter, true);
    auto descriptor = makeDescriptor();
    ContextContainer contextContainer{};
    PropsParserContext context{1, contextContainer};

    folly::dynamic rawA = folly::dynamic::object("accessibilityLabel", "Base")(
        "aria-label", "Save")("aria-disabled", true)("aria-valuenow", 40)(
        "id", "save-btn");
    folly::dynamic rawB = folly::dynamic::object("accessibilityLabel", "Base")(
        "aria-label", "Cancel")("aria-disabled", true)("aria-valuenow", 40)(
        "id", "save-btn");
    folly::dynamic rawC = folly::dynamic::object("accessibilityLabel", "Base")(
        "aria-label", "Save")("aria-disabled", false)("aria-valuenow", 40)(
        "id", "save-btn");

    auto shared1 = descriptor.cloneProps(context, nullptr, RawProps(rawA));
    auto shared2 = descriptor.cloneProps(context, nullptr, RawProps(rawA));
    auto diffLabel = descriptor.cloneProps(context, nullptr, RawProps(rawB));
    auto diffState = descriptor.cloneProps(context, nullptr, RawProps(rawC));

    EXPECT_EQ(shared1.get(), shared2.get());
    EXPECT_NE(shared1.get(), diffLabel.get());
    EXPECT_NE(shared1.get(), diffState.get());

    const auto& sharedView = static_cast<const ViewProps&>(*shared1);
    EXPECT_EQ(sharedView.accessibilityLabel, "Save");
    ASSERT_TRUE(sharedView.accessibilityState.has_value());
    EXPECT_TRUE(sharedView.accessibilityState->disabled);
    EXPECT_EQ(sharedView.accessibilityValue.now, 40);
    EXPECT_EQ(sharedView.nativeId, "save-btn");

    EXPECT_EQ(
        static_cast<const ViewProps&>(*diffLabel).accessibilityLabel, "Cancel");
    ASSERT_TRUE(
        static_cast<const ViewProps&>(*diffState)
            .accessibilityState.has_value());
    EXPECT_FALSE(
        static_cast<const ViewProps&>(*diffState).accessibilityState->disabled);

    // Updating one consumer of the shared Props must not mutate the shared
    // overlay or affect the other consumer.
    folly::dynamic removeOverride =
        folly::dynamic::object("aria-label", nullptr)("aria-disabled", false);
    auto updated =
        descriptor.cloneProps(context, shared1, RawProps(removeOverride));
    EXPECT_NE(updated.get(), shared1.get());
    const auto& updatedView = static_cast<const ViewProps&>(*updated);
    EXPECT_EQ(updatedView.accessibilityLabel, "Base");
    ASSERT_TRUE(updatedView.accessibilityState.has_value());
    EXPECT_FALSE(updatedView.accessibilityState->disabled);
    EXPECT_EQ(updatedView.nativeId, "save-btn");

    EXPECT_EQ(sharedView.accessibilityLabel, "Save");
    EXPECT_TRUE(sharedView.accessibilityState->disabled);
  }
}

} // namespace facebook::react
