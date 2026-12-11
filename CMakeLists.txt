cmake_minimum_required(VERSION 3.16)
project(cf_input_bridge VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_compile_options(-Wall -Wextra -Wpedantic)

# Platform-independent core library (builds and runs unit tests on macOS & Linux)
add_library(cf_input_core STATIC
    src/calibration.cpp
    src/mt_encoder.cpp
    src/spec_parser.cpp
    src/frame_relay.cpp
)
target_include_directories(cf_input_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

# Host unit tests (portable: macOS & Linux)
add_executable(cf-input-tests
    tests/test_main.cpp
    tests/mt_encoder_test.cpp
    tests/calibration_test.cpp
    tests/spec_parse_test.cpp
    tests/frame_relay_test.cpp
)
target_link_libraries(cf-input-tests PRIVATE cf_input_core)

enable_testing()
add_test(NAME cf-input-tests COMMAND cf-input-tests)

# POSIX / Linux runtime binaries
if(UNIX)
    add_executable(cf-input-attach
        src/main_attach.cpp
    )
    target_link_libraries(cf-input-attach PRIVATE cf_input_core)

    set(BRIDGE_SOURCES
        src/main_bridge.cpp
        src/sink_cf_stream.cpp
    )
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        list(APPEND BRIDGE_SOURCES
            src/source_evdev.cpp
            src/sink_uinput.cpp
        )
    endif()

    add_executable(cf-input-bridge ${BRIDGE_SOURCES})
    target_link_libraries(cf-input-bridge PRIVATE cf_input_core)

    install(TARGETS cf-input-bridge cf-input-attach
        RUNTIME DESTINATION bin
    )

    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        find_path(WAYLAND_CLIENT_INCLUDE_DIR wayland-client.h)
        find_library(WAYLAND_CLIENT_LIB wayland-client)
        if(WAYLAND_CLIENT_INCLUDE_DIR AND WAYLAND_CLIENT_LIB)
            add_library(cf_wl_format_shim SHARED src/wl_format_shim.c)
            target_include_directories(cf_wl_format_shim PRIVATE ${WAYLAND_CLIENT_INCLUDE_DIR})
            target_link_libraries(cf_wl_format_shim PRIVATE ${WAYLAND_CLIENT_LIB} dl)
            install(TARGETS cf_wl_format_shim LIBRARY DESTINATION lib)
        endif()
    endif()
endif()
