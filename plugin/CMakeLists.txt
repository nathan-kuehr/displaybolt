cmake_minimum_required(VERSION 3.16)
project(displaybolt_plugin VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

get_filename_component(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/.. ABSOLUTE)
set(ASPL_DIR ${ROOT}/submodules/libASPL)

# --------- libASPL ---------

file(GLOB ASPL_SOURCES CONFIGURE_DEPENDS ${ASPL_DIR}/src/*.cpp)
if(NOT ASPL_SOURCES)
    message(FATAL_ERROR "libASPL is missing, run: git submodule update --init")
endif()

add_library(aspl STATIC ${ASPL_SOURCES})
# SYSTEM -> no warnings from libASPL headers in our code
target_include_directories(aspl SYSTEM PUBLIC ${ASPL_DIR}/include)
target_compile_options(aspl PRIVATE -Wno-invalid-offsetof) # same as in libASPL itself
target_link_libraries(aspl PUBLIC "-framework CoreFoundation" "-framework CoreAudio")

# --------- Driver ---------

# MODULE -> loaded at runtime by coreaudiod
add_library(displaybolt_plugin MODULE
    src/driver.cpp
    src/audio-plugin.cpp
    src/bridge-device.cpp)
target_include_directories(displaybolt_plugin PRIVATE src ${ROOT})
target_compile_options(displaybolt_plugin PRIVATE -Wall)
target_link_libraries(displaybolt_plugin PRIVATE aspl)

# --------- Bundle ---------

# Both are inserted into Info.plist
set(DRIVER_UID "A1B03B51-EA1A-4224-A738-86A99900994A")
set(DRIVER_ENTRYPOINT "CoreAudioEntryPoint")

set_target_properties(displaybolt_plugin PROPERTIES
    BUNDLE TRUE
    BUNDLE_EXTENSION driver
    PREFIX ""
    SUFFIX ""
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/Info.plist
    MACOSX_BUNDLE_BUNDLE_NAME "DisplayBolt"
    MACOSX_BUNDLE_GUI_IDENTIFIER "de.displaybolt.audio"
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
    MACOSX_BUNDLE_COPYRIGHT "Copyright (c) 2026 Nathan Kühr"
)

add_custom_command(TARGET displaybolt_plugin POST_BUILD
    COMMAND codesign --force --sign - $<TARGET_BUNDLE_DIR:displaybolt_plugin>
    VERBATIM)
