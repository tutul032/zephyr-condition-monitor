# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(test_health LANGUAGES C CXX)

set(APP_SRC ${CMAKE_CURRENT_SOURCE_DIR}/../../app/src)

target_include_directories(app PRIVATE ${APP_SRC})

# Pure C++ units only: no Zephyr-specific app code.
target_sources(app PRIVATE
  src/test_health_monitor.cpp
  src/test_status_indicator.cpp
  ${APP_SRC}/health/health_monitor.cpp
  ${APP_SRC}/led/status_indicator.cpp
)
