// SPDX-License-Identifier: Apache-2.0
//
// control: the command queue to the health thread, apply(), and the status
// snapshot read by other threads.

#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include <errno.h>

#include "control/commands.hpp"
#include "control/status.hpp"
#include "health/health_monitor.hpp"
#include "led/status_indicator.hpp"

using control::Command;
using health::HealthMonitor;
using health::Inputs;
using health::Level;
using health::Thresholds;
using led::Color;
using led::StatusIndicator;

namespace {

class FakeLed final : public led::Led {
public:
	void set(Color c) override { color_ = c; }
	[[nodiscard]] Color color() const override { return color_; }

private:
	Color color_ = Color::off;
};

// Velocity between the default warn (1.8) and alarm (4.5); quiet otherwise.
const Inputs kWarnVelocity{3.0f, 3.0f, 25.0f};

void feed(HealthMonitor &m, StatusIndicator &ind, const Inputs &in, uint32_t n)
{
	for (uint32_t i = 0; i < n; ++i) {
		ind.show(m.update(in).level);
	}
}

Thresholds strict()
{
	Thresholds t;
	t.velocity = {1.0f, 2.0f};
	return t;
}

void before(void * /*fixture*/)
{
	control::purge();
}

void *setup()
{
	control::init();
	return nullptr;
}

} // namespace

ZTEST_SUITE(commands, nullptr, setup, before, nullptr, nullptr);

/* Queue */

ZTEST(commands, test_empty_take_is_false)
{
	Command cmd;
	zassert_false(control::take(cmd));
}

ZTEST(commands, test_fifo_order)
{
	zassert_ok(control::post(Command::led(Color::red)));
	zassert_ok(control::post(Command::set(strict())));
	zassert_ok(control::post(Command::led_auto_mode()));

	Command cmd;
	zassert_true(control::take(cmd));
	zassert_equal(cmd.type, Command::Type::set_led);
	zassert_equal(cmd.color, Color::red);
	zassert_false(cmd.led_auto);

	zassert_true(control::take(cmd));
	zassert_equal(cmd.type, Command::Type::set_thresholds);
	zassert_equal(cmd.thresholds.velocity.warn, 1.0f);
	zassert_equal(cmd.thresholds.velocity.alarm, 2.0f);

	zassert_true(control::take(cmd));
	zassert_equal(cmd.type, Command::Type::set_led);
	zassert_true(cmd.led_auto);

	zassert_false(control::take(cmd));
}

ZTEST(commands, test_full_queue_is_busy)
{
	for (int i = 0; i < CONFIG_APP_COMMAND_QUEUE_DEPTH; ++i) {
		zassert_ok(control::post(Command::led(Color::yellow)), "post %d", i);
	}
	zassert_equal(control::post(Command::led(Color::red)), -EBUSY);

	// The rejected command was not queued; the queue works again once drained.
	Command cmd;
	int n = 0;
	while (control::take(cmd)) {
		zassert_equal(cmd.color, Color::yellow);
		++n;
	}
	zassert_equal(n, CONFIG_APP_COMMAND_QUEUE_DEPTH);
	zassert_ok(control::post(Command::led(Color::red)));
}

namespace {

K_THREAD_STACK_DEFINE(poster_stack, 1024);
k_thread poster;

void poster_entry(void * /*p1*/, void * /*p2*/, void * /*p3*/)
{
	(void)control::post(Command::led(Color::red));
}

} // namespace

ZTEST(commands, test_post_from_another_thread)
{
	k_thread_create(&poster, poster_stack, K_THREAD_STACK_SIZEOF(poster_stack), poster_entry,
			nullptr, nullptr, nullptr, K_PRIO_PREEMPT(1), 0, K_NO_WAIT);
	zassert_ok(k_thread_join(&poster, K_SECONDS(1)));

	Command cmd;
	zassert_true(control::take(cmd));
	zassert_equal(cmd.color, Color::red);
}

/* apply() */

ZTEST(commands, test_led_override_survives_state_changes)
{
	FakeLed led;
	HealthMonitor m;
	StatusIndicator ind{led};
	ind.show(m.level());

	zassert_true(control::apply(Command::led(Color::red), m, ind));
	zassert_equal(led.color(), Color::red);
	zassert_true(ind.overridden());

	feed(m, ind, kWarnVelocity, health::kEscalateBlocks);
	zassert_equal(m.level(), Level::warn);
	zassert_equal(led.color(), Color::red, "override replaced by state colour");

	zassert_true(control::apply(Command::led(Color::off), m, ind));
	zassert_equal(led.color(), Color::off);
}

ZTEST(commands, test_led_auto_restores_state_colour)
{
	FakeLed led;
	HealthMonitor m;
	StatusIndicator ind{led};
	ind.show(m.level());

	zassert_true(control::apply(Command::led(Color::red), m, ind));
	feed(m, ind, kWarnVelocity, health::kEscalateBlocks);
	zassert_true(control::apply(Command::led_auto_mode(), m, ind));
	zassert_false(ind.overridden());
	zassert_equal(led.color(), Color::yellow);
	zassert_equal(ind.color(), Color::yellow);
}

ZTEST(commands, test_thresholds_apply_from_next_update)
{
	FakeLed led;
	HealthMonitor m;
	StatusIndicator ind{led};
	const Inputs in{1.5f, 3.0f, 25.0f}; // OK by default, ALARM with strict()

	feed(m, ind, in, health::kEscalateBlocks);
	zassert_equal(m.level(), Level::ok);

	zassert_true(control::apply(Command::set(strict()), m, ind));
	zassert_equal(m.thresholds().velocity.warn, 1.0f);
	zassert_equal(m.level(), Level::ok, "levels change only on update()");

	feed(m, ind, in, health::kEscalateBlocks);
	zassert_equal(m.level(), Level::warn);
	zassert_equal(led.color(), Color::yellow);
}

ZTEST(commands, test_invalid_thresholds_rejected)
{
	FakeLed led;
	HealthMonitor m;
	StatusIndicator ind{led};
	Thresholds bad;
	bad.kurtosis = {6.0f, 4.0f}; // warn > alarm

	zassert_false(control::apply(Command::set(bad), m, ind));
	zassert_equal(m.thresholds().kurtosis.warn, 4.0f);
	zassert_equal(m.thresholds().kurtosis.alarm, 6.0f);
}

/* Status snapshot */

ZTEST(commands, test_snapshot_round_trip)
{
	control::Snapshot s;
	s.level = Level::alarm;
	s.trigger = health::Metric::kurtosis;
	s.led = Color::red;
	s.led_auto = false;
	s.thresholds = strict();
	control::publish(s);

	const control::Snapshot got = control::snapshot();
	zassert_equal(got.level, Level::alarm);
	zassert_equal(got.trigger, health::Metric::kurtosis);
	zassert_equal(got.led, Color::red);
	zassert_false(got.led_auto);
	zassert_equal(got.thresholds.velocity.alarm, 2.0f);
	zassert_equal(got.thresholds.temperature.alarm, 75.0f);
}
