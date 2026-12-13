# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(zephyr_condition_monitor LANGUAGES C CXX)

target_include_directories(app PRIVATE src)

target_sources(app PRIVATE
  src/main.cpp
  src/sensors/replay_source.cpp
  src/sensors/source_factory.cpp
  src/control/commands.cpp
  src/control/status.cpp
  src/dsp/features.c
  src/health/health_monitor.cpp
  src/led/led_factory.cpp
  src/led/log_led.cpp
  src/led/status_indicator.cpp
  src/pipeline/pipeline.cpp
  src/transport/transport_factory.cpp
)

# Concrete telemetry transport, chosen per board (boards/*.conf).
target_sources_ifdef(CONFIG_APP_TRANSPORT_NULL app PRIVATE
  src/transport/null_transport.cpp
)
target_sources_ifdef(CONFIG_APP_TRANSPORT_MQTT app PRIVATE
  src/transport/mqtt_transport.cpp
  src/rpc/rpc_handler.cpp
  src/rpc/rpc_json.c
  src/telemetry/telemetry_json.c
  src/telemetry/telemetry_record.cpp
)
