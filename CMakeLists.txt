cmake_minimum_required(VERSION 3.16)
project(openTIT LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Debug)
endif()

file(GLOB_RECURSE OPENTIT_SOURCES CONFIGURE_DEPENDS
  ${CMAKE_SOURCE_DIR}/src/*.cpp)

# The parts of the platform layer that use SDL and OpenGL are compiled on
# their own (see opentit_pc below).
set(OPENTIT_PC_SOURCES ${OPENTIT_SOURCES})
list(FILTER OPENTIT_PC_SOURCES INCLUDE REGEX "/src/(platform/sdl/|agl/gpu/gl/|platform/Headless\\.cpp)")
list(REMOVE_ITEM OPENTIT_SOURCES ${OPENTIT_PC_SOURCES})

add_executable(opentit ${OPENTIT_SOURCES})
target_include_directories(opentit PRIVATE ${CMAKE_SOURCE_DIR}/src)

find_package(Threads REQUIRED)
target_link_libraries(opentit PRIVATE Threads::Threads)

# Window, input, sound output and the OpenGL renderer need SDL2 (2.0.14 or
# later). Without it the game still builds and runs headless on the null GPU
# device. OpenGL itself is looked up at run time through SDL.
option(OPENTIT_WITH_SDL "Build the SDL2 window/input/audio layer and the OpenGL renderer" ON)
option(OPENTIT_FETCH_SDL "Download and build SDL2 when it is not installed" ${WIN32})
if(OPENTIT_WITH_SDL)
  find_package(SDL2 2.0.14 CONFIG QUIET)
  if(NOT SDL2_FOUND AND OPENTIT_FETCH_SDL)
    include(FetchContent)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(SDL2 GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
                         GIT_TAG release-2.30.0 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(SDL2)
  endif()
  if(TARGET SDL2::SDL2)
    set(OPENTIT_SDL_TARGET SDL2::SDL2)
  elseif(TARGET SDL2::SDL2-static)
    set(OPENTIT_SDL_TARGET SDL2::SDL2-static)
  endif()
endif()
# These files are the only ones that see SDL.
add_library(opentit_pc OBJECT ${OPENTIT_PC_SOURCES})
target_include_directories(opentit_pc PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_sources(opentit PRIVATE $<TARGET_OBJECTS:opentit_pc>)
if(OPENTIT_SDL_TARGET)
  target_link_libraries(opentit_pc PRIVATE ${OPENTIT_SDL_TARGET})
  # The game has its own main().
  target_compile_definitions(opentit_pc PRIVATE OPENTIT_HAS_SDL SDL_MAIN_HANDLED)
  target_link_libraries(opentit PRIVATE $<LINK_ONLY:${OPENTIT_SDL_TARGET}>)
  message(STATUS "openTIT: SDL2 window, input, sound and OpenGL renderer enabled")
else()
  message(STATUS "openTIT: SDL2 not found, building the headless version only")
endif()

if(MSVC)
  target_compile_options(opentit PRIVATE /W4 /permissive- /utf-8)
  target_compile_definitions(opentit PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
  target_compile_options(opentit_pc PRIVATE /W4 /permissive- /utf-8)
  target_compile_definitions(opentit_pc PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
else()
  target_compile_options(opentit PRIVATE -Wall -Wextra -Wno-unused-parameter)
  target_compile_options(opentit_pc PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()
