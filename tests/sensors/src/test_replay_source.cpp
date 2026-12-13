// SPDX-License-Identifier: Apache-2.0

#include <zephyr/ztest.h>

#include <errno.h>
#include <math.h>

#include "sensors/replay_source.hpp"

using sensors::kBlockSize;
using sensors::kSampleRateHz;
using sensors::ReplaySource;
using sensors::SampleBlock;
using sensors::Scenario;

namespace {

constexpr Scenario kAllScenarios[] = {Scenario::normal, Scenario::imbalance,
				      Scenario::bearing_fault, Scenario::overheating};

constexpr double kPi = 3.14159265358979323846;
constexpr double kShaftHz = 25.0;

// Blocks covering a signal duration (ceil).
constexpr size_t blocks_for_seconds(unsigned s)
{
	return (static_cast<size_t>(s) * kSampleRateHz + kBlockSize - 1) / kBlockSize;
}

// Static: blocks are ~12 KB each, too large for the test thread stack.
SampleBlock block_a;
SampleBlock block_b;

// Exact float equality on purpose (not memcmp: float has no unique object
// representation). Same seed must give the same values.
bool x_equal(const SampleBlock &a, const SampleBlock &b)
{
	for (size_t i = 0; i < kBlockSize; ++i) {
		if (a.x[i] != b.x[i]) {
			return false;
		}
	}
	return true;
}

// Whole-block version of x_equal(), temperature included.
bool blocks_equal(const SampleBlock &a, const SampleBlock &b)
{
	for (size_t i = 0; i < kBlockSize; ++i) {
		if (a.x[i] != b.x[i] || a.y[i] != b.y[i] || a.z[i] != b.z[i]) {
			return false;
		}
	}
	return a.temperature_c == b.temperature_c;
}

double kurtosis_of_x(ReplaySource &src, size_t blocks)
{
	// Two passes over regenerated data would change the stream, so collect
	// raw moments in one pass and convert to central moments.
	double s1 = 0;
	double s2 = 0;
	double s3 = 0;
	double s4 = 0;
	size_t n = 0;
	for (size_t b = 0; b < blocks; ++b) {
		zassert_ok(src.read_block(block_a));
		for (const float xi : block_a.x) {
			const auto v = static_cast<double>(xi);
			s1 += v;
			s2 += v * v;
			s3 += v * v * v;
			s4 += v * v * v * v;
		}
		n += kBlockSize;
	}
	const double m = s1 / n;
	const double e2 = s2 / n;
	const double e3 = s3 / n;
	const double e4 = s4 / n;
	const double var = e2 - m * m;
	const double m4 = e4 - 4 * m * e3 + 6 * m * m * e2 - 3 * m * m * m * m;
	return m4 / (var * var);
}

// Index of the largest DFT magnitude bin in 1..N/2 of x (mean removed).
size_t dft_peak_bin(const float *x)
{
	double mean = 0;
	for (size_t i = 0; i < kBlockSize; ++i) {
		mean += static_cast<double>(x[i]);
	}
	mean /= kBlockSize;

	size_t best_bin = 0;
	double best_mag = -1.0;
	for (size_t k = 1; k <= kBlockSize / 2; ++k) {
		double re = 0;
		double im = 0;
		for (size_t i = 0; i < kBlockSize; ++i) {
			const double w = 2.0 * kPi * static_cast<double>(k * i % kBlockSize) /
					 kBlockSize;
			re += (static_cast<double>(x[i]) - mean) * cos(w);
			im -= (static_cast<double>(x[i]) - mean) * sin(w);
		}
		const double mag = re * re + im * im;
		if (mag > best_mag) {
			best_mag = mag;
			best_bin = k;
		}
	}
	return best_bin;
}

// Phase of the 1x tone in x relative to sin(2 pi 25 Hz t), t = 0 at block start.
double phase_of_1x(const float *x)
{
	double cs = 0;
	double cc = 0;
	for (size_t i = 0; i < kBlockSize; ++i) {
		const double w = 2.0 * kPi * kShaftHz * static_cast<double>(i) / kSampleRateHz;
		cs += static_cast<double>(x[i]) * sin(w);
		cc += static_cast<double>(x[i]) * cos(w);
	}
	return atan2(cc, cs);
}

} // namespace

ZTEST_SUITE(replay_source, nullptr, nullptr, nullptr, nullptr, nullptr);

// 1. Same seed gives identical blocks.
ZTEST(replay_source, test_same_seed_identical_blocks)
{
	for (Scenario s : kAllScenarios) {
		ReplaySource a{s, 42};
		ReplaySource b{s, 42};
		for (int blk = 0; blk < 5; ++blk) {
			zassert_ok(a.read_block(block_a));
			zassert_ok(b.read_block(block_b));
			zassert_true(blocks_equal(block_a, block_b), "%s: block %d differs", sensors::scenario_name(s), blk);
		}
	}
}

// 2. Different seeds give different blocks.
ZTEST(replay_source, test_different_seeds_differ)
{
	for (Scenario s : kAllScenarios) {
		ReplaySource a{s, 1};
		ReplaySource b{s, 2};
		zassert_ok(a.read_block(block_a));
		zassert_ok(b.read_block(block_b));
		zassert_false(x_equal(block_a, block_b), "%s: seeds 1 and 2 gave identical x", sensors::scenario_name(s));
	}
}

// 3. Every scenario stays within its documented limits, through and past its ramps.
ZTEST(replay_source, test_scenarios_within_documented_limits)
{
	const size_t blocks = blocks_for_seconds(150); // longest ramp is 120 s

	for (Scenario s : kAllScenarios) {
		const sensors::ScenarioLimits &lim = sensors::limits(s);
		ReplaySource src{s, 7};
		float xy_max = 0;
		float z_min = 100;
		float z_max = -100;
		float t_min = 1000;
		float t_max = -1000;

		for (size_t b = 0; b < blocks; ++b) {
			zassert_ok(src.read_block(block_a));
			t_min = fminf(t_min, block_a.temperature_c);
			t_max = fmaxf(t_max, block_a.temperature_c);
			for (size_t i = 0; i < kBlockSize; ++i) {
				xy_max = fmaxf(xy_max, fabsf(block_a.x[i]));
				xy_max = fmaxf(xy_max, fabsf(block_a.y[i]));
				z_min = fminf(z_min, block_a.z[i]);
				z_max = fmaxf(z_max, block_a.z[i]);
			}
		}

		const char *name = sensors::scenario_name(s);
		TC_PRINT("%-13s |xy|max=%.3f z=[%.3f, %.3f] temp=[%.2f, %.2f]\n", name,
			 (double)xy_max, (double)z_min, (double)z_max, (double)t_min,
			 (double)t_max);
		zassert_true(xy_max <= lim.xy_abs_max_g, "%s: |xy| %f", name, (double)xy_max);
		zassert_true(z_min >= lim.z_min_g, "%s: z min %f", name, (double)z_min);
		zassert_true(z_max <= lim.z_max_g, "%s: z max %f", name, (double)z_max);
		zassert_true(t_min >= lim.temp_min_c, "%s: temp min %f", name, (double)t_min);
		zassert_true(t_max <= lim.temp_max_c, "%s: temp max %f", name, (double)t_max);
	}
}

// Expected kurtosis of x (documented in replay_source.hpp), after the ramps.
ZTEST(replay_source, test_scenarios_have_documented_kurtosis)
{
	const size_t warmup = blocks_for_seconds(121);

	for (Scenario s : kAllScenarios) {
		const sensors::ScenarioLimits &lim = sensors::limits(s);
		ReplaySource src{s, 11};
		for (size_t b = 0; b < warmup; ++b) {
			zassert_ok(src.read_block(block_a));
		}
		const double k = kurtosis_of_x(src, 20);
		TC_PRINT("%-13s kurtosis(x)=%.3f\n", sensors::scenario_name(s), k);
		zassert_true(k >= static_cast<double>(lim.kurtosis_min) && k <= static_cast<double>(lim.kurtosis_max),
			     "%s: kurtosis %f", sensors::scenario_name(s), k);
	}
}

// 4. Imbalance has its spectral peak at 1x rpm, at the start and after the ramp.
ZTEST(replay_source, test_imbalance_peak_at_1x)
{
	const double expected_bin = kShaftHz * kBlockSize / kSampleRateHz; // ~7.7
	ReplaySource src{Scenario::imbalance, 3};

	zassert_ok(src.read_block(block_a));
	size_t peak = dft_peak_bin(block_a.x);
	TC_PRINT("start: peak bin %u (%.1f Hz), expected %.2f\n", (unsigned)peak,
		 peak * (double)kSampleRateHz / kBlockSize, expected_bin);
	zassert_true(fabs(static_cast<double>(peak) - expected_bin) <= 1.0, "start: peak bin %u", (unsigned)peak);

	for (size_t b = 0; b < blocks_for_seconds(61); ++b) {
		zassert_ok(src.read_block(block_a));
	}
	peak = dft_peak_bin(block_a.x);
	zassert_true(fabs(static_cast<double>(peak) - expected_bin) <= 1.0, "held: peak bin %u", (unsigned)peak);
}

// 5. set_scenario(): deferred to the next read_block(), last request wins,
//    scenario clock and shaft phase restart, invalid scenarios rejected.
ZTEST(replay_source, test_set_scenario_applies_at_next_block)
{
	ReplaySource src{Scenario::normal, 5};
	zassert_ok(src.read_block(block_a));

	// Requested, not yet applied.
	zassert_ok(src.set_scenario(Scenario::bearing_fault));
	zassert_equal(src.scenario(), Scenario::normal);

	// Last request before the next block wins.
	zassert_ok(src.set_scenario(Scenario::imbalance));
	zassert_ok(src.read_block(block_a));
	zassert_equal(src.scenario(), Scenario::imbalance);

	// Phase reset: one normal block left the shaft at ~4.3 rad; after the
	// switch the 1x tone must start again at phase 0.
	const double phase = phase_of_1x(block_a.x);
	TC_PRINT("1x phase after switch: %.3f rad\n", phase);
	zassert_true(fabs(phase) < 0.1, "1x phase %f, expected 0", phase);

	// Clock reset: heat up, then request overheating again: temperature
	// restarts from ambient.
	zassert_ok(src.set_scenario(Scenario::overheating));
	for (size_t b = 0; b < blocks_for_seconds(60); ++b) {
		zassert_ok(src.read_block(block_a));
	}
	zassert_true(block_a.temperature_c > 60.0f, "temp %f", (double)block_a.temperature_c);
	zassert_ok(src.set_scenario(Scenario::overheating));
	zassert_ok(src.read_block(block_a));
	zassert_true(block_a.temperature_c < 36.0f, "temp %f after reset",
		     (double)block_a.temperature_c);

	// No pending request: scenario and clock carry on.
	zassert_ok(src.read_block(block_b));
	zassert_equal(src.scenario(), Scenario::overheating);

	// Invalid scenario rejected, current one unchanged.
	zassert_equal(src.set_scenario(Scenario::count), -EINVAL);
	zassert_ok(src.read_block(block_a));
	zassert_equal(src.scenario(), Scenario::overheating);
}
