cmake_minimum_required(VERSION 3.24)
project(albw_recomp VERSION 0.9.10 LANGUAGES C CXX)

# Where the in-game updater looks for new releases (owner/repository on GitHub).
set(ALBW_UPDATE_REPO "LinkFarore/ALBW-PC-Recomp" CACHE STRING "GitHub repository the updater checks")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# Generated C++ from tools/recomp (never committed: it is derived from the game).
set(ALBW_GENERATED_DIR "" CACHE PATH "Directory holding the generated whole-AOT C++ (USA)")
set(ALBW_GENERATED_DIR_EUR "" CACHE PATH "Generated C++ for the European version (optional)")
set(ALBW_GENERATED_DIR_KOR "" CACHE PATH "Generated C++ for the Korean version (optional)")
set(ALBW_GENERATED_DIR_JPN "" CACHE PATH "Generated C++ for the Japanese version (optional)")
set(ALBW_GENERATED_OPT "-O0" CACHE STRING "Optimisation level for generated code (-O0 for fast dev builds)")

find_package(nlohmann_json QUIET)
if(NOT nlohmann_json_FOUND)
  # Cross builds: nlohmann/json is header-only; use a copy of the build
  # machine's headers (NLOHMANN_JSON_INCLUDE_DIR holds nlohmann/json.hpp).
  set(NLOHMANN_JSON_INCLUDE_DIR "/usr/include" CACHE PATH "Directory containing nlohmann/json.hpp")
  file(COPY ${NLOHMANN_JSON_INCLUDE_DIR}/nlohmann DESTINATION ${CMAKE_BINARY_DIR}/third_party/include)
  add_library(nlohmann_json INTERFACE)
  target_include_directories(nlohmann_json INTERFACE ${CMAKE_BINARY_DIR}/third_party/include)
  add_library(nlohmann_json::nlohmann_json ALIAS nlohmann_json)
endif()
option(ALBW_BUILD_DIFFTEST "Build the Unicorn differential tester (development only)" ON)
if(ALBW_BUILD_DIFFTEST)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(UNICORN REQUIRED IMPORTED_TARGET unicorn)
endif()
if(WIN32)
  set(ALBW_SYSTEM_LIBS)
else()
  set(ALBW_SYSTEM_LIBS pthread dl)
endif()

# Exact guest floating point: no fast-math, no FMA contraction.
set(ALBW_GUEST_FLAGS -fno-fast-math -ffp-contract=off -fno-strict-aliasing)

# ---- A32 support (guest state, exact VFP) ---------------------------------
add_library(albw_a32 STATIC
  runtime/recomp/a32_runtime.cpp
  runtime/recomp/a32_vfp_binary64.cpp
  runtime/recomp/a32_vfp_transport.cpp
  runtime/ctr/oot3d_native_a32_vfp_ops.cpp)
target_include_directories(albw_a32 PUBLIC runtime runtime/recomp runtime/ctr)
target_compile_options(albw_a32 PRIVATE ${ALBW_GUEST_FLAGS})

# ---- CTR process + host services (from TriAevum) ---------------------------
add_library(albw_ctr STATIC
  runtime/ctr/oot3d_native_a32_memory.cpp
  runtime/ctr/oot3d_native_a32_memory_bus_defaults.cpp
  runtime/ctr/oot3d_native_a32_process.cpp
  runtime/ctr/oot3d_native_a32_process_image.cpp
  runtime/ctr/oot3d_native_whole_aot_runtime.cpp
  runtime/ctr/oot3d_native_a32_ctr_host.cpp
  runtime/ctr/oot3d_native_a32_ctr_host_dsp.cpp
  runtime/ctr/oot3d_native_a32_ctr_host_fs.cpp
  runtime/ctr/oot3d_native_a32_ctr_host_gsp.cpp
  runtime/ctr/oot3d_native_a32_ctr_host_hid.cpp
  runtime/ctr/oot3d_native_a32_ctr_host_state.cpp
  runtime/ctr/oot3d_native_a32_ctr_host_system.cpp
  runtime/ctr/pica/oot3d_native_pica_frontend.cpp
  runtime/ctr/pica/oot3d_native_pica_transfer.cpp
  runtime/ctr/pica/oot3d_native_pica_draw_state.cpp
  runtime/ctr/oot3d_native_pica_submission.cpp
  runtime/ctr/oot3d_native_pica_a32_memory_view.cpp
  runtime/albw/albw_thumb.cpp
  runtime/albw/albw_services.cpp
  runtime/albw/albw_applets.cpp
  runtime/albw/albw_svcs.cpp)
target_include_directories(albw_ctr PUBLIC runtime runtime/ctr runtime/ctr/pica runtime/include runtime/albw)
target_compile_definitions(albw_ctr PUBLIC OOT3D_WHOLE_AOT_PRODUCT_MODE=1)
target_link_libraries(albw_ctr PUBLIC albw_a32 nlohmann_json::nlohmann_json)

# ---- Audio: DSP HLE (TriAevum, GPL-3.0+) over Azahar's audio_core HLE
# mixer/source code (GPL-2.0-or-later, vendored by TriAevum) -------------------
add_library(albw_audio STATIC
  runtime/ctr/oot3d_native_a32_dsp_hle.cpp
  runtime/ctr/oot3d_native_a32_dsp_memory_adapter.cpp
  runtime/azahar_audio/audio_core/codec.cpp
  runtime/azahar_audio/audio_core/interpolate.cpp
  runtime/azahar_audio/audio_core/hle/filter.cpp
  runtime/azahar_audio/audio_core/hle/mixers.cpp
  runtime/azahar_audio/audio_core/hle/source.cpp)
target_include_directories(albw_audio PRIVATE runtime/azahar_audio)
target_include_directories(albw_audio PUBLIC runtime/ctr)
target_link_libraries(albw_audio PUBLIC albw_ctr)

# ---- GPU: Azahar video_core (GPL-2.0-or-later) -----------------------------
# Development build: links the video_core/common libraries of an Azahar build
# tree (AZAHAR_SOURCE_DIR / AZAHAR_BUILD_DIR, pinned to 219d743a).
set(AZAHAR_SOURCE_DIR "/root/work/ext/azahar" CACHE PATH "Azahar source tree")
set(AZAHAR_BUILD_DIR "/root/work/ext/azahar/build-lr" CACHE PATH "Azahar build tree")
option(ALBW_AZAHAR_LIBRETRO "The Azahar build tree is a libretro build" ON)
option(ALBW_ENABLE_VULKAN "Build the Vulkan GPU backend (needs an Azahar build with ENABLE_VULKAN)" OFF)
# Dear ImGui (MIT, vendored): the in-game menu.  The core and the Vulkan
# renderer backend; the SDL2 platform backend is built with the game.
set(ALBW_IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/runtime/third_party/imgui)
add_library(albw_imgui STATIC
  ${ALBW_IMGUI_DIR}/imgui.cpp
  ${ALBW_IMGUI_DIR}/imgui_draw.cpp
  ${ALBW_IMGUI_DIR}/imgui_tables.cpp
  ${ALBW_IMGUI_DIR}/imgui_widgets.cpp
  ${ALBW_IMGUI_DIR}/imgui_demo.cpp
  ${ALBW_IMGUI_DIR}/backends/imgui_impl_vulkan.cpp)
target_include_directories(albw_imgui PUBLIC ${ALBW_IMGUI_DIR} ${ALBW_IMGUI_DIR}/backends)
target_include_directories(albw_imgui PRIVATE ${AZAHAR_SOURCE_DIR}/externals/vulkan-headers/include)
# Vulkan functions come from the GPU backend's loader (no vulkan-1 import).
target_compile_definitions(albw_imgui PUBLIC IMGUI_IMPL_VULKAN_NO_PROTOTYPES IMGUI_DISABLE_OBSOLETE_FUNCTIONS IMGUI_DISABLE_DEMO_WINDOWS)
target_compile_options(albw_imgui PRIVATE -w)

add_library(albw_gpu STATIC
  runtime/gpu/albw_gpu_pica.cpp
  runtime/gpu/albw_gpu_software.cpp
  runtime/gpu/azahar_core_shim.cpp
  # Azahar's image loading for texture packs (PNG/DDS) and dumps (PNG).
  ${AZAHAR_SOURCE_DIR}/src/core/frontend/image_interface.cpp
  ${AZAHAR_SOURCE_DIR}/externals/lodepng/lodepng/lodepng.cpp)
target_include_directories(albw_gpu PUBLIC runtime/gpu)
target_include_directories(albw_gpu PRIVATE
  ${AZAHAR_SOURCE_DIR}/src
  ${AZAHAR_BUILD_DIR}/src
  ${AZAHAR_SOURCE_DIR}/externals/fmt/include
  ${AZAHAR_SOURCE_DIR}/externals/boost
  ${AZAHAR_SOURCE_DIR}/externals/microprofile
  ${AZAHAR_SOURCE_DIR}/externals/nihstro/include
  ${AZAHAR_SOURCE_DIR}/externals/xbyak
  ${AZAHAR_SOURCE_DIR}/externals/xxHash
  ${AZAHAR_SOURCE_DIR}/externals/dds-ktx
  ${AZAHAR_SOURCE_DIR}/externals/lodepng/lodepng
  ${AZAHAR_SOURCE_DIR}/externals/dynarmic/externals/robin-map/include
  ${AZAHAR_SOURCE_DIR}/externals/libretro-common/libretro-common/include)
target_compile_definitions(albw_gpu PRIVATE
  BOOST_ALL_NO_LIB BOOST_ASIO_DISABLE_CONCEPTS BOOST_ERROR_CODE_HEADER_ONLY
  BOOST_NO_CXX98_FUNCTION_BASE CITRA_HAS_SSE42 ENABLE_SOFTWARE_RENDERER
  MICROPROFILE_ENABLED=0)
# Headers must see the same configuration the Azahar libraries were built with.
if(ALBW_AZAHAR_LIBRETRO)
  target_compile_definitions(albw_gpu PRIVATE HAVE_LIBRETRO)
endif()
if(ALBW_ENABLE_VULKAN)
  # Newer glslang splits its library in parts.
  set(ALBW_GLSLANG_EXTRA_LIBS)
  foreach(lib glslang/glslang/libMachineIndependent.a glslang/glslang/libGenericCodeGen.a
              glslang/glslang/OSDependent/Windows/libOSDependent.a glslang/glslang/OSDependent/Unix/libOSDependent.a)
    if(EXISTS ${AZAHAR_BUILD_DIR}/externals/${lib})
      list(APPEND ALBW_GLSLANG_EXTRA_LIBS ${AZAHAR_BUILD_DIR}/externals/${lib})
    endif()
  endforeach()
  set(ALBW_AZAHAR_VULKAN_LIBS
    ${AZAHAR_BUILD_DIR}/externals/sirit/sirit/src/libsirit.a
    ${AZAHAR_BUILD_DIR}/externals/glslang/SPIRV/libSPIRV.a
    ${AZAHAR_BUILD_DIR}/externals/glslang/glslang/libglslang.a
    ${ALBW_GLSLANG_EXTRA_LIBS}
    ${AZAHAR_BUILD_DIR}/externals/spirv-tools/source/opt/libSPIRV-Tools-opt.a
    ${AZAHAR_BUILD_DIR}/externals/spirv-tools/source/libSPIRV-Tools.a)
  target_sources(albw_gpu PRIVATE runtime/gpu/albw_gpu_vulkan.cpp)
  target_compile_definitions(albw_gpu PRIVATE ENABLE_VULKAN ALBW_ENABLE_VULKAN)
  target_compile_definitions(albw_gpu INTERFACE ALBW_ENABLE_VULKAN)
  target_include_directories(albw_gpu PRIVATE
    ${AZAHAR_SOURCE_DIR}/externals/vulkan-headers/include
    ${AZAHAR_SOURCE_DIR}/externals/vma/include
    ${AZAHAR_SOURCE_DIR}/externals/sirit/include
    ${AZAHAR_SOURCE_DIR}/externals/glslang
    ${AZAHAR_BUILD_DIR}/src/video_core/host_shaders/include)
endif()
target_compile_options(albw_gpu PRIVATE -msse4.1 -msse4.2 -w)
# The shim defines symbols video_core needs, so they resolve as one group.
target_link_libraries(albw_gpu PUBLIC albw_ctr albw_imgui nlohmann_json::nlohmann_json
  -Wl,--start-group ${CMAKE_BINARY_DIR}/libalbw_gpu.a
  ${AZAHAR_BUILD_DIR}/src/video_core/libvideo_core.a
  ${AZAHAR_BUILD_DIR}/src/common/libcitra_common.a
  ${AZAHAR_BUILD_DIR}/externals/fmt/libfmt.a
  ${AZAHAR_BUILD_DIR}/externals/libboost_serialization.a
  ${AZAHAR_BUILD_DIR}/externals/libboost_iostreams.a
  ${AZAHAR_BUILD_DIR}/externals/xxHash/cmake_unofficial/libxxhash.a
  ${AZAHAR_BUILD_DIR}/externals/libzstd_seekable.a
  ${AZAHAR_BUILD_DIR}/externals/zstd/build/cmake/lib/libzstd.a
  ${AZAHAR_BUILD_DIR}/externals/cryptopp/libcryptopp.a
  ${ALBW_AZAHAR_VULKAN_LIBS}
  -Wl,--end-group
  ${ALBW_SYSTEM_LIBS})

# ---- Generated game code --------------------------------------------------
if(ALBW_GENERATED_DIR)
  # One copy of the recompiled game per region (tools/prepare.py --region R
  # --suffix R), each with its own symbol names; albw_region.cpp picks the one
  # matching the player's dump.
  add_library(albw_game STATIC runtime/albw/albw_region.cpp)
  target_link_libraries(albw_game PUBLIC albw_ctr)
  foreach(region USA EUR KOR JPN)
    if(region STREQUAL "USA")
      set(dir "${ALBW_GENERATED_DIR}")
    else()
      set(dir "${ALBW_GENERATED_DIR_${region}}")
    endif()
    if(NOT dir)
      continue()
    endif()
    string(TOLOWER ${region} key)
    file(GLOB shards CONFIGURE_DEPENDS "${dir}/oot3d_whole_aot_shard_*.cpp")
    add_library(albw_game_${key} OBJECT "${dir}/oot3d_whole_aot_generated.cpp" ${shards})
    target_include_directories(albw_game_${key} PRIVATE "${dir}")
    target_link_libraries(albw_game_${key} PRIVATE albw_ctr)
    # Generated shards are huge (about 4 MB of C++ each).  Exact FP flags are
    # mandatory; the optimisation level is ALBW_GENERATED_OPT.
    target_compile_options(albw_game_${key} PRIVATE ${ALBW_GENERATED_OPT} ${ALBW_GUEST_FLAGS} -w)
    target_sources(albw_game PRIVATE $<TARGET_OBJECTS:albw_game_${key}>)
    target_compile_definitions(albw_game PRIVATE ALBW_REGION_${region})
    message(STATUS "ALBW: ${region} game code from ${dir}")
  endforeach()

  # The text font option's fonts (RocknRoll One, Reggae One; SIL OFL 1.1), embedded.
  add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/embedded/rocknroll_font.inc
    COMMAND ${CMAKE_COMMAND} -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/runtime/third_party/fonts/RocknRollOne-albw.ttf
            -DOUTPUT=${CMAKE_BINARY_DIR}/embedded/rocknroll_font.inc -DNAME=kRocknRollTtf
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_file.cmake
    DEPENDS runtime/third_party/fonts/RocknRollOne-albw.ttf cmake/embed_file.cmake)
  add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/embedded/reggae_font.inc
    COMMAND ${CMAKE_COMMAND} -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/runtime/third_party/fonts/ReggaeOne-albw.ttf
            -DOUTPUT=${CMAKE_BINARY_DIR}/embedded/reggae_font.inc -DNAME=kReggaeTtf
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_file.cmake
    DEPENDS runtime/third_party/fonts/ReggaeOne-albw.ttf cmake/embed_file.cmake)
  add_executable(albw-headless runtime/albw/headless_main.cpp
    runtime/albw/albw_session.cpp runtime/albw/albw_control.cpp runtime/albw/albw_rom.cpp runtime/albw/albw_romfs_patch.cpp runtime/albw/albw_hud_profile.cpp runtime/albw/albw_top_hud.cpp runtime/albw/albw_sound.cpp runtime/albw/albw_text_patch.cpp runtime/albw/albw_keyboard.cpp
    runtime/albw/albw_font.cpp runtime/albw/albw_bflim.cpp runtime/albw/albw_bflyt.cpp runtime/albw/albw_ui_atlas.cpp runtime/albw/albw_ui_draw.cpp runtime/albw/albw_messages.cpp runtime/albw/albw_game_state.cpp runtime/albw/albw_dungeon_map.cpp runtime/albw/albw_byaml.cpp ${CMAKE_BINARY_DIR}/embedded/rocknroll_font.inc ${CMAKE_BINARY_DIR}/embedded/reggae_font.inc
    runtime/albw/albw_compiled_functions.cpp)
  target_include_directories(albw-headless PRIVATE ${CMAKE_BINARY_DIR}/embedded ${ALBW_IMGUI_DIR})
  target_link_libraries(albw-headless PRIVATE albw_game albw_ctr albw_gpu albw_audio)
  target_include_directories(albw-headless PRIVATE ${AZAHAR_SOURCE_DIR}/externals/zstd/lib)

  # The game in a window.
  option(ALBW_BUILD_GAME "Build the windowed game (needs SDL2)" OFF)
  if(ALBW_BUILD_GAME)
    # SDL2: an installed SDL2 (find_package), or the static SDL2 of the Azahar
    # build tree (ALBW_SDL2_FROM_AZAHAR, for cross builds).
    option(ALBW_SDL2_FROM_AZAHAR "Use the static SDL2 built in AZAHAR_BUILD_DIR" OFF)
    if(ALBW_SDL2_FROM_AZAHAR)
      add_library(SDL2::SDL2-static STATIC IMPORTED)
      set_target_properties(SDL2::SDL2-static PROPERTIES
        IMPORTED_LOCATION ${AZAHAR_BUILD_DIR}/externals/sdl2/SDL/libSDL2.a
        INTERFACE_INCLUDE_DIRECTORIES "${AZAHAR_BUILD_DIR}/externals/sdl2/SDL/include-config-release/SDL2;${AZAHAR_BUILD_DIR}/externals/sdl2/SDL/include/SDL2;${AZAHAR_SOURCE_DIR}/externals/sdl2/SDL/include")
      if(WIN32)
        set_property(TARGET SDL2::SDL2-static PROPERTY INTERFACE_LINK_LIBRARIES
          setupapi winmm imm32 version ole32 oleaut32 gdi32 user32 shell32 advapi32 uuid)
      endif()
    else()
      find_package(SDL2 REQUIRED CONFIG)
    endif()
    add_executable(albw runtime/albw/albw_main.cpp runtime/albw/albw_layout.cpp runtime/albw/albw_context.cpp runtime/albw/albw_hud_panes.cpp
  runtime/albw/albw_screen_texts.cpp
      runtime/albw/albw_session.cpp runtime/albw/albw_control.cpp runtime/albw/albw_rom.cpp runtime/albw/albw_romfs_patch.cpp runtime/albw/albw_hud_profile.cpp runtime/albw/albw_top_hud.cpp runtime/albw/albw_sound.cpp runtime/albw/albw_text_patch.cpp runtime/albw/albw_keyboard.cpp
      runtime/albw/albw_font.cpp runtime/albw/albw_bflim.cpp runtime/albw/albw_bflyt.cpp runtime/albw/albw_ui_atlas.cpp runtime/albw/albw_ui_draw.cpp runtime/albw/albw_messages.cpp runtime/albw/albw_game_state.cpp runtime/albw/albw_dungeon_map.cpp runtime/albw/albw_byaml.cpp ${CMAKE_BINARY_DIR}/embedded/rocknroll_font.inc ${CMAKE_BINARY_DIR}/embedded/reggae_font.inc
      runtime/albw/albw_compiled_functions.cpp
      runtime/albw/albw_input.cpp runtime/albw/albw_settings.cpp runtime/albw/albw_menu.cpp runtime/albw/albw_touch.cpp runtime/albw/albw_crashlog.cpp runtime/albw/albw_selftest.cpp runtime/albw/albw_widescreen.cpp runtime/albw/albw_update.cpp runtime/albw/albw_pause.cpp
      ${ALBW_IMGUI_DIR}/backends/imgui_impl_sdl2.cpp
      ${CMAKE_BINARY_DIR}/embedded/menu_font.inc)
    # The menu's font, embedded (runtime/third_party/fonts).
    add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/embedded/menu_font.inc
      COMMAND ${CMAKE_COMMAND} -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/runtime/third_party/fonts/Roboto-Medium.ttf
              -DOUTPUT=${CMAKE_BINARY_DIR}/embedded/menu_font.inc -DNAME=kMenuFont
              -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_file.cmake
      DEPENDS runtime/third_party/fonts/Roboto-Medium.ttf cmake/embed_file.cmake)
    target_include_directories(albw PRIVATE ${CMAKE_BINARY_DIR}/embedded ${AZAHAR_SOURCE_DIR}/externals/lodepng/lodepng
                               ${AZAHAR_SOURCE_DIR}/externals/cryptopp/include)
    target_link_libraries(albw PRIVATE albw_game albw_ctr albw_gpu albw_audio SDL2::SDL2-static)
    target_compile_definitions(albw PRIVATE SDL_MAIN_HANDLED ALBW_VERSION="${PROJECT_VERSION}"
                               ALBW_UPDATE_REPO="${ALBW_UPDATE_REPO}")
    # Hooks only the port's own tests use (a local update feed...); never in
    # a release.
    option(ALBW_TEST_HOOKS "Build test-only hooks into the game (not for releases)" OFF)
    if(ALBW_TEST_HOOKS)
      target_compile_definitions(albw PRIVATE ALBW_TEST_HOOKS=1)
    endif()
    if(WIN32)
      # No console window (messages go to albw.log; --console opens one), the
      # icon and the version information.
      enable_language(RC)
      set(ALBW_ICON ${CMAKE_CURRENT_SOURCE_DIR}/packaging/icon/albw.ico)
      configure_file(packaging/albw.rc.in ${CMAKE_BINARY_DIR}/albw.rc @ONLY)
      target_sources(albw PRIVATE ${CMAKE_BINARY_DIR}/albw.rc)
      target_link_options(albw PRIVATE -mwindows)
      target_link_libraries(albw PRIVATE winhttp)  # the updater
    else()
      # The C++ runtime built in, so the program doesn't need the system's
      # newest libstdc++ (glibc still sets the oldest distribution it runs on).
      target_link_options(albw PRIVATE -static-libstdc++ -static-libgcc)
    endif()

    target_include_directories(albw PRIVATE ${AZAHAR_SOURCE_DIR}/externals/zstd/lib)
  endif()

  if(ALBW_BUILD_DIFFTEST)
  add_executable(albw-difftest runtime/albw/difftest_main.cpp
    runtime/albw/albw_compiled_functions.cpp)
  # Unicorn is the reference CPU for this development tool only (its ARM
  # build contains GPL-2.0-only files, so it is never part of the game).
  target_link_libraries(albw-difftest PRIVATE albw_game albw_ctr PkgConfig::UNICORN)
  endif()
endif()
