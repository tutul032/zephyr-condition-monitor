/* SPDX-License-Identifier: Apache-2.0 */
/*
 * telemetry_json: exact keys and output, no NaN/inf, buffer limits.
 */

#include <zephyr/data/json.h>
#include <zephyr/sys/util.h>
#include <zephyr/ztest.h>

#include <errno.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>

#include "telemetry/telemetry_json.h"

static char buf[1024];

/* All 23 keys, in payload order. */
static const char *const keys[] = {
	"vel_rms_x",     "vel_rms_y",      "vel_rms_z",      "rms_x",           "rms_y",
	"rms_z",         "kurtosis_x",     "kurtosis_y",     "kurtosis_z",      "crest_x",
	"crest_y",       "crest_z",        "dominant_hz_x",  "band_0_50_x",     "band_50_200_x",
	"band_200_500_x", "band_500_1000_x", "band_1000_1666_x", "temp_c",        "state",
	"trigger",       "led",            "drops",
};
BUILD_ASSERT(ARRAY_SIZE(keys) == TELEMETRY_JSON_KEYS);

/* Values chosen to print exactly with %g. */
static struct telemetry_json sample(void)
{
	struct telemetry_json v = {
		.vel_rms_x = 1.5f,     .vel_rms_y = 2.25f,     .vel_rms_z = 0.5f,
		.rms_x = 0.125f,       .rms_y = 0.25f,         .rms_z = 0.0625f,
		.kurtosis_x = 3.0f,    .kurtosis_y = 3.5f,     .kurtosis_z = 2.75f,
		.crest_x = 4.0f,       .crest_y = 4.5f,        .crest_z = 3.25f,
		.dominant_hz_x = 25.5f,
		.band_0_50_x = 0.01f,  .band_50_200_x = 0.002f, .band_200_500_x = 0.0f,
		.band_500_1000_x = 1e-05f, .band_1000_1666_x = 0.5f,
		.temp_c = 35.25f,
		.state = "WARN",       .trigger = "velocity",  .led = "yellow",
		.drops = 7U,
	};
	return v;
}

static size_t count(const char *haystack, const char *needle)
{
	size_t n = 0;
	for (const char *p = strstr(haystack, needle); p != NULL; p = strstr(p + 1, needle)) {
		++n;
	}
	return n;
}

/*
 * Every value in our flat payload must be a JSON number (digit, or '-' then a
 * digit) or a string ('"'). Returns the first value that is not, or NULL.
 * Keys never contain ':', so every ':' starts a value.
 */
static const char *first_non_json_value(const char *json)
{
	for (const char *p = strchr(json, ':'); p != NULL; p = strchr(p + 1, ':')) {
		const char *v = p + 1;
		const bool number = (*v >= '0' && *v <= '9') ||
				    (*v == '-' && v[1] >= '0' && v[1] <= '9');
		if (!number && *v != '"') {
			return v;
		}
	}
	return NULL;
}

ZTEST_SUITE(telemetry_json, NULL, NULL, NULL, NULL, NULL);

/* Exact output: key names, order, number formatting. */
ZTEST(telemetry_json, test_exact_output)
{
	const struct telemetry_json v = sample();
	uint32_t bad = 99U;
	const int len = telemetry_json_encode(&v, buf, sizeof(buf), &bad);

	const char *expected =
		"{\"vel_rms_x\":1.5,\"vel_rms_y\":2.25,\"vel_rms_z\":0.5,"
		"\"rms_x\":0.125,\"rms_y\":0.25,\"rms_z\":0.0625,"
		"\"kurtosis_x\":3,\"kurtosis_y\":3.5,\"kurtosis_z\":2.75,"
		"\"crest_x\":4,\"crest_y\":4.5,\"crest_z\":3.25,"
		"\"dominant_hz_x\":25.5,"
		"\"band_0_50_x\":0.01,\"band_50_200_x\":0.002,\"band_200_500_x\":0,"
		"\"band_500_1000_x\":1e-05,\"band_1000_1666_x\":0.5,"
		"\"temp_c\":35.25,\"state\":\"WARN\",\"trigger\":\"velocity\","
		"\"led\":\"yellow\",\"drops\":7}";

	TC_PRINT("%s\n", buf);
	zassert_equal(len, (int)strlen(expected), "len %d", len);
	zassert_str_equal(buf, expected);
	zassert_equal(bad, 0U);
}

/* Every key exactly once, as a key. */
ZTEST(telemetry_json, test_every_key_once)
{
	const struct telemetry_json v = sample();
	char needle[32];

	zassert_true(telemetry_json_encode(&v, buf, sizeof(buf), NULL) > 0);
	for (size_t i = 0; i < ARRAY_SIZE(keys); ++i) {
		snprintk(needle, sizeof(needle), "\"%s\":", keys[i]);
		zassert_equal(count(buf, needle), 1U, "key %s", keys[i]);
	}
	zassert_equal(count(buf, ":"), (size_t)TELEMETRY_JSON_KEYS, "extra keys in %s", buf);
}

/* NaN and +/-inf would be invalid JSON: encoded as 0 and counted. The
 * result parses back with json_obj_parse. */
ZTEST(telemetry_json, test_no_nan_or_inf)
{
	struct telemetry_json v = sample();
	uint32_t bad = 0U;

	v.kurtosis_x = NAN;
	v.vel_rms_y = INFINITY;
	v.temp_c = -INFINITY;
	const int len = telemetry_json_encode(&v, buf, sizeof(buf), &bad);

	TC_PRINT("%s\n", buf);
	zassert_true(len > 0, "len %d", len);
	/* Without sanitising, json.h would write NaN / Infinity / -Infinity,
	 * which RFC 8259 does not allow. Checked structurally, so no spelling of
	 * a non-finite value can slip through. */
	const char *bad_value = first_non_json_value(buf);
	zassert_is_null(bad_value, "not a JSON value at: %s", bad_value);
	zassert_equal(bad, 3U);
	zassert_not_null(strstr(buf, "\"kurtosis_x\":0,"));
	zassert_not_null(strstr(buf, "\"vel_rms_y\":0,"));
	zassert_not_null(strstr(buf, "\"temp_c\":0,"));

	/* Independent descriptor: parse back a subset of the keys. */
	struct parsed {
		float vel_rms_x;
		float kurtosis_x;
		float temp_c;
		const char *state;
		uint32_t drops;
	} out = {0};
	static const struct json_obj_descr d[] = {
		JSON_OBJ_DESCR_PRIM(struct parsed, vel_rms_x, JSON_TOK_FLOAT_FP),
		JSON_OBJ_DESCR_PRIM(struct parsed, kurtosis_x, JSON_TOK_FLOAT_FP),
		JSON_OBJ_DESCR_PRIM(struct parsed, temp_c, JSON_TOK_FLOAT_FP),
		JSON_OBJ_DESCR_PRIM(struct parsed, state, JSON_TOK_STRING),
		JSON_OBJ_DESCR_PRIM(struct parsed, drops, JSON_TOK_UINT),
	};
	const int64_t fields = json_obj_parse(buf, (size_t)len, d, ARRAY_SIZE(d), &out);

	zassert_equal(fields, BIT64_MASK(ARRAY_SIZE(d)), "parsed fields 0x%llx",
		      (unsigned long long)fields);
	zassert_equal(out.vel_rms_x, 1.5f);
	zassert_equal(out.kurtosis_x, 0.0f);
	zassert_equal(out.temp_c, 0.0f);
	zassert_str_equal(out.state, "WARN");
	zassert_equal(out.drops, 7U);
}

/* A buffer one byte too small is refused without writing past it. */
ZTEST(telemetry_json, test_buffer_too_small)
{
	const struct telemetry_json v = sample();
	const int len = telemetry_json_encode(&v, buf, sizeof(buf), NULL);

	zassert_true(len > 0);
	memset(buf, 0x5A, sizeof(buf));
	zassert_equal(telemetry_json_encode(&v, buf, (size_t)len, NULL), -ENOMEM);
	zassert_equal(buf[len], 0x5A, "wrote past the buffer");
	zassert_equal(telemetry_json_encode(&v, buf, (size_t)len + 1U, NULL), len);
}

ZTEST(telemetry_json, test_rejects_null)
{
	struct telemetry_json v = sample();

	zassert_equal(telemetry_json_encode(NULL, buf, sizeof(buf), NULL), -EINVAL);
	zassert_equal(telemetry_json_encode(&v, NULL, sizeof(buf), NULL), -EINVAL);
	v.state = NULL;
	zassert_equal(telemetry_json_encode(&v, buf, sizeof(buf), NULL), -EINVAL);
}

static struct telemetry_attributes attributes(void)
{
	struct telemetry_attributes a = {
		.fw_version = "0.1.0", .board = "native_sim/native", .scenario = "bearing_fault",
		.led = "red", .led_mode = "auto",
		.vel_warn = 1.5f, .vel_alarm = 4.5f, .kurt_warn = 4.0f, .kurt_alarm = 6.0f,
		.temp_warn = 60.0f, .temp_alarm = 75.0f,
	};
	return a;
}

ZTEST(telemetry_json, test_attributes)
{
	const struct telemetry_attributes a = attributes();
	const int len = telemetry_json_encode_attributes(&a, buf, sizeof(buf));
	const char *expected =
		"{\"fw_version\":\"0.1.0\",\"board\":\"native_sim/native\","
		"\"scenario\":\"bearing_fault\",\"led\":\"red\",\"led_mode\":\"auto\","
		"\"vel_warn\":1.5,\"vel_alarm\":4.5,\"kurt_warn\":4,\"kurt_alarm\":6,"
		"\"temp_warn\":60,\"temp_alarm\":75}";

	zassert_str_equal(buf, expected);
	zassert_equal(len, (int)strlen(expected));
}

ZTEST(telemetry_json, test_attributes_invalid)
{
	struct telemetry_attributes a = attributes();

	zassert_equal(telemetry_json_encode_attributes(NULL, buf, sizeof(buf)), -EINVAL);
	a.led_mode = NULL;
	zassert_equal(telemetry_json_encode_attributes(&a, buf, sizeof(buf)), -EINVAL);

	a = attributes();
	a.vel_warn = NAN;
	a.temp_alarm = INFINITY;
	zassert_true(telemetry_json_encode_attributes(&a, buf, sizeof(buf)) > 0);
	zassert_not_null(strstr(buf, "\"vel_warn\":0,"), "%s", buf);
	zassert_not_null(strstr(buf, "\"temp_alarm\":0}"), "%s", buf);

	a = attributes();
	zassert_equal(telemetry_json_encode_attributes(&a, buf, 40), -ENOMEM);
}
