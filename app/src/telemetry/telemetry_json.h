/* SPDX-License-Identifier: Apache-2.0 */
/*
 * JSON payloads for ThingsBoard, built with Zephyr's json.h.
 *
 * C because json.h descriptors use C designated initialisers. The struct
 * field names ARE the JSON keys: the descriptor in telemetry_json.c is the
 * single place they are defined.
 */

#ifndef TELEMETRY_JSON_H_
#define TELEMETRY_JSON_H_

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Telemetry for v1/devices/me/telemetry. Strings must outlive the call. */
struct telemetry_json {
	float vel_rms_x; /* mm/s */
	float vel_rms_y;
	float vel_rms_z;
	float rms_x; /* g */
	float rms_y;
	float rms_z;
	float kurtosis_x;
	float kurtosis_y;
	float kurtosis_z;
	float crest_x;
	float crest_y;
	float crest_z;
	float dominant_hz_x;
	float band_0_50_x; /* g^2 */
	float band_50_200_x;
	float band_200_500_x;
	float band_500_1000_x;
	float band_1000_1666_x;
	float temp_c;
	const char *state;   /* "OK" / "WARN" / "ALARM" */
	const char *trigger; /* "velocity" / "kurtosis" / "temperature" / "none" */
	const char *led;     /* "off" / "green" / "yellow" / "red" */
	uint32_t drops;
};

/* Number of keys in a telemetry payload. C header: a macro (see dsp/features.h). */
/* NOLINTNEXTLINE(modernize-macro-to-enum) */
#define TELEMETRY_JSON_KEYS 23

/*
 * Encode `v` into buf (NUL-terminated). Non-finite floats (NaN, +/-inf)
 * would be invalid JSON: they are encoded as 0 and counted in *nonfinite
 * (may be NULL). Returns the length, or -ENOMEM if buf is too small, or
 * another negative errno.
 */
int telemetry_json_encode(const struct telemetry_json *v, char *buf, size_t len,
			  uint32_t *nonfinite);

/*
 * Client attributes for v1/devices/me/attributes: sent on connect and after
 * each successful RPC. Thresholds are flat keys so a dashboard can show them
 * directly. Strings must not be NULL.
 */
struct telemetry_attributes {
	const char *fw_version;
	const char *board;
	const char *scenario; /* replay scenario, or "hw" */
	const char *led;      /* colour shown */
	const char *led_mode; /* "auto", or the override colour */
	float vel_warn;       /* mm/s */
	float vel_alarm;
	float kurt_warn;
	float kurt_alarm;
	float temp_warn;      /* degrees C */
	float temp_alarm;
};

/* Returns length or -errno; non-finite thresholds are sent as 0. */
int telemetry_json_encode_attributes(const struct telemetry_attributes *a, char *buf,
				     size_t len);

#ifdef __cplusplus
}
#endif

#endif /* TELEMETRY_JSON_H_ */
