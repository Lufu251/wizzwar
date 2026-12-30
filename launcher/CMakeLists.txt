# The launcher: one small program that gets the newest release from GitHub, keeps it up to date and starts it
find_package(SDL3 CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)
find_package(miniz CONFIG REQUIRED)
find_path(STB_INCLUDE_DIR stb_image.h REQUIRED)

# ---- everything but the window, also for the tests
add_library(launching STATIC src/release.cpp src/archive.cpp src/install.cpp src/updater.cpp src/system.cpp $<IF:$<BOOL:${WIN32}>,src/web_windows.cpp,src/web_linux.cpp>)
target_include_directories(launching PUBLIC src ${CMAKE_SOURCE_DIR}/shared/src)
target_link_libraries(launching PUBLIC options nlohmann_json::nlohmann_json Threads::Threads miniz::miniz)
if(WIN32)
    target_link_libraries(launching PUBLIC winhttp ole32 uuid shell32)
else()
    target_link_libraries(launching PUBLIC ${CMAKE_DL_LIBS})
endif()

# ---- what is inside the program: picture, fonts, icons, and the licences of all it is made of
set(licenses ${CMAKE_CURRENT_BINARY_DIR}/licenses.txt)
set(all "Wizzwar Launcher. It contains the following works of others.\n")
foreach(p SDL3=sdl3 "Dear ImGui=imgui" miniz=miniz "JSON for Modern C++=nlohmann-json" GLM=glm stb=stb)
    string(REGEX MATCH "^(.+)=(.+)$" _ "${p}")
    set(title ${CMAKE_MATCH_1})
    file(READ ${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/${CMAKE_MATCH_2}/copyright text)
    string(APPEND all "\n\n======== ${title}\n\n${text}")
endforeach()
foreach(f LilitaOne Poppins)
    file(READ ${CMAKE_SOURCE_DIR}/assets/fonts/${f}-OFL.txt text)
    string(APPEND all "\n\n======== Font ${f}\n\n${text}")
endforeach()
if(MINGW AND EXISTS /usr/share/licenses/mingw-w64-crt/COPYING.MinGW-w64-runtime.txt)
    file(READ /usr/share/licenses/mingw-w64-crt/COPYING.MinGW-w64-runtime.txt text)
    string(APPEND all "\n\n======== MinGW-w64 runtime\n\n${text}")
endif()
file(CONFIGURE OUTPUT ${licenses} CONTENT "${all}" @ONLY)

set(assets ${CMAKE_SOURCE_DIR}/assets)
set(embedded banner=${CMAKE_SOURCE_DIR}/docs/images/banner.jpg body=${assets}/fonts/Poppins-SemiBold.ttf title=${assets}/fonts/LilitaOne-Regular.ttf licenses=${licenses})
foreach(s 32 48 64 128 256)
    list(APPEND embedded icon${s}=${assets}/icon/${s}.png)
endforeach()
string(REGEX REPLACE "[a-z0-9]+=" "" embedded_files "${embedded}")
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/files.cpp
    COMMAND ${CMAKE_COMMAND} -DOUT=${CMAKE_CURRENT_BINARY_DIR}/files.cpp "-DFILES=${embedded}" -P ${CMAKE_CURRENT_SOURCE_DIR}/embed.cmake
    DEPENDS embed.cmake ${embedded_files} VERBATIM)

add_executable(wizzwar_launcher src/main.cpp src/window.cpp ${CMAKE_CURRENT_BINARY_DIR}/files.cpp ${WIZZWAR_ICON} ${WIZZWAR_UTF8})
set_target_properties(wizzwar_launcher PROPERTIES OUTPUT_NAME wizzwar-launcher)
target_compile_definitions(wizzwar_launcher PRIVATE WZ_VERSION="${PROJECT_VERSION}" GLM_FORCE_DEPTH_ZERO_TO_ONE)
target_include_directories(wizzwar_launcher PRIVATE src ${CMAKE_SOURCE_DIR}/client/src) # style.hpp: the colours of the game
target_include_directories(wizzwar_launcher SYSTEM PRIVATE ${STB_INCLUDE_DIR})
target_link_libraries(wizzwar_launcher PRIVATE launching glm::glm SDL3::SDL3 imgui::imgui)
if(WIN32)
    set_target_properties(wizzwar_launcher PROPERTIES WIN32_EXECUTABLE ON)
endif()
