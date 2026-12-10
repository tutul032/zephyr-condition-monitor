// SPDX-License-Identifier: Apache-2.0
//
// The only place that knows which concrete SampleSource the board uses.
// Selection is by Kconfig (APP_SAMPLE_SOURCE_*), set per board in boards/*.conf.

#pragma once

#include "sensors/sample_source.hpp"
#include "sensors/scenario_control.hpp"

namespace sensors {

// The board's sample source. Statically allocated; valid for the program's lifetime.
SampleSource &default_source();

// Scenario control for simulated sources; nullptr when the source is real hardware.
ScenarioControl *scenario_control();

} // namespace sensors
