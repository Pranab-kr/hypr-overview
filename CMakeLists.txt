cmake_minimum_required(VERSION 3.20)
project(hypr-overview VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(HYPR_OVERVIEW_BUILD_TESTS "Build unit and rendering tests" ON)

find_package(PkgConfig REQUIRED)
find_package(Threads REQUIRED)

pkg_check_modules(WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)
pkg_check_modules(WAYLAND_PROTOCOLS REQUIRED wayland-protocols)
pkg_check_modules(CAIRO REQUIRED IMPORTED_TARGET cairo)
pkg_check_modules(PANGOCAIRO REQUIRED IMPORTED_TARGET pangocairo)
pkg_check_modules(RSVG REQUIRED IMPORTED_TARGET librsvg-2.0)
pkg_check_modules(XKBCOMMON REQUIRED IMPORTED_TARGET xkbcommon)
pkg_check_modules(LIBPNG REQUIRED IMPORTED_TARGET libpng)
pkg_check_modules(LIBJPEG REQUIRED IMPORTED_TARGET libjpeg)

find_package(nlohmann_json 3.9 QUIET)
if(NOT nlohmann_json_FOUND)
    find_path(NLOHMANN_JSON_INCLUDE_DIR nlohmann/json.hpp REQUIRED)
endif()

find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
pkg_get_variable(WL_PROTOCOLS_DIR wayland-protocols pkgdatadir)

set(PROTO_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/protocols")
file(MAKE_DIRECTORY "${PROTO_GEN_DIR}")

function(generate_wayland_protocol XML_PATH BASENAME OUT_SRCS OUT_HDRS)
    set(HDR "${PROTO_GEN_DIR}/${BASENAME}-client-protocol.h")
    set(SRC "${PROTO_GEN_DIR}/${BASENAME}-protocol.c")
    add_custom_command(
        OUTPUT "${HDR}"
        COMMAND "${WAYLAND_SCANNER}" client-header "${XML_PATH}" "${HDR}"
        DEPENDS "${XML_PATH}"
        COMMENT "Generating Wayland client header: ${BASENAME}"
    )
    add_custom_command(
        OUTPUT "${SRC}"
        COMMAND "${WAYLAND_SCANNER}" private-code "${XML_PATH}" "${SRC}"
        DEPENDS "${XML_PATH}"
        COMMENT "Generating Wayland protocol code: ${BASENAME}"
    )
    list(APPEND ${OUT_SRCS} "${SRC}")
    list(APPEND ${OUT_HDRS} "${HDR}")
    set(${OUT_SRCS} "${${OUT_SRCS}}" PARENT_SCOPE)
    set(${OUT_HDRS} "${${OUT_HDRS}}" PARENT_SCOPE)
endfunction()

set(WL_PROTO_SRCS "")
set(WL_PROTO_HDRS "")

# System wayland-protocols
generate_wayland_protocol("${WL_PROTOCOLS_DIR}/stable/xdg-shell/xdg-shell.xml" xdg-shell WL_PROTO_SRCS WL_PROTO_HDRS)
generate_wayland_protocol("${WL_PROTOCOLS_DIR}/stable/viewporter/viewporter.xml" viewporter WL_PROTO_SRCS WL_PROTO_HDRS)
generate_wayland_protocol("${WL_PROTOCOLS_DIR}/staging/fractional-scale/fractional-scale-v1.xml" fractional-scale-v1 WL_PROTO_SRCS WL_PROTO_HDRS)
generate_wayland_protocol("${WL_PROTOCOLS_DIR}/stable/tablet/tablet-v2.xml" tablet-v2 WL_PROTO_SRCS WL_PROTO_HDRS)
generate_wayland_protocol("${WL_PROTOCOLS_DIR}/staging/cursor-shape/cursor-shape-v1.xml" cursor-shape-v1 WL_PROTO_SRCS WL_PROTO_HDRS)
generate_wayland_protocol("${WL_PROTOCOLS_DIR}/staging/ext-foreign-toplevel-list/ext-foreign-toplevel-list-v1.xml" ext-foreign-toplevel-list-v1 WL_PROTO_SRCS WL_PROTO_HDRS)

# Bundled wlr & Hyprland protocols
generate_wayland_protocol("${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-layer-shell-unstable-v1.xml" wlr-layer-shell-unstable-v1 WL_PROTO_SRCS WL_PROTO_HDRS)
generate_wayland_protocol("${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-foreign-toplevel-management-unstable-v1.xml" wlr-foreign-toplevel-management-unstable-v1 WL_PROTO_SRCS WL_PROTO_HDRS)
generate_wayland_protocol("${CMAKE_CURRENT_SOURCE_DIR}/protocols/hyprland-toplevel-export-v1.xml" hyprland-toplevel-export-v1 WL_PROTO_SRCS WL_PROTO_HDRS)
generate_wayland_protocol("${CMAKE_CURRENT_SOURCE_DIR}/protocols/hyprland-toplevel-mapping-v1.xml" hyprland-toplevel-mapping-v1 WL_PROTO_SRCS WL_PROTO_HDRS)
generate_wayland_protocol("${CMAKE_CURRENT_SOURCE_DIR}/protocols/hyprland-focus-grab-v1.xml" hyprland-focus-grab-v1 WL_PROTO_SRCS WL_PROTO_HDRS)

add_library(hypr_overview_protocols STATIC ${WL_PROTO_SRCS} ${WL_PROTO_HDRS})
target_include_directories(hypr_overview_protocols PUBLIC "${PROTO_GEN_DIR}")
target_link_libraries(hypr_overview_protocols PUBLIC PkgConfig::WAYLAND_CLIENT)

# Core library (Wayland-independent for fast unit & headless render testing)
add_library(hypr_overview_core STATIC
    src/core/Color.cpp
    src/core/Config.cpp
    src/core/Theme.cpp
    src/core/Animation.cpp
    src/core/IpcServer.cpp
    src/hyprland/HyprlandClient.cpp
    src/icons/IconResolver.cpp
    src/layout/OverviewModel.cpp
    src/render/OverviewRenderer.cpp
)
target_include_directories(hypr_overview_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_compile_options(hypr_overview_core PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(hypr_overview_core PUBLIC
    PkgConfig::CAIRO
    PkgConfig::PANGOCAIRO
    PkgConfig::RSVG
    PkgConfig::LIBPNG
    PkgConfig::LIBJPEG
    Threads::Threads
)
if(nlohmann_json_FOUND)
    target_link_libraries(hypr_overview_core PUBLIC nlohmann_json::nlohmann_json)
else()
    target_include_directories(hypr_overview_core PUBLIC "${NLOHMANN_JSON_INCLUDE_DIR}")
endif()

# Main executable (daemon + CLI IPC client)
add_executable(hypr-overview
    src/main.cpp
    src/wayland/ShmBuffer.cpp
    src/wayland/ToplevelCapture.cpp
    src/wayland/WaylandApp.cpp
)
target_compile_options(hypr-overview PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(hypr-overview PRIVATE
    hypr_overview_core
    hypr_overview_protocols
    PkgConfig::WAYLAND_CLIENT
    PkgConfig::XKBCOMMON
)

install(TARGETS hypr-overview RUNTIME DESTINATION bin)
install(FILES config.example.json matugen-template.json
    DESTINATION share/hypr-overview
)
install(DIRECTORY plugins/noctalia-v5/hypr-overview
    DESTINATION share/hypr-overview/noctalia-v5
)
install(DIRECTORY plugins/noctalia-v4/hypr-overview
    DESTINATION share/hypr-overview/noctalia-v4
)

if(HYPR_OVERVIEW_BUILD_TESTS)
    enable_testing()
    add_executable(hypr_overview_tests tests/test_overview.cpp)
    target_compile_options(hypr_overview_tests PRIVATE -Wall -Wextra -Wpedantic)
    target_link_libraries(hypr_overview_tests PRIVATE hypr_overview_core)
    add_test(NAME hypr_overview_tests COMMAND hypr_overview_tests)
endif()
