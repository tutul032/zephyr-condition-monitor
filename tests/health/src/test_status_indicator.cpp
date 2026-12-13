// SPDX-License-Identifier: Apache-2.0
//
// StatusIndicator: LED colour follows the health level unless overridden.

#include <zephyr/ztest.h>

#include "led/status_indicator.hpp"

using health::Level;
using led::Color;
using led::StatusIndicator;

namespace {

class FakeLed final : public led::Led {
public:
	void set(Color c) override
	{
		color_ = c;
		++sets_;
	}
	[[nodiscard]] Color color() const override { return color_; }
	[[nodiscard]] unsigned sets() const { return sets_; }

private:
	Color color_ = Color::off;
	unsigned sets_ = 0;
};

} // namespace

ZTEST_SUITE(status_indicator, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(status_indicator, test_follows_level)
{
	FakeLed led;
	StatusIndicator ind{led};

	ind.show(Level::ok);
	zassert_equal(led.color(), Color::green);
	ind.show(Level::warn);
	zassert_equal(led.color(), Color::yellow);
	ind.show(Level::alarm);
	zassert_equal(led.color(), Color::red);
	ind.show(Level::ok);
	zassert_equal(led.color(), Color::green);
}

ZTEST(status_indicator, test_sets_led_only_on_change)
{
	FakeLed led;
	StatusIndicator ind{led};

	for (int i = 0; i < 10; ++i) {
		ind.show(Level::ok);
	}
	zassert_equal(led.sets(), 1U);
	ind.show(Level::warn);
	ind.show(Level::warn);
	zassert_equal(led.sets(), 2U);
}

ZTEST(status_indicator, test_override_wins_until_cleared)
{
	FakeLed led;
	StatusIndicator ind{led};
	ind.show(Level::ok);

	ind.set_override(Color::red);
	zassert_true(ind.overridden());
	zassert_equal(led.color(), Color::red);

	// Level changes are remembered but not shown.
	ind.show(Level::warn);
	zassert_equal(led.color(), Color::red);
	ind.show(Level::ok);
	zassert_equal(led.color(), Color::red);

	// A new override replaces the old one.
	ind.set_override(Color::off);
	zassert_equal(led.color(), Color::off);

	// Clearing shows the colour for the latest level.
	ind.show(Level::alarm);
	ind.clear_override();
	zassert_false(ind.overridden());
	zassert_equal(led.color(), Color::red);
	ind.show(Level::ok);
	zassert_equal(led.color(), Color::green);
}

ZTEST(status_indicator, test_override_same_colour_as_state)
{
	FakeLed led;
	StatusIndicator ind{led};
	ind.show(Level::warn);
	const unsigned sets = led.sets();

	ind.set_override(Color::yellow); // same colour: LED not touched again
	ind.clear_override();
	zassert_equal(led.sets(), sets);
	zassert_equal(led.color(), Color::yellow);
}
