// SPDX-License-Identifier: Apache-2.0

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <math.h>

#include "sensors/sample_source.hpp"
#include "sensors/source_factory.hpp"

LOG_MODULE_REGISTER(app, LOG_LEVEL_INF);

namespace {

// ~12 KB: static, not on the main thread stack.
sensors::SampleBlock block;

// Temporary until dsp/ lands (#3).
float rms(const float *v, size_t n)
{
	float sum_sq = 0.0f;
	for (size_t i = 0; i < n; ++i) {
		sum_sq += v[i] * v[i];
	}
	return sqrtf(sum_sq / static_cast<float>(n));
}

} // namespace

int main()
{
	LOG_INF("zephyr-condition-monitor v%s on %s", CONFIG_APP_VERSION, CONFIG_BOARD_TARGET);

	sensors::SampleSource &source = sensors::default_source();
	const sensors::ScenarioControl *control = sensors::scenario_control();

	while (true) {
		const int rc = source.read_block(block);
		if (rc != 0) {
			LOG_ERR("read_block failed: %d", rc);
		} else {
			const char *scenario =
				control != nullptr ? sensors::scenario_name(control->scenario()) : "hw";
			LOG_INF("scenario=%s rms_x=%.4f g temp=%.2f C", scenario,
				static_cast<double>(rms(block.x, sensors::kBlockSize)),
				static_cast<double>(block.temperature_c));
		}
		k_sleep(K_SECONDS(1));
	}

	return 0;
}
