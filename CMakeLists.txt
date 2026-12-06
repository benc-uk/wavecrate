cmake_minimum_required(VERSION 3.24)

project(WaveCrate VERSION 0.1.0 LANGUAGES C CXX)

if(NOT WIN32 OR NOT MSVC)
    message(FATAL_ERROR "WaveCrate currently requires Windows and the MSVC toolchain.")
endif()

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Use an x64 MSVC developer environment to build WaveCrate.")
endif()

set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)

# JUCE 9.0.5, pinned to an immutable source commit.
FetchContent_Declare(juce
    URL https://github.com/juce-framework/JUCE/archive/d60b7a78030661574a615b586d9325ba7a7fa7dd.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP FALSE
)
FetchContent_MakeAvailable(juce)

set(ZLIB_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(ZLIB_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(ZLIB_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(ZLIB
    URL https://github.com/madler/zlib/archive/da607da739fa6047df13e66a2af6b8bec7c2a498.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP FALSE OVERRIDE_FIND_PACKAGE)
FetchContent_MakeAvailable(ZLIB)
if(NOT TARGET ZLIB::ZLIB)
    add_library(ZLIB::ZLIB ALIAS zlibstatic)
endif()

foreach(option BUILD_SHARED_LIBS BUILD_TOOLS BUILD_REGRESS BUILD_OSSFUZZ BUILD_EXAMPLES
               BUILD_DOC LIBZIP_DO_INSTALL ENABLE_COMMONCRYPTO ENABLE_GNUTLS ENABLE_MBEDTLS
               ENABLE_OPENSSL ENABLE_WINDOWS_CRYPTO ENABLE_BZIP2 ENABLE_LZMA ENABLE_ZSTD)
    set(${option} OFF CACHE BOOL "" FORCE)
endforeach()
FetchContent_Declare(libzip
    URL https://github.com/nih-at/libzip/archive/8e037534ccd62f444abbe4ce265443ee74bbfeb3.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP FALSE)
FetchContent_MakeAvailable(libzip)

# Compile the JUCE modules once for the app and its hardware-independent tests.
add_library(WaveCrateCore STATIC
    Source/ZipSamples.cpp
    Source/LibraryTree.cpp
    Source/AudioPreview.h
    Source/AudioPreview.cpp
    Source/EditSession.h
    Source/EditSession.cpp
    Source/SampleBrowser.h
    Source/SampleDetails.h
    Source/SampleBrowser.cpp
    Source/DesktopLayout.h
    Source/DesktopLayout.cpp
    Source/UiMetrics.h
    Source/WaveformData.h
    Source/WaveformData.cpp
    Source/WaveformView.h
    Source/WaveformView.cpp
)

target_compile_features(WaveCrateCore PUBLIC cxx_std_20)
target_include_directories(WaveCrateCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Source")
target_include_directories(WaveCrateCore SYSTEM PUBLIC "${juce_SOURCE_DIR}/modules")

target_compile_definitions(WaveCrateCore PUBLIC
    JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1
    JUCE_STANDALONE_APPLICATION=1
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_FLAC=0
    JUCE_USE_OGGVORBIS=0
    JUCE_USE_WINDOWS_MEDIA_FORMAT=0
    JUCE_USE_WINDOWS_MIDI_SERVICES=0
)

target_link_libraries(WaveCrateCore PRIVATE
    zip
    juce::juce_gui_basics
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)

set(wavecrate_icon "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Icons/sample-crate.svg")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${wavecrate_icon}")

juce_add_gui_app(WaveCrate
    PRODUCT_NAME "WaveCrate"
    COMPANY_NAME "WaveCrate"
    ICON_BIG "${wavecrate_icon}"
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE
)

target_sources(WaveCrate PRIVATE
    Source/Main.cpp
    Source/MainComponent.h
    Source/MainComponent.cpp
)

target_compile_features(WaveCrate PRIVATE cxx_std_20)

target_compile_definitions(WaveCrate PRIVATE
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:WaveCrate,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:WaveCrate,JUCE_VERSION>"
)

target_link_libraries(WaveCrate PRIVATE
    WaveCrateCore
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)

include(CTest)

if(BUILD_TESTING)
    add_executable(WaveCrateTests
        Tests/Main.cpp
        Tests/AudioDeviceSmoke.cpp
        Tests/PreviewCommandsTests.cpp
        Tests/SampleBrowserTests.cpp
        Tests/FolderNavigationTests.cpp
        Tests/ZipSamplesTests.cpp
        Tests/AudioPreviewTests.cpp
        Tests/EditSessionTests.cpp
        Tests/WaveformDataTests.cpp
        Tests/WaveformNavigationTests.cpp
    )
    target_link_libraries(WaveCrateTests PRIVATE
        WaveCrateCore
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
    )
    add_test(NAME WaveCrate.M1 COMMAND WaveCrateTests)
    set_tests_properties(WaveCrate.M1 PROPERTIES TIMEOUT 90)
endif()
