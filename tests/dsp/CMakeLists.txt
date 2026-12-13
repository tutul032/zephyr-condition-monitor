# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(test_dsp LANGUAGES C CXX)

set(APP_SRC ${CMAKE_CURRENT_SOURCE_DIR}/../../app/src)

target_include_directories(app PRIVATE ${APP_SRC})

target_sources(app PRIVATE
  src/test_features.c
  src/test_scenarios.cpp
  src/test_health_e2e.cpp
  ${APP_SRC}/dsp/features.c
  ${APP_SRC}/sensors/replay_source.cpp
  ${APP_SRC}/health/health_monitor.cpp
)
