// SPDX-License-Identifier: Apache-2.0

#include "led/led_factory.hpp"

#ifdef CONFIG_APP_LED_LOG
#include "led/log_led.hpp"
#endif

namespace led {

#ifdef CONFIG_APP_LED_LOG

namespace {
LogLed log_led;
} // namespace

Led &default_led()
{
	return log_led;
}

#else
#error "No status LED selected (CONFIG_APP_LED_*)"
#endif

} // namespace led
