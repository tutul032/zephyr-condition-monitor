// SPDX-License-Identifier: Apache-2.0
//
// One block's telemetry, as handed from the health thread to the transport.
// Plain values only (~100 B), copied through a k_msgq.

#pragma once

#include <cstddef>
#include <cstdint>

#include "health/health_monitor.hpp"
#include "led/led.hpp"
#include "telemetry/telemetry_json.h"

namespace telemetry {

inline constexpr size_t kBands = 5;

struct AxisSummary {
	float vel_rms; // mm/s
	float rms;     // g
	float kurtosis;
	float crest;
};

struct TelemetryRecord {
	AxisSummary x;
	AxisSummary y;
	AxisSummary z;
	float dominant_hz_x;
	float bands_x[kBands]; // g^2: 0-50, 50-200, 200-500, 500-1000, 1000-1666 Hz
	float temp_c;
	health::Level state;
	health::Metric trigger;
	led::Color led;
	uint32_t drops; // blocks + records + telemetry records dropped since boot
};

// The JSON view of `r` (labels are static strings).
telemetry_json to_json(const TelemetryRecord &r);

// Encode `r` for v1/devices/me/telemetry. See telemetry_json_encode().
int encode_telemetry(const TelemetryRecord &r, char *buf, size_t len, uint32_t *nonfinite);

} // namespace telemetry
