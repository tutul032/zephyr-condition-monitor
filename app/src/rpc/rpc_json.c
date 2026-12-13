/* SPDX-License-Identifier: Apache-2.0 */

#include "rpc/rpc_json.h"

#include <errno.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/data/json.h>
#include <zephyr/sys/util.h>

/* Members are read through the json.h descriptors (offsetof), which cppcheck
 * does not see because it is not given Zephyr's json.h. */
struct params_json {
	const char *color;    /* cppcheck-suppress unusedStructMember */
	const char *scenario; /* cppcheck-suppress unusedStructMember */
	struct rpc_thresholds t;
};

struct request_json {
	const char *method;        /* cppcheck-suppress unusedStructMember */
	struct params_json params; /* cppcheck-suppress unusedStructMember */
};

#define THRESHOLD_KEYS(struct_, prefix)                                                        \
	JSON_OBJ_DESCR_PRIM_NAMED(struct_, "vel_warn", prefix vel_warn, JSON_TOK_FLOAT_FP),    \
	JSON_OBJ_DESCR_PRIM_NAMED(struct_, "vel_alarm", prefix vel_alarm, JSON_TOK_FLOAT_FP),  \
	JSON_OBJ_DESCR_PRIM_NAMED(struct_, "kurt_warn", prefix kurt_warn, JSON_TOK_FLOAT_FP),  \
	JSON_OBJ_DESCR_PRIM_NAMED(struct_, "kurt_alarm", prefix kurt_alarm, JSON_TOK_FLOAT_FP),\
	JSON_OBJ_DESCR_PRIM_NAMED(struct_, "temp_warn", prefix temp_warn, JSON_TOK_FLOAT_FP),  \
	JSON_OBJ_DESCR_PRIM_NAMED(struct_, "temp_alarm", prefix temp_alarm, JSON_TOK_FLOAT_FP)

static const struct json_obj_descr params_descr[] = {
	JSON_OBJ_DESCR_PRIM(struct params_json, color, JSON_TOK_STRING),
	JSON_OBJ_DESCR_PRIM(struct params_json, scenario, JSON_TOK_STRING),
	THRESHOLD_KEYS(struct params_json, t.),
};

static const struct json_obj_descr request_descr[] = {
	JSON_OBJ_DESCR_PRIM(struct request_json, method, JSON_TOK_STRING),
	JSON_OBJ_DESCR_OBJECT(struct request_json, params, params_descr),
};
#define REQUEST_HAS_METHOD BIT(0)
#define REQUEST_HAS_PARAMS BIT(1)

static const char *const led_names[] = {
	[RPC_LED_OFF] = "off",       [RPC_LED_GREEN] = "green", [RPC_LED_YELLOW] = "yellow",
	[RPC_LED_RED] = "red",       [RPC_LED_AUTO] = "auto",
};

static const char *const scenario_names[] = {
	[RPC_SCENARIO_NORMAL] = "normal",
	[RPC_SCENARIO_IMBALANCE] = "imbalance",
	[RPC_SCENARIO_BEARING_FAULT] = "bearing_fault",
	[RPC_SCENARIO_OVERHEATING] = "overheating",
};

static const char *const method_names[] = {
	[RPC_SET_LED] = "setLed",
	[RPC_SET_THRESHOLDS] = "setThresholds",
	[RPC_SET_SCENARIO] = "setScenario",
	[RPC_GET_STATUS] = "getStatus",
};

const char *rpc_led_name(enum rpc_led led)
{
	return (size_t)led < ARRAY_SIZE(led_names) ? led_names[led] : "?";
}

const char *rpc_scenario_name(enum rpc_scenario scenario)
{
	return (size_t)scenario < ARRAY_SIZE(scenario_names) ? scenario_names[scenario] : "?";
}

/* Index of `s` in `names`, or -1. */
static int lookup(const char *s, const char *const *names, size_t n)
{
	for (size_t i = 0; i < n; ++i) {
		if (strcmp(s, names[i]) == 0) {
			return (int)i;
		}
	}
	return -1;
}

static int fail(int rc, char *err, size_t err_len, const char *msg)
{
	if (err != NULL && err_len > 0U) {
		snprintf(err, err_len, "%s", msg);
	}
	return rc;
}

static int parse_thresholds(const struct params_json *p, struct rpc_thresholds *out, char *err,
			    size_t err_len)
{
	/* Sentinel: a key that was not in the request is still NaN. */
	const struct {
		const char *key;
		float value;
	} fields[] = {
		{"vel_warn", p->t.vel_warn},   {"vel_alarm", p->t.vel_alarm},
		{"kurt_warn", p->t.kurt_warn}, {"kurt_alarm", p->t.kurt_alarm},
		{"temp_warn", p->t.temp_warn}, {"temp_alarm", p->t.temp_alarm},
	};

	for (size_t i = 0; i < ARRAY_SIZE(fields); ++i) {
		if (isnan(fields[i].value)) {
			if (err != NULL && err_len > 0U) {
				snprintf(err, err_len, "missing params.%s", fields[i].key);
			}
			return -EINVAL;
		}
		if (isinf(fields[i].value)) {
			if (err != NULL && err_len > 0U) {
				snprintf(err, err_len, "params.%s out of range", fields[i].key);
			}
			return -EINVAL;
		}
	}
	*out = p->t;
	return 0;
}

int rpc_parse(char *json, size_t len, struct rpc_request *out, char *err, size_t err_len)
{
	if (err != NULL && err_len > 0U) {
		err[0] = '\0';
	}
	if (out == NULL) {
		return fail(-EINVAL, err, err_len, "no request");
	}
	memset(out, 0, sizeof(*out));
	out->method = RPC_METHOD_NONE;
	if (json == NULL) {
		return fail(-EINVAL, err, err_len, "no request");
	}
	if (len > RPC_MAX_PAYLOAD) {
		return fail(-E2BIG, err, err_len, "payload too large");
	}
	if (len == 0U) {
		return fail(-EINVAL, err, err_len, "empty request");
	}

	struct request_json req = {
		.method = NULL,
		.params = {
			.color = NULL,
			.scenario = NULL,
			.t = {NAN, NAN, NAN, NAN, NAN, NAN},
		},
	};
	const int64_t found = json_obj_parse(json, len, request_descr, ARRAY_SIZE(request_descr),
					     &req);
	if (found < 0) {
		return fail(-EINVAL, err, err_len, "malformed request (bad JSON or wrong type)");
	}
	if ((found & REQUEST_HAS_METHOD) == 0 || req.method == NULL) {
		return fail(-EINVAL, err, err_len, "missing method");
	}

	const int method = lookup(req.method, method_names, ARRAY_SIZE(method_names));
	if (method < 0) {
		if (err != NULL && err_len > 0U) {
			snprintf(err, err_len, "unknown method: %.32s", req.method);
		}
		return -ENOTSUP;
	}

	out->method = (enum rpc_method)method;
	const bool has_params = (found & REQUEST_HAS_PARAMS) != 0;

	switch (out->method) {
	case RPC_SET_LED: {
		if (!has_params || req.params.color == NULL) {
			return fail(-EINVAL, err, err_len, "missing params.color");
		}
		const int led = lookup(req.params.color, led_names, ARRAY_SIZE(led_names));
		if (led < 0) {
			return fail(-EINVAL, err, err_len,
				    "invalid color (red, yellow, green, off, auto)");
		}
		out->led = (enum rpc_led)led;
		return 0;
	}
	case RPC_SET_THRESHOLDS:
		if (!has_params) {
			return fail(-EINVAL, err, err_len, "missing params");
		}
		return parse_thresholds(&req.params, &out->thresholds, err, err_len);
	case RPC_SET_SCENARIO: {
		if (!has_params || req.params.scenario == NULL) {
			return fail(-EINVAL, err, err_len, "missing params.scenario");
		}
		const int s = lookup(req.params.scenario, scenario_names,
				     ARRAY_SIZE(scenario_names));
		if (s < 0) {
			return fail(-EINVAL, err, err_len,
				    "invalid scenario (normal, imbalance, bearing_fault, "
				    "overheating)");
		}
		out->scenario = (enum rpc_scenario)s;
		return 0;
	}
	case RPC_GET_STATUS:
		return 0; /* params, if any, are ignored */
	case RPC_METHOD_NONE:
		break;
	}
	return fail(-ENOTSUP, err, err_len, "unknown method");
}

int rpc_request_id(const char *topic, size_t len, uint32_t *id)
{
	static const char prefix[] = "v1/devices/me/rpc/request/";
	const size_t plen = sizeof(prefix) - 1U;

	if (topic == NULL || id == NULL || len <= plen || strncmp(topic, prefix, plen) != 0) {
		return -EINVAL;
	}
	uint64_t v = 0U;
	for (size_t i = plen; i < len; ++i) {
		const char c = topic[i];
		if (c < '0' || c > '9') {
			return -EINVAL;
		}
		v = v * 10U + (uint64_t)(c - '0');
		if (v > UINT32_MAX) {
			return -EINVAL;
		}
	}
	*id = (uint32_t)v;
	return 0;
}

/* Encoding */

struct ok_json {
	bool ok; /* cppcheck-suppress unusedStructMember */
};

struct error_json {
	bool ok;           /* cppcheck-suppress unusedStructMember */
	const char *error; /* cppcheck-suppress unusedStructMember */
};

struct status_json {
	bool ok;                          /* cppcheck-suppress unusedStructMember */
	struct rpc_status s;
};

static const struct json_obj_descr ok_descr[] = {
	JSON_OBJ_DESCR_PRIM(struct ok_json, ok, JSON_TOK_TRUE),
};

static const struct json_obj_descr error_descr[] = {
	JSON_OBJ_DESCR_PRIM(struct error_json, ok, JSON_TOK_TRUE),
	JSON_OBJ_DESCR_PRIM(struct error_json, error, JSON_TOK_STRING),
};

static const struct json_obj_descr thresholds_descr[] = {
	THRESHOLD_KEYS(struct rpc_thresholds, ),
};

static const struct json_obj_descr status_descr[] = {
	JSON_OBJ_DESCR_PRIM(struct status_json, ok, JSON_TOK_TRUE),
	JSON_OBJ_DESCR_PRIM_NAMED(struct status_json, "state", s.state, JSON_TOK_STRING),
	JSON_OBJ_DESCR_PRIM_NAMED(struct status_json, "trigger", s.trigger, JSON_TOK_STRING),
	JSON_OBJ_DESCR_PRIM_NAMED(struct status_json, "led", s.led, JSON_TOK_STRING),
	JSON_OBJ_DESCR_PRIM_NAMED(struct status_json, "led_mode", s.led_mode, JSON_TOK_STRING),
	JSON_OBJ_DESCR_PRIM_NAMED(struct status_json, "scenario", s.scenario, JSON_TOK_STRING),
	JSON_OBJ_DESCR_OBJECT_NAMED(struct status_json, "thresholds", s.thresholds,
				    thresholds_descr),
};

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
		return -ENOMEM;
	}
	const int rc = json_obj_encode_buf(descr, n, val, buf, len);
	return rc < 0 ? rc : (int)strlen(buf);
}

int rpc_encode_ok(char *buf, size_t len)
{
	const struct ok_json v = {.ok = true};

	return encode(ok_descr, ARRAY_SIZE(ok_descr), &v, buf, len);
}

int rpc_encode_error(const char *error, char *buf, size_t len)
{
	const struct error_json v = {.ok = false, .error = error != NULL ? error : "error"};

	return encode(error_descr, ARRAY_SIZE(error_descr), &v, buf, len);
}

int rpc_encode_status(const struct rpc_status *s, char *buf, size_t len)
{
	if (s == NULL || s->state == NULL || s->trigger == NULL || s->led == NULL ||
	    s->led_mode == NULL || s->scenario == NULL) {
		return -EINVAL;
	}
	const struct status_json v = {.ok = true, .s = *s};

	return encode(status_descr, ARRAY_SIZE(status_descr), &v, buf, len);
}
