add_executable(nxbox-pagetabletest main.cpp)
target_compile_features(nxbox-pagetabletest PRIVATE cxx_std_20)

nx_create_nro(nxbox-pagetabletest)
