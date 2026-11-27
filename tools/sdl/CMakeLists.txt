cmake_minimum_required(VERSION 3.30)

find_package(SDL3 3.2 REQUIRED CONFIG)

add_library(zxkit_sdl_ui STATIC
    Controls.cpp
    Display.cpp
    Ui.cpp
)
target_compile_features(zxkit_sdl_ui PUBLIC cxx_std_23)
target_include_directories(zxkit_sdl_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zxkit_sdl_ui PUBLIC SDL3::SDL3)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)
    target_sources(zxkit_sdl_ui PRIVATE WaylandSurface.cpp)
    target_compile_definitions(zxkit_sdl_ui PRIVATE ZXKIT_SDL_WAYLAND)
    target_link_libraries(zxkit_sdl_ui PRIVATE PkgConfig::WAYLAND_CLIENT)
endif()

add_executable(zx-ui main.cpp Settings.cpp)
target_compile_features(zx-ui PRIVATE cxx_std_26)
target_link_libraries(zx-ui PRIVATE zxkit_sdl_ui ZX::VideoFilters)

if(ZXKIT_INSTALL)
    install(TARGETS zx-ui RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES ${PROJECT_SOURCE_DIR}/tests/fixtures/roms/README.copyright
        DESTINATION ${CMAKE_INSTALL_DATADIR}/zxkit/zx-ui RENAME ROM-NOTICES)
endif()
