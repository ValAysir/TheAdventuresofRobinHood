cmake_minimum_required(VERSION 3.16)
project(robinhood_port VERSION 0.1.0 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(RH_FETCH_SDL2 "Download and build SDL2 if it is not installed" ON)

# Prefer an installed SDL2 (vcpkg, distro package, SDL2_DIR), else fetch it.
# 2.0.12 is the first with SDL_SetTextureScaleMode.
find_package(SDL2 2.0.12 CONFIG QUIET)
if(NOT SDL2_FOUND AND RH_FETCH_SDL2)
  # An install without a CMake version file can't be checked, so it isn't used.
  message(STATUS "SDL2 2.0.12 or newer not found (nor is an install with no CMake version file used) - "
                 "fetching release-2.30.10 from GitHub")
  include(FetchContent)
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  set(SDL_TEST OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(SDL2
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG release-2.30.10
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(SDL2)
elseif(NOT SDL2_FOUND)
  message(FATAL_ERROR "SDL2 2.0.12 or newer not found. An install with no CMake version file "
                      "(sdl2-config-version.cmake) counts as not found. Install one or enable RH_FETCH_SDL2.")
endif()
if(TARGET SDL2::SDL2-static)
  set(RH_SDL2 SDL2::SDL2-static)
else()
  set(RH_SDL2 SDL2::SDL2)
endif()

# Recompiled original game logic. Generated from your ISOVGA.EXE by
# tools/recomp.py (see docs/RECOMP.md); it is a derivative of the original
# program, so it is not committed. Regenerate with -DRH_REGENERATE=ON.
option(RH_REGENERATE "Regenerate src/generated from ISOVGA.EXE (needs Python 3 + capstone)" OFF)
set(RH_ISOVGA_EXE "${CMAKE_SOURCE_DIR}/../the-adventures-of-robin-hood/ISOVGA.EXE" CACHE FILEPATH "Original ISOVGA.EXE")
if(RH_REGENERATE OR NOT EXISTS "${CMAKE_SOURCE_DIR}/src/generated/recomp_funcs.h")
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  message(STATUS "Recompiling ${RH_ISOVGA_EXE}")
  execute_process(
    COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tools/recomp.py ${RH_ISOVGA_EXE}
            ${CMAKE_SOURCE_DIR}/tools/isovga_dispatch_entries.txt ${CMAKE_SOURCE_DIR}/src/generated
            --hooks 4cc5,6331
    RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "Recompilation failed (pip install capstone?)")
  endif()
endif()
if(RH_REGENERATE OR NOT EXISTS "${CMAKE_SOURCE_DIR}/src/generated/recomp_adlibovl_funcs.h")
  get_filename_component(RH_DATA_DIR "${RH_ISOVGA_EXE}" DIRECTORY)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  execute_process(COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tools/recomp.py ${RH_DATA_DIR}/ADLIB.OVL -
                          ${CMAKE_SOURCE_DIR}/src/generated --module adlibovl --extra-entries 0 RESULT_VARIABLE rc1)
  execute_process(COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tools/recomp.py ${RH_DATA_DIR}/ADLIB.BIN -
                          ${CMAKE_SOURCE_DIR}/src/generated --module adlibbin --extra-entries 0
                          --computed 1d71=1d74,1d76,1d78,1d7a,1d7c,1d7e,1d80,1d82,1d84,1d86,1d88,1d8a,1d8c
                  RESULT_VARIABLE rc2)
  if(NOT rc1 EQUAL 0 OR NOT rc2 EQUAL 0)
    message(FATAL_ERROR "Recompiling the AdLib driver failed")
  endif()
endif()

# ymfm (BSD-3-Clause) emulates the AdLib's YM3812.
include(FetchContent)
FetchContent_Declare(ymfm
  GIT_REPOSITORY https://github.com/aaronsgiles/ymfm.git
  GIT_TAG 7c14828549bcfc0fde5347aa32518eb25386d68b)
FetchContent_GetProperties(ymfm)
if(NOT ymfm_POPULATED)
  FetchContent_Populate(ymfm)
endif()
add_library(ymfm STATIC
  ${ymfm_SOURCE_DIR}/src/ymfm_opl.cpp ${ymfm_SOURCE_DIR}/src/ymfm_adpcm.cpp
  ${ymfm_SOURCE_DIR}/src/ymfm_pcm.cpp ${ymfm_SOURCE_DIR}/src/ymfm_misc.cpp)
target_include_directories(ymfm PUBLIC ${ymfm_SOURCE_DIR}/src)
set_target_properties(ymfm PROPERTIES CXX_STANDARD 17)

file(GLOB RH_GENERATED CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/generated/*.cpp)

# The recompiled game and the machine it runs in; the scenedraw test runs it too.
add_library(rh_machine STATIC
  src/assets.cpp
  src/saves.cpp
  src/recomp/cpu.cpp
  src/recomp/machine.cpp
  src/recomp/exepack.cpp
  src/audio/opl.cpp
  ${RH_GENERATED})
target_include_directories(rh_machine PUBLIC src src/generated)
target_link_libraries(rh_machine PUBLIC ymfm ${RH_SDL2})
if(MSVC)
  target_compile_options(rh_machine PRIVATE /W4 /permissive-)
  # Windows' default 1 MB stack is small for the recompiled code; match Linux.
  target_link_options(rh_machine INTERFACE /STACK:8388608)
  set_source_files_properties(${RH_GENERATED} PROPERTIES COMPILE_OPTIONS "/W0;/bigobj")
else()
  target_compile_options(rh_machine PRIVATE -Wall -Wextra)
  if(MINGW)
    target_link_options(rh_machine INTERFACE -Wl,--stack,8388608)
  endif()
  set_source_files_properties(${RH_GENERATED} PROPERTIES COMPILE_OPTIONS "-w")
endif()

add_executable(robinhood
  src/main.cpp
  src/rules.cpp
  src/video.cpp
  src/input.cpp
  src/iso.cpp
  src/game.cpp
  src/original.cpp
  src/controller.cpp
  src/padmap.cpp
  src/hud.cpp
  src/hud_input.cpp
  src/gamepointer.cpp
  src/mousehand.cpp
  src/panelstate.cpp
  src/savemenu.cpp
  src/calendar.cpp
  src/widescreen.cpp
  src/scene.cpp
  src/glide.cpp
  src/scenedraw.cpp
  src/artpack.cpp
  src/artcache.cpp
  src/uifont.cpp
  src/uiart.cpp
  src/uilist.cpp
  src/uipanel.cpp
  src/speech.cpp
  src/storypicture.cpp
  src/uispeech.cpp
  src/uiwindows.cpp
  src/uistatus.cpp
  src/pendingsaves.cpp
  src/uidraw.cpp
  src/uilayer.cpp
  src/report.cpp)
if(TARGET SDL2::SDL2main)
  target_link_libraries(robinhood PRIVATE SDL2::SDL2main)
endif()
target_link_libraries(robinhood PRIVATE rh_machine)

if(MSVC)
  target_compile_options(robinhood PRIVATE /W4 /permissive-)
  if(TARGET SDL2::SDL2main)
    set_target_properties(robinhood PROPERTIES WIN32_EXECUTABLE ON)
  endif()
else()
  target_compile_options(robinhood PRIVATE -Wall -Wextra)
endif()

# Tests (need the original data files): ctest -C Release
enable_testing()
add_executable(sprite_centring_test tests/sprite_centring_test.cpp src/widescreen.cpp src/assets.cpp)
target_include_directories(sprite_centring_test PRIVATE src src/generated)
target_link_libraries(sprite_centring_test PRIVATE ${RH_SDL2})
get_filename_component(RH_TEST_DATA "${RH_ISOVGA_EXE}" DIRECTORY)
add_test(NAME sprite_centring COMMAND sprite_centring_test "${RH_TEST_DATA}" 0 40)

add_executable(scene_test tests/scene_test.cpp src/scene.cpp src/widescreen.cpp src/assets.cpp)
target_include_directories(scene_test PRIVATE src src/generated)
target_link_libraries(scene_test PRIVATE ${RH_SDL2})
add_test(NAME scene COMMAND scene_test "${RH_TEST_DATA}")
set_tests_properties(scene PROPERTIES TIMEOUT 60)

add_executable(scenedraw_test tests/scenedraw_test.cpp src/scenedraw.cpp src/glide.cpp src/scene.cpp src/widescreen.cpp
  src/gamepointer.cpp src/artpack.cpp src/artcache.cpp src/video.cpp src/report.cpp)
target_link_libraries(scenedraw_test PRIVATE rh_machine)
if(NOT MSVC)
  target_compile_options(scenedraw_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME scenedraw COMMAND scenedraw_test "${RH_TEST_DATA}")
set_tests_properties(scenedraw PROPERTIES TIMEOUT 120)

add_executable(opening_test tests/opening_test.cpp src/controller.cpp src/padmap.cpp)
target_link_libraries(opening_test PRIVATE rh_machine)
if(NOT MSVC)
  target_compile_options(opening_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME opening COMMAND opening_test "${RH_TEST_DATA}")
set_tests_properties(opening PROPERTIES TIMEOUT 120)

add_executable(pace_test tests/pace_test.cpp src/controller.cpp src/padmap.cpp src/glide.cpp src/scene.cpp
  src/widescreen.cpp)
target_link_libraries(pace_test PRIVATE rh_machine)
if(NOT MSVC)
  target_compile_options(pace_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME pace COMMAND pace_test "${RH_TEST_DATA}")
set_tests_properties(pace PROPERTIES TIMEOUT 300)

add_executable(handover_test tests/handover_test.cpp)
target_link_libraries(handover_test PRIVATE rh_machine)
if(NOT MSVC)
  target_compile_options(handover_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME handover COMMAND handover_test "${RH_TEST_DATA}")
set_tests_properties(handover PROPERTIES TIMEOUT 120)

add_executable(artpack_test tests/artpack_test.cpp src/artpack.cpp)
target_include_directories(artpack_test PRIVATE src)
target_link_libraries(artpack_test PRIVATE ${RH_SDL2})
if(NOT MSVC)
  target_compile_options(artpack_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME artpack COMMAND artpack_test)

add_executable(ui_test tests/ui_test.cpp src/uifont.cpp src/uiart.cpp src/uilist.cpp src/uidraw.cpp src/artpack.cpp
  src/calendar.cpp)
target_include_directories(ui_test PRIVATE src)
target_link_libraries(ui_test PRIVATE ${RH_SDL2})
if(NOT MSVC)
  target_compile_options(ui_test PRIVATE -Wall -Wextra)
endif()
# The typeface isn't in the repository. The checks that need it are skipped without
# one: put it in a pack beside this folder, or set RH_UI_FONT to a TrueType file.
set(RH_UI_FONT "" CACHE FILEPATH "TrueType font for ui_test (default: the art pack's, or the mock-ups')")
set(RH_TEST_FONT "${RH_UI_FONT}")
foreach(font "${CMAKE_SOURCE_DIR}/../hd/ui/font.ttf" "${CMAKE_SOURCE_DIR}/../hd-ui/source/grenze-latin-600-normal.ttf")
  if(NOT RH_TEST_FONT AND EXISTS "${font}")
    set(RH_TEST_FONT "${font}")
  endif()
endforeach()
add_test(NAME ui COMMAND ui_test "${RH_TEST_FONT}")
set_tests_properties(ui PROPERTIES TIMEOUT 60)

add_executable(uilayer_test tests/uilayer_test.cpp src/uilayer.cpp src/uiwindows.cpp src/saves.cpp src/uistatus.cpp
  src/uifont.cpp src/uiart.cpp src/uilist.cpp src/uipanel.cpp src/uispeech.cpp
  src/uidraw.cpp src/artpack.cpp src/artcache.cpp src/calendar.cpp src/savemenu.cpp src/scenedraw.cpp src/glide.cpp
  src/scene.cpp src/widescreen.cpp src/video.cpp src/padmap.cpp)
target_link_libraries(uilayer_test PRIVATE rh_machine)
if(NOT MSVC)
  target_compile_options(uilayer_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME uilayer COMMAND uilayer_test "${RH_TEST_FONT}")
set_tests_properties(uilayer PROPERTIES TIMEOUT 60)

add_executable(artcache_test tests/artcache_test.cpp src/artcache.cpp src/scene.cpp src/widescreen.cpp src/assets.cpp)
target_include_directories(artcache_test PRIVATE src src/generated)
target_link_libraries(artcache_test PRIVATE ${RH_SDL2})
if(NOT MSVC)
  target_compile_options(artcache_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME artcache COMMAND artcache_test)

add_executable(glide_test tests/glide_test.cpp src/glide.cpp src/scene.cpp src/widescreen.cpp src/assets.cpp)
target_include_directories(glide_test PRIVATE src src/generated)
target_link_libraries(glide_test PRIVATE ${RH_SDL2})
add_test(NAME glide COMMAND glide_test)
set_tests_properties(glide PROPERTIES TIMEOUT 60)

add_executable(pacing_test tests/pacing_test.cpp)
target_include_directories(pacing_test PRIVATE src)
add_test(NAME pacing COMMAND pacing_test)

add_executable(window_test tests/window_test.cpp src/video.cpp src/assets.cpp)
target_include_directories(window_test PRIVATE src)
target_link_libraries(window_test PRIVATE ${RH_SDL2})
add_test(NAME window COMMAND window_test)

add_executable(padmap_test tests/padmap_test.cpp src/padmap.cpp)
target_include_directories(padmap_test PRIVATE src)
add_test(NAME padmap COMMAND padmap_test)

add_executable(hud_test tests/hud_test.cpp src/hud.cpp src/padmap.cpp)
target_include_directories(hud_test PRIVATE src src/generated)
add_test(NAME hud COMMAND hud_test)

# The panel's state, the game's pointer and where both are drawn: made up, then in the real game.
add_executable(panel_test tests/panel_test.cpp src/gamepointer.cpp src/mousehand.cpp
  src/panelstate.cpp src/uipanel.cpp src/uilist.cpp
  src/padmap.cpp src/calendar.cpp src/widescreen.cpp)
target_link_libraries(panel_test PRIVATE rh_machine)
if(NOT MSVC)
  target_compile_options(panel_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME panel COMMAND panel_test "${RH_TEST_DATA}")
set_tests_properties(panel PROPERTIES TIMEOUT 120)

add_executable(saves_test tests/saves_test.cpp src/saves.cpp)
target_include_directories(saves_test PRIVATE src)
add_test(NAME saves COMMAND saves_test)

# The status screen, read off the game's: made up, then in the real game.
add_executable(uistatus_test tests/uistatus_test.cpp src/uistatus.cpp src/uilist.cpp src/calendar.cpp
  src/gamepointer.cpp)
target_link_libraries(uistatus_test PRIVATE rh_machine)
if(NOT MSVC)
  target_compile_options(uistatus_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME uistatus COMMAND uistatus_test "${RH_TEST_DATA}")
set_tests_properties(uistatus PROPERTIES TIMEOUT 120)

# What is said, as read from the game's memory, against its own printer; and on the scroll.
add_executable(speech_test tests/speech_test.cpp src/speech.cpp src/storypicture.cpp src/uispeech.cpp src/uilist.cpp src/uifont.cpp
  src/calendar.cpp src/gamepointer.cpp src/scene.cpp src/widescreen.cpp)
target_link_libraries(speech_test PRIVATE rh_machine)
if(NOT MSVC)
  target_compile_options(speech_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME speech COMMAND speech_test "${RH_TEST_DATA}" "${RH_TEST_FONT}")
set_tests_properties(speech PROPERTIES TIMEOUT 180)

# Saves that wait for the game's safe point: how it is led there; made up, then in the real game.
add_executable(pendingsaves_test tests/pendingsaves_test.cpp src/pendingsaves.cpp src/uistatus.cpp src/uilist.cpp
  src/calendar.cpp src/gamepointer.cpp)
target_link_libraries(pendingsaves_test PRIVATE rh_machine)
if(NOT MSVC)
  target_compile_options(pendingsaves_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME pendingsaves COMMAND pendingsaves_test "${RH_TEST_DATA}")
set_tests_properties(pendingsaves PROPERTIES TIMEOUT 60)

add_executable(uiwindows_test tests/uiwindows_test.cpp src/uiwindows.cpp src/uilist.cpp src/uifont.cpp src/savemenu.cpp
  src/saves.cpp src/calendar.cpp)
target_include_directories(uiwindows_test PRIVATE src)
if(NOT MSVC)
  target_compile_options(uiwindows_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME uiwindows COMMAND uiwindows_test "${RH_TEST_FONT}")

add_executable(savemenu_test tests/savemenu_test.cpp src/savemenu.cpp src/saves.cpp src/calendar.cpp)
target_include_directories(savemenu_test PRIVATE src src/generated)
add_test(NAME savemenu COMMAND savemenu_test)

add_executable(calendar_test tests/calendar_test.cpp src/calendar.cpp)
target_include_directories(calendar_test PRIVATE src)
add_test(NAME calendar COMMAND calendar_test)
