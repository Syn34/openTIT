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

# The log names the commit the program was built from. Give it by hand for sources without
# their Git folder.
set(OPENTIT_COMMIT "" CACHE STRING "Commit named in the log (empty: ask Git)")
add_custom_target(opentit_commit
  COMMAND ${CMAKE_COMMAND} -DSOURCE_DIR=${CMAKE_SOURCE_DIR} -DOUTPUT=${CMAKE_BINARY_DIR}/generated/opentit_commit.h
          -DCOMMIT=${OPENTIT_COMMIT} -P ${CMAKE_SOURCE_DIR}/tools/build_commit.cmake
  BYPRODUCTS ${CMAKE_BINARY_DIR}/generated/opentit_commit.h)
add_dependencies(opentit opentit_commit)
target_include_directories(opentit PRIVATE ${CMAKE_BINARY_DIR}/generated)

# minimp3 (third_party/minimp3) decodes MP3 sound data; only this file sees it.
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/middleware/audio/SndMp3.cpp PROPERTIES
                            INCLUDE_DIRECTORIES ${CMAKE_SOURCE_DIR}/third_party)

find_package(Threads REQUIRED)
target_link_libraries(opentit PRIVATE Threads::Threads)
if(WIN32)
  target_link_libraries(opentit PRIVATE ws2_32 shell32)
  # A window program (no console window; the log goes to a file) with a manifest that makes
  # UTF-8 the code page and allows long paths.
  set_target_properties(opentit PROPERTIES WIN32_EXECUTABLE ON OUTPUT_NAME sly4)
  enable_language(RC)
  target_sources(opentit PRIVATE ${CMAKE_SOURCE_DIR}/src/platform/windows/opentit.rc)
  if(MSVC)
    target_link_options(opentit PRIVATE /ENTRY:mainCRTStartup /MANIFEST:NO)
  endif()
  if(MINGW)
    # One file to hand around: no libstdc++ / winpthread DLLs next to it.
    target_link_options(opentit PRIVATE -static)
  endif()
endif()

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
  if(WIN32)
    # Windows looks for the DLL next to the program.
    get_target_property(OPENTIT_SDL_TYPE ${OPENTIT_SDL_TARGET} TYPE)
    if(OPENTIT_SDL_TYPE STREQUAL "SHARED_LIBRARY")
      add_custom_command(TARGET opentit POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
                         $<TARGET_FILE:${OPENTIT_SDL_TARGET}> $<TARGET_FILE_DIR:opentit>)
    endif()
  endif()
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
  # The game looks at some data through several types, which optimised builds must allow for.
  foreach(target opentit opentit_pc)
    target_compile_options(${target} PRIVATE $<$<NOT:$<CONFIG:Debug>>:-fno-strict-aliasing>)
  endforeach()
endif()
