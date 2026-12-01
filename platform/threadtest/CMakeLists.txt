add_executable(nxbox-threadtest main.cpp)
target_compile_features(nxbox-threadtest PRIVATE cxx_std_20)
target_link_libraries(nxbox-threadtest PRIVATE nxbox-platform)

nx_create_nro(nxbox-threadtest)
