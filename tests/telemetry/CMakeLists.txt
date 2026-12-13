# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(test_telemetry LANGUAGES C CXX)

set(APP_SRC ${CMAKE_CURRENT_SOURCE_DIR}/../../app/src)

target_include_directories(app PRIVATE ${APP_SRC})

target_sources(app PRIVATE
  src/test_json.c
  src/test_record.cpp
  ${APP_SRC}/telemetry/telemetry_json.c
  ${APP_SRC}/telemetry/telemetry_record.cpp
  ${APP_SRC}/health/health_monitor.cpp
)
