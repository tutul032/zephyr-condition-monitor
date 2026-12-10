// SPDX-License-Identifier: Apache-2.0

#include "sensors/source_factory.hpp"

#include <zephyr/kernel.h>

#if defined(CONFIG_APP_SAMPLE_SOURCE_REPLAY)
#include "sensors/replay_source.hpp"
#endif

namespace sensors {

#if defined(CONFIG_APP_SAMPLE_SOURCE_REPLAY)

namespace {

constexpr Scenario kDefaultScenario =
	IS_ENABLED(CONFIG_APP_REPLAY_SCENARIO_IMBALANCE)       ? Scenario::imbalance
	: IS_ENABLED(CONFIG_APP_REPLAY_SCENARIO_BEARING_FAULT) ? Scenario::bearing_fault
	: IS_ENABLED(CONFIG_APP_REPLAY_SCENARIO_OVERHEATING)   ? Scenario::overheating
							       : Scenario::normal;

ReplaySource replay_source{kDefaultScenario, static_cast<uint32_t>(CONFIG_APP_REPLAY_SEED)};

} // namespace

SampleSource &default_source()
{
	return replay_source;
}

ScenarioControl *scenario_control()
{
	return &replay_source;
}

#else
#error "No sample source selected (CONFIG_APP_SAMPLE_SOURCE_*)"
#endif

} // namespace sensors
