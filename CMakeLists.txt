# Ludonimbus for Switch, built with devkitPro (devkitA64, libnx) and
# borealis, a UI library that looks and works like the Switch's own menus:
#
#   cmake -B build -DPLATFORM_SWITCH=ON
#   cmake --build build --target ludonimbus.nro -j8
#
# tests/host builds the shared core for Linux on its own (make).
cmake_minimum_required(VERSION 3.15)

set(BOREALIS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/library/borealis)
set(BOREALIS_LIBRARY ${BOREALIS_DIR}/library)

include(${BOREALIS_LIBRARY}/cmake/commonOption.cmake)
option(USE_SHARED_LIB "Whether to use shared libs provided by system" OFF)
cmake_dependent_option(USE_SYSTEM_FMT "" OFF "NOT USE_SHARED_LIB" ON)
cmake_dependent_option(USE_SYSTEM_TINYXML2 "" OFF "NOT USE_SHARED_LIB" ON)
cmake_dependent_option(USE_SYSTEM_TWEENY "" OFF "NOT USE_SHARED_LIB" ON)
include(${BOREALIS_LIBRARY}/cmake/toolchain.cmake)

project(ludonimbus C CXX)
set(VERSION_MAJOR 0)
set(VERSION_MINOR 4)
set(VERSION_ALTER 0)
set(APP_VERSION "${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_ALTER}")
set(PROJECT_AUTHOR "Shupian0510")
set(PROJECT_ICON ${CMAKE_CURRENT_SOURCE_DIR}/icon.jpg)
set(PROJECT_RESOURCES ${CMAKE_CURRENT_SOURCE_DIR}/resources)

add_subdirectory(${BOREALIS_LIBRARY} borealis)

if (PLATFORM_DESKTOP)
    # The screens on a computer with made-up data (source/preview), to look
    # at them while working on them; never shipped. Linux (libsdl2-dev):
    #   cmake -B build-preview -DPLATFORM_DESKTOP=ON -DUSE_SDL2=ON -DUSE_SYSTEM_SDL2=ON
    #   cmake --build build-preview --target ludonimbus_preview
    #   cd build-preview && LN_PREVIEW=pc LN_SCREEN=game LN_LOCALE=zh-Hans ./ludonimbus_preview
    # A font with Chinese can be dropped in as build-preview/resources/font/font.ttf.
    file(GLOB CORE_SRC ${CMAKE_CURRENT_SOURCE_DIR}/source/core/*.cpp)
    file(GLOB UI_SRC ${CMAKE_CURRENT_SOURCE_DIR}/source/switch/ui/*.cpp)
    add_executable(ludonimbus_preview ${CORE_SRC} ${UI_SRC}
            ${CMAKE_CURRENT_SOURCE_DIR}/source/switch/main.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/source/preview/app_preview.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/host/host_key.cpp)
    set_target_properties(ludonimbus_preview PROPERTIES CXX_STANDARD 17)
    target_include_directories(ludonimbus_preview PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/source
            ${CMAKE_CURRENT_SOURCE_DIR}/source/core
            ${CMAKE_CURRENT_SOURCE_DIR}/source/switch)
    target_compile_definitions(ludonimbus_preview PRIVATE APP_VERSION="${APP_VERSION}" LN_PREVIEW=1)
    target_link_libraries(ludonimbus_preview PRIVATE borealis curl jansson mbedtls mbedx509 mbedcrypto z pthread)
    add_custom_command(TARGET ludonimbus_preview POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory ${BOREALIS_DIR}/resources/font ${CMAKE_BINARY_DIR}/resources/font
            COMMAND ${CMAKE_COMMAND} -E copy_directory ${BOREALIS_DIR}/resources/img/sys ${CMAKE_BINARY_DIR}/resources/img/sys
            COMMAND ${CMAKE_COMMAND} -E copy_directory ${BOREALIS_DIR}/resources/material ${CMAKE_BINARY_DIR}/resources/material
            COMMAND ${CMAKE_COMMAND} -E copy_directory ${BOREALIS_DIR}/resources/icon ${CMAKE_BINARY_DIR}/resources/icon
            COMMAND ${CMAKE_COMMAND} -E copy ${BOREALIS_DIR}/resources/i18n/en-US/hints.json ${CMAKE_BINARY_DIR}/resources/i18n/en-US/hints.json
            COMMAND ${CMAKE_COMMAND} -E copy ${BOREALIS_DIR}/resources/i18n/zh-Hans/hints.json ${CMAKE_BINARY_DIR}/resources/i18n/zh-Hans/hints.json
            COMMAND ${CMAKE_COMMAND} -E copy_directory ${PROJECT_RESOURCES} ${CMAKE_BINARY_DIR}/resources)
    return()
endif ()

if (NOT PLATFORM_SWITCH)
    message(FATAL_ERROR "Ludonimbus-NX builds for the Switch (-DPLATFORM_SWITCH=ON); -DPLATFORM_DESKTOP=ON builds a preview of its screens")
endif ()

file(GLOB CORE_SRC ${CMAKE_CURRENT_SOURCE_DIR}/source/core/*.cpp)
file(GLOB_RECURSE APP_SRC ${CMAKE_CURRENT_SOURCE_DIR}/source/switch/*.cpp)
list(APPEND APP_SRC ${BOREALIS_LIBRARY}/lib/platforms/switch/switch_wrapper.c)

add_executable(${PROJECT_NAME} ${CORE_SRC} ${APP_SRC})
set_target_properties(${PROJECT_NAME} PROPERTIES CXX_STANDARD 17)
target_include_directories(${PROJECT_NAME} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/source
        ${CMAKE_CURRENT_SOURCE_DIR}/source/core
        ${CMAKE_CURRENT_SOURCE_DIR}/source/switch
        ${DEVKITPRO}/portlibs/switch/include)
target_compile_definitions(${PROJECT_NAME} PRIVATE APP_VERSION="${APP_VERSION}")
target_compile_options(${PROJECT_NAME} PRIVATE -ffunction-sections -fdata-sections -Wall -Wno-unused-parameter ${APP_PLATFORM_OPTION})
target_link_directories(${PROJECT_NAME} PRIVATE ${DEVKITPRO}/portlibs/switch/lib)
# Static libraries, each after what needs it.
target_link_libraries(${PROJECT_NAME} PRIVATE borealis curl jansson mbedtls mbedx509 mbedcrypto z nx ${APP_PLATFORM_LIB})
target_link_options(${PROJECT_NAME} PRIVATE -Wl,--gc-sections ${APP_PLATFORM_LINK_OPTION})

# The .nro: the program, its icon and name, and the files it reads at run
# time (romfs): its own texts and pictures, the CA bundle for the clouds,
# and what borealis needs (its button-hint texts, icons and icon font).
set(ROMFS ${CMAKE_BINARY_DIR}/romfs)
add_custom_target(${PROJECT_NAME}.nro ALL DEPENDS ${PROJECT_NAME}
        COMMAND ${NX_NACPTOOL_EXE} --create "Ludonimbus" "${PROJECT_AUTHOR}" "${APP_VERSION}" ${PROJECT_NAME}.nacp
        COMMAND ${CMAKE_COMMAND} -E remove_directory ${ROMFS}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${ROMFS}/i18n/en-US ${ROMFS}/i18n/zh-Hans ${ROMFS}/i18n/zh-CN
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${BOREALIS_DIR}/resources/img/sys ${ROMFS}/img/sys
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${BOREALIS_DIR}/resources/material ${ROMFS}/material
        COMMAND ${CMAKE_COMMAND} -E copy ${BOREALIS_DIR}/resources/i18n/en-US/hints.json ${ROMFS}/i18n/en-US/hints.json
        COMMAND ${CMAKE_COMMAND} -E copy ${BOREALIS_DIR}/resources/i18n/zh-Hans/hints.json ${ROMFS}/i18n/zh-Hans/hints.json
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${PROJECT_RESOURCES} ${ROMFS}
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${ROMFS}/i18n/zh-Hans ${ROMFS}/i18n/zh-CN
        COMMAND ${NX_ELF2NRO_EXE} ${PROJECT_NAME}.elf ${PROJECT_NAME}.nro --icon=${PROJECT_ICON} --nacp=${PROJECT_NAME}.nacp --romfsdir=${ROMFS}
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
)
