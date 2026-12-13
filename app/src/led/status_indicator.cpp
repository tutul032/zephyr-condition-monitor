// SPDX-License-Identifier: Apache-2.0

#include "led/status_indicator.hpp"

namespace led {

void StatusIndicator::apply(Color c)
{
	// Only touch the LED on a change.
	if (!shown_ || c != last_) {
		led_.set(c);
		last_ = c;
		shown_ = true;
	}
}

void StatusIndicator::show(health::Level l)
{
	level_ = l;
	if (!overridden_) {
		apply(color_for(l));
	}
}

void StatusIndicator::set_override(Color c)
{
	overridden_ = true;
	apply(c);
}

void StatusIndicator::clear_override()
{
	overridden_ = false;
	apply(color_for(level_));
}

} // namespace led
