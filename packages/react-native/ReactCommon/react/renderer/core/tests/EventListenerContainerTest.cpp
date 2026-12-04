/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include <gtest/gtest.h>
#include <react/renderer/core/EventListener.h>

#include <memory>
#include <string>
#include <vector>

namespace facebook::react {

namespace {

RawEvent eventOfType(std::string type) {
  return RawEvent(std::move(type), nullptr, nullptr, {});
}

} // namespace

// A listener runs without the container's lock: it can dispatch an event of
// its own, as a commit it starts dispatches layout events, and add or remove
// listeners. Listeners added during a dispatch hear the next event.
TEST(EventListenerContainerTest, ListenersCanDispatchAndChangeListeners) {
  EventListenerContainer container;
  std::vector<std::string> heard;
  auto late = std::make_shared<const EventListener>([&](const RawEvent& event) {
    heard.push_back("late:" + event.type);
    return false;
  });
  std::shared_ptr<const EventListener> first;
  first = std::make_shared<const EventListener>([&](const RawEvent& event) {
    heard.push_back("first:" + event.type);
    if (event.type == "topFocus") {
      container.willDispatchEvent(eventOfType("topLayout"));
      container.addListener(late);
      container.removeListener(first);
    }
    return false;
  });
  container.addListener(first);

  EXPECT_FALSE(container.willDispatchEvent(eventOfType("topFocus")));
  EXPECT_FALSE(container.willDispatchEvent(eventOfType("topBlur")));
  EXPECT_EQ(
      heard,
      (std::vector<std::string>{
          "first:topFocus", "first:topLayout", "late:topBlur"}));
}

// A listener that handles an event stops its dispatch to later listeners
TEST(EventListenerContainerTest, HandledEventsStop) {
  EventListenerContainer container;
  int later = 0;
  container.addListener(
      std::make_shared<const EventListener>(
          [](const RawEvent& /*event*/) { return true; }));
  container.addListener(
      std::make_shared<const EventListener>([&](const RawEvent& /*event*/) {
        later++;
        return false;
      }));
  EXPECT_TRUE(container.willDispatchEvent(eventOfType("topFocus")));
  EXPECT_EQ(later, 0);
}

} // namespace facebook::react
