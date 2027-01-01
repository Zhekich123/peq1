# pteq — passive tube equalizer

# ---- core_dsp: pure DSP, no JUCE, no UI or host
add_library(pteq_core STATIC
    core_dsp/pteq_network.cpp
    core_dsp/pteq_tubeamp.cpp
    core_dsp/oversampler.cpp
    core_dsp/pteq_processor.cpp
    core_dsp/pteq_hostlp.cpp)
target_include_directories(pteq_core PUBLIC core_dsp)
target_link_libraries(pteq_core PUBLIC chowdsp::chowdsp_wdf PRIVATE ac_compile_options)

# ---- core_dsp tests
if(AC_BUILD_TESTS)
    add_executable(pteq_tests tests/test_network.cpp tests/test_realtime.cpp tests/alloc_guard.cpp
        tests/test_reference.cpp tests/test_golden.cpp tests/test_extras.cpp tests/test_knobs.cpp tests/test_analyzer.cpp core_dsp/reference/pteq_circuit.cpp)
    target_include_directories(pteq_tests PRIVATE core_dsp/reference)
    target_compile_definitions(pteq_tests PRIVATE PTEQ_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/golden" _USE_MATH_DEFINES)
    target_link_libraries(pteq_tests PRIVATE pteq_core Catch2::Catch2WithMain ac_compile_options)
    add_test(NAME pteq_tests COMMAND pteq_tests)
    # CPU load benchmark: % of a core per instance, exit code 1 when over budget
    add_executable(pteq_prof tests/prof_parts.cpp)
    target_link_libraries(pteq_prof PRIVATE pteq_core ac_compile_options)
    add_executable(pteq_bench tests/bench_cpu.cpp)
    target_link_libraries(pteq_bench PRIVATE pteq_core ac_compile_options)
    add_test(NAME pteq_bench COMMAND pteq_bench --seconds 5 --reps 3)
    # amplifier model as a DLL for fitting from Python (fitting lives in the private part); not part of the plug-in
    add_library(pteq_tubesim SHARED tools/tubesim_dll.cpp core_dsp/pteq_tubeamp.cpp core_dsp/pteq_ppamp.cpp
        core_dsp/reference/pteq_circuit.cpp)
    target_include_directories(pteq_tubesim PRIVATE core_dsp core_dsp/reference)
    target_link_libraries(pteq_tubesim PRIVATE ac_compile_options)
    # lab: render of the realtime model from Python (fitting against the C++, not the simulator)
    add_library(pteq_render SHARED tools/render_dll.cpp)
    target_link_libraries(pteq_render PRIVATE pteq_core ac_compile_options)
endif()

# ---- plug-in
if(AC_BUILD_PLUGINS)
    set(PTEQ_FORMATS VST3)
    if(APPLE)
        list(APPEND PTEQ_FORMATS AU)
    endif()
    juce_add_plugin(pteq
        COMPANY_NAME "Kernlab"
        PRODUCT_NAME "Kern-PEQ1"
        VERSION 1.0.3
        PLUGIN_MANUFACTURER_CODE Acln
        PLUGIN_CODE Pq1a
        BUNDLE_ID com.analogclones.peq1
        FORMATS ${PTEQ_FORMATS}
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        VST3_CATEGORIES Fx EQ
        AU_MAIN_TYPE kAudioUnitType_Effect)
    target_sources(pteq PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    # the interface is drawn as vectors (Source/PluginEditor.cpp), there are no raster assets
    target_compile_definitions(pteq PUBLIC
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
    # ac_compile_options: no fused multiply-add (FMA) — otherwise on arm64 stepped parameters
    # round differently than on x86 (output −2.0 -> −1.99999988), and the platforms' sound diverges
    target_link_libraries(pteq PRIVATE pteq_core ac_compile_options
        juce::juce_audio_utils juce::juce_dsp
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
    # plug-in state compatibility (tests/states): the real PteqAudioProcessor in a console app
    if(AC_BUILD_TESTS)
        juce_add_console_app(pteq_plugin_tests PRODUCT_NAME "pteq_plugin_tests")
        target_sources(pteq_plugin_tests PRIVATE tests/test_plugin_state.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
        target_compile_definitions(pteq_plugin_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=0 JUCE_MODAL_LOOPS_PERMITTED=1
            PTEQ_STATES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/states")
        target_link_libraries(pteq_plugin_tests PRIVATE pteq_core ac_compile_options juce::juce_audio_utils juce::juce_dsp
            Catch2::Catch2WithMain juce::juce_recommended_config_flags)
        add_test(NAME pteq_plugin_tests COMMAND pteq_plugin_tests)
        if(APPLE)   # smoothness of the window with sound running (tools/ui_bench.cpp); not part of the tests
            add_executable(pteq_ui_bench tools/ui_bench.cpp)
            target_include_directories(pteq_ui_bench PRIVATE $<TARGET_PROPERTY:pteq,INCLUDE_DIRECTORIES>)
            target_compile_definitions(pteq_ui_bench PRIVATE $<TARGET_PROPERTY:pteq,COMPILE_DEFINITIONS>)
            target_compile_features(pteq_ui_bench PRIVATE cxx_std_20)
            target_link_libraries(pteq_ui_bench PRIVATE pteq "-framework CoreFoundation")
        endif()
    endif()
    clap_juce_extensions_plugin(TARGET pteq
        CLAP_ID "com.analogclones.peq1"
        CLAP_FEATURES audio-effect equalizer stereo)
endif()
