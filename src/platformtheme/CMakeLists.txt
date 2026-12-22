cmake_minimum_required(VERSION 3.20)
project(NeonBoxPlatformTheme LANGUAGES CXX)
find_package(Qt6 QUIET COMPONENTS Gui)
if(NOT TARGET Qt6::Gui)
    message(STATUS "No distribution Qt development kit. Only SDK applications will use the plugin.")
    return()
endif()
find_package(Qt6 QUIET COMPONENTS Widgets)
if(TARGET Qt6::Widgets)
    add_library(neonbox-styles MODULE styles.cpp styles.json)
    target_link_libraries(neonbox-styles PRIVATE Qt6::Widgets)
    set_target_properties(neonbox-styles PROPERTIES
        CXX_STANDARD 17 AUTOMOC ON
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins/styles")
endif()
include(../../cmake/qt-private.cmake)
if(NOT NB_HAS_QPA)
    message(STATUS "Using public Qt styling without a platform theme plugin")
    return()
endif()
add_library(neonbox-theme MODULE theme.cpp)
target_link_libraries(neonbox-theme PRIVATE Qt6::GuiPrivate)
set_target_properties(neonbox-theme PROPERTIES
    CXX_STANDARD 17 AUTOMOC ON OUTPUT_NAME neonbox
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins/platformthemes"
    INSTALL_RPATH "$ORIGIN/../../lib")
