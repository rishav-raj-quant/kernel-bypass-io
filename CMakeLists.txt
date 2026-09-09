cmake_minimum_required(VERSION 3.20)
project(kernel_bypass_io
    VERSION 1.0.0
    DESCRIPTION "Ultra-Low Latency Kernel-Bypass I/O Engine"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Compiler Optimization Flags
if(MSVC)
    add_compile_options(/O2 /Oi /Ot /GL /W4 /permissive-)
else()
    add_compile_options(-O3 -march=native -Wall -Wextra -Wpedantic -pthread)
endif()

# Header-only Library Interface
add_library(kernel_bypass INTERFACE)
target_include_directories(kernel_bypass INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

# Main Demonstration Executable
add_executable(kernel_bypass_demo src/main.cpp)
target_link_libraries(kernel_bypass_demo PRIVATE kernel_bypass)

if(UNIX AND NOT APPLE)
    target_link_libraries(kernel_bypass_demo PRIVATE pthread)
endif()
