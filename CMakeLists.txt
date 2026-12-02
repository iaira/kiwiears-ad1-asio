cmake_minimum_required(VERSION 3.20)
project(KiwiEarsAD1ASIO VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(ARCH_SUFFIX "x64")
else()
    set(ARCH_SUFFIX "x86")
endif()

add_library(KiwiEarsAD1ASIO SHARED
    src/config.cpp
    src/device_discovery.cpp
    src/wasapi_engine.cpp
    src/control_panel.cpp
    src/asio_driver.cpp
    src/dllmain.cpp
    src/exports.def
)

set_target_properties(KiwiEarsAD1ASIO PROPERTIES
    OUTPUT_NAME "KiwiEarsAD1ASIO_${ARCH_SUFFIX}"
)

target_include_directories(KiwiEarsAD1ASIO PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_definitions(KiwiEarsAD1ASIO PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

if(MSVC)
    target_compile_options(KiwiEarsAD1ASIO PRIVATE /W4 /EHsc /MP)
    # Static MSVC runtime so the DLL works cleanly in any DAW without redist issues
    set_property(TARGET KiwiEarsAD1ASIO PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

target_link_libraries(KiwiEarsAD1ASIO PRIVATE
    ole32
    oleaut32
    uuid
    avrt
    winmm
    user32
    gdi32
    advapi32
    comctl32
)

add_executable(asio_test
    test/asio_test.cpp
    src/config.cpp
)

target_include_directories(asio_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_definitions(asio_test PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

if(MSVC)
    target_compile_options(asio_test PRIVATE /W4 /EHsc)
    set_property(TARGET asio_test PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

target_link_libraries(asio_test PRIVATE
    ole32
    uuid
    advapi32
)
