/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#pragma once

#include <ReactCommon/TurboModule.h>

#include <memory>
#include <string_view>

namespace facebook::react {

class NativeStyle;

/*
 * The package's C++ TurboModule. Its one method, `install()`, connects the
 * native style primitives to the runtime's UIManager, once per runtime, and
 * returns the functions the JavaScript runtime calls (`NativeStyle::createBinding`).
 */
class StyleXModule : public TurboModule {
 public:
  static constexpr std::string_view kModuleName = "StyleX";

  explicit StyleXModule(std::shared_ptr<CallInvoker> jsInvoker);

 private:
  static jsi::Value install(
      jsi::Runtime& runtime,
      TurboModule& turboModule,
      const jsi::Value* arguments,
      size_t count);

  std::shared_ptr<NativeStyle> nativeStyle_;
};

} // namespace facebook::react
