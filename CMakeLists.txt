cmake_minimum_required(VERSION 3.22)
project(Zeb00m VERSION 0.1.0 LANGUAGES C CXX)

# The audio engine (which brings JUCE with it). Point TRACKTION_DIR at a checkout
# of the commit in engine-version.txt, with submodules.
set(TRACKTION_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../tracktion_engine" CACHE PATH "Tracktion Engine checkout")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/MP /bigobj /utf-8)
endif()

add_subdirectory("${TRACKTION_DIR}/modules/juce" juce EXCLUDE_FROM_ALL)
add_subdirectory("${TRACKTION_DIR}/modules" tracktion EXCLUDE_FROM_ALL)

juce_add_gui_app(Zeb00m PRODUCT_NAME "Zeb00m" COMPANY_NAME "Zeb00m" BUNDLE_ID "app.zeb00m"
    NEEDS_WEBVIEW2 ${WIN32})
juce_generate_juce_header(Zeb00m)

file(GLOB PIANO_NOTES CONFIGURE_DEPENDS assets/piano/*.ogg)
juce_add_binary_data(Zeb00mSounds SOURCES ${PIANO_NOTES})

target_sources(Zeb00m PRIVATE
    src/Main.cpp
    src/Instruments.cpp
    src/MainComponent.cpp
    src/Matching.cpp
    src/NoteEditor.cpp
    src/SelfTest.cpp
    src/Session.cpp
    src/StemSplitter.cpp
    src/Timeline.cpp
    src/YouTube.cpp)

target_compile_definitions(Zeb00m PRIVATE
    JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=$<BOOL:${WIN32}> # only for YouTube's player
    $<$<BOOL:${WIN32}>:JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1>
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH=1)

target_link_libraries(Zeb00m PRIVATE
    Zeb00mSounds
    tracktion::tracktion_core
    tracktion::tracktion_engine
    tracktion::tracktion_graph
    juce::juce_audio_utils
    juce::juce_cryptography
    juce::juce_dsp
    juce::juce_recommended_config_flags)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(Zeb00m PRIVATE atomic)
endif()
