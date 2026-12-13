// SPDX-License-Identifier: Apache-2.0
//
// MQTT transport to ThingsBoard (v1/devices/me/telemetry and /attributes).
//
// offer() queues one record per block; the "mqtt" thread keeps the latest
// and publishes it once per CONFIG_APP_TELEMETRY_PERIOD_MS. On connect it
// publishes client attributes (fw_version, board, scenario). Connection
// errors never stop the thread: it reconnects with exponential backoff from
// 1 s to 30 s. There is one MQTT client, so the state lives in
// mqtt_transport.cpp and this class is a stateless facade.

#pragma once

#include "transport/transport.hpp"

namespace transport {

class MqttTransport final : public Transport {
public:
	// Fails with -EINVAL (and a clear log) if CONFIG_APP_TB_ACCESS_TOKEN is
	// empty; offer() then discards records without counting them.
	int start() override;
	bool offer(const telemetry::TelemetryRecord &rec) override;
	[[nodiscard]] uint32_t dropped() const override;
};

} // namespace transport
