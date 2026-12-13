// SPDX-License-Identifier: Apache-2.0
//
// End to end without threads: ReplaySource -> dsp_compute (x, y) ->
// HealthMonitor, with the inputs built as in the health thread
// (app/src/pipeline/pipeline.cpp): max of x and y for velocity and kurtosis.

#include <zephyr/ztest.h>

#include <math.h>

#include "dsp/features.h"
#include "health/health_monitor.hpp"
#include "sensors/replay_source.hpp"

using health::HealthMonitor;
using health::Level;
using sensors::kBlockSize;
using sensors::kSampleRateHz;
using sensors::ReplaySource;
using sensors::SampleBlock;
using sensors::Scenario;

namespace {

constexpr double kBlockSeconds = static_cast<double>(kBlockSize) / kSampleRateHz;
constexpr unsigned kTenMinutesBlocks = 1950; // 1950 * 0.307 s = 599 s
constexpr unsigned kAlarmLimitBlocks = 2000;

// Static: ~12 KB, too large for the test thread stack.
SampleBlock block;
dsp_features fx;
dsp_features fy;

health::Inputs next_inputs(ReplaySource &src)
{
	zassert_ok(src.read_block(block));
	zassert_ok(dsp_compute(block.x, kBlockSize, &fx));
	zassert_ok(dsp_compute(block.y, kBlockSize, &fy));
	return health::Inputs{fmaxf(fx.velocity_rms, fy.velocity_rms),
			      fmaxf(fx.kurtosis, fy.kurtosis), block.temperature_c};
}

// Blocks until ALARM (1-based), or 0 if not reached within the limit.
unsigned blocks_to_alarm(Scenario s, uint32_t seed, health::Metric &trigger)
{
	ReplaySource src{s, seed};
	HealthMonitor mon;
	for (unsigned b = 1; b <= kAlarmLimitBlocks; ++b) {
		const health::Status st = mon.update(next_inputs(src));
		if (st.level == Level::alarm) {
			trigger = st.trigger;
			return b;
		}
	}
	return 0;
}

void check_reaches_alarm(Scenario s, uint32_t seed)
{
	health::Metric trigger = health::Metric::none;
	const unsigned b = blocks_to_alarm(s, seed, trigger);
	const char *name = sensors::scenario_name(s);

	TC_PRINT("%s: ALARM(%s) after %u blocks = %.1f s\n", name, health::metric_name(trigger), b,
		 b * kBlockSeconds);
	zassert_true(b > 0, "%s: no ALARM within %u blocks", name, kAlarmLimitBlocks);
}

void *setup()
{
	zassert_ok(dsp_init());
	return nullptr;
}

} // namespace

ZTEST_SUITE(health_e2e, nullptr, setup, nullptr, nullptr, nullptr);

// Normal stays OK on every block for 10 minutes of signal.
ZTEST(health_e2e, test_normal_stays_ok_for_10_minutes)
{
	ReplaySource src{Scenario::normal, 31};
	HealthMonitor mon;
	float vel_max = 0.0f;
	float kurt_max = 0.0f;
	float temp_max = 0.0f;

	for (unsigned b = 0; b < kTenMinutesBlocks; ++b) {
		const health::Inputs in = next_inputs(src);
		vel_max = fmaxf(vel_max, in.velocity_rms_mm_s);
		kurt_max = fmaxf(kurt_max, in.kurtosis);
		temp_max = fmaxf(temp_max, in.temperature_c);
		const health::Status st = mon.update(in);
		zassert_equal(st.level, Level::ok, "block %u: %s(%s)", b,
			      health::level_name(st.level), health::metric_name(st.trigger));
	}
	TC_PRINT("normal: OK for %u blocks = %.0f s; max vel=%.2f mm/s kurt=%.2f temp=%.1f C\n",
		 kTenMinutesBlocks, kTenMinutesBlocks * kBlockSeconds,
		 static_cast<double>(vel_max), static_cast<double>(kurt_max),
		 static_cast<double>(temp_max));
}

ZTEST(health_e2e, test_bearing_fault_reaches_alarm)
{
	check_reaches_alarm(Scenario::bearing_fault, 32);
}

ZTEST(health_e2e, test_imbalance_reaches_alarm)
{
	check_reaches_alarm(Scenario::imbalance, 33);
}

ZTEST(health_e2e, test_overheating_reaches_alarm)
{
	check_reaches_alarm(Scenario::overheating, 34);
}
