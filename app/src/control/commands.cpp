// SPDX-License-Identifier: Apache-2.0

#include "control/commands.hpp"

#include <zephyr/kernel.h>

#include <errno.h>

namespace control {

namespace {

alignas(Command) char queue_buf[CONFIG_APP_COMMAND_QUEUE_DEPTH * sizeof(Command)];
k_msgq queue;

} // namespace

Command Command::led(led::Color c)
{
	Command cmd;
	cmd.type = Type::set_led;
	cmd.color = c;
	return cmd;
}

Command Command::led_auto_mode()
{
	Command cmd;
	cmd.type = Type::set_led;
	cmd.led_auto = true;
	return cmd;
}

Command Command::set(const health::Thresholds &t)
{
	Command cmd;
	cmd.type = Type::set_thresholds;
	cmd.thresholds = t;
	return cmd;
}

void init()
{
	k_msgq_init(&queue, queue_buf, sizeof(Command), CONFIG_APP_COMMAND_QUEUE_DEPTH);
}

int post(const Command &cmd)
{
	return k_msgq_put(&queue, &cmd, K_NO_WAIT) == 0 ? 0 : -EBUSY;
}

bool take(Command &cmd)
{
	return k_msgq_get(&queue, &cmd, K_NO_WAIT) == 0;
}

void purge()
{
	k_msgq_purge(&queue);
}

bool apply(const Command &cmd, health::HealthMonitor &monitor, led::StatusIndicator &indicator)
{
	switch (cmd.type) {
	case Command::Type::set_led:
		if (cmd.led_auto) {
			indicator.clear_override();
		} else {
			indicator.set_override(cmd.color);
		}
		return true;
	case Command::Type::set_thresholds:
		return monitor.set_thresholds(cmd.thresholds);
	}
	return false;
}

} // namespace control
