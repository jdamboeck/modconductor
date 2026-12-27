# modconductor_ui: the Conductor dashboard. FTXUI is used for terminal I/O only.
add_library(modconductor_ui STATIC
    # 1.1: CellGrid, palette, text helpers, FTXUI bridge
    cell_grid.cpp
    text_fmt.cpp
    grid_node.cpp
    palette.cpp
    # end 1.1
    # 1.2: computeLayout port
    layout.cpp
    # end 1.2
    # 1.3: ConductorApp, FrameModel, input, chrome, and the stubs every
    # stage C issue fills (each issue edits only its own files)
    app.cpp
    frame.cpp
    input.cpp
    text_input.cpp
    harmony.cpp
    panels/chrome.cpp
    panels/playlist.cpp
    panels/now_playing.cpp
    panels/song_map.cpp
    panels/instruments.cpp
    panels/stage.cpp
    panels/harmony.cpp
    panels/pulse.cpp
    panels/log.cpp
    # end 1.3
    # 1.4: LiveTracker and the event log
    live_tracker.cpp
    event_log.cpp
    # end 1.4
)
target_include_directories(modconductor_ui PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(modconductor_ui
    PUBLIC
        modconductor_core
        modconductor_mpris
        ftxui::screen
        ftxui::dom
        ftxui::component
    PRIVATE
        modconductor_warnings
)
