// SPDX-License-Identifier: Apache-2.0
//
// rpc::handle: actions, replies and attributes for each method, with the
// real command queue and status snapshot and a fake scenario control.

#include <zephyr/ztest.h>

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "control/commands.hpp"
#include "control/status.hpp"
#include "rpc/rpc_handler.hpp"
#include "rpc/rpc_json.h"

using control::Command;
using health::Level;
using led::Color;
using sensors::Scenario;

namespace {

class FakeScenarios final : public sensors::ScenarioControl {
public:
	int set_scenario(Scenario s) override
	{
		requested_ = s;
		++calls_;
		return 0;
	}
	[[nodiscard]] Scenario scenario() const override { return current_; }

	Scenario current_ = Scenario::normal;
	Scenario requested_ = Scenario::normal;
	int calls_ = 0;
};

char payload[RPC_MAX_PAYLOAD + 64];
char reply[384];
char attrs[512];

rpc::Result call(const char *json, sensors::ScenarioControl *sc)
{
	const size_t n = strlen(json);
	memcpy(payload, json, n + 1);
	memset(reply, 0, sizeof(reply));
	return rpc::handle(payload, n, reply, sizeof(reply), sc);
}

const char *attributes(const rpc::Result &r)
{
	zassert_true(rpc::encode_attributes(r.attributes, attrs, sizeof(attrs)) > 0);
	return attrs;
}

size_t queued()
{
	Command cmd;
	size_t n = 0;
	while (control::take(cmd)) {
		++n;
	}
	return n;
}

void *setup()
{
	control::init();
	return nullptr;
}

void before(void * /*fixture*/)
{
	control::purge();
	control::publish(control::Snapshot{}); // OK, none, LED off, auto, defaults
}

} // namespace

ZTEST_SUITE(rpc_handler, nullptr, setup, before, nullptr, nullptr);

ZTEST(rpc_handler, test_set_led_posts_override)
{
	const rpc::Result r = call(R"({"method":"setLed","params":{"color":"red"}})", nullptr);

	zassert_true(r.ok);
	zassert_true(r.changed);
	zassert_str_equal(r.method, "setLed");
	zassert_str_equal(reply, R"({"ok":true})");
	zassert_equal(r.len, (int)strlen(reply));

	Command cmd;
	zassert_true(control::take(cmd));
	zassert_equal(cmd.type, Command::Type::set_led);
	zassert_equal(cmd.color, Color::red);
	zassert_false(cmd.led_auto);
	zassert_false(control::take(cmd));

	// The attributes already show the change (applied at the next block).
	zassert_not_null(strstr(attributes(r), R"("led":"red","led_mode":"red")"), "%s", attrs);
}

ZTEST(rpc_handler, test_set_led_auto_clears_override)
{
	control::Snapshot s;
	s.level = Level::warn;
	s.led = Color::red;
	s.led_auto = false;
	control::publish(s);

	const rpc::Result r = call(R"({"method":"setLed","params":{"color":"auto"}})", nullptr);

	zassert_true(r.ok);
	Command cmd;
	zassert_true(control::take(cmd));
	zassert_true(cmd.led_auto);
	// Back to the colour for WARN.
	zassert_not_null(strstr(attributes(r), R"("led":"yellow","led_mode":"auto")"), "%s",
			 attrs);
}

ZTEST(rpc_handler, test_set_thresholds_valid)
{
	const rpc::Result r = call(R"({"method":"setThresholds","params":{"vel_warn":2,)"
				   R"("vel_alarm":5,"kurt_warn":4.5,"kurt_alarm":7,)"
				   R"("temp_warn":55,"temp_alarm":70}})",
				   nullptr);

	zassert_true(r.ok);
	zassert_str_equal(reply, R"({"ok":true})");
	Command cmd;
	zassert_true(control::take(cmd));
	zassert_equal(cmd.type, Command::Type::set_thresholds);
	zassert_equal(cmd.thresholds.velocity.warn, 2.0f);
	zassert_equal(cmd.thresholds.kurtosis.warn, 4.5f);
	zassert_equal(cmd.thresholds.temperature.alarm, 70.0f);
	zassert_not_null(strstr(attributes(r), R"("vel_warn":2,"vel_alarm":5,"kurt_warn":4.5,)"
					       R"("kurt_alarm":7,"temp_warn":55,"temp_alarm":70})"),
			 "%s", attrs);
}

ZTEST(rpc_handler, test_set_thresholds_invalid_not_posted)
{
	static const char *const bad[] = {
		// warn >= alarm
		R"({"method":"setThresholds","params":{"vel_warn":5,"vel_alarm":2,)"
		R"("kurt_warn":4,"kurt_alarm":6,"temp_warn":60,"temp_alarm":75}})",
		// zero
		R"({"method":"setThresholds","params":{"vel_warn":0,"vel_alarm":2,)"
		R"("kurt_warn":4,"kurt_alarm":6,"temp_warn":60,"temp_alarm":75}})",
		// negative
		R"({"method":"setThresholds","params":{"vel_warn":1,"vel_alarm":2,)"
		R"("kurt_warn":4,"kurt_alarm":6,"temp_warn":-60,"temp_alarm":75}})",
	};

	for (const char *json : bad) {
		const rpc::Result r = call(json, nullptr);

		zassert_false(r.ok, "%s", json);
		zassert_false(r.changed);
		zassert_str_equal(reply,
				  R"({"ok":false,"error":"invalid thresholds: need 0 < warn < alarm"})");
		zassert_equal(queued(), 0U, "posted invalid thresholds");
	}
}

ZTEST(rpc_handler, test_full_queue_is_busy)
{
	for (int i = 0; i < CONFIG_APP_COMMAND_QUEUE_DEPTH; ++i) {
		zassert_true(call(R"({"method":"setLed","params":{"color":"off"}})", nullptr).ok);
	}
	const rpc::Result r = call(R"({"method":"setLed","params":{"color":"red"}})", nullptr);

	zassert_false(r.ok);
	zassert_false(r.changed);
	zassert_str_equal(reply, R"({"ok":false,"error":"busy, try again"})");
	zassert_equal(queued(), (size_t)CONFIG_APP_COMMAND_QUEUE_DEPTH);
}

ZTEST(rpc_handler, test_set_scenario)
{
	FakeScenarios sc;
	const rpc::Result r =
		call(R"({"method":"setScenario","params":{"scenario":"bearing_fault"}})", &sc);

	zassert_true(r.ok);
	zassert_true(r.changed);
	zassert_equal(sc.calls_, 1);
	zassert_equal(sc.requested_, Scenario::bearing_fault);
	zassert_equal(queued(), 0U, "scenario goes direct, not via the health thread");
	zassert_not_null(strstr(attributes(r), R"("scenario":"bearing_fault")"), "%s", attrs);
}

ZTEST(rpc_handler, test_set_scenario_without_simulated_source)
{
	const rpc::Result r =
		call(R"({"method":"setScenario","params":{"scenario":"normal"}})", nullptr);

	zassert_false(r.ok);
	zassert_str_equal(r.method, "setScenario");
	zassert_str_equal(reply, R"j({"ok":false,"error":"no simulated source (real sensor)"})j");
}

ZTEST(rpc_handler, test_get_status)
{
	control::Snapshot s;
	s.level = Level::alarm;
	s.trigger = health::Metric::kurtosis;
	s.led = Color::red;
	s.led_auto = true;
	control::publish(s);
	FakeScenarios sc;
	sc.current_ = Scenario::bearing_fault;

	const rpc::Result r = call(R"({"method":"getStatus","params":{}})", &sc);

	zassert_true(r.ok);
	zassert_false(r.changed, "getStatus changes nothing");
	zassert_str_equal(reply, R"({"ok":true,"state":"ALARM","trigger":"kurtosis",)"
				 R"("led":"red","led_mode":"auto","scenario":"bearing_fault",)"
				 R"("thresholds":{"vel_warn":1.8,"vel_alarm":4.5,"kurt_warn":4,)"
				 R"("kurt_alarm":6,"temp_warn":60,"temp_alarm":75}})");
	zassert_equal(sc.calls_, 0);
}

ZTEST(rpc_handler, test_get_status_on_hardware)
{
	const rpc::Result r = call(R"({"method":"getStatus"})", nullptr);

	zassert_true(r.ok);
	zassert_not_null(strstr(reply, R"("scenario":"hw")"), "%s", reply);
}

ZTEST(rpc_handler, test_errors_reply_and_change_nothing)
{
	FakeScenarios sc;
	static const struct {
		const char *json;
		const char *reply;
		const char *method; // as logged
	} cases[] = {
		{R"({"method":"reboot"})", R"({"ok":false,"error":"unknown method: reboot"})", "?"},
		{R"({"method":"setLed","params":{"color":"blue"}})",
		 R"j({"ok":false,"error":"invalid color (red, yellow, green, off, auto)"})j",
		 "setLed"},
		{R"({"method":"setScenario","params":{}})",
		 R"({"ok":false,"error":"missing params.scenario"})", "setScenario"},
		{R"(garbage)", R"j({"ok":false,"error":"malformed request (bad JSON or wrong type)"})j",
		 "?"},
	};

	for (const auto &c : cases) {
		const rpc::Result r = call(c.json, &sc);

		zassert_false(r.ok, "%s", c.json);
		zassert_false(r.changed);
		zassert_str_equal(reply, c.reply, "%s -> %s", c.json, reply);
		zassert_str_equal(r.method, c.method, "%s", c.json);
	}
	zassert_equal(queued(), 0U);
	zassert_equal(sc.calls_, 0);
}

ZTEST(rpc_handler, test_oversized_payload_not_read)
{
	// The transport passes the received length; only that is looked at.
	const rpc::Result r =
		rpc::handle(payload, RPC_MAX_PAYLOAD + 100, reply, sizeof(reply), nullptr);

	zassert_false(r.ok);
	zassert_str_equal(reply, R"({"ok":false,"error":"payload too large"})");
}

ZTEST(rpc_handler, test_initial_attributes)
{
	FakeScenarios sc;
	const rpc::Attributes a = rpc::current_attributes(&sc);

	char expected[sizeof(attrs)];
	snprintf(expected, sizeof(expected),
		 R"({"fw_version":"%s","board":"%s","scenario":"normal","led":"off",)"
		 R"("led_mode":"auto","vel_warn":1.8,"vel_alarm":4.5,"kurt_warn":4,)"
		 R"("kurt_alarm":6,"temp_warn":60,"temp_alarm":75})",
		 CONFIG_APP_VERSION, CONFIG_BOARD_TARGET);

	zassert_true(rpc::encode_attributes(a, attrs, sizeof(attrs)) > 0);
	zassert_str_equal(attrs, expected);
}
