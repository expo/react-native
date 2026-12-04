/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <react/renderer/mounting/MountingCoordinator.h>
#include <react/renderer/mounting/ShadowTree.h>
#include <react/renderer/mounting/ShadowTreeDelegate.h>
#include <react/renderer/mounting/ShadowTreeRegistry.h>
#include <react/utils/ContextContainer.h>

namespace facebook::react {

namespace {

class NoOpShadowTreeDelegate : public ShadowTreeDelegate {
 public:
  RootShadowNode::Unshared shadowTreeWillCommit(
      const ShadowTree& /*shadowTree*/,
      const RootShadowNode::Shared& /*oldRootShadowNode*/,
      const RootShadowNode::Unshared& newRootShadowNode,
      const ShadowTree::CommitOptions& /*commitOptions*/) const override {
    return newRootShadowNode;
  }

  void shadowTreeDidFinishTransaction(
      std::shared_ptr<const MountingCoordinator> /*mountingCoordinator*/,
      bool /*mountSynchronously*/) const override {}

  void shadowTreeDidFinishReactCommit(
      const ShadowTree& /*shadowTree*/) const override {}
};

using Events = std::vector<std::string>;

} // namespace

class ShadowTreeRegistryTest : public ::testing::Test {
 protected:
  ShadowTreeRegistryTest() {
    registry_.add(makeShadowTree(1));
    registry_.add(makeShadowTree(2));
    otherRegistry_.add(makeShadowTree(3));
  }

  ~ShadowTreeRegistryTest() override {
    registry_.remove(1);
    registry_.remove(2);
    otherRegistry_.remove(3);
  }

  std::unique_ptr<ShadowTree> makeShadowTree(SurfaceId surfaceId) {
    return std::make_unique<ShadowTree>(
        surfaceId,
        LayoutConstraints{},
        LayoutContext{},
        delegate_,
        contextContainer_);
  }

  NoOpShadowTreeDelegate delegate_;
  ContextContainer contextContainer_;
  ShadowTreeRegistry registry_;
  // Nests visits without taking one registry's lock twice on a thread, which
  // `std::shared_mutex` does not allow
  ShadowTreeRegistry otherRegistry_;
};

TEST_F(ShadowTreeRegistryTest, runsWorkAtOnceOutsideAVisit) {
  Events events;
  ShadowTreeRegistry::afterVisit([&]() { events.emplace_back("work"); });
  events.emplace_back("returned");
  EXPECT_EQ(events, (Events{"work", "returned"}));
}

TEST_F(ShadowTreeRegistryTest, runsWorkAfterTheVisitReleasesItsLock) {
  Events events;
  registry_.visit(1, [&](const ShadowTree& /*shadowTree*/) {
    // Removing a tree takes the registry's lock exclusively, which would
    // deadlock under the visit's shared lock
    ShadowTreeRegistry::afterVisit([&]() {
      auto shadowTree = registry_.remove(2);
      events.emplace_back(shadowTree != nullptr ? "removed" : "missing");
      registry_.add(std::move(shadowTree));
    });
    events.emplace_back("visited");
  });
  EXPECT_EQ(events, (Events{"visited", "removed"}));
}

TEST_F(ShadowTreeRegistryTest, runsWorkOnceTheOutermostVisitEnds) {
  Events events;
  registry_.visit(1, [&](const ShadowTree& /*shadowTree*/) {
    otherRegistry_.enumerate(
        [&](const ShadowTree& /*shadowTree*/, bool& stop) {
          ShadowTreeRegistry::afterVisit(
              [&]() { events.emplace_back("work"); });
          stop = true;
        });
    events.emplace_back("inner visit returned");
  });
  EXPECT_EQ(events, (Events{"inner visit returned", "work"}));
}

TEST_F(ShadowTreeRegistryTest, runsWorkQueuedByWorkAfterTheWorkAlreadyQueued) {
  Events events;
  registry_.visit(1, [&](const ShadowTree& /*shadowTree*/) {
    ShadowTreeRegistry::afterVisit([&]() {
      events.emplace_back("first begins");
      registry_.visit(2, [&](const ShadowTree& /*shadowTree*/) {
        ShadowTreeRegistry::afterVisit(
            [&]() { events.emplace_back("third"); });
      });
      events.emplace_back("first ends");
    });
    ShadowTreeRegistry::afterVisit([&]() { events.emplace_back("second"); });
  });
  EXPECT_EQ(
      events, (Events{"first begins", "first ends", "second", "third"}));
}

TEST_F(ShadowTreeRegistryTest, runsTheRestOfTheWorkWhenWorkThrows) {
  Events events;
  EXPECT_THROW(
      registry_.visit(
          1,
          [&](const ShadowTree& /*shadowTree*/) {
            ShadowTreeRegistry::afterVisit([&]() {
              events.emplace_back("first");
              throw std::runtime_error("first");
            });
            ShadowTreeRegistry::afterVisit([&]() {
              events.emplace_back("second");
              throw std::logic_error("second");
            });
            ShadowTreeRegistry::afterVisit(
                [&]() { events.emplace_back("third"); });
          }),
      std::runtime_error);
  EXPECT_EQ(events, (Events{"first", "second", "third"}));

  registry_.visit(1, [&](const ShadowTree& /*shadowTree*/) {
    ShadowTreeRegistry::afterVisit([&]() { events.emplace_back("next"); });
  });
  EXPECT_EQ(events, (Events{"first", "second", "third", "next"}));
}

TEST_F(ShadowTreeRegistryTest, runsTheWorkWhenTheVisitThrows) {
  Events events;
  EXPECT_THROW(
      registry_.visit(
          1,
          [&](const ShadowTree& /*shadowTree*/) {
            ShadowTreeRegistry::afterVisit([&]() {
              events.emplace_back("work");
              throw std::logic_error("work");
            });
            throw std::runtime_error("visit");
          }),
      std::runtime_error);
  EXPECT_EQ(events, (Events{"work"}));
}

} // namespace facebook::react
