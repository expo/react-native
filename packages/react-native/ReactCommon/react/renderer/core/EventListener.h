/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <react/cxxstableapi/UmbrellaGuard.h>

#include <memory>
#include <shared_mutex>
#include <string>
#include <vector>

#include <react/renderer/core/RawEvent.h>

namespace facebook::react {

/**
 * Listener for events dispatched to JS runtime.
 * Return `true` to interrupt default dispatch to JS event emitter, `false` to
 * pass through to default handlers.
 */
using EventListener = std::function<bool(const RawEvent &event)>;

class EventListenerContainer {
 public:
  /*
   * Invoke listeners in this container with the event.
   * Returns true if event was handled by the listener, false to continue
   * default dispatch.
   */
  bool willDispatchEvent(const RawEvent &event);

  void addListener(std::shared_ptr<const EventListener> listener);
  /*
   * Leaves `listener` out of the dispatches that start after this returns. A
   * dispatch that has started can still invoke it: what it refers to must
   * outlive that dispatch.
   */
  void removeListener(const std::shared_ptr<const EventListener> &listener);

 private:
  using Listeners = std::vector<std::shared_ptr<const EventListener>>;

  // Guards the pointer, not the list: a list is never changed once set, so
  // listeners run without the lock and may dispatch, add or remove listeners
  std::shared_mutex mutex_;
  std::shared_ptr<const Listeners> eventListeners_;
};

} // namespace facebook::react
