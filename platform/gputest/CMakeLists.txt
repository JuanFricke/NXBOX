# deko3d baseline: create a device, swapchain and command buffer, clear and
# present a number of frames.

add_executable(nxbox-gputest main.cpp)
target_compile_features(nxbox-gputest PRIVATE cxx_std_20)
target_link_libraries(nxbox-gputest PRIVATE deko3d)

nx_create_nro(nxbox-gputest)
