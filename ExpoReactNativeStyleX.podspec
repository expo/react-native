require "json"

package = JSON.parse(File.read(File.join(__dir__, "package.json")))

Pod::Spec.new do |s|
  s.name            = "ExpoReactNativeStyleX"
  s.version         = package["version"]
  s.summary         = package["description"]
  s.homepage        = "https://github.com/expo"
  s.license         = package["license"]
  s.author          = "Expo"
  s.platforms       = min_supported_versions
  s.source          = { :path => "." }
  s.source_files    = "cpp/**/*.{h,cpp}", "ios/**/*.{h,mm}"
  s.exclude_files   = "cpp/CMakeLists.txt", "cpp/tests/**/*"
  s.compiler_flags  = "-Wno-nullability-completeness"
  s.pod_target_xcconfig = {
    "USE_HEADERMAP" => "YES",
    "CLANG_CXX_LANGUAGE_STANDARD" => rct_cxx_language_standard()
  }

  install_modules_dependencies(s)

  s.dependency "ReactCommon/turbomodule/core"
  s.dependency "React-Fabric"
end
