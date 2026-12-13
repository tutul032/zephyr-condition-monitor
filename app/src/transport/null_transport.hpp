// SPDX-License-Identifier: Apache-2.0
//
// Transport for boards without networking: accepts and discards telemetry.

#pragma once

#include "transport/transport.hpp"

namespace transport {

class NullTransport final : public Transport {
public:
	int start() override;
	bool offer(const telemetry::TelemetryRecord &rec) override;
	[[nodiscard]] uint32_t dropped() const override { return 0; }
};

} // namespace transport
