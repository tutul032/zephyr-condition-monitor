# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(test_health LANGUAGES C CXX)

set(APP_SRC ${CMAKE_CURRENT_SOURCE_DIR}/../../app/src)

target_include_directories(app PRIVATE ${APP_SRC})

# Pure C++ units, plus the command queue and status snapshot that connect
# them to other threads (control/, needs the kernel for k_msgq/spinlock).
target_sources(app PRIVATE
  src/test_health_monitor.cpp
  src/test_status_indicator.cpp
  src/test_commands.cpp
  ${APP_SRC}/health/health_monitor.cpp
  ${APP_SRC}/led/status_indicator.cpp
  ${APP_SRC}/control/commands.cpp
  ${APP_SRC}/control/status.cpp
)
