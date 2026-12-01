add_executable(nxbox-jitprobe main.cpp)
target_compile_features(nxbox-jitprobe PRIVATE cxx_std_20)
nx_create_nro(nxbox-jitprobe)
