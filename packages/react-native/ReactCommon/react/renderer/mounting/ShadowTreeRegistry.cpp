/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "ShadowTreeRegistry.h"

#include <react/debug/react_native_assert.h>

#include <deque>
#include <exception>
#include <functional>

namespace facebook::react {

namespace {

// How deep the calling thread is in registry visits, and the work to run
// when it leaves the outermost
thread_local int tVisitDepth = 0;
thread_local std::deque<std::function<void()>> tAfterVisit;
thread_local bool tDraining = false;

struct VisitScope {
  VisitScope() {
    ++tVisitDepth;
  }
  ~VisitScope() {
    --tVisitDepth;
  }
  VisitScope(const VisitScope&) = delete;
  VisitScope& operator=(const VisitScope&) = delete;
};

// Runs the queued work in order. One drain runs at a time on a thread: work
// queued during it, by a visit a callback starts, waits for the callbacks
// before it, so the stack does not grow with the chain
void runAfterVisit() {
  if (tVisitDepth != 0 || tDraining) {
    return;
  }
  struct Draining {
    Draining() {
      tDraining = true;
    }
    ~Draining() {
      tDraining = false;
    }
    Draining(const Draining&) = delete;
    Draining& operator=(const Draining&) = delete;
  } draining;
  // A callback that throws does not keep the others from running; the first
  // exception propagates once the queue is empty
  std::exception_ptr failure;
  while (!tAfterVisit.empty()) {
    auto work = std::move(tAfterVisit.front());
    tAfterVisit.pop_front();
    try {
      work();
    } catch (...) {
      if (!failure) {
        failure = std::current_exception();
      }
    }
  }
  if (failure) {
    std::rethrow_exception(failure);
  }
}

// Runs `visit` as a registry visit, then the work queued during it, also when
// `visit` throws; the visit's exception then wins over the work's
template <typename Visit>
void visiting(Visit&& visit) {
  try {
    VisitScope scope;
    visit();
  } catch (...) {
    try {
      runAfterVisit();
    } catch (...) {
    }
    throw;
  }
  runAfterVisit();
}

} // namespace

void ShadowTreeRegistry::afterVisit(std::function<void()> work) {
  if (tVisitDepth == 0) {
    work();
    return;
  }
  tAfterVisit.push_back(std::move(work));
}

ShadowTreeRegistry::~ShadowTreeRegistry() {
  react_native_assert(
      registry_.empty() && "Deallocation of non-empty `ShadowTreeRegistry`.");
}

void ShadowTreeRegistry::add(std::unique_ptr<ShadowTree>&& shadowTree) const {
  std::unique_lock lock(mutex_);

  registry_.emplace(shadowTree->getSurfaceId(), std::move(shadowTree));
}

std::unique_ptr<ShadowTree> ShadowTreeRegistry::remove(
    SurfaceId surfaceId) const {
  std::unique_lock lock(mutex_);

  auto iterator = registry_.find(surfaceId);
  if (iterator == registry_.end()) {
    return {};
  }

  auto shadowTree = std::move(iterator->second);
  shadowTree->detached_.store(true, std::memory_order_release);
  registry_.erase(iterator);
  return shadowTree;
}

bool ShadowTreeRegistry::visit(
    SurfaceId surfaceId,
    const std::function<void(const ShadowTree& shadowTree)>& callback) const {
  bool found = false;
  visiting([&]() {
    std::shared_lock lock(mutex_);

    auto iterator = registry_.find(surfaceId);

    if (iterator != registry_.end()) {
      callback(*iterator->second);
      found = true;
    }
  });
  return found;
}

void ShadowTreeRegistry::enumerate(
    const std::function<void(const ShadowTree& shadowTree, bool& stop)>&
        callback) const {
  visiting([&]() {
    std::shared_lock lock(mutex_);
    auto stop = false;
    for (const auto& pair : registry_) {
      callback(*pair.second, stop);
      if (stop) {
        break;
      }
    }
  });
}

} // namespace facebook::react
