// SPDX-License-Identifier: Apache-2.0

#include "transport/mqtt_transport.hpp"

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/mqtt.h>
#include <zephyr/net/socket.h>
#include <zephyr/sys/atomic.h>

#include <errno.h>
#include <string.h>

#include "sensors/source_factory.hpp"
#include "telemetry/telemetry_json.h"

LOG_MODULE_REGISTER(mqtt, CONFIG_APP_MQTT_LOG_LEVEL);

namespace transport {

namespace {

using telemetry::TelemetryRecord;

constexpr char kTelemetryTopic[] = "v1/devices/me/telemetry";
constexpr char kAttributesTopic[] = "v1/devices/me/attributes";
constexpr char kToken[] = CONFIG_APP_TB_ACCESS_TOKEN;
constexpr char kClientId[] = CONFIG_APP_MQTT_CLIENT_ID;
constexpr int32_t kBackoffMinMs = 1000;
constexpr int32_t kBackoffMaxMs = 30000;
constexpr int32_t kConnackTimeoutMs = 5000;
// Poll at least this often so the record queue (one record per 307 ms
// block) is drained long before it can fill.
constexpr int32_t kMaxPollMs = 100;

K_THREAD_STACK_DEFINE(mqtt_stack, CONFIG_APP_MQTT_STACK_SIZE);
k_thread mqtt_thread;

alignas(TelemetryRecord) char queue_buf[CONFIG_APP_TELEMETRY_QUEUE_DEPTH * sizeof(TelemetryRecord)];
k_msgq queue;
atomic_t running;       // thread started: offer() queues
atomic_t dropped_count; // queue full in offer()

// Owned by the mqtt thread (the event callback runs inside mqtt_connect /
// mqtt_input on that thread).
mqtt_client client;
net_sockaddr_storage broker;
mqtt_utf8 user_name;
uint8_t rx_buf[256];
uint8_t tx_buf[1024];
char payload[768];
uint16_t message_id;
bool connected;
bool connack_received;
TelemetryRecord latest;
bool have_new;
uint32_t published; // telemetry messages in this session

void on_event(mqtt_client * /*c*/, const mqtt_evt *evt)
{
	switch (evt->type) {
	case MQTT_EVT_CONNACK:
		connack_received = true;
		if (evt->result == 0) {
			connected = true;
		} else {
			LOG_ERR("broker refused the connection (CONNACK %d): check the access token",
				evt->result);
		}
		break;
	case MQTT_EVT_DISCONNECT:
		connected = false;
		break;
	default:
		break;
	}
}

void take(const TelemetryRecord &r)
{
	latest = r;
	have_new = true;
}

// Empty the queue, keeping only the newest record.
void drain()
{
	TelemetryRecord r;
	while (k_msgq_get(&queue, &r, K_NO_WAIT) == 0) {
		take(r);
	}
}

// Wait `ms` while still draining the queue, so a broker outage does not
// show up as dropped records.
void wait_draining(int32_t ms)
{
	const int64_t end = k_uptime_get() + ms;
	int64_t left = ms;
	while (left > 0) {
		TelemetryRecord r;
		if (k_msgq_get(&queue, &r, K_MSEC(left)) == 0) {
			take(r);
		}
		left = end - k_uptime_get();
	}
}

int resolve_broker()
{
	zsock_addrinfo hints{};
	hints.ai_family = NET_AF_INET;
	hints.ai_socktype = NET_SOCK_STREAM;
	char port[8];
	snprintk(port, sizeof(port), "%d", CONFIG_APP_TB_PORT);

	zsock_addrinfo *res = nullptr;
	const int rc = zsock_getaddrinfo(CONFIG_APP_TB_HOST, port, &hints, &res);
	if (rc != 0 || res == nullptr) {
		LOG_WRN("cannot resolve %s: %d", CONFIG_APP_TB_HOST, rc);
		return -EHOSTUNREACH;
	}
	memcpy(&broker, res->ai_addr, MIN(sizeof(broker), static_cast<size_t>(res->ai_addrlen)));
	zsock_freeaddrinfo(res);
	return 0;
}

// Wait up to timeout_ms for input on the socket and process it.
int poll_input(int32_t timeout_ms)
{
	zsock_pollfd fd{};
	fd.fd = client.transport.tcp.sock;
	fd.events = ZSOCK_POLLIN;

	const int rc = zsock_poll(&fd, 1, timeout_ms);
	if (rc < 0) {
		return -errno;
	}
	if (rc == 0) {
		return 0;
	}
	if ((fd.revents & (ZSOCK_POLLERR | ZSOCK_POLLNVAL)) != 0) {
		return -ENOTCONN;
	}
	// POLLIN or POLLHUP: mqtt_input reads the data or reports the close.
	return mqtt_input(&client);
}

int connect_broker()
{
	int rc = resolve_broker();
	if (rc != 0) {
		return rc;
	}

	mqtt_client_init(&client);
	client.broker = &broker;
	client.evt_cb = on_event;
	client.client_id.utf8 = reinterpret_cast<const uint8_t *>(kClientId);
	client.client_id.size = sizeof(kClientId) - 1;
	user_name.utf8 = reinterpret_cast<const uint8_t *>(kToken);
	user_name.size = sizeof(kToken) - 1;
	client.user_name = &user_name; // ThingsBoard: user name = access token
	client.password = nullptr;
	client.protocol_version = MQTT_VERSION_3_1_1;
	client.rx_buf = rx_buf;
	client.rx_buf_size = sizeof(rx_buf);
	client.tx_buf = tx_buf;
	client.tx_buf_size = sizeof(tx_buf);
	client.transport.type = MQTT_TRANSPORT_NON_SECURE;

	connected = false;
	connack_received = false;
	rc = mqtt_connect(&client);
	if (rc != 0) {
		LOG_WRN("connect to %s:%d failed: %d", CONFIG_APP_TB_HOST, CONFIG_APP_TB_PORT, rc);
		return rc;
	}

	const int64_t end = k_uptime_get() + kConnackTimeoutMs;
	while (!connack_received) {
		const int64_t left = end - k_uptime_get();
		if (left <= 0) {
			rc = -ETIMEDOUT;
			break;
		}
		rc = poll_input(static_cast<int32_t>(MIN(left, kMaxPollMs)));
		if (rc < 0) {
			break;
		}
		drain();
	}
	if (!connected) {
		LOG_WRN("no session with %s:%d (%d)", CONFIG_APP_TB_HOST, CONFIG_APP_TB_PORT,
			rc != 0 ? rc : -ECONNREFUSED);
		(void)mqtt_abort(&client);
		return rc != 0 ? rc : -ECONNREFUSED;
	}
	LOG_INF("connected to %s:%d", CONFIG_APP_TB_HOST, CONFIG_APP_TB_PORT);
	return 0;
}

int publish(const char *topic, size_t topic_len, const char *data, size_t len)
{
	mqtt_publish_param p{};
	p.message.topic.topic.utf8 = reinterpret_cast<const uint8_t *>(topic);
	p.message.topic.topic.size = topic_len;
	p.message.topic.qos = MQTT_QOS_0_AT_MOST_ONCE;
	// mqtt_publish does not modify the payload; the API is just not const.
	p.message.payload.data = reinterpret_cast<uint8_t *>(const_cast<char *>(data));
	p.message.payload.len = len;
	p.message_id = ++message_id;
	return mqtt_publish(&client, &p);
}

int publish_attributes()
{
	const sensors::ScenarioControl *control = sensors::scenario_control();
	const char *scenario =
		control != nullptr ? sensors::scenario_name(control->scenario()) : "hw";
	const int len = telemetry_json_encode_attributes(CONFIG_APP_VERSION, CONFIG_BOARD_TARGET,
							 scenario, payload, sizeof(payload));
	if (len < 0) {
		LOG_ERR("attributes encode failed: %d", len);
		return len;
	}
	const int rc = publish(kAttributesTopic, sizeof(kAttributesTopic) - 1, payload,
			       static_cast<size_t>(len));
	if (rc == 0) {
		LOG_INF("attributes: %s", payload);
	}
	return rc;
}

int publish_latest()
{
	uint32_t nonfinite = 0;
	const int len = telemetry::encode_telemetry(latest, payload, sizeof(payload), &nonfinite);
	if (len < 0) {
		LOG_ERR("telemetry encode failed: %d", len);
		have_new = false; // drop it, do not retry the same record forever
		return 0;
	}
	if (nonfinite != 0) {
		LOG_WRN("%u non-finite values sent as 0", nonfinite);
	}
	const int rc = publish(kTelemetryTopic, sizeof(kTelemetryTopic) - 1, payload,
			       static_cast<size_t>(len));
	if (rc == 0) {
		have_new = false;
		// The first of each session at INF shows the payload once; the rest
		// only at DBG (CONFIG_APP_MQTT_LOG_LEVEL_DBG=y).
		if (published++ == 0) {
			LOG_INF("telemetry (%d B, every %d ms): %s", len,
				CONFIG_APP_TELEMETRY_PERIOD_MS, payload);
		} else {
			LOG_DBG("telemetry #%u (%d B)", published, len);
		}
	}
	return rc;
}

// Connected: publish the latest record every period, keep the session
// alive, return on any error.
void serve()
{
	if (publish_attributes() != 0) {
		(void)mqtt_abort(&client);
		connected = false;
		return;
	}

	published = 0;
	int64_t next_publish = k_uptime_get() + CONFIG_APP_TELEMETRY_PERIOD_MS;
	while (connected) {
		drain();

		int64_t now = k_uptime_get();
		if (now >= next_publish) {
			next_publish += CONFIG_APP_TELEMETRY_PERIOD_MS;
			if (next_publish <= now) {
				next_publish = now + CONFIG_APP_TELEMETRY_PERIOD_MS;
			}
			if (have_new) {
				const int rc = publish_latest();
				if (rc < 0) {
					LOG_WRN("publish failed: %d", rc);
					break;
				}
			}
		}

		now = k_uptime_get();
		int64_t wait = MIN(next_publish - now, static_cast<int64_t>(kMaxPollMs));
		wait = MIN(wait, static_cast<int64_t>(mqtt_keepalive_time_left(&client)));
		int rc = poll_input(static_cast<int32_t>(MAX(wait, int64_t{0})));
		if (rc < 0) {
			LOG_WRN("connection lost: %d", rc);
			break;
		}
		rc = mqtt_live(&client);
		if (rc < 0 && rc != -EAGAIN) {
			LOG_WRN("keepalive failed: %d", rc);
			break;
		}
	}

	(void)mqtt_abort(&client); // no-op if the library already closed it
	connected = false;
}

void mqtt_entry(void * /*p1*/, void * /*p2*/, void * /*p3*/)
{
	int32_t backoff_ms = kBackoffMinMs;

	while (true) {
		if (connect_broker() == 0) {
			backoff_ms = kBackoffMinMs;
			serve();
		}
		LOG_INF("reconnecting in %d s", backoff_ms / 1000);
		wait_draining(backoff_ms);
		backoff_ms = MIN(backoff_ms * 2, kBackoffMaxMs);
	}
}

} // namespace

int MqttTransport::start()
{
	if (sizeof(kToken) <= 1) {
		LOG_ERR("CONFIG_APP_TB_ACCESS_TOKEN is empty: telemetry disabled. Put the "
			"ThingsBoard device token in app/local.conf and build with "
			"-DEXTRA_CONF_FILE=local.conf");
		return -EINVAL;
	}

	k_msgq_init(&queue, queue_buf, sizeof(TelemetryRecord), CONFIG_APP_TELEMETRY_QUEUE_DEPTH);
	LOG_INF("telemetry to %s:%d every %d ms (token set, %u chars)", CONFIG_APP_TB_HOST,
		CONFIG_APP_TB_PORT, CONFIG_APP_TELEMETRY_PERIOD_MS,
		static_cast<unsigned>(sizeof(kToken) - 1));

	k_thread_create(&mqtt_thread, mqtt_stack, K_THREAD_STACK_SIZEOF(mqtt_stack), mqtt_entry,
			nullptr, nullptr, nullptr, CONFIG_APP_MQTT_PRIORITY, 0, K_NO_WAIT);
	k_thread_name_set(&mqtt_thread, "mqtt");
	atomic_set(&running, 1);
	return 0;
}

bool MqttTransport::offer(const TelemetryRecord &rec)
{
	if (atomic_get(&running) == 0) {
		return true; // telemetry disabled (no token): not a drop
	}
	if (k_msgq_put(&queue, &rec, K_NO_WAIT) != 0) {
		atomic_inc(&dropped_count);
		return false;
	}
	return true;
}

uint32_t MqttTransport::dropped() const
{
	return static_cast<uint32_t>(atomic_get(&dropped_count));
}

} // namespace transport
