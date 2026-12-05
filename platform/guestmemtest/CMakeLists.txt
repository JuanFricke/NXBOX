add_executable(nxbox-guestmemtest main.cpp)
target_compile_features(nxbox-guestmemtest PRIVATE cxx_std_20)
target_link_libraries(nxbox-guestmemtest PRIVATE nxbox-platform)

nx_create_nro(nxbox-guestmemtest)
