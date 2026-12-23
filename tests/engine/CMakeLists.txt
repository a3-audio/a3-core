# SPDX-FileCopyrightText: 2026 Raphael Eismann
# SPDX-License-Identifier: GPL-3.0-or-later
find_package(GTest REQUIRED)

file(GLOB REFERENCE_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/reference/airwindows/*/*.cpp)
# Every plugin defines the VST entry point of the same name; rename it per
# plugin (in the compile, not in the unchanged sources) so they can share a binary.
foreach(src IN LISTS REFERENCE_SOURCES)
    get_filename_component(plugin "${src}" NAME_WE)
    set_source_files_properties("${src}" PROPERTIES
        COMPILE_DEFINITIONS "createEffectInstance=createEffectInstance_${plugin}")
endforeach()
add_library(a3-engine-reference STATIC
    reference/PurestGainReference.cpp reference/SmoothEQ3Reference.cpp
    reference/Isolator3Reference.cpp ${REFERENCE_SOURCES})
target_include_directories(a3-engine-reference PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/reference
    ${CMAKE_CURRENT_SOURCE_DIR}/reference/airwindows
    ${CMAKE_CURRENT_SOURCE_DIR}/reference/shim)
target_compile_options(a3-engine-reference PRIVATE -w)   # upstream code, unchanged

# The strip units' own cases live with the units in a3-library; they run here too, against this
# program's JUCE (FFTW, its module set), which is the build the rig plays.
set(A3_LIBRARY_TESTS ${CMAKE_SOURCE_DIR}/third_party/a3-library/tests)
add_executable(a3-engine-tests ReferenceSmoke.cpp
    ${A3_LIBRARY_TESTS}/SmoothEQ3.cpp ${A3_LIBRARY_TESTS}/Isolator3.cpp ${A3_LIBRARY_TESTS}/Meters.cpp
    ${A3_LIBRARY_TESTS}/GainStage.cpp ${A3_LIBRARY_TESTS}/DjFilter.cpp ${A3_LIBRARY_TESTS}/ChannelStrip.cpp ${A3_LIBRARY_TESTS}/DeckStrip.cpp
    ChannelSelect.cpp StripTiming.cpp Bench.cpp CpuBench.cpp
    JuceEnvironment.cpp FftBackend.cpp Layout.cpp DecoderSummary.cpp SpatialBus.cpp SpatialTiming.cpp
    SpatialAllocation.cpp EngineConfig.cpp DualDelay.cpp ReducedOrder.cpp DelayModulation.cpp DelayEffects.cpp AmbiEncoderBus.cpp Engine.cpp
    EngineGate.cpp EngineNoise.cpp EngineAllocation.cpp EngineTiming.cpp VuTaps.cpp VuBundles.cpp ZoneDecoderGolden.cpp
    ../app/EngineOsc.cpp ../app/HelloSender.cpp ../app/EngineHost.cpp
    ../app/ConfigFile.cpp ../app/EnginePorts.cpp ../app/ConnectionPlan.cpp
    ../app/DeviceBackend.cpp ../app/AppArgs.cpp
    ../app/Pages.cpp ../app/StatusGrouping.cpp ../app/DeckAudioState.cpp ../app/ConfigEdits.cpp ../app/SessionRestart.cpp
    ../app/DefaultConfig.cpp ../app/ProgramArgs.cpp ../app/Supervisor.cpp
    ../app/EngineControlApi.cpp ../app/RemoteHostView.cpp
    ../app/Monitor.cpp ../app/Departments.cpp ../app/KeyboardPolicy.cpp ../app/OnScreenKeyboard.cpp ../app/WindowProcess.cpp ../app/Subcommands.cpp
    ../app/LinksOverview.cpp ../app/ClockRole.cpp ../app/RoundTripProbe.cpp ../app/RoundTripLoop.cpp ../app/RoundTripText.cpp ../app/AnalogChain.cpp
    ../app/AudioTiming.cpp ../app/TimingControl.cpp ../app/CommandRunner.cpp ../app/SystemDevice.cpp ../app/LinkPass.cpp ../app/LinksFile.cpp ../app/Aes67Reannounce.cpp
    ../app/Dropdown.cpp ../app/WorkspaceSwitch.cpp ../app/SystemPage.cpp ../app/XrunCount.cpp ../app/ReceiverGroups.cpp)
target_include_directories(a3-engine-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../app)
target_link_libraries(a3-engine-tests PRIVATE a3-engine a3-engine-bench-lib a3-engine-app-lib a3-engine-reference
    GTest::gtest GTest::gtest_main)
target_compile_definitions(a3-engine-tests PRIVATE
    A3_SPATIAL_DATA="${CMAKE_CURRENT_SOURCE_DIR}/../../data/spatial"
    A3_SPATIAL_REAPER_BOOTH_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data/spatial-reaper-booth-6.1"
    A3_ZONE_GOLDEN_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data/zone-golden"
    A3_TRUTH_COPY="${CMAKE_CURRENT_SOURCE_DIR}/data/a3-osc.json"
    A3_DEFAULT_ENGINE_CONFIG="${CMAKE_CURRENT_SOURCE_DIR}/../../data/engine.json"
    A3_PATCHBAY_COPY="${CMAKE_CURRENT_SOURCE_DIR}/data/a3-patchbay.xml"
    A3_REAPER_TO_ENGINE_PORTS="${CMAKE_CURRENT_SOURCE_DIR}/data/reaper-to-engine-ports.json"
    A3_VU_POINTS="${CMAKE_CURRENT_SOURCE_DIR}/data/vu-points.json"
    A3_VU_BUNDLES="${CMAKE_CURRENT_SOURCE_DIR}/data/vu-bundles.json"
    A3_RENDER_CLI_DATA="${CMAKE_SOURCE_DIR}/tests/core/data/parity/render-cli"
    A3_PACKAGE_TRUTH="${CMAKE_SOURCE_DIR}/platform-config/debian-x86_64/a3-core/usr/share/a3/a3-osc.json"
    A3_PACKAGE_SHARE="${CMAKE_SOURCE_DIR}/platform-config/debian-x86_64/a3-core/home/aaa/.local/share/a3-core"
    A3_APP_SOURCE_DIR="${CMAKE_SOURCE_DIR}/app")
include(GoogleTest)
gtest_discover_tests(a3-engine-tests)
