cmake_minimum_required(VERSION 3.13)

file(GLOB react_native_stylex_SRC CONFIGURE_DEPENDS *.cpp)
add_library(react_native_stylex STATIC ${react_native_stylex_SRC})

target_include_directories(react_native_stylex PUBLIC .)
target_compile_reactnative_options(react_native_stylex PRIVATE)

target_link_libraries(react_native_stylex
        jsi
        reactnative
)
