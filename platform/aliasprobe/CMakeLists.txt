add_executable(nxbox-aliasprobe main.cpp)
target_compile_features(nxbox-aliasprobe PRIVATE cxx_std_20)

nx_create_nro(nxbox-aliasprobe)
