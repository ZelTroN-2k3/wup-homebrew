cmake_minimum_required(VERSION 3.20)
project(wup-homebrew C)

find_package(Python3 COMPONENTS Interpreter REQUIRED)

# 1. Native Windows GamePad Emulator (wup-emu.exe)
add_subdirectory(emulator)

# 2. Homebrew Menu (.wup) - editable & buildable directly from Visual Studio
file(GLOB_RECURSE MENU_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/menu/app/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/menu/app/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/menu/app/app.cfg"
    "${CMAKE_CURRENT_SOURCE_DIR}/menu/common/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/menu/common/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/menu/boot/*.c"
)
add_custom_target(wup-menu
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/libwup/tools/wupbuild.py" app
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/menu"
    SOURCES ${MENU_SOURCES}
    COMMENT "Building Homebrew Menu for real GamePad (menu/build/apps/homebrew_menu.wup)"
)

add_custom_target(wup-menu-emu
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/menu/tools/build_emu_menu.py"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/menu"
    COMMENT "Building Homebrew Menu for wup-emu with mouse/touch enabled (menu/build/apps/homebrew_menu_emu.wup)"
)

# 3. wup-homebrew Kernel (kernel.bin) - editable & buildable directly from Visual Studio
file(GLOB_RECURSE KERNEL_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/kernel/src/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/kernel/src/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/kernel/src/*.S"
    "${CMAKE_CURRENT_SOURCE_DIR}/kernel/src/link.ld"
)
add_custom_target(wup-kernel
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/kernel/build_kernel.py"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/kernel"
    SOURCES ${KERNEL_SOURCES}
    COMMENT "Building wup-homebrew Kernel (kernel/build/kernel.bin)"
)

set_property(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" PROPERTY VS_STARTUP_PROJECT wup-emu)
