// SPDX-License-Identifier: Apache-2.0

#include "rpc/rpc_handler.hpp"

#include "control/commands.hpp"
#include "health/health_monitor.hpp"
#include "led/led.hpp"
#include "led/status_indicator.hpp"
#include "rpc/rpc_json.h"
#include "telemetry/telemetry_json.h"

namespace rpc {

namespace {

static_assert(static_cast<int>(RPC_LED_OFF) == static_cast<int>(led::Color::off) &&
		      static_cast<int>(RPC_LED_GREEN) == static_cast<int>(led::Color::green) &&
		      static_cast<int>(RPC_LED_YELLOW) == static_cast<int>(led::Color::yellow) &&
		      static_cast<int>(RPC_LED_RED) == static_cast<int>(led::Color::red),
	      "rpc_led and led::Color differ");
static_assert(static_cast<int>(RPC_SCENARIO_NORMAL) ==
			      static_cast<int>(sensors::Scenario::normal) &&
		      static_cast<int>(RPC_SCENARIO_IMBALANCE) ==
			      static_cast<int>(sensors::Scenario::imbalance) &&
		      static_cast<int>(RPC_SCENARIO_BEARING_FAULT) ==
			      static_cast<int>(sensors::Scenario::bearing_fault) &&
		      static_cast<int>(RPC_SCENARIO_OVERHEATING) ==
			      static_cast<int>(sensors::Scenario::overheating),
	      "rpc_scenario and sensors::Scenario differ");

const char *method_name(rpc_method m)
{
	switch (m) {
	case RPC_SET_LED:
		return "setLed";
	case RPC_SET_THRESHOLDS:
		return "setThresholds";
	case RPC_SET_SCENARIO:
		return "setScenario";
	case RPC_GET_STATUS:
		return "getStatus";
	case RPC_METHOD_NONE:
		break;
	}
	return "?";
}

health::Thresholds to_health(const rpc_thresholds &t)
{
	health::Thresholds h;
	h.velocity = {t.vel_warn, t.vel_alarm};
	h.kurtosis = {t.kurt_warn, t.kurt_alarm};
	h.temperature = {t.temp_warn, t.temp_alarm};
	return h;
}

rpc_thresholds to_rpc(const health::Thresholds &h)
{
	return rpc_thresholds{h.velocity.warn,	 h.velocity.alarm,    h.kurtosis.warn,
			      h.kurtosis.alarm, h.temperature.warn, h.temperature.alarm};
}

const char *led_mode(const control::Snapshot &s)
{
	return s.led_auto ? "auto" : led::color_name(s.led);
}

const char *scenario_label(const Attributes &a)
{
	return a.simulated ? sensors::scenario_name(a.scenario) : "hw";
}

Result error(Result r, const char *message, char *reply, size_t reply_len)
{
	r.ok = false;
	r.len = rpc_encode_error(message, reply, reply_len);
	return r;
}

Result success(Result r, char *reply, size_t reply_len)
{
	r.ok = true;
	r.changed = true;
	r.len = rpc_encode_ok(reply, reply_len);
	return r;
}

} // namespace

Attributes current_attributes(const sensors::ScenarioControl *scenarios)
{
	Attributes a;
	a.status = control::snapshot();
	a.simulated = scenarios != nullptr;
	if (scenarios != nullptr) {
		a.scenario = scenarios->scenario();
	}
	return a;
}

int encode_attributes(const Attributes &a, char *buf, size_t len)
{
	const rpc_thresholds t = to_rpc(a.status.thresholds);
	const telemetry_attributes attrs{
		CONFIG_APP_VERSION,
		CONFIG_BOARD_TARGET,
		scenario_label(a),
		led::color_name(a.status.led),
		led_mode(a.status),
		t.vel_warn,
		t.vel_alarm,
		t.kurt_warn,
		t.kurt_alarm,
		t.temp_warn,
		t.temp_alarm,
	};
	return telemetry_json_encode_attributes(&attrs, buf, len);
}

Result handle(char *payload, size_t len, char *reply, size_t reply_len,
	      sensors::ScenarioControl *scenarios)
{
	Result r;
	r.attributes = current_attributes(scenarios);

	rpc_request req{};
	char err[RPC_ERROR_LEN];
	const int rc = rpc_parse(payload, len, &req, err, sizeof(err));
	r.method = method_name(req.method);
	if (rc != 0) {
		return error(r, err, reply, reply_len);
	}
	control::Snapshot &next = r.attributes.status;

	switch (req.method) {
	case RPC_SET_LED: {
		const bool automatic = req.led == RPC_LED_AUTO;
		const auto color = static_cast<led::Color>(req.led);
		if (control::post(automatic ? control::Command::led_auto_mode()
				   : control::Command::led(color)) != 0) {
			return error(r, "busy, try again", reply, reply_len);
		}
		next.led_auto = automatic;
		next.led = automatic ? led::color_for(next.level) : color;
		return success(r, reply, reply_len);
	}
	case RPC_SET_THRESHOLDS: {
		const health::Thresholds t = to_health(req.thresholds);
		if (!health::HealthMonitor::valid(t)) {
			return error(r, "invalid thresholds: need 0 < warn < alarm", reply,
				     reply_len);
		}
		if (control::post(control::Command::set(t)) != 0) {
			return error(r, "busy, try again", reply, reply_len);
		}
		next.thresholds = t;
		return success(r, reply, reply_len);
	}
	case RPC_SET_SCENARIO: {
		if (scenarios == nullptr) {
			return error(r, "no simulated source (real sensor)", reply, reply_len);
		}
		const auto s = static_cast<sensors::Scenario>(req.scenario);
		if (scenarios->set_scenario(s) != 0) {
			return error(r, "scenario rejected", reply, reply_len);
		}
		// scenario() reports the change from the next block on.
		r.attributes.scenario = s;
		return success(r, reply, reply_len);
	}
	case RPC_GET_STATUS: {
		const control::Snapshot &s = r.attributes.status;
		const rpc_status status{
			health::level_name(s.level),
			health::metric_name(s.trigger),
			led::color_name(s.led),
			led_mode(s),
			scenario_label(r.attributes),
			to_rpc(s.thresholds),
		};
		r.ok = true;
		r.len = rpc_encode_status(&status, reply, reply_len);
		return r;
	}
	case RPC_METHOD_NONE:
		break;
	}
	return error(r, "unknown method", reply, reply_len);
}

} // namespace rpc
