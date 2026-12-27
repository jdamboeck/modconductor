# modconductor_audio: effects DSP and WAV/FLAC/MP3 writers.
add_library(modconductor_audio STATIC
    export/writer.cpp
    export/wav_writer.cpp
    export/flac_writer.cpp
    export/mp3_writer.cpp
    export/render_source.cpp
    export/export_job.cpp
    # 7.1: effect API, registry, chain and built-in effects
    effect_registry.cpp
    effect_chain.cpp
    effects/builtin.cpp
    effects/bass_boost.cpp
    effects/echo.cpp
    effects/reverb.cpp
    effects/flanger.cpp
    effects/phaser.cpp
    effects/chorus.cpp
    # end 7.1
)
target_include_directories(modconductor_audio PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(modconductor_audio
    PUBLIC modconductor_core
    PRIVATE modconductor_warnings
)

if(FLAC_FOUND)
    target_link_libraries(modconductor_audio PUBLIC PkgConfig::FLAC)
    target_compile_definitions(modconductor_audio PUBLIC HAVE_FLAC)
endif()

if(LAME_FOUND)
    if(TARGET PkgConfig::LAME)
        target_link_libraries(modconductor_audio PUBLIC PkgConfig::LAME)
    else()
        target_link_libraries(modconductor_audio PUBLIC modconductor_lame)
    endif()
    target_compile_definitions(modconductor_audio PUBLIC HAVE_LAME)
endif()
