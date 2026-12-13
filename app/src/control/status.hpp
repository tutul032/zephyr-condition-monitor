// SPDX-License-Identifier: Apache-2.0
//
// Latest health status, published by the health thread once per block and
// read by other threads (RPC getStatus, client attributes). A copy under a
// spinlock: readers never see a half-written snapshot.

#pragma once

#include "health/health_monitor.hpp"
#include "led/led.hpp"

namespace control {

struct Snapshot {
	health::Level level = health::Level::ok;
	health::Metric trigger = health::Metric::none;
	led::Color led = led::Color::off; // colour shown
	bool led_auto = true;             // false: led is a manual override
	health::Thresholds thresholds{};
};

// Health thread, after each block.
void publish(const Snapshot &s);

// Any thread. Defaults (as above) until the first publish().
Snapshot snapshot();

} // namespace control
