// SPDX-License-Identifier: Apache-2.0
//
// HealthMonitor transitions: dwell, hysteresis, no flapping, worst-of
// metrics, threshold validation. Default thresholds: velocity 1.8 / 4.5 mm/s,
// kurtosis 4 / 6, temperature 60 / 75 C.

#include <zephyr/ztest.h>

#include <math.h>

#include "health/health_monitor.hpp"

using health::HealthMonitor;
using health::Inputs;
using health::kDeescalateBlocks;
using health::kEscalateBlocks;
using health::Level;
using health::Metric;
using health::Thresholds;

namespace {

constexpr float kQuietKurtosis = 3.0f;
constexpr float kQuietTemp = 35.0f;

Inputs velocity(float v)
{
	return Inputs{v, kQuietKurtosis, kQuietTemp};
}

// Feed `n` blocks of velocity `v`; returns the number of level changes.
unsigned feed_velocity(HealthMonitor &m, float v, unsigned n)
{
	unsigned changes = 0;
	for (unsigned i = 0; i < n; ++i) {
		const Level before = m.level();
		m.update(velocity(v));
		changes += m.level() != before ? 1U : 0U;
	}
	return changes;
}

// Feed blocks until the level changes; returns how many it took (0 if it
// did not change within `limit`).
unsigned blocks_until_change(HealthMonitor &m, float v, unsigned limit = 100)
{
	const Level start = m.level();
	for (unsigned i = 1; i <= limit; ++i) {
		m.update(velocity(v));
		if (m.level() != start) {
			return i;
		}
	}
	return 0;
}

} // namespace

ZTEST_SUITE(health_monitor, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(health_monitor, test_starts_ok_with_default_thresholds)
{
	const HealthMonitor m;
	zassert_equal(m.level(), Level::ok);
	zassert_equal(m.trigger(), Metric::none);
	zassert_equal(m.thresholds().velocity.warn, 1.8f);
	zassert_equal(m.thresholds().velocity.alarm, 4.5f);
	zassert_equal(m.thresholds().kurtosis.warn, 4.0f);
	zassert_equal(m.thresholds().kurtosis.alarm, 6.0f);
	zassert_equal(m.thresholds().temperature.warn, 60.0f);
	zassert_equal(m.thresholds().temperature.alarm, 75.0f);
}

// OK -> WARN -> ALARM -> WARN -> OK, each step on exactly the dwell block.
ZTEST(health_monitor, test_full_cycle_with_dwell)
{
	HealthMonitor m;

	zassert_equal(blocks_until_change(m, 2.0f), kEscalateBlocks);
	zassert_equal(m.level(), Level::warn);
	zassert_equal(m.trigger(), Metric::velocity);

	zassert_equal(blocks_until_change(m, 5.0f), kEscalateBlocks);
	zassert_equal(m.level(), Level::alarm);

	// 3.0 is below 0.9 * 4.5 = 4.05, above 0.9 * 1.8: back to WARN.
	zassert_equal(blocks_until_change(m, 3.0f), kDeescalateBlocks);
	zassert_equal(m.level(), Level::warn);

	// 1.0 is below 0.9 * 1.8 = 1.62: back to OK.
	zassert_equal(blocks_until_change(m, 1.0f), kDeescalateBlocks);
	zassert_equal(m.level(), Level::ok);
	zassert_equal(m.trigger(), Metric::none);
}

ZTEST(health_monitor, test_ok_to_alarm_directly)
{
	HealthMonitor m;
	zassert_equal(blocks_until_change(m, 6.0f), kEscalateBlocks);
	zassert_equal(m.level(), Level::alarm);
}

// A run that mixes WARN and ALARM values escalates only to WARN: every block
// of the run must meet the level.
ZTEST(health_monitor, test_mixed_run_escalates_to_lowest_level)
{
	HealthMonitor m;
	m.update(velocity(6.0f));
	m.update(velocity(2.0f));
	const health::Status s = m.update(velocity(6.0f));
	zassert_equal(s.level, Level::warn);
	zassert_true(s.changed);
}

// From ALARM, a drop straight to a quiet value de-escalates to OK in one step.
ZTEST(health_monitor, test_alarm_to_ok_directly)
{
	HealthMonitor m;
	feed_velocity(m, 6.0f, kEscalateBlocks);
	zassert_equal(m.level(), Level::alarm);
	zassert_equal(blocks_until_change(m, 0.5f), kDeescalateBlocks);
	zassert_equal(m.level(), Level::ok);
}

// An escalation run interrupted by one quiet block starts again.
ZTEST(health_monitor, test_interrupted_run_does_not_escalate)
{
	HealthMonitor m;
	feed_velocity(m, 2.0f, kEscalateBlocks - 1);
	feed_velocity(m, 1.0f, 1);
	feed_velocity(m, 2.0f, kEscalateBlocks - 1);
	zassert_equal(m.level(), Level::ok);
	feed_velocity(m, 2.0f, 1);
	zassert_equal(m.level(), Level::warn);
}

// Hysteresis: ALARM is kept while the value stays at or above 90 % of 4.5.
ZTEST(health_monitor, test_hysteresis_holds_level)
{
	HealthMonitor m;
	feed_velocity(m, 5.0f, kEscalateBlocks);
	zassert_equal(m.level(), Level::alarm);

	zassert_equal(feed_velocity(m, 4.1f, 50), 0U); // 4.1 >= 4.05
	zassert_equal(m.level(), Level::alarm);

	zassert_equal(blocks_until_change(m, 4.0f), kDeescalateBlocks); // 4.0 < 4.05
	zassert_equal(m.level(), Level::warn);

	zassert_equal(feed_velocity(m, 1.65f, 50), 0U); // 1.65 >= 1.62
	zassert_equal(m.level(), Level::warn);
}

// No flapping: input oscillating around the WARN threshold every block.
ZTEST(health_monitor, test_no_flapping_around_threshold)
{
	HealthMonitor m;
	unsigned changes = 0;

	// From OK: never 3 blocks in a row above 1.8, so never WARN.
	for (unsigned i = 0; i < 200; ++i) {
		changes += feed_velocity(m, (i % 2U) == 0U ? 1.85f : 1.75f, 1);
	}
	zassert_equal(changes, 0U, "%u changes from OK", changes);
	zassert_equal(m.level(), Level::ok);

	// From WARN: 1.75 is still above 1.62, so WARN is never left.
	feed_velocity(m, 2.0f, kEscalateBlocks);
	zassert_equal(m.level(), Level::warn);
	changes = 0;
	for (unsigned i = 0; i < 200; ++i) {
		changes += feed_velocity(m, (i % 2U) == 0U ? 1.85f : 1.75f, 1);
	}
	zassert_equal(changes, 0U, "%u changes from WARN", changes);
	zassert_equal(m.level(), Level::warn);
}

// Bursts of 3 high and 2 low blocks: escalates once, then holds.
ZTEST(health_monitor, test_bursts_escalate_once)
{
	HealthMonitor m;
	unsigned changes = 0;
	for (unsigned burst = 0; burst < 40; ++burst) {
		changes += feed_velocity(m, 2.0f, 3);
		changes += feed_velocity(m, 1.0f, 2);
	}
	zassert_equal(changes, 1U, "%u changes", changes);
	zassert_equal(m.level(), Level::warn);
}

// Overall level is the worst metric; the trigger names it.
ZTEST(health_monitor, test_worst_metric_and_trigger)
{
	HealthMonitor m;
	for (uint32_t i = 0; i < kEscalateBlocks; ++i) {
		m.update(Inputs{2.0f, kQuietKurtosis, 80.0f}); // velocity WARN, temp ALARM
	}
	zassert_equal(m.level(), Level::alarm);
	zassert_equal(m.trigger(), Metric::temperature);
	zassert_equal(m.level(Metric::velocity), Level::warn);
	zassert_equal(m.level(Metric::kurtosis), Level::ok);

	// Same level on two metrics: the first in metric order is reported.
	for (uint32_t i = 0; i < kEscalateBlocks; ++i) {
		m.update(Inputs{5.0f, 7.0f, 80.0f});
	}
	zassert_equal(m.level(), Level::alarm);
	zassert_equal(m.trigger(), Metric::velocity);
}

ZTEST(health_monitor, test_kurtosis_alarm)
{
	HealthMonitor m;
	for (uint32_t i = 0; i < kEscalateBlocks; ++i) {
		m.update(Inputs{0.5f, 12.0f, kQuietTemp});
	}
	zassert_equal(m.level(), Level::alarm);
	zassert_equal(m.trigger(), Metric::kurtosis);
}

// NaN input neither escalates nor de-escalates, and breaks a dwell run.
ZTEST(health_monitor, test_nan_input_is_ignored)
{
	HealthMonitor m;
	zassert_equal(feed_velocity(m, NAN, 20), 0U);
	zassert_equal(m.level(), Level::ok);

	feed_velocity(m, 2.0f, kEscalateBlocks - 1);
	feed_velocity(m, NAN, 1);
	feed_velocity(m, 2.0f, kEscalateBlocks - 1);
	zassert_equal(m.level(), Level::ok);

	feed_velocity(m, 2.0f, kEscalateBlocks);
	zassert_equal(m.level(), Level::warn);
	zassert_equal(feed_velocity(m, NAN, 50), 0U);
	zassert_equal(m.level(), Level::warn);
}

ZTEST(health_monitor, test_set_thresholds_validation)
{
	HealthMonitor m;
	const Thresholds defaults = m.thresholds();

	Thresholds t;
	t.velocity = {4.5f, 1.8f}; // warn > alarm
	zassert_false(m.set_thresholds(t));
	t.velocity = {2.0f, 2.0f}; // warn == alarm
	zassert_false(m.set_thresholds(t));
	t.velocity = {0.0f, 2.0f}; // warn == 0
	zassert_false(m.set_thresholds(t));
	t.velocity = {-1.0f, 2.0f};
	zassert_false(m.set_thresholds(t));
	t.velocity = {1.0f, -2.0f};
	zassert_false(m.set_thresholds(t));
	t.velocity = {NAN, 2.0f};
	zassert_false(m.set_thresholds(t));
	t.velocity = {1.0f, NAN};
	zassert_false(m.set_thresholds(t));
	t.velocity = {1.0f, INFINITY};
	zassert_false(m.set_thresholds(t));
	t = Thresholds{};
	t.temperature = {80.0f, 70.0f}; // any metric is checked
	zassert_false(m.set_thresholds(t));

	// Rejected sets leave the thresholds unchanged.
	zassert_equal(m.thresholds().velocity.warn, defaults.velocity.warn);
	zassert_equal(m.thresholds().temperature.alarm, defaults.temperature.alarm);

	// Invalid thresholds in the constructor fall back to the defaults.
	const HealthMonitor fallback{t};
	zassert_equal(fallback.thresholds().temperature.warn, 60.0f);
}

// Valid thresholds apply from the next block, with the usual dwell.
ZTEST(health_monitor, test_set_thresholds_applies)
{
	HealthMonitor m;
	feed_velocity(m, 1.0f, 20);
	zassert_equal(m.level(), Level::ok);

	Thresholds t;
	t.velocity = {0.5f, 0.8f};
	zassert_true(m.set_thresholds(t));
	zassert_equal(m.thresholds().velocity.warn, 0.5f);
	zassert_equal(blocks_until_change(m, 1.0f), kEscalateBlocks);
	zassert_equal(m.level(), Level::alarm);
}
