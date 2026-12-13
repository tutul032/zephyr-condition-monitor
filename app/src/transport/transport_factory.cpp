// SPDX-License-Identifier: Apache-2.0

#include "transport/transport_factory.hpp"

#ifdef CONFIG_APP_TRANSPORT_MQTT
#include "transport/mqtt_transport.hpp"
#elif defined(CONFIG_APP_TRANSPORT_NULL)
#include "transport/null_transport.hpp"
#endif

namespace transport {

namespace {
#ifdef CONFIG_APP_TRANSPORT_MQTT
MqttTransport instance;
#elif defined(CONFIG_APP_TRANSPORT_NULL)
NullTransport instance;
#else
#error "No telemetry transport selected (CONFIG_APP_TRANSPORT_*)"
#endif
} // namespace

Transport &default_transport()
{
	return instance;
}

} // namespace transport
