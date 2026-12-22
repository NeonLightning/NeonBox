# Qt Widgets needs the C++ interface and its Wayland shell plugin only.
cmake_minimum_required(VERSION 3.20)
project(NeonBoxLayer LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 6.8 REQUIRED COMPONENTS Gui WaylandClient)
find_package(PkgConfig REQUIRED)
pkg_check_modules(WL REQUIRED IMPORTED_TARGET wayland-client xkbcommon)
pkg_get_variable(protocols wayland-protocols pkgdatadir)
include(GenerateExportHeader)
add_library(LayerShellQtInterface SHARED src/qwaylandxdgactivationv1.cpp
    src/qwaylandlayersurface.cpp src/qwaylandlayershellintegration.cpp
    src/interfaces/window.cpp src/interfaces/shell.cpp)
qt6_generate_wayland_protocol_client_sources(LayerShellQtInterface PRIVATE_CODE FILES
    ${protocols}/stable/xdg-shell/xdg-shell.xml
    ${protocols}/staging/xdg-activation/xdg-activation-v1.xml
    ${CMAKE_CURRENT_SOURCE_DIR}/src/wlr-layer-shell-unstable-v1.xml)
generate_export_header(LayerShellQtInterface EXPORT_MACRO_NAME LAYERSHELLQT_EXPORT
    EXPORT_FILE_NAME layershellqt_export.h)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/layershellqt_logging.h"
    "#pragma once\n#include <QLoggingCategory>\nQ_DECLARE_LOGGING_CATEGORY(LAYERSHELLQT)\n")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/logging.cpp"
    "#include \"layershellqt_logging.h\"\nQ_LOGGING_CATEGORY(LAYERSHELLQT, \"layershellqt\")\n")
target_sources(LayerShellQtInterface PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/logging.cpp")
target_include_directories(LayerShellQtInterface PUBLIC "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(LayerShellQtInterface PUBLIC Qt6::Gui PRIVATE Qt6::WaylandClientPrivate PkgConfig::WL)
set_target_properties(LayerShellQtInterface PROPERTIES SOVERSION 6 INSTALL_RPATH "$ORIGIN")
add_library(layer-shell MODULE src/qwaylandlayershellintegrationplugin.cpp)
target_link_libraries(layer-shell PRIVATE LayerShellQtInterface Qt6::WaylandClientPrivate PkgConfig::WL)
set_target_properties(layer-shell PROPERTIES INSTALL_RPATH "$ORIGIN/../../lib")
install(TARGETS LayerShellQtInterface LIBRARY DESTINATION lib)
install(TARGETS layer-shell LIBRARY DESTINATION plugins/wayland-shell-integration)
install(FILES src/interfaces/window.h src/interfaces/shell.h "${CMAKE_CURRENT_BINARY_DIR}/layershellqt_export.h"
        DESTINATION include/LayerShellQt)
foreach(header Window Shell)
    string(TOLOWER "${header}" lower)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/${header}" "#include \"${lower}.h\"\n")
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/${header}" DESTINATION include/LayerShellQt)
endforeach()
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/LayerShellQtConfig.cmake"
    "add_library(LayerShellQt::Interface SHARED IMPORTED)\n"
    "set_target_properties(LayerShellQt::Interface PROPERTIES IMPORTED_LOCATION \"${CMAKE_INSTALL_PREFIX}/lib/libLayerShellQtInterface.so.6\" INTERFACE_INCLUDE_DIRECTORIES \"${CMAKE_INSTALL_PREFIX}/include\")\n")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/LayerShellQtConfig.cmake" DESTINATION lib/cmake/LayerShellQt)
