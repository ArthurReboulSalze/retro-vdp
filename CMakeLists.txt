cmake_minimum_required(VERSION 3.16)
project(retro_vdp VERSION 0.1.0 DESCRIPTION "TMS9918A and V9938/V9958 video chips" LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_library(retro_vdp STATIC
    src/tms9918.c
    src/v9938.c
    src/v9938_cmd.c
    src/v9938_draw.c)
target_include_directories(retro_vdp PUBLIC include PRIVATE src)
if(NOT MSVC)
    target_compile_options(retro_vdp PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
endif()

option(RETRO_VDP_BUILD_TESTS "Build the checks" ON)
if(RETRO_VDP_BUILD_TESTS)
    enable_testing()
    set(CHECKS
        tms9918_checks
        tms9918_sprite_checks
        v9938_api_checks
        v9938_checks_regs
        v9938_checks_modes
        v9938_checks_sprites
        v9938_checks_cmd_bytes
        v9938_checks_cmd_dots
        v9938_checks_cmd_line
        v9958_checks)
    foreach(check ${CHECKS})
        add_executable(${check} tests/${check}.c)
        target_link_libraries(${check} PRIVATE retro_vdp)
        add_test(NAME ${check} COMMAND ${check})
    endforeach()
endif()
