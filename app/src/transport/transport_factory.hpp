// SPDX-License-Identifier: Apache-2.0
//
// The only place that knows which concrete Transport the board uses.
// Selection is by Kconfig (APP_TRANSPORT_*), set per board in boards/*.conf.

#pragma once

#include "transport/transport.hpp"

namespace transport {

// The board's telemetry transport. Statically allocated.
Transport &default_transport();

} // namespace transport
