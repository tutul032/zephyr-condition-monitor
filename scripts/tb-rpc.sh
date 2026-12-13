#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Call a server-side two-way RPC on the node through the ThingsBoard REST API
# and print the device's reply.
#
#   scripts/tb-rpc.sh <method> ['<params-json>']
#
#   scripts/tb-rpc.sh getStatus
#   scripts/tb-rpc.sh setLed '{"color":"red"}'
#   scripts/tb-rpc.sh setScenario '{"scenario":"bearing_fault"}'
#   scripts/tb-rpc.sh setThresholds '{"vel_warn":1.8,"vel_alarm":4.5,"kurt_warn":4,
#                                     "kurt_alarm":6,"temp_warn":60,"temp_alarm":75}'
#
# Environment (defaults in brackets):
#   TB_URL         ThingsBoard base URL [http://localhost:8080]
#   TB_USER        tenant user          [tenant@thingsboard.org]
#   TB_PASS        tenant password      [tenant]
#   TB_DEVICE      device name          [stwin-node-01]
#   TB_TIMEOUT_MS  RPC timeout          [5000]
#
# Needs curl and jq. Exits non-zero if login, device lookup or the RPC fails.
# The JWT is kept in a temporary header file, never printed or put on a
# command line.

set -euo pipefail

TB_URL="${TB_URL:-http://localhost:8080}"
TB_USER="${TB_USER:-tenant@thingsboard.org}"
TB_PASS="${TB_PASS:-tenant}"
TB_DEVICE="${TB_DEVICE:-stwin-node-01}"
TB_TIMEOUT_MS="${TB_TIMEOUT_MS:-5000}"

die() {
	echo "tb-rpc: $*" >&2
	exit 1
}

usage() {
	sed -n '4,13p' "$0" | sed 's/^# \{0,1\}//' >&2
	exit 2
}

[[ $# -ge 1 && $# -le 2 ]] || usage
[[ "$1" != -h && "$1" != --help ]] || usage
method="$1"
params="${2:-{\}}"

command -v curl >/dev/null || die "curl not found"
command -v jq >/dev/null || die "jq not found"
jq -e 'type == "object"' >/dev/null 2>&1 <<<"$params" ||
	die "params must be a JSON object, got: $params"
[[ "$TB_TIMEOUT_MS" =~ ^[0-9]+$ ]] || die "TB_TIMEOUT_MS must be a number"

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

# curl wrapper: body to $tmp/body, prints the HTTP status. Status 000 means
# no connection.
request() {
	curl -sS -o "$tmp/body" -w '%{http_code}' --max-time $((TB_TIMEOUT_MS / 1000 + 10)) \
		-H 'Content-Type: application/json' "$@" || true
}

# 1. Log in as the tenant; keep the JWT in a header file.
login="$(jq -n --arg u "$TB_USER" --arg p "$TB_PASS" '{username: $u, password: $p}')"
status="$(request -X POST --data-binary @- "$TB_URL/api/auth/login" <<<"$login")"
case "$status" in
200) ;;
000) die "cannot reach ThingsBoard at $TB_URL (is the container running?)" ;;
401) die "login failed for $TB_USER: set TB_USER and TB_PASS" ;;
*) die "login failed: HTTP $status $(head -c 200 "$tmp/body")" ;;
esac
token="$(jq -r '.token // empty' "$tmp/body")"
[[ -n "$token" ]] || die "login reply has no token"
printf 'X-Authorization: Bearer %s\n' "$token" >"$tmp/auth"
unset token

# 2. Find the device.
status="$(request -G -H @"$tmp/auth" --data-urlencode "deviceName=$TB_DEVICE" \
	"$TB_URL/api/tenant/devices")"
case "$status" in
200) ;;
404) die "no device named '$TB_DEVICE' (set TB_DEVICE)" ;;
*) die "device lookup failed: HTTP $status $(head -c 200 "$tmp/body")" ;;
esac
device_id="$(jq -r '.id.id // empty' "$tmp/body")"
[[ -n "$device_id" ]] || die "no device named '$TB_DEVICE' (set TB_DEVICE)"

# 3. Two-way RPC: ThingsBoard forwards it over MQTT and waits for the reply.
body="$(jq -n --arg m "$method" --argjson p "$params" --argjson t "$TB_TIMEOUT_MS" \
	'{method: $m, params: $p, timeout: $t}')"
echo "-> $TB_DEVICE $method $(jq -c . <<<"$params")" >&2
status="$(request -X POST -H @"$tmp/auth" --data-binary @- \
	"$TB_URL/api/rpc/twoway/$device_id" <<<"$body")"
case "$status" in
200) jq . "$tmp/body" ;;
408 | 504) die "no reply within ${TB_TIMEOUT_MS} ms (HTTP $status): is the node running and connected?" ;;
409) die "device busy or not subscribed to RPC (HTTP 409)" ;;
*) die "RPC failed: HTTP $status $(head -c 200 "$tmp/body")" ;;
esac

# The node replies {"ok":false,...} for bad requests: exit 3 for those.
jq -e '.ok != false' "$tmp/body" >/dev/null || exit 3
