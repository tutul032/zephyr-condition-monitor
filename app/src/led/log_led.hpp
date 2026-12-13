// SPDX-License-Identifier: Apache-2.0
//
// Virtual LED: logs colour changes and keeps the colour for telemetry.

#pragma once

#include <zephyr/sys/atomic.h>

#include "led/led.hpp"

namespace led {

class LogLed final : public Led {
public:
	constexpr LogLed() = default;

	void set(Color c) override;
	[[nodiscard]] Color color() const override;

private:
	atomic_t color_ = ATOMIC_INIT(static_cast<atomic_val_t>(Color::off));
};

} // namespace led
