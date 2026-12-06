# deko3d baseline: create a device, swapchain and command buffer, clear, draw
# a UAM-compiled triangle and present a number of frames.

if(NOT NX_UAM_EXE)
  set(NX_UAM_EXE "$ENV{DEVKITPRO}/tools/bin/uam")
endif()

set(_romfs "${CMAKE_CURRENT_BINARY_DIR}/romfs")
set(_shader_dir "${_romfs}/shaders")
file(MAKE_DIRECTORY "${_shader_dir}")

add_custom_command(
  OUTPUT "${_shader_dir}/triangle_vsh.dksh"
  COMMAND "${NX_UAM_EXE}" -s vert -o "${_shader_dir}/triangle_vsh.dksh"
          "${CMAKE_CURRENT_SOURCE_DIR}/shaders/triangle_vsh.glsl"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/triangle_vsh.glsl"
  VERBATIM)
add_custom_command(
  OUTPUT "${_shader_dir}/color_fsh.dksh"
  COMMAND "${NX_UAM_EXE}" -s frag -o "${_shader_dir}/color_fsh.dksh"
          "${CMAKE_CURRENT_SOURCE_DIR}/shaders/color_fsh.glsl"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/color_fsh.glsl"
  VERBATIM)
add_custom_target(nxbox-gputest-shaders DEPENDS
  "${_shader_dir}/triangle_vsh.dksh"
  "${_shader_dir}/color_fsh.dksh")

add_executable(nxbox-gputest main.cpp)
target_compile_features(nxbox-gputest PRIVATE cxx_std_20)
target_link_libraries(nxbox-gputest PRIVATE deko3d)
add_dependencies(nxbox-gputest nxbox-gputest-shaders)

nx_create_nro(nxbox-gputest ROMFS "${_romfs}")
add_dependencies(nxbox-gputest_nro nxbox-gputest-shaders)
