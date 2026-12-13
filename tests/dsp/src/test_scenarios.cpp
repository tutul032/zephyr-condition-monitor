// SPDX-License-Identifier: Apache-2.0
//
// Features of the ReplaySource scenarios: the values the health logic will
// rely on (ISO 10816 zone A for normal, clear fault signatures otherwise).

#include <zephyr/ztest.h>

#include "dsp/features.h"
#include "sensors/replay_source.hpp"

using sensors::kBlockSize;
using sensors::kSampleRateHz;
using sensors::ReplaySource;
using sensors::SampleBlock;
using sensors::Scenario;

static_assert(DSP_BLOCK_SIZE == kBlockSize);

namespace {

// Static: ~12 KB, too large for the test thread stack.
SampleBlock block;
dsp_features feat;

constexpr size_t blocks_for_seconds(unsigned s)
{
	return (static_cast<size_t>(s) * kSampleRateHz + kBlockSize - 1) / kBlockSize;
}

void skip_blocks(ReplaySource &src, size_t blocks)
{
	for (size_t b = 0; b < blocks; ++b) {
		zassert_ok(src.read_block(block));
	}
}

// Mean of one feature of x over `blocks` blocks.
template <typename Getter> float mean_x_feature(ReplaySource &src, size_t blocks, Getter get)
{
	float sum = 0.0f;
	for (size_t b = 0; b < blocks; ++b) {
		zassert_ok(src.read_block(block));
		zassert_ok(dsp_compute(block.x, kBlockSize, &feat));
		sum += get(feat);
	}
	return sum / static_cast<float>(blocks);
}

void *setup()
{
	zassert_ok(dsp_init());
	return nullptr;
}

} // namespace

ZTEST_SUITE(dsp_scenarios, nullptr, setup, nullptr, nullptr, nullptr);

ZTEST(dsp_scenarios, test_bearing_fault_kurtosis_above_6)
{
	ReplaySource src{Scenario::bearing_fault, 21};
	const float k = mean_x_feature(src, 10, [](const dsp_features &f) { return f.kurtosis; });

	TC_PRINT("bearing_fault: kurtosis(x)=%.2f\n", static_cast<double>(k));
	zassert_true(k > 6.0f, "kurtosis %f", static_cast<double>(k));
}

ZTEST(dsp_scenarios, test_normal_velocity_in_iso_zone_a)
{
	ReplaySource src{Scenario::normal, 22};
	const float v =
		mean_x_feature(src, 10, [](const dsp_features &f) { return f.velocity_rms; });

	TC_PRINT("normal: velocity_rms(x)=%.3f mm/s\n", static_cast<double>(v));
	zassert_true(v < 0.01f, "velocity %f mm/s", static_cast<double>(v));
}

ZTEST(dsp_scenarios, test_imbalance_held_velocity_above_4_5)
{
	ReplaySource src{Scenario::imbalance, 23};
	skip_blocks(src, blocks_for_seconds(61)); // 60 s ramp to the held 0.5 g
	const float v =
		mean_x_feature(src, 10, [](const dsp_features &f) { return f.velocity_rms; });
	const float dom =
		mean_x_feature(src, 1, [](const dsp_features &f) { return f.dominant_hz; });

	TC_PRINT("imbalance: velocity_rms(x)=%.2f mm/s dominant=%.1f Hz\n",
		 static_cast<double>(v), static_cast<double>(dom));
	zassert_true(v > 4.5f, "velocity %f mm/s", static_cast<double>(v));
}
