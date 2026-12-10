// SPDX-License-Identifier: Apache-2.0

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(app, LOG_LEVEL_INF);

int main()
{
	LOG_INF("zephyr-condition-monitor v%s on %s", CONFIG_APP_VERSION, CONFIG_BOARD_TARGET);
	return 0;
}
