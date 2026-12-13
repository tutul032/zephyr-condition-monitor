/* SPDX-License-Identifier: Apache-2.0 */
/*
 * rpc_json: every method, missing/invalid params, unknown method, oversized
 * payload, topic ids and reply encoding.
 */

#include <zephyr/data/json.h>
#include <zephyr/sys/util.h>
#include <zephyr/ztest.h>

#include <errno.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "rpc/rpc_json.h"

static char in[RPC_MAX_PAYLOAD + 64];
static char err[RPC_ERROR_LEN];
static char out[512];
static struct rpc_request req;

/* Parse a copy (the parser writes into its input). */
static int parse(const char *json)
{
	const size_t n = strlen(json);

	zassert_true(n < sizeof(in));
	memcpy(in, json, n + 1U);
	memset(&req, 0xA5, sizeof(req));
	return rpc_parse(in, n, &req, err, sizeof(err));
}

#define ASSERT_ERR(json_, rc_, msg_)                                                           \
	do {                                                                                   \
		zassert_equal(parse(json_), (rc_), "%s", (json_));                             \
		zassert_str_equal(err, (msg_), "%s -> %s", (json_), err);                      \
	} while (0)

/* The method is reported for the log once known, even if params are bad. */
ZTEST(rpc_json, test_method_reported_on_errors)
{
	zassert_equal(parse("{\"method\":\"setLed\",\"params\":{}}"), -EINVAL);
	zassert_equal(req.method, RPC_SET_LED);
	zassert_equal(parse("{\"method\":\"setThresholds\"}"), -EINVAL);
	zassert_equal(req.method, RPC_SET_THRESHOLDS);
	zassert_equal(parse("{\"method\":\"reboot\"}"), -ENOTSUP);
	zassert_equal(req.method, RPC_METHOD_NONE);
	zassert_equal(parse("garbage"), -EINVAL);
	zassert_equal(req.method, RPC_METHOD_NONE);
	zassert_equal(parse(""), -EINVAL);
	zassert_equal(req.method, RPC_METHOD_NONE);
}

/* setLed */

ZTEST(rpc_json, test_set_led_every_color)
{
	static const struct {
		const char *name;
		enum rpc_led led;
	} cases[] = {
		{"red", RPC_LED_RED},   {"yellow", RPC_LED_YELLOW}, {"green", RPC_LED_GREEN},
		{"off", RPC_LED_OFF},   {"auto", RPC_LED_AUTO},
	};
	char json[96];

	for (size_t i = 0; i < ARRAY_SIZE(cases); ++i) {
		snprintf(json, sizeof(json), "{\"method\":\"setLed\",\"params\":{\"color\":\"%s\"}}",
			 cases[i].name);
		zassert_ok(parse(json), "%s: %s", json, err);
		zassert_equal(req.method, RPC_SET_LED);
		zassert_equal(req.led, cases[i].led, "%s", cases[i].name);
		zassert_str_equal(rpc_led_name(req.led), cases[i].name);
	}
}

ZTEST(rpc_json, test_set_led_bad_params)
{
	ASSERT_ERR("{\"method\":\"setLed\"}", -EINVAL, "missing params.color");
	ASSERT_ERR("{\"method\":\"setLed\",\"params\":{}}", -EINVAL, "missing params.color");
	ASSERT_ERR("{\"method\":\"setLed\",\"params\":{\"colour\":\"red\"}}", -EINVAL,
		   "missing params.color");
	ASSERT_ERR("{\"method\":\"setLed\",\"params\":{\"color\":\"blue\"}}", -EINVAL,
		   "invalid color (red, yellow, green, off, auto)");
	ASSERT_ERR("{\"method\":\"setLed\",\"params\":{\"color\":\"RED\"}}", -EINVAL,
		   "invalid color (red, yellow, green, off, auto)");
	ASSERT_ERR("{\"method\":\"setLed\",\"params\":{\"color\":1}}", -EINVAL,
		   "malformed request (bad JSON or wrong type)");
	ASSERT_ERR("{\"method\":\"setLed\",\"params\":\"red\"}", -EINVAL,
		   "malformed request (bad JSON or wrong type)");
}

/* setThresholds */

static const char thr_ok[] = "{\"method\":\"setThresholds\",\"params\":{"
			     "\"vel_warn\":2,\"vel_alarm\":5.5,\"kurt_warn\":4.25,"
			     "\"kurt_alarm\":7,\"temp_warn\":55.5,\"temp_alarm\":70}}";

ZTEST(rpc_json, test_set_thresholds_ints_and_floats)
{
	zassert_ok(parse(thr_ok), "%s", err);
	zassert_equal(req.method, RPC_SET_THRESHOLDS);
	zassert_equal(req.thresholds.vel_warn, 2.0f);
	zassert_equal(req.thresholds.vel_alarm, 5.5f);
	zassert_equal(req.thresholds.kurt_warn, 4.25f);
	zassert_equal(req.thresholds.kurt_alarm, 7.0f);
	zassert_equal(req.thresholds.temp_warn, 55.5f);
	zassert_equal(req.thresholds.temp_alarm, 70.0f);
}

ZTEST(rpc_json, test_set_thresholds_order_does_not_matter_and_extra_keys_ignored)
{
	zassert_ok(parse("{\"params\":{\"temp_alarm\":70,\"temp_warn\":60,\"kurt_alarm\":6,"
			 "\"kurt_warn\":4,\"vel_alarm\":4.5,\"vel_warn\":1.8,\"note\":\"x\"},"
			 "\"id\":7,\"method\":\"setThresholds\"}"),
		   "%s", err);
	zassert_equal(req.thresholds.vel_warn, 1.8f);
	zassert_equal(req.thresholds.temp_alarm, 70.0f);
}

ZTEST(rpc_json, test_set_thresholds_each_key_missing)
{
	static const char *const keys[] = {"vel_warn",  "vel_alarm", "kurt_warn",
					   "kurt_alarm", "temp_warn", "temp_alarm"};
	char json[256];
	char expected[RPC_ERROR_LEN];

	for (size_t skip = 0; skip < ARRAY_SIZE(keys); ++skip) {
		int n = snprintf(json, sizeof(json), "{\"method\":\"setThresholds\",\"params\":{");
		bool first = true;

		for (size_t i = 0; i < ARRAY_SIZE(keys); ++i) {
			if (i != skip) {
				n += snprintf(json + n, sizeof(json) - (size_t)n, "%s\"%s\":%u",
					      first ? "" : ",", keys[i], (unsigned int)(i + 1U));
				first = false;
			}
		}
		snprintf(json + n, sizeof(json) - (size_t)n, "}}");
		snprintf(expected, sizeof(expected), "missing params.%s", keys[skip]);
		ASSERT_ERR(json, -EINVAL, expected);
	}
}

ZTEST(rpc_json, test_set_thresholds_bad_params)
{
	ASSERT_ERR("{\"method\":\"setThresholds\"}", -EINVAL, "missing params");
	ASSERT_ERR("{\"method\":\"setThresholds\",\"params\":{}}", -EINVAL,
		   "missing params.vel_warn");
	ASSERT_ERR("{\"method\":\"setThresholds\",\"params\":{\"vel_warn\":\"2\"}}", -EINVAL,
		   "malformed request (bad JSON or wrong type)");
	ASSERT_ERR("{\"method\":\"setThresholds\",\"params\":[1,2]}", -EINVAL,
		   "malformed request (bad JSON or wrong type)");
}

ZTEST(rpc_json, test_set_thresholds_range_is_not_checked_here)
{
	/* 0 < warn < alarm is HealthMonitor::valid's job; syntax is fine. */
	zassert_ok(parse("{\"method\":\"setThresholds\",\"params\":{\"vel_warn\":9,"
			 "\"vel_alarm\":1,\"kurt_warn\":-1,\"kurt_alarm\":0,\"temp_warn\":0,"
			 "\"temp_alarm\":0}}"),
		   "%s", err);
	zassert_equal(req.thresholds.vel_warn, 9.0f);
	zassert_equal(req.thresholds.kurt_warn, -1.0f);
}

/* setScenario */

ZTEST(rpc_json, test_set_scenario_every_scenario)
{
	static const struct {
		const char *name;
		enum rpc_scenario s;
	} cases[] = {
		{"normal", RPC_SCENARIO_NORMAL},
		{"imbalance", RPC_SCENARIO_IMBALANCE},
		{"bearing_fault", RPC_SCENARIO_BEARING_FAULT},
		{"overheating", RPC_SCENARIO_OVERHEATING},
	};
	char json[96];

	for (size_t i = 0; i < ARRAY_SIZE(cases); ++i) {
		snprintf(json, sizeof(json),
			 "{\"method\":\"setScenario\",\"params\":{\"scenario\":\"%s\"}}",
			 cases[i].name);
		zassert_ok(parse(json), "%s: %s", json, err);
		zassert_equal(req.method, RPC_SET_SCENARIO);
		zassert_equal(req.scenario, cases[i].s);
		zassert_str_equal(rpc_scenario_name(req.scenario), cases[i].name);
	}
}

ZTEST(rpc_json, test_set_scenario_bad_params)
{
	ASSERT_ERR("{\"method\":\"setScenario\"}", -EINVAL, "missing params.scenario");
	ASSERT_ERR("{\"method\":\"setScenario\",\"params\":{}}", -EINVAL,
		   "missing params.scenario");
	ASSERT_ERR("{\"method\":\"setScenario\",\"params\":{\"scenario\":\"meltdown\"}}",
		   -EINVAL,
		   "invalid scenario (normal, imbalance, bearing_fault, overheating)");
	ASSERT_ERR("{\"method\":\"setScenario\",\"params\":{\"scenario\":true}}", -EINVAL,
		   "malformed request (bad JSON or wrong type)");
}

/* getStatus */

ZTEST(rpc_json, test_get_status_with_and_without_params)
{
	zassert_ok(parse("{\"method\":\"getStatus\"}"), "%s", err);
	zassert_equal(req.method, RPC_GET_STATUS);
	zassert_ok(parse("{\"method\":\"getStatus\",\"params\":{}}"), "%s", err);
	zassert_equal(req.method, RPC_GET_STATUS);
	/* ThingsBoard sends "params":{} by default; "params":null is not an object. */
}

/* Request-level errors */

ZTEST(rpc_json, test_unknown_method)
{
	ASSERT_ERR("{\"method\":\"reboot\",\"params\":{}}", -ENOTSUP, "unknown method: reboot");
	ASSERT_ERR("{\"method\":\"setled\",\"params\":{\"color\":\"red\"}}", -ENOTSUP,
		   "unknown method: setled");
	ASSERT_ERR("{\"method\":\"\"}", -ENOTSUP, "unknown method: ");
}

ZTEST(rpc_json, test_unknown_method_name_is_truncated)
{
	char json[200];

	snprintf(json, sizeof(json), "{\"method\":\"%0100d\"}", 0);
	zassert_equal(parse(json), -ENOTSUP);
	zassert_true(strlen(err) < sizeof(err));
	zassert_true(strncmp(err, "unknown method: 0000", 20) == 0, "%s", err);
}

ZTEST(rpc_json, test_missing_method)
{
	ASSERT_ERR("{}", -EINVAL, "missing method");
	ASSERT_ERR("{\"params\":{\"color\":\"red\"}}", -EINVAL, "missing method");
	ASSERT_ERR("{\"method\":3}", -EINVAL, "malformed request (bad JSON or wrong type)");
}

ZTEST(rpc_json, test_malformed_json)
{
	static const char *const bad[] = {
		"not json", "{", "{\"method\":\"getStatus\"", "[\"getStatus\"]",
		"{\"method\":\"setLed\",\"params\":{\"color\":\"red\"}",
	};

	for (size_t i = 0; i < ARRAY_SIZE(bad); ++i) {
		const int rc = parse(bad[i]);

		zassert_equal(rc, -EINVAL, "%s -> %d (%s)", bad[i], rc, err);
		zassert_true(err[0] != '\0', "%s: no error message", bad[i]);
	}
}

ZTEST(rpc_json, test_empty_and_null)
{
	ASSERT_ERR("", -EINVAL, "empty request");
	zassert_equal(rpc_parse(NULL, 4, &req, err, sizeof(err)), -EINVAL);
	zassert_equal(rpc_parse(in, 4, NULL, err, sizeof(err)), -EINVAL);
	/* No error buffer is fine too. */
	strcpy(in, "{}");
	zassert_equal(rpc_parse(in, 2, &req, NULL, 0), -EINVAL);
}

ZTEST(rpc_json, test_oversized_payload)
{
	/* A valid request padded with whitespace past the limit. */
	static const char head[] = "{\"method\":\"getStatus\"";
	const size_t n = RPC_MAX_PAYLOAD + 1U;

	memset(in, ' ', n);
	memcpy(in, head, sizeof(head) - 1U);
	in[n - 1U] = '}';
	in[n] = '\0';
	zassert_equal(rpc_parse(in, n, &req, err, sizeof(err)), -E2BIG);
	zassert_str_equal(err, "payload too large");

	/* Exactly at the limit is accepted. */
	in[n - 1U] = ' ';
	in[n - 2U] = '}';
	zassert_ok(rpc_parse(in, n - 1U, &req, err, sizeof(err)), "%s", err);
	zassert_equal(req.method, RPC_GET_STATUS);
}

/* Topic id */

ZTEST(rpc_json, test_request_id)
{
	uint32_t id = 0U;
	static const char t42[] = "v1/devices/me/rpc/request/42";
	static const char tmax[] = "v1/devices/me/rpc/request/4294967295";

	zassert_ok(rpc_request_id(t42, strlen(t42), &id));
	zassert_equal(id, 42U);
	zassert_ok(rpc_request_id(tmax, strlen(tmax), &id));
	zassert_equal(id, UINT32_MAX);
	/* Length bounds the topic: it is not NUL-terminated in MQTT. */
	zassert_ok(rpc_request_id(t42, strlen(t42) - 1U, &id));
	zassert_equal(id, 4U);
}

ZTEST(rpc_json, test_request_id_invalid)
{
	static const char *const bad[] = {
		"v1/devices/me/rpc/request/",   "v1/devices/me/rpc/request/x1",
		"v1/devices/me/rpc/request/1x", "v1/devices/me/rpc/request/-1",
		"v1/devices/me/rpc/response/1", "v1/devices/me/attributes",
		"v1/devices/me/rpc/request/4294967296",
		"",
	};
	uint32_t id = 7U;

	for (size_t i = 0; i < ARRAY_SIZE(bad); ++i) {
		zassert_equal(rpc_request_id(bad[i], strlen(bad[i]), &id), -EINVAL, "%s", bad[i]);
	}
	zassert_equal(id, 7U, "id written on error");
	zassert_equal(rpc_request_id(NULL, 3, &id), -EINVAL);
}

/* Replies */

ZTEST(rpc_json, test_encode_ok)
{
	const int n = rpc_encode_ok(out, sizeof(out));

	zassert_str_equal(out, "{\"ok\":true}");
	zassert_equal(n, (int)strlen(out));
}

ZTEST(rpc_json, test_encode_error)
{
	zassert_true(rpc_encode_error("unknown method: reboot", out, sizeof(out)) > 0);
	zassert_str_equal(out, "{\"ok\":false,\"error\":\"unknown method: reboot\"}");
}

/* An error that quotes user input is escaped and still parses. */
struct error_back {
	bool ok;
	const char *error;
};
static const struct json_obj_descr error_back_descr[] = {
	JSON_OBJ_DESCR_PRIM(struct error_back, ok, JSON_TOK_TRUE),
	JSON_OBJ_DESCR_PRIM(struct error_back, error, JSON_TOK_STRING),
};

static void assert_parses_back(int n)
{
	struct error_back back = {.ok = true, .error = NULL};
	static char copy[sizeof(out)]; /* json_obj_parse writes into its input */

	zassert_true(n > 0, "%d", n);
	memcpy(copy, out, (size_t)n + 1U);
	zassert_equal(json_obj_parse(copy, (size_t)n, error_back_descr,
				     ARRAY_SIZE(error_back_descr), &back),
		      0x3, "%s", out);
	zassert_false(back.ok);
}

ZTEST(rpc_json, test_encode_error_escapes)
{
	assert_parses_back(rpc_encode_error("bad \"x\" \\ y", out, sizeof(out)));
	zassert_str_equal(out, "{\"ok\":false,\"error\":\"bad \\\"x\\\" \\\\ y\"}");

	/* json.h keeps escapes raw in parsed strings; echoing a method name with
	 * quotes and backslashes back in an error is still valid JSON. */
	zassert_equal(parse("{\"method\":\"a\\\"b\\\\c\"}"), -ENOTSUP);
	assert_parses_back(rpc_encode_error(err, out, sizeof(out)));
}

static const struct rpc_status status = {
	.state = "WARN",
	.trigger = "velocity",
	.led = "red",
	.led_mode = "red",
	.scenario = "imbalance",
	.thresholds = {1.5f, 4.5f, 4.0f, 6.0f, 60.0f, 75.0f},
};

ZTEST(rpc_json, test_encode_status)
{
	const int n = rpc_encode_status(&status, out, sizeof(out));

	zassert_true(n > 0, "%d", n);
	zassert_str_equal(out, "{\"ok\":true,\"state\":\"WARN\",\"trigger\":\"velocity\","
			       "\"led\":\"red\",\"led_mode\":\"red\",\"scenario\":\"imbalance\","
			       "\"thresholds\":{\"vel_warn\":1.5,\"vel_alarm\":4.5,"
			       "\"kurt_warn\":4,\"kurt_alarm\":6,\"temp_warn\":60,"
			       "\"temp_alarm\":75}}");
}

ZTEST(rpc_json, test_encode_buffer_limits)
{
	char small[12];

	/* {"ok":true} is 11 chars + NUL: fits exactly, one less does not. */
	zassert_equal(rpc_encode_ok(small, sizeof(small)), 11);
	zassert_equal(rpc_encode_ok(small, sizeof(small) - 1U), -ENOMEM);
	zassert_equal(rpc_encode_status(&status, out, 40), -ENOMEM);
	zassert_equal(rpc_encode_ok(NULL, 8), -EINVAL);

	struct rpc_status missing = status;

	missing.led_mode = NULL;
	zassert_equal(rpc_encode_status(&missing, out, sizeof(out)), -EINVAL);
}

ZTEST_SUITE(rpc_json, NULL, NULL, NULL, NULL, NULL);
