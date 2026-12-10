// SPDX-License-Identifier: Apache-2.0

#include "sensors/replay_source.hpp"

#include <errno.h>
#include <math.h>

namespace sensors {

namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 2.0f * kPi;
constexpr float kFs = static_cast<float>(kSampleRateHz);

// Machine
constexpr float kShaftHz = 1500.0f / 60.0f; // 1x
constexpr float kPhaseStep1x = kTwoPi * kShaftHz / kFs;

// Healthy vibration and noise
constexpr float kNormal1xG = 0.008f;
constexpr float kNormal2xG = 0.003f;
constexpr float kAxial1xGain = 0.3f;
constexpr float kNoiseSigmaG = 0.015f;

// Imbalance
constexpr float kImbalanceStartG = 0.05f;
constexpr float kImbalanceEndG = 0.5f;
constexpr float kImbalanceRampS = 60.0f;
constexpr float kImbalanceAxialGain = 0.1f;
constexpr float kImbalanceTempRiseC = 3.0f;

// Bearing outer-race fault
constexpr float kBpfoHz = 3.58f * kShaftHz;
constexpr float kStrikePeriodSamples = kFs / kBpfoHz;
constexpr float kResonanceHz = 1000.0f;
constexpr float kResonanceStep = kTwoPi * kResonanceHz / kFs;
constexpr float kRingTauSamples = 0.001f * kFs;
constexpr uint32_t kRingSamples = 40; // exp(-40 / 3.33) < 1e-5: ring is over
constexpr float kStrikeMinG = 0.6f;
constexpr float kStrikeSpanG = 0.4f;
constexpr float kBearingYGain = 0.6f;
constexpr float kBearingZGain = 0.3f;
constexpr float kBearingTempRiseC = 5.0f;
constexpr float kBearingTempRampS = 120.0f;

// Temperature
constexpr float kAmbientC = 35.0f;
constexpr float kDriftC = 0.5f;
constexpr float kDriftPeriodS = 600.0f;
constexpr float kTempNoiseSigmaC = 0.05f;
constexpr float kOverheatRateCPerS = 0.5f;
constexpr float kOverheatMaxRiseC = 50.0f;

float ramp(float t_s, float duration_s)
{
	return t_s >= duration_s ? 1.0f : t_s / duration_s;
}

} // namespace

int ReplaySource::set_scenario(Scenario s)
{
	if (static_cast<uint8_t>(s) >= static_cast<uint8_t>(Scenario::count)) {
		return -EINVAL;
	}
	atomic_set(&requested_, static_cast<atomic_val_t>(s));
	return 0;
}

Scenario ReplaySource::scenario() const
{
	return static_cast<Scenario>(atomic_get(&current_));
}

void ReplaySource::apply_pending_request()
{
	// Exchange, so a request arriving during this call is kept for the next
	// block rather than lost.
	const atomic_val_t req = atomic_set(&requested_, kNoRequest);
	if (req == kNoRequest) {
		return;
	}
	atomic_set(&current_, req);
	samples_ = 0;
	phase_1x_ = 0.0f;
	until_strike_ = 0.0f;
	ring_k_ = 0;
	ring_amp_ = 0.0f;
}

uint32_t ReplaySource::next_random()
{
	// xorshift32 (Marsaglia 2003)
	uint32_t x = rng_;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	rng_ = x;
	return x;
}

float ReplaySource::uniform()
{
	// Top 24 bits: exactly representable in a float, result in [0, 1).
	return static_cast<float>(next_random() >> 8) * (1.0f / 16777216.0f);
}

float ReplaySource::bounded_noise()
{
	float sum = 0.0f;
	for (int i = 0; i < 12; ++i) {
		sum += uniform();
	}
	return sum - 6.0f;
}

int ReplaySource::read_block(SampleBlock &out)
{
	apply_pending_request();

	const auto s = static_cast<Scenario>(atomic_get(&current_));
	const float t0_s = static_cast<float>(samples_) / kFs;

	// Temperature for this block
	float temp = kAmbientC + kDriftC * sinf(kTwoPi * t0_s / kDriftPeriodS);
	switch (s) {
	case Scenario::imbalance:
		temp += kImbalanceTempRiseC * ramp(t0_s, kImbalanceRampS);
		break;
	case Scenario::bearing_fault:
		temp += kBearingTempRiseC * ramp(t0_s, kBearingTempRampS);
		break;
	case Scenario::overheating:
		temp += fminf(kOverheatRateCPerS * t0_s, kOverheatMaxRiseC);
		break;
	default:
		break;
	}
	out.temperature_c = temp + kTempNoiseSigmaC * bounded_noise();

	for (size_t i = 0; i < kBlockSize; ++i) {
		const float t_s = static_cast<float>(samples_) / kFs;
		const float phase_2x = 2.0f * phase_1x_;

		float a1 = kNormal1xG;
		float axial_gain = kAxial1xGain;
		if (s == Scenario::imbalance) {
			a1 = kImbalanceStartG +
			     (kImbalanceEndG - kImbalanceStartG) * ramp(t_s, kImbalanceRampS);
			axial_gain = kImbalanceAxialGain;
		}

		const float s1 = sinf(phase_1x_);
		float x = a1 * s1 + kNormal2xG * sinf(phase_2x);
		float y = a1 * cosf(phase_1x_) + kNormal2xG * cosf(phase_2x);
		float z = 1.0f + axial_gain * a1 * s1;

		if (s == Scenario::bearing_fault) {
			until_strike_ -= 1.0f;
			if (until_strike_ <= 0.0f) {
				until_strike_ += kStrikePeriodSamples;
				ring_k_ = 0;
				ring_amp_ = kStrikeMinG + kStrikeSpanG * uniform();
			}
			if (ring_k_ < kRingSamples) {
				const auto k = static_cast<float>(ring_k_);
				const float r = ring_amp_ * expf(-k / kRingTauSamples) *
						sinf(kResonanceStep * k);
				x += r;
				y += kBearingYGain * r;
				z += kBearingZGain * r;
				++ring_k_;
			}
		}

		out.x[i] = x + kNoiseSigmaG * bounded_noise();
		out.y[i] = y + kNoiseSigmaG * bounded_noise();
		out.z[i] = z + kNoiseSigmaG * bounded_noise();

		phase_1x_ += kPhaseStep1x;
		if (phase_1x_ >= kTwoPi) {
			phase_1x_ -= kTwoPi;
		}
		++samples_;
	}

	return 0;
}

} // namespace sensors
