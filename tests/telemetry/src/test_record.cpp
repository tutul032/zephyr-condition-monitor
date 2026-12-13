// SPDX-License-Identifier: Apache-2.0
//
// TelemetryRecord -> JSON: field mapping and labels for every enum value.

#include <zephyr/ztest.h>

#include <string.h>

#include "telemetry/telemetry_record.hpp"

using health::Level;
using health::Metric;
using led::Color;
using telemetry::TelemetryRecord;

namespace {

char buf[1024];

TelemetryRecord record()
{
	TelemetryRecord r{};
	r.x = {1.0f, 0.1f, 3.0f, 4.0f};
	r.y = {2.0f, 0.2f, 3.5f, 4.5f};
	r.z = {0.5f, 0.05f, 2.5f, 3.5f};
	r.dominant_hz_x = 25.0f;
	r.bands_x[0] = 0.5f;
	r.bands_x[4] = 0.25f;
	r.temp_c = 36.5f;
	r.state = Level::alarm;
	r.trigger = Metric::kurtosis;
	r.led = Color::red;
	r.drops = 3;
	return r;
}

} // namespace

ZTEST_SUITE(telemetry_record, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(telemetry_record, test_fields_map_to_keys)
{
	const telemetry_json j = telemetry::to_json(record());

	zassert_equal(j.vel_rms_x, 1.0f);
	zassert_equal(j.vel_rms_y, 2.0f);
	zassert_equal(j.vel_rms_z, 0.5f);
	zassert_equal(j.rms_y, 0.2f);
	zassert_equal(j.kurtosis_z, 2.5f);
	zassert_equal(j.crest_x, 4.0f);
	zassert_equal(j.dominant_hz_x, 25.0f);
	zassert_equal(j.band_0_50_x, 0.5f);
	zassert_equal(j.band_1000_1666_x, 0.25f);
	zassert_equal(j.temp_c, 36.5f);
	zassert_equal(j.drops, 3U);
}

ZTEST(telemetry_record, test_labels)
{
	TelemetryRecord r = record();
	const struct {
		Level level;
		const char *name;
	} levels[] = {{Level::ok, "OK"}, {Level::warn, "WARN"}, {Level::alarm, "ALARM"}};
	for (const auto &l : levels) {
		r.state = l.level;
		zassert_str_equal(telemetry::to_json(r).state, l.name);
	}

	const struct {
		Metric metric;
		const char *name;
	} metrics[] = {{Metric::velocity, "velocity"},
		       {Metric::kurtosis, "kurtosis"},
		       {Metric::temperature, "temperature"},
		       {Metric::none, "none"}};
	for (const auto &m : metrics) {
		r.trigger = m.metric;
		zassert_str_equal(telemetry::to_json(r).trigger, m.name);
	}

	const struct {
		Color color;
		const char *name;
	} colors[] = {{Color::off, "off"},
		      {Color::green, "green"},
		      {Color::yellow, "yellow"},
		      {Color::red, "red"}};
	for (const auto &c : colors) {
		r.led = c.color;
		zassert_str_equal(telemetry::to_json(r).led, c.name);
	}
}

ZTEST(telemetry_record, test_encode_record)
{
	uint32_t bad = 1;
	const int len = telemetry::encode_telemetry(record(), buf, sizeof(buf), &bad);

	TC_PRINT("%d bytes: %s\n", len, buf);
	zassert_true(len > 0, "len %d", len);
	zassert_equal(bad, 0U);
	zassert_not_null(strstr(buf, "\"state\":\"ALARM\",\"trigger\":\"kurtosis\",\"led\":\"red\""));
	zassert_not_null(strstr(buf, "\"vel_rms_y\":2,"));
}
