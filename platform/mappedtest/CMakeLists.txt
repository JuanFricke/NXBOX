add_executable(nxbox-mappedtest main.cpp)
target_compile_features(nxbox-mappedtest PRIVATE cxx_std_20)
target_link_libraries(nxbox-mappedtest PRIVATE nxbox-platform)

nx_create_nro(nxbox-mappedtest)
