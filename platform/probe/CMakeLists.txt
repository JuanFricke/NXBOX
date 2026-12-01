add_executable(nxbox-platform-probe main.cpp)
target_compile_features(nxbox-platform-probe PRIVATE cxx_std_20)
target_link_libraries(nxbox-platform-probe PRIVATE nxbox-platform)

nx_create_nro(nxbox-platform-probe)
