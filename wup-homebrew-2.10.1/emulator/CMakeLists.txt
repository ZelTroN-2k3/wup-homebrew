cmake_minimum_required(VERSION 3.20)
project(wup-emu C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

file(GLOB EMU_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h"
)
if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/res/wup-emu.rc")
    list(APPEND EMU_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/res/wup-emu.rc")
endif()

add_executable(wup-emu ${EMU_SOURCES})
target_include_directories(wup-emu PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")

if(WIN32)
    set(LOCAL_SDL2_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/SDL2")
    if(EXISTS "${LOCAL_SDL2_DIR}/include/SDL.h")
        if(CMAKE_SIZEOF_VOID_P EQUAL 8)
            set(SDL2_ARCH "x64")
        else()
            set(SDL2_ARCH "x86")
        endif()
        target_include_directories(wup-emu PRIVATE "${LOCAL_SDL2_DIR}/include")
        target_link_libraries(wup-emu PRIVATE "${LOCAL_SDL2_DIR}/lib/${SDL2_ARCH}/SDL2.lib" ws2_32)
        add_custom_command(TARGET wup-emu POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${LOCAL_SDL2_DIR}/lib/${SDL2_ARCH}/SDL2.dll"
                "$<TARGET_FILE_DIR:wup-emu>/SDL2.dll"
        )
    else()
        find_package(SDL2 REQUIRED)
        target_link_libraries(wup-emu PRIVATE SDL2::SDL2 ws2_32)
    endif()

    target_compile_definitions(wup-emu PRIVATE _CRT_SECURE_NO_WARNINGS)
    if(MSVC)
        target_compile_options(wup-emu PRIVATE
            /W3 /wd4244 /wd4267 /wd4018 /wd4146
            $<$<CONFIG:Release>:/O2 /Oi /Ot /GL>
        )
        target_link_options(wup-emu PRIVATE $<$<CONFIG:Release>:/LTCG>)
    endif()
    set_target_properties(wup-emu PROPERTIES
        VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        VS_DEBUGGER_COMMAND_ARGUMENTS "--flash emu_flash.bin --flash-writeback --kernel ../kernel/build/kernel.bin --menu ../menu/build/apps/homebrew_menu_emu.wup"
    )
else()
    find_package(SDL2 REQUIRED)
    target_link_libraries(wup-emu PRIVATE SDL2::SDL2 m)
endif()

# Host tool: fsimage (populates the 8 MiB littlefs storage inside emu_flash.bin)
set(LFS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../libwup/third_party/littlefs")
if(EXISTS "${LFS_DIR}/lfs.c")
    add_executable(fsimage
        "${CMAKE_CURRENT_SOURCE_DIR}/../menu/tools/fsimage.c"
        "${LFS_DIR}/lfs.c"
        "${LFS_DIR}/lfs_util.c"
    )
    target_include_directories(fsimage PRIVATE "${LFS_DIR}")
    if(WIN32)
        target_compile_definitions(fsimage PRIVATE _CRT_SECURE_NO_WARNINGS)
        if(MSVC)
            target_compile_options(fsimage PRIVATE /W2 /wd4244 /wd4267 /wd4018)
        endif()
    endif()
endif()
