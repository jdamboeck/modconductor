# modconductor_ui: the Conductor dashboard. FTXUI is used for terminal I/O only.
add_library(modconductor_ui STATIC
    # 1.1: CellGrid, palette, text helpers, FTXUI bridge
    cell_grid.cpp
    text_fmt.cpp
    grid_node.cpp
    # end 1.1
    # 1.2: computeLayout port
    layout.cpp
    # end 1.2
)
target_include_directories(modconductor_ui PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(modconductor_ui
    PUBLIC
        modconductor_core
        ftxui::screen
        ftxui::dom
        ftxui::component
    PRIVATE
        modconductor_warnings
)
