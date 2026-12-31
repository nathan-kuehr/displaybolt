cmake_minimum_required(VERSION 3.16)
project(displaybolt_receiver LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()
add_compile_options(-Wall)

# --------- Build options ---------

option(DISPLAYBOLT_BUILD_TESTS "Build the test programs" ON)
option(AUDIO_DC_DEBUG "Print drift controller debug output" OFF)

# --------- Packages ---------

find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(DRM  REQUIRED IMPORTED_TARGET libdrm)
pkg_check_modules(ALSA REQUIRED IMPORTED_TARGET alsa)

# --------- Modules ---------

# Headers shared with the sender and the audio plugin
get_filename_component(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/.. ABSOLUTE)
add_library(displaybolt_common INTERFACE)
target_include_directories(displaybolt_common INTERFACE ${ROOT})

add_library(displaybolt_net STATIC src/net/tcp-conn.c src/net/waker.c)
target_include_directories(displaybolt_net PUBLIC src)

add_library(displaybolt_display STATIC src/display/display.c)
target_include_directories(displaybolt_display PUBLIC src)
target_link_libraries(displaybolt_display PUBLIC PkgConfig::DRM displaybolt_common)

add_library(displaybolt_audio STATIC src/audio/audio.c)
target_include_directories(displaybolt_audio PUBLIC src)
target_link_libraries(displaybolt_audio
    PUBLIC PkgConfig::ALSA
    PRIVATE displaybolt_common)

if(AUDIO_DC_DEBUG)
    target_compile_definitions(displaybolt_audio PRIVATE AUDIO_DC_DEBUG)
endif()

add_library(displaybolt_protocol STATIC
    src/protocol/protocol-video.c
    src/protocol/protocol-audio.c)
target_include_directories(displaybolt_protocol PUBLIC src)
target_link_libraries(displaybolt_protocol PUBLIC
    displaybolt_common displaybolt_display displaybolt_audio displaybolt_net)

# --------- Programs ---------

add_executable(recv src/main.c)
target_link_libraries(recv PRIVATE displaybolt_protocol Threads::Threads)

if(DISPLAYBOLT_BUILD_TESTS)
    add_executable(audio_test test/audio-test.c)
    target_link_libraries(audio_test PRIVATE
        displaybolt_common displaybolt_audio displaybolt_net)

    add_executable(video_test test/video-test.c)
    target_link_libraries(video_test PRIVATE
        displaybolt_common displaybolt_display displaybolt_net)
endif()
