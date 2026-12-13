// SPDX-License-Identifier: Apache-2.0
//
// Drives a Led from the health level: OK green, WARN yellow, ALARM red,
// unless a manual override (RPC, #6) is set.
//
// Pure C++. Not thread-safe: owned by the health thread; overrides from other
// threads are sent to it, not applied directly.

#pragma once

#include "health/health_monitor.hpp"
#include "led/led.hpp"

namespace led {

constexpr Color color_for(health::Level l)
{
	switch (l) {
	case health::Level::ok:
		return Color::green;
	case health::Level::warn:
		return Color::yellow;
	case health::Level::alarm:
		return Color::red;
	}
	return Color::off;
}

class StatusIndicator {
public:
	explicit StatusIndicator(Led &led) : led_(led) {}

	// Show the colour for `l`, unless overridden (then `l` is only remembered).
	void show(health::Level l);

	// Show `c` regardless of the health level until clear_override().
	void set_override(Color c);
	// Back to the colour for the last level passed to show().
	void clear_override();

	[[nodiscard]] bool overridden() const { return overridden_; }
	// Colour last set on the LED (the override colour while overridden).
	[[nodiscard]] Color color() const { return last_; }

private:
	void apply(Color c);

	Led &led_;
	health::Level level_ = health::Level::ok;
	bool overridden_ = false;
	bool shown_ = false; // nothing set on the LED yet
	Color last_ = Color::off;
};

} // namespace led
