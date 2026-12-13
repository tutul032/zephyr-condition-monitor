// SPDX-License-Identifier: Apache-2.0
//
// Runtime control of the simulated fault scenario. Only simulated sources
// implement this; on real hardware sensors::scenario_control() returns nullptr.

#pragma once

#include <cstdint>

namespace sensors {

enum class Scenario : uint8_t {
	normal = 0,
	imbalance,
	bearing_fault,
	overheating,
	count, // number of scenarios, not a scenario
};

constexpr const char *scenario_name(Scenario s)
{
	switch (s) {
	case Scenario::normal:
		return "normal";
	case Scenario::imbalance:
		return "imbalance";
	case Scenario::bearing_fault:
		return "bearing_fault";
	case Scenario::overheating:
		return "overheating";
	default:
		return "unknown";
	}
}

class ScenarioControl {
public:
	// Request a scenario. Thread-safe: may be called from any thread while
	// another thread is inside read_block(). The change takes effect at the
	// start of the next read_block() and restarts the scenario clock.
	// Returns 0, or -EINVAL for an invalid scenario.
	virtual int set_scenario(Scenario s) = 0;

	// Scenario of the most recently read block. Thread-safe.
	[[nodiscard]] virtual Scenario scenario() const = 0;

protected:
	~ScenarioControl() = default;
};

} // namespace sensors
