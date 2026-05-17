cmake_minimum_required(VERSION 3.15)
project(iw3_linker_reimpl LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(ZLIB REQUIRED)

add_executable(linker_pc
    src/main.cpp
    src/fastfile.cpp
    src/zone_csv.cpp
    src/linker_cli.cpp
    src/source_builder.cpp
    src/source_inspect.cpp
    src/zone_audit.cpp
)

target_include_directories(linker_pc PRIVATE src)
target_link_libraries(linker_pc PRIVATE ZLIB::ZLIB)

if (MSVC)
    target_compile_options(linker_pc PRIVATE /W4 /permissive-)
else()
    # The source-inspection translation units are intentionally broad.  Keep
    # Release verification builds at O0 so package validation remains practical
    # in constrained environments.  The corpus walkers use explicit caches where
    # needed, so runtime remains acceptable for the supplied verification set.
    target_compile_options(linker_pc PRIVATE -Wall -Wextra -Wpedantic $<$<CONFIG:Release>:-O0>)
endif()
