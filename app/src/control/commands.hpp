// SPDX-License-Identifier: Apache-2.0
//
// Commands for the health thread from other threads (RPC on the mqtt thread).
//
// HealthMonitor and StatusIndicator are owned by the health thread and are
// not thread-safe, so other threads never call them: they post() a Command,
// and the health thread take()s and apply()s it before each block (latency
// at most one block, ~307 ms).

#pragma once

#include <cstdint>

#include "health/health_monitor.hpp"
#include "led/led.hpp"
#include "led/status_indicator.hpp"

namespace control {

struct Command {
	enum class Type : uint8_t { set_led, set_thresholds };

	Type type = Type::set_led;
	led::Color color = led::Color::off; // set_led, unless led_auto
	bool led_auto = false;              // set_led: clear the override
	health::Thresholds thresholds{};    // set_thresholds

	static Command led(led::Color c);
	static Command led_auto_mode();
	static Command set(const health::Thresholds &t);
};

// Set up the queue. Once, before any other call (pipeline::start()).
void init();

// Queue a command for the health thread. Never blocks.
// 0, or -EBUSY if the queue (CONFIG_APP_COMMAND_QUEUE_DEPTH) is full.
int post(const Command &cmd);

// Next queued command, if any. Never blocks. Health thread only.
bool take(Command &cmd);

// Drop all queued commands (tests).
void purge();

// Apply one command. Returns false if it was rejected (invalid thresholds),
// leaving everything unchanged. Health thread only.
bool apply(const Command &cmd, health::HealthMonitor &monitor, led::StatusIndicator &indicator);

} // namespace control
