cmake_minimum_required(VERSION 3.21)

project(ARDENLINK VERSION 0.13.0 LANGUAGES CXX
        DESCRIPTION "ARDENLINK - acces a distance a faible latence entre ses PC (Luigi Laplace)")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Network WebSockets Widgets)

set(ARDENLINK_DEFAULT_SERVER "https://link.hpm-reprogrammation.com" CACHE STRING "Serveur ARDENLINK par defaut")

# ---------- coeur commun ----------
add_library(ardenlink_core STATIC
    src/core/Version.h
    src/core/Config.h        src/core/Config.cpp
    src/core/Api.h           src/core/Api.cpp
    src/core/Signaling.h     src/core/Signaling.cpp
    src/core/HostInfo.h      src/core/HostInfo.cpp
    src/core/Log.h           src/core/Log.cpp
)
target_include_directories(ardenlink_core PUBLIC src/core)
target_link_libraries(ardenlink_core PUBLIC Qt6::Core Qt6::Network Qt6::WebSockets)
target_compile_definitions(ardenlink_core PUBLIC
    ARDENLINK_VERSION="${PROJECT_VERSION}"
    ARDENLINK_DEFAULT_SERVER="${ARDENLINK_DEFAULT_SERVER}")

if(MSVC)
    target_compile_options(ardenlink_core PUBLIC /W4 /utf-8)
else()
    target_compile_options(ardenlink_core PUBLIC -Wall -Wextra -Wpedantic)
endif()

# ---------- tunnel pair a pair (libdatachannel : ICE / TURN, canaux de donnees) ----------
include(FetchContent)
set(ARDENLINK_LIBDATACHANNEL_DIR "" CACHE PATH "Sources de libdatachannel (vide : telechargees)")
set(NO_MEDIA ON CACHE BOOL "" FORCE)
set(NO_WEBSOCKET ON CACHE BOOL "" FORCE)
set(NO_EXAMPLES ON CACHE BOOL "" FORCE)
set(NO_TESTS ON CACHE BOOL "" FORCE)
if(ARDENLINK_LIBDATACHANNEL_DIR)
    add_subdirectory(${ARDENLINK_LIBDATACHANNEL_DIR} libdatachannel EXCLUDE_FROM_ALL)
else()
    FetchContent_Declare(libdatachannel
        GIT_REPOSITORY https://github.com/paullouisageneau/libdatachannel.git
        GIT_TAG v0.23.2
        GIT_SHALLOW TRUE
        GIT_SUBMODULES deps/plog deps/usrsctp deps/libjuice deps/json
        EXCLUDE_FROM_ALL)
    FetchContent_MakeAvailable(libdatachannel)
endif()

add_library(ardenlink_tunnel STATIC
    src/tunnel/Tunnel.h      src/tunnel/Tunnel.cpp
)
target_include_directories(ardenlink_tunnel PUBLIC src/tunnel)
target_link_libraries(ardenlink_tunnel PUBLIC ardenlink_core PRIVATE datachannel-static)

option(ARDENLINK_TESTS "Programmes d'essai" OFF)
if(ARDENLINK_TESTS)
    add_executable(tunnel_test tests/tunnel_test.cpp)
    target_link_libraries(tunnel_test PRIVATE ardenlink_tunnel)
endif()

# ---------- agent hote ----------
add_executable(ardenlinkd
    src/agent/main.cpp
    src/agent/Agent.h  src/agent/Agent.cpp
    src/agent/Console.h src/agent/Console.cpp
    src/agent/Streaming.h src/agent/Streaming.cpp src/agent/StreamingWin.cpp
    src/agent/Dedicated.h src/agent/Dedicated.cpp
)
target_link_libraries(ardenlinkd PRIVATE ardenlink_core ardenlink_tunnel)
if(WIN32)
    # service Windows (advapi32) ; en-têtes Windows sans les macros min/max
    target_link_libraries(ardenlinkd PRIVATE advapi32)
    target_compile_definitions(ardenlinkd PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

# ---------- interface ----------
add_executable(ardenlink WIN32 MACOSX_BUNDLE
    src/gui/main.cpp
    src/gui/Theme.h          src/gui/Theme.cpp
    src/gui/Hotkeys.h        src/gui/Hotkeys.cpp
    src/gui/HotkeyEdit.h     src/gui/HotkeyEdit.cpp
    src/gui/SettingsDialog.h src/gui/SettingsDialog.cpp
    src/gui/LoginDialog.h    src/gui/LoginDialog.cpp
    src/gui/MainWindow.h     src/gui/MainWindow.cpp
    src/gui/HostSetup.h      src/gui/HostSetup.cpp
    src/gui/Autostart.h      src/gui/Autostart.cpp
    src/gui/Updater.h        src/gui/Updater.cpp
    src/gui/Connector.h      src/gui/Connector.cpp
    src/gui/StreamWindow.h   src/gui/StreamWindow.cpp
)
target_link_libraries(ardenlink PRIVATE ardenlink_core ardenlink_tunnel Qt6::Widgets)
if(WIN32)
    target_link_libraries(ardenlink PRIVATE shell32)   # demande d'élévation (UAC) pour héberger ce PC
    target_compile_definitions(ardenlink PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
# icone de l'executable Windows (deploy/windows/ardenlink.ico, genere par make_icon.py)
if(WIN32 AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/deploy/windows/ardenlink.ico)
    target_sources(ardenlink PRIVATE deploy/windows/ardenlink.rc)
endif()

include(GNUInstallDirs)
target_compile_definitions(ardenlinkd PRIVATE ARDENLINK_DATADIR="${CMAKE_INSTALL_FULL_DATADIR}/ardenlink")
target_compile_definitions(ardenlinkd PRIVATE ARDENLINK_LIBEXECDIR="${CMAKE_INSTALL_FULL_LIBEXECDIR}/ardenlink")
install(TARGETS ardenlinkd ardenlink RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} BUNDLE DESTINATION .)

# affichage du PC distant (Moonlight-qt adapte), compile par stream/build.sh
set(ARDENLINK_STREAM_BINARY "" CACHE FILEPATH "Chemin de ardenlink-stream a inclure dans le paquet")
if(ARDENLINK_STREAM_BINARY)
    install(PROGRAMS ${ARDENLINK_STREAM_BINARY} DESTINATION ${CMAKE_INSTALL_BINDIR} RENAME ardenlink-stream)
endif()
if(UNIX AND NOT APPLE)
    # le service pointe sur le binaire installe (/usr/bin pour le RPM, /usr/local/bin en compilation locale)
    configure_file(deploy/ardenlinkd.service.in ${CMAKE_CURRENT_BINARY_DIR}/ardenlinkd.service @ONLY)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/ardenlinkd.service DESTINATION lib/systemd/system)
    install(PROGRAMS deploy/linux/ardenlink-mode DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/ardenlink)
    install(FILES deploy/linux/ardenlink-virtuel.bin DESTINATION ${CMAKE_INSTALL_DATADIR}/ardenlink)
    install(FILES deploy/ardenlink.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES deploy/ardenlink.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
endif()

# ---------- paquet RPM (Fedora) : cpack -G RPM ----------
set(CPACK_PACKAGE_NAME "ardenlink")
set(CPACK_PACKAGE_VENDOR "Luigi Laplace")
set(CPACK_PACKAGE_CONTACT "Luigi Laplace")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "ARDENLINK - acces a distance a faible latence entre ses PC")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/../LICENSE")
set(CPACK_RPM_PACKAGE_LICENSE "GPL-3.0-or-later")
set(CPACK_RPM_PACKAGE_URL "https://github.com/Luigi084/ARDENLINK")
set(CPACK_RPM_PACKAGE_GROUP "Applications/Internet")
set(CPACK_RPM_PACKAGE_RELEASE "1")
set(CPACK_RPM_FILE_NAME "ardenlink-${PROJECT_VERSION}-1.x86_64.rpm")
set(CPACK_RPM_PACKAGE_REQUIRES "qt6-qtbase-gui >= 6.4, qt6-qtwebsockets >= 6.4, qt6-qttranslations, qt6-qtdeclarative, qt6-qtsvg, polkit, pciutils, libva-utils, python3")
set(CPACK_RPM_POST_INSTALL_SCRIPT_FILE "${CMAKE_CURRENT_SOURCE_DIR}/deploy/rpm-post.sh")
set(CPACK_RPM_PRE_UNINSTALL_SCRIPT_FILE "${CMAKE_CURRENT_SOURCE_DIR}/deploy/rpm-preun.sh")
set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION
    /usr/libexec /usr/lib/systemd /usr/lib/systemd/system /usr/share/icons /usr/share/icons/hicolor
    /usr/share/icons/hicolor/scalable /usr/share/icons/hicolor/scalable/apps /usr/share/applications)
include(CPack)
