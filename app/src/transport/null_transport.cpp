// SPDX-License-Identifier: Apache-2.0

#include "transport/null_transport.hpp"

#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(transport, LOG_LEVEL_INF);

namespace transport {

int NullTransport::start()
{
	LOG_INF("telemetry disabled: no network on this board (null transport)");
	return 0;
}

bool NullTransport::offer(const telemetry::TelemetryRecord & /*rec*/)
{
	return true;
}

} // namespace transport
