# Copyright 2024 - 2026 Khalil Estell and the libhal contributors
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
# http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

cmake_minimum_required(VERSION 4.5)

project(can_opener LANGUAGES CXX)

find_package(LibhalCMakeUtil REQUIRED)
find_package(libhal REQUIRED)
find_package(libhal-util REQUIRED)
find_package(libhal-expander REQUIRED)
find_package(libexcept REQUIRED)

libhal_project_init()

if(NOT LIBHAL_PLATFORM)
    message(FATAL_ERROR
        "LIBHAL_PLATFORM must be set (see conanfile.py's `platform` option)")
endif()

# The library that has the platform's drivers
if(LIBHAL_PLATFORM STREQUAL "micromod")
    find_package(libhal-micromod REQUIRED)
    set(platform_library libhal::micromod)
else()
    find_package(libhal-arm-mcu REQUIRED)
    set(platform_library libhal::arm-mcu)
endif()

libhal_add_executable(can_opener
    SOURCES
        main.cpp
        platforms/${LIBHAL_PLATFORM}.cpp
    LINK_LIBRARIES
        libhal::libhal
        libhal::util
        ${platform_library}
        libhal::expander
        libexcept::libexcept
)

# The firmware's version, from conanfile.py, which takes it from the latest
# git tag. The `V` command returns its major and minor numbers.
if(NOT CAN_OPENER_VERSION)
    set(CAN_OPENER_VERSION "0.0.0")
endif()
if(NOT CAN_OPENER_VERSION MATCHES "^([0-9]+)\\.([0-9]+)")
    message(FATAL_ERROR
        "CAN_OPENER_VERSION must start with <major>.<minor>, "
        "not '${CAN_OPENER_VERSION}'")
endif()
set(CAN_OPENER_VERSION_MAJOR ${CMAKE_MATCH_1})
set(CAN_OPENER_VERSION_MINOR ${CMAKE_MATCH_2})
configure_file(version.cppm.in version.cppm @ONLY)

# The resource module (resource_list.cppm) declares the drivers the platform
# file supplies to the application.
target_sources(can_opener PRIVATE
    FILE_SET CXX_MODULES
    TYPE CXX_MODULES
    FILES resource_list.cppm
    FILE_SET generated_modules
    TYPE CXX_MODULES
    BASE_DIRS ${CMAKE_CURRENT_BINARY_DIR}
    FILES ${CMAKE_CURRENT_BINARY_DIR}/version.cppm
)

# The firmware runs on one thread with no RTOS, so function-local statics
# don't need the C++ runtime's thread-safe guards (__cxa_guard_acquire() and
# friends).
target_compile_options(can_opener PRIVATE -fno-threadsafe-statics)

libhal_apply_icf(can_opener)

if(CMAKE_CROSSCOMPILING)
    libhal_create_hex_file_from(can_opener)
    libhal_create_binary_file_from(can_opener)
    libhal_print_size_of(can_opener)
    libhal_create_disassembly_from(can_opener)
    libhal_create_disassembly_with_source_from(can_opener)
endif()
