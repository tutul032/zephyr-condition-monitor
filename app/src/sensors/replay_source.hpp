// SPDX-License-Identifier: Apache-2.0
//
// ReplaySource: deterministic synthetic IIS3DWB-like vibration + temperature.
//
// Machine model: rotating machine at 1500 rpm (1x = 25 Hz), sensor mounted
// flat so z carries +1 g gravity, x/y are radial, z is axial. Sample rate
// kSampleRateHz (3333 Hz), see sample_source.hpp.
//
// Noise: every sample gets broadband noise built from the sum of 12 uniform
// values in [0,1) minus 6. That has unit variance, a kurtosis of
// 3 - 1.2/12 = 2.9 (close to Gaussian, 3.0) and is bounded to +/-6 sigma, so
// the limits below are hard guarantees, not probabilities.
// Noise sigma: 0.015 g on every axis, 0.05 C on temperature.
//
// Time is the scenario clock: samples generated since the scenario started,
// not wall time. Ramps below are in signal seconds. Temperature is computed
// once per block from the clock at the block's first sample.
//
// Scenarios (time t in signal seconds since the scenario started):
//
//   normal - healthy machine, stationary.
//     x = 0.008 sin(1x) + 0.003 sin(2x) + noise
//     y = 0.008 cos(1x) + 0.003 cos(2x) + noise
//     z = 1 + 0.3 * 0.008 sin(1x) + noise
//     temp = 35 + 0.5 sin(2 pi t / 600 s) + noise
//     Broadband noise dominates the tones, so kurtosis of x ~2.9.
//
//   imbalance - mass imbalance: a rotating force at 1x, so x and y see the
//     1x tone in quadrature; axial z sees little of it. The 1x amplitude A
//     rises linearly from 0.05 g to 0.5 g over 60 s, then holds.
//     x = A sin(1x) + 0.003 sin(2x) + noise
//     y = A cos(1x) + 0.003 cos(2x) + noise
//     z = 1 + 0.1 A sin(1x) + noise
//     temp = normal + 3 C * ramp (friction rises with the imbalance)
//     The 1x sine dominates, so kurtosis of x falls toward 1.5 (pure sine).
//     The spectral peak is at 1x (25 Hz).
//
//   bearing_fault - outer-race defect. Each time a rolling element passes
//     the defect (BPFO = 3.58x = 89.5 Hz) it strikes the structure, which
//     rings at its 1 kHz resonance and decays with tau = 1 ms:
//     r = a exp(-k / (tau fs)) sin(2 pi 1000 Hz k / fs), k = samples since
//     the strike, a drawn per strike uniformly in [0.6, 1.0) g.
//     x = normal x + r;  y = normal y + 0.6 r;  z = normal z + 0.3 r
//     temp = normal + 5 C rising linearly over 120 s, then holding
//     Short, sharp impulses: kurtosis of x well above 3 (~16).
//     At 3.3 samples per resonance cycle the largest sample of a strike is
//     ~0.7 a, so sampled peaks of x reach ~0.75 g, not 1 g.
//
//   overheating - vibration as normal; temperature ramps from 35 C at
//     0.5 C/s and holds at 85 C after 100 s (cooling or lubrication failure).
//
// Guaranteed ranges and expected kurtosis are in kLimits below; the ztest
// suite in tests/sensors checks every value against that table.

#pragma once

#include <zephyr/sys/atomic.h>

#include <cstdint>

#include "sensors/sample_source.hpp"
#include "sensors/scenario_control.hpp"

namespace sensors {

struct ScenarioLimits {
	float xy_abs_max_g; // |x| and |y| never exceed this
	float z_min_g;      // z stays in [z_min_g, z_max_g]
	float z_max_g;
	float temp_min_c;   // temperature stays in [temp_min_c, temp_max_c]
	float temp_max_c;
	float kurtosis_min; // expected kurtosis of x once ramps have finished,
	float kurtosis_max; // over >= 20 blocks (statistical, not a hard bound)
};

// Indexed by Scenario.
inline constexpr ScenarioLimits kLimits[] = {
	// normal: |x| <= 0.008 + 0.003 + 6*0.015 = 0.101; temp 35 +/- (0.5 + 0.3)
	{0.12f, 0.88f, 1.12f, 34.0f, 36.0f, 2.7f, 3.1f},
	// imbalance: |x| <= 0.5 + 0.003 + 0.09 = 0.593; temp up to 38.8
	{0.65f, 0.85f, 1.15f, 34.0f, 39.0f, 1.4f, 1.7f},
	// bearing_fault: |x| <= 1.0 + 0.101; z 1 +/- (0.3 + 0.0924); temp up to 40.8
	{1.20f, 0.60f, 1.40f, 34.0f, 41.0f, 8.0f, 30.0f},
	// overheating: vibration as normal; temp 34.2 .. 85.8
	{0.12f, 0.88f, 1.12f, 34.0f, 86.0f, 2.7f, 3.1f},
};
static_assert(sizeof(kLimits) / sizeof(kLimits[0]) == static_cast<size_t>(Scenario::count));

constexpr const ScenarioLimits &limits(Scenario s)
{
	return kLimits[static_cast<size_t>(s)];
}

class ReplaySource final : public SampleSource, public ScenarioControl {
public:
	// constexpr so a static instance is constant-initialised (no static
	// constructor needed).
	constexpr ReplaySource(Scenario initial, uint32_t seed)
		: current_(static_cast<atomic_val_t>(initial)), requested_(kNoRequest),
		  rng_(seed_to_state(seed))
	{
	}

	int read_block(SampleBlock &out) override;
	int set_scenario(Scenario s) override;
	Scenario scenario() const override;

private:
	static constexpr atomic_val_t kNoRequest = -1;

	// Spreads small seeds (1, 2, 3...) over the state space; never returns 0,
	// which is a fixed point of xorshift32.
	static constexpr uint32_t seed_to_state(uint32_t seed)
	{
		uint32_t z = seed + 0x9E3779B9u;
		z = (z ^ (z >> 16)) * 0x85EBCA6Bu;
		z = (z ^ (z >> 13)) * 0xC2B2AE35u;
		z ^= z >> 16;
		return z != 0u ? z : 0x6D2B79F5u;
	}

	void apply_pending_request();
	uint32_t next_random();
	float uniform();      // [0, 1)
	float bounded_noise(); // unit variance, in [-6, 6)

	atomic_t current_;   // Scenario being generated
	atomic_t requested_; // Scenario requested by set_scenario(), or kNoRequest
	uint32_t rng_;

	// Scenario clock and signal state, reset when a scenario is applied.
	uint64_t samples_ = 0;      // samples generated since the scenario started
	float phase_1x_ = 0.0f;     // shaft angle, rad, in [0, 2 pi)
	float until_strike_ = 0.0f; // samples until the next bearing strike
	uint32_t ring_k_ = 0;       // samples since the last strike
	float ring_amp_ = 0.0f;     // amplitude of the last strike, g
};

} // namespace sensors
