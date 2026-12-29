cmake_minimum_required(VERSION 3.16)
project(Chromilla C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

if(CMAKE_SYSTEM_NAME MATCHES "Retro")
    add_subdirectory(compat/os9)
    add_subdirectory(probe)
else()
    message(STATUS "Host configure: Retro68 Mac OS 9 targets skipped (use ./build.sh ppc)")
endif()
