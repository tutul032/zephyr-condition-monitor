// SPDX-License-Identifier: Apache-2.0
//
// Telemetry transport. Application code uses Transport only; the concrete
// transport (MQTT to ThingsBoard on native_sim, a null transport on boards
// without networking) comes from transport_factory.hpp.

#pragma once

#include <cstdint>

#include "telemetry/telemetry_record.hpp"

namespace transport {

class Transport {
public:
	// Start the transport (its thread, if it has one). Call once.
	// Returns 0 or a negative errno; the rest of the application keeps
	// running either way.
	virtual int start() = 0;

	// Hand over one block's telemetry. Never blocks (called from the health
	// thread). Returns false if the record was dropped (queue full).
	virtual bool offer(const telemetry::TelemetryRecord &rec) = 0;

	// Records dropped by offer() since boot. Safe from any thread.
	[[nodiscard]] virtual uint32_t dropped() const = 0;

protected:
	// Not virtual: transports are static objects, never deleted through this.
	~Transport() = default;
};

} // namespace transport
