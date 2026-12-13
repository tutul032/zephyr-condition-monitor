// SPDX-License-Identifier: Apache-2.0

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "dsp/features.h"
#include "sensors/sample_source.hpp"
#include "sensors/source_factory.hpp"

LOG_MODULE_REGISTER(app, LOG_LEVEL_INF);

static_assert(DSP_BLOCK_SIZE == sensors::kBlockSize, "dsp and sensors block sizes differ");
static_assert(DSP_SAMPLE_RATE_HZ == static_cast<float>(sensors::kSampleRateHz),
	      "dsp and sensors sample rates differ");

namespace {

// ~12 KB: static, not on the main thread stack.
sensors::SampleBlock block;
dsp_features feat_x;

} // namespace

int main()
{
	LOG_INF("zephyr-condition-monitor v%s on %s", CONFIG_APP_VERSION, CONFIG_BOARD_TARGET);

	const int init_rc = dsp_init();
	if (init_rc != 0) {
		LOG_ERR("dsp_init failed: %d", init_rc);
		return init_rc;
	}

	sensors::SampleSource &source = sensors::default_source();
	const sensors::ScenarioControl *control = sensors::scenario_control();

	while (true) {
		int rc = source.read_block(block);
		if (rc != 0) {
			LOG_ERR("read_block failed: %d", rc);
			k_sleep(K_SECONDS(1));
			continue;
		}

		// Processing time of one block. k_cycle_get_32() counts the system
		// timer's cycles. On native_sim that timer is simulated: simulated time
		// only advances when the CPU idles (k_sleep etc.), never during a
		// computation, so this always reads 0 us there. The figure is only
		// meaningful on real hardware, where it is the true cycle count.
		const uint32_t t0 = k_cycle_get_32();
		rc = dsp_compute(block.x, sensors::kBlockSize, &feat_x);
		const uint32_t dsp_us = k_cyc_to_us_floor32(k_cycle_get_32() - t0);
		if (rc != 0) {
			LOG_ERR("dsp_compute failed: %d", rc);
		} else {
			const char *scenario =
				control != nullptr ? sensors::scenario_name(control->scenario()) : "hw";
			LOG_INF("scenario=%s rms_x=%.4f g kurtosis_x=%.2f vel_rms_x=%.2f mm/s "
				"dominant_x=%.1f Hz temp=%.2f C dsp=%u us",
				scenario, static_cast<double>(feat_x.rms),
				static_cast<double>(feat_x.kurtosis),
				static_cast<double>(feat_x.velocity_rms),
				static_cast<double>(feat_x.dominant_hz),
				static_cast<double>(block.temperature_c), dsp_us);
		}
		k_sleep(K_SECONDS(1));
	}

	return 0;
}
