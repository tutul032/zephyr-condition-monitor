/* SPDX-License-Identifier: Apache-2.0 */

#include "telemetry/telemetry_json.h"

#include <errno.h>
#include <math.h>
#include <string.h>

#include <zephyr/data/json.h>
#include <zephyr/sys/util.h>

#define FLOAT_KEY(name) JSON_OBJ_DESCR_PRIM(struct telemetry_json, name, JSON_TOK_FLOAT_FP)

static const struct json_obj_descr telemetry_descr[] = {
	FLOAT_KEY(vel_rms_x),
	FLOAT_KEY(vel_rms_y),
	FLOAT_KEY(vel_rms_z),
	FLOAT_KEY(rms_x),
	FLOAT_KEY(rms_y),
	FLOAT_KEY(rms_z),
	FLOAT_KEY(kurtosis_x),
	FLOAT_KEY(kurtosis_y),
	FLOAT_KEY(kurtosis_z),
	FLOAT_KEY(crest_x),
	FLOAT_KEY(crest_y),
	FLOAT_KEY(crest_z),
	FLOAT_KEY(dominant_hz_x),
	FLOAT_KEY(band_0_50_x),
	FLOAT_KEY(band_50_200_x),
	FLOAT_KEY(band_200_500_x),
	FLOAT_KEY(band_500_1000_x),
	FLOAT_KEY(band_1000_1666_x),
	FLOAT_KEY(temp_c),
	JSON_OBJ_DESCR_PRIM(struct telemetry_json, state, JSON_TOK_STRING),
	JSON_OBJ_DESCR_PRIM(struct telemetry_json, trigger, JSON_TOK_STRING),
	JSON_OBJ_DESCR_PRIM(struct telemetry_json, led, JSON_TOK_STRING),
	JSON_OBJ_DESCR_PRIM(struct telemetry_json, drops, JSON_TOK_UINT),
};
BUILD_ASSERT(ARRAY_SIZE(telemetry_descr) == TELEMETRY_JSON_KEYS);

/* Members are read through the descriptor (offsetof), which cppcheck does not
 * see because it is not given Zephyr's json.h. */
static const struct json_obj_descr attributes_descr[] = {
	JSON_OBJ_DESCR_PRIM(struct telemetry_attributes, fw_version, JSON_TOK_STRING),
	JSON_OBJ_DESCR_PRIM(struct telemetry_attributes, board, JSON_TOK_STRING),
	JSON_OBJ_DESCR_PRIM(struct telemetry_attributes, scenario, JSON_TOK_STRING),
	JSON_OBJ_DESCR_PRIM(struct telemetry_attributes, led, JSON_TOK_STRING),
	JSON_OBJ_DESCR_PRIM(struct telemetry_attributes, led_mode, JSON_TOK_STRING),
	JSON_OBJ_DESCR_PRIM(struct telemetry_attributes, vel_warn, JSON_TOK_FLOAT_FP),
	JSON_OBJ_DESCR_PRIM(struct telemetry_attributes, vel_alarm, JSON_TOK_FLOAT_FP),
	JSON_OBJ_DESCR_PRIM(struct telemetry_attributes, kurt_warn, JSON_TOK_FLOAT_FP),
	JSON_OBJ_DESCR_PRIM(struct telemetry_attributes, kurt_alarm, JSON_TOK_FLOAT_FP),
	JSON_OBJ_DESCR_PRIM(struct telemetry_attributes, temp_warn, JSON_TOK_FLOAT_FP),
	JSON_OBJ_DESCR_PRIM(struct telemetry_attributes, temp_alarm, JSON_TOK_FLOAT_FP),
};

static uint32_t sanitise(float *f)
{
	if (isfinite(*f)) {
		return 0U;
	}
	*f = 0.0f;
	return 1U;
}

static int encode(const struct json_obj_descr *descr, size_t n, const void *val, char *buf,
		  size_t len)
{
	if (buf == NULL || len == 0U) {
		return -EINVAL;
	}
	const ssize_t needed = json_calc_encoded_len(descr, n, val);
	if (needed < 0) {
		return (int)needed;
	}
	if ((size_t)needed >= len) {
		return -ENOMEM; /* checked first: the encoder must not run short */
	}
	const int rc = json_obj_encode_buf(descr, n, val, buf, len);
	return rc < 0 ? rc : (int)strlen(buf);
}

int telemetry_json_encode(const struct telemetry_json *v, char *buf, size_t len,
			  uint32_t *nonfinite)
{
	if (v == NULL) {
		return -EINVAL;
	}

	struct telemetry_json c = *v;
	float *const floats[] = {
		&c.vel_rms_x,     &c.vel_rms_y,      &c.vel_rms_z,       &c.rms_x,
		&c.rms_y,         &c.rms_z,          &c.kurtosis_x,      &c.kurtosis_y,
		&c.kurtosis_z,    &c.crest_x,        &c.crest_y,         &c.crest_z,
		&c.dominant_hz_x, &c.band_0_50_x,    &c.band_50_200_x,   &c.band_200_500_x,
		&c.band_500_1000_x, &c.band_1000_1666_x, &c.temp_c,
	};
	uint32_t bad = 0U;
	for (size_t i = 0; i < ARRAY_SIZE(floats); ++i) {
		bad += sanitise(floats[i]);
	}
	if (nonfinite != NULL) {
		*nonfinite = bad;
	}
	/* NULL strings would crash the encoder. */
	if (c.state == NULL || c.trigger == NULL || c.led == NULL) {
		return -EINVAL;
	}

	return encode(telemetry_descr, ARRAY_SIZE(telemetry_descr), &c, buf, len);
}

int telemetry_json_encode_attributes(const struct telemetry_attributes *a, char *buf,
				     size_t len)
{
	if (a == NULL || a->fw_version == NULL || a->board == NULL || a->scenario == NULL ||
	    a->led == NULL || a->led_mode == NULL) {
		return -EINVAL;
	}
	struct telemetry_attributes c = *a;

	(void)sanitise(&c.vel_warn);
	(void)sanitise(&c.vel_alarm);
	(void)sanitise(&c.kurt_warn);
	(void)sanitise(&c.kurt_alarm);
	(void)sanitise(&c.temp_warn);
	(void)sanitise(&c.temp_alarm);
	return encode(attributes_descr, ARRAY_SIZE(attributes_descr), &c, buf, len);
}
