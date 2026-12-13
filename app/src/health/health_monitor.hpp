// SPDX-License-Identifier: Apache-2.0
//
// Machine health state from per-block features: OK / WARN / ALARM.
//
// Pure C++ with no Zephyr dependencies, so it is testable on its own. Not
// thread-safe: one thread (the health thread) owns the monitor. Runtime
// changes (thresholds over RPC, #6) are sent to that thread, never applied
// from another thread directly.

#pragma once

#include <cstddef>
#include <cstdint>

namespace health {

enum class Level : uint8_t { ok = 0, warn, alarm };

enum class Metric : uint8_t {
	velocity = 0,    // velocity RMS, mm/s (max of x and y)
	kurtosis = 1,    // kurtosis (max of x and y)
	temperature = 2, // degrees C
	count = 3,       // number of metrics, not a metric
	none = 3,        // overall level OK: no metric triggered (== count)
};

const char *level_name(Level l);
const char *metric_name(Metric m);

// One block's inputs.
struct Inputs {
	float velocity_rms_mm_s;
	float kurtosis;
	float temperature_c;
};

struct LevelThresholds {
	float warn;
	float alarm;
};

// Defaults: ISO 10816 class I (small machines) for velocity; kurtosis 3 is a
// healthy Gaussian vibration, > 6 is impulsive (bearing damage).
struct Thresholds {
	LevelThresholds velocity{1.8f, 4.5f};    // mm/s
	LevelThresholds kurtosis{4.0f, 6.0f};    // -
	LevelThresholds temperature{60.0f, 75.0f}; // degrees C
};

// A level is left only when the value is below this fraction of its threshold.
inline constexpr float kHysteresis = 0.9f;
// Consecutive blocks needed to move up / down a level.
inline constexpr uint32_t kEscalateBlocks = 3;
inline constexpr uint32_t kDeescalateBlocks = 10;

struct Status {
	Level level;    // worst metric level
	Metric trigger; // metric at that level (velocity, kurtosis, temperature
			// first on a tie); none when level is ok
	bool changed;   // level or trigger changed in this update
};

class HealthMonitor {
public:
	explicit HealthMonitor(const Thresholds &thresholds = Thresholds{});

	// 0 < warn < alarm for every metric (NaN fails).
	[[nodiscard]] static bool valid(const Thresholds &thresholds);

	// Returns false and keeps the current thresholds if `thresholds` is not
	// valid. New thresholds apply from the next update(); the current levels
	// are kept and move with the usual dwell.
	bool set_thresholds(const Thresholds &thresholds);

	// Feed one block. A NaN input leaves that metric unchanged.
	Status update(const Inputs &in);

	[[nodiscard]] Level level() const { return level_; }
	[[nodiscard]] Level level(Metric m) const;
	[[nodiscard]] Metric trigger() const { return trigger_; }
	[[nodiscard]] const Thresholds &thresholds() const { return thresholds_; }

private:
	struct MetricState {
		Level level = Level::ok;
		uint32_t up_run = 0;     // consecutive blocks above level
		uint32_t down_run = 0;   // consecutive blocks below level
		Level up_target = Level::ok;   // lowest target in the up run
		Level down_target = Level::ok; // highest target in the down run
	};

	static void step(MetricState &s, float value, const LevelThresholds &t);
	static const LevelThresholds &thresholds_for(const Thresholds &t, Metric m);

	Thresholds thresholds_;
	MetricState metrics_[static_cast<size_t>(Metric::count)];
	Level level_ = Level::ok;
	Metric trigger_ = Metric::none;
};

} // namespace health
