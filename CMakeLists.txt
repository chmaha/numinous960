cmake_minimum_required(VERSION 3.22)

set(CMAKE_OSX_DEPLOYMENT_TARGET 10.13 CACHE STRING "Minimum macOS version")
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>" CACHE STRING "Runtime Library")

project(NUMINOUS960 VERSION 1.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(NUMINOUS960_CLAP "Build the CLAP plugin" ON)
option(NUMINOUS960_COPY_AFTER_BUILD "Install the plugins into the user plugin folders after building" OFF)
set(NUMINOUS960_NAME "Numinous960")
set(NUMINOUS960_CODE Num9)
set(NUMINOUS960_ID com.github.chmaha.numinous960)

add_subdirectory(libs/JUCE)
if(NUMINOUS960_CLAP)
    set(NUMINOUS960_CJE "${CMAKE_CURRENT_SOURCE_DIR}/libs/clap-juce-extensions")
    set(NUMINOUS960_CJE_PATCH "${CMAKE_CURRENT_SOURCE_DIR}/patches/clap-juce-extensions-surround.patch")
    execute_process(COMMAND patch -p1 -R -s -f --dry-run -i "${NUMINOUS960_CJE_PATCH}" WORKING_DIRECTORY "${NUMINOUS960_CJE}"
                    RESULT_VARIABLE NUMINOUS960_CJE_DONE OUTPUT_QUIET ERROR_QUIET)
    if(NOT NUMINOUS960_CJE_DONE EQUAL 0)
        execute_process(COMMAND patch -p1 -N -s -i "${NUMINOUS960_CJE_PATCH}" WORKING_DIRECTORY "${NUMINOUS960_CJE}"
                        RESULT_VARIABLE NUMINOUS960_CJE_OK)
        if(NOT NUMINOUS960_CJE_OK EQUAL 0)
            message(FATAL_ERROR "Could not apply ${NUMINOUS960_CJE_PATCH}")
        endif()
    endif()
    add_subdirectory(libs/clap-juce-extensions EXCLUDE_FROM_ALL)
endif()

file(GLOB CONCERT7_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/concert7/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/concert7/dsp/*.cpp")
file(GLOB NUMINOUS_DSP_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/numinous/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/vapor/*.cpp")
file(GLOB PLUGIN_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/plugin/*.cpp")
file(GLOB GUI_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/gui/*.cpp")
file(GLOB FFTCONVOLVER_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/libs/FFTConvolver/*.cpp")

set(NUMINOUS_GEN "${CMAKE_CURRENT_BINARY_DIR}/gen")
set(NUMINOUS_FONTS
    "Regular|liberation/LiberationSans-Regular" "Bold|liberation/LiberationSans-Bold"
    "FiraRegular|fira/FiraSans-Regular" "FiraMedium|fira/FiraSans-Medium" "FiraSemiBold|fira/FiraSans-SemiBold" "Lcd|doto/Doto")
set(NUMINOUS_FONT_INCS "")
foreach(pair ${NUMINOUS_FONTS})
    string(REPLACE "|" ";" pl "${pair}")
    list(GET pl 0 nm)
    list(GET pl 1 src)
    add_custom_command(
        OUTPUT "${NUMINOUS_GEN}/fonts_${nm}.inc"
        COMMAND "${CMAKE_COMMAND}" -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/resources/fonts/${src}.ttf
                -DOUTPUT=${NUMINOUS_GEN}/fonts_${nm}.inc -DNAME=kFont${nm} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
        DEPENDS resources/fonts/${src}.ttf cmake/embed.cmake
        VERBATIM)
    list(APPEND NUMINOUS_FONT_INCS "${NUMINOUS_GEN}/fonts_${nm}.inc")
endforeach()
add_custom_target(numinous_fonts DEPENDS ${NUMINOUS_FONT_INCS})

set(NUMINOUS_DEFINITIONS
    NUMINOUS960_VERSION="${PROJECT_VERSION}"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
if(APPLE)
    list(APPEND NUMINOUS_DEFINITIONS AUDIOFFT_APPLE_ACCELERATE)
endif()
function(numinous_configure_target target)
    target_sources(${target} PRIVATE ${CONCERT7_SOURCES} ${NUMINOUS_DSP_SOURCES} ${FFTCONVOLVER_SOURCES} ${GUI_SOURCES})
    add_dependencies(${target} numinous_fonts)
    target_include_directories(${target} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/concert7"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/gui"
        "${NUMINOUS_GEN}")
    target_include_directories(${target} SYSTEM PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/libs/FFTConvolver" "${CMAKE_CURRENT_SOURCE_DIR}/libs/stb")
    target_compile_definitions(${target} PUBLIC ${NUMINOUS_DEFINITIONS})
    target_link_libraries(${target}
        PRIVATE
            juce::juce_audio_utils
            juce::juce_audio_processors
            juce::juce_audio_formats
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags)
    if(APPLE)
        target_link_libraries(${target} PRIVATE "-framework Accelerate")
    endif()
    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8)
    endif()
    set_source_files_properties(${FFTCONVOLVER_SOURCES} PROPERTIES COMPILE_OPTIONS "-w")
    set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/src/gui/Gfx.cpp" PROPERTIES COMPILE_OPTIONS "-w")
endfunction()

if(CMAKE_CROSSCOMPILING)
    set(NUMINOUS960_VST3_MANIFEST FALSE)
else()
    set(NUMINOUS960_VST3_MANIFEST TRUE)
endif()
set(plugin_formats VST3)
if(APPLE)
    list(APPEND plugin_formats AU)
endif()

juce_add_plugin(Numinous960
    COMPANY_NAME "chmaha"
    COMPANY_WEBSITE "https://github.com/chmaha"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD ${NUMINOUS960_COPY_AFTER_BUILD}
    PLUGIN_MANUFACTURER_CODE Chmh
    PLUGIN_CODE ${NUMINOUS960_CODE}
    FORMATS ${plugin_formats}
    PRODUCT_NAME "${NUMINOUS960_NAME}"
    BUNDLE_ID "${NUMINOUS960_ID}"
    AU_MAIN_TYPE kAudioUnitType_Effect
    VST3_CATEGORIES Fx Reverb
    VST3_AUTO_MANIFEST ${NUMINOUS960_VST3_MANIFEST})
numinous_configure_target(Numinous960)
target_sources(Numinous960 PRIVATE ${PLUGIN_SOURCES})
if(APPLE AND CMAKE_CROSSCOMPILING)
    target_sources(Numinous960 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/plugin/MacAvailability.c")
endif()
target_include_directories(Numinous960 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/plugin")
target_link_libraries(Numinous960 PRIVATE juce::juce_gui_basics juce::juce_gui_extra)
if(NOT CMAKE_CROSSCOMPILING)
    target_link_libraries(Numinous960 PUBLIC juce::juce_recommended_lto_flags)
endif()
if(NUMINOUS960_CLAP)
    clap_juce_extensions_plugin(TARGET Numinous960
        CLAP_ID "${NUMINOUS960_ID}"
        CLAP_FEATURES audio-effect reverb stereo)
endif()

if(NOT CMAKE_CROSSCOMPILING)
    juce_add_console_app(Numinous960Dev PRODUCT_NAME "numinous960-dev")
    numinous_configure_target(Numinous960Dev)
    target_sources(Numinous960Dev PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tools/DevMain.cpp" ${PLUGIN_SOURCES})
    target_include_directories(Numinous960Dev PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/plugin")
    target_link_libraries(Numinous960Dev PRIVATE juce::juce_gui_basics juce::juce_gui_extra)
    target_compile_definitions(Numinous960Dev PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1 NUMINOUS960_DEVTOOL=1 JUCE_PLUGINHOST_VST3=1
        JucePlugin_Build_Standalone=0 JucePlugin_VersionString="dev")
endif()
