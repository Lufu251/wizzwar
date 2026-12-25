cmake_minimum_required(VERSION 3.25)
project(Wizzwar VERSION 1.1.1 LANGUAGES C CXX)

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

find_package(Threads REQUIRED)
find_package(glm CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(unofficial-enet CONFIG REQUIRED)

# ---- shared: simulation, spell rules, protocol, data loading
add_library(shared STATIC
    shared/src/arena.cpp shared/src/core.cpp shared/src/elements.cpp shared/src/gamedata.cpp
    shared/src/lagproxy.cpp shared/src/match.cpp shared/src/protocol.cpp shared/src/world.cpp)
target_include_directories(shared PUBLIC shared/src)
target_link_libraries(shared PUBLIC options glm::glm nlohmann_json::nlohmann_json unofficial::enet::enet Threads::Threads)
if(WIN32)
    target_link_libraries(shared PUBLIC ws2_32 winmm)
endif()

# ---- hosting: runs matches for others; used by the server program, by the client for training and by the tests
add_library(hosting STATIC server/server.cpp server/local.cpp)
target_include_directories(hosting PUBLIC server)
target_link_libraries(hosting PUBLIC shared)

# ---- server: headless
add_executable(wizzwar_server server/main.cpp)
target_link_libraries(wizzwar_server PRIVATE hosting)

# Game files live next to the programs
add_custom_target(game_files ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different ${CMAKE_SOURCE_DIR}/data ${CMAKE_BINARY_DIR}/bin/data
    COMMENT "Copying data")

if(WIZZWAR_CLIENT)
    add_subdirectory(client)
endif()

if(WIZZWAR_TESTS)
    enable_testing()
    add_executable(wizzwar_tests tests/main.cpp tests/rules.cpp tests/spells.cpp tests/feel.cpp tests/maps.cpp tests/match.cpp tests/capture.cpp tests/net.cpp tests/training.cpp tests/client.cpp
        client/src/net/session.cpp client/src/net/training.cpp client/src/net/rejoin.cpp client/src/camera.cpp client/src/dressing.cpp client/src/ground.cpp client/src/maplook.cpp)
    target_include_directories(wizzwar_tests PRIVATE client/src)
    target_compile_definitions(wizzwar_tests PRIVATE WZ_DATA_DIR="${CMAKE_SOURCE_DIR}/data")
    target_link_libraries(wizzwar_tests PRIVATE hosting)
    add_test(NAME wizzwar_tests COMMAND wizzwar_tests)

    # Players without a picture, to fill a server
    add_executable(wizzwar_bots tests/bots.cpp client/src/net/session.cpp)
    target_include_directories(wizzwar_bots PRIVATE client/src)
    target_link_libraries(wizzwar_bots PRIVATE shared)
endif()
