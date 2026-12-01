add_executable(nxbox-shell
  src/main.cpp
  src/log.cpp
  src/hw.cpp
)

target_compile_features(nxbox-shell PRIVATE cxx_std_20)
target_compile_definitions(nxbox-shell PRIVATE NXBOX_VERSION="0.1.0")
target_compile_options(nxbox-shell PRIVATE -Wall -Wextra)
target_include_directories(nxbox-shell PRIVATE src)

option(NXBOX_CONSOLE "Render logs to the Switch console" ON)
if(NXBOX_CONSOLE)
  target_compile_definitions(nxbox-shell PRIVATE NXBOX_CONSOLE=1)
else()
  target_compile_definitions(nxbox-shell PRIVATE NXBOX_CONSOLE=0)
endif()

nx_create_nro(nxbox-shell)
