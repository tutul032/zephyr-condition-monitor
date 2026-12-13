/* SPDX-License-Identifier: Apache-2.0 */
/*
 * ThingsBoard server-side RPC: request parser and reply encoders.
 *
 * Pure C on Zephyr's json.h and libc only (no kernel), so it is unit-tested
 * on its own. Requests arrive on v1/devices/me/rpc/request/<id> as
 *   {"method":"<name>","params":{...}}
 * Replies go to v1/devices/me/rpc/response/<id> as
 *   {"ok":true,...} or {"ok":false,"error":"..."}
 *
 * The parser checks syntax and presence; value ranges (0 < warn < alarm) are
 * checked by the caller (HealthMonitor::valid).
 */

#ifndef RPC_JSON_H_
#define RPC_JSON_H_

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Array sizes, also used from C; kept as macros like DSP_BLOCK_SIZE. */
/* NOLINTBEGIN(modernize-macro-to-enum) */
/* Largest request payload accepted, in bytes. */
#define RPC_MAX_PAYLOAD 512
/* Room for any error message from rpc_parse(). */
#define RPC_ERROR_LEN 96
/* NOLINTEND(modernize-macro-to-enum) */

/* Plain C enums (no fixed base type before C23). */
/* NOLINTBEGIN(performance-enum-size) */
enum rpc_method {
	RPC_METHOD_NONE = -1, /* not parsed, or not a known method */
	RPC_SET_LED = 0,
	RPC_SET_THRESHOLDS = 1,
	RPC_SET_SCENARIO = 2,
	RPC_GET_STATUS = 3,
};

enum rpc_led {
	RPC_LED_OFF = 0,
	RPC_LED_GREEN = 1,
	RPC_LED_YELLOW = 2,
	RPC_LED_RED = 3,
	RPC_LED_AUTO = 4, /* clear the override: the LED follows the state */
};

/* Same order as sensors::Scenario. */
enum rpc_scenario {
	RPC_SCENARIO_NORMAL = 0,
	RPC_SCENARIO_IMBALANCE = 1,
	RPC_SCENARIO_BEARING_FAULT = 2,
	RPC_SCENARIO_OVERHEATING = 3,
};
/* NOLINTEND(performance-enum-size) */

/* Thresholds as JSON keys: params of setThresholds, getStatus and attributes. */
struct rpc_thresholds {
	float vel_warn;   /* mm/s */
	float vel_alarm;
	float kurt_warn;
	float kurt_alarm;
	float temp_warn;  /* degrees C */
	float temp_alarm;
};

struct rpc_request {
	enum rpc_method method;
	enum rpc_led led;             /* setLed */
	enum rpc_scenario scenario;   /* setScenario */
	struct rpc_thresholds thresholds; /* setThresholds */
};

/*
 * Parse a request. `json` is modified (strings are terminated in place).
 * Returns 0, or a negative errno with a message for the reply in err:
 *   -E2BIG   payload larger than RPC_MAX_PAYLOAD
 *   -EINVAL  malformed JSON, missing method, bad or missing params
 *   -ENOTSUP unknown method
 * out->method is set as soon as the method is known (also when its params
 * are bad, for the log), RPC_METHOD_NONE before that.
 */
int rpc_parse(char *json, size_t len, struct rpc_request *out, char *err, size_t err_len);

/* Request id from a topic "v1/devices/me/rpc/request/<id>". 0 or -EINVAL. */
int rpc_request_id(const char *topic, size_t len, uint32_t *id);

/* getStatus reply contents. Strings must outlive the call. */
struct rpc_status {
	const char *state;    /* "OK" / "WARN" / "ALARM" */
	const char *trigger;  /* "velocity" / ... / "none" */
	const char *led;      /* colour shown */
	const char *led_mode; /* "auto" or the override colour */
	const char *scenario; /* replay scenario, or "hw" */
	struct rpc_thresholds thresholds;
};

/* Replies; each returns the length written (NUL-terminated) or -errno. */
int rpc_encode_ok(char *buf, size_t len);
int rpc_encode_error(const char *error, char *buf, size_t len);
int rpc_encode_status(const struct rpc_status *s, char *buf, size_t len);

/* Names, as used in requests and replies. */
const char *rpc_led_name(enum rpc_led led);
const char *rpc_scenario_name(enum rpc_scenario scenario);

#ifdef __cplusplus
}
#endif

#endif /* RPC_JSON_H_ */
