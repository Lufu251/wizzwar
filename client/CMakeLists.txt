find_package(SDL3 CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)
find_package(volk CONFIG REQUIRED)
find_package(vk-bootstrap CONFIG REQUIRED)
find_package(VulkanHeaders CONFIG REQUIRED)
find_package(VulkanMemoryAllocator CONFIG REQUIRED)
find_path(CGLTF_INCLUDE_DIR cgltf.h REQUIRED)
find_path(STB_INCLUDE_DIR stb_image.h REQUIRED)
find_path(MINIAUDIO_INCLUDE_DIR miniaudio.h REQUIRED)

# ---- shaders: GLSL to SPIR-V with the glslang that vcpkg built
find_program(GLSLANG NAMES glslang glslangValidator
    HINTS ${VCPKG_INSTALLED_DIR}/${VCPKG_HOST_TRIPLET}/tools/glslang REQUIRED)
set(shader_out ${CMAKE_BINARY_DIR}/bin/shaders)
function(add_shader src out)
    set(spv ${shader_out}/${out}.spv)
    add_custom_command(OUTPUT ${spv}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${shader_out}
        COMMAND ${GLSLANG} --quiet --target-env vulkan1.3 ${ARGN} -o ${spv} ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${src}
        DEPENDS shaders/${src} shaders/common.glsl VERBATIM)
    set_property(GLOBAL APPEND PROPERTY WZ_SHADERS ${spv})
endfunction()
foreach(s mesh.vert mesh.frag fullscreen.vert sky.frag outline.frag particle.vert particle.frag fx.vert fx.frag
          ao.frag ao_blur.frag bloom_down.frag bloom_up.frag post.frag ui.vert ui.frag)
    add_shader(${s} ${s})
endforeach()
add_shader(mesh.vert shadow.vert -DSHADOW)
add_shader(mesh.vert shadow_point.vert -DPOINT)
get_property(spvs GLOBAL PROPERTY WZ_SHADERS)
add_custom_target(shaders DEPENDS ${spvs})

add_executable(wizzwar
    src/main.cpp src/app.cpp src/settings.cpp src/input.cpp src/audio.cpp src/sounds.cpp src/music.cpp src/conductor.cpp src/fx.cpp src/fx_spells.cpp src/fx_elements.cpp src/fx_mines.cpp src/scene.cpp src/dressing.cpp src/ground.cpp src/maplook.cpp src/character.cpp
    src/wizard.cpp src/tuning.cpp src/camera.cpp src/spectator.cpp src/tutorial.cpp src/gallery.cpp
    src/effects.cpp src/damage.cpp src/mixture.cpp
    src/ui_hud.cpp src/ui_menu.cpp src/ui_book.cpp src/ui_match.cpp src/ui_night.cpp src/ui_common.cpp src/ui_widgets.cpp src/net/session.cpp src/net/training.cpp src/net/lan.cpp src/net/rejoin.cpp
    src/gfx/device.cpp src/gfx/renderer.cpp src/gfx/model.cpp src/third_party.cpp ${WIZZWAR_ICON} ${WIZZWAR_UTF8})
target_include_directories(wizzwar PRIVATE src)
target_include_directories(wizzwar SYSTEM PRIVATE ${CGLTF_INCLUDE_DIR} ${STB_INCLUDE_DIR} ${MINIAUDIO_INCLUDE_DIR})
target_compile_definitions(wizzwar PRIVATE VK_NO_PROTOTYPES GLM_FORCE_DEPTH_ZERO_TO_ONE GLM_FORCE_RADIANS GLM_ENABLE_EXPERIMENTAL)
target_link_libraries(wizzwar PRIVATE hosting SDL3::SDL3 imgui::imgui volk::volk vk-bootstrap::vk-bootstrap
    Vulkan::Headers GPUOpen::VulkanMemoryAllocator)
if(UNIX)
    target_link_libraries(wizzwar PRIVATE ${CMAKE_DL_LIBS})
endif()
if(WIN32) # without a console window beside the game, also in the released RelWithDebInfo
    set_target_properties(wizzwar PROPERTIES WIN32_EXECUTABLE ON)
endif()
set_source_files_properties(src/ui_menu.cpp PROPERTIES COMPILE_DEFINITIONS WZ_VERSION="${PROJECT_VERSION}")
add_dependencies(wizzwar shaders game_files)

add_custom_target(client_files ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different ${CMAKE_SOURCE_DIR}/assets ${CMAKE_BINARY_DIR}/bin/assets
    COMMENT "Copying assets")

# Vulkan structs are deliberately filled in partially, the rest is zero
if(NOT MSVC)
    target_compile_options(wizzwar PRIVATE -Wno-missing-field-initializers)
endif()
