// SPDX-License-Identifier: Apache-2.0

#include "led/log_led.hpp"

#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(led, LOG_LEVEL_INF);

namespace led {

void LogLed::set(Color c)
{
	const auto old = static_cast<Color>(atomic_set(&color_, static_cast<atomic_val_t>(c)));
	if (old != c) {
		LOG_INF("LED %s -> %s", color_name(old), color_name(c));
	}
}

Color LogLed::color() const
{
	return static_cast<Color>(atomic_get(&color_));
}

} // namespace led
