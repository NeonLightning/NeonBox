cmake_minimum_required(VERSION 3.20)
project(NeonBox LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_AUTOMOC ON)
# Drop unused transitive libraries on toolchains without a default --as-needed.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_link_options("LINKER:--as-needed")
endif()
option(NEONBOX_TOOLS_ONLY "Build only the network, authentication and audio tools" OFF)
find_package(PkgConfig REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
add_executable(neonbox-network-profile src/network/network-profile.cpp)
set_target_properties(neonbox-network-profile PROPERTIES AUTOMOC OFF INSTALL_RPATH "" SKIP_BUILD_RPATH ON)
option(NEONBOX_NETWORKMANAGER "Build the profile editor when libnm is installed" ON)
if(NEONBOX_NETWORKMANAGER)
    pkg_check_modules(NM QUIET IMPORTED_TARGET libnm)
endif()
if(TARGET PkgConfig::NM)
    add_executable(neonbox-network src/network/network.cpp)
    target_link_libraries(neonbox-network PRIVATE Qt6::Widgets PkgConfig::NM)
    target_compile_definitions(neonbox-network PRIVATE QT_NO_KEYWORDS)
else()
    message(STATUS "Building without the NetworkManager profile editor")
endif()
option(NEONBOX_POLKIT "Build the Qt authentication agent when available" ON)
if(NEONBOX_POLKIT)
    pkg_check_modules(AGENT QUIET IMPORTED_TARGET polkit-agent-1)
endif()
if(TARGET PkgConfig::AGENT)
find_package(Qt6 REQUIRED COMPONENTS DBus)
add_executable(neonbox-polkit src/session/polkit.cpp)
target_link_libraries(neonbox-polkit PRIVATE Qt6::Widgets Qt6::DBus PkgConfig::AGENT)
target_compile_definitions(neonbox-polkit PRIVATE QT_NO_KEYWORDS)
endif()

option(NEONBOX_PULSE "Enable the PulseAudio backend when available" ON)
if(NEONBOX_PULSE)
    pkg_check_modules(PULSE QUIET IMPORTED_TARGET libpulse)
endif()
pkg_check_modules(PIPEWIRE QUIET IMPORTED_TARGET libpipewire-0.3>=0.3.48)
add_executable(neonbox-mixer src/audio/mixer.cpp)
target_link_libraries(neonbox-mixer PRIVATE Qt6::Widgets)
target_compile_definitions(neonbox-mixer PRIVATE QT_NO_KEYWORDS)
if(TARGET PkgConfig::PULSE)
    add_executable(neonbox-audio src/audio/audio.cpp)
    target_link_libraries(neonbox-audio PRIVATE Qt6::Core PkgConfig::PULSE)
    target_sources(neonbox-mixer PRIVATE src/audio/pulse-mixer.cpp)
    target_compile_definitions(neonbox-mixer PRIVATE HAVE_PULSE)
    target_link_libraries(neonbox-mixer PRIVATE PkgConfig::PULSE)
elseif(TARGET PkgConfig::PIPEWIRE)
    add_executable(neonbox-audio src/audio/pipewire-audio.cpp src/audio/pipewire-mixer.cpp)
    target_compile_definitions(neonbox-audio PRIVATE HAVE_PIPEWIRE QT_NO_KEYWORDS)
    target_link_libraries(neonbox-audio PRIVATE Qt6::Core PkgConfig::PIPEWIRE)
    message(STATUS "Native PipeWire audio helper and mixer without libpulse")
else()
    message(FATAL_ERROR "Audio requires libpipewire-0.3 >= 0.3.48 or libpulse")
endif()
if(TARGET PkgConfig::PIPEWIRE)
    target_sources(neonbox-mixer PRIVATE src/audio/pipewire-mixer.cpp)
    target_compile_definitions(neonbox-mixer PRIVATE HAVE_PIPEWIRE)
    target_link_libraries(neonbox-mixer PRIVATE PkgConfig::PIPEWIRE)
endif()
if(NEONBOX_TOOLS_ONLY)
    return()
endif()

include(cmake/qt-private.cmake)
add_subdirectory(src/platformtheme)
find_package(Qt6 REQUIRED COMPONENTS DBus Network Concurrent)
find_package(LayerShellQt REQUIRED)
find_package(LibArchive REQUIRED)
pkg_check_modules(GIO REQUIRED IMPORTED_TARGET gio-unix-2.0 xkbcommon)
add_executable(neonbox-qt
    src/audio/media.cpp
    src/checks/check-tray.cpp
    src/devices/bluezagent.h
    src/displays/capture.cpp
    src/displays/displays.cpp
    src/network/iwdagent.h
    src/network/links.cpp
    src/portals/access.cpp
    src/session/autostart.cpp
    src/session/clipboard.cpp
    src/session/notifications.cpp
    src/session/power.cpp
    src/settings/control.cpp
    src/settings/fileapps.cpp
    src/settings/inspector.cpp
    src/settings/settings.cpp
    src/shell/main.cpp
    src/shell/panel.cpp
    src/shell/shortcuts.cpp
    src/shell/tray.cpp
    src/shell/utilities.cpp
    src/themes/appearance.cpp
    src/themes/editors.cpp
    src/themes/theme.cpp
)
target_compile_definitions(neonbox-qt PRIVATE QT_NO_KEYWORDS)
if(NOT TARGET PkgConfig::PULSE)
    target_compile_definitions(neonbox-qt PRIVATE NB_PIPEWIRE_AUDIO)
endif()
target_link_libraries(neonbox-qt PRIVATE Qt6::Widgets Qt6::DBus Qt6::Network Qt6::Concurrent LayerShellQt::Interface LibArchive::LibArchive PkgConfig::GIO)
target_precompile_headers(neonbox-qt PRIVATE <QtWidgets> <QtDBus>)

pkg_check_modules(WAYLAND REQUIRED IMPORTED_TARGET wayland-client)
find_program(SCANNER wayland-scanner REQUIRED)
foreach(protocol output-management data-control screencopy output-power-management idle-notify)
    set(xml "${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-${protocol}-unstable-v1.xml")
    if(protocol STREQUAL "idle-notify")
        set(xml "${CMAKE_CURRENT_SOURCE_DIR}/protocols/ext-idle-notify-v1.xml")
    endif()
    add_custom_command(OUTPUT ${protocol}.h ${protocol}.c
        COMMAND ${SCANNER} client-header ${xml} ${protocol}.h
        COMMAND ${SCANNER} private-code ${xml} ${protocol}.c
        DEPENDS ${xml} VERBATIM)
    target_sources(neonbox-qt PRIVATE ${protocol}.c ${protocol}.h)
    set_source_files_properties(${protocol}.c PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
endforeach()
target_link_libraries(neonbox-qt PRIVATE PkgConfig::WAYLAND)
target_include_directories(neonbox-qt PRIVATE ${CMAKE_CURRENT_BINARY_DIR})

if(NOT NB_HAS_QPA)
    target_sources(neonbox-qt PRIVATE src/portals/portalwindow-public.cpp)
    return()
endif()
target_compile_definitions(neonbox-qt PRIVATE NB_PRIVATE_PORTAL)
add_library(neonbox-portal-window STATIC src/portals/portalwindow.cpp)
target_link_libraries(neonbox-portal-window PRIVATE Qt6::Widgets Qt6::GuiPrivate PkgConfig::WAYLAND)
target_include_directories(neonbox-portal-window PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
foreach(protocol xdg-foreign-unstable-v2 xdg-activation-v1)
    set(xml "${CMAKE_CURRENT_SOURCE_DIR}/protocols/${protocol}.xml")
    add_custom_command(OUTPUT ${protocol}.h ${protocol}.c
        COMMAND ${SCANNER} client-header ${xml} ${protocol}.h
        COMMAND ${SCANNER} private-code ${xml} ${protocol}.c
        DEPENDS ${xml} VERBATIM)
    target_sources(neonbox-portal-window PRIVATE ${protocol}.c ${protocol}.h)
endforeach()
target_link_libraries(neonbox-qt PRIVATE neonbox-portal-window)
