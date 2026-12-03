cmake_minimum_required(VERSION 3.24)
project(kaido_native LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# SDL3 is static, so the exe needs no DLL next to it.
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)

include(FetchContent)
find_package(SDL3 CONFIG QUIET)
if(NOT SDL3_FOUND)
    # Pinned tag, verified with: git ls-remote --tags https://github.com/libsdl-org/SDL release-3.4.12
    FetchContent_Declare(SDL3
        GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
        GIT_TAG release-3.4.12
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(SDL3)
endif()

if(TARGET SDL3::SDL3-static)
    set(KAIDO_SDL_TARGET SDL3::SDL3-static)
else()
    set(KAIDO_SDL_TARGET SDL3::SDL3)
endif()

add_executable(kaido_native
    src/main.cpp
    src/platform/options.cpp
    src/vfs/folder_source.cpp
    src/vfs/iso_source.cpp
    src/vfs/game_source.cpp
    src/render/renderer.cpp
    src/formats/toc.cpp
    src/formats/nrv2e.cpp
    src/formats/tim2.cpp
    src/scenes/test_scene.cpp
    src/scenes/boot_timeline.cpp
    src/scenes/boot_scene.cpp
    src/scenes/load_scene.cpp
    src/ui/gs_memory.cpp
    src/ui/ui_resource.cpp
    src/ui/gs_draw.cpp
)
target_include_directories(kaido_native PRIVATE src)
target_link_libraries(kaido_native PRIVATE ${KAIDO_SDL_TARGET})

if(MSVC)
    target_compile_options(kaido_native PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(kaido_native PRIVATE -Wall -Wextra)
endif()
