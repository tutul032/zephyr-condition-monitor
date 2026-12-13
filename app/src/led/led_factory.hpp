// SPDX-License-Identifier: Apache-2.0
//
// The only place that knows which concrete Led the board uses. Selection is
// by Kconfig (APP_LED_*), set per board in boards/*.conf.

#pragma once

#include "led/led.hpp"

namespace led {

// The board's status LED. Statically allocated; valid for the program's lifetime.
Led &default_led();

} // namespace led
