# Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
cmake_minimum_required(VERSION 3.20)
project(mobile_usb_camera_protocol LANGUAGES CXX)

add_library(mobile_usb_camera_protocol STATIC packet_header.cpp)
# Linked into a shared OBS module, so the objects must be position independent.
set_target_properties(mobile_usb_camera_protocol PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_features(mobile_usb_camera_protocol PUBLIC cxx_std_17)
target_include_directories(mobile_usb_camera_protocol PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}")

if(MSVC)
    target_compile_options(mobile_usb_camera_protocol PRIVATE /W4 /permissive-)
else()
    target_compile_options(mobile_usb_camera_protocol PRIVATE
        -Wall -Wextra -Wpedantic -Wconversion)
endif()
