# Test support library: check.hpp, song.hpp (song-skip convention), make_module.
add_library(modconductor_test_support STATIC support/make_module.cpp)
target_include_directories(modconductor_test_support PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(modconductor_test_support PRIVATE modconductor_warnings)

# modconductor_add_test(<name> SOURCES <src>... [LIBS <lib>...] [NEEDS_SONG])
#
# Builds an executable, links modconductor_test_support plus LIBS, and
# registers it with ctest. Exit code 77 means "skipped" (SKIP_RETURN_CODE).
# NEEDS_SONG marks tests that call require_test_song() (support/song.hpp):
# they read MODCONDUCTOR_TEST_SONG and exit 77 when it is unset, so CI skips
# them. They also get the ctest label "song".
function(modconductor_add_test name)
    cmake_parse_arguments(T "NEEDS_SONG" "" "SOURCES;LIBS" ${ARGN})
    if(NOT T_SOURCES)
        message(FATAL_ERROR "modconductor_add_test(${name}): SOURCES is required")
    endif()
    add_executable(${name} ${T_SOURCES})
    target_link_libraries(${name} PRIVATE modconductor_test_support ${T_LIBS} modconductor_warnings)
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES SKIP_RETURN_CODE 77)
    if(T_NEEDS_SONG)
        set_tests_properties(${name} PROPERTIES LABELS song)
    endif()
endfunction()

# --- Infrastructure --------------------------------------------------------
modconductor_add_test(support_tests SOURCES support_tests.cpp LIBS modconductor_core)

# --- CLI (0.8) -------------------------------------------------------------
modconductor_add_test(cli_tests SOURCES cli_tests.cpp LIBS modconductor_core)

add_test(NAME cli_smoke_version COMMAND modconductor --version)
set_tests_properties(cli_smoke_version PROPERTIES
    PASS_REGULAR_EXPRESSION "^modconductor ${PROJECT_VERSION}")

# modconductor_add_cli_smoke(<name> CODE <exit> REGEX <stdout+stderr regex> [EMPTY_DIR] ARGS ...)
# Runs the executable via tests/cli_smoke.cmake, which checks the exit code and
# the output. EMPTY_DIR appends a fresh empty directory to the arguments. The
# config directory points into the build tree, so no user settings are touched.
function(modconductor_add_cli_smoke name)
    cmake_parse_arguments(S "EMPTY_DIR" "CODE;REGEX" "ARGS" ${ARGN})
    string(REPLACE ";" "|" _args "${S_ARGS}")
    add_test(NAME ${name}
        COMMAND ${CMAKE_COMMAND}
            -DEXE=$<TARGET_FILE:modconductor>
            "-DARGS=${_args}"
            -DEXPECT_CODE=${S_CODE}
            "-DEXPECT_REGEX=${S_REGEX}"
            -DEMPTY_DIR=${S_EMPTY_DIR}
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/${name}.work
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cli_smoke.cmake)
endfunction()

# Runs on CI without an audio device: the scan comes first and exits 1.
modconductor_add_cli_smoke(cli_smoke_empty EMPTY_DIR CODE 1 REGEX "no modules found")
modconductor_add_cli_smoke(cli_smoke_help CODE 0 REGEX "usage: modconductor" ARGS --help)
modconductor_add_cli_smoke(cli_smoke_unknown CODE 2
    REGEX "unknown option '--frobnicate'.*usage: modconductor" ARGS --frobnicate)

get_target_property(_core_links modconductor_core LINK_LIBRARIES)
string(REPLACE ";" "|" _core_links "${_core_links}")
add_test(NAME architecture_check
    COMMAND ${CMAKE_COMMAND}
        -DSOURCE_DIR=${PROJECT_SOURCE_DIR}
        "-DCORE_LINKS=${_core_links}"
        -P ${PROJECT_SOURCE_DIR}/cmake/check_architecture.cmake)

# --- Export (9.1) ----------------------------------------------------------
# export_tests also drives the executable's --export, so it gets its path.
add_executable(export_tests export_tests.cpp)
target_link_libraries(export_tests PRIVATE
    modconductor_test_support modconductor_audio modconductor_warnings)
add_test(NAME export_tests COMMAND export_tests $<TARGET_FILE:modconductor>)
set_tests_properties(export_tests PROPERTIES SKIP_RETURN_CODE 77)
modconductor_add_test(export_song_tests SOURCES export_song_tests.cpp LIBS modconductor_audio NEEDS_SONG)

# --- Stage A2 targets (pre-registered; the owning issues fill the sources) -
modconductor_add_test(player_tests      SOURCES player_tests.cpp      LIBS modconductor_core)
modconductor_add_test(library_tests     SOURCES library_tests.cpp     LIBS modconductor_core)
modconductor_add_test(session_tests     SOURCES session_tests.cpp     LIBS modconductor_core)
modconductor_add_test(settings_tests    SOURCES settings_tests.cpp    LIBS modconductor_core)
modconductor_add_test(quit_signals_tests SOURCES quit_signals_tests.cpp LIBS modconductor_core)
modconductor_add_test(song_info_tests   SOURCES song_info_tests.cpp   LIBS modconductor_core)
modconductor_add_test(effect_text_tests SOURCES effect_text_tests.cpp LIBS modconductor_core)
modconductor_add_test(xmp_art_tests     SOURCES xmp_art_tests.cpp     LIBS modconductor_core)
modconductor_add_test(analysis_tests     SOURCES analysis_tests.cpp     LIBS modconductor_core NEEDS_SONG)
modconductor_add_test(xmp_art_song_tests SOURCES xmp_art_song_tests.cpp LIBS modconductor_core NEEDS_SONG)

# --- Stage B1 1.1: CellGrid, palette, GridNode ------------------------------
modconductor_add_test(cell_grid_tests    SOURCES cell_grid_tests.cpp    LIBS modconductor_ui)
modconductor_add_test(palette_mix_tests  SOURCES palette_mix_tests.cpp  LIBS modconductor_ui)
modconductor_add_test(grid_node_tests    SOURCES grid_node_tests.cpp    LIBS modconductor_ui)
target_compile_definitions(cell_grid_tests PRIVATE
    MODCONDUCTOR_SNAPSHOT_DIR="${PROJECT_SOURCE_DIR}/docs/design/snapshots")
# --- end 1.1 ----------------------------------------------------------------

# --- UI layout (1.2) --------------------------------------------------------
modconductor_add_test(layout_tests SOURCES layout_tests.cpp LIBS modconductor_ui)
target_compile_definitions(layout_tests PRIVATE
    MODCONDUCTOR_SNAPSHOT_DIR="${PROJECT_SOURCE_DIR}/docs/design/snapshots")

# --- Stage B2 1.3: ConductorApp skeleton + stage C stub targets --------------
modconductor_add_test(skeleton_tests        SOURCES skeleton_tests.cpp        LIBS modconductor_ui)
modconductor_add_test(chrome_skeleton_tests SOURCES chrome_skeleton_tests.cpp LIBS modconductor_ui)
modconductor_add_test(input_tests           SOURCES input_tests.cpp           LIBS modconductor_ui)
target_compile_definitions(skeleton_tests PRIVATE
    MODCONDUCTOR_SNAPSHOT_DIR="${PROJECT_SOURCE_DIR}/docs/design/snapshots"
    MODCONDUCTOR_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
target_compile_definitions(chrome_skeleton_tests PRIVATE
    MODCONDUCTOR_SNAPSHOT_DIR="${PROJECT_SOURCE_DIR}/docs/design/snapshots")
# Stage C (pre-registered; the owning issues fill the sources)
modconductor_add_test(playlist_tests      SOURCES playlist_tests.cpp      LIBS modconductor_ui)
modconductor_add_test(now_playing_tests   SOURCES now_playing_tests.cpp   LIBS modconductor_ui)
modconductor_add_test(search_tests        SOURCES search_tests.cpp        LIBS modconductor_core)
modconductor_add_test(text_input_tests    SOURCES text_input_tests.cpp    LIBS modconductor_ui)
modconductor_add_test(song_map_tests      SOURCES song_map_tests.cpp      LIBS modconductor_ui)
modconductor_add_test(song_map_song_tests SOURCES song_map_song_tests.cpp LIBS modconductor_golden NEEDS_SONG)
target_compile_definitions(song_map_song_tests PRIVATE
    MODCONDUCTOR_SNAPSHOT_DIR="${PROJECT_SOURCE_DIR}/docs/design/snapshots")
modconductor_add_test(instruments_tests   SOURCES instruments_tests.cpp   LIBS modconductor_ui)
modconductor_add_test(stage_tests         SOURCES stage_tests.cpp         LIBS modconductor_ui)
modconductor_add_test(pulse_tests         SOURCES pulse_tests.cpp         LIBS modconductor_ui)
modconductor_add_test(log_panel_tests     SOURCES log_panel_tests.cpp     LIBS modconductor_ui)
modconductor_add_test(harmony_tests       SOURCES harmony_tests.cpp       LIBS modconductor_ui)
# --- end 1.3 ----------------------------------------------------------------

# --- Stage C 2.1: playlist panel ---------------------------------------------
target_compile_definitions(playlist_tests PRIVATE
    MODCONDUCTOR_SNAPSHOT_DIR="${PROJECT_SOURCE_DIR}/docs/design/snapshots")

# --- Stage B2 1.4: LiveTracker and EventLog -----------------------------------
modconductor_add_test(log_tests          SOURCES log_tests.cpp          LIBS modconductor_ui)
modconductor_add_test(live_tracker_tests SOURCES live_tracker_tests.cpp LIBS modconductor_ui)
modconductor_add_test(live_tracker_song_tests SOURCES live_tracker_song_tests.cpp LIBS modconductor_ui NEEDS_SONG)
# --- end 1.4 ------------------------------------------------------------------

# --- Stage B2 1.5: golden test harness ---------------------------------------
# golden_selftest needs no song; golden_tests renders the frozen state at 7 sizes
# for 4ch and 18ch (14 ctest cases from one executable, skipped without
# MODCONDUCTOR_TEST_SONG). See tests/golden/README.md.
add_library(modconductor_golden STATIC
    golden/fixture.cpp
    golden/compare.cpp
    golden/masks.cpp)
target_link_libraries(modconductor_golden PUBLIC modconductor_ui modconductor_test_support
    PRIVATE modconductor_warnings)

modconductor_add_test(golden_selftest SOURCES golden/selftest.cpp LIBS modconductor_golden)
target_compile_definitions(golden_selftest PRIVATE
    MODCONDUCTOR_SNAPSHOT_DIR="${PROJECT_SOURCE_DIR}/docs/design/snapshots")

add_executable(golden_tests golden/golden_tests.cpp)
target_link_libraries(golden_tests PRIVATE modconductor_golden modconductor_warnings)
target_compile_definitions(golden_tests PRIVATE
    MODCONDUCTOR_SNAPSHOT_DIR="${PROJECT_SOURCE_DIR}/docs/design/snapshots"
    MODCONDUCTOR_GOLDEN_OUT_DIR="${PROJECT_BINARY_DIR}/golden_out")
# One ctest case per variant and size, named like golden_18ch_96x32_T4 (6.2).
set(_golden_sizes 44x18_T6 64x22_T5 96x32_T4 120x30_T3 140x44_T2 160x48_T1 180x54_T0)
foreach(_variant 4ch 18ch)
    foreach(_case ${_golden_sizes})
        string(REGEX REPLACE "_T[0-9]$" "" _size ${_case})
        add_test(NAME golden_${_variant}_${_case} COMMAND golden_tests ${_variant} ${_size})
        set_tests_properties(golden_${_variant}_${_case} PROPERTIES SKIP_RETURN_CODE 77 LABELS song)
    endforeach()
endforeach()
# --- end 1.5 ----------------------------------------------------------------

# --- Stage C 2.2: now-playing card --------------------------------------------
target_compile_definitions(now_playing_tests PRIVATE
    MODCONDUCTOR_SNAPSHOT_DIR="${PROJECT_SOURCE_DIR}/docs/design/snapshots")

# --- Stage C 5.3: event log panel -------------------------------------------
target_compile_definitions(log_panel_tests PRIVATE
    MODCONDUCTOR_SNAPSHOT_DIR="${PROJECT_SOURCE_DIR}/docs/design/snapshots")

# --- Stage D 6.1: chrome truncation, 256-colour fallback, DEVIATIONS.md --------
modconductor_add_test(chrome_tests  SOURCES chrome_tests.cpp  LIBS modconductor_ui)
modconductor_add_test(palette_tests SOURCES palette_tests.cpp LIBS modconductor_ui)
target_compile_definitions(chrome_tests PRIVATE
    MODCONDUCTOR_SNAPSHOT_DIR="${PROJECT_SOURCE_DIR}/docs/design/snapshots")
# --- end 6.1 ----------------------------------------------------------------

# --- Stage E1 7.1: effect API, registry, chain, built-in effects ---------------
modconductor_add_test(effects_tests SOURCES effects_tests.cpp LIBS modconductor_audio)
# --- end 7.1 ----------------------------------------------------------------

# --- Stage E1 8.0: stem spike (libopenmpt only, no src/ code) ------------------
# One executable, two ctest cases: the generated modules always run, the song
# parts skip without MODCONDUCTOR_TEST_SONG.
modconductor_add_test(stem_spike_tests SOURCES stem_spike_tests.cpp LIBS PkgConfig::OPENMPT)
add_test(NAME stem_spike_song_tests COMMAND stem_spike_tests --song)
set_tests_properties(stem_spike_song_tests PROPERTIES SKIP_RETURN_CODE 77 LABELS song)

# CPU and memory table for the report; not a ctest case.
option(MODCONDUCTOR_BUILD_BENCH "Build the modconductor benchmarks" OFF)
if(MODCONDUCTOR_BUILD_BENCH)
    add_executable(stem_bench bench/stem_bench.cpp)
    target_link_libraries(stem_bench PRIVATE
        modconductor_test_support PkgConfig::OPENMPT modconductor_warnings)
endif()
# --- end 8.0 ----------------------------------------------------------------

# --- M13 (#79): MPRIS --------------------------------------------------------
modconductor_add_test(mpris_state_tests SOURCES mpris_state_tests.cpp LIBS modconductor_ui)
# Runs the server on a private dbus-daemon; skipped without one or without MPRIS.
modconductor_add_test(mpris_dbus_tests SOURCES mpris_dbus_tests.cpp LIBS modconductor_ui)
if(MODCONDUCTOR_MPRIS_ENABLED)
    target_link_libraries(mpris_dbus_tests PRIVATE PkgConfig::SYSTEMD)
endif()
set_tests_properties(mpris_dbus_tests PROPERTIES TIMEOUT 60)
modconductor_add_cli_smoke(cli_smoke_no_mpris EMPTY_DIR CODE 1 REGEX "no modules found" ARGS --no-mpris)
# --- end #79 ----------------------------------------------------------------
