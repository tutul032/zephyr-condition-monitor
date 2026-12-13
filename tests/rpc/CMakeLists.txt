# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(test_rpc LANGUAGES C CXX)

set(APP_SRC ${CMAKE_CURRENT_SOURCE_DIR}/../../app/src)

target_include_directories(app PRIVATE ${APP_SRC})

target_sources(app PRIVATE
  src/test_rpc_json.c
  src/test_rpc_handler.cpp
  ${APP_SRC}/rpc/rpc_json.c
  ${APP_SRC}/rpc/rpc_handler.cpp
  ${APP_SRC}/control/commands.cpp
  ${APP_SRC}/control/status.cpp
  ${APP_SRC}/health/health_monitor.cpp
  ${APP_SRC}/led/status_indicator.cpp
  ${APP_SRC}/telemetry/telemetry_json.c
)
