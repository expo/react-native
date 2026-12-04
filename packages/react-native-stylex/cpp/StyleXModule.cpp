/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * This source code is licensed under the MIT license found in the
 * LICENSE file in the root directory of this source tree.
 */

#include "StyleXModule.h"

#include "NativeStyle.h"

#include <react/renderer/uimanager/UIManager.h>
#include <react/renderer/uimanager/UIManagerBinding.h>

#include <string>

namespace facebook::react {

StyleXModule::StyleXModule(std::shared_ptr<CallInvoker> jsInvoker)
    : TurboModule(std::string(kModuleName), std::move(jsInvoker)) {
  methodMap_["install"] = MethodMetadata{.argCount = 0, .invoker = install};
}

jsi::Value StyleXModule::install(
    jsi::Runtime& runtime,
    TurboModule& turboModule,
    const jsi::Value* /*arguments*/,
    size_t /*count*/) {
  auto& module = static_cast<StyleXModule&>(turboModule);
  if (module.nativeStyle_ == nullptr) {
    auto binding = UIManagerBinding::getBinding(runtime);
    if (binding == nullptr) {
      // Without Fabric, `props()` merges in JavaScript
      return jsi::Value::null();
    }
    // The restyles that follow a layout change of a query container run on
    // the JavaScript thread, as tasks
    RuntimeExecutor runtimeExecutor =
        [jsInvoker =
             module.jsInvoker_](std::function<void(jsi::Runtime&)>&& callback) {
          jsInvoker->invokeAsync(
              [callback = std::move(callback)](jsi::Runtime& runtime) {
                callback(runtime);
              });
        };
    module.nativeStyle_ = NativeStyle::install(
        binding->getUIManager(), std::move(runtimeExecutor));
    if (module.nativeStyle_ == nullptr) {
      // Another library's props hook is set: the runtime reports it
      return jsi::Value::null();
    }
  }
  return NativeStyle::createBinding(runtime, module.nativeStyle_);
}

} // namespace facebook::react
