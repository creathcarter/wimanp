cmake_minimum_required(VERSION 3.20)
# The version lives in src/core/version.h (also used by the sources and the .rc file).
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/src/core/version.h" WIMANP_VERSION_DEFINES REGEX "^#define WIMANP_VERSION_(MAJOR|MINOR) ")
string(REGEX REPLACE ".*MAJOR ([0-9]+).*MINOR ([0-9]+).*" "\\1.\\2" WIMANP_VERSION "${WIMANP_VERSION_DEFINES}")
project(WimAnp VERSION ${WIMANP_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# WIMANP_STATIC (default ON): one self-contained, statically linked wimanp.exe. FFmpeg
# (minimal, audio-only), SDL3 (trimmed), libopenmpt, HarfBuzz and FreeType (size-optimised)
# are built from source by scripts/build-*.sh; SDL3_ttf, their remaining dependencies and
# the GCC runtime come from MSYS2's static archives. No DLLs are needed beside the exe.
# OFF: link the shared MSYS2 packages instead (much larger; needs ~110 DLLs beside the exe).
option(WIMANP_STATIC "Build one self-contained, statically linked wimanp.exe" ON)

find_package(PkgConfig REQUIRED)
if(WIMANP_STATIC)
  # The dependencies built from source live in third_party/<name>/install (ignored by
  # git). Configuring runs the matching script when one is missing; delete that install
  # folder (or the whole third_party/<name>) to rebuild it after changing a script.
  set(WIMANP_FFMPEG_PREFIX "${CMAKE_SOURCE_DIR}/third_party/ffmpeg/install" CACHE PATH
      "Install prefix of the minimal static FFmpeg (scripts/build-ffmpeg.sh)")
  set(WIMANP_SDL3_PREFIX "${CMAKE_SOURCE_DIR}/third_party/sdl3/install" CACHE PATH
      "Install prefix of the trimmed static SDL3 (scripts/build-sdl3.sh)")
  set(WIMANP_OPENMPT_PREFIX "${CMAKE_SOURCE_DIR}/third_party/openmpt/install" CACHE PATH
      "Install prefix of the size-optimised static libopenmpt (scripts/build-openmpt.sh)")
  set(WIMANP_HARFBUZZ_PREFIX "${CMAKE_SOURCE_DIR}/third_party/harfbuzz/install" CACHE PATH
      "Install prefix of the size-optimised static HarfBuzz (scripts/build-harfbuzz.sh)")
  set(WIMANP_FREETYPE_PREFIX "${CMAKE_SOURCE_DIR}/third_party/freetype/install" CACHE PATH
      "Install prefix of the trimmed static FreeType (scripts/build-freetype.sh)")
  function(wimanp_build_dep script marker)
    if(NOT EXISTS "${marker}")
      find_program(WIMANP_BASH bash HINTS "C:/msys64/usr/bin" REQUIRED)
      message(STATUS "WimAnp: running scripts/${script}, this takes a few minutes")
      execute_process(COMMAND "${WIMANP_BASH}" "${CMAKE_SOURCE_DIR}/scripts/${script}" RESULT_VARIABLE r)
      if(NOT r EQUAL 0 OR NOT EXISTS "${marker}")
        message(FATAL_ERROR "scripts/${script} failed; run it by hand to see why")
      endif()
    endif()
  endfunction()
  wimanp_build_dep(build-ffmpeg.sh "${WIMANP_FFMPEG_PREFIX}/lib/libavformat.a")
  wimanp_build_dep(build-sdl3.sh "${WIMANP_SDL3_PREFIX}/lib/libSDL3.a")
  wimanp_build_dep(build-openmpt.sh "${WIMANP_OPENMPT_PREFIX}/lib/libopenmpt.a")
  wimanp_build_dep(build-harfbuzz.sh "${WIMANP_HARFBUZZ_PREFIX}/lib/libharfbuzz.a")
  wimanp_build_dep(build-freetype.sh "${WIMANP_FREETYPE_PREFIX}/lib/libfreetype.a")
  set(ENV{PKG_CONFIG_PATH} "${WIMANP_FFMPEG_PREFIX}/lib/pkgconfig;${WIMANP_OPENMPT_PREFIX}/lib/pkgconfig")
  pkg_check_modules(FFMPEG REQUIRED libavformat libavcodec libswresample libavutil)
  pkg_check_modules(OPENMPT REQUIRED libopenmpt)
  pkg_check_modules(SDLTTF REQUIRED sdl3-ttf)
  add_library(wimanp_ffmpeg INTERFACE)
  target_include_directories(wimanp_ffmpeg BEFORE INTERFACE ${FFMPEG_STATIC_INCLUDE_DIRS})
  target_link_libraries(wimanp_ffmpeg INTERFACE ${FFMPEG_STATIC_LDFLAGS})
  add_library(wimanp_openmpt INTERFACE)
  target_include_directories(wimanp_openmpt BEFORE INTERFACE "${WIMANP_OPENMPT_PREFIX}/include")
  target_link_directories(wimanp_openmpt BEFORE INTERFACE "${WIMANP_OPENMPT_PREFIX}/lib")
  target_link_libraries(wimanp_openmpt INTERFACE ${OPENMPT_STATIC_LDFLAGS})
  # SDL3_ttf comes from MSYS2's static archive; SDL3, FreeType and HarfBuzz from the
  # builds above, whose headers and library directories are searched first.
  add_library(wimanp_sdl INTERFACE)
  target_include_directories(wimanp_sdl BEFORE INTERFACE "${WIMANP_SDL3_PREFIX}/include")
  target_include_directories(wimanp_sdl INTERFACE ${SDLTTF_STATIC_INCLUDE_DIRS})
  target_link_directories(wimanp_sdl BEFORE INTERFACE
                          "${WIMANP_SDL3_PREFIX}/lib" "${WIMANP_FREETYPE_PREFIX}/lib"
                          "${WIMANP_HARFBUZZ_PREFIX}/lib")
  # FreeType and HarfBuzz reference each other, so resolve the whole set as one group.
  target_link_libraries(wimanp_sdl INTERFACE -Wl,--start-group ${SDLTTF_STATIC_LDFLAGS} -Wl,--end-group)
else()
  pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libswresample libavutil)
  pkg_check_modules(OPENMPT REQUIRED IMPORTED_TARGET libopenmpt)
  find_package(SDL3 REQUIRED CONFIG)
  find_package(SDL3_ttf REQUIRED CONFIG)
  add_library(wimanp_ffmpeg INTERFACE)
  target_link_libraries(wimanp_ffmpeg INTERFACE PkgConfig::FFMPEG)
  add_library(wimanp_openmpt INTERFACE)
  target_link_libraries(wimanp_openmpt INTERFACE PkgConfig::OPENMPT)
  add_library(wimanp_sdl INTERFACE)
  target_link_libraries(wimanp_sdl INTERFACE SDL3_ttf::SDL3_ttf SDL3::SDL3)
endif()

# ---------------------------------------------------------------- core library
# Playback, decoding, playlist and settings. No UI and no OS-specific calls.
add_library(wimanp_core STATIC
  src/core/util.cpp
  src/core/playlist.cpp
  src/core/playlist_io.cpp
  src/core/settings.cpp
  src/core/decoder.cpp
  src/core/decoder_ffmpeg.cpp
  src/core/decoder_openmpt.cpp
  src/core/player.cpp
  src/core/spectrum.cpp
  src/core/metadata_loader.cpp
  src/core/miniaudio_impl.c
)
target_include_directories(wimanp_core PUBLIC src third_party/miniaudio)
target_compile_definitions(wimanp_core PUBLIC
  MA_NO_DECODING MA_NO_ENCODING MA_NO_GENERATION MA_NO_RESOURCE_MANAGER MA_NO_NODE_GRAPH MA_NO_ENGINE)
target_link_libraries(wimanp_core PUBLIC wimanp_ffmpeg wimanp_openmpt)
if(NOT WIN32)
  find_package(Threads REQUIRED)
  target_link_libraries(wimanp_core PUBLIC Threads::Threads ${CMAKE_DL_LIBS} m)
endif()
target_compile_options(wimanp_core PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra -Wno-unused-parameter>)

# ---------------------------------------------------------------- application
set(WIMANP_UI_SOURCES
  src/ui/main.cpp
  src/ui/app.cpp
  src/ui/app_input.cpp
  src/ui/app_options.cpp
  src/ui/app_panels.cpp
  src/ui/gfx.cpp
)
if(WIN32)
  enable_language(RC)
  set(WIMANP_PLATFORM_SOURCES src/platform/platform_win.cpp res/wimanp.rc)
  set_source_files_properties(res/wimanp.rc PROPERTIES
                              OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/assets/icons/wimanp.ico;${CMAKE_SOURCE_DIR}/src/core/version.h")
else()
  set(WIMANP_PLATFORM_SOURCES src/platform/platform_stub.cpp)
endif()

add_executable(wimanp WIN32 ${WIMANP_UI_SOURCES} ${WIMANP_PLATFORM_SOURCES})
target_link_libraries(wimanp PRIVATE wimanp_core wimanp_sdl)
target_compile_options(wimanp PRIVATE -Wall -Wextra -Wno-unused-parameter)
if(WIMANP_STATIC)
  # Everything (GCC runtime and winpthread included) goes into the exe; the code is
  # optimised for size, unused sections are dropped and, in Release, symbols are stripped.
  target_compile_options(wimanp_core PRIVATE $<$<CONFIG:Release>:-Os>)
  target_compile_options(wimanp PRIVATE $<$<CONFIG:Release>:-Os>)
  target_link_options(wimanp PRIVATE -static -static-libgcc -static-libstdc++ -Wl,--gc-sections
                      $<$<CONFIG:Release,MinSizeRel>:-s>)
endif()
if(WIN32)
  target_compile_definitions(wimanp PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(wimanp PRIVATE shell32 user32 advapi32 ole32 uuid)
endif()

# ---------------------------------------------------------------- runtime files
# Copy the font, its licence, the icon and the text logo beside the executable, plus every
# non-system DLL the executable depends on, so it runs from the output folder.
add_custom_command(TARGET wimanp POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          ${CMAKE_SOURCE_DIR}/assets/fonts/NotoSans-Regular.ttf
          ${CMAKE_SOURCE_DIR}/assets/fonts/OFL.txt
          ${CMAKE_SOURCE_DIR}/assets/icons/wimanp.png
          ${CMAKE_SOURCE_DIR}/assets/icons/wimanp.ico
          ${CMAKE_SOURCE_DIR}/assets/icons/logo_text.png
          $<TARGET_FILE_DIR:wimanp>
  VERBATIM)
if(WIN32)
  get_filename_component(WIMANP_TOOLCHAIN_BIN "${CMAKE_CXX_COMPILER}" DIRECTORY)
  find_program(WIMANP_OBJDUMP NAMES objdump HINTS "${WIMANP_TOOLCHAIN_BIN}")
  add_custom_command(TARGET wimanp POST_BUILD
    COMMAND ${CMAKE_COMMAND}
            -DEXE=$<TARGET_FILE:wimanp>
            -DDEST=$<TARGET_FILE_DIR:wimanp>
            -DSEARCH_DIR=${WIMANP_TOOLCHAIN_BIN}
            -DOBJDUMP=${WIMANP_OBJDUMP}
            -P ${CMAKE_SOURCE_DIR}/cmake/copy_runtime_dlls.cmake
    VERBATIM)
endif()
