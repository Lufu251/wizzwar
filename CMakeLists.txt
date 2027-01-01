cmake_minimum_required(VERSION 3.25)
project(Wizzwar VERSION 2.13.1 LANGUAGES C CXX)

option(WIZZWAR_CLIENT "Build the graphical client (needs Vulkan-capable dependencies)" ON)
option(WIZZWAR_TESTS "Build the tests" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
foreach(cfg DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${cfg} ${CMAKE_BINARY_DIR}/bin)
endforeach()

add_library(options INTERFACE)
if(MSVC)
    target_compile_options(options INTERFACE /W4 /utf-8 /permissive- /wd4244 /wd4267 /wd4305)
else()
    target_compile_options(options INTERFACE -Wall -Wextra)
endif()
if(WIN32)
    target_compile_definitions(options INTERFACE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
endif()
if(MINGW)
    # Self-contained .exe files: no compiler DLLs to ship
    target_link_options(options INTERFACE -static -static-libgcc -static-libstdc++)
endif()

if(WIN32)
    set(WIZZWAR_ICON ${CMAKE_SOURCE_DIR}/icon/wizzwar.rc) # what Windows shows for the programs, made by scripts/icons.sh
    if(MSVC)
        set(WIZZWAR_UTF8 ${CMAKE_SOURCE_DIR}/windows/utf8.manifest) # merged with the one that the linker makes
    else()
        set(WIZZWAR_UTF8 ${CMAKE_SOURCE_DIR}/windows/utf8.rc)
    endif()
endif()

find_package(Threads REQUIRED)
find_package(glm CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(unofficial-enet CONFIG REQUIRED)

# ---- shared: simulation, spell rules, protocol, data loading
add_library(shared STATIC
    shared/src/arena.cpp shared/src/awards.cpp shared/src/bot.cpp shared/src/brain.cpp shared/src/core.cpp shared/src/elements.cpp shared/src/gamedata.cpp
    shared/src/lagproxy.cpp shared/src/match.cpp shared/src/nav.cpp shared/src/foes.cpp shared/src/night.cpp shared/src/find.cpp shared/src/protocol.cpp shared/src/stats.cpp shared/src/world.cpp)
target_include_directories(shared PUBLIC shared/src)
target_link_libraries(shared PUBLIC options glm::glm nlohmann_json::nlohmann_json unofficial::enet::enet Threads::Threads)
if(WIN32)
    target_link_libraries(shared PUBLIC ws2_32 winmm)
endif()

# ---- hosting: runs matches for others; used by the server program, by the client for training and by the tests
add_library(hosting STATIC server/server.cpp server/local.cpp server/matchlog.cpp server/records.cpp server/summary.cpp)
set_source_files_properties(server/matchlog.cpp PROPERTIES COMPILE_DEFINITIONS WZ_VERSION="${PROJECT_VERSION}")
target_include_directories(hosting PUBLIC server)
target_link_libraries(hosting PUBLIC shared)

# ---- server: headless
add_executable(wizzwar_server server/main.cpp ${WIZZWAR_ICON} ${WIZZWAR_UTF8})
target_link_libraries(wizzwar_server PRIVATE hosting)

# Adds up what a server has recorded
add_executable(wizzwar_stats server/stats_main.cpp ${WIZZWAR_UTF8})
target_link_libraries(wizzwar_stats PRIVATE hosting)

# Game files live next to the programs
add_custom_target(game_files ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different ${CMAKE_SOURCE_DIR}/data ${CMAKE_BINARY_DIR}/bin/data
    COMMENT "Copying data")

if(WIZZWAR_CLIENT)
    add_subdirectory(client)
    add_subdirectory(launcher)
endif()

if(WIZZWAR_TESTS)
    enable_testing()
    add_executable(wizzwar_tests tests/main.cpp tests/rules.cpp tests/messages.cpp tests/spells.cpp tests/feel.cpp tests/maps.cpp tests/match.cpp tests/capture.cpp tests/botplay.cpp tests/botseats.cpp tests/hosting.cpp tests/watching.cpp tests/night.cpp tests/records.cpp tests/stats.cpp tests/net.cpp tests/lobby.cpp tests/training.cpp tests/client.cpp tests/ui.cpp
        client/src/net/session.cpp client/src/net/training.cpp client/src/net/lan.cpp client/src/net/rejoin.cpp client/src/camera.cpp client/src/spectator.cpp client/src/tutorial.cpp client/src/music.cpp client/src/sounds.cpp client/src/conductor.cpp client/src/dressing.cpp client/src/ground.cpp client/src/maplook.cpp
        client/src/effects.cpp client/src/damage.cpp client/src/mixture.cpp)
    target_include_directories(wizzwar_tests PRIVATE client/src)
    target_compile_definitions(wizzwar_tests PRIVATE WZ_DATA_DIR="${CMAKE_SOURCE_DIR}/data")
    target_link_libraries(wizzwar_tests PRIVATE hosting)
    if(WIZZWAR_CLIENT)
        target_sources(wizzwar_tests PRIVATE tests/launcher.cpp)
        target_link_libraries(wizzwar_tests PRIVATE launching)
    endif()
    add_test(NAME wizzwar_tests COMMAND wizzwar_tests)

    # Players without a picture, to fill a server
    add_executable(wizzwar_bots tests/bots.cpp client/src/net/session.cpp)
    target_include_directories(wizzwar_bots PRIVATE client/src)
    target_link_libraries(wizzwar_bots PRIVATE shared)

    # Writes the music into a file
    add_executable(wizzwar_music tests/music.cpp client/src/music.cpp)
    target_include_directories(wizzwar_music PRIVATE client/src)
    target_link_libraries(wizzwar_music PRIVATE shared)

    # Measures how loud every sound and the music are
    add_executable(wizzwar_sounds tests/sounds.cpp client/src/sounds.cpp client/src/music.cpp)
    target_include_directories(wizzwar_sounds PRIVATE client/src)
    target_compile_definitions(wizzwar_sounds PRIVATE WZ_DATA_DIR="${CMAKE_SOURCE_DIR}/data")
    target_link_libraries(wizzwar_sounds PRIVATE shared)
endif()
