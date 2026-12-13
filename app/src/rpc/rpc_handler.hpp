// SPDX-License-Identifier: Apache-2.0
//
// Server-side RPC from ThingsBoard: turns a parsed request into an action
// and a reply. Runs on the mqtt thread.
//
// - setLed, setThresholds: posted to the health thread (control::post), which
//   owns the LED and the monitor; applied within one block.
// - setScenario: ScenarioControl directly (thread-safe).
// - getStatus: the health thread's last control::snapshot().
//
// Every request gets a reply, {"ok":true,...} or {"ok":false,"error":"..."};
// nothing here asserts or stops the node.

#pragma once

#include <cstddef>

#include "control/status.hpp"
#include "sensors/scenario_control.hpp"

namespace rpc {

// What the client attributes describe.
struct Attributes {
	control::Snapshot status;
	bool simulated = false; // false: real sensor, scenario is "hw"
	sensors::Scenario scenario = sensors::Scenario::normal;
};

// Attributes now. `scenarios` is sensors::scenario_control() (nullptr on hw).
Attributes current_attributes(const sensors::ScenarioControl *scenarios);

// fw_version, board, scenario, led, led_mode and thresholds as JSON.
int encode_attributes(const Attributes &a, char *buf, size_t len);

struct Result {
	int len = 0;               // reply length in `reply`, or -errno
	bool ok = false;           // request succeeded
	bool changed = false;      // ok and something changed: republish attributes
	const char *method = "?";  // for the log
	// When changed: the attributes including this change, which the health
	// thread may not have applied yet (it does so at the next block).
	Attributes attributes;
};

// Handle one request. `payload` (len bytes, modified in place) holds the
// request; if len > RPC_MAX_PAYLOAD only the length is looked at.
Result handle(char *payload, size_t len, char *reply, size_t reply_len,
	      sensors::ScenarioControl *scenarios);

} // namespace rpc
