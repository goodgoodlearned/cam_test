# ============================================================================
#  cam_test - ESP32-S3 gesture recognition
# ============================================================================
cmake_minimum_required(VERSION 3.16)

# ----------------------------------------------------------------------------
# Layered component search paths
#
# ESP-IDF only scans the first level under components/, while this project
# nests one more level to express the architecture:
#
#   components/bsp/<component>      board support
#   components/driver/<component>   chip drivers
#   components/service/<component>  services
#   components/app/<component>      application
#
# Each listed directory is a container; the directories inside it that hold a
# CMakeLists.txt are registered as components.
#
# Must be set before project() runs, because component discovery happens there.
# ----------------------------------------------------------------------------
set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/components/bsp"
    "${CMAKE_CURRENT_LIST_DIR}/components/driver"
    "${CMAKE_CURRENT_LIST_DIR}/components/service"
    "${CMAKE_CURRENT_LIST_DIR}/components/app"
)

# ----------------------------------------------------------------------------
# Compatibility shim for esp-dl 3.3.16
#
# esp-dl declares "idf >= 5.3" but its vision/image code uses MALLOC_CAP_SIMD,
# a capability flag that only exists in IDF 5.5+. On 5.4 the expression
# (MALLOC_CAP_DEFAULT | MALLOC_CAP_SIMD) is equivalent to MALLOC_CAP_DEFAULT,
# so defining it as 0 restores the intended behaviour with no side effects.
#
# Remove this once the project moves to IDF 5.5+.
# ----------------------------------------------------------------------------
add_compile_definitions(MALLOC_CAP_SIMD=0)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

project(cam_test VERSION 0.1.0)
