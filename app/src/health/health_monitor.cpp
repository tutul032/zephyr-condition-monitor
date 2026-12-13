// SPDX-License-Identifier: Apache-2.0

#include "health/health_monitor.hpp"

#include <math.h>

namespace health {

namespace {

// Highest level whose entry threshold `value` meets (no hysteresis).
Level raw_level(float value, const LevelThresholds &t)
{
	if (value >= t.alarm) {
		return Level::alarm;
	}
	if (value >= t.warn) {
		return Level::warn;
	}
	return Level::ok;
}

// Target level for `value` when the metric is at `current`: up as soon as a
// higher threshold is met; down only past kHysteresis * the threshold of the
// level being left.
Level target_level(float value, Level current, const LevelThresholds &t)
{
	const Level raw = raw_level(value, t);
	if (raw >= current) {
		return raw;
	}
	if (current == Level::alarm && value >= kHysteresis * t.alarm) {
		return Level::alarm;
	}
	if (value >= kHysteresis * t.warn) {
		return Level::warn;
	}
	return Level::ok;
}

bool valid_level_thresholds(const LevelThresholds &t)
{
	// Written so that NaN fails every comparison.
	return t.warn > 0.0f && t.alarm > t.warn && !isinf(t.alarm);
}

} // namespace

const char *level_name(Level l)
{
	switch (l) {
	case Level::ok:
		return "OK";
	case Level::warn:
		return "WARN";
	case Level::alarm:
		return "ALARM";
	}
	return "?";
}

const char *metric_name(Metric m)
{
	switch (m) {
	case Metric::velocity:
		return "velocity";
	case Metric::kurtosis:
		return "kurtosis";
	case Metric::temperature:
		return "temperature";
	case Metric::none:
		return "none";
	}
	return "?";
}

HealthMonitor::HealthMonitor(const Thresholds &thresholds)
	: thresholds_(valid(thresholds) ? thresholds : Thresholds{})
{
}

bool HealthMonitor::valid(const Thresholds &thresholds)
{
	return valid_level_thresholds(thresholds.velocity) &&
	       valid_level_thresholds(thresholds.kurtosis) &&
	       valid_level_thresholds(thresholds.temperature);
}

bool HealthMonitor::set_thresholds(const Thresholds &thresholds)
{
	if (!valid(thresholds)) {
		return false;
	}
	thresholds_ = thresholds;
	return true;
}

Level HealthMonitor::level(Metric m) const
{
	return m < Metric::count ? metrics_[static_cast<size_t>(m)].level : Level::ok;
}

const LevelThresholds &HealthMonitor::thresholds_for(const Thresholds &t, Metric m)
{
	switch (m) {
	case Metric::kurtosis:
		return t.kurtosis;
	case Metric::temperature:
		return t.temperature;
	default:
		return t.velocity;
	}
}

void HealthMonitor::step(MetricState &s, float value, const LevelThresholds &t)
{
	if (isnan(value)) {
		// Bad data: neither confirms nor contradicts the current level.
		s.up_run = 0;
		s.down_run = 0;
		return;
	}

	const Level target = target_level(value, s.level, t);

	if (target > s.level) {
		s.down_run = 0;
		if (s.up_run == 0 || target < s.up_target) {
			s.up_target = target;
		}
		if (++s.up_run >= kEscalateBlocks) {
			s.level = s.up_target; // every block of the run met it
			s.up_run = 0;
		}
	} else if (target < s.level) {
		s.up_run = 0;
		if (s.down_run == 0 || target > s.down_target) {
			s.down_target = target;
		}
		if (++s.down_run >= kDeescalateBlocks) {
			s.level = s.down_target; // no block of the run was above it
			s.down_run = 0;
		}
	} else {
		s.up_run = 0;
		s.down_run = 0;
	}
}

Status HealthMonitor::update(const Inputs &in)
{
	const float values[] = {in.velocity_rms_mm_s, in.kurtosis, in.temperature_c};
	static_assert(sizeof(values) / sizeof(values[0]) == static_cast<size_t>(Metric::count));

	Level worst = Level::ok;
	Metric worst_metric = Metric::none;
	for (size_t i = 0; i < static_cast<size_t>(Metric::count); ++i) {
		const auto m = static_cast<Metric>(i);
		step(metrics_[i], values[i], thresholds_for(thresholds_, m));
		if (metrics_[i].level > worst) {
			worst = metrics_[i].level;
			worst_metric = m;
		}
	}

	const bool changed = worst != level_ || worst_metric != trigger_;
	level_ = worst;
	trigger_ = worst_metric;
	return Status{worst, worst_metric, changed};
}

} // namespace health
