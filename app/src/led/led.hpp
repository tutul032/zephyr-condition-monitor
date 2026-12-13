// SPDX-License-Identifier: Apache-2.0
//
// Status LED abstraction. Application code uses Led only; the concrete LED
// (LogLed today, a GPIO LED on hardware later) comes from led_factory.hpp.

#pragma once

#include <cstdint>

namespace led {

enum class Color : uint8_t { off = 0, green, yellow, red };

constexpr const char *color_name(Color c)
{
	switch (c) {
	case Color::off:
		return "off";
	case Color::green:
		return "green";
	case Color::yellow:
		return "yellow";
	case Color::red:
		return "red";
	}
	return "?";
}

class Led {
public:
	// Show `c`. Called from one thread (the health thread).
	virtual void set(Color c) = 0;

	// Colour shown now. Safe to call from any thread (telemetry).
	[[nodiscard]] virtual Color color() const = 0;

protected:
	// Not virtual: LEDs are static objects, never deleted through Led.
	~Led() = default;
};

} // namespace led
