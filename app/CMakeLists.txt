cmake_minimum_required(VERSION 3.21)

project(ARDENLINK VERSION 0.1.0 LANGUAGES CXX
        DESCRIPTION "ARDENLINK - acces a distance a faible latence entre ses PC (Luigi Laplace)")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Network WebSockets)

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

# ---------- agent hote ----------
add_executable(ardenlinkd
    src/agent/main.cpp
    src/agent/Agent.h  src/agent/Agent.cpp
    src/agent/Console.h src/agent/Console.cpp
)
target_link_libraries(ardenlinkd PRIVATE ardenlink_core)

include(GNUInstallDirs)
install(TARGETS ardenlinkd RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(UNIX AND NOT APPLE)
    install(FILES deploy/ardenlinkd.service DESTINATION lib/systemd/system)
endif()
