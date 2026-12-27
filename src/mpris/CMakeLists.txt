# modconductor_mpris: the MPRIS D-Bus server (sd-bus), or a stub with the same
# interface when MPRIS is off. No other directory includes an sd-bus header.
if(MODCONDUCTOR_MPRIS_ENABLED)
    add_library(modconductor_mpris STATIC mpris_server.cpp)
    target_link_libraries(modconductor_mpris PRIVATE PkgConfig::SYSTEMD)
    # For the D-Bus test, which needs sd-bus itself and skips without it.
    target_compile_definitions(modconductor_mpris INTERFACE MODCONDUCTOR_HAVE_MPRIS)
else()
    add_library(modconductor_mpris STATIC mpris_stub.cpp)
endif()
target_include_directories(modconductor_mpris PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(modconductor_mpris
    PUBLIC Threads::Threads
    PRIVATE modconductor_warnings
)
