/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "EventListener.h"

#include <algorithm>
#include <mutex>

namespace facebook::react {

bool EventListenerContainer::willDispatchEvent(const RawEvent& event) {
  std::shared_ptr<const Listeners> listeners;
  {
    std::shared_lock lock(mutex_);
    listeners = eventListeners_;
  }
  if (listeners == nullptr) {
    return false;
  }
  for (const auto& listener : *listeners) {
    if ((*listener)(event)) {
      return true;
    }
  }
  return false;
}

void EventListenerContainer::addListener(
    std::shared_ptr<const EventListener> listener) {
  std::unique_lock lock(mutex_);
  auto listeners = eventListeners_ != nullptr
      ? std::make_shared<Listeners>(*eventListeners_)
      : std::make_shared<Listeners>();
  listeners->push_back(std::move(listener));
  eventListeners_ = std::move(listeners);
}

void EventListenerContainer::removeListener(
    const std::shared_ptr<const EventListener>& listener) {
  std::unique_lock lock(mutex_);
  if (eventListeners_ == nullptr) {
    return;
  }
  auto it =
      std::find(eventListeners_->begin(), eventListeners_->end(), listener);
  if (it == eventListeners_->end()) {
    return;
  }
  auto listeners = std::make_shared<Listeners>(*eventListeners_);
  listeners->erase(listeners->begin() + (it - eventListeners_->begin()));
  eventListeners_ = std::move(listeners);
}

} // namespace facebook::react
