// SPDX-License-Identifier: Apache-2.0

#include "telemetry/telemetry_record.hpp"

namespace telemetry {

telemetry_json to_json(const TelemetryRecord &r)
{
	telemetry_json j{};
	j.vel_rms_x = r.x.vel_rms;
	j.vel_rms_y = r.y.vel_rms;
	j.vel_rms_z = r.z.vel_rms;
	j.rms_x = r.x.rms;
	j.rms_y = r.y.rms;
	j.rms_z = r.z.rms;
	j.kurtosis_x = r.x.kurtosis;
	j.kurtosis_y = r.y.kurtosis;
	j.kurtosis_z = r.z.kurtosis;
	j.crest_x = r.x.crest;
	j.crest_y = r.y.crest;
	j.crest_z = r.z.crest;
	j.dominant_hz_x = r.dominant_hz_x;
	j.band_0_50_x = r.bands_x[0];
	j.band_50_200_x = r.bands_x[1];
	j.band_200_500_x = r.bands_x[2];
	j.band_500_1000_x = r.bands_x[3];
	j.band_1000_1666_x = r.bands_x[4];
	j.temp_c = r.temp_c;
	j.state = health::level_name(r.state);
	j.trigger = health::metric_name(r.trigger);
	j.led = led::color_name(r.led);
	j.drops = r.drops;
	return j;
}

int encode_telemetry(const TelemetryRecord &r, char *buf, size_t len, uint32_t *nonfinite)
{
	const telemetry_json j = to_json(r);
	return telemetry_json_encode(&j, buf, len, nonfinite);
}

} // namespace telemetry
