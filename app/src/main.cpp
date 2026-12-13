// SPDX-License-Identifier: Apache-2.0

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "pipeline/pipeline.hpp"

LOG_MODULE_REGISTER(app, LOG_LEVEL_INF);

int main()
{
	LOG_INF("zephyr-condition-monitor v%s on %s", CONFIG_APP_VERSION, CONFIG_BOARD_TARGET);

	const int rc = pipeline::start();
	if (rc != 0) {
		LOG_ERR("pipeline start failed: %d", rc);
		return rc;
	}
	// The pipeline threads run from here on; main has nothing left to do.
	return 0;
}
